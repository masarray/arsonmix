// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ChannelCompressor.h"
#include "CompressorMeterMath.h"
#include "FxSpsc.h"
#include "NativeMidiScalarOwner.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cmath>
#include <cstdint>

// One ordered ChannelId FX insert sharing VST3/EQ bypass, graph and Show
// lifecycle. No side thread, extra callback, FFT, lookahead or audio buffer.
namespace armix::builtin_fx {
class ChannelCompressorProcessor final : public juce::AudioProcessor,
    public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* catalogIdentity="armix.builtin.channel-compressor.v1";
    struct Completion {
        std::uint64_t requestId=0;
        CompressorSettings settings{};
        bool applied=false;
    };
    ChannelCompressorProcessor()
      : juce::AudioProcessor(BusesProperties()
          .withInput("Input",juce::AudioChannelSet::stereo(),true)
          .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {
        // Seed before prepareToPlay: the first audio block and the UI both
        // use the factory values. A saved state may override them pre-publish.
        (void)core_.stageUnpublished(accepted_);
        setLatencySamples(ChannelCompressor::addedLatencySamples);
    }
    const juce::String getName() const override {return "Compressor";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Current";}
    void changeProgramName(int,const juce::String&) override {}
#if defined(ARMIX_NATIVE_TITANIUM_COMP)
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override {return false;}
    juce::AudioProcessorEditor* createEditor() override {return nullptr;}
#endif
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannelSet()==juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double sampleRate,int) override {
        // Preserve the last *actually applied* audio-owned target on restart.
        // accepted_ advances only when CONTROL polls completion ACKs: resetting
        // from that shadow could silently undo an edit applied just before a
        // device/buffer/sample-rate restart. A cold Show restore has already
        // staged its settings on core_ via stageUnpublished().
        ready_=core_.prepare(sampleRate);
        if(ready_)rate_=sampleRate;
        inputPeak_.store(0.f,std::memory_order_relaxed);
        outputPeak_.store(0.f,std::memory_order_relaxed);
        meter_.store(0.f,std::memory_order_relaxed);
        // Keep the block serial monotonic across device restart; silence is
        // inferred on the UI thread when the serial stops advancing.
    }
    void releaseResources() override {ready_=false;}
    bool supportsExactIdle() const noexcept override {return true;}
    bool tryExactIdle(const float* l,const float* r,int n) noexcept override {
        if(!ready_||n<=0||!queued_.empty()||
           !core_.tryExactIdle(l,r,static_cast<std::size_t>(n)))return false;
        // Preserve meter freshness and the processor's logical block serial.
        inputPeak_.store(0.f,std::memory_order_relaxed);
        outputPeak_.store(0.f,std::memory_order_relaxed);
        meter_.store(0.f,std::memory_order_relaxed);
        processedBlocks_.fetch_add(1,std::memory_order_release);
        return true;
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals denormals;
        if(!ready_||pcm.getNumChannels()<2||pcm.getNumSamples()<=0)return;
        consumeRealtimeEdits();
        const auto frames=static_cast<std::size_t>(pcm.getNumSamples());
        auto* const left=pcm.getWritePointer(0);
        auto* const right=pcm.getWritePointer(1);
        // Instrument in the existing stereo compressor pass; do not scan
        // PCM twice or perform logarithmic meter conversion in the callback.
        core_.processStereo(left,right,frames);
        inputPeak_.store(core_.inputPeak(),std::memory_order_relaxed);
        outputPeak_.store(core_.outputPeak(),std::memory_order_relaxed);
        meter_.store(core_.gainReductionDb(),std::memory_order_relaxed);
        processedBlocks_.fetch_add(1,std::memory_order_release);
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override {}
    void consumeRealtimeEdits() noexcept override {
        Edit edit{};
        if(!ready_||!completion_.canPush()||!queued_.pop(edit))return;
        const bool applied=(!edit.fence||edit.fence->load(std::memory_order_acquire)==edit.generation)&&core_.applyPrepared(edit.packet);
        (void)completion_.push({edit.requestId,edit.packet.settings,applied});
    }
    // Single message-thread producer. The callback only copies prepared data.
    bool queueSettings(const CompressorSettings& s,std::uint64_t id) noexcept {
        if(midiPending())return false;
        return submitSettings(s,id,nullptr,0);
    }
private:
    bool submitSettings(const CompressorSettings& s,std::uint64_t id,const std::atomic<uint64_t>* fence,uint64_t generation) noexcept {
        if(!ready_||!id)return false;
        Edit edit{};edit.requestId=id;edit.fence=fence;edit.generation=generation;
        if(!ChannelCompressor::prepareEdit(s,rate_,edit.packet))return false;
        return trackControlEdit(queued_.push(edit));
    }
public:
    void settleDetachedStateStep() override {
        Completion completion{};
        (void)pollCompletion(completion);
        consumeRealtimeEdits();
        (void)pollCompletion(completion);
    }
    bool pollCompletion(Completion& c) noexcept {
        if(!completion_.pop(c))return false;
        if(c.applied)accepted_=c.settings;
        (void)settleControlEdit(true);
        if(settleMidiScalar(c.requestId,c.applied))return false;
        return true;
    }
    size_t midiCount()const noexcept override{return 7;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,7> specs{{
            {"threshold","Threshold",-60,0,false},
            {"ratio","Ratio",1,20,true},
            {"attack","Attack",0.1,100,true},
            {"release","Release",10,2000,true},
            {"knee","Knee",0,24,false},
            {"makeup","Makeup",-12,24,false},
            {"mix","Mix",0,1,false},
        }};
        if(i>=specs.size())return {};
        return specs[i];
    }
    double midiRaw(size_t i)const noexcept override{
        switch(i){
            case 0:return accepted_.thresholdDb;
            case 1:return accepted_.ratio;
            case 2:return accepted_.attackMs;
            case 3:return accepted_.releaseMs;
            case 4:return accepted_.kneeDb;
            case 5:return accepted_.makeupDb;
            case 6:return accepted_.mix;
            default:return 0;
        }
    }
    void serviceMidiScalar()noexcept override{if(midiPending()){Completion ignored{};(void)pollCompletion(ignored);}}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        CompressorSettings next=accepted_;
        switch(i){
            case 0:next.thresholdDb=static_cast<float>(raw);break;
            case 1:next.ratio=static_cast<float>(raw);break;
            case 2:next.attackMs=static_cast<float>(raw);break;
            case 3:next.releaseMs=static_cast<float>(raw);break;
            case 4:next.kneeDb=static_cast<float>(raw);break;
            case 5:next.makeupDb=static_cast<float>(raw);break;
            case 6:next.mix=static_cast<float>(raw);break;
            default:return false;
        }
        return submitSettings(next,request,fence,generation);
    }
public:
    [[nodiscard]] CompressorSettings acceptedSettings() const noexcept {return accepted_;}
    [[nodiscard]] double acceptedSampleRate() const noexcept {return rate_;}
    [[nodiscard]] float observedGainReductionDb() const noexcept {
        return meter_.load(std::memory_order_relaxed);
    }
    // Snapshot/UI thread only. The callback publishes linear block peaks,
    // avoiding extra per-sample transcendental math in the audio path.
    [[nodiscard]] float observedInputPeakDbfs() const noexcept {
        return peakToDbfs(inputPeak_.load(std::memory_order_relaxed));
    }
    [[nodiscard]] float observedOutputPeakDbfs() const noexcept {
        return peakToDbfs(outputPeak_.load(std::memory_order_relaxed));
    }
    [[nodiscard]] std::uint64_t observedBlockSerial() const noexcept {
        return processedBlocks_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool isReady() const noexcept {return ready_;}
    void sealForRealtime() noexcept override {published_=true;}
    bool stateSnapshotQuiescent() const noexcept override {
        return controlEditsSettled()&&queued_.empty()&&completion_.empty();
    }
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    void getStateInformation(juce::MemoryBlock& out) override {
        juce::MemoryOutputStream writer(out,false);
        writer.writeInt(0x41434d50); // ACMP
        writer.writeInt(1);
        writer.writeFloat(accepted_.thresholdDb);
        writer.writeFloat(accepted_.ratio);
        writer.writeFloat(accepted_.attackMs);
        writer.writeFloat(accepted_.releaseMs);
        writer.writeFloat(accepted_.kneeDb);
        writer.writeFloat(accepted_.makeupDb);
        writer.writeFloat(accepted_.mix);
    }
    bool restoreUnpublishedState(const void* data,int bytes) {
        if(published_||!data||bytes!=36||!queued_.empty()||
           !completion_.empty())return false;
        juce::MemoryInputStream input(data,static_cast<std::size_t>(bytes),false);
        if(input.readInt()!=0x41434d50||input.readInt()!=1)return false;
        CompressorSettings s{};
        s.thresholdDb=input.readFloat();
        s.ratio=input.readFloat();
        s.attackMs=input.readFloat();
        s.releaseMs=input.readFloat();
        s.kneeDb=input.readFloat();
        s.makeupDb=input.readFloat();
        s.mix=input.readFloat();
        return input.isExhausted()&&applyUnpublishedSettings(s);
    }
    bool applyUnpublishedSettings(const CompressorSettings& s) {
        // Offline editor and restore share the same staging path. Never
        // modify audio-owned state on a published processor.
        if(published_||!queued_.empty()||!completion_.empty()||
           !ChannelCompressor::validSettings(s)||!core_.stageUnpublished(s))return false;
        accepted_=s;
        return true;
    }
    void setStateInformation(const void* data,int size) override {
        (void)restoreUnpublishedState(data,size);
    }
private:
    struct Edit {std::uint64_t requestId=0;ChannelCompressor::PreparedEdit packet{};const std::atomic<uint64_t>* fence=nullptr;uint64_t generation=0;};
    ChannelCompressor core_{};
    FxSpsc<Edit,32> queued_{};
    FxSpsc<Completion,32> completion_{};
    CompressorSettings accepted_=channelCompressorFactoryDefault;
    std::atomic<float> meter_{0.f};
    std::atomic<float> inputPeak_{0.f},outputPeak_{0.f};
    std::atomic<std::uint64_t> processedBlocks_{0};
    double rate_=0.;
    bool ready_=false,published_=false;
};
} // namespace armix::builtin_fx
