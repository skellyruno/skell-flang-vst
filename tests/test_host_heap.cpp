#include "PluginProcessor.h"
#include "heap_probe.h"
#include <iostream>
#include <cmath>
#include <limits>
#include <stdexcept>
void set(SkellFlangAudioProcessor& p,const char* id,float v){auto* q=p.parameters.getParameter(id);if(!q)throw std::runtime_error(id);q->setValueNotifyingHost(q->convertTo0to1(v));}
int main(){try{
    juce::ScopedJuceInitialiser_GUI gui;
    if(!heapProbe::selfTest())throw std::runtime_error("C heap probe positive control failed");
    std::cout<<"Heap probe positive controls passed (malloc/calloc/realloc/reallocarray/memalign/aligned_alloc/posix_memalign/valloc/pvalloc/aligned new and free)\n";
    unsigned callbacks=0,resets=0;
    for(int rate:{32000,44100,48000,96000,192000})for(int channels:{1,2}){
        SkellFlangAudioProcessor p;
        juce::AudioProcessor::BusesLayout layout;layout.inputBuses.add(channels==1?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo());layout.outputBuses=layout.inputBuses;
        if(!p.setBusesLayout(layout))throw std::runtime_error("layout");
        p.prepareToPlay(rate,2048);juce::MidiBuffer midi;juce::AudioBuffer<float> b(channels,2048);
        for(int k=0;k<560;++k){
            const int n=std::array<int,8>{1,17,64,128,257,511,1024,2048}[k%8];b.setSize(channels,n,false,false,true);
            const int phase=(k/28)%10;set(p,"layerMode",phase<7?1.f:0.f);set(p,"mode",float((k/28)%8));set(p,"morphTarget",float((k/28+1)%8));set(p,"morph",phase>=7?.65f:0.f);
            for(int j=0;j<5;++j)set(p,SkellFlangAudioProcessor::layerParameterIDs[j],phase==0?0.f:phase==1||phase==2?1.f:float(j==(phase-3)%5));
            set(p,"power",k%41<37?1.f:0.f);set(p,"order",8);set(p,"depth",(k%11)/10.f);set(p,"speed",(k%17)/16.f);set(p,"flangerShape",float((k*51)%4097));set(p,"enhancedMotion",float(k%2));
            for(int ch=0;ch<channels;++ch)for(int i=0;i<n;++i)b.setSample(ch,i,.18f*std::sin((k*2048+i+ch*29)*.017));
            if(k%79==0)b.setSample(0,0,std::numeric_limits<float>::quiet_NaN());
            heapProbe::start();if(k%53==0){p.reset();++resets;}p.processBlock(b,midi);const auto result=heapProbe::stop();
            if(result.allocations||result.frees){std::cerr<<rate<<" Hz channels "<<channels<<" block "<<k<<" heap calls: "<<result.allocations<<" alloc / "<<result.frees<<" free\n";return 1;}
            for(int ch=0;ch<channels;++ch)for(int i=0;i<n;++i)if(!std::isfinite(b.getSample(ch,i)))throw std::runtime_error("nonfinite output");
            ++callbacks;
        }
        p.releaseResources();std::cout<<rate<<" Hz / "<<channels<<" ch: 560 callbacks, no detected heap operations\n";
    }
    std::cout<<callbacks<<" callbacks / "<<resets<<" resets, zero probed C heap calls\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
