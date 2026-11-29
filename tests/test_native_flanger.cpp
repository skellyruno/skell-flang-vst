#include "NativeFlangerPath.h"
#include "FlangerPreset.h"
// Independent original implementation under a separate namespace; the
// header is copied verbatim at configure time to preserve the declaration.
#define skelly reference_skelly
#include "FlangerReference.h"
#undef skelly
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <cmath>
extern unsigned countAllocations();
#define REQUIRE(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);std::abort();}}while(false)
using Path=skellflang::NativeFlangerPath;
int main(){
    const Path::State wobbly{{0,2000,2000,118,0,0,23,1024,1024,3500,3000,2500}};
    std::array<std::uint8_t,52> raw{};raw[0]=1;
    for(size_t k=0;k<wobbly.size();++k)for(int b=0;b<4;++b)raw[4+4*k+b]=std::uint8_t(std::uint32_t(wobbly[k])>>(8*b));
    Path::State decoded{};REQUIRE(skellflang::flangerpreset::decodeRaw(raw.data(),raw.size(),decoded)&&decoded==wobbly);
    raw[0]=2;REQUIRE(!skellflang::flangerpreset::decodeRaw(raw.data(),raw.size(),decoded)&&decoded==wobbly);
    REQUIRE(Path::valid(Path::migrate(.4,.3,.2,.5,.3,.6,.7,-.5,.6,.4,.3,1)));
    for(int rate:{32000,44100,48000,96000,192000}){
        for(auto state:{Path::defaults,wobbly}){
            Path a,b;reference_skelly::flangerfx::Engine reference;reference.prepare(rate);reference.load(state);reference.enable();
            REQUIRE(a.prepare(rate,state,true)&&b.prepare(rate,state,true));
            const int frames=rate;std::vector<float> l(frames),r(frames),inter(2*frames),expected(2*frames),x(2*frames),y(2*frames);
            for(int i=0;i<frames;++i){l[i]=.23f*std::sin(i*.023);r[i]=.13f*std::sin(i*.043);inter[2*i]=l[i];inter[2*i+1]=r[i];}
            const auto alloc=countAllocations();reference.render(inter.data(),expected.data(),frames);
            auto render=[&](Path& path,int block,std::vector<float>& out){for(int off=0;off<frames;){int n=std::min(block,frames-off);path.beginBlock(true,state);path.renderChunk(l.data()+off,r.data()+off,n);for(int k=0;k<n;++k){int i=off+k;auto v=path.blend(k,l[i],r[i],0,0,0,0,1,1,1);out[2*i]=v[0];out[2*i+1]=v[1];}off+=n;}};
            render(a,64,x);render(b,511,y);REQUIRE(countAllocations()==alloc);REQUIRE(x==y&&x==expected);
            a.reset();a.beginBlock(true,state);a.renderChunk(l.data(),r.data(),1);auto bypass=a.blend(0,l[0],r[0],l[0],r[0],l[0],r[0],1,0,1);REQUIRE(bypass[0]==l[0]&&bypass[1]==r[0]);
            // The native share in a two-layer sum replaces just its own dry component.
            a.reset();a.renderChunk(l.data(),r.data(),64);for(int i=0;i<64;++i){float dryL=.7f*l[i],dryR=.7f*r[i];auto mixed=a.blend(i,l[i],r[i],dryL+.1f,dryR-.1f,dryL,dryR,1,1,.5f);REQUIRE(std::abs(mixed[0]-(dryL+.1f+.5f*(expected[2*i]-dryL)))<1e-6f);REQUIRE(std::abs(mixed[1]-(dryR-.1f+.5f*(expected[2*i+1]-dryR)))<1e-6f);}
            REQUIRE(countAllocations()==alloc);
        }
        // Prove exact arithmetic through continuous arbitrary raw shape/parameter edits.
        skelly::flangerfx::Engine optimized;reference_skelly::flangerfx::Engine original;
        optimized.prepare(rate);original.prepare(rate);optimized.enable();original.enable();
        unsigned random=1234567;std::array<float,128> input{},leftOut{},rightOut{};
        const auto editAlloc=countAllocations();
        for(int block=0;block<1200;++block){random=random*1664525u+1013904223u;
            const int param=block%2?5:int((random>>20)%Path::maximum.size());const int raw=int(random%unsigned(Path::maximum[size_t(param)]+1));
            optimized.setParam(param,raw);original.setParam(param,raw);
            if(block%101==0){optimized.enable();original.enable();}
            for(size_t j=0;j<input.size();++j)input[j]=.21f*std::sin((block*128+j)*.037);
            optimized.render(input.data(),leftOut.data(),64);original.render(input.data(),rightOut.data(),64);REQUIRE(leftOut==rightOut);
        }
        REQUIRE(countAllocations()==editAlloc);
        Path a;REQUIRE(a.prepare(rate,Path::defaults,false));std::array<float,512> l{},r{};auto s=Path::defaults;unsigned seed=12;const auto alloc=countAllocations();
        for(int j=0;j<1400;++j){seed=seed*1664525u+1013904223u;auto k=(seed>>24)%s.size();s[k]=int(seed%unsigned(Path::maximum[k]+1));a.beginBlock(j%100<80,s);if(j%97==0)a.reset();const int n=1+int(seed%512);for(int i=0;i<n;++i){l[i]=.21f*std::sin((j*512+i)*.02);r[i]=-.13f*std::sin((j*512+i)*.01);}a.renderChunk(l.data(),j%3?r.data():nullptr,n);for(int i=0;i<n;++i){auto y=a.blend(i,l[i],r[i],l[i],r[i],l[i],r[i],1,1,.5);REQUIRE(std::isfinite(y[0])&&std::isfinite(y[1]));}}
        REQUIRE(countAllocations()==alloc);std::printf("%d Hz: exact solo reference & 64/511 partition, stack mix, bypass/reset, 1400 automation/mono blocks, zero allocations\n",rate);
    }
}
