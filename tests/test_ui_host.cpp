#include "../Source/PluginProcessor.h"
#include "../Source/FLFactoryPresets.h"
#include "../Source/PluginEditor.h"
#include <JuceHeader.h>
#include <SkellCore/HeadlessUIRenderer.h>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <chrono>
#include <vector>
#include <atomic>
#include <algorithm>
#include <fstream>
#include <iterator>
#if JUCE_LINUX
#include <time.h>
#endif

namespace {
// Wall-clock deadlines include descheduling. On Linux, separately measure
// the thread's consumed CPU time (not a Windows real-time performance claim).
double threadCpuSeconds() noexcept {
#if JUCE_LINUX
    timespec ts{};
    if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&ts)==0)return double(ts.tv_sec)+1.e-9*double(ts.tv_nsec);
#endif
    return -1.;
}
void verify(bool ok,const char* message) {
    if(!ok)throw std::runtime_error(message);
}
juce::TextButton* findButton(juce::Component& editor,const juce::String& text) {
    for(int i=0;i<editor.getNumChildComponents();++i)
        if(auto* b=dynamic_cast<juce::TextButton*>(editor.getChildComponent(i)))
            if(b->getButtonText()==text)return b;
    return nullptr;
}
juce::TextButton* byID(juce::Component& editor,const char* id) {
    return dynamic_cast<juce::TextButton*>(editor.findChildWithID(id));
}
void click(juce::TextButton* b,const char* error){
    verify(b!=nullptr && bool(b->onClick),error);
    b->onClick();
}
void doubleClick(juce::TextButton* b,const char* error){
    auto* tab=dynamic_cast<FlangEffectTab*>(b);verify(tab!=nullptr,error);
    tab->invokeGesture(1);tab->invokeGesture(2);
}
}

int main(int argc,char** argv){
    bool full=false,nativeOnly=false,noCapture=false,monitorOnly=false,offscreenAudit=false,menusOnly=false,liveOnly=false,compareOnly=false,desktopInteraction=false;
    std::string compareInput,compareOutput;double compareRate=48000.;
    juce::String capturePath="build/ui-smoke";
    for(int i=1;i<argc;++i){
        const juce::String arg(argv[i]);
        if(arg=="--full")full=true;
        else if(arg=="--audit") {full=true;offscreenAudit=true;}
        else if(arg=="--menus")menusOnly=true;
        else if(arg=="--native")nativeOnly=true;
        else if(arg=="--no-capture")noCapture=true;
        else if(arg=="--monitor")monitorOnly=true;
        else if(arg=="--live")liveOnly=true;
        else if(arg=="--desktop-interaction")desktopInteraction=true;
        else if(arg=="--render-ab"&&i+3<argc){compareOnly=true;compareInput=argv[++i];compareOutput=argv[++i];compareRate=std::stod(argv[++i]);}
        else if(arg=="--output" && i+1<argc)capturePath=argv[++i];
        else {std::cerr<<"Unknown Quick4 argument: "<<arg.toStdString()<<"\n";return 2;}
    }
    try {
        juce::ScopedJuceInitialiser_GUI gui;
        SkellFlangAudioProcessor processor;
        processor.prepareToPlay(48000.,64);
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        verify(editor!=nullptr,"Actual editor was not created");
        editor->setVisible(true);
        if(desktopInteraction) {
            // A separate X11 test driver sends actual mouse/keyboard events
            // through the native window peer; no direct onClick calls here.
            const auto out=juce::File::isAbsolutePath(capturePath)?juce::File(capturePath):juce::File::getCurrentWorkingDirectory().getChildFile(capturePath);
            verify(out.createDirectory().wasOk(),"Cannot create desktop interaction output");
            processor.applyFactoryPreset(0);
            editor->setName("SkellFlang Desktop QA");editor->setSize(720,500);
            editor->addToDesktop(juce::ComponentPeer::windowHasTitleBar|juce::ComponentPeer::windowIsResizable);editor->setBounds(100,100,720,500);editor->setVisible(true);editor->toFront(true);
            verify(editor->getPeer()!=nullptr,"No native window peer");
            const float initialDelay=processor.parameters.getRawParameterValue("flangerDelay")->load();
            struct Poll final:juce::Timer {
                std::function<void()> work;void timerCallback()override{work();}
            } poll;
            bool published=false,selected=false,changed=false,menuSeen=false,menuClosed=false;
            juce::Rectangle<int> lastScreen;int stablePolls=0;
            const auto start=std::chrono::steady_clock::now();
            poll.work=[&]{
                if(!published&&editor->isShowing()){
                    const auto screen=editor->getScreenBounds();
                    // Wait for the native peer's asynchronous resize/scale
                    // negotiation before publishing physical click coordinates.
                    if(screen!=lastScreen){lastScreen=screen;stablePolls=0;}
                    else ++stablePolls;
                    if(stablePolls<12&&std::chrono::steady_clock::now()-start<std::chrono::seconds(4))return;
                    const auto logical=editor->getBounds();
                    std::cout<<"Native editor logical bounds "<<logical.toString()<<" screen bounds "<<screen.toString()<<"\n";
                    juce::String coordinates=juce::String("editor ")+juce::String(screen.getX())+" "+juce::String(screen.getY())+" "+juce::String(screen.getWidth())+" "+juce::String(screen.getHeight())+"\n";
                    for(const auto* id:{"mode-1","fader-order","settings"})if(auto* component=editor->findChildWithID(id)){
                        const auto bounds=component->getScreenBounds();
                        coordinates+=juce::String(id)+" "+juce::String(bounds.getX())+" "+juce::String(bounds.getY())+" "+juce::String(bounds.getWidth())+" "+juce::String(bounds.getHeight())+"\n";
                    }
                    published=out.getChildFile("desktop-controls.txt").replaceWithText(coordinates);
                }
                selected=selected||(int(processor.parameters.getRawParameterValue("mode")->load())==1&&processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f);
                changed=changed||(selected&&processor.parameters.getRawParameterValue("flangerDelay")->load()!=initialDelay);
                const bool modal=juce::Component::getCurrentlyModalComponent()!=nullptr;
                menuSeen=menuSeen||modal;menuClosed=menuClosed||(menuSeen&&!modal);
                if((selected&&changed&&menuSeen&&menuClosed)||std::chrono::steady_clock::now()-start>std::chrono::seconds(20)){
                    poll.stopTimer();juce::MessageManager::getInstance()->stopDispatchLoop();
                }
            };
            poll.startTimer(40);juce::MessageManager::getInstance()->runDispatchLoop();poll.stopTimer();
            std::cout<<"Native pointer selection="<<selected<<" delay automation="<<changed<<" popup opened="<<menuSeen<<" popup dismissed="<<menuClosed<<"\n";
            verify(published&&selected&&changed&&menuSeen&&menuClosed,"Actual desktop pointer/keyboard interaction incomplete");
            return 0;
        }
        if(compareOnly) {
            // Optional private A/B fixture: identical real stereo float input,
            // factory setup and sample-clock automation on both revisions.
            verify(compareRate>=44100.&&compareRate<=192000.,"Unsupported A/B rate");
            std::ifstream in(compareInput,std::ios::binary|std::ios::ate);
            verify(bool(in)&&in.tellg()>0&&in.tellg()%8==0,"Invalid stereo float input");
            const auto bytes=in.tellg();std::vector<float> samples(size_t(bytes)/sizeof(float));
            in.seekg(0);in.read(reinterpret_cast<char*>(samples.data()),bytes);verify(bool(in),"A/B input read failed");
            auto set=[&](const char* id,float v){auto* q=processor.parameters.getParameter(id);verify(q!=nullptr,"A/B parameter missing");q->setValueNotifyingHost(q->convertTo0to1(v));};
            processor.applyFactoryPreset(0);set("order",8);
            for(auto id:SkellFlangAudioProcessor::layerParameterIDs)set(id,1.f);
            processor.prepareToPlay(compareRate,64);
            juce::MidiBuffer midi;
            for(size_t offset=0;offset<samples.size()/2;offset+=64){
                const int length=int(std::min<size_t>(64,samples.size()/2-offset));
                // Long steady sections, fade-out/rejoin, and real automation.
                const int scene=int(double(offset)/compareRate*4.)%16;
                for(size_t k=0;k<5;++k)set(SkellFlangAudioProcessor::layerParameterIDs[k],(scene<6||int(k)!=scene%5)?1.f:0.f);
                if(offset%4096==0){set("depth",.2f+.6f*float((offset/4096)%5)/4.f);set("speed",.35f+.1f*float((offset/4096)%4));set("feedback",scene%2?.51f:-.31f);}
                juce::AudioBuffer<float> audio(2,length);
                for(int i=0;i<length;++i)for(int ch=0;ch<2;++ch)audio.setSample(ch,i,samples[2*(offset+size_t(i))+size_t(ch)]);
                processor.processBlock(audio,midi);
                for(int i=0;i<length;++i)for(int ch=0;ch<2;++ch){const auto y=audio.getSample(ch,i);verify(std::isfinite(y),"A/B output nonfinite");samples[2*(offset+size_t(i))+size_t(ch)]=y;}
            }
            std::ofstream out(compareOutput,std::ios::binary);out.write(reinterpret_cast<const char*>(samples.data()),bytes);verify(bool(out),"A/B output write failed");
            verify(processor.getLatencySamples()==0,"A/B nonzero PDC");std::cout<<"Rendered "<<samples.size()/2<<" frames at "<<compareRate<<" Hz\n";return 0;
        }
        if(liveOnly) {
            using Clock=std::chrono::steady_clock;
            const auto output=juce::File::isAbsolutePath(capturePath)?juce::File(capturePath):juce::File::getCurrentWorkingDirectory().getChildFile(capturePath);
            verify(output.createDirectory().wasOk(),"Cannot create live capture folder");
            processor.applyFactoryPreset(0);
            for(auto id:SkellFlangAudioProcessor::layerParameterIDs){auto* p=processor.parameters.getParameter(id);p->setValueNotifyingHost(1.f);}
            processor.prepareToPlay(48000.,64);
            juce::MidiBuffer midi;juce::AudioBuffer<float> audio(2,64);
            int frames=0;double worstFrame=0.;std::vector<double> durations;
            for(int width:{540,720,900,1080})for(float scale:{1.f,1.25f,1.5f,2.f}){
                editor->setSize(width,juce::roundToInt(width*500./720.));editor->setScaleFactor(scale);
                verify(std::abs(editor->getTransform().mat00-scale)<1.e-5f,"Host scale factor lost");
                verify(editor->getWidth()==width,"Host scaling changed logical editor width");
                const auto stem=juce::String(width)+"-"+juce::String(juce::roundToInt(scale*100));
                const auto start=Clock::now();
                // Audio advances before real message-thread timer delivery.
                for(int b=0;b<25;++b){for(int i=0;i<64;++i){const auto t=double((frames*25+b)*64+i);audio.setSample(0,i,.32f*float(std::sin(t*.071)));audio.setSample(1,i,.22f*float(std::sin(t*.079)));}processor.processBlock(audio,midi);}
                std::this_thread::sleep_for(std::chrono::milliseconds(35));juce::Timer::callPendingTimersSynchronously();
                const auto before=Clock::now();
                auto shot=editor->createComponentSnapshot(editor->getLocalBounds(),true,scale);
                verify(shot.isValid()&&std::abs(shot.getWidth()-width*scale)<=1.f&&std::abs(shot.getHeight()-editor->getHeight()*scale)<=1.f,"Wrong physical capture size");
                const double render=1000.*std::chrono::duration<double>(Clock::now()-before).count();durations.push_back(render);worstFrame=std::max(worstFrame,render);
                verify(skellcore::ui::headless::writePng(shot,output.getChildFile("live-"+stem+".png")),"Live scale screenshot failed");
                ++frames;(void)start;
            }
            editor->setScaleFactor(1.f);editor->setSize(720,500);
            // Same-size live sequence proves the actual SIGNAL graphic changes
            // after timer ticks; compare only its pixels, not the CPU footer.
            std::uint64_t previous=0;int changed=0;
            for(int frame=0;frame<20;++frame){
                for(int b=0;b<25;++b){for(int i=0;i<64;++i){const auto t=double((frame*25+b)*64+i);const float v=frame<10?.35f*float(std::sin(t*.037)):0.f;audio.setSample(0,i,v);audio.setSample(1,i,v*.6f);}processor.processBlock(audio,midi);}
                std::this_thread::sleep_for(std::chrono::milliseconds(35));juce::Timer::callPendingTimersSynchronously();
                auto shot=editor->createComponentSnapshot(editor->getLocalBounds(),true);
                std::uint64_t fingerprint=14695981039346656037ull;
                for(int y=168;y<258;++y)for(int x=558;x<687;++x){fingerprint^=shot.getPixelAt(x,y).getARGB();fingerprint*=1099511628211ull;}
                if(frame&&fingerprint!=previous)++changed;previous=fingerprint;
                if(frame==0||frame==5||frame==10||frame==19)verify(skellcore::ui::headless::writePng(shot,output.getChildFile("animation-"+juce::String(frame)+".png")),"Animation snapshot failed");
            }
            verify(changed>=8,"Signal animation did not update on timer frames");
            std::sort(durations.begin(),durations.end());
            std::cout<<frames<<" physical scale captures; 20 timer-driven frames, "<<changed<<" changed scope transitions; offscreen snapshot median "<<durations[durations.size()/2]<<" ms max "<<worstFrame<<" ms\n";
            return 0;
        }
        if(menusOnly) {
            const auto output=juce::File::isAbsolutePath(capturePath)?juce::File(capturePath):juce::File::getCurrentWorkingDirectory().getChildFile(capturePath);
            verify(output.createDirectory().wasOk(),"Cannot create menu capture folder");
            auto* settings=byID(*editor,"settings");auto* preset=byID(*editor,"preset");auto* skull=byID(*editor,"skull");
            verify(settings&&preset&&skull,"Missing popup trigger");
            int shots=0;
            for(int theme:{0,1,2}) {
                processor.applyFactoryPreset(16);
                editor->setSize(720,500);
                auto* look=dynamic_cast<FlangLookAndFeel*>(&editor->getLookAndFeel());
                for(int i=0;i<3&&look->themeIndex!=theme;++i)click(skull,"Cannot set menu theme");
                click(skull,"refresh");click(skull,"refresh");click(skull,"refresh");
                for(int menu:{0,1}) {
                    click(menu==0?preset:settings,"Cannot open actual popup");
                    auto* popup=juce::Component::getCurrentlyModalComponent();
                    verify(popup&&popup->getWidth()>150&&popup->getHeight()>100,"Real popup was not created");
                    auto shot=popup->createComponentSnapshot(popup->getLocalBounds(),true);
                    verify(skellcore::ui::headless::writePng(shot,output.getChildFile(juce::String(menu==0?"preset-":"settings-")+juce::String(theme)+".png")),"Menu snapshot failed");++shots;
                    // Real keyboard selection expands the Chorus submenu in each menu.
                    const int steps=menu==0?2:3;
                    for(int i=0;i<steps;++i)popup->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
                    popup->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
                    auto* sub=juce::Component::getCurrentlyModalComponent();
                    verify(sub&&sub!=popup&&sub->getWidth()>150,"Real submenu was not opened");
                    shot=sub->createComponentSnapshot(sub->getLocalBounds(),true);
                    verify(skellcore::ui::headless::writePng(shot,output.getChildFile(juce::String(menu==0?"preset-chorus-":"settings-chorus-")+juce::String(theme)+".png")),"Submenu snapshot failed");++shots;
                    juce::PopupMenu::dismissAllActiveMenus();
                }
            }
            std::cout<<shots<<" genuine popup/submenu snapshots\n";return 0;
        }
        if(monitorOnly) {
            using Clock=std::chrono::steady_clock;
            auto set=[&](const char* id,float value) {
                auto* q=processor.parameters.getParameter(id);
                verify(q!=nullptr,"Missing host stress parameter");
                q->setValueNotifyingHost(q->convertTo0to1(value));
            };
            // Measure actual processor callback wall time, not just isolated
            // DSP loops. Runner timings are diagnostics, not FL Studio data.
            for(double sr:{44100.,48000.,96000.,192000.})for(int size:{64,128,512}) {
                for(int count:{1,4,5}) {
                    processor.applyFactoryPreset(0);
                    set("order",8);
                    for(std::size_t j=0;j<SkellFlangAudioProcessor::layerParameterIDs.size();++j)
                        set(SkellFlangAudioProcessor::layerParameterIDs[j],int(j)<count?1.f:0.f);
                    processor.prepareToPlay(sr,size);
                    juce::AudioBuffer<float> audio(2,size);juce::MidiBuffer midi;
                    std::vector<double> times;times.reserve(160);
                    for(int block=0;block<180;++block) {
                        for(int i=0;i<size;++i){
                            const auto tick=double(block*size+i);
                            audio.setSample(0,i,.21f*float(std::sin(tick*.051)));
                            audio.setSample(1,i,.18f*float(std::sin(tick*.079)));
                        }
                        auto begin=Clock::now();processor.processBlock(audio,midi);
                        const double budget=100.*std::chrono::duration<double>(Clock::now()-begin).count()*sr/size;
                        if(block>=20)times.push_back(budget);
                        for(int ch=0;ch<2;++ch)for(int i=0;i<size;++i)
                            verify(std::isfinite(audio.getSample(ch,i)),"Nonfinite monitoring output");
                    }
                    std::sort(times.begin(),times.end());
                    double mean=0.;for(double t:times)mean+=t/double(times.size());
                    std::cout<<"Host CPU "<<sr<<" Hz / "<<size<<" samples / "<<count<<" layers: mean "<<mean
                        <<"% p95 "<<times[(times.size()*95)/100]<<"% peak "<<times.back()<<"%\n";
                    verify(processor.getLatencySamples()==0,"Monitoring unexpectedly reports PDC");
                }
            }
            for(int preset:{0,4,7,10,13}) {
                processor.applyFactoryPreset(preset);set("order",8);
                processor.prepareToPlay(48000.,64);
                juce::AudioBuffer<float> audio(2,64);juce::MidiBuffer midi;
                std::vector<double> times;times.reserve(200);
                for(int block=0;block<220;++block) {
                    for(int i=0;i<64;++i){
                        const auto tick=double(block*64+i);
                        audio.setSample(0,i,.21f*float(std::sin(tick*.051)));
                        audio.setSample(1,i,.18f*float(std::sin(tick*.079)));
                    }
                    const auto begin=Clock::now();processor.processBlock(audio,midi);
                    if(block>=20)times.push_back(100.*std::chrono::duration<double>(Clock::now()-begin).count()*48000./64);
                }
                std::sort(times.begin(),times.end());
                double mean=0.;for(double t:times)mean+=t/double(times.size());
                std::cout<<"Solo CPU preset "<<preset<<" at 48k/64: mean "<<mean<<"% p95 "<<times[190]<<"% peak "<<times.back()<<"%\n";
            }
            for(double sr:{48000.,192000.}) {
                processor.applyFactoryPreset(0);set("order",8);processor.prepareToPlay(sr,64);
                if(!editor){editor.reset(processor.createEditor());editor->setVisible(true);}
                std::atomic<bool> quit{false},bad{false};
                std::atomic<unsigned> blocks{0},deadlineMisses{0};
                unsigned cpuMisses=0,wallOnlyMisses=0,unclassifiedMisses=0,clockMismatch=0;
                double worst=0.,worstCpu=0.;
                std::array<unsigned,101> cpuHistogram{};
                std::array<unsigned,32> missedMasks{};
                std::array<unsigned,32> maskBlocks{};
                unsigned cpuSamples=0;
                std::thread audioThread([&]{
                    juce::AudioBuffer<float> audio(2,64);juce::MidiBuffer midi;
                    std::array<const std::atomic<float>*,5> layerSnapshot{};
                    for(size_t k=0;k<layerSnapshot.size();++k)layerSnapshot[k]=processor.parameters.getRawParameterValue(SkellFlangAudioProcessor::layerParameterIDs[k]);
                    auto next=Clock::now();const auto period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(64./sr));
                    unsigned sample=0;
                    while(!quit.load(std::memory_order_acquire)) {
                        for(int i=0;i<64;++i){const auto t=double(sample++);audio.setSample(0,i,.2f*float(std::sin(t*.041)));audio.setSample(1,i,.13f*float(std::sin(t*.079)));}
                        unsigned mask=0;
                        for(unsigned k=0;k<layerSnapshot.size();++k)if(layerSnapshot[k]->load(std::memory_order_relaxed)>.5f)mask|=(1u<<k);
                        ++maskBlocks[mask];
                        const auto begin=Clock::now();
                        const double cpuBegin=threadCpuSeconds();
                        processor.processBlock(audio,midi);
                        const double cpuEnd=threadCpuSeconds();
                        const double budget=100.*std::chrono::duration<double>(Clock::now()-begin).count()*sr/64.;
                        worst=std::max(worst,budget);
                        const double cpuBudget=cpuBegin>=0.&&cpuEnd>=cpuBegin?100.*(cpuEnd-cpuBegin)*sr/64.:-1.;
                        // Exclude inconsistent clock samples, e.g. clock virtualization
                        // or timer-source anomalies, rather than attributing them to DSP.
                        const bool hasCpu=cpuBudget>=0.&&cpuBudget<=budget+100.*2.e-6*sr/64.;
                        if(cpuBudget>=0.&&!hasCpu)++clockMismatch;
                        if(hasCpu){worstCpu=std::max(worstCpu,cpuBudget);++cpuSamples;
                            ++cpuHistogram[size_t(std::clamp(int(cpuBudget),0,100))];}
                        if(budget>100.){
                            deadlineMisses.fetch_add(1,std::memory_order_relaxed);
                            ++missedMasks[mask];
                            if(!hasCpu)++unclassifiedMisses;
                            else if(cpuBudget>100.)++cpuMisses;
                            else ++wallOnlyMisses;
                        }
                        for(int i=0;i<64;++i)if(!std::isfinite(audio.getSample(0,i))||!std::isfinite(audio.getSample(1,i)))bad.store(true);
                        blocks.fetch_add(1,std::memory_order_release);
                        next+=period;if(next<Clock::now())next=Clock::now();std::this_thread::sleep_until(next);
                    }
                });
                struct StopAudio {
                    std::atomic<bool>& stop;std::thread& thread;
                    ~StopAudio(){stop.store(true,std::memory_order_release);if(thread.joinable())thread.join();}
                } stopAudio{quit,audioThread};
                const auto audioAdvance=[&]{
                    const auto start=blocks.load(std::memory_order_acquire);
                    // At least 32 ms of processed audio: complete the 25 ms
                    // layer ramp even at the high-rate/64-sample setting.
                    const auto count=unsigned(std::ceil(sr*.032/64.));
                    const auto deadline=Clock::now()+std::chrono::seconds(2);
                    while(blocks.load(std::memory_order_acquire)<start+count&&Clock::now()<deadline){
                        juce::Timer::callPendingTimersSynchronously();std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                    verify(blocks.load(std::memory_order_acquire)>=start+count,"Audio stalled during editor operation");
                };
                for(int round=0;round<12;++round){
                    for(const auto* name:{"CHORUS","FLANGER","FLANGUS","ORBIT","DIMENSION"}){
                        click(findButton(*editor,name),"Effect switch failed during concurrent audio");audioAdvance();
                    }
                    for(const auto* name:{"CHORUS","FLANGER","FLANGUS","ORBIT"}){
                        doubleClick(findButton(*editor,name),"Layer toggle failed during concurrent audio");audioAdvance();
                    }
                    // Tear down with actual open menu and active audio.
                    if(round%4==0)click(byID(*editor,"preset"),"Cannot open preset before editor closure");
                    editor.reset();audioAdvance();
                    editor.reset(processor.createEditor());verify(editor!=nullptr,"Editor reopening failed");editor->setVisible(true);
                    editor->setSize(540+180*(round%4),375+125*(round%4));
                    editor->setScaleFactor(1.f+.25f*(round%4));
                }
                editor.reset();quit.store(true,std::memory_order_release);audioThread.join();
                verify(blocks.load()>0&&!bad.load()&&processor.getLatencySamples()==0,"Audio/editor concurrent stress failed");
                std::cout<<"12 editor teardown/reopen cycles at "<<sr<<" Hz, "<<blocks.load()<<" audio blocks; deadline misses "<<deadlineMisses.load()<<", peak callback "<<worst<<"%; monitoring stress passed\n";
                if(cpuSamples){
                    const auto rank=unsigned(std::ceil(.99*cpuSamples));unsigned cumulative=0,p99=0;
                    for(;p99<cpuHistogram.size();++p99){cumulative+=cpuHistogram[p99];if(cumulative>=rank)break;}
                    std::cout<<"Thread CPU diagnostic "<<sr<<" Hz: CPU-over-budget "<<cpuMisses<<", wall-only over-budget "<<wallOnlyMisses<<", unclassified "<<unclassifiedMisses<<", rejected clock samples "<<clockMismatch<<", thread CPU p99 bucket "<<p99<<"%, peak "<<worstCpu<<"% (wall-only includes scheduling and measurement overhead)\n";
                    for(unsigned mask=0;mask<32;++mask)if(missedMasks[mask])
                        std::cout<<"Requested layer mask "<<mask<<": "<<missedMasks[mask]<<" / "<<maskBlocks[mask]<<" deadline misses (snapshot before callback, not necessarily settled)\n";
                }else std::cout<<"Thread CPU diagnostic unavailable on this platform\n";
                processor.releaseResources();
            }
            return 0;
        }
        // Quick4 captures the *actual* JUCE component tree offscreen, like
        // Mini/Master: no X11 desktop peer (some Linux/Xvfb stacks reject the
        // X_ChangeProperty atom). The full legacy host test still uses a peer.
        if(full&&!offscreenAudit) {
            editor->addToDesktop(0);
            verify(editor->isShowing(),"Editor needs a native peer for real screenshots");
        }
        if(nativeOnly) {
#if defined(SKELLFLANG_RAW_ENGINE)
            using P=skellflang::RawFlangusPath;
            auto set=[&](const char* id,float value){
                auto* p=processor.parameters.getParameter(id);
                verify(p!=nullptr,"Missing native host parameter");
                p->setValueNotifyingHost(p->convertTo0to1(value));
            };
            processor.applyFactoryPreset(7);
            verify(processor.rawFlangusRequested(),"Factory Flangus must select the native engine by default");
            set("mode",6);set(P::enabledId,0);
            verify(processor.rawFlangusRequested(),"Retired ID must not disable native Flangus");
            const std::array<const char*,8> controls{{"fader-order","fader-depth","fader-speed","fader-delay","fader-spread","fader-cross","fader-dry","fader-wet"}};
            const P::State signedState{{9,1024,768,8,128,-128,-96,96}};
            for(std::size_t k=0;k<8;++k)set(P::ids[k],float(signedState[k]));
            processor.prepareToPlay(48000.,4096);
            auto refresh=[&]{click(byID(*editor,"skull"),"Native refresh failed");};
            refresh();
            for(std::size_t k=0;k<8;++k){
                auto* slider=dynamic_cast<juce::Slider*>(editor->findChildWithID(controls[k]));
                verify(slider!=nullptr&&slider->isVisible(),"Native control missing");
                verify(slider->getMinimum()==skellflang::rawsettings::minimum[k]&&slider->getMaximum()==skellflang::rawsettings::maximum[k],"Native integer range wrong");
                verify(slider->getValue()==signedState[k],"Native fader not bound to raw state");
            }
            auto* cross=dynamic_cast<juce::Slider*>(editor->findChildWithID("fader-cross"));
            cross->setValue(-17,juce::sendNotificationSync);
            verify(processor.rawFlangusSettings()[5]==-17,"Native fader did not automate raw ID");
            set(P::ids[5],-128);
            click(findButton(*editor,"FLANGUS"),"Native Flangus tab missing");
            verify(processor.rawFlangusRequested(),"Selected native tab disabled native mode");
            verify(!editor->findChildWithID("lfo-wave")->isVisible()&&!editor->findChildWithID("tone-0")->isVisible(),"Ignored control visible in native mode");
            set(P::enabledId,1);
            juce::MemoryBlock saved;
            processor.getStateInformation(saved);
            processor.applyFactoryPreset(0);
            verify(!processor.rawFlangusRequested(),"Legacy factory unexpectedly selected native");
            processor.setStateInformation(saved.getData(),int(saved.getSize()));
            verify(processor.rawFlangusRequested()&&processor.rawFlangusSettings()==signedState,"Native state roundtrip failed");
            auto preNative=processor.parameters.copyState();
            preNative.removeProperty("rawRoutingVersion",nullptr);
            for(int i=preNative.getNumChildren()-1;i>=0;--i) {
                const auto child=preNative.getChild(i);
                const auto id=child.getProperty("id").toString();
                if(id.startsWith("skellyRaw"))preNative.removeChild(i,nullptr);
            }
            preNative.getChildWithProperty("id","depth").setProperty("value",.5f,nullptr);
            preNative.getChildWithProperty("id","order").setProperty("value",5.f,nullptr);
            juce::MemoryBlock migrated;
            if(auto xml=preNative.createXml())juce::AudioProcessor::copyXmlToBinary(*xml,migrated);
            processor.setStateInformation(migrated.getData(),int(migrated.getSize()));
            verify(processor.rawFlangusRequested()&&processor.rawFlangusSettings()[0]==5&&processor.rawFlangusSettings()[1]==512,"Old normalized Flangus state did not migrate to native");
            processor.setStateInformation(saved.getData(),int(saved.getSize()));
            // Check the real processor against signed dry-only source, without legacy dry/wet.
            set(P::ids[6],-128);set(P::ids[7],0);set("output",0);set("power",1);
            processor.prepareToPlay(48000.,4096);
            juce::AudioBuffer<float> nativeAudio(2,4096);
            juce::MidiBuffer noMidi;
            for(int i=0;i<4096;++i){nativeAudio.setSample(0,i,.25f);nativeAudio.setSample(1,i,-.5f);}
            processor.processBlock(nativeAudio,noMidi);
            for(int i=0;i<4096;++i)verify(nativeAudio.getSample(0,i)==-.25f&&nativeAudio.getSample(1,i)==.5f,"Native signed dry or exclusive routing failed");
            // With two dry-only layers, the full rack is the weighted average
            // of native inverted dry and the other layer's positive dry.
            set("layerFlanger",1);set("dry",1);set("wet",0);
            // Flanger is now a native full-mix layer: the generic wet/dry
            // parameters intentionally do not modify its own signed mix.
            set("flangerDry",5000);set("flangerWet",0);set("flangerCross",0);
            processor.prepareToPlay(48000.,4096);
            for(int i=0;i<4096;++i){nativeAudio.setSample(0,i,.25f);nativeAudio.setSample(1,i,-.5f);}
            processor.processBlock(nativeAudio,noMidi);
            for(int i=0;i<4096;++i)verify(std::abs(nativeAudio.getSample(0,i))<1.e-6f&&std::abs(nativeAudio.getSample(1,i))<1.e-6f,"Native stack doubled or failed to replace dry signal");
            set("layerFlanger",0);
            processor.reset();
            processor.prepareToPlay(22050.,32);
            refresh();
            verify(processor.rawEngineStatus()==0&&!editor->findChildWithID("lfo-wave")->isVisible(),"Unsupported rate retains native controls with bypass warning");
            for(int i=0;i<4096;++i){nativeAudio.setSample(0,i,.25f);nativeAudio.setSample(1,i,-.5f);}
            processor.processBlock(nativeAudio,noMidi);
            for(int i=0;i<4096;++i)verify(nativeAudio.getSample(0,i)==.25f&&nativeAudio.getSample(1,i)==-.5f,"Unsupported-rate native bypass altered input");
            processor.setStateInformation(saved.getData(),int(saved.getSize()));
            processor.prepareToPlay(48000.,4096);
            refresh();
            verify(processor.rawEngineStatus()==1&&!editor->findChildWithID("lfo-wave")->isVisible(),"Native recovery after unsupported rate failed");
            if(!noCapture) {
            skellcore::ui::headless::Options nativeOptions;
            nativeOptions.project="Skell-Flang native controls";nativeOptions.minimumColours=12;
            for(int width:{540,720,900,1080})for(int skin=0;skin<(full?3:1);++skin) {
                const int themeIndex=full?skin:(width==900?1:width==1080?2:0);
                nativeOptions.scenes.push_back({"native-"+juce::String(width)+"-theme-"+juce::String(themeIndex),width,juce::roundToInt(width*500./720.),themeIndex,6,false});
            }
            nativeOptions.configure=[&](const auto& scene){
                // Theme is persisted by the existing skull control.
                const int target=scene.id.fromLastOccurrenceOf("-theme-",false,false).getIntValue();
                for(int i=0;i<3&&int(processor.parameters.state.getProperty("uiTheme",0))!=target;++i)refresh();
                verify(int(processor.parameters.state.getProperty("uiTheme",0))==target,"Native theme selection failed");
            };
            nativeOptions.inspect=[&]{
                juce::StringArray errors;
                for(const auto* id:controls){
                    auto* c=editor->findChildWithID(id);
                    if(!c||!c->isVisible()||!editor->getLocalBounds().contains(c->getBounds()))errors.add("Native control outside bounds: "+juce::String(id));
                }
                return errors;
            };
            const auto out=juce::File::isAbsolutePath(capturePath)?juce::File(capturePath):juce::File::getCurrentWorkingDirectory().getChildFile(capturePath);
            const auto report=skellcore::ui::headless::render(*editor,out,nativeOptions);
            for(const auto& error:report.errors)std::cerr<<error.toStdString()<<"\n";
            verify(report.passed()&&report.captured==(full?12:4),"Native Quick4 capture failed");
            }
            click(findButton(*editor,"ORBIT"),"Cannot exit native mode to Orbit");
            verify(!processor.rawFlangusRequested()&&int(processor.parameters.getRawParameterValue("mode")->load())==4,"Orbit selection did not exit native");
            verify(editor->findChildWithID("lfo-wave")->isVisible(),"Legacy controls not restored");
            std::cout<<"Native host smoke passed"<<(noCapture?" (no capture)":" with real editor captures")<<"\n";
            return 0;
#else
            std::cerr<<"--native requires the native-engine source\n";return 2;
#endif
        }
        const auto legacyPreset=[&](int n){processor.applyFactoryPreset(n);};
        legacyPreset(0);
        verify(editor->getWidth()==540 && editor->getHeight()==375,
               "Compact 540 x 375 editor proportions are incorrect");
        verify(processor.getProgramName(0).isNotEmpty(),"Missing host program name");

        const std::array<int,5> choices{0,1,6,4,7};
        const std::array<const char*,5> names{"CHORUS","FLANGER","FLANGUS","ORBIT","DIMENSION"};
        for(size_t i=0;i<choices.size();++i) {
            auto* tab=findButton(*editor,names[i]);
            click(tab,"Missing effect tab or callback");
            verify(int(processor.parameters.getRawParameterValue("mode")->load())==choices[i],
                   "Displayed mode ID does not match the host parameter choice");
            for(std::size_t j=0;j<choices.size();++j)
                verify((processor.parameters.getRawParameterValue(SkellFlangAudioProcessor::layerParameterIDs[j])->load()>.5f)==(i==j),"Single click left an unintended effect active");
        }
        for(const char* old:{"VOWEL","REVERSE","TUNED"})
            verify(findButton(*editor,old)==nullptr,"Removed mode visible in selector");
        auto* skull=byID(*editor,"skull");
        auto* cog=byID(*editor,"settings");
        auto* preset=byID(*editor,"preset");
        verify(skull&&cog&&preset,"Missing skull, gear or preset control");
        verify(bool(skull->onClick)&&bool(cog->onClick)&&bool(preset->onClick),
               "An interactive header control has no callback");
        // Compact controls are a deliberate UI contract. A wide gear or
        // oversized effect row would obscure the hardware-style rack header.
        verify(cog->getWidth()<=34 && cog->getHeight()<=30,
               "Settings button regressed to an oversized header block");
        verify(preset->getWidth()>125 && preset->getRight()<cog->getX(),
               "Sound library selector must be legible and clear of settings");
        for(const auto* name:names) {
            auto* tab=findButton(*editor,name);
            verify(tab && tab->getHeight()>=20 && tab->getHeight()<=24 && tab->getWidth()>=90 && tab->getWidth()<=95,
                   "Effect selector must retain its compact-height expanded hit area");
        }
        verify(byID(*editor,"mod")==nullptr && findButton(*editor,"MOD")==nullptr &&
               findButton(*editor,"BACK")==nullptr,
               "Obsolete MOD drawer button is still present");

        auto* wave=dynamic_cast<juce::ComboBox*>(editor->findChildWithID("lfo-wave"));
        auto* sync=byID(*editor,"lfo-sync");
        verify(wave&&sync,"Missing WAVE or SYNC");
        verify(editor->findChildWithID("tone-2")==nullptr,"Output knob must not be displayed");
        verify(processor.parameters.getParameter("output")!=nullptr,"Legacy output automation ID removed");
        verify(editor->findChildWithID("morph")==nullptr &&
               editor->findChildWithID("morph-target")==nullptr,
               "Retired TO/MORPH controls are still visible");
        verify(wave->getX()>390&&wave->getY()>200&&wave->getBottom()<260,
               "WAVE must fit beneath the signal monitor");
        verify(sync->getY()<65&&sync->getRight()<cog->getX()&&
               sync->getButtonText().isEmpty(),
               "SYNC symbol must be before settings");
        legacyPreset(0);
        auto* chorus=findButton(*editor,"CHORUS");
        auto* flanger=findButton(*editor,"FLANGER");
        auto* orbit=findButton(*editor,"ORBIT");
        auto* dimension=findButton(*editor,"DIMENSION");
        doubleClick(flanger,"Could not enable a second layer");
        auto* editNext=byID(*editor,"edit-next");
        verify(editNext && editNext->isVisible() &&
               editNext->getTooltip().containsIgnoreCase("next enabled effect"),
               "Layer focus switcher missing when two effects are active");
        verify(editNext->getBounds().getBottom()<=
               byID(*editor,"macro-0")->getBounds().getY(),
               "Layer focus button overlaps character macro controls");
        click(editNext,"Cannot navigate to another active layer");
        verify(int(processor.parameters.getRawParameterValue("mode")->load())==0 &&
               processor.parameters.getRawParameterValue("layerChorus")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f,
               "Changing edit focus interrupted the stacked audio layers");
        click(editNext,"Cannot navigate back to Flanger");
        verify(int(processor.parameters.getRawParameterValue("mode")->load())==1 &&
               processor.parameters.getRawParameterValue("layerChorus")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f,
               "Next-layer button did not cycle or changed effect layer flags");
        verify(flanger->getTooltip().containsIgnoreCase("Shift-click"),
               "Active effect tooltip must explain non-destructive edit focus");
        // Selecting another active effect for editing must NOT toggle it off.
        // Simulate the Shift modifier used by JUCE's real mouse events.
        const auto savedModifiers=juce::ModifierKeys::currentModifiers;
        juce::ModifierKeys::currentModifiers=
            juce::ModifierKeys(juce::ModifierKeys::shiftModifier);
        click(chorus,"Shift-click could not focus enabled Chorus");
        verify(int(processor.parameters.getRawParameterValue("mode")->load())==0 &&
               processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerChorus")->load()>.5f,
               "Shift focus muted an active layer or did not select edit mode");
        click(flanger,"Shift-click could not focus enabled Flanger");
        juce::ModifierKeys::currentModifiers=savedModifiers;
        verify(int(processor.parameters.getRawParameterValue("mode")->load())==1 &&
               processor.parameters.getRawParameterValue("layerChorus")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f,
               "Shift focus did not preserve both running effects");
        verify(processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerChorus")->load()>.5f,
               "Enabling Flanger must not remove Chorus");
        doubleClick(orbit,"Cannot add Orbit layer");
        doubleClick(dimension,"Cannot add Dimension layer");
        verify(processor.parameters.getRawParameterValue("layerOrbit")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerDimension")->load()>.5f,
               "Multiple simultaneous layers not active");
        doubleClick(orbit,"Cannot disable Orbit");
        verify(processor.parameters.getRawParameterValue("layerOrbit")->load()<.5f,
               "Clicking Orbit again must disable it");
        doubleClick(dimension,"Cannot disable Dimension");
        doubleClick(flanger,"Cannot disable Flanger");
        doubleClick(chorus,"Last active layer must be protected");
        verify(!editNext->isVisible(),
               "Edit-next switcher must hide when only one layer is active");
        verify(processor.parameters.getRawParameterValue("layerChorus")->load()>.5f,
               "All-off click is not guarded");
        legacyPreset(0);
        // The host-only fixture applies a preset without running a GUI event
        // loop. Trigger the same refresh normally delivered by timerCallback.
        click(skull,"Could not refresh the factory preset display");
        // Host/factory attachment changes do not silently rename the patch.
        verify(preset->getButtonText()=="INIT",
               "Loading factory patch wrongly marked it CUSTOM");
        // A user gesture changing a control must mark the preset as edited.
        auto* depth=dynamic_cast<juce::Slider*>(
            editor->findChildWithID("fader-depth"));
        verify(depth && bool(depth->onDragStart) && bool(depth->onDragEnd),
               "Depth fader is missing its user-edit callbacks");
        depth->onDragStart();
        depth->setValue(depth->getValue()+100.,juce::sendNotificationSync);
        depth->onDragEnd();
        verify(preset->getButtonText()=="CUSTOM" &&
               processor.parameters.state.getProperty("presetName")=="CUSTOM",
               "Dragging a fader failed to identify a modified factory preset");
        legacyPreset(0);
        verify(processor.parameters.state.getProperty("presetName")=="INIT",
               "Reloading factory preset did not restore its name");
        legacyPreset(4);
        click(skull,"Refresh Flanger tone controls");
        auto* tone=dynamic_cast<juce::Slider*>(
            editor->findChildWithID("tone-3"));
        verify(tone && bool(tone->onDragStart)&&bool(tone->onDragEnd),
               "Tone knob is missing its user-edit callbacks");
        tone->onDragStart();
        tone->setValue(tone->getValue()>400? 220 : 810,
                       juce::sendNotificationSync);
        tone->onDragEnd();
        verify(processor.parameters.state.getProperty("presetName")=="CUSTOM",
               "Dragging a knob failed to update preset status");
        legacyPreset(0);
        auto* look=dynamic_cast<FlangLookAndFeel*>(&editor->getLookAndFeel());
        verify(look!=nullptr,"Skell-Flang is not using the custom look-and-feel");
        // Factory presets are host-driven; refresh presentation before
        // comparing the independent theme and focused effect identity.
        for(int i=0;i<3;++i)click(skull,"Cannot refresh preset focus");
        const auto initialAccent=look->accent;
        const auto initialBackground=look->background;
        click(skull,"Skull theme cycle is not clickable");
        verify(look->background!=initialBackground,
               "Skull click did not actually change the interface background");
        verify(look->accent==initialAccent,
               "Skull theme click incorrectly changed the effect identity accent");
        verify(!wave->isVisible()&&!sync->isVisible(),"Classic Chorus must hide unsupported Wave/Sync controls");
        // The four advanced character parameters must be selectable without
        // drawing seven simultaneous rotary knobs. Every original APVTS dial
        // remains instantiated and available to the DAW automation system.
        std::array<juce::TextButton*,4> macroSelectors{};
        std::array<juce::Slider*,4> macroDials{};
        for(int i=0;i<4;++i) {
            macroSelectors[size_t(i)]=byID(*editor,
                ("macro-"+juce::String(i)).toRawUTF8());
            macroDials[size_t(i)]=dynamic_cast<juce::Slider*>(
                editor->findChildWithID("tone-"+juce::String(i+3)));
            verify(macroSelectors[size_t(i)] && macroDials[size_t(i)],
                   "A character macro or its original parameter dial is missing");
        }
        for(int i=0;i<4;++i) {
            click(macroSelectors[size_t(i)],"Character selector does not respond");
            int visible=0;
            for(int n=0;n<4;++n)
                if(macroDials[size_t(n)]->isVisible())++visible;
            verify(visible==1&&macroDials[size_t(i)]->isVisible(),
                   "Character selection must expose exactly one correct dial");
            verify(macroSelectors[size_t(i)]->getToggleState(),
                   "Character selector did not illuminate its active pad");
        }
        click(macroSelectors[1],"Cannot select second character macro");
        const auto selectedBefore=macroDials[1]->isVisible();
        click(skull,"Cannot change theme with a contextual macro selected");
        verify(selectedBefore&&macroDials[1]->isVisible(),
               "Theme switching changed the selected macro");
        click(macroSelectors[0],"Cannot restore default macro selector");

        // Native Chorus attachments and solo host-vs-engine parity.
        const std::array<const char*,8> classicFaders{{"fader-order","fader-depth","fader-speed","fader-delay","fader-spread","fader-cross","fader-dry","fader-wet"}};
        for(std::size_t k=0;k<classicFaders.size();++k) {
            auto* slider=dynamic_cast<juce::Slider*>(editor->findChildWithID(classicFaders[k]));
            verify(slider&&slider->isVisible()&&slider->getMaximum()==skellflang::classicchorus::maximum[k],"Wrong native Chorus fader binding");
            verify(slider->getValue()==processor.classicChorusSettings()[k],"Wrong native Chorus raw value");
        }
        for(std::size_t k=0;k<4;++k) {
            click(macroSelectors[k],"Cannot select Chorus contextual parameter");
            verify(macroDials[k]->isVisible()&&macroDials[k]->getMaximum()==skellflang::classicchorus::maximum[k+8],"Wrong native Chorus macro binding");
        }
        processor.applyFactoryPreset(0);processor.prepareToPlay(48000.,512);
        skelly::fruitychorusfx::Engine direct;direct.setRate(48000);direct.load(processor.classicChorusSettings());direct.reset();
        juce::AudioBuffer<float> chorusAudio(2,512);juce::MidiBuffer chorusMidi;
        std::array<float,1024> directIn{},directOut{};
        for(int block=0;block<32;++block) {
            for(int i=0;i<512;++i)for(int ch=0;ch<2;++ch){
                const float x=.2f*float(std::sin((block*512+i)*(ch?.071:.051)));
                directIn[2*i+ch]=x;chorusAudio.setSample(ch,i,x);
            }
            direct.render(directIn.data(),directOut.data(),512);
            processor.processBlock(chorusAudio,chorusMidi);
            for(int i=0;i<512;++i)for(int ch=0;ch<2;++ch)
                verify(std::abs(chorusAudio.getSample(ch,i)-directOut[2*i+ch])<1.e-6f,"Host Classic Chorus did not match native reference");
        }
        // A factory preset must update the engine AND the character controls.
        legacyPreset(7);
        verify(int(processor.parameters.getRawParameterValue("mode")->load())==6,
               "Flangus preset did not select Flangus");
        verify(processor.rawFlangusSettings()==skellflang::rawsettings::defaults,
               "Flangus factory did not load native defaults");
        verify(processor.parameters.state.getProperty("presetName").toString()=="Flangus Glow",
               "Preset title was not saved");
        verify(processor.getLatencySamples()==0,"Unexpected host delay compensation");
        // WorldLink is opt-in and owned by the processor, not the editor.
        // Exercise a no-hub join/leave while the native editor is alive.
        verify(!processor.worldLink.requested() && !processor.worldLink.online(),
               "SkellWorld network connection must be off by default");
        verify(processor.worldLink.join(),"Opt-in local WorldLink worker failed to start");
        verify(processor.worldLink.requested(),"Opt-in state not observable");
        processor.worldLink.leave();
        verify(!processor.worldLink.requested() && !processor.worldLink.online(),
               "Leaving WorldLink did not release the connection");


        // Shared SkellCore captures the ACTUAL editor child tree at every
        // supported size, across all five modes, with both dry and morphed settings.
        skellcore::ui::headless::Options options;
        options.project="Skell-Flang v1.0 hardware mixer - four dial layout";
        options.minimumColours=12;
        for(const int width:std::array<int,4>{540,720,900,1080})
            for(size_t mode=0;mode<choices.size();++mode)
                for(int morphed=0;morphed<2;++morphed) {
                    skellcore::ui::headless::Scene scene;
                    scene.id="Skell-Flang-"+juce::String(width)+"-"+
                              juce::String(names[mode]).toLowerCase()+
                              (morphed?"-stacked":"-solo");
                    scene.width=width;
                    scene.height=juce::roundToInt(double(width)*500./720.);
                    scene.mode=choices[mode];
                    scene.browser=morphed!=0;
                    options.scenes.push_back(scene);
                }
        // Also capture all five selected effects in both additional true
        // themes at a comfortable size; guard against tint-only theme changes.
        for(size_t mode=0;mode<choices.size();++mode)
            for(int skin=1;skin<=2;++skin) {
                skellcore::ui::headless::Scene scene;
                scene.id="Skell-Flang-720-"+juce::String(names[mode]).toLowerCase()+
                        (skin==1?"-graphite":"-bone");
                scene.width=720;
                scene.height=500;
                scene.mode=choices[mode];
                scene.browser=false;
                options.scenes.push_back(scene);
            }
        // Check compact typography with the real alternative Graphite skin.
        options.scenes.push_back(
            {"Skell-Flang-540-chorus-graphite",540,375,0,0,false});
        // Five simultaneous layers at the smallest host size, plus a lit
        // tempo-sync icon, are important real-UI edge cases beyond pairs.
        options.scenes.push_back(
            {"Skell-Flang-540-chorus-all-five",540,375,0,0,true});
        options.scenes.push_back(
            {"Skell-Flang-720-chorus-wet-only",720,500,0,0,false});
        // Compare the next-edit switcher and the shortcut focus on the same
        // two enabled engines. Actual JUCE renders must show distinct focus.
        options.scenes.push_back(
            {"Skell-Flang-720-chorus-edit-flanger",720,500,0,0,true});
        options.scenes.push_back(
            {"Skell-Flang-720-chorus-edit-next",720,500,0,0,true});
        // Longest active CHARACTER title: ensure the arrow follows the text
        // instead of floating at the same fixed coordinate in every mode.
        options.scenes.push_back(
            {"Skell-Flang-720-dimension-focus",720,500,0,7,true});
        // Visual coverage for all four contextual macros in every effect.
        // These screenshots capture a real renderer image, not a mockup.
        for(size_t mode=0;mode<choices.size();++mode)
            for(int macro=0;macro<4;++macro) {
                skellcore::ui::headless::Scene scene;
                scene.id="Skell-Flang-720-"+juce::String(names[mode]).toLowerCase()+
                         "-macro"+juce::String(macro);
                scene.width=720;scene.height=500;
                scene.mode=choices[mode];
                scene.browser=false;
                options.scenes.push_back(scene);
            }
        if(!full) {
            // Four genuine rendered states: default, alternate effect, active,
            // and one of the plugin's real physical colour skins.
            options.scenes = {
                {"Skell-Flang-720-chorus-solo",720,500,0,0,false},
                {"Skell-Flang-720-flanger-solo",720,500,0,1,false},
                {"Skell-Flang-720-chorus-stacked",720,500,0,0,true},
                {"Skell-Flang-720-chorus-graphite",720,500,0,0,false}
            };
        }
        juce::String currentScene;
        options.configure=[&](const auto& scene) {
            currentScene=scene.id;
            const int desired=scene.mode;
            const int bank=desired==0?0:desired==1?4:desired==6?7:desired==4?10:13;
            legacyPreset(bank);
            if(scene.browser) {
                const int extra=desired==0?1:0;
                doubleClick(findButton(*editor,extra==0?"CHORUS":"FLANGER"),
                      "Second layer could not be enabled in renderer");
                if(scene.id.contains("-all-five")) {
                    for(const auto* name:{"FLANGUS","ORBIT","DIMENSION"})
                        doubleClick(findButton(*editor,name),
                              "Cannot build all-five-effect UI test");
                    for(const auto* id:SkellFlangAudioProcessor::layerParameterIDs) {
                        const auto* value=processor.parameters.getRawParameterValue(id);
                        verify(value&&value->load(std::memory_order_relaxed)>.5f,
                               "Five-layer UI test did not turn every effect on");
                    }
                }
                if(auto* p=processor.parameters.getParameter("mode"))
                    p->setValueNotifyingHost(p->convertTo0to1(float(desired)));
            }
            if(scene.id.endsWith("-edit-next")) {
                // Processor starts with Chorus focused and Chorus + Flanger
                // active. One click must focus the next enabled engine.
                click(editNext,"Cannot cycle edit focus in screenshot fixture");
                verify(processor.parameters.getRawParameterValue("layerChorus")->load()>.5f &&
                       processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f,
                       "Cycling edit focus muted audio in screenshot fixture");
            }
            if(scene.id.endsWith("-edit-flanger")) {
                // The extra Flanger is already enabled; focus it with Shift,
                // not an off/on layer toggle which would interrupt its DSP.
                const auto oldModifiers=juce::ModifierKeys::currentModifiers;
                juce::ModifierKeys::currentModifiers=
                    juce::ModifierKeys(juce::ModifierKeys::shiftModifier);
                click(findButton(*editor,"FLANGER"),
                      "Cannot shift-focus an enabled effect in real render");
                juce::ModifierKeys::currentModifiers=oldModifiers;
                verify(processor.parameters.getRawParameterValue("layerChorus")->load()>.5f &&
                       processor.parameters.getRawParameterValue("layerFlanger")->load()>.5f,
                       "Edit focus muted the layered audio during screenshot");
            }
            if(scene.id.endsWith("-wet-only"))
                if(auto* p=processor.parameters.getParameter("nativeChorusWetOnly"))
                    p->setValueNotifyingHost(p->convertTo0to1(1024.f));
            // Three skull clicks force a refresh even when target theme is
            // already correct (the preset is applied by the host).
            for(int i=0;i<3;++i)
                click(skull,"Cannot refresh real JUCE editor");
            const int wanted=scene.id.endsWith("-graphite")?1:
                             scene.id.endsWith("-bone")?2:0;
            for(int i=0;i<3&&look->themeIndex!=wanted;++i)
                click(skull,"Cannot apply scene theme");
            verify(look->themeIndex==wanted,"Wrong screenshot theme");
            const juce::String expectedName=processor.parameters.state
                .getProperty("presetName","INIT").toString();
            verify(preset->getButtonText()==expectedName,
                   "Preset bar shows a stale factory/custom name");
            verify(scene.browser ? expectedName=="CUSTOM" : expectedName!="CUSTOM",
                   "Solo/stacked preset labels were not restored correctly");
            const int expectedMode=
                (scene.id.endsWith("-edit-flanger")||
                 scene.id.endsWith("-edit-next"))?1:desired;
            const juce::Colour tint=expectedMode==0?juce::Colour::fromRGB(75,230,172):
                 expectedMode==1?juce::Colour::fromRGB(60,203,245):
                 expectedMode==6?juce::Colour::fromRGB(154,244,77):
                 expectedMode==4?juce::Colour::fromRGB(138,160,255):
                              juce::Colour::fromRGB(246,202,131);
            verify(look->accent==tint,"Wrong focused effect accent");
            verify(int(processor.parameters.getRawParameterValue("mode")->load())==expectedMode,
                   "Wrong focused mode in screenshot");
            int selectedMacro=0;
            if(scene.id.contains("-macro"))
                selectedMacro=juce::jlimit(0,3,scene.id.fromLastOccurrenceOf(
                    "-macro",false,false).getIntValue());
            if(scene.id.endsWith("-wet-only"))selectedMacro=3;
            if(expectedMode==6) {
                verify(!wave->isVisible()&&!sync->isVisible(),"Native irrelevant controls visible");
                // Keep the four existing diagnostic scene IDs but vary native
                // Depth instead of the removed hybrid character macros.
                if(scene.id.contains("-macro")) {
                    auto* depthParam=processor.parameters.getParameter("skellyRawDepth");
                    verify(depthParam!=nullptr,"Native depth missing");
                    depthParam->setValueNotifyingHost(depthParam->convertTo0to1(float(128+selectedMacro*256)));
                    click(skull,"Refresh native depth scene");click(skull,"Refresh native depth scene");click(skull,"Refresh native depth scene");
                }
            } else {
                click(macroSelectors[size_t(selectedMacro)],"Cannot select macro");
                verify(macroDials[size_t(selectedMacro)]->isVisible(),"Wrong macro dial visibility");
                verify(wave->isVisible()==(expectedMode!=0&&expectedMode!=1)&&sync->isVisible()==(expectedMode!=0&&expectedMode!=1),"Wrong waveform/sync visibility");
            }
        };
        options.inspect=[&]{
            juce::StringArray errors;
            const auto bounds=editor->getLocalBounds();
            int count=0;
            for(int i=0;i<editor->getNumChildComponents();++i) {
                auto* c=editor->getChildComponent(i);
                if(!c||!c->isVisible())continue;
                if(!bounds.contains(c->getBounds()))
                    errors.add("Control out of bounds: "+c->getComponentID());
                if(c->getWidth()<=5||c->getHeight()<=5)
                    errors.add("Control too small: "+c->getComponentID());
                ++count;
            }
            const bool native=processor.rawFlangusRequested();
            const int focusedMode=int(processor.parameters.getRawParameterValue("mode")->load());
            const bool classic=focusedMode==0||focusedMode==1;
            for(const char* id:{"fader-order","fader-depth","fader-speed","fader-delay","fader-spread","fader-cross","fader-dry","fader-wet"}){
                auto* slider=dynamic_cast<juce::Slider*>(editor->findChildWithID(id));
                if(!slider){errors.add("Missing calibrated fader");continue;}
                const auto r=look->getSliderLayout(*slider).sliderBounds;
                if(r.getY()<slider->getHeight()*.22f||r.getBottom()>slider->getHeight()*.80f||r.getHeight()<slider->getHeight()*.40f)
                    errors.add("Fader travel does not fit calibrated well: "+juce::String(id));
            }
            for(int k:{0,1,3,4,5,6}){
                auto* label=editor->findChildWithID("knob-label-"+juce::String(k));
                if(label&&label->isVisible()&&label->getProperties().getWithDefault("valueText","").toString().isEmpty())
                    errors.add("Visible dial has no numerical value");
            }
            if(count<(native?13:classic?17:21))errors.add("Too few visible controls");
            if(editNext->isVisible()) {
                const float scale=editor->getWidth()/720.f;
                const int focused=int(processor.parameters
                    .getRawParameterValue("mode")->load(std::memory_order_relaxed));
                const char* allModes[]{"CHORUS","FLANGER","VOWEL (LEGACY)",
                    "REVERSE (LEGACY)","ORBIT","TUNED (LEGACY)",
                    "FLANGUS","DIMENSION"};
                const float boosted=juce::jmap(
                    juce::jlimit(.75f,1.f,scale),.75f,1.f,1.18f,1.f);
                const float labelWidth=juce::GlyphArrangement::getStringWidth(
                    juce::Font(juce::FontOptions(10.f*boosted,juce::Font::bold).withMetricsKind(juce::TypefaceMetricsKind::legacy)),
                    "CHARACTER / "+juce::String(allModes[juce::jlimit(0,7,focused)]));
                const float gap=editNext->getX()/scale-(383.f+labelWidth);
                if(gap<4.f||gap>14.f)
                    errors.add("Edit arrow detached from the CHARACTER title");
                const auto* first=byID(*editor,"macro-0");
                if(first&&editNext->getBottom()>first->getY())
                    errors.add("Edit arrow overlaps character macro controls");
                if(editNext->getRight()>juce::roundToInt(610.f*scale))
                    errors.add("Edit arrow overlaps the contextual tone knob");
            }
            if(currentScene.endsWith("-bone")) {
                const auto image=editor->createComponentSnapshot(
                    editor->getLocalBounds(),true);
                if(!image.isValid())
                    errors.add("Bone theme screenshot could not be captured");
                else {
                    // Measure actual scene pixels, not UI colour constants.
                    // Before this fix the mint trace at (565,213) had only
                    // 0.045 relative luminance contrast vs the ivory well.
                    const auto line=image.getPixelAt(565,213);
                    const auto well=image.getPixelAt(565,216);
                    const auto luma=[](const juce::Colour c) {
                        return (.2126f*float(c.getRed())+
                                .7152f*float(c.getGreen())+
                                .0722f*float(c.getBlue()))/255.f;
                    };
                    if(luma(well)-luma(line)<.12f)
                        errors.add("Bone scope signal too faint against panel");
                }
            }
            if(editor->getWidth()==720) {
                // Pixel check on actual JUCE output: both pixels are blank
                // signal-panel surface BELOW the oscilloscope frame (y=264).
                // The old six-rib sketch painted a visible fifth/sixth rib
                // into this area and partly behind the WAVE caption.
                const auto image=editor->createComponentSnapshot(
                    editor->getLocalBounds(),true);
                if(!image.isValid())
                    errors.add("Cannot inspect real JUCE scope pixels");
                else {
                    const auto expected=image.getPixelAt(564,269);
                    // These exact positions had visible escaped rib pixels
                    // (RGB deltas 34/41/64) in the pre-fix Midnight screenshot.
                    for(const auto point:std::array<juce::Point<int>,3>{{
                            {600,267},{590,270},{585,273}}}) {
                        const auto outside=image.getPixelAt(point.x,point.y);
                        const int diff=std::abs(int(expected.getRed())-int(outside.getRed()))
                                     +std::abs(int(expected.getGreen())-int(outside.getGreen()))
                                     +std::abs(int(expected.getBlue())-int(outside.getBlue()));
                        if(diff>10)
                            errors.add("Signal ribs escape scope into Wave label area");
                    }
                }
            }
            int shownDials=0;
            for(auto* dial:macroDials)if(dial->isVisible())++shownDials;
            if(shownDials!=(native?0:1))errors.add("Wrong character dial count");
            for(auto* btn:macroSelectors)
                if(btn->isVisible()==native)errors.add("Wrong character selector visibility");
            if(!native&&!classic&&wave->getSelectedId()==0)
                errors.add("Waveform selection is blank");
            // All interactive controls must have independent, non-overlapping
            // mouse hit areas, even at the compact 540 px editor width.
            for(int i=0;i<editor->getNumChildComponents();++i) {
                auto* a=editor->getChildComponent(i);
                if(!a||!a->isVisible()||
                    !(dynamic_cast<juce::Slider*>(a)||
                      dynamic_cast<juce::ComboBox*>(a)||
                      dynamic_cast<juce::TextButton*>(a)))continue;
                for(int j=i+1;j<editor->getNumChildComponents();++j) {
                    auto* b=editor->getChildComponent(j);
                    if(!b||!b->isVisible()||
                        !(dynamic_cast<juce::Slider*>(b)||
                          dynamic_cast<juce::ComboBox*>(b)||
                          dynamic_cast<juce::TextButton*>(b)))continue;
                    if(a->getBounds().intersects(b->getBounds()))
                        errors.add("Overlapping controls: "+a->getComponentID()+" / "+b->getComponentID());
                }
            }
            return errors;
        };
        options.mustDiffer={
            {"Skell-Flang-540-chorus-solo","Skell-Flang-540-chorus-stacked"},
            {"Skell-Flang-540-chorus-solo","Skell-Flang-540-chorus-graphite"},
            {"Skell-Flang-540-chorus-stacked","Skell-Flang-540-chorus-all-five"},
            {"Skell-Flang-720-chorus-stacked","Skell-Flang-720-chorus-edit-flanger"},
            {"Skell-Flang-720-chorus-stacked","Skell-Flang-720-chorus-edit-next"},
            {"Skell-Flang-720-dimension-solo","Skell-Flang-720-dimension-focus"},
            {"Skell-Flang-720-chorus-solo","Skell-Flang-720-chorus-wet-only"},
            {"Skell-Flang-540-flanger-solo","Skell-Flang-540-flangus-solo"},
            {"Skell-Flang-540-orbit-solo","Skell-Flang-540-dimension-solo"},
            {"Skell-Flang-720-chorus-solo","Skell-Flang-720-chorus-graphite"},
            {"Skell-Flang-720-chorus-graphite","Skell-Flang-720-chorus-bone"},
            {"Skell-Flang-720-flangus-macro0","Skell-Flang-720-flangus-macro3"}
        };
        if(!full) {
            options.mustDiffer = {
              {"Skell-Flang-720-chorus-solo","Skell-Flang-720-flanger-solo"},
              {"Skell-Flang-720-chorus-solo","Skell-Flang-720-chorus-stacked"},
              {"Skell-Flang-720-chorus-solo","Skell-Flang-720-chorus-graphite"}
            };
        }
        juce::Image probe(juce::Image::ARGB,8,8,true);
        {juce::Graphics g(probe);g.fillAll(juce::Colours::red);}
        verify(probe.getPixelAt(4,4).getRed()>200,
               "CI runner software rendering unavailable");

        const auto output=juce::File::isAbsolutePath(capturePath)
            ? juce::File(capturePath)
            : juce::File::getCurrentWorkingDirectory().getChildFile(capturePath);
        const auto report=skellcore::ui::headless::render(*editor,output,options);
        for(const auto& error:report.errors)
            std::cerr<<"Visual regression: "<<error.toStdString()<<"\n";
        verify(report.passed(),"Shared SkellCore visual regression failed");
        verify(report.captured==(full?76:4),"Wrong screenshot count for selected mode");
        if(!full) {
            const std::array<const char*,4> names{{
                "Skell-Flang-720-chorus-solo",
                "Skell-Flang-720-flanger-solo",
                "Skell-Flang-720-chorus-stacked",
                "Skell-Flang-720-chorus-graphite"}};
            constexpr int w=600,h=420;
            juce::Image sheet(juce::Image::RGB,2*w,2*h,true);
            juce::Graphics g(sheet);
            g.fillAll(juce::Colour(0xff070b0f));
            for(size_t i=0;i<names.size();++i) {
                const auto image=juce::ImageFileFormat::loadFrom(
                    output.getChildFile(juce::String(names[i])+".png"));
                verify(image.isValid(),"Missing real Flang scene for Quick4 sheet");
                g.drawImageWithin(image,int(i%2)*w+7,int(i/2)*h+7,
                                  w-14,h-14,juce::RectanglePlacement::centred);
            }
            verify(skellcore::ui::headless::writePng(
                       sheet,output.getChildFile("contact-sheet.png")),
                   "Could not save Flang Quick4 overview");
        }
        std::cout<<"SkellCore captured "<<report.captured<<" real-editor views\n";

        if(auto* old=processor.parameters.getParameter("layerMode"))
            old->setValueNotifyingHost(old->convertTo0to1(0.f));
        // Keep testing legacy Tuned playback for old FL Studio saves, although
        // that mode no longer appears as a tab in the current interface.
        if(auto* v=processor.parameters.getParameter("mode"))
            v->setValueNotifyingHost(v->convertTo0to1(5.f));
        juce::AudioBuffer<float> audio(2,64);
        juce::MidiBuffer midi;
        for(int pass=0;pass<100;++pass) {
            for(int i=0;i<64;++i){
                const float input=float(.2*std::sin(2*skellflang::pi*440.*(pass*64+i)/48000.));
                audio.setSample(0,i,input);audio.setSample(1,i,-input);
            }
            processor.processBlock(audio,midi);
            for(int ch=0;ch<2;++ch)
                for(int i=0;i<64;++i)
                    verify(std::isfinite(audio.getSample(ch,i)),"Non-finite audio output");
        }
        verify(processor.meters.confidence.load()>.78f,
               "Legacy tuned tracker lost anti-phase stereo note");
        // Verify the actual processor, not just the isolated wrapper.
        {
            SkellFlangAudioProcessor host;
            const auto set=[&](const char* id,float v){auto* q=host.parameters.getParameter(id);verify(q!=nullptr,"Missing native control");q->setValueNotifyingHost(q->convertTo0to1(v));};
            using Path=skellflang::NativeFlangerPath;
            const Path::State wanted{{0,2000,2000,118,0,0,23,1024,1024,3500,3000,2500}};
            set("mode",1);set("layerMode",1);set("layerChorus",0);set("layerFlanger",1);set("output",0);
            for(size_t k=0;k<wanted.size();++k)set(Path::ids[k],float(wanted[k]));
            verify(host.flangerSettings()==wanted,"Native Flanger parameter binding failed");
            juce::MemoryBlock saved;host.getStateInformation(saved);host.applyFactoryPreset(0);
            host.setStateInformation(saved.getData(),int(saved.getSize()));
            verify(host.flangerSettings()==wanted&&host.parameters.getRawParameterValue("layerFlanger")->load()==1.f,"Native Flanger session recall failed");
            auto legacy=host.parameters.copyState();legacy.removeProperty("nativeFlangerVersion",nullptr);
            for(auto id:Path::ids)legacy.removeChild(legacy.getChildWithProperty("id",id),nullptr);
            juce::MemoryBlock oldState;if(auto xml=legacy.createXml())juce::AudioProcessor::copyXmlToBinary(*xml,oldState);
            host.setStateInformation(oldState.getData(),int(oldState.getSize()));
            verify(Path::valid(host.flangerSettings())&&host.flangerSettings()!=wanted,"Legacy Flanger did not migrate");
            host.setStateInformation(saved.getData(),int(saved.getSize()));
            for(int sr:{32000,44100,48000,96000,192000}){
                host.prepareToPlay(sr,64);skelly::flangerfx::Engine reference;reference.prepare(sr);reference.load(wanted);reference.enable();
                juce::AudioBuffer<float> b(2,64);juce::MidiBuffer midi;
                float error=0.f;
                for(int j=0;j<400;++j){std::array<float,128> input{},expected{};for(int k=0;k<64;++k){input[2*k]=.15f*std::sin((j*64+k)*.024f);input[2*k+1]=.12f*std::cos((j*64+k)*.035f);b.setSample(0,k,input[2*k]);b.setSample(1,k,input[2*k+1]);}reference.render(input.data(),expected.data(),64);host.processBlock(b,midi);for(int k=0;k<64;++k)for(int ch=0;ch<2;++ch)error=std::max(error,std::abs(b.getSample(ch,k)-expected[2*k+ch]));}
                verify(error<1e-6f,("Host native Flanger differs from recovered DSP at "+juce::String(sr)+" Hz: "+juce::String(error,8)).toRawUTF8());
                verify(host.getLatencySamples()==0,"Native Flanger reported added latency");host.releaseResources();
            }
            std::cout<<"Native Flanger: five-rate processor parity, exact raw state recall and legacy migration passed\n";
        }
        // Host-level regression: restore complete VST3 state and confirm
        // factory mode, preset name and master controls survive save/reload.
        legacyPreset(9);
        juce::MemoryBlock session;
        processor.getStateInformation(session);
        verify(session.getSize()>100,"VST3 session state was not serialized");
        legacyPreset(0);
        verify(int(processor.parameters.getRawParameterValue("mode")->load())==0,
               "State fixture did not reset to Chorus");
        processor.setStateInformation(session.getData(),int(session.getSize()));
        verify(int(processor.parameters.getRawParameterValue("mode")->load())==6,
               "Restored session lost Flangus mode");
        verify(processor.parameters.state.getProperty("presetName").toString()=="Flangus Jet",
               "Restored session lost preset identity");

        // Verify new factory choices and complete state recall.
        for(int index:{16,17,18}) {
            processor.applyFactoryPreset(index);
            const bool isFlangus=index==18;
            const auto* name=index==16?skellflang::flfactory::chorusDefaultName:
                index==17?skellflang::flfactory::chorusLowEnhanceName:skellflang::flfactory::flangusDefaultName;
            const auto expectedChorus=index==17?skellflang::flfactory::chorusLowEnhance:skellflang::flfactory::chorusDefault;
            const auto check=[&] {
                verify(processor.parameters.state.getProperty("presetName").toString()==name,"FL factory name lost");
                verify(int(processor.parameters.getRawParameterValue("mode")->load())==(isFlangus?6:0),"FL factory wrong engine");
                for(std::size_t k=0;k<SkellFlangAudioProcessor::layerModes.size();++k)
                    verify((processor.parameters.getRawParameterValue(SkellFlangAudioProcessor::layerParameterIDs[k])->load()>.5f)==(SkellFlangAudioProcessor::layerModes[k]==(isFlangus?6:0)),"FL factory not solo");
#if defined(SKELLFLANG_RAW_ENGINE)
                if(isFlangus)verify(processor.rawFlangusSettings()==skellflang::flfactory::flangusDefault,"FL Flangus raw settings mismatch");
#endif
                if(!isFlangus)verify(processor.classicChorusSettings()==expectedChorus,"FL Chorus raw settings mismatch");
                verify(processor.parameters.getRawParameterValue("output")->load()==0.f,"FL factory unexpected output gain");
            };
            check();juce::MemoryBlock saved;processor.getStateInformation(saved);
            processor.applyFactoryPreset(5);
            processor.setStateInformation(saved.getData(),int(saved.getSize()));check();
        }
        processor.applyFactoryPreset(0);
        verify(processor.classicChorusSettings()==skellflang::classicchorus::defaults&&processor.parameters.state.getProperty("presetName").toString()=="INIT","Existing INIT changed");
        // New layer flags must round-trip through a VST3 project state.
        legacyPreset(7); // Flangus Glow
        auto* orbitFlag=processor.parameters.getParameter("layerOrbit");
        orbitFlag->setValueNotifyingHost(orbitFlag->convertTo0to1(1.f));
        juce::MemoryBlock layerSession;
        processor.getStateInformation(layerSession);
        legacyPreset(0);
        processor.setStateInformation(layerSession.getData(),int(layerSession.getSize()));
        verify(processor.parameters.getRawParameterValue("layerMode")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerFlangus")->load()>.5f &&
               processor.parameters.getRawParameterValue("layerOrbit")->load()>.5f,
               "Layer stack was not restored from saved FL Studio state");

        // The appended trial parameter must recall, and loading a pre-trial
        // session must not inherit the last loaded enhanced setting.
        auto* enhanced=processor.parameters.getParameter("enhancedMotion");
        verify(enhanced!=nullptr,"Missing enhanced motion parameter");
        enhanced->setValueNotifyingHost(1.f);
        juce::MemoryBlock trialState;
        processor.getStateInformation(trialState);
        legacyPreset(10);
        verify(enhanced->getValue()==0.f,"Legacy factory selected experimental motion");
        processor.setStateInformation(trialState.getData(),int(trialState.getSize()));
        verify(enhanced->getValue()==1.f,"Enhanced motion recall failed");
        auto oldTree=processor.parameters.copyState();
        auto trialChild=oldTree.getChildWithProperty("id","enhancedMotion");
        verify(trialChild.isValid(),"Trial parameter missing in state tree");
        oldTree.removeChild(trialChild,nullptr);
        juce::MemoryBlock oldSession;
        if(auto xml=oldTree.createXml())juce::AudioProcessor::copyXmlToBinary(*xml,oldSession);
        processor.setStateInformation(oldSession.getData(),int(oldSession.getSize()));
        verify(enhanced->getValue()==0.f,"Pre-trial state inherited enhanced motion");

        // Audio must actually differ with two independent engines, without
        // duplicated dry gain or nonfinite output. Compare identical inputs.
        const auto measure=[&](bool layeredFlanger) {
            legacyPreset(0);
            auto* flangerFlag=processor.parameters.getParameter("layerFlanger");
            flangerFlag->setValueNotifyingHost(
                flangerFlag->convertTo0to1(layeredFlanger?1.f:0.f));
            processor.prepareToPlay(48000.,128);
            juce::AudioBuffer<float> signal(2,128);
            juce::MidiBuffer none;
            std::array<float,512> tail{};
            for(int block=0;block<150;++block) {
                for(int i=0;i<128;++i) {
                    const double t=double(block*128+i)/48000.;
                    const float input=float(.21*std::sin(2.*skellflang::pi*173.*t)
                                           +.07*std::sin(2.*skellflang::pi*461.*t));
                    signal.setSample(0,i,input);
                    signal.setSample(1,i,-input);
                }
                processor.processBlock(signal,none);
                for(int i=0;i<128;++i) {
                    const float l=signal.getSample(0,i);
                    const float r=signal.getSample(1,i);
                    verify(std::isfinite(l)&&std::isfinite(r),
                           "Stacking created a non-finite audio sample");
                    verify(std::abs(l)<4.f&&std::abs(r)<4.f,
                           "Stacking exceeded safe normal headroom");
                    if(block>=146)
                        tail[size_t((block-146)*128+i)]=l;
                }
            }
            processor.releaseResources();
            return tail;
        };
        const auto solo=measure(false);
        const auto stacked=measure(true);
        double audibleDifference=0.;
        for(size_t i=0;i<solo.size();++i)
            audibleDifference+=std::abs(double(solo[i])-stacked[i]);
        verify(audibleDifference>.05,
               "Layer Stack enabled two flags but did not combine two engines");

        // Real processor mono/stereo/variable-block smoke at four host rates;
        // test abrupt mode changes, crossfeed, feedback and morph automation.
        const std::array<int,5> visibleModeIds{0,1,6,4,7};
        const std::array<int,5> blockSizes{1,17,64,257,512};
        for(const double sampleRate:std::array<double,4>{44100.,48000.,96000.,192000.}) {
            processor.prepareToPlay(sampleRate,512);
            verify(processor.getLatencySamples()==0,
                   "Sample-rate change broke declared zero-latency contract");
            for(const int channels:std::array<int,2>{1,2})
                for(const int samples:blockSizes)
                    for(const int selectedMode:visibleModeIds) {
                        auto* modeParameter=processor.parameters.getParameter("mode");
                        modeParameter->setValueNotifyingHost(
                            modeParameter->convertTo0to1(float(selectedMode)));
                        auto* feedback=processor.parameters.getParameter("feedback");
                        feedback->setValueNotifyingHost(
                            feedback->convertTo0to1(selectedMode==1?-.87f:.81f));
                        auto* morphParameter=processor.parameters.getParameter("morph");
                        morphParameter->setValueNotifyingHost(
                            morphParameter->convertTo0to1(selectedMode==4?.57f:.0f));
                        juce::AudioBuffer<float> hostAudio(channels,samples);
                        juce::MidiBuffer noMidi;
                        for(int block=0;block<5;++block) {
                            for(int ch=0;ch<channels;++ch)
                                for(int i=0;i<samples;++i) {
                                    const double tick=double(block*samples+i);
                                    const float x=float(.22*std::sin(2.*skellflang::pi*
                                        (ch?347.:173.)*tick/sampleRate));
                                    hostAudio.setSample(ch,i,x);
                                }
                            processor.processBlock(hostAudio,noMidi);
                            for(int ch=0;ch<channels;++ch)
                                for(int i=0;i<samples;++i) {
                                    const auto y=hostAudio.getSample(ch,i);
                                    verify(std::isfinite(y),
                                           "Non-finite output under host-rate/block automation");
                                    verify(std::abs(y)<=4.f,
                                           "Unsafe gain under host-rate/block automation");
                                }
                        }
                    }
            processor.releaseResources();
        }

        // The audio bypass must return exactly the supplied signal after its
        // finite smoothing ramp; this also protects saved DAW dry headroom.
        processor.prepareToPlay(48000.,256);
        if(auto* bypass=processor.parameters.getParameter("power"))
            bypass->setValueNotifyingHost(bypass->convertTo0to1(0.f));
        juce::MidiBuffer noMidi;
        juce::AudioBuffer<float> audioForBypass(2,256);
        for(int block=0;block<14;++block) {
            for(int i=0;i<256;++i) {
                const float sample=float(.27*std::sin(2.*skellflang::pi*
                    330.*(block*256+i)/48000.));
                audioForBypass.setSample(0,i,sample);
                audioForBypass.setSample(1,i,-sample);
            }
            processor.processBlock(audioForBypass,noMidi);
            if(block==13)for(int i=0;i<256;++i) {
                const float expected=float(.27*std::sin(2.*skellflang::pi*
                    330.*(block*256+i)/48000.));
                verify(std::abs(audioForBypass.getSample(0,i)-expected)<1.e-6f,
                       "Effect bypass altered left input");
                verify(std::abs(audioForBypass.getSample(1,i)+expected)<1.e-6f,
                       "Effect bypass altered right input");
            }
        }
        processor.releaseResources();
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"Skell-Flang v0.9 UI test failed: "<<e.what()<<"\n";
        return 1;
    }
}
