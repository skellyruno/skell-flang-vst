#pragma once
#include <JuceHeader.h>
#include "FlangDSP.h"
#include "NativeClassicChorusPath.h"
#include "NativeFlangerPath.h"
#if defined(SKELLFLANG_RAW_ENGINE)
#include "SkellRawFlangusPath.h"
#endif
#include <SkellCore/WorldLink.h>
#include <array>
#include <atomic>

class SkellFlangAudioProcessor final : public juce::AudioProcessor {
public:
    SkellFlangAudioProcessor();
    ~SkellFlangAudioProcessor() override = default;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Skell-Flang"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    // VST3 hosts enumerate program slot 0 even though factory presets live
    // in the plugin's own browser. A blank name fails Steinberg's validator.
    const juce::String getProgramName(int index) override {
        return index==0 ? juce::String("Current") : juce::String();
    }
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*,int) override;
    void applyFactoryPreset(int);
    skellflang::classicchorus::State classicChorusSettings() const noexcept;
    skellflang::NativeFlangerPath::State flangerSettings() const noexcept;
    int classicChorusStatus() const noexcept {return classicStatus.load(std::memory_order_acquire);}
#if defined(SKELLFLANG_RAW_ENGINE)
    bool rawFlangusRequested() const noexcept;
    bool rawFlangusExclusive() const noexcept;
    int rawEngineStatus() const noexcept {return rawStatus.load(std::memory_order_acquire);}
    void reset() override;
    skellflang::RawFlangusPath::State rawFlangusSettings() const noexcept;
#endif
    // New layered mode is additive; these exact parameter IDs are never recycled.
    static constexpr std::array<int,5> layerModes{{0,1,6,4,7}};
    static constexpr std::array<const char*,5> layerParameterIDs{{
        "layerChorus","layerFlanger","layerFlangus","layerOrbit","layerDimension"}};
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    // Opt-in background-only presence. The audio callback never calls WorldLink.
    skellcore::world::WorldLink worldLink{"skell.flang","Skell-Flang"};
    juce::AudioProcessorValueTreeState parameters;
    struct MeterData {
        std::atomic<float> peaks[2];
        std::atomic<float> scope[64];
        std::atomic<unsigned> scopeNext{0};
        std::atomic<float> bpm{120.f},cpu{0.f},pitch{0.f},confidence{0.f};
        MeterData() {
            for(auto& x:peaks)x.store(0);
            for(auto& x:scope)x.store(0);
        }
    } meters;
private:
    // APVTS parameter atomics live for the processor's lifetime, including
    // replaceState(). Resolve IDs once; the audio thread does no string lookup.
    enum class RawParam : size_t {layerMode,layerChorus,mode,morphTarget,morph,layerFlanger,layerFlangus,dry,wet,output,power,cross,enhancedMotion,order,depth,speed,delay,spread,feedback,tone,lfoShape,lfoSync,tnSource,tnRoot,tnScale,extra0,extra1,extra2,extra3,skellyRawExclusiveLegacy,count};
    inline static constexpr std::array<const char*,size_t(RawParam::count)> rawIDs{{"layerMode","layerChorus","mode","morphTarget","morph","layerFlanger","layerFlangus","dry","wet","output","power","cross","enhancedMotion","order","depth","speed","delay","spread","feedback","tone","lfoShape","lfoSync","tnSource","tnRoot","tnScale","extra0","extra1","extra2","extra3","skellyRawExclusiveLegacy"}};
    using RawPointer=const std::atomic<float>*;
    std::array<RawPointer,rawIDs.size()> rawCache{};
    std::array<RawPointer,layerParameterIDs.size()> layerCache{};
    std::array<RawPointer,skellflang::classicchorus::ids.size()> chorusCache{};
    std::array<RawPointer,skellflang::NativeFlangerPath::ids.size()> flangerCache{};
#if defined(SKELLFLANG_RAW_ENGINE)
    std::array<RawPointer,skellflang::RawFlangusPath::ids.size()> flangusCache{};
#endif
    static float readRaw(RawPointer p) noexcept {return p?p->load(std::memory_order_relaxed):0.f;}
    float raw(RawParam id) const noexcept {return readRaw(rawCache[size_t(id)]);}
    skellflang::Controls settings(int mode) const noexcept;
    skellflang::EngineBank engines;
    std::array<bool,8> bankWasAudible{};
    skellflang::NativeClassicChorusPath classicChorus;
    skellflang::NativeFlangerPath nativeFlanger;
    std::atomic<int> classicStatus{-1};
#if defined(SKELLFLANG_RAW_ENGINE)
    skellflang::RawFlangusPath rawFlangus;
    // -1: not prepared, 0: unsupported/failed, 1: ready.
    std::atomic<int> rawStatus{-1};
#endif
    skellflang::PitchTracker pitchTracker;
    skellflang::EqualPowerBlend crossfade;
    std::array<juce::SmoothedValue<float,juce::ValueSmoothingTypes::Linear>,5> layerGains;
    std::array<skellflang::ControlSmoother,8> controlSmoothers;
    // Two generic current engines, fixed per-instance scratch, no callback allocation.
    std::array<std::array<std::array<float,2>,512>,2> genericScratch{};
    std::array<std::array<float,512>,5> layerGainScratch{};
    juce::SmoothedValue<float,juce::ValueSmoothingTypes::Linear> dryMix,wetMix,outputMix,powerMix,morphMix,crossMix;
    int active=0,previous=0,remaining=0,transition=1;
    float holdL=0,holdR=0,cpuDisplay=0.f;
    int scopeStride=32,scopeCounter=0;
    unsigned scopeIndex=0;
    double rate=48000.0;
    bool pitchFromSide=false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkellFlangAudioProcessor)
};
