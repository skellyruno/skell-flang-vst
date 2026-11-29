#include "../Source/FlangDSP.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <limits>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);std::abort();}}while(false)
namespace {
// Original four independent ring reads; clearing physically fills every sample.
class ReferenceDelay {
public:
    explicit ReferenceDelay(size_t size):data(size,0.f){}
    void clear(){std::fill(data.begin(),data.end(),0.f);head=0;}
    void write(float x){data[head]=std::isfinite(x)?std::clamp(x,-2.f,2.f):0.f;if(++head==data.size())head=0;}
    float read(double samples)const{
        const double d=std::clamp(std::isfinite(samples)?samples:3.,3.,double(data.size()-4));
        const int idx=int(d);const float t=float(d-idx);
        const auto at=[&](int lag){int index=int(head)-lag;if(index<0)index+=int(data.size());return data[size_t(index)];};
        const float a=at(idx-1),b=at(idx),c=at(idx+1),e=at(idx+2);
        const float m0=.5f*(c-a),m1=.5f*(e-b),t2=t*t,t3=t2*t;
        return (2*t3-3*t2+1)*b+(t3-2*t2+t)*m0+(-2*t3+3*t2)*c+(t3-t2)*m1;
    }
private:std::vector<float> data;size_t head=0;
};
void same(const skellflang::Controls& a,const skellflang::Controls& b){
    CHECK(a.depth==b.depth&&a.speed==b.speed&&a.delay==b.delay&&a.spread==b.spread&&a.cross==b.cross);
    CHECK(a.feedback==b.feedback&&a.tone==b.tone&&a.motionQuality==b.motionQuality);
    for(int k=0;k<4;++k)CHECK(a.extras[k]==b.extras[k]);
    CHECK(a.mode==b.mode&&a.order==b.order&&a.shape==b.shape&&a.root==b.root&&a.scale==b.scale&&a.tuneSource==b.tuneSource);
    CHECK(a.pitch==b.pitch&&a.confidence==b.confidence&&a.bpm==b.bpm&&a.sync==b.sync);
}
}
int main(){
    // Dense, signed curve verification; original curve remains outside the
    // small-signal range. This test uses release-safe assertions.
    float maxCurveError=0.f,previous=-2.f;
    for(int k=-500000;k<=500000;++k){
        const float x=float(k)/1000000.f;
        const float actual=skellflang::feedbackSaturate(x),expected=skellflang::saturate(x);
        const float error=std::abs(actual-expected);
        maxCurveError=std::max(maxCurveError,error);
        CHECK(error<=3.e-8f&&actual>=previous);
        if(std::abs(x)>.25f)CHECK(actual==expected);
        previous=actual;
    }
    for(float x:{-8.f,-1.f,0.f,1.f,8.f,std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()})
        CHECK(skellflang::feedbackSaturate(x)==skellflang::saturate(x));
    const float edge=.25f;
    for(float x:{std::nextafter(edge,0.f),edge,std::nextafter(edge,1.f)}){
        CHECK(std::abs(skellflang::feedbackSaturate(x)-skellflang::saturate(x))<=3.e-8f);
        CHECK(skellflang::feedbackSaturate(-x)==-skellflang::feedbackSaturate(x));
    }
    std::printf("Feedback curve max error %.9g across 1000001 points\n",double(maxCurveError));
    for(int rate:{44100,48000,96000,192000}){
        skellflang::Delay candidate;candidate.prepare(rate,.08);
        ReferenceDelay old(size_t(std::ceil(rate*.08))+12u);std::uint32_t rng=421;
        for(int i=0;i<rate*2;++i){
            if(i%13719==0){old.clear();candidate.clear();}
            rng=1664525u*rng+1013904223u;
            const double d=3.+double(rng%uint32_t(rate*.08))*.999;
            CHECK(old.read(d)==candidate.read(d));
            const float x=float(int(rng>>8)%65536-32768)/32768.f;
            old.write(x);candidate.write(x);
        }
        skellflang::ControlSmoother normal,fast;normal.prepare(rate);fast.prepare(rate);
        skellflang::Controls target;
        for(int block=0;block<2400;++block){
            if(block%200==100){target.depth=.77f;target.feedback=-.6f;target.motionQuality=1.f;target.extras[2]=.87f;target.speed=.75f;}
            if(block%200==0){target.depth=.15f;target.feedback=.63f;target.motionQuality=0.f;target.extras[2]=.03f;target.speed=.2f;}
            target.order=block%8+1;target.shape=block%5;target.sync=block%2==0;target.bpm=90.+(block%70);
            fast.beginConstantBlock();
            for(int i=0;i<1+(block%257);++i)same(normal.next(target),fast.nextConstantBlock(target));
        }
    }
    std::puts("Four rates: exact delay/reset/wrap and constant-block smoothing vs reference");
}
