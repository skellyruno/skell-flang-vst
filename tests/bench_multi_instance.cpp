#include "PluginProcessor.h"
#include <chrono>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>
#include <stdexcept>
#include <fstream>
#include <thread>
#if JUCE_LINUX
#include <time.h>

#endif
extern unsigned countAllocations();
namespace {
using Clock=std::chrono::steady_clock;
double threadSeconds(){
#if JUCE_LINUX
    timespec t{}; if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)==0)return double(t.tv_sec)+double(t.tv_nsec)*1e-9;

#endif
    return -1.;
}
void set(SkellFlangAudioProcessor& p,const char* id,float v){auto* q=p.parameters.getParameter(id);if(!q)throw std::runtime_error(id);q->setValueNotifyingHost(q->convertTo0to1(v));}
double percentile(std::vector<double> v,double p){if(v.empty())return -1.;std::sort(v.begin(),v.end());return v[size_t(p*(v.size()-1))];}
}
int main(int argc,char** argv){try{
    juce::ScopedJuceInitialiser_GUI gui;
    const bool quick=argc>1&&std::string(argv[1])=="--quick";
    const bool sustain=argc>1&&std::string(argv[1])=="--sustain";
    const bool paced=argc>1&&std::string(argv[1])=="--paced";
    const bool isolated=argc>1&&std::string(argv[1])=="--isolated";
    const int onlyRate=argc>3?std::stoi(argv[3]):0, onlyBlock=argc>4?std::stoi(argv[4]):0;
    const int seconds=argc>5?std::stoi(argv[5]):10;
    if(seconds<1||seconds>600)throw std::runtime_error("Duration must be 1..600 seconds");
    if(argc>1&&!quick&&!sustain&&!paced&&!isolated&&std::string(argv[1])!="--matrix")throw std::runtime_error("Use --quick, --matrix, --sustain, --paced or --isolated [stereo-f32-input; {rate} substituted] [rate filter] [block filter] [duration seconds]");
    std::vector<float> input(2*65536);for(size_t k=0;k<input.size();++k)input[k]=.17f*std::sin(k*.014)+.09f*std::sin(k*.043);
    auto loadInput=[&](int rate){if(argc>2){std::string path=argv[2];if(auto pos=path.find("{rate}");pos!=std::string::npos)path.replace(pos,6,std::to_string(rate));std::ifstream f(path,std::ios::binary|std::ios::ate);if(!f||f.tellg()<=0||f.tellg()%8!=0)throw std::runtime_error("invalid input");input.resize(size_t(f.tellg())/4);f.seekg(0);f.read(reinterpret_cast<char*>(input.data()),input.size()*4);if(!f)throw std::runtime_error("input read");}};
    std::cout<<"rate,block,instances,voices,scenario,callbacks,wall_p50_pct,wall_p99_pct,wall_max_pct,cpu_p50_pct,cpu_p99_pct,cpu_max_pct,wall_misses,cpu_misses,wall_only,unclassified,peak,scheduled_misses,start_late_p99_pct,transition_misses,steady_misses,transition_callbacks,steady_callbacks,transition_cpu_p99_pct,steady_cpu_p99_pct,edit_callbacks,edit_cpu_p99_pct\n";
    for(int rate:{48000,96000,192000})for(int block:{64,256})for(int instances:{1,2,4,8})for(int voices:{3,8})for(int scenario:{0,1}){
        if((onlyRate&&rate!=onlyRate)||(onlyBlock&&block!=onlyBlock))continue;
        if(quick&&(block!=64||voices!=8||scenario!=1))continue;
        if((sustain||paced||isolated)&&(instances!=384000/rate||voices!=8||scenario!=1))continue;
        loadInput(rate);
        // Fixed sample-time cadence for independent transition/settled buckets.
        // Keep the earlier rapid-switch workload intact for paired comparisons.
        const int editPeriod=isolated?std::max(1,int(std::lround(.100*rate/block))):47;
        const int transitionWindow=int(std::ceil(.045*rate/block));
        std::vector<std::unique_ptr<SkellFlangAudioProcessor>> ps;
        std::vector<juce::AudioBuffer<float>> buffers;
        for(int i=0;i<instances;++i){auto p=std::make_unique<SkellFlangAudioProcessor>();p->applyFactoryPreset(0);set(*p,"order",float(voices));if(isolated)set(*p,"skellyRawOrder",float(voices));for(auto id:SkellFlangAudioProcessor::layerParameterIDs)set(*p,id,1.f);p->prepareToPlay(rate,block);if(p->getLatencySamples()!=0)throw std::runtime_error("nonzero PDC");ps.push_back(std::move(p));buffers.emplace_back(2,block);}
        juce::MidiBuffer midi;std::vector<double> wall,cpu;const int count=paced?3*rate/block:(sustain||isolated)?seconds*rate/block:quick?240:std::max(300,rate/4/block);wall.reserve(count);cpu.reserve(count);int misses=0,cpuMisses=0,wallOnly=0,unclassified=0;float peak=0;
        int scheduledMisses=0,transitionMisses=0,steadyMisses=0,transitionCallbacks=0,steadyCallbacks=0,editCallbacks=0;
        std::vector<double> transitionCpu,steadyCpu,editCpu;transitionCpu.reserve(count);steadyCpu.reserve(count);editCpu.reserve(count);std::vector<double> lateness;lateness.reserve(count);
        const auto period=std::chrono::duration<double>(double(block)/rate);Clock::time_point epoch;
        for(int k=-64;k<count;++k){
            if(scenario&&k>=0&&k%editPeriod==0)for(auto& p:ps){const int step=k/editPeriod;for(size_t i=0;i<5;++i)set(*p,SkellFlangAudioProcessor::layerParameterIDs[i],step%3==1&&int(i)==step%5?0.f:1.f);set(*p,"depth",step%2?.82f:.28f);set(*p,"speed",step%2?.55f:.31f);set(*p,"feedback",step%2?.5f:-.28f);set(*p,"flangerShape",float((step%3)*512));}
            for(int j=0;j<instances;++j)for(int i=0;i<block;++i)for(int ch=0;ch<2;++ch)buffers[j].setSample(ch,i,input[(2*(size_t(k+64)*block+i+j*101)+ch)%input.size()]);
            // Real-time paced mode uses absolute deadlines (no cumulative drift).
            // Input/automation work is done before each scheduled start; report
            // both callback duration and arrival-to-finish deadline misses.
            Clock::time_point due{};
            if(paced&&k>=0){if(k==0)epoch=Clock::now()+std::chrono::milliseconds(2);due=epoch+std::chrono::duration_cast<Clock::duration>(period*k);std::this_thread::sleep_until(due);}
            const auto allocations=countAllocations();const auto t=Clock::now();const double c=threadSeconds();for(int j=0;j<instances;++j)ps[j]->processBlock(buffers[j],midi);const double end=threadSeconds();const auto finish=Clock::now();const double w=100.*std::chrono::duration<double>(finish-t).count()*rate/block;
            if(paced&&k>=0){lateness.push_back(100.*std::max(0.,std::chrono::duration<double>(t-due).count())*rate/block);if(finish>due+std::chrono::duration_cast<Clock::duration>(period))++scheduledMisses;}
            if(countAllocations()!=allocations)throw std::runtime_error("C++ new allocation inside processor callback");
            const double cp=c>=0&&end>=c?100.*(end-c)*rate/block:-1.;const bool valid=cp>=0&&cp<=w+100.*5e-6*rate/block;
            for(auto& b:buffers)for(int ch=0;ch<2;++ch)for(int i=0;i<block;++i){const float v=b.getSample(ch,i);if(!std::isfinite(v)||std::abs(v)>16.01f)throw std::runtime_error("unsafe output");peak=std::max(peak,std::abs(v));}
            if(k>=0){
                const int sinceEdit=k%editPeriod;
                // This is a conservative requested-edit window (25ms rack +
                // 20ms native fade), not an observation of private DSP state.
                const bool transition=scenario&&sinceEdit<transitionWindow;
                wall.push_back(w);
                if(transition)++transitionCallbacks;else ++steadyCallbacks;
                if(scenario&&sinceEdit==0)++editCallbacks;
                if(valid){cpu.push_back(cp);(transition?transitionCpu:steadyCpu).push_back(cp);if(scenario&&sinceEdit==0)editCpu.push_back(cp);}
                if(w>100){++misses;if(transition)++transitionMisses;else ++steadyMisses;if(!valid)++unclassified;else if(cp>100)++cpuMisses;else ++wallOnly;}
            }
        }
        if(peak<1e-5f)throw std::runtime_error("silent output");
        std::cout<<rate<<','<<block<<','<<instances<<','<<voices<<','<<scenario<<','<<count<<','<<percentile(wall,.5)<<','<<percentile(wall,.99)<<','<<percentile(wall,1)<<','<<percentile(cpu,.5)<<','<<percentile(cpu,.99)<<','<<percentile(cpu,1)<<','<<misses<<','<<cpuMisses<<','<<wallOnly<<','<<unclassified<<','<<peak<<','<<scheduledMisses<<','<<percentile(lateness,.99)<<','<<transitionMisses<<','<<steadyMisses<<','<<transitionCallbacks<<','<<steadyCallbacks<<','<<percentile(transitionCpu,.99)<<','<<percentile(steadyCpu,.99)<<','<<editCallbacks<<','<<percentile(editCpu,.99)<<std::endl;
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
