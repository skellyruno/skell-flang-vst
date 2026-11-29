#pragma once
#include "RateMatchedMotion.h"
// Skell-Flang DSP: allocation is limited to prepare(), never the sample callback.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace skellflang {
constexpr double pi = 3.14159265358979323846;
inline float saturate(float x) noexcept {
    return std::isfinite(x) ? std::tanh(std::clamp(x, -8.f, 8.f)) : 0.f;
}
// Small recirculated samples dominate the refreshed comb paths. Evaluate the
// convergent tanh series in double precision through x^9 for |x| <= 1/4;
// the first omitted term is below 4e-9 there. Preserve the existing library
// curve for larger signals, nonfinite values, and all legacy saturation.
inline float feedbackSaturate(float x) noexcept {
    if(std::abs(x)<=.25f) {
        const double v=x,z=v*v;
        return float(v+v*z*(-1./3.+z*(2./15.+z*(-17./315.+z*(62./2835.)))));
    }
    return saturate(x);
}
// Preserve transparent floating-point wet samples below -0.92 dBFS.
// Above this threshold, a continuously differentiable safety knee catches
// unexpected peaks without the ever-present tanh coloration of quiet audio.
inline float transparentWet(float x) noexcept {
    if(!std::isfinite(x))return 0.f;
    const float magnitude=std::abs(x);
    if(magnitude<=.90f)return x;
    const float curved=.90f+.10f*(1.f-std::exp(-10.f*(magnitude-.90f)));
    return std::copysign(curved,x);
}
// User-owned source's smoothstep ping-pong idea, adapted as a band-smoother
// triangle LFO: the endpoints and half-cycle retain triangle timing, but its
// derivatives are zero at phase reversals to avoid audible corners.
inline float smoothTriangle(float phase) noexcept {
    if(!std::isfinite(phase))return -1.f;
    const float q=phase-std::floor(phase);
    const float t=q<=.5f?2.f*q:2.f*(1.f-q);
    return 2.f*t*t*(3.f-2.f*t)-1.f;
}
// Float DAW signal paths must retain headroom > 0 dBFS. Clamp only
// pathological runaway values; never impose a 0 dBFS brickwall on the mix.
inline float safeHostOutput(float x) noexcept {
    return std::isfinite(x) ? std::clamp(x, -16.f, 16.f) : 0.f;
}
inline float bound(float x, float lo=0.f, float hi=1.f) noexcept {
    return std::clamp(std::isfinite(x) ? x : lo, lo, hi);
}
// Crossfeed preserves the mono sum and reaches a true L/R exchange at 100%.
inline std::array<float,2> stereoCrossfeed(float left,float right,float amount) noexcept {
    const float mix=bound(amount);
    return {left*(1.f-mix)+right*mix,right*(1.f-mix)+left*mix};
}
struct Controls {
    int mode=0, order=3, shape=0, root=0, scale=0, tuneSource=0;
    float depth=.45f, speed=.25f, delay=.5f, spread=.5f, cross=.2f;
    float feedback=.1f, tone=.65f, extras[4]{.5f,.5f,.5f,.5f};
    float pitch=220.f, confidence=0.f;
    double bpm=120.0;
    bool sync=false;
    float motionQuality=0.f; // opt-in, legacy is exactly zero
};
// SPEED chooses tempo division. LFO SHAPE must affect waveform only, never rate.
inline double lfoFrequency(const Controls& p) noexcept {
    if(!p.sync)return .04*std::exp2(7.*double(bound(p.speed))); // .04–5.12 Hz; useful fine range for chorus
    constexpr double divisions[]{64.,32.,16.,8.,4.,2.,1.,.5,.25};
    const int index=std::clamp(int(bound(p.speed)*8.999f),0,8);
    const double bpm=std::clamp(std::isfinite(p.bpm)?p.bpm:120.,20.,400.);
    return (bpm/60.)/divisions[index];
}
// Shared immutable sine table for modulation only. Construct in prepare(),
// not in the callback. Linear interpolation has <= 7.36e-8 absolute error
// (8192 bins); preserve the original continuous phase and modulation rates.
class MotionSine final {
public:
    static const MotionSine& shared() noexcept {static const MotionSine t;return t;}
    double sample(double cycles) const noexcept {
        const double x=cycles*size;
        const int truncated=int(x);
        const int i=truncated-int(x<double(truncated));
        const auto k=unsigned(i)&(size-1u);
        return values[k]+(x-double(i))*(values[(k+1u)&(size-1u)]-values[k]);
    }
    std::array<double,2> sinCos(double cycles) const noexcept {
        const double x=cycles*size;
        const int truncated=int(x);
        const int i=truncated-int(x<double(truncated));
        const auto k=unsigned(i)&(size-1u),c=(k+size/4u)&(size-1u);
        const double f=x-double(i);
        return {values[k]+f*(values[(k+1u)&(size-1u)]-values[k]),
                values[c]+f*(values[(c+1u)&(size-1u)]-values[c])};
    }
private:
    static constexpr unsigned size=8192u;
    MotionSine() noexcept {for(unsigned i=0;i<size;++i)values[i]=std::sin(2*pi*double(i)/size);}
    std::array<double,size> values{};
};
// Immutable per-instance equal-power gain table: no audio-thread trigonometry.
class EqualPowerBlend {
public:
    void prepare() noexcept {
        for(size_t i=0;i<table.size();++i) {
            const double angle=pi*.5*double(i)/double(table.size()-1u);
            table[i]={float(std::cos(angle)),float(std::sin(angle))};
        }
    }
    std::array<float,2> gains(float amount) const noexcept {
        const float position=bound(amount)*float(table.size()-1u);
        const unsigned i=std::min(unsigned(position),unsigned(table.size()-2u));
        const float fraction=position-float(i);
        return {table[i][0]+fraction*(table[i+1u][0]-table[i][0]),
                table[i][1]+fraction*(table[i+1u][1]-table[i][1])};
    }
private:
    std::array<std::array<float,2>,257> table{};
};
// Allocation-free, sample-rate-independent automation smoothing.
// Discrete modes follow the host at block boundaries; DSP values glide per sample.
class ControlSmoother {
public:
    void prepare(double rate) noexcept {
        coefficient=float(1.-std::exp(-1./(std::max(8000.,rate)*.004)));
        initialized=false;blockState=0;
        qualityStep=float(1./(std::max(8000.,rate)*.02));
    }
    // Call once per audio block before nextConstantBlock. The caller must
    // supply one immutable target for this smoother during that block.
    void beginConstantBlock() noexcept {blockState=0;}
    const Controls& nextConstantBlock(const Controls& target) noexcept {
        if(blockState==2)return state;
        if(blockState==1){next(target);return state;}
        const auto before=state;
        const bool wasInitialized=initialized;
        next(target);
        // If a full one-pole step is already a floating-point fixed point,
        // repeating it with the same target cannot move it on this block.
        bool fixed=wasInitialized&&before.depth==state.depth&&before.speed==state.speed&&
            before.delay==state.delay&&before.spread==state.spread&&before.cross==state.cross&&
            before.feedback==state.feedback&&before.tone==state.tone&&before.motionQuality==state.motionQuality;
        for(int i=0;i<4;++i)fixed=fixed&&before.extras[i]==state.extras[i];
        blockState=fixed?2:1;
        return state;
    }
    Controls next(const Controls& target) noexcept {
        if(!initialized){state=target;initialized=true;}
        const auto chase=[this](float& v,float desired) noexcept {
            v+=(std::isfinite(desired)?desired-v:-v)*coefficient;
        };
        chase(state.depth,target.depth); chase(state.speed,target.speed);
        chase(state.delay,target.delay); chase(state.spread,target.spread);
        chase(state.cross,target.cross); chase(state.feedback,target.feedback);
        chase(state.tone,target.tone);
        state.motionQuality+=std::clamp(bound(target.motionQuality)-state.motionQuality,-qualityStep,qualityStep);
        for(int i=0;i<4;++i)chase(state.extras[i],target.extras[i]);
        state.mode=target.mode;state.order=target.order;
        state.shape=target.shape;state.root=target.root;state.scale=target.scale;
        state.tuneSource=target.tuneSource;state.sync=target.sync;
        state.bpm=target.bpm;state.pitch=target.pitch;state.confidence=target.confidence;
        return state;
    }
private:
    Controls state{};
    float coefficient=.004f,qualityStep=.001f;
    bool initialized=false;
    int blockState=0;
};

class Delay {
public:
    void prepare(double rate, double seconds) {
        capacity=static_cast<int>(std::ceil(rate*seconds))+12;
        // Three mirrored samples immediately before the logical ring let
        // all four interpolation taps be read contiguously, including wrap.
        data.assign(size_t(capacity)+3u,0.f);head=written=0;
    }
    float read(double samples) const noexcept {
        if(capacity==0)return 0.f;
        const double d=std::clamp(std::isfinite(samples)?samples:3.0,3.0,double(capacity-4));
        const int idx=int(d);const float t=float(d-idx);
        float a,b,c,e;
        if(idx+2<=written){
            int first=head-idx+1;if(first<0)first+=capacity;
            const float* q=data.data()+3+first;
            a=q[0];b=q[-1];c=q[-2];e=q[-3];
        }else{
            a=at(idx-1);b=at(idx);c=at(idx+1);e=at(idx+2);
        }
        const float m0=.5f*(c-a),m1=.5f*(e-b);
        const float t2=t*t,t3=t2*t;
        return (2*t3-3*t2+1)*b+(t3-2*t2+t)*m0+(-2*t3+3*t2)*c+(t3-t2)*m1;
    }
    void write(float x) noexcept {
        if(capacity==0)return;
        const float v=std::isfinite(x)?std::clamp(x,-2.f,2.f):0.f;
        data[size_t(head)+3u]=v;
        if(head>=capacity-3)data[size_t(head-(capacity-3))]=v;
        if(++head==capacity)head=0;
        if(written<capacity)++written;
    }
    // Invalidate old storage in O(1); mirrored samples are not read until
    // their corresponding logical samples have been written again.
    void clear() noexcept {head=written=0;}
private:
    float at(int lag) const noexcept {
        if(lag>written)return 0.f;
        int index=head-lag;if(index<0)index+=capacity;
        return data[size_t(index)+3u];
    }
    std::vector<float> data;
    int capacity=0,head=0,written=0;
};
class PitchTracker {
public:
    void prepare(double rate) noexcept {
        sr=std::max(8000.0,rate);
        // Constant ~12 kHz tracker input rate even at 192 kHz sessions.
        // Fixed /4 decimation would lose fundamentals below ~137 Hz at 192 kHz.
        stride=std::max(1,int(std::ceil(sr/12000.0)));
        ring.fill(0);head=ticks=decimate=0;hz=0;confidence=0;
        preFilter=0.f;
        decimationAlpha=float(1.-std::exp(-2.*pi*3500./sr));
    }
    void push(float x) noexcept {
        // Anti-alias before decimation: one pole costs two operations/sample
        // and avoids folding upper harmonics into the pitch detector.
        const float input=std::isfinite(x)?x:0.f;
        preFilter+=(input-preFilter)*decimationAlpha;
        if(++decimate<stride)return;
        decimate=0;ring[head++ & 2047]=preFilter;
        if(++ticks<128)return;
        ticks=0; const double effective=sr/double(stride);
        double energy=0;for(int i=0;i<256;i+=4) {
            const double v=ring[(head-1u-static_cast<unsigned>(i))&2047];
            energy+=v*v;
        }
        if(energy<1.e-6){confidence=0;hz=0;return;}
        const int lo=std::max(8,int(effective/950.0));
        const int hi=std::min(350,int(effective/72.0));
        double best=-1,prev=-2,prev2=-2;int lagBest=0;
        for(int lag=lo;lag<=hi;++lag) {
            double xy=0,xx=1.e-12,yy=1.e-12;
            for(int i=0;i<512;i+=4) {
                const double a=ring[(head-1u-static_cast<unsigned>(i))&2047];
                const double b=ring[(head-1u-static_cast<unsigned>(i+lag))&2047];
                xy+=a*b;xx+=a*a;yy+=b*b;
            }
            const double score=xy/std::sqrt(xx*yy);
            if(lag>lo+1 && prev>prev2 && prev>=score && prev>.84){best=prev;lagBest=lag-1;break;}
            if(score>best){best=score;lagBest=lag;}
            prev2=prev;prev=score;
        }
        confidence=std::clamp(best,0.0,1.0);
        if(lagBest>0 && confidence>.78) {
            const double incoming=effective/lagBest;
            hz=hz>0 ? .72*hz+.28*incoming : incoming;
        }
    }
    float pitch() const noexcept{return float(hz);}
    float conf() const noexcept{return float(confidence);}
private:
    std::array<float,2048> ring{};
    unsigned head=0;int ticks=0,decimate=0,stride=4;
    float preFilter=0.f,decimationAlpha=1.f;
    double sr=48000,hz=0,confidence=0;
};
struct Biquad {
    float b0=0,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
    void setBandpass(float hz,float bandwidth,double sr) noexcept {
        const double f=std::clamp(double(hz),80.,sr*.44);
        const double w=2*pi*f/sr;
        const double q=std::max(.55,f/std::max(24.,double(bandwidth)));
        const double alpha=std::sin(w)/(2*q);
        const double norm=1/(1+alpha);
        b0=float(alpha*norm);b1=0;b2=-b0;
        a1=float(-2*std::cos(w)*norm);a2=float((1-alpha)*norm);
    }
    float process(float x) noexcept {
        const float y=b0*x+z1;
        z1=b1*x-a1*y+z2;z2=b2*x-a2*y;
        if(!std::isfinite(y)){z1=z2=0;return 0;}
        return bound(y,-4.f,4.f);
    }
};
class EngineBank {
    struct Voice {
        Delay delay[2];float low[2]{},dcx[2]{},dcy[2]{},air[2]{};
        double lag[2]{},lagAlpha=.01;float fb[2]{},fbAlpha=.01f;
        bool lagReady[2]{};
        void prepare(double sr) {
            for(auto& d:delay)d.prepare(sr,.08);
            for(auto& x:low)x=0;
            for(auto& x:dcx)x=0;
            for(auto& x:dcy)x=0;
            for(auto& x:air)x=0;
            for(auto& x:lag)x=0;
            for(auto& x:fb)x=0;
            lagReady[0]=false;
            lagReady[1]=false;
            lagAlpha=1.-std::exp(-1./(std::max(8000.,sr)*.0035));
            fbAlpha=float(1.-std::exp(-1./(std::max(8000.,sr)*.008)));
        }
        void reset() noexcept {
            for(auto& d:delay)d.clear();
            for(int ch=0;ch<2;++ch){
                low[ch]=dcx[ch]=dcy[ch]=air[ch]=fb[ch]=0.f;
                lag[ch]=0.;lagReady[ch]=false;
            }
        }
        // Hot stereo voice path. The modern clean-feedback route has no
        // legacy tanh branch and receives already bounded per-frame controls.
        template<bool Clean>
#if defined(_MSC_VER)
        __forceinline
#elif defined(__GNUC__) || defined(__clang__)
        __attribute__((always_inline)) inline
#else
        inline
#endif
        float tapPrepared(int ch,float input,double delaySamples,float coefficient,
                          float feedbackGoal,float dcPole,float transparentInput=1.f) noexcept {
            const double goal=std::isfinite(delaySamples)?std::max(3.,delaySamples):3.;
            if(!lagReady[ch]){lag[ch]=goal;lagReady[ch]=true;}
            else lag[ch]+=lagAlpha*(goal-lag[ch]);
            const float d=delay[ch].read(lag[ch]);
            const float hp=d-dcx[ch]+dcPole*dcy[ch];
            dcx[ch]=d;dcy[ch]=hp;
            low[ch]+=coefficient*(hp-low[ch]);
            fb[ch]+=(feedbackGoal-fb[ch])*fbAlpha;
            const float feedback=low[ch]*fb[ch];
            float send;
            if constexpr(Clean)send=input+feedbackSaturate(feedback);
            else if(transparentInput>=1.f)send=input+feedbackSaturate(feedback);
            else if(transparentInput<=0.f)send=saturate(input+feedback);
            else {
                const float old=saturate(input+feedback);
                send=old+transparentInput*(input+saturate(feedback)-old);
            }
            delay[ch].write(send);
            return d;
        }
        float tap(int ch,float input,double delaySamples,const Controls& p,
                  float transparentInput=0.f,float toneOverride=-1.f,float dcPole=.995f) noexcept {
            const float coefficient=toneOverride>=0.f?toneOverride:(.035f+.86f*bound(p.tone));
            return tapPrepared<false>(ch,input,delaySamples,coefficient,bound(p.feedback,-.9f,.9f),dcPole,transparentInput);
        }
    };
    struct Grain {bool active=false;int age=0,duration=1,voice=0;double start=0;};
public:
    void prepare(double sampleRate) {
        sr=std::max(8000.0,sampleRate);rateMatched.prepare(sr);motionSine=&MotionSine::shared();
        for(std::size_t mode=0;mode<voices.size();++mode)
            if(mode!=0&&mode!=6
#if defined(SKELLFLANG_NATIVE_FLANGER)
               &&mode!=1
#endif
            ) {
                // Vowel uses one voice; Reverse owns separate grain buffers.
                const size_t count=mode==2?1u:mode==3?0u:voices[mode].size();
                for(size_t i=0;i<count;++i)voices[mode][i].prepare(sr);
            }
        for(auto& d:reverse)d.prepare(sr,1.5);
        for(size_t i=0;i<reverseWindow.size();++i){
            const double t=double(i)/double(reverseWindow.size()-1u);
            reverseWindow[i]=float(.5-.5*std::cos(2*pi*t));
        }
        keyCacheRoot=-1;keyCacheScale=-1;cachedSpread=-1.;
        tunedRatio=1.;
        for(auto& pair:formants)for(auto& f:pair)f={};
        grains={};lfoCache={};phase.fill(0);continuousPhase.fill(0);flangerEnvelope=0.f;tunedDelay.fill(0);samples.fill(0);grainClock=0;rng=0xFA11B00Du;
    }
    // Clear a dormant mode only when it is reactivated, after its old
    // layer fade has finished. Never allocate or reset a still-audible voice.
    void resetMode(int mode) noexcept {
        if(mode<0||mode>7||mode==0||mode==6)return;
#if defined(SKELLFLANG_NATIVE_FLANGER)
        if(mode==1)return;
#endif
        for(auto& v:voices[size_t(mode)])v.reset();
        phase[mode]=continuousPhase[mode]=0.;samples[mode]=0;lfoCache[mode]={};
        if(mode==1)flangerEnvelope=0.f;
        if(mode==2)for(auto& pair:formants)for(auto& f:pair)f={};
        if(mode==3){for(auto& line:reverse)line.clear();grains={};grainClock=0;rng=0xFA11B00Du;}
        if(mode==5){tunedDelay.fill(0);keyCacheRoot=keyCacheScale=-1;cachedSpread=-1.;tunedRatio=1.;}
    }
    std::array<float,2> process(int which,float l,float r,const Controls& p) noexcept {
        // Compile the two production generic engines independently so the
        // compiler can eliminate dormant-mode branches and hoist constants.
        if(which==4)return processMode<4>(which,l,r,p);
        if(which==7)return processMode<7>(which,l,r,p);
        return processMode<-1>(which,l,r,p);
    }
    template<int Mode>
    std::array<float,2> processMode(int which,float l,float r,const Controls& p) noexcept {
        const int mode=Mode>=0?Mode:std::clamp(which,0,7);
        // Slot 6 is owned exclusively by the native full-mix engine.
        if(mode==0||mode==6)return {0.f,0.f};
#if defined(SKELLFLANG_NATIVE_FLANGER)
        if(mode==1)return {0.f,0.f};
#endif
        const int n=std::clamp(p.order,1,8);
        auto& cache=lfoCache[std::size_t(mode)];
        if(!cache.valid||cache.speed!=p.speed||cache.sync!=p.sync||(p.sync&&cache.bpm!=p.bpm)) {
            cache.speed=p.speed;cache.sync=p.sync;cache.bpm=p.bpm;
            cache.hz=lfoFrequency(p);cache.valid=true;
        }
        const double hz=cache.hz;
        const double step=std::min((mode==4?hz*(.5+.9*bound(p.extras[3])):hz)/sr,.2);
        const double cycle=phase[mode];
        phase[mode]+=step;
        if(phase[mode]>=1)phase[mode]-=1;
        // Rational secondary rates .41, 1.71, .52 and .58 all repeat
        // exactly over 100 primary cycles; no fractional-rate wrap jump.
        const double continuous=continuousPhase[mode];
        continuousPhase[mode]+=step;
        if(continuousPhase[mode]>=100.)continuousPhase[mode]-=100.;
        const float quality=bound(p.motionQuality);
        const auto wave=[&](double ratio,double offset) noexcept {
            if(quality>=1.f)return motionSine->sample(continuous*ratio+offset);
            const double old=motionSine->sample(cycle*ratio+offset);
            if(quality<=0.f)return old;
            const double modern=motionSine->sample(continuous*ratio+offset);
            return old+quality*(modern-old);
        };
        if(mode==1) {
            const float env=std::min(1.f,.5f*(std::abs(l)+std::abs(r)));
            const float coefficient=float(1./(1.+sr*(env>flangerEnvelope?.008:.080)));
            flangerEnvelope+=coefficient*(env-flangerEnvelope);
        }
        ++samples[mode];
        auto mod=[&](double offset) {
            const double q=cycle+offset-std::floor(cycle+offset);
            switch(p.shape) {
                case 1:return smoothTriangle(float(q));
                case 2:return float(2.*q-1.);
                case 3:return float(1.-2.*q);
                case 4:return float(std::tanh(10*std::sin(2*pi*q)));
                default:return float(std::sin(2*pi*q));
            }
        };
        float outL=0,outR=0;
        // Optional Hyper/Vintage-inspired refinements: one set of matched
        // coefficients per frame, not per voice; preserve legacy q=0 exactly.
        const bool matched=quality>0.f&&(mode==1||mode==7);
        const float feedbackTone=mode==1?bound(p.tone+(p.extras[1]-.5f)*.40f):bound(p.tone);
        const float matchedTone=matched?rateMatched.coefficient(.035f+.86f*feedbackTone,quality):-1.f;
        const float matchedDc=matched?rateMatched.dc(quality):.995f;
        const float matchedDimensionTone=mode==7?rateMatched.coefficient(.12f+.75f*bound(p.extras[2]),quality):0.f;
        if(mode==3)return processReverse(l,r,p,n);
        if(mode==2) {
            // Five original, approximate vowel resonances. No third-party phonetic table.
            constexpr float vowel[5][5]{
                {750,1200,2500,3500,4400},{520,1800,2600,3500,4400},
                {290,2300,3000,3800,4550},{510,950,2400,3300,4200},
                {330,780,2200,3100,4100}};
            constexpr float width[5]{90,130,170,260,330};
            const float v=bound(p.extras[0]+p.depth*.4f*mod(0));
            const float where=v*4.f;const int low=int(where),high=std::min(4,low+1);
            const float mix=where-low;
            if((samples[mode]&31u)==0u)for(int ch=0;ch<2;++ch)
                for(int b=0;b<5;++b){
                    const float f=std::exp(std::log(vowel[low][b])*(1-mix)+std::log(vowel[high][b])*mix);
                    formants[ch][b].setBandpass(f*(.7f+.7f*p.extras[1]),width[b]*(1.6f-p.extras[2]),sr);
                }
            const double delay=sr*.001*(1.+13.*bound(p.delay));
            const float dl=voices[2][0].tap(0,l,delay,p);
            const float dr=voices[2][0].tap(1,r,delay,p);
            float vl=0,vr=0;
            for(int b=0;b<std::min(5,n);++b) {
                vl+=formants[0][b].process(dl);
                vr+=formants[1][b].process(dr);
            }
            const float comb=bound(p.extras[3]);
            return {saturate(comb*dl+(1-comb)*vl*.8f),saturate(comb*dr+(1-comb)*vr*.8f)};
        }
        if(mode==5) {
            constexpr int major[]{0,2,4,5,7,9,11};
            constexpr int minor[]{0,2,3,5,7,8,10};
            constexpr int pent[]{0,2,4,7,9};
            const int rootIndex=std::clamp(p.root,0,11);
            const int scaleIndex=std::clamp(p.scale,0,3);
            if(rootIndex!=keyCacheRoot || scaleIndex!=keyCacheScale) {
                const double root=65.406391325*std::exp2(double(rootIndex)/12.);
                for(int i=0;i<8;++i) {
                    const int degree=scaleIndex==0 ? major[i%7]+12*(i/7)
                        :scaleIndex==1 ? minor[i%7]+12*(i/7)
                        :scaleIndex==2 ? pent[i%5]+12*(i/5) : i;
                    keyFrequencies[size_t(i)]=root*std::exp2(double(degree)/12.);
                }
                keyCacheRoot=rootIndex;keyCacheScale=scaleIndex;
            }
            const double newSpread=double(bound(p.spread));
            if(std::abs(newSpread-cachedSpread)>1.e-4) {
                cachedSpread=newSpread;
                tunedRatio=std::exp2(newSpread/12.);
            }
            // Per-sample one-pole coefficient in seconds, not a fixed
            // coefficient: equivalent glide time at 44.1/48/96/192 kHz.
            const double glide=1./(1.+sr*(.00015+.045*bound(p.extras[1])));
            const double harmonics=1.+std::round(3.*bound(p.extras[2]));
            const double track=double(bound(p.extras[0]));
            const bool following=p.confidence>.8f && p.pitch>45.f;
            double voiceRatio=1.;
            for(int i=0;i<n;++i) {
                const double key=keyFrequencies[size_t(i)];
                const double detected=following ? double(p.pitch)*voiceRatio : key;
                voiceRatio*=tunedRatio;
                const double f=p.tuneSource==0 ? detected*track+key*(1.-track) : key;
                const double goal=std::clamp(sr*harmonics/std::max(45.,f),sr*.00015,sr*.040);
                if(tunedDelay[i]<=0)tunedDelay[i]=goal;
                tunedDelay[i]+=(goal-tunedDelay[i])*glide;
                Controls resonant=p;
                resonant.feedback=bound(p.feedback+.25f*p.extras[3],-.9f,.9f);
                outL+=voices[5][i].tap(0,l,tunedDelay[i],resonant);
                outR+=voices[5][i].tap(1,r,tunedDelay[i],resonant);
            }
            return {saturate(outL/n),saturate(outR/n)};
        }
        const float instant=mode==1?std::min(1.f,.5f*(std::abs(l)+std::abs(r))):0.f;
        const float env=quality<=0.f?instant:instant+quality*(flangerEnvelope-instant);
        const float travel=.25f+1.45f*bound(p.extras[0]);
        const float baseMs=.16f+3.4f*bound(p.delay)+1.8f*bound(p.extras[2]);
        const float sweepMs=(.12f+3.9f*bound(p.depth))*travel;
        const float follow=1.8f*env*bound(p.extras[3]);
        Controls coloured=p;
        coloured.tone=bound(p.tone+(p.extras[1]-.5f)*.40f);
        const float cleanTone=matchedTone>=0.f?matchedTone:.035f+.86f*bound(p.tone);
        const float feedbackGoal=bound(p.feedback,-.9f,.9f);
        const double dimensionBase=11.+18.*bound(p.delay);
        const double dimensionMotion=(.18+1.8*bound(p.depth))*(.6+.4*bound(p.extras[0]));
        for(int i=0;i<n;++i) {
            auto& v=voices[size_t(mode)][size_t(i)];
            if(mode==1) { // FLANGER: short comb with controllable stereo phase
                const float phaseOffset=float(i)*bound(p.spread)/float(n);
                const float a=mod(phaseOffset);
                const float b=mod(phaseOffset+.04f+.35f*bound(p.spread));
                const double dL=sr*.001*(baseMs+.5f*sweepMs*(1.f+a)+follow);
                const double dR=sr*.001*(baseMs+.5f*sweepMs*(1.f+b)+follow);
                outL+=v.tap(0,l,dL,coloured,true,matchedTone,matchedDc);
                outR+=v.tap(1,r,dR,coloured,true,matchedTone,matchedDc);
            } else if(mode==7) { // DIMENSION: slow short-delay stereo doubling
                const float location=n>1 ? float(i)/float(n-1) : .5f;
                const double offset=double(i)/double(n);
                const double waveL=wave(.52,offset);
                const double waveR=quality<=0.f?motionSine->sample(cycle*.58+offset+.33):wave(.58,offset+.33);
                const double base=dimensionBase;
                const double motion=dimensionMotion;
                const double separation=5.*bound(p.spread)*location*bound(p.extras[1]);
                const float dl=v.tapPrepared<true>(0,l,sr*.001*(base+motion*waveL+separation),cleanTone,feedbackGoal,matchedDc);
                const float dr=v.tapPrepared<true>(1,r,sr*.001*(base+motion*waveR-separation),cleanTone,feedbackGoal,matchedDc);
                const float tone=matchedDimensionTone;
                v.air[0]+=tone*(dl-v.air[0]);
                v.air[1]+=tone*(dr-v.air[1]);
                const float pan=(location-.5f)*bound(p.extras[3])*.55f;
                const float move=quality<=0.f?0.f:.23f*bound(p.extras[3])*bound(p.depth)*float(wave(.17,offset));
                const auto gains=movingPan(pan,move,quality);
                outL+=v.air[0]*gains[0];
                outR+=v.air[1]*gains[1];
            } else { // ORBIT: amplitude / ITD / air-distance approximation.
                // Keep the approved legacy geometry exactly at quality=0.
                const float radius=.25f+.75f*bound(p.extras[0]);
                double d=0.,itd=0.;
                float gainL=0.f,gainR=0.f,coeff=0.f,coeffR=0.f,distanceGain=0.f;
                if(quality<1.f) {
                    const float angle=float(2*pi*(cycle+double(i)/n*p.spread));
                    const float x=std::cos(angle),y=std::sin(angle)*(1.f-.6f*bound(p.extras[1]));
                    d=sr*.001*(3.+6.*radius);
                    itd=sr*.001*(.2+.9*bound(p.cross))*radius*x;
                    gainL=1-.45f*x;gainR=1+.45f*x;
                    coeff=.15f+.7f*(1-bound(p.extras[2])*.6f);
                    distanceGain=.9f+.1f*y;coeffR=coeff;
                }
                if(quality>0.f) {
                    // Cluster the orbiting voices rather than distribute an
                    // entire ring: otherwise high Order cancels pan motion.
                    const double location=n>1?double(i)/double(n-1)-.5:0.;
                    const auto motion=motionSine->sinCos(cycle+location*.16*bound(p.spread));
                    const float side=float(motion[1]),front=float(motion[0])*(1.f-.6f*bound(p.extras[1]));
                    const float depth=bound(p.depth);
                    // Finite-slope eased depth: stronger movement at ordinary
                    // factory settings, exactly zero at zero depth.
                    const float pan=.98f*side*(1.f-(1.f-depth)*(1.f-depth)*(1.f-depth)*(1.f-depth));
                    const float newL=std::sqrt(1.f-pan),newR=std::sqrt(1.f+pan);
                    // Interaural delay plus gently changing distance (Doppler).
                    const double centre=sr*.001*(3.+6.*radius+6.*bound(p.delay)-2.0*radius*depth*front);
                    const double ear=sr*.001*(.12+.54*bound(p.cross))*radius*depth*side;
                    // Far ear and rear hemisphere lose high frequencies.
                    const float shadow=bound(p.extras[2])*depth;
                    const auto air=[&](float farEar) noexcept {
                        const float cut=16000.f/(1.f+shadow*(2.4f*(1.f-front)*.5f+2.2f*farEar));
                        const double omega=2*pi*cut/sr;
                        return float(omega/(1.+omega));
                    };
                    const float newDistance=.9f+.1f*radius*depth*front;
                    const float newCoeffR=air(std::max(0.f,-side)),newCoeff=air(std::max(0.f,side));
                    if(quality>=1.f) {
                        d=centre;itd=ear;gainL=newL;gainR=newR;
                        coeffR=newCoeffR;coeff=newCoeff;distanceGain=newDistance;
                    } else {
                        d+=quality*(centre-d);itd+=quality*(ear-itd);
                        gainL+=quality*(newL-gainL);gainR+=quality*(newR-gainR);
                        coeffR+=quality*(newCoeffR-coeffR);coeff+=quality*(newCoeff-coeff);
                        distanceGain+=quality*(newDistance-distanceGain);
                    }
                }
                // Keep each source channel independent. Summing L+R before
                // orbiting erased anti-phase stereo and could go completely silent.
                const float a=(quality>=1.f?v.tapPrepared<true>(0,l,d+itd,cleanTone,feedbackGoal,.995f):v.tap(0,l,d+itd,p,quality))*gainL;
                const float b=(quality>=1.f?v.tapPrepared<true>(1,r,d-itd,cleanTone,feedbackGoal,.995f):v.tap(1,r,d-itd,p,quality))*gainR;
                v.air[0]+=coeff*(a-v.air[0]);v.air[1]+=coeffR*(b-v.air[1]);
                outL+=v.air[0]*distanceGain;outR+=v.air[1]*distanceGain;
            }
        }
        // Only the four current non-Orbit delay modes use the cleaner knee.
        // Orbit's previously approved sound and old saved modes stay unchanged.
        if(mode==4) {
            const float l=outL/n,r=outR/n;
            if(quality<=0.f)return {saturate(l),saturate(r)};
            if(quality>=1.f)return {transparentWet(l),transparentWet(r)};
            const float a=saturate(l),b=saturate(r);
            return {a+quality*(transparentWet(l)-a),b+quality*(transparentWet(r)-b)};
        }
        return {transparentWet(outL/n),transparentWet(outR/n)};
    }
private:
    unsigned random() noexcept{rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
    std::array<float,2> processReverse(float l,float r,const Controls&p,int n) noexcept {
        const int duration=std::clamp(int(sr*.001*(30.+370.*p.extras[0])),32,int(sr*.40));
        const float overlap=1.f+7.f*bound(p.extras[1]);
        const int period=std::max(16,int(duration/(overlap*n*(.6f+2.f*p.speed))));
        if(++grainClock>=period) {
            grainClock=0;
            for(auto& g:grains)if(!g.active){
                g.active=true;g.age=0;g.duration=duration;g.voice=int(random()%unsigned(n));
                const double jitter=double(int(random()%2001)-1000)/1000.;
                g.start=std::max(4.,sr*.001*(20.+160.*p.delay)+jitter*.1*sr*p.extras[2]);
                break;
            }
        }
        float a=0,b=0,weight=0;
        for(auto& g:grains)if(g.active) {
            if(g.age>=g.duration){g.active=false;continue;}
            const float t=float(g.age)/g.duration;
            // Hann interpolation is bandlimited enough for a control envelope.
            // Lookup avoids up to 32 cos() calls per audio sample.
            const float position=t*float(reverseWindow.size()-1u);
            const auto index=std::min(size_t(position),reverseWindow.size()-2u);
            const float blend=position-float(index);
            const float window=reverseWindow[index]+
                blend*(reverseWindow[index+1u]-reverseWindow[index]);
            const double d=g.start+2.0*g.age;
            const float pan=(g.voice%2==0?.3f:-.3f);
            const float shimmer=bound(p.extras[3]);
            const float dl=reverse[0].read(d),dr=reverse[1].read(d);
            const float octaveL=reverse[0].read(g.start+3.0*g.age);
            const float octaveR=reverse[1].read(g.start+3.0*g.age);
            a+=window*(dl*(1-shimmer)+octaveL*shimmer)*(1-pan);
            b+=window*(dr*(1-shimmer)+octaveR*shimmer)*(1+pan);
            weight+=window;++g.age;
        }
        if(weight>.1f){a/=weight;b/=weight;}
        reverse[0].write(saturate(l+a*p.feedback*.15f));
        reverse[1].write(saturate(r+b*p.feedback*.15f));
        return {saturate(a),saturate(b)};
    }
    double sr=48000;
    RateMatchedPole rateMatched;
    const MotionSine* motionSine=&MotionSine::shared();
    std::array<std::array<Voice,8>,8> voices{};
    std::array<Delay,2> reverse{};
    std::array<std::array<Biquad,5>,2> formants{};
    std::array<Grain,32> grains{};
    std::array<float,2049> reverseWindow{};
    std::array<double,8> keyFrequencies{};
    double cachedSpread=-1.,tunedRatio=1.;
    int keyCacheRoot=-1,keyCacheScale=-1;
    struct LfoCache {float speed=0.f;bool sync=false,valid=false;double bpm=0.,hz=0.;};
    std::array<LfoCache,8> lfoCache{};
    std::array<double,8> phase{},continuousPhase{};
    float flangerEnvelope=0.f;
    std::array<double,8> tunedDelay{};
    std::array<unsigned,8> samples{};
    int grainClock=0;uint32_t rng=0xFA11B00Du;
};
} // namespace skellflang
