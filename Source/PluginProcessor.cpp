#include "PluginProcessor.h"
#include "FLFactoryPresets.h"
#include "PluginEditor.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>

namespace {
using State=juce::AudioProcessorValueTreeState;
using PID=juce::ParameterID;
void parameter(State::ParameterLayout& p,const char* id,const char* title,float def,float lo=0,float hi=1){
    p.add(std::make_unique<juce::AudioParameterFloat>(PID{id,1},title,juce::NormalisableRange<float>(lo,hi),def));
}
void boolean(State::ParameterLayout& p,const char* id,const char* title,bool def=false){
    p.add(std::make_unique<juce::AudioParameterBool>(PID{id,1},title,def));
}
void choice(State::ParameterLayout& p,const char* id,const char* title,juce::StringArray values,int def=0){
    p.add(std::make_unique<juce::AudioParameterChoice>(PID{id,1},title,values,def));
}
float curve(float v) {return v<.002f?0.f:std::pow(std::clamp(v,0.f,1.f),1.5f);}
}
State::ParameterLayout SkellFlangAudioProcessor::createLayout(){
    State::ParameterLayout p;
    boolean(p,"power","Power",true);
    choice(p,"mode","Mode",{"Chorus","Flanger","Vowel (legacy)","Reverse (legacy)","Orbit","Tuned (legacy)","Flangus","Dimension"});
    choice(p,"morphTarget","Morph Target",{"Chorus","Flanger","Vowel (legacy)","Reverse (legacy)","Orbit","Tuned (legacy)","Flangus","Dimension"},1);
    parameter(p,"morph","Morph",0);
    p.add(std::make_unique<juce::AudioParameterInt>(PID{"order",1},"Order",1,8,3));
    parameter(p,"depth","Depth",.5f);parameter(p,"speed","Speed",.3f);
    parameter(p,"delay","Delay",.5f);parameter(p,"spread","Spread",.5f);
    parameter(p,"cross","Crossfeed",.2f);parameter(p,"dry","Dry",.72f);
    parameter(p,"wet","Wet",.55f);parameter(p,"feedback","Feedback",.15f,-.9f,.9f);
    parameter(p,"tone","Tone",.67f);parameter(p,"output","Output",0,-12,12);
    for(int i=0;i<4;++i)parameter(p,("extra"+juce::String(i)).toRawUTF8(),
                                  ("Mode Control "+juce::String(i+1)).toRawUTF8(),.5f);
    choice(p,"lfoShape","LFO Shape",{"Sine","Triangle","Saw Up","Saw Down","Square"});
    boolean(p,"lfoSync","Tempo Sync");
    choice(p,"tnSource","Tune Source",{"Follow","Key"});
    choice(p,"tnRoot","Root",{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"});
    choice(p,"tnScale","Scale",{"Major","Minor","Pentatonic","Chromatic"});
    // Append-only IDs: legacy mode/morph automation must never be renumbered.
    // Old sessions without layerMode continue to use their original DSP path.
    boolean(p,"layerMode","Layer Stack Enabled",true);
    boolean(p,"layerChorus","Layer Chorus",true);
    boolean(p,"layerFlanger","Layer Flanger");
    boolean(p,"layerFlangus","Layer Flangus");
    boolean(p,"layerOrbit","Layer Orbit");
    boolean(p,"layerDimension","Layer Dimension");
#if defined(SKELLFLANG_RAW_ENGINE)
    // Separate integer controls: do not remap or recycle legacy rack parameters.
    boolean(p,skellflang::RawFlangusPath::enabledId,"Native Flangus (retained state ID)",true);
    for(int i=0;i<skell::flangusfx::params;++i) {
        const auto k=static_cast<std::size_t>(i);
        p.add(std::make_unique<juce::AudioParameterInt>(
            PID{skellflang::RawFlangusPath::ids[k],1},
            juce::String("Raw Flangus ")+skell::flangusfx::paramName(i),
            skell::flangusfx::rawMin[k],skell::flangusfx::rawMax[k],skell::flangusfx::defaults[k]));
    }
#endif
    boolean(p,"enhancedMotion","Enhanced Motion (Dimension)",false);
#if defined(SKELLFLANG_RAW_ENGINE)
    boolean(p,"skellyRawExclusiveLegacy","Recall older exclusive native session",false);
#endif
    for(std::size_t k=0;k<skellflang::classicchorus::ids.size();++k)
        p.add(std::make_unique<juce::AudioParameterInt>(
            PID{skellflang::classicchorus::ids[k],1},
            juce::String("Chorus ")+skellflang::classicchorus::names[k],0,
            skellflang::classicchorus::maximum[k],skellflang::classicchorus::defaults[k]));
    for(size_t k=0;k<skellflang::NativeFlangerPath::ids.size();++k)
        p.add(std::make_unique<juce::AudioParameterInt>(PID{skellflang::NativeFlangerPath::ids[k],1},
            juce::String("Flanger ")+skelly::flangerfx::paramName(int(k)),0,
            skellflang::NativeFlangerPath::maximum[k],skellflang::NativeFlangerPath::defaults[k]));
    return p;
}
SkellFlangAudioProcessor::SkellFlangAudioProcessor()
: AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                                .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
  parameters(*this,nullptr,"SKELLFLANG",createLayout()) {
    parameters.state.setProperty("presetName","INIT",nullptr);
    const auto bind=[this](auto& pointers,const auto& ids){
        for(size_t k=0;k<ids.size();++k)pointers[k]=parameters.getRawParameterValue(ids[k]);
    };
    bind(rawCache,rawIDs);bind(layerCache,layerParameterIDs);
    bind(chorusCache,skellflang::classicchorus::ids);
    bind(flangerCache,skellflang::NativeFlangerPath::ids);
#if defined(SKELLFLANG_RAW_ENGINE)
    bind(flangusCache,skellflang::RawFlangusPath::ids);
#endif
}
bool SkellFlangAudioProcessor::isBusesLayoutSupported(const BusesLayout& l)const {
    const auto input=l.getMainInputChannelSet();
    return (input==juce::AudioChannelSet::mono()||input==juce::AudioChannelSet::stereo())
             && l.getMainOutputChannelSet()==input;
}
void SkellFlangAudioProcessor::prepareToPlay(double sr,int) {
    rate=std::max(8000.0,sr);
    engines.prepare(rate);bankWasAudible.fill(false);pitchTracker.prepare(rate);crossfade.prepare();
    const bool chorusActive=raw(RawParam::layerMode)>.5f?raw(RawParam::layerChorus)>.5f:
        (int(raw(RawParam::mode))==0||(int(raw(RawParam::morphTarget))==0&&raw(RawParam::morph)>0.f));
    const bool flangerActive=raw(RawParam::layerMode)>.5f?raw(RawParam::layerFlanger)>.5f:
        (int(raw(RawParam::mode))==1||(int(raw(RawParam::morphTarget))==1&&raw(RawParam::morph)>0.f));
    nativeFlanger.prepare(sr,flangerSettings(),flangerActive);
    classicStatus.store(classicChorus.prepare(sr,classicChorusSettings(),chorusActive)?1:0,std::memory_order_release);
#if defined(SKELLFLANG_RAW_ENGINE)
    const bool nativeActive=rawFlangusExclusive() || (raw(RawParam::layerMode)>.5f && raw(RawParam::layerFlangus)>.5f) || (raw(RawParam::layerMode)<.5f && (int(raw(RawParam::mode))==6 || (int(raw(RawParam::morphTarget))==6&&raw(RawParam::morph)>0.f)));
    const bool prepared=rawFlangus.prepare(sr,rawFlangusSettings(),nativeActive);
    rawStatus.store(prepared?1:0,std::memory_order_release);
#endif
    for(auto& smoother:controlSmoothers)smoother.prepare(rate);
    dryMix.reset(rate,.006);wetMix.reset(rate,.006);outputMix.reset(rate,.006);
    powerMix.reset(rate,.005);morphMix.reset(rate,.025);
    crossMix.reset(rate,.006);
    for(size_t i=0;i<layerGains.size();++i) {
        layerGains[i].reset(rate,.025);
        layerGains[i].setCurrentAndTargetValue(
            readRaw(layerCache[i])>.5f?1.f:0.f);
    }
    // Initialise from restored host state: no startup snap from hardcoded gains.
    dryMix.setCurrentAndTargetValue(curve(raw(RawParam::dry)));
    wetMix.setCurrentAndTargetValue(curve(raw(RawParam::wet)));
    outputMix.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(raw(RawParam::output)));
    powerMix.setCurrentAndTargetValue(raw(RawParam::power)>.5f?1.f:0.f);
    morphMix.setCurrentAndTargetValue(std::clamp(raw(RawParam::morph),0.f,1.f));
    crossMix.setCurrentAndTargetValue(std::clamp(raw(RawParam::cross),0.f,1.f));
    active=std::clamp(int(raw(RawParam::mode)),0,7);previous=active;remaining=0;
    transition=std::max(1,int(rate*.04));
    holdL=holdR=cpuDisplay=0.f;
    pitchFromSide=false;
    scopeStride=std::max(1,int(std::lround(rate/1500.0)));
    scopeCounter=0;scopeIndex=0;
    meters.scopeNext.store(0,std::memory_order_relaxed);
    for(auto& v:meters.scope)v.store(0.f,std::memory_order_relaxed);
    setLatencySamples(0); // No artificial PDC mismatch between dry and wet.
}

skellflang::classicchorus::State SkellFlangAudioProcessor::classicChorusSettings() const noexcept {
    auto s=skellflang::classicchorus::defaults;
    for(std::size_t k=0;k<s.size();++k) {
        const float v=readRaw(chorusCache[k]);
        if(std::isfinite(v))s[k]=int(std::lround(std::clamp(v,0.f,float(skellflang::classicchorus::maximum[k]))));
    }
    return s;
}
skellflang::NativeFlangerPath::State SkellFlangAudioProcessor::flangerSettings() const noexcept {
    auto s=skellflang::NativeFlangerPath::defaults;
    for(size_t k=0;k<s.size();++k){const float v=readRaw(flangerCache[k]);if(std::isfinite(v))s[k]=int(std::lround(std::clamp(v,0.f,float(skellflang::NativeFlangerPath::maximum[k]))));}
    return s;
}
#if defined(SKELLFLANG_RAW_ENGINE)
void SkellFlangAudioProcessor::reset() {
    rawFlangus.reset();classicChorus.reset();nativeFlanger.reset();
    for(int mode:{2,3,4,5,7})engines.resetMode(mode);
    bankWasAudible.fill(false);pitchTracker.prepare(rate);pitchFromSide=false;
    remaining=0;previous=active;
}
bool SkellFlangAudioProcessor::rawFlangusRequested()const noexcept {
    return int(raw(RawParam::mode))==6;
}
bool SkellFlangAudioProcessor::rawFlangusExclusive()const noexcept {
    return rawFlangusRequested()&&raw(RawParam::skellyRawExclusiveLegacy)>.5f;
}
skellflang::RawFlangusPath::State SkellFlangAudioProcessor::rawFlangusSettings()const noexcept {
    auto s=skell::flangusfx::defaults;
    for(std::size_t k=0;k<s.size();++k) {
        const float v=readRaw(flangusCache[k]);
        if(std::isfinite(v))s[k]=int(std::lround(std::clamp(v,float(skell::flangusfx::rawMin[k]),float(skell::flangusfx::rawMax[k]))));
    }
    return s;
}
#endif
skellflang::Controls SkellFlangAudioProcessor::settings(int mode)const noexcept {
    skellflang::Controls p;
    p.motionQuality=mode==4?1.f:raw(RawParam::enhancedMotion);
    p.mode=mode;p.order=std::clamp(int(raw(RawParam::order)),1,8);
    p.depth=raw(RawParam::depth);p.speed=raw(RawParam::speed);p.delay=raw(RawParam::delay);
    p.spread=raw(RawParam::spread);p.cross=raw(RawParam::cross);
    p.feedback=raw(RawParam::feedback);p.tone=raw(RawParam::tone);
    p.shape=int(raw(RawParam::lfoShape));p.sync=raw(RawParam::lfoSync)>.5f;
    p.tuneSource=int(raw(RawParam::tnSource));p.root=int(raw(RawParam::tnRoot));p.scale=int(raw(RawParam::tnScale));
    p.extras[0]=raw(RawParam::extra0);p.extras[1]=raw(RawParam::extra1);
    p.extras[2]=raw(RawParam::extra2);p.extras[3]=raw(RawParam::extra3);
    p.bpm=meters.bpm.load(std::memory_order_relaxed);
    p.pitch=pitchTracker.pitch();p.confidence=pitchTracker.conf();
    return p;
}
void SkellFlangAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer&){
    juce::ScopedNoDenormals noDenormals;
    const auto stamp=juce::Time::getHighResolutionTicks();
    const int channels=buffer.getNumChannels(),length=buffer.getNumSamples();
    if(channels<1||length<=0)return;
    if(auto* ph=getPlayHead())if(auto pos=ph->getPosition())
        if(auto bpm=pos->getBpm())if(std::isfinite(*bpm)&&*bpm>=20&&*bpm<=400)
            meters.bpm.store(float(*bpm),std::memory_order_relaxed);
    const bool layered=raw(RawParam::layerMode)>.5f;
    const int selected=std::clamp(int(raw(RawParam::mode)),0,7);
    if(selected!=active){previous=active;active=selected;remaining=layered?0:transition;}
    const int target=std::clamp(int(raw(RawParam::morphTarget)),0,7);
    const auto primary=layered?skellflang::Controls{}:settings(active);
    const auto secondary=layered?skellflang::Controls{}:settings(target);
    const auto former=layered?skellflang::Controls{}:settings(previous);
    std::array<skellflang::Controls,5> layerControls{};
    bool anyLayerTarget=false,allSettled=true,stableLayerOn=false;
    int soloIndex=-1,enabledCount=0;
    std::array<size_t,5> genericLayers{};
    std::array<bool,5> layerEnabled{};
    size_t genericCount=0;
    for(size_t k=0;k<layerModes.size();++k) {
        const bool enabled=layerEnabled[k]=layered&&readRaw(layerCache[k])>.5f;
        layerGains[k].setTargetValue(enabled?1.f:0.f);
        if(enabled){anyLayerTarget=true;soloIndex=int(k);++enabledCount;}
        allSettled=allSettled&&!layerGains[k].isSmoothing();
        stableLayerOn=stableLayerOn||(enabled&&!layerGains[k].isSmoothing()&&layerGains[k].getCurrentValue()==1.f);
        if(layered&&(enabled||layerGains[k].getCurrentValue()>0.f)&&layerModes[k]!=0&&layerModes[k]!=1&&layerModes[k]!=6) {
            layerControls[k]=settings(layerModes[k]);
            controlSmoothers[size_t(layerModes[k])].beginConstantBlock();
            if(enabled)genericLayers[genericCount++]=k;
        }
    }
    const bool settledSolo=layered&&allSettled&&enabledCount==1;
    const bool settledStack=layered&&allSettled&&enabledCount>1;
    const float settledSum=float(enabledCount);
    const float settledFlanger=settledStack&&layerGains[1].getCurrentValue()>0.f?1.f/settledSum:0.f;
    const float settledClassic=settledStack&&layerGains[0].getCurrentValue()>0.f?1.f/settledSum:0.f;
#if defined(SKELLFLANG_RAW_ENGINE)
    const float settledNative=settledStack&&layerGains[2].getCurrentValue()>0.f?1.f/settledSum:0.f;
#endif
    // Host automation can temporarily toggle all five switches off within
    // a block: process the focused mode instead of emitting an abrupt silence.
    const int fallbackLayer=std::find(layerModes.begin(),layerModes.end(),active)
                               !=layerModes.end()?active:0;
    const auto fallbackControls=layered&&!anyLayerTarget?settings(fallbackLayer):skellflang::Controls{};
    dryMix.setTargetValue(curve(raw(RawParam::dry)));wetMix.setTargetValue(curve(raw(RawParam::wet)));
    outputMix.setTargetValue(juce::Decibels::decibelsToGain(raw(RawParam::output)));
    powerMix.setTargetValue(raw(RawParam::power)>.5f?1.f:0.f);
    const float requestedMorph=std::clamp(raw(RawParam::morph),0.f,1.f);
    morphMix.setTargetValue(requestedMorph);
    crossMix.setTargetValue(std::clamp(raw(RawParam::cross),0.f,1.f));
    float peakL=0,peakR=0;
    auto* left=buffer.getWritePointer(0);
    auto* right=channels>1?buffer.getWritePointer(1):nullptr;
    const bool wantsClassic=(layered&&(layerEnabled[0]||layerGains[0].getCurrentValue()>0.f||(!anyLayerTarget&&fallbackLayer==0)))||
        (!layered&&(active==0||(target==0&&(requestedMorph>0.f||morphMix.getCurrentValue()>0.f))||(previous==0&&remaining>0)));
    classicChorus.beginBlock(wantsClassic,classicChorusSettings());
    const bool wantsFlanger=(layered&&(layerEnabled[1]||layerGains[1].getCurrentValue()>0.f||(!anyLayerTarget&&fallbackLayer==1)))||
        (!layered&&(active==1||(target==1&&(requestedMorph>0.f||morphMix.getCurrentValue()>0.f))||(previous==1&&remaining>0)));
    nativeFlanger.beginBlock(wantsFlanger,wantsFlanger?flangerSettings():skellflang::NativeFlangerPath::defaults);
#if defined(SKELLFLANG_RAW_ENGINE)
    const bool exclusiveNative=rawFlangusExclusive();
    const bool wantsNative=exclusiveNative || (layered &&
        (layerEnabled[2]||layerGains[2].getCurrentValue()>0.f||(!anyLayerTarget&&fallbackLayer==6))) ||
        (!layered&&(active==6 || (target==6&&(requestedMorph>0.f||morphMix.getCurrentValue()>0.f)) || (previous==6&&remaining>0)));
    rawFlangus.beginBlock(wantsNative,rawFlangusSettings());
#endif
    // Prevent old delay/feedback audio leaking after an effect was switched
    // off, then reselected. Keep still-fading modes intact. The host reset
    // invalidates this set; clearing happens at the next required block.
    std::array<bool,8> bankNeeded{};
    if(layered) {
        for(std::size_t k=0;k<layerModes.size();++k)
            if(layerEnabled[k]||layerGains[k].getCurrentValue()>0.f)
                bankNeeded[size_t(layerModes[k])]=true;
        if(!anyLayerTarget)bankNeeded[size_t(fallbackLayer)]=true;
    } else {
        bankNeeded[size_t(active)]=true;
        if(requestedMorph>0.f||morphMix.getCurrentValue()>0.f)bankNeeded[size_t(target)]=true;
        if(remaining>0)bankNeeded[size_t(previous)]=true;
    }
    for(int mode:{2,3,4,5,7})
        if(bankNeeded[size_t(mode)]&&!bankWasAudible[size_t(mode)])engines.resetMode(mode);
    bankWasAudible=bankNeeded;
    const bool tracking=!layered && (active==5 || (target==5 && requestedMorph>.0001f)
                        || (previous==5 && remaining>0));
    if(tracking && right) {
        // Correlation-aware mid/side tracking prevents opposite-polarity stereo
        // from cancelling the tuner input. One block RMS decision with
        // hysteresis avoids samplewise channel switching/distortion.
        double midEnergy=0.,sideEnergy=0.;
        for(int i=0;i<length;++i) {
            const double l=std::isfinite(left[i])?double(left[i]):0.;
            const double r=std::isfinite(right[i])?double(right[i]):0.;
            midEnergy+=(l+r)*(l+r);
            sideEnergy+=(l-r)*(l-r);
        }
        if(sideEnergy>midEnergy*1.2) pitchFromSide=true;
        else if(midEnergy>sideEnergy*1.2) pitchFromSide=false;
    }
    const bool renderGenericBlocks=(settledSolo||settledStack)&&genericCount>0;
    // A settled active layer guarantees the fallback is never needed during
    // these transitions. Precompute the exact sample-clock ramps and render
    // the independent generic engines contiguously, including fade-outs.
    const bool renderTransitionBlocks=layered&&!allSettled&&stableLayerOn;
    // Independent layers share only the input, not state. Process each
    // settled generic engine contiguously to improve instruction/cache locality.
    // Transitional layers keep the per-sample path so their history is exact.
    const auto renderGeneric=[&](auto modeTag,size_t k,int offset,int n) noexcept {
        constexpr int mode=decltype(modeTag)::value;
        auto& dst=genericScratch[k-3];auto& smoother=controlSmoothers[size_t(mode)];
        for(int j=0;j<n;++j){
            if(renderTransitionBlocks&&layerGainScratch[k][size_t(j)]<1.e-5f)continue;
            const float a=std::isfinite(left[offset+j])?left[offset+j]:0.f;
            const float b=right?(std::isfinite(right[offset+j])?right[offset+j]:0.f):a;
            const auto& controls=smoother.nextConstantBlock(layerControls[k]);
            dst[size_t(j)]=engines.processMode<mode>(mode,a,b,controls);
        }
    };
    for(int i=0;i<length;++i) {
        if((renderGenericBlocks||renderTransitionBlocks)&&i%512==0){
            const int n=std::min(512,length-i);
            if(renderTransitionBlocks){
                for(size_t k=0;k<layerGains.size();++k)
                    for(int j=0;j<n;++j)layerGainScratch[k][size_t(j)]=layerGains[k].getNextValue();
                for(size_t k=3;k<layerModes.size();++k){
                    if(layerModes[k]==4)renderGeneric(std::integral_constant<int,4>{},k,i,n);
                    else renderGeneric(std::integral_constant<int,7>{},k,i,n);
                }
            }else for(size_t j=0;j<genericCount;++j){
                const auto k=genericLayers[j];
                if(layerModes[k]==4)renderGeneric(std::integral_constant<int,4>{},k,i,n);
                else renderGeneric(std::integral_constant<int,7>{},k,i,n);
            }
        }
        if(i%skellflang::NativeFlangerPath::chunkSize==0)
            nativeFlanger.renderChunk(left+i,right?right+i:nullptr,std::min(skellflang::NativeFlangerPath::chunkSize,length-i));
        if(i%skellflang::NativeClassicChorusPath::chunkSize==0)
            classicChorus.renderChunk(left+i,right?right+i:nullptr,std::min(skellflang::NativeClassicChorusPath::chunkSize,length-i));
#if defined(SKELLFLANG_RAW_ENGINE)
        if(i%skellflang::RawFlangusPath::chunkSize==0)
            rawFlangus.renderChunk(left+i,right?right+i:nullptr,
                std::min(skellflang::RawFlangusPath::chunkSize,length-i));
#endif
        const float a=std::isfinite(left[i])?left[i]:0.f;
        const float b=right?(std::isfinite(right[i])?right[i]:0.f):a;
        if(tracking)
            pitchTracker.push(.5f*(a+(pitchFromSide?-b:b)));
        const float cross=crossMix.getNextValue();
        std::array<float,2> wet{};
        float classicFraction=0.f,flangerFraction=0.f;
#if defined(SKELLFLANG_RAW_ENGINE)
        float nativeFraction=0.f;
#endif
        if(settledSolo) {
            // The common recording case: exactly one settled layer. Do not
            // run dummy native bank entries or sum/divide a one-item mixer.
            const auto k=std::size_t(soloIndex);
            const int mode=layerModes[k];
            if(mode==0)classicFraction=1.f;
            else if(mode==1)flangerFraction=1.f;
#if defined(SKELLFLANG_RAW_ENGINE)
            else if(mode==6)nativeFraction=1.f;
#endif
            else {
                wet=genericScratch[k-3][size_t(i%512)];
                if(mode!=4)wet=skellflang::stereoCrossfeed(wet[0],wet[1],cross);
            }
            morphMix.getNextValue();
        } else if(settledStack) {
            // Steady-state stack: all enabled weights are exactly one, and
            // inactive weights are zero. Keep identical accumulation order
            // and normalization without five ramps/branches per sample.
            classicFraction=settledClassic;flangerFraction=settledFlanger;
#if defined(SKELLFLANG_RAW_ENGINE)
            nativeFraction=settledNative;
#endif
            for(size_t j=0;j<genericCount;++j) {
                const auto k=genericLayers[j];const int mode=layerModes[k];
                auto effect=genericScratch[k-3][size_t(i%512)];
                if(mode!=4)effect=skellflang::stereoCrossfeed(effect[0],effect[1],cross);
                wet[0]+=effect[0];wet[1]+=effect[1];
            }
            wet[0]/=settledSum;wet[1]/=settledSum;
            morphMix.getNextValue();
        } else if(layered) {
            float sum=0.f;
            // Independent DSP state for each engine. Mix only wet signals;
            // the dry channel is added exactly once below.
            for(size_t k=0;k<layerModes.size();++k) {
                const float gain=renderTransitionBlocks?layerGainScratch[k][size_t(i%512)]:layerGains[k].getNextValue();
                if(gain<1.0e-5f)continue;
                const int mode=layerModes[k];
                // Native paths render their own full mix; their dummy bank
                // entries and generic controls do not contribute a signal.
                if(mode==0){classicFraction=gain;sum+=gain;continue;}
                if(mode==1){flangerFraction=gain;sum+=gain;continue;}
#if defined(SKELLFLANG_RAW_ENGINE)
                if(mode==6){nativeFraction=gain;sum+=gain;continue;}
#endif
                std::array<float,2> effect;
                if(renderTransitionBlocks)effect=genericScratch[k-3][size_t(i%512)];
                else {
                    const auto& controls=controlSmoothers[size_t(mode)].nextConstantBlock(layerControls[k]);
                    effect=engines.process(mode,a,b,controls);
                }
                // Orbit revision 4 controls its own stereo field.
                if(mode!=4)
                    effect=skellflang::stereoCrossfeed(effect[0],effect[1],cross);
                wet[0]+=gain*effect[0];
                wet[1]+=gain*effect[1];
                sum+=gain;
            }
            if(sum>1.0e-6f) {
                wet[0]/=sum;wet[1]/=sum;
#if defined(SKELLFLANG_RAW_ENGINE)
                nativeFraction/=sum;
                classicFraction/=sum;flangerFraction/=sum;
#endif
            } else {
                auto controls=controlSmoothers[size_t(fallbackLayer)].next(
                    fallbackControls);
                wet=engines.process(fallbackLayer,a,b,controls);
                if(fallbackLayer!=4)
                    wet=skellflang::stereoCrossfeed(wet[0],wet[1],cross);
#if defined(SKELLFLANG_RAW_ENGINE)
                if(fallbackLayer==6)nativeFraction=1.f;
                if(fallbackLayer==0)classicFraction=1.f;
                if(fallbackLayer==1)flangerFraction=1.f;
#endif
            }
            // Preserve the stored legacy morph parameter but do not apply it
            // in Layer Stack mode. Its identity remains valid for old projects.
            morphMix.getNextValue();
        } else {
            auto main=controlSmoothers[size_t(active)].next(primary);
            main.pitch=pitchTracker.pitch();main.confidence=pitchTracker.conf();
            wet=engines.process(active,a,b,main);
#if defined(SKELLFLANG_RAW_ENGINE)
            nativeFraction=active==6?1.f:0.f;
            classicFraction=active==0?1.f:0.f;
            flangerFraction=active==1?1.f:0.f;
#endif
            const float amount=morphMix.getNextValue();
            std::array<float,2> alternate{};
            bool haveAlternate=false;
            if(target!=active && amount>.0001f) {
                auto alt=controlSmoothers[size_t(target)].next(secondary);
                alt.pitch=main.pitch;alt.confidence=main.confidence;
                alternate=engines.process(target,a,b,alt);
                haveAlternate=true;
                const auto gains=crossfade.gains(amount);
#if defined(SKELLFLANG_RAW_ENGINE)
                nativeFraction=(active==6?gains[0]:0.f)+(target==6?gains[1]:0.f);
                classicFraction=(active==0?gains[0]:0.f)+(target==0?gains[1]:0.f);
                flangerFraction=(active==1?gains[0]:0.f)+(target==1?gains[1]:0.f);
#endif
                wet={wet[0]*gains[0]+alternate[0]*gains[1],
                     wet[1]*gains[0]+alternate[1]*gains[1]};
            }
            if(remaining>0) {
                if(previous!=active){
                    auto old=controlSmoothers[size_t(previous)].next(former);
                    old.pitch=main.pitch;old.confidence=main.confidence;
                    const auto previousOut=(haveAlternate && target==previous)?alternate:
                        engines.process(previous,a,b,old);
                    const float t=1.f-float(remaining)/transition;
                    const auto gains=crossfade.gains(t);
#if defined(SKELLFLANG_RAW_ENGINE)
                    nativeFraction=(previous==6?gains[0]:0.f)+nativeFraction*gains[1];
                    classicFraction=(previous==0?gains[0]:0.f)+classicFraction*gains[1];
                    flangerFraction=(previous==1?gains[0]:0.f)+flangerFraction*gains[1];
#endif
                    wet={previousOut[0]*gains[0]+wet[0]*gains[1],
                         previousOut[1]*gains[0]+wet[1]*gains[1]};
                }
                --remaining;
            }
            // Continuous smoothing avoids zipper clicks under fast DAW automation.
            // ORBIT handles its own ear-to-ear positioning, but advance the ramp.
            if(active!=4)wet=skellflang::stereoCrossfeed(wet[0],wet[1],cross);
    
        }
        const float dry=dryMix.getNextValue(),wetGain=wetMix.getNextValue();
        const float output=outputMix.getNextValue(),power=powerMix.getNextValue();
        float l=a*(1-power)+power*output*(dry*a+wetGain*wet[0]);
        float r=b*(1-power)+power*output*(dry*b+wetGain*wet[1]);
#if defined(SKELLFLANG_RAW_ENGINE)
        const int rawIndex=i%skellflang::RawFlangusPath::chunkSize;
        // Slot 6 has no legacy wet signal. Replace its share of the common
        // dry mix with the native full signal, including signed dry/wet.
        const float oldL=a*(1-power)+power*output*dry*a;
        const float oldR=b*(1-power)+power*output*dry*b;
        // Native engines have full dry/wet output, so normalize full-signal
        // shares in a legacy equal-power morph without double-counting dry.
        if(!settledSolo&&!settledStack){
            const float nativeSum=std::max(1.f,classicFraction+nativeFraction+flangerFraction);
            classicFraction/=nativeSum;nativeFraction/=nativeSum;flangerFraction/=nativeSum;
        }
        const auto classic=classicChorus.blend(i%skellflang::NativeClassicChorusPath::chunkSize,a,b,l,r,oldL,oldR,output,power,classicFraction);
        l=classic[0];r=classic[1];
        const auto flanger=nativeFlanger.blend(i%skellflang::NativeFlangerPath::chunkSize,a,b,l,r,oldL,oldR,output,power,flangerFraction);
        l=flanger[0];r=flanger[1];
        const auto mixed=exclusiveNative
            ? rawFlangus.blend(rawIndex,a,b,l,r,output,power)
            : rawFlangus.blendLayer(rawIndex,a,b,l,r,oldL,oldR,output,power,nativeFraction);
        l=mixed[0];r=mixed[1];
#endif
        // Preserve floating-point DAW headroom. Full bypass remains bit-transparent
        // for finite samples; active mix only guards runaway/non-finite values.
        const float safeL=power<=0.f?a:skellflang::safeHostOutput(l);
        const float safeR=power<=0.f?b:skellflang::safeHostOutput(r);
        left[i]=right?safeL:.5f*(safeL+safeR);
        if(right)right[i]=safeR;
        peakL=std::max(peakL,std::abs(safeL));peakR=std::max(peakR,std::abs(safeR));
        if(++scopeCounter>=scopeStride) {
            scopeCounter=0;
            meters.scope[scopeIndex].store(.5f*(safeL+safeR),std::memory_order_relaxed);
            scopeIndex=(scopeIndex+1u)%64u;
            meters.scopeNext.store(scopeIndex,std::memory_order_release);
        }
    }
    // A consistent meter decay independent of host block size.
    const float release=std::exp(float(-1.0*length/(rate*.18)));
    holdL=std::max(peakL,holdL*release);
    holdR=std::max(peakR,holdR*release);
    meters.peaks[0].store(holdL,std::memory_order_relaxed);
    meters.peaks[1].store(holdR,std::memory_order_relaxed);
    meters.pitch.store(pitchTracker.pitch(),std::memory_order_relaxed);
    meters.confidence.store(pitchTracker.conf(),std::memory_order_relaxed);
    const double processing=juce::Time::highResolutionTicksToSeconds(
        juce::Time::getHighResolutionTicks()-stamp);
    const float cpuInstant=float(std::min(999.,100.*processing/(length/rate)));
    const float cpuWeight=float(1.-std::exp(-length/(rate*.25)));
    cpuDisplay+=cpuWeight*(cpuInstant-cpuDisplay);
    meters.cpu.store(cpuDisplay,std::memory_order_relaxed);
}
void SkellFlangAudioProcessor::getStateInformation(juce::MemoryBlock& m) {
    auto state=parameters.copyState();
    state.setProperty("classicChorusVersion",1,nullptr);
    state.setProperty("nativeFlangerVersion",1,nullptr);
#if defined(SKELLFLANG_RAW_ENGINE)
    state.setProperty("rawRoutingVersion",3,nullptr);
#endif
    if(auto xml=state.createXml())copyXmlToBinary(*xml,m);
}
void SkellFlangAudioProcessor::setStateInformation(const void* ptr,int size) {
    if(auto xml=getXmlFromBinary(ptr,size)) {
        auto tree=juce::ValueTree::fromXml(*xml);
        if(tree.isValid() && tree.hasType(parameters.state.getType())) {
            // Pre-layer projects have no layerMode ID. Retain their routing;
            // Flangus and Orbit sounds migrate to the newly selected engines.
            bool modern=false;
            for(int i=0;i<tree.getNumChildren();++i)
                if(tree.getChild(i).getProperty("id").toString()=="layerMode")
                    modern=true;
            // Missing appended IDs must not inherit settings from a previously loaded trial.
            const auto addMissing=[&](const char* id,float value) {
                for(int i=0;i<tree.getNumChildren();++i)
                    if(tree.getChild(i).getProperty("id").toString()==id)return;
                juce::ValueTree child("PARAM");
                child.setProperty("id",id,nullptr);child.setProperty("value",value,nullptr);
                tree.appendChild(child,nullptr);
            };
            addMissing("enhancedMotion",0.f);
            const auto oldValue=[&](const char* id,float fallback) {
                const auto child=tree.getChildWithProperty("id",id);
                const float v=child.isValid()?float(child.getProperty("value")):fallback;
                return std::isfinite(v)?v:fallback;
            };
            const auto classicState=skellflang::classicchorus::migrate(oldValue("depth",.45f),oldValue("speed",.5f),oldValue("delay",.5f),oldValue("spread",.5f));
            for(std::size_t k=0;k<classicState.size();++k)
                addMissing(skellflang::classicchorus::ids[k],float(classicState[k]));
            tree.setProperty("classicChorusVersion",1,nullptr);
#if defined(SKELLFLANG_RAW_ENGINE)
            // Older algorithm sessions migrate by mapping their normalized
            // controls once. Preserve exact raw settings in former native trials.
            const auto id=skellflang::RawFlangusPath::enabledId;
            const auto oldEnabled=tree.getChildWithProperty("id",id);
            const bool hadNative=oldEnabled.isValid()&&float(oldEnabled.getProperty("value"))>.5f;
            const int version=int(tree.getProperty("rawRoutingVersion",0));
            if(!tree.hasProperty("rawRoutingVersion")&&hadNative) {
                addMissing("mode",6.f);
                tree.getChildWithProperty("id","mode").setProperty("value",6.f,nullptr);
            }
            if(version<2)addMissing("skellyRawExclusiveLegacy",hadNative?1.f:0.f);
            else addMissing("skellyRawExclusiveLegacy",0.f);
            const auto value=[&](const char* key,float fallback) {
                const auto child=tree.getChildWithProperty("id",key);
                const float v=child.isValid()?float(child.getProperty("value")):fallback;
                return std::isfinite(v)?v:fallback;
            };
            const float order=value("order",4.f);
            const auto norm=[&](const char* key,float fallback){return skellflang::bound(value(key,fallback));};
            const skellflang::rawsettings::State migrated{{
                int(std::lround(std::clamp(order,1.f,9.f))),
                int(std::lround(1024.f*norm("depth",.5f))),
                int(std::lround(1024.f*norm("speed",.75f))),
                int(std::lround(128.f*norm("delay",.0625f))),
                int(std::lround(128.f*norm("spread",1.f))),
                int(std::lround(128.f*norm("cross",.25f))),
                int(std::lround(128.f*norm("dry",.75f))),
                int(std::lround(128.f*norm("wet",.75f)))}};
            for(std::size_t k=0;k<migrated.size();++k) {
                const auto rawId=skellflang::RawFlangusPath::ids[k];
                addMissing(rawId,float(hadNative?skell::flangusfx::defaults[k]:migrated[k]));
                if(version<3&&!hadNative)tree.getChildWithProperty("id",rawId).setProperty("value",migrated[k],nullptr);
            }
            addMissing(id,1.f);
            tree.getChildWithProperty("id",id).setProperty("value",1.f,nullptr);
            tree.setProperty("rawRoutingVersion",3,nullptr);
#endif
            const auto migratedFlanger=skellflang::NativeFlangerPath::migrate(oldValue("depth",.5f),oldValue("speed",.3f),oldValue("delay",.5f),oldValue("spread",.5f),oldValue("cross",.2f),oldValue("dry",.72f),oldValue("wet",.55f),oldValue("feedback",.15f),oldValue("tone",.67f),oldValue("extra0",.5f),oldValue("extra2",.5f),oldValue("lfoShape",0.f)==1.f?1.f:0.f);
            for(size_t k=0;k<skellflang::NativeFlangerPath::ids.size();++k)
                addMissing(skellflang::NativeFlangerPath::ids[k],float(migratedFlanger[k]));
            tree.setProperty("nativeFlangerVersion",1,nullptr);
            parameters.replaceState(tree);
            if(!modern)
                if(auto* p=parameters.getParameter("layerMode"))
                    p->setValueNotifyingHost(p->convertTo0to1(0.f));
        }
    }
}
void SkellFlangAudioProcessor::applyFactoryPreset(int number) {
    // Distinct, gain-aware presets: all macro controls are loaded together.
    // Parameter IDs and legacy mode indices are intentionally stable.
    struct Preset {
        const char* name;
        int mode, voices;
        float depth,speed,delay,spread,cross,dry,wet,feedback,tone;
        float extras[4];
    };
    static constexpr Preset bank[]{
        {"INIT",             0,3,.38f,.39f,.42f,.50f,.08f,.78f,.48f,.05f,.78f,{.50f,.55f,.55f,.45f}},
        {"Velvet Chorus",    0,4,.48f,.36f,.46f,.72f,.06f,.74f,.60f,.05f,.80f,{.60f,.82f,.64f,.62f}},
        {"Wide Vocal Double",0,2,.30f,.47f,.64f,.86f,.12f,.83f,.48f,.02f,.87f,{.62f,1.f,.74f,.45f}},
        {"Neon Ensemble",    0,8,.70f,.43f,.40f,.85f,.09f,.69f,.70f,.13f,.76f,{.90f,.94f,.73f,.75f}},
        {"Satin Flanger",    1,2,.38f,.43f,.33f,.40f,.06f,.77f,.56f,.25f,.80f,{.56f,.55f,.43f,.05f}},
        {"Jet Sweep",        1,4,.78f,.57f,.18f,.66f,.08f,.68f,.73f,.62f,.65f,{.88f,.68f,.20f,.08f}},
        {"Polarity Comb",    1,3,.64f,.31f,.12f,.80f,.38f,.74f,.68f,-.51f,.60f,{.76f,.22f,.23f,.04f}},
        {"Flangus Glow",     6,5,.55f,.37f,.35f,.67f,.10f,.72f,.64f,.21f,.77f,{.68f,.65f,.43f,.67f}},
        {"Flangus Motion",   6,7,.68f,.53f,.27f,.88f,.14f,.71f,.74f,.26f,.78f,{.78f,.82f,.61f,.63f}},
        {"Flangus Jet",      6,8,.82f,.58f,.16f,.92f,.18f,.66f,.78f,.57f,.60f,{.94f,.90f,.88f,.30f}},
        {"Orbit Halo",       4,4,.60f,.31f,.54f,.61f,.20f,.72f,.78f,.16f,.67f,{.58f,.40f,.68f,.56f}},
        {"Orbit Carousel",   4,6,.74f,.51f,.60f,.79f,.25f,.69f,.84f,.20f,.61f,{.82f,.62f,.77f,.67f}},
        {"Orbit Pulse",      4,3,.36f,.68f,.37f,.45f,.35f,.76f,.68f,.07f,.81f,{.42f,.18f,.53f,.92f}},
        {"Dimension Air",    7,3,.31f,.32f,.52f,.80f,.08f,.77f,.62f,.01f,.89f,{.62f,.78f,.93f,.79f}},
        {"Dimension Doubler",7,4,.43f,.50f,.45f,.86f,.10f,.73f,.72f,.04f,.83f,{.73f,.91f,.80f,.85f}},
        {"Dimension Width",  7,6,.54f,.34f,.65f,.98f,.12f,.70f,.75f,.10f,.76f,{.85f,1.f,.79f,.99f}},
        {skellflang::flfactory::chorusDefaultName,0,3,.38f,.39f,.42f,.50f,.08f,.78f,.48f,.05f,.78f,{.50f,.55f,.55f,.45f}},
        {skellflang::flfactory::chorusLowEnhanceName,0,3,.38f,.39f,.42f,.50f,.08f,.78f,.48f,.05f,.78f,{.50f,.55f,.55f,.45f}},
        {skellflang::flfactory::flangusDefaultName,6,5,.55f,.37f,.35f,.67f,.10f,.72f,.64f,.21f,.77f,{.68f,.65f,.43f,.67f}}
    };
    const auto& p=bank[std::clamp(number,0,int(std::size(bank))-1)];
    struct Edit { const char* id; float value; };
    const Edit edits[]{
        {"mode",float(p.mode)},{"order",float(p.voices)},
        {"depth",p.depth},{"speed",p.speed},{"delay",p.delay},{"spread",p.spread},
        {"cross",p.cross},{"dry",p.dry},{"wet",p.wet},{"feedback",p.feedback},
        {"tone",p.tone},{"extra0",p.extras[0]},{"extra1",p.extras[1]},
        {"extra2",p.extras[2]},{"extra3",p.extras[3]},
        {"morph",0.f},{"morphTarget",float(p.mode==1?0:1)},
        {"layerMode",1.f},
        {"layerChorus",p.mode==0?1.f:0.f},
        {"layerFlanger",p.mode==1?1.f:0.f},
        {"layerFlangus",p.mode==6?1.f:0.f},
        {"layerOrbit",p.mode==4?1.f:0.f},
        {"layerDimension",p.mode==7?1.f:0.f},
        {"lfoShape",0.f},
        {"lfoSync",0.f},{"output",0.f},{"power",1.f},{"enhancedMotion",0.f}
    };
#if defined(SKELLFLANG_RAW_ENGINE)
    const auto setNative=[&](const char* id,float v) {
        if(auto* q=parameters.getParameter(id)){
            q->beginChangeGesture();q->setValueNotifyingHost(q->convertTo0to1(v));q->endChangeGesture();
        }
    };
    setNative(skellflang::RawFlangusPath::enabledId,1.f);
    setNative("skellyRawExclusiveLegacy",0.f);
    if(p.mode==6) {
        // Distinct starting points for the native engine; preserve preset
        // names/slots and all stored legacy values for old sessions.
        static constexpr skellflang::rawsettings::State nativeBank[]{
            {4,512,768,8,128,-32,96,96},
            {7,700,820,12,112,-24,96,100},
            {9,880,920,5,128,-48,96,104}};
        const auto& native=number==skellflang::flfactory::flangusDefaultIndex?skellflang::flfactory::flangusDefault:nativeBank[std::clamp(number-7,0,2)];
        for(std::size_t k=0;k<native.size();++k)
            setNative(skellflang::RawFlangusPath::ids[k],float(native[k]));
    }
#endif
    for(const auto& edit:edits)if(auto* value=parameters.getParameter(edit.id)){
        value->beginChangeGesture();
        value->setValueNotifyingHost(value->convertTo0to1(edit.value));
        value->endChangeGesture();
    }
    if(p.mode==1) {
        static constexpr skellflang::NativeFlangerPath::State bank[]{{110,1850,1800,100,850,0,25,0,0,4000,2100,450},{65,3500,2900,170,1200,350,65,0,0,3500,3000,700},{40,2800,1550,250,1400,0,52,1024,1024,3800,2700,1400}};
        const auto& s=bank[std::clamp(number-4,0,2)];
        for(size_t k=0;k<s.size();++k)if(auto* q=parameters.getParameter(skellflang::NativeFlangerPath::ids[k])){
            q->beginChangeGesture();q->setValueNotifyingHost(q->convertTo0to1(float(s[k])));q->endChangeGesture();
        }
    }
    if(p.mode==0) {
        const auto s=number==skellflang::flfactory::chorusLowEnhanceIndex?skellflang::flfactory::chorusLowEnhance:
            number==skellflang::flfactory::chorusDefaultIndex?skellflang::flfactory::chorusDefault:
            number==0?skellflang::classicchorus::defaults:skellflang::classicchorus::migrate(p.depth,p.speed,p.delay,p.spread);
        for(std::size_t k=0;k<s.size();++k)
            if(auto* q=parameters.getParameter(skellflang::classicchorus::ids[k])) {
                q->beginChangeGesture();q->setValueNotifyingHost(q->convertTo0to1(float(s[k])));q->endChangeGesture();
            }
    }
    parameters.state.setProperty("presetName",p.name,nullptr);
}
juce::AudioProcessorEditor* SkellFlangAudioProcessor::createEditor() {
    return new SkellFlangAudioProcessorEditor(*this);
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new SkellFlangAudioProcessor();
}
