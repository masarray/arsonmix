// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyLiveRenderer.h"
#include "HarmonyMusicGuide.h"
#include "HarmonyV2Parameters.h"
#include "../../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <optional>

namespace arsonmix::harmony_v2 {
class HarmonyV2Processor final : public juce::AudioProcessor,
    public armix::mixer::RealtimeNativeFxControl {
    // JUCE host setValue() need not notify parameter listeners. Track the
    // underlying value change so both direct automation and UI edits invalidate
    // the same realtime revision, without relying on host notification policy.
    class TrackedParameter final : public juce::AudioParameterFloat {
    public:
        TrackedParameter(const ParameterSpec& s,std::atomic<std::uint32_t>& revision)
            : juce::AudioParameterFloat(juce::ParameterID{s.id,1},s.label,
                  juce::NormalisableRange<float>{s.low,s.high,s.step},s.initial), revision_(revision) {}
    private:
        void valueChanged(float) override {revision_.fetch_add(1,std::memory_order_release);}
        std::atomic<std::uint32_t>& revision_;
    };
public:
    static constexpr auto catalogIdentity = arsonmix::harmony_v2::catalogIdentity;
    HarmonyV2Processor() : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    {
        for (std::size_t i = 0; i < specs_.size(); ++i) {
            const auto& s = specs_[i];
            auto param = std::make_unique<TrackedParameter>(s,requested_);
            parameters_[i] = param.get();
            addParameter(param.release());
        }
    }

    const juce::String getName() const override { return "Harmony V2"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return .12; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Current"; }
    void changeProgramName(int,const juce::String&) override {}
#if defined(ARMIX_HARMONY_V2_NATIVE_EDITOR)
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
#endif
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    bool isReady() const noexcept { return ready_; }
    bool hasLiveLead() const noexcept {return separateSum_;}
    // Control only. The host must validate a different accepted ChannelId.
    // Zero is Manual; live source identity is not a portable preset field.
    bool setMusicSourceChannel(std::uint64_t channel) noexcept {
        if(channel!=0&&!separateSum_)return false;
        musicSource_.store(channel,std::memory_order_release);
        return true;
    }
    std::uint64_t musicSourceChannel() const noexcept {
        return musicSource_.load(std::memory_order_acquire);
    }
    armix::harmony::MusicKeyEstimate musicKeyObservation() const noexcept {
        const auto before=guideObservationSequence_.load(std::memory_order_acquire);
        if(before&1u)return {};
        const auto source=guideObservedSource_.load(std::memory_order_relaxed);
        const auto v=guideObservedKey_.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if(before!=guideObservationSequence_.load(std::memory_order_relaxed)||
           source==0||source!=musicSourceChannel()||(v&31u)==0)return {};
        const auto code=int(v&31u)-1;
        return {code%12,code/12,float(v>>5)/65535.f};
    }
    // Audio-thread only. Guide observations are read-only side evidence.
    bool acceptsMusicGuide(std::uint64_t source) const noexcept {
        return ready_&&canGuide()&&source!=0&&musicSourceChannel()==source;
    }
    bool freshMusicGuide(std::uint64_t source) const noexcept {
        return acceptsMusicGuide(source)&&musicGuide_.fresh(source);
    }
    void observeMusicEstimate(std::uint64_t source,armix::harmony::MusicKeyEstimate key,
                             armix::harmony::MusicChordEstimate chord) noexcept {
        if(!acceptsMusicGuide(source))return;
        musicGuide_.select(source);musicGuide_.observe(source,key,chord);
    }
    // UI may read the latest complete frame only, never the renderer state.
    HarmonyMeter::Frame meterFrame() const noexcept { return meterFrame_.load(std::memory_order_relaxed); }
    struct VisualSnapshot {
        HarmonyMeter::Frame stems=0;
        std::array<float,3> ratios{};
        std::array<float,2> output{};
        float pitchHz=0.f;
        std::uint32_t sequence=0;
    };
    bool readVisual(VisualSnapshot& out) const noexcept {
        const auto before=visualSequence_.load(std::memory_order_acquire);
        if(before&1u)return false;
        VisualSnapshot v;
        v.stems=meterFrame_.load(std::memory_order_relaxed);
        const auto r=visualRatios_.load(std::memory_order_relaxed);
        const auto p=outputMeter_.load(std::memory_order_relaxed);
        for(std::size_t i=0;i<3;++i)v.ratios[i]=float((r>>(16*i))&0xffffu)/32767.f;
        for(std::size_t i=0;i<2;++i)v.output[i]=float((p>>(16*i))&0xffffu)/65535.f;
        v.pitchHz=float((r>>48)&0xffffu)/64.f;
        std::atomic_thread_fence(std::memory_order_acquire);
        if(before!=visualSequence_.load(std::memory_order_relaxed))return false;
        v.sequence=before;out=v;return true;
    }
    ParameterValues values() const noexcept {
        ParameterValues v{};
        for(std::size_t i=0;i<v.size();++i)v[i]=parameters_[i]->get();
        return v;
    }
    juce::AudioParameterFloat& parameter(std::size_t i) noexcept {return *parameters_[i];}
    bool applyValues(const ParameterValues& v) {
        if(!validValues(v))return false;
        // Single CONTROL producer (editor/preset service). The RT reader
        // attempts once per callback; never spins during a batch recall.
        batch_.fetch_add(1,std::memory_order_acq_rel);
        for(std::size_t i=0;i<v.size();++i){
            auto& p=*parameters_[i];
            if(p.get()!=v[i]){
                p.beginChangeGesture();p.setValueNotifyingHost(p.convertTo0to1(v[i]));p.endChangeGesture();
            }
        }
        batch_.fetch_add(1,std::memory_order_release);
        if(!published_&&ready_)updateControls();
        return true;
    }
    // Editor comparison state belongs to this processor instance, on the
    // message/control thread only. It survives editor reopen, not session reload.
    bool comparisonBActive() const noexcept {return comparisonB_;}
    bool toggleComparison() {
        const auto current=values();
        if(!comparisonOther_){comparisonOther_=current;comparisonB_=true;return true;}
        if(!applyValues(*comparisonOther_))return false;
        comparisonOther_=current;comparisonB_=!comparisonB_;return true;
    }
    void consumeRealtimeEdits() noexcept override {(void)updateControls();}
    bool requiresContinuousBypassProcessing() const noexcept override {return true;}
    void sealForRealtime() noexcept override {published_=true;}
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    bool stateSnapshotQuiescent() const noexcept override {
        return !(batch_.load(std::memory_order_acquire)&1u)&&
            (!published_||applied_.load(std::memory_order_acquire)==requested_.load(std::memory_order_acquire));
    }
    void onRealtimeBypass(bool requested,bool) noexcept override {bypassed_=requested;}


    void prepareToPlay(double rate,int frames) override
    {
        publishVisual(0,{},0);
        bypassed_=false;
        ready_ = renderer_.prepare(rate,separateSum_);
        musicGuide_.prepare(rate);
        publishMusicObservation(0,{});
        if (ready_) {
            setRateAndBufferSizeDetails(rate,frames);
            controlsApplied_=false;
            updateControls();
        }
        setLatencySamples(ready_ ? renderer_.latencySamples() : 0);
    }
    void releaseResources() override {
        ready_ = false;
        publishMusicObservation(0,{});
        publishVisual(0,{},0);
    }

    void processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals disableDenormals;
        if (!ready_ || buffer.getNumChannels() < 2)
            return;
        updateControls();
        const auto source=canGuide()?musicSourceChannel():0;
        musicGuide_.select(source);
        const auto guide=musicGuide_.read();
        renderer_.setMusicGuide(guide.key.valid()?guide.key.key:-1,
            guide.key.valid()&&guide.key.scale==1?Scale::naturalMinor:Scale::major,
            guide.chord.valid()?guide.chord.root:-1,guide.chord.valid()?guide.chord.quality:-1,guide.chord.seventh);
        publishMusicObservation(source,guide.key);
        musicGuide_.advance(buffer.getNumSamples());
        renderer_.process(buffer.getWritePointer(0),buffer.getWritePointer(1),buffer.getNumSamples());
        const auto count=buffer.getNumSamples();
        const auto peak=[&](int channel){
            const float p=count>0?buffer.getMagnitude(channel,0,count):0.f;
            return static_cast<std::uint32_t>(std::clamp(std::isfinite(p)?p:0.f,0.f,1.f)*65535.f+.5f);
        };
        if(bypassed_)publishVisual(0,{},0);
        else publishVisual(renderer_.meterFrame(),renderer_.voiceRatios(),peak(0)|(peak(1)<<16),renderer_.trackedHz());
    }
    using juce::AudioProcessor::processBlock;

    bool captureSessionIntentState(juce::MemoryBlock& out)override{
        if(!isReady()||(batch_.load(std::memory_order_acquire)&1u))return false;
        const auto revision=requested_.load(std::memory_order_acquire);
        getStateInformation(out);
        if((batch_.load(std::memory_order_acquire)&1u)||revision!=requested_.load(std::memory_order_acquire)){
            out.reset();return false;
        }
        return true;
    }
    void getStateInformation(juce::MemoryBlock& data) override
    {
        juce::MemoryOutputStream stream(data,false);
        stream.writeInt(separateSum_?0x33563248:0x34563248); // H3 live, H4 aligned compatibility
        for (const auto* p : parameters_)
            stream.writeFloat(p->get());
    }
    void setStateInformation(const void* data,int bytes) override
    {
        // A published native insert only accepts validated CONTROL recalls.
        (void)restoreUnpublishedState(data,bytes);
    }
    bool restoreUnpublishedState(const void* data,int bytes)
    {
        if (published_ || !data || (bytes != int(4+4*specs_.size()) && bytes != int(4+4*legacyParameterCount))) return false;
        juce::MemoryInputStream stream(data,static_cast<std::size_t>(bytes),false);
        const auto magic=stream.readInt();
        const bool legacy=magic==0x31563248&&bytes==int(4+4*legacyParameterCount);
        const bool full=bytes==int(4+4*specs_.size());
        const bool h2=magic==0x32563248&&full,h3=magic==0x33563248&&full,h4=magic==0x34563248&&full;
        if(!legacy&&!h2&&!h3&&!h4)return false;
        ParameterValues state{}; // legacy mode by construction
        for(std::size_t i=0;i<(legacy?legacyParameterCount:state.size());++i)state[i]=stream.readFloat();
        if(!validValues(state))return false;
        // H2 Harmony migrates to live lead. H1/H2 Legacy and H2 Shift
        // retain aligned PCM. H3/H4 persist immutable topology even if
        // the user subsequently changes mode. Restore is CONTROL only.
        const bool live=h3||(h2&&state[modeIndex]==float(Mode::harmony));
        const bool changed=live!=separateSum_;separateSum_=live;
        if(!applyValues(state))return false;
        if(changed&&ready_)prepareToPlay(getSampleRate(),getBlockSize());
        return true;
    }

private:
    static constexpr auto specs_=parameterSpecs;
    bool canGuide() const noexcept {return separateSum_&&!bypassed_&&last_[modeIndex]==float(Mode::harmony);}
    void publishMusicObservation(std::uint64_t source,armix::harmony::MusicKeyEstimate e) noexcept {
        const auto confidence=std::isfinite(e.confidence)?std::clamp(e.confidence,0.f,1.f):0.f;
        const std::uint32_t packed=e.valid()?
            (std::uint32_t(confidence*65535.f+.5f)<<5)|std::uint32_t(1+e.key+12*e.scale):0u;
        if(source==guideObservedSource_.load(std::memory_order_relaxed)&&
           packed==guideObservedKey_.load(std::memory_order_relaxed))return;
        guideObservationSequence_.fetch_add(1,std::memory_order_acq_rel);
        guideObservedSource_.store(source,std::memory_order_relaxed);
        guideObservedKey_.store(packed,std::memory_order_relaxed);
        guideObservationSequence_.fetch_add(1,std::memory_order_release);
    }
    void publishVisual(HarmonyMeter::Frame frame,const std::array<float,3>& ratios,
                       std::uint32_t output,float pitchHz=0.f) noexcept {
        const float hz=std::isfinite(pitchHz)&&pitchHz>=65.f&&pitchHz<=900.f?pitchHz:0.f;
        std::uint64_t packed=static_cast<std::uint64_t>(hz*64.f+.5f)<<48;
        for(std::size_t i=0;i<ratios.size();++i)
            packed|=static_cast<std::uint64_t>(std::clamp(ratios[i],0.f,2.f)*32767.f+.5f)<<(16*i);
        visualSequence_.fetch_add(1,std::memory_order_acq_rel);
        meterFrame_.store(frame,std::memory_order_relaxed);
        visualRatios_.store(packed,std::memory_order_relaxed);
        outputMeter_.store(output,std::memory_order_relaxed);
        visualSequence_.fetch_add(1,std::memory_order_release);
    }
    bool updateControls() noexcept
    {
        if(!ready_)return false;
        const auto epoch=batch_.load(std::memory_order_acquire);
        if(epoch&1u)return false;
        const auto revision=requested_.load(std::memory_order_acquire);
        // Most callbacks have no edit. Avoid eleven parameter loads and comparisons.
        // prepareToPlay invalidates this cache even if the revision is unchanged.
        if(controlsApplied_&&revision==applied_.load(std::memory_order_acquire))return false;
        const auto v=values();
        if(batch_.load(std::memory_order_acquire)!=epoch||
            requested_.load(std::memory_order_acquire)!=revision)return false;
        if(controlsApplied_&&v==last_){applied_.store(revision,std::memory_order_release);return false;}
        const Controls desired{int(v[0]),v[1] == 0.f ? Scale::major : Scale::naturalMinor,
            unsigned(v[2]),v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10],static_cast<Mode>(int(v[modeIndex]))};
        if (!renderer_.setControls(desired))
            return false;
        last_=v;
        controlsApplied_=true;
        applied_.store(revision,std::memory_order_release);
        return true;
    }
    std::array<juce::AudioParameterFloat*,specs_.size()> parameters_{};
    std::array<float,specs_.size()> last_{};
    HarmonyLiveRenderer renderer_;
    HarmonyMusicGuide musicGuide_;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> musicSource_{0},guideObservedSource_{0};
    std::atomic<std::uint32_t> guideObservedKey_{0},guideObservationSequence_{0};
    static_assert(std::atomic<HarmonyMeter::Frame>::is_always_lock_free);
    std::atomic<HarmonyMeter::Frame> meterFrame_{0};
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    std::atomic<std::uint64_t> visualRatios_{0};
    std::atomic<std::uint32_t> outputMeter_{0},visualSequence_{0},batch_{0},requested_{0},applied_{0};
    std::optional<ParameterValues> comparisonOther_;
    bool comparisonB_=false;
    bool ready_ = false,published_=false,bypassed_=false,controlsApplied_=false;
    bool separateSum_=true;
};
}
#if defined(ARMIX_HARMONY_V2_NATIVE_EDITOR)
#include "HarmonyV2Editor.h"
#endif
