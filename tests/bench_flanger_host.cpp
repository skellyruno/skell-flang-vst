#include "PluginProcessor.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <vector>
#include <memory>
#include <iomanip>
#include <fstream>
juce::AudioProcessor* JUCE_CALLTYPE createBaselineProcessor();
void set(juce::AudioProcessor& p,const char* id,float value){for(auto* x:p.getParameters())if(auto* q=dynamic_cast<juce::RangedAudioParameter*>(x))if(q->getParameterID()==id){q->setValueNotifyingHost(q->convertTo0to1(value));return;}throw std::runtime_error(id);}
struct Stats{double mean,p99,max;int misses;};
Stats run(juce::AudioProcessor& p,int rate,int block,int layers,int voices,const std::vector<float>& input){
    set(p,"layerMode",1);set(p,"mode",1);set(p,"order",float(voices));
    for(const auto* id:{"layerChorus","layerFlangus","layerOrbit","layerDimension"})set(p,id,layers==5?1.f:0.f);
    set(p,"layerFlanger",1);p.prepareToPlay(rate,block);
    juce::AudioBuffer<float> b(2,block);juce::MidiBuffer midi;
    std::vector<double> times;times.reserve(4000);float sink=0;int misses=0;
    const int count=std::max(1000,rate*2/block);int off=0;
    for(int k=-100;k<count;++k){for(int i=0;i<block;++i){b.setSample(0,i,input[(2*(off+i))%input.size()]);b.setSample(1,i,input[(2*(off+i)+1)%input.size()]);}off+=block;
        auto t=std::chrono::steady_clock::now();p.processBlock(b,midi);double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count();
        for(int ch=0;ch<2;++ch)for(int i=0;i<block;++i){float v=b.getSample(ch,i);if(!std::isfinite(v))throw std::runtime_error("nonfinite");sink+=std::abs(v);}
        if(k>=0){times.push_back(us);if(us>1e6*block/rate)++misses;}}
    if(sink==0||p.getLatencySamples()!=0)throw std::runtime_error("invalid audio or PDC");
    double mean=0;for(double x:times)mean+=x;mean/=times.size();std::sort(times.begin(),times.end());return {mean,times[size_t(.99*(times.size()-1))],times.back(),misses};
}
int main(int argc,char** argv){juce::ScopedJuceInitialiser_GUI init;std::vector<float> input(96000);for(size_t i=0;i<input.size();++i)input[i]=.18f*std::sin(i*.015f)+.07f*std::sin(i*.073f);if(argc>1){std::ifstream f(argv[1],std::ios::binary|std::ios::ate);if(!f) return 2;input.resize(size_t(f.tellg())/4);f.seekg(0);f.read((char*)input.data(),input.size()*4);}
    if(argc==3){
        auto render=[&](juce::AudioProcessor& p,const std::string& name,int layers){
            set(p,"layerMode",1);set(p,"mode",1);set(p,"order",3);
            for(auto id:{"layerChorus","layerFlangus","layerOrbit","layerDimension"})set(p,id,layers==5?1.f:0.f);
            set(p,"layerFlanger",1);p.prepareToPlay(48000,64);juce::MidiBuffer midi;
            std::vector<float> result(input.size());
            for(size_t pos=0;pos<input.size()/2;pos+=64){int n=int(std::min<size_t>(64,input.size()/2-pos));juce::AudioBuffer<float> b(2,n);for(int i=0;i<n;++i)for(int ch=0;ch<2;++ch)b.setSample(ch,i,input[2*(pos+i)+ch]);p.processBlock(b,midi);for(int i=0;i<n;++i)for(int ch=0;ch<2;++ch){auto v=b.getSample(ch,i);if(!std::isfinite(v))throw std::runtime_error("nonfinite");result[2*(pos+i)+ch]=v;}}
            std::ofstream f(std::string(argv[2])+name,std::ios::binary);f.write(reinterpret_cast<const char*>(result.data()),result.size()*sizeof(float));if(!f)throw std::runtime_error("write failed");
        };
        for(int layers:{1,5}){std::unique_ptr<juce::AudioProcessor> old(createBaselineProcessor()),now(new SkellFlangAudioProcessor);render(*old,"old-"+std::to_string(layers)+".f32",layers);render(*now,"new-"+std::to_string(layers)+".f32",layers);}return 0;
    }
    std::cout<<"rate,block,layers,voices,trial,old_mean_us,new_mean_us,old_p99_us,new_p99_us,old_max_us,new_max_us,old_misses,new_misses\n";
    for(int rate:{48000,96000,192000})for(int block:{64,256})for(int layers:{1,5})for(int voices:{3,8})for(int trial=0;trial<3;++trial){std::unique_ptr<juce::AudioProcessor> old(createBaselineProcessor()),now(new SkellFlangAudioProcessor);Stats a{},b{};if(trial%2){b=run(*now,rate,block,layers,voices,input);a=run(*old,rate,block,layers,voices,input);}else{a=run(*old,rate,block,layers,voices,input);b=run(*now,rate,block,layers,voices,input);}std::cout<<rate<<','<<block<<','<<layers<<','<<voices<<','<<trial<<','<<a.mean<<','<<b.mean<<','<<a.p99<<','<<b.p99<<','<<a.max<<','<<b.max<<','<<a.misses<<','<<b.misses<<std::endl;}
}
