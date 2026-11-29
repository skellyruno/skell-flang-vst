#pragma once
#include "NativeFlanger/Flanger.h"
#include "NativeLayerMix.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace skellflang {
class NativeFlangerPath final {
public:
    using State=skelly::flangerfx::State;
    inline static constexpr auto defaults=skelly::flangerfx::defaults;
    inline static constexpr auto maximum=skelly::flangerfx::rawMax;
    inline static constexpr std::array<const char*,12> ids{{"flangerDelay","flangerDepth","flangerRate","flangerPhase","flangerDamp","flangerShape","flangerFeed","flangerInvertFeed","flangerInvertWet","flangerDry","flangerWet","flangerCross"}};
    inline static constexpr std::array<int,8> lanes{{0,1,2,3,4,11,9,10}};
    inline static constexpr std::array<int,4> macros{{5,6,7,8}};
    inline static constexpr std::array<const char*,12> shortNames{{"DELAY","DEPTH","RATE","PHASE","DAMP","SHAPE","FEED","INV FB","INV WET","DRY","WET","CROSS"}};
    static constexpr int chunkSize=512;
    // One-time approximate migration of unpublished generic Flanger states.
    // Convert physical delay/rate laws, retaining polarity and mix; the old
    // multi-voice algorithm cannot be sample-identical to this native engine.
    static State migrate(float depth,float speed,float delay,float spread,float cross,float dry,float wet,float feed,float tone,float sweep,float manual,float shape) noexcept {
        const auto unit=[](float x){return std::clamp(std::isfinite(x)?x:0.f,0.f,1.f);};
        const auto invertLaw=[&](float x,float k){x=unit(x);return unit(x/(1.f+k-k*x));};
        const auto integer=[&](float x,int max){return int(std::lround(unit(x)*max));};
        const float base=.16f+3.4f*unit(delay)+1.8f*unit(manual);
        const float travel=(.12f+3.9f*unit(depth))*(.25f+1.45f*unit(sweep));
        return {integer(invertLaw(base/20.f,-.8f),maximum[0]),integer(invertLaw(travel/20.f,-.8f),maximum[1]),
                integer(invertLaw(.04f*std::exp2(7.f*unit(speed))/5.f,-.9f),maximum[2]),integer(.04f+.35f*unit(spread),maximum[3]),
                integer(1.f-unit(tone),maximum[4]),integer(shape,maximum[5]),integer(std::abs(feed)/.98f,maximum[6]),feed<0?1024:0,0,
                integer(std::pow(unit(dry),1.5f),maximum[9]),integer(std::pow(unit(wet),1.5f)*(1-unit(cross)),maximum[10]),integer(std::pow(unit(wet),1.5f)*unit(cross),maximum[11])};
    }
    static bool valid(const State& s) noexcept {for(size_t k=0;k<s.size();++k)if(s[k]<0||s[k]>maximum[k])return false;return true;}
    bool prepare(double sr,const State& s,bool active) {
        ready=false;validCount=0;target=false;position=0;
        if(!std::isfinite(sr)||sr<8000||sr>384000||!valid(s))return false;
        engine.prepare(int(std::lround(sr)));engine.load(s);engine.enable();
        duration=std::max(1,int(std::lround(sr*.020)));current=desired=initial=s;elapsed=duration;clock=0;ready=true;target=active;position=active?duration:0;return true;
    }
    void reset() noexcept {if(ready){for(size_t k=0;k<current.size();++k)if(engine.param(int(k))!=desired[k])engine.setParam(int(k),desired[k]);engine.enable();current=initial=desired;elapsed=duration;clock=0;}validCount=0;}
    void beginBlock(bool active,const State& s) noexcept {
        if(!ready||!valid(s))return;
        if(active&&!target&&position==0){desired=s;reset();}
        if(active&&s!=desired){initial=current;desired=s;elapsed=0;}
        target=active;
    }
    void renderChunk(const float* l,const float* r,int n) noexcept {
        validCount=0;if(!ready||(!target&&position==0)||!l||n<=0||n>chunkSize)return;
        for(int i=0;i<n;++i){scratch[2*i]=clean(l[i]);scratch[2*i+1]=clean(r?r[i]:l[i]);}
        int off=0;while(off<n){if(clock==0)update();int count=(current==desired)?n-off:std::min(n-off,32-clock);engine.render(scratch.data()+2*off,scratch.data()+2*off,count);elapsed=std::min(duration,elapsed+count);clock=(clock+count)%32;off+=count;}
        validCount=n;
    }
    std::array<float,2> blend(int i,float a,float b,float rackL,float rackR,float dryL,float dryR,float output,float power,float fraction) noexcept {
        if(!ready)return replaceNativeLayer({rackL,rackR},{dryL,dryR},{a*(1-power)+power*output*a,b*(1-power)+power*output*b},fraction,1.f);
        if(i<0||i>=validCount)return {rackL,rackR};
        position=target?std::min(duration,position+1):std::max(0,position-1);
        if(power<=0||fraction<=0)return {rackL,rackR};
        return replaceNativeLayer({rackL,rackR},{dryL,dryR},{a*(1-power)+power*output*clean(scratch[2*i]),b*(1-power)+power*output*clean(scratch[2*i+1])},fraction,float(position)/float(duration));
    }
private:
    static float clean(float x) noexcept {return std::isfinite(x)&&std::abs(x)>=1e-30f?x:0.f;}
    void update() noexcept {
        if(current==desired)return;
        const double t=double(elapsed)/duration;
        for(size_t k=0;k<current.size();++k){
            // Wave table recalculation is costly. Shape and polarity switches
            // update once per edit; other raw controls slew on a sample clock.
            const int v=(k==5||k==7||k==8)?desired[k]:int(std::lround(initial[k]+t*(desired[k]-initial[k])));
            if(v!=current[k]){engine.setParam(int(k),v);current[k]=v;}
        }
    }
    skelly::flangerfx::Engine engine;
    State current=defaults,desired=defaults,initial=defaults;
    std::array<float,chunkSize*2> scratch{};
    bool ready=false,target=false;int duration=1,position=0,elapsed=1,clock=0,validCount=0;
};
}
