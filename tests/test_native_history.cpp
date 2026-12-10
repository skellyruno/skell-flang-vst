#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#define skell skell_reference
#include "reference/FlangusFastDist.h"
#undef skell
#include "core/FlangusFastDist.h"
extern unsigned countAllocations();
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"line %d %s\n",__LINE__,#x);std::abort();}}while(false)
int main(){
    for(int rate:{32000,44100,48000,96000,192000})for(bool ramp:{false,true}){
        skell_reference::flangusfx::Engine a;skell::flangusfx::Engine b;
        a.prepare(rate);b.prepare(rate);a.setBlockSize(512);b.setBlockSize(512);
        a.setDeterministicGainRamp(ramp);b.setDeterministicGainRamp(ramp);a.flush();b.flush();
        std::array<float,8192> x{},y{};std::uint32_t seed=187;unsigned cursor=0;
        const unsigned allocations=countAllocations();
        for(int round=0;round<1200;++round){
            seed=1664525u*seed+1013904223u;const int n=round%97==0?4096:1+int(seed%512);
            if(round%43==0){a.flush();b.flush();}
            if(round%7==0){
                // Use high bits for parameter selection: low bits of the LCG
                // cycle predictably; all 8 controls must be exercised.
                const int k=int((seed>>24)%8);const int lo=skell::flangusfx::rawMin[k],hi=skell::flangusfx::rawMax[k];
                const int v=lo+int((seed>>8)%unsigned(hi-lo+1));a.setParam(k,v);b.setParam(k,v);
            }
            if(round%311==0){auto s=skell::flangusfx::defaults;s[0]=9;s[1]=1024;s[3]=128;s[4]=128;a.load(s);b.load(s);}
            if(round%151==0){int block=32<<int(seed%5);a.setBlockSize(block);b.setBlockSize(block);}
            for(int i=0;i<2*n;++i){const double t=double(cursor++);const float v=round%29==0?0.f:float(.23*std::sin(t*.017)+.11*std::cos(t*.059));x[i]=y[i]=v;}
            a.render(x.data(),x.data(),n);b.render(y.data(),y.data(),n);
            for(int i=0;i<2*n;++i)CHECK(std::isfinite(x[i])&&std::isfinite(y[i])&&x[i]==y[i]);
        }
        CHECK(countAllocations()==allocations);
        std::printf("%d Hz, gain ramp %d: original/RT sample-exact; 1200 blocks, no allocations\n",rate,int(ramp));
    }
}
