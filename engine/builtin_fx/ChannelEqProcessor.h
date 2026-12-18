// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ChannelEq.h"
#include "FxSpsc.h"
#include "NativeMidiScalarOwner.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cmath>

// One ordinary stereo FX processor in the EXISTING ordered ChannelId rack.
// The established FxInstance owns this processor, per-slot identity, bypass,
// graph latency and retirement. No second callback and no fixed pre-VST bank.
// Single message-thread producer; single audio callback consumer.
namespace armix::builtin_fx {
template<class T,std::size_t Capacity> using EqSpsc=FxSpsc<T,Capacity>;

class ChannelEqProcessor final : public juce::AudioProcessor,
    public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* catalogIdentity="armix.builtin.channel-eq.v1";
    struct Completion {
        std::uint64_t requestId=0;
        std::uint8_t bandIndex=0;
        Band band{};
        bool applied=false;
        std::array<Band,ChannelEq::bandCount> bank{};
    };

    ChannelEqProcessor()
      : juce::AudioProcessor(BusesProperties()
          .withInput("Input",juce::AudioChannelSet::stereo(),true)
          .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {
        // All 8 defaults are owned by the same DSP definition as the graph.
        for(std::size_t i=0;i<ChannelEq::bandCount;++i) {
            accepted_[i].frequencyHz=channelEqSlots[i].defaultHz;
            accepted_[i].q=channelEqSlots[i].kind==FilterKind::bell?1.f:0.70710678f;
        }
    }
    const juce::String getName() const override {return "Parametric EQ";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Current";}
    void changeProgramName(int,const juce::String&) override {}
#if defined(ARMIX_NATIVE_TITANIUM_EQ)
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override {return false;} // existing WebView2 modeless editor
    juce::AudioProcessorEditor* createEditor() override {return nullptr;}
#endif
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannelSet()==juce::AudioChannelSet::stereo()
            &&layout.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double sampleRate,int) override {
        // Host prepares this before publishing the immutable native graph.
        if(!eq_.prepare(sampleRate)){ready_=false;return;}
        rate_=sampleRate;
        bool restored=true;
        for(std::size_t i=0;i<accepted_.size();++i)
            { auto setting=accepted_[i];
                if(!setting.enabled)setting.frequencyHz=std::min(setting.frequencyHz,eq_.maxFrequencyHz());
                restored=eq_.setBand(i,setting)&&restored;
                accepted_[i]=setting; }
        ready_=restored;
    }
    void releaseResources() override {ready_=false;}
    bool supportsExactIdle() const noexcept override {return true;}
    bool tryExactIdle(const float* l,const float* r,int n) noexcept override {
        return ready_ && l && r && n>0 && queued_.empty() &&
            bankQueue_.empty()&&eq_.tryExactIdle(l,r,static_cast<std::size_t>(n));
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if(!ready_||pcm.getNumChannels()<2||pcm.getNumSamples()<=0)return;
        consumeRealtimeEdits();
        eq_.processStereo(pcm.getWritePointer(0),pcm.getWritePointer(1),
                          static_cast<std::size_t>(pcm.getNumSamples()));
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override {}

    // AUDIO thread: bounded one control packet per block. The host calls
    // this also when fully bypassed; there is no second callback or worker.
    void consumeRealtimeEdits() noexcept override {
        Edit next;
        if(!ready_||!completion_.canPush())return;
        if(!bankQueue_.empty()){
            BankEdit bank;
            if(!bankQueue_.pop(bank))return;
            Completion receipt;
            receipt.requestId=bank.requestId;
            receipt.bandIndex=static_cast<std::uint8_t>(ChannelEq::bandCount);
            receipt.applied=eq_.applyPreparedBank(bank.edits);
            if(receipt.applied)for(std::size_t i=0;i<receipt.bank.size();++i)receipt.bank[i]=bank.edits[i].band;
            (void)completion_.push(receipt);return;
        }
        if(!queued_.pop(next))return;
        const bool ok=(!next.fence||next.fence->load(std::memory_order_acquire)==next.generation)&&eq_.applyPreparedBand(next.prepared);
        completion_.push({next.requestId,
            static_cast<std::uint8_t>(next.prepared.index),next.prepared.band,ok});
    }

    // Control-thread only. Compiles coefficients off realtime, then publishes
    // one bounded block-boundary command. Queued is NOT DSP-applied.
    bool queueBand(std::size_t index,const Band& band,std::uint64_t id) noexcept {
        if(midiPending()||!bankQueue_.empty())return false;
        return submitBand(index,band,id,nullptr,0);
    }
    bool queuePresetBank(const std::array<Band,ChannelEq::bandCount>& values,std::uint64_t id) noexcept {
        if(!ready_||!id||midiPending()||!stateSnapshotQuiescent())return false;
        BankEdit b;b.requestId=id;
        for(std::size_t i=0;i<values.size();++i)
            if(!ChannelEq::prepareBandEdit(i,values[i],rate_,b.edits[i]))return false;
        return trackControlEdit(bankQueue_.push(b));
    }
private:
    bool submitBand(std::size_t index,const Band& band,std::uint64_t id,const std::atomic<uint64_t>* fence,uint64_t generation) noexcept {
        if(!ready_||!id||index>=ChannelEq::bandCount||!bankQueue_.empty())return false;
        Edit e;e.requestId=id;e.fence=fence;e.generation=generation;
        if(!ChannelEq::prepareBandEdit(index,band,rate_,e.prepared))
            return false;
        return trackControlEdit(queued_.push(e));
    }
    // Control-thread only, after a callback completion: accepted_ is never
    // accessed by processBlock, so Show/GUI reads cannot race DSP histories.
public:
    void settleDetachedStateStep() override {
        Completion completion{};
        (void)pollCompletion(completion);
        consumeRealtimeEdits();
        (void)pollCompletion(completion);
    }
    bool pollCompletion(Completion& result) noexcept {
        if(!completion_.pop(result))return false;
        if(result.applied){
            if(result.bandIndex<accepted_.size())accepted_[result.bandIndex]=result.band;
            else if(result.bandIndex==accepted_.size())accepted_=result.bank;
        }
        (void)settleControlEdit(true);
        if(settleMidiScalar(result.requestId,result.applied))return false;
        return true;
    }
    size_t midiCount()const noexcept override{return ChannelEq::bandCount*5;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,40> specs{{
            {"hpf.enabled","HPF · Enable",0,1,false,2},
            {"hpf.frequency","HPF · Frequency",20,20000,true,0},
            {"hpf.gain","HPF · Gain",-18,18,false,0},
            {"hpf.q","HPF · Q",0.2,12,true,0},
            {"hpf.slope","HPF · Slope",12,24,false,2},
            {"low-shelf.enabled","Low shelf · Enable",0,1,false,2},
            {"low-shelf.frequency","Low shelf · Frequency",20,20000,true,0},
            {"low-shelf.gain","Low shelf · Gain",-18,18,false,0},
            {"low-shelf.q","Low shelf · Q",0.2,12,true,0},
            {"low-shelf.slope","Low shelf · Slope",12,24,false,2},
            {"peq-1.enabled","PEQ 1 · Enable",0,1,false,2},
            {"peq-1.frequency","PEQ 1 · Frequency",20,20000,true,0},
            {"peq-1.gain","PEQ 1 · Gain",-18,18,false,0},
            {"peq-1.q","PEQ 1 · Q",0.2,12,true,0},
            {"peq-1.slope","PEQ 1 · Slope",12,24,false,2},
            {"peq-2.enabled","PEQ 2 · Enable",0,1,false,2},
            {"peq-2.frequency","PEQ 2 · Frequency",20,20000,true,0},
            {"peq-2.gain","PEQ 2 · Gain",-18,18,false,0},
            {"peq-2.q","PEQ 2 · Q",0.2,12,true,0},
            {"peq-2.slope","PEQ 2 · Slope",12,24,false,2},
            {"peq-3.enabled","PEQ 3 · Enable",0,1,false,2},
            {"peq-3.frequency","PEQ 3 · Frequency",20,20000,true,0},
            {"peq-3.gain","PEQ 3 · Gain",-18,18,false,0},
            {"peq-3.q","PEQ 3 · Q",0.2,12,true,0},
            {"peq-3.slope","PEQ 3 · Slope",12,24,false,2},
            {"peq-4.enabled","PEQ 4 · Enable",0,1,false,2},
            {"peq-4.frequency","PEQ 4 · Frequency",20,20000,true,0},
            {"peq-4.gain","PEQ 4 · Gain",-18,18,false,0},
            {"peq-4.q","PEQ 4 · Q",0.2,12,true,0},
            {"peq-4.slope","PEQ 4 · Slope",12,24,false,2},
            {"high-shelf.enabled","High shelf · Enable",0,1,false,2},
            {"high-shelf.frequency","High shelf · Frequency",20,20000,true,0},
            {"high-shelf.gain","High shelf · Gain",-18,18,false,0},
            {"high-shelf.q","High shelf · Q",0.2,12,true,0},
            {"high-shelf.slope","High shelf · Slope",12,24,false,2},
            {"lpf.enabled","LPF · Enable",0,1,false,2},
            {"lpf.frequency","LPF · Frequency",20,20000,true,0},
            {"lpf.gain","LPF · Gain",-18,18,false,0},
            {"lpf.q","LPF · Q",0.2,12,true,0},
            {"lpf.slope","LPF · Slope",12,24,false,2},
        }};
        if(i>=specs.size())return {};
        const bool cut=i/5==0||i/5==7;
        if((cut&&i%5==2)||(!cut&&i%5==4))return {};
        auto spec=specs[i];
        if(i%5==1)spec.high=std::min(20000.,rate_*.45);
        if(spec.high<=spec.low)return {};
        return spec;
    }
    double midiRaw(size_t i)const noexcept override{
        if(i>=midiCount())return 0;
        const auto& b=accepted_[i/5];
        switch(i%5){case 0:return b.enabled?1.:0.;case 1:return b.frequencyHz;
            case 2:return b.gainDb;case 3:return b.q;case 4:return b.slope==Slope::db24?24.:12.;}
        return 0;
    }
    void serviceMidiScalar()noexcept override{if(midiPending()){Completion ignored{};(void)pollCompletion(ignored);}}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i))return false;
        auto b=accepted_[i/5];
        switch(i%5){case 0:b.enabled=raw>=.5;break;case 1:b.frequencyHz=static_cast<float>(raw);break;
            case 2:b.gainDb=static_cast<float>(raw);break;case 3:b.q=static_cast<float>(raw);break;
            case 4:b.slope=raw>=18?Slope::db24:Slope::db12;break;}
        return submitBand(i/5,b,request,fence,generation);
    }
public:
    std::array<Band,ChannelEq::bandCount> acceptedBands() const noexcept {
        return accepted_; // CONTROL thread ONLY
    }
    double acceptedSampleRate() const noexcept {return rate_;}
    bool isReady() const noexcept {return ready_;}
    void sealForRealtime() noexcept override {published_=true;}
    bool stateSnapshotQuiescent() const noexcept override {
        // CONTROL only; accepted_ is updated solely when the receipt is
        // consumed. A popped, not-yet-acknowledged edit is still pending.
        return controlEditsSettled()&&queued_.empty()&&bankQueue_.empty()&&completion_.empty();
    }

    // The native Show's vendor-state lease already serializes state on the
    // control thread. Built-in DSP uses that same per-insert lease and schema,
    // not a second fixed channel EQ snapshot.
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    void getStateInformation(juce::MemoryBlock& destination) override {
        juce::MemoryOutputStream output(destination,false);
        output.writeInt(0x41504551); // "APEQ"
        output.writeInt(1);
        for(const auto& b:accepted_) {
            output.writeByte(b.enabled?1:0);
            output.writeFloat(b.frequencyHz);
            output.writeFloat(b.gainDb);
            output.writeFloat(b.q);
            output.writeByte(static_cast<char>(b.slope));
        }
    }
    // Only a NEW, unpublished processor is permitted to receive a binary
    // Show restore. Mutating a live published DSP would race its callback.
    // The Show builder may call this before OR after prepareToPlay; both
    // restore the complete bank, and the next audio block starts settled.
    // For future ChannelId Show preflight, use the bool-returning method
    // rather than JUCE's legacy void setter so errors are not hidden.
    bool restoreUnpublishedState(const void* data,int size) {
        if(published_||!data||
           size!=8+static_cast<int>(ChannelEq::bandCount)*14 ||
           !queued_.empty()||!completion_.empty())return false;
        juce::MemoryInputStream input(data,static_cast<std::size_t>(size),false);
        if(input.readInt()!=0x41504551||input.readInt()!=1)return false;
        std::array<Band,ChannelEq::bandCount> next{};
        for(auto& b:next) {
            const int enabled=input.readByte();
            if(enabled!=0&&enabled!=1)return false;
            b.enabled=enabled!=0;
            b.frequencyHz=input.readFloat();
            b.gainDb=input.readFloat();
            b.q=input.readFloat();
            const int slope=input.readByte();
            if(slope!=12&&slope!=24)return false;
            b.slope=slope==24?Slope::db24:Slope::db12;
        }
        return input.isExhausted()&&applyUnpublishedBank(next);
    }
    bool applyUnpublishedBank(std::array<Band,ChannelEq::bandCount> next) {
        if(published_||!stateSnapshotQuiescent())return false;
        const double validationRate=ready_?rate_:48000.;
        const float maxHz=static_cast<float>(
            std::min(20000.0,validationRate*0.45));
        for(std::size_t i=0;i<next.size();++i) {
            // The DSP already clamps DISABLED bands on a device-rate switch.
            // Saved frequency must first be sane; then only an inactive band
            // may be clamped below the new Nyquist guard. Enabled invalid
            // filters are rejected, never silently retuned.
            if(!std::isfinite(next[i].frequencyHz)||
                next[i].frequencyHz<20.f||next[i].frequencyHz>20000.f)
                return false;
            if(!next[i].enabled)
                next[i].frequencyHz=std::min(next[i].frequencyHz,maxHz);
            ChannelEq::PreparedBandEdit prepared{};
            if(!ChannelEq::prepareBandEdit(i,next[i],validationRate,prepared))
                return false; // all-or-nothing preflight
        }
        if(ready_) {
            for(std::size_t i=0;i<next.size();++i)
                if(!eq_.setBand(i,next[i]))return false;
            if(!eq_.prepare(rate_))return false; // start without stale ramp
        }
        accepted_=next;
        return true;
    }
    void setStateInformation(const void* data,int size) override {
        (void)restoreUnpublishedState(data,size);
    }

private:
    struct BankEdit{std::uint64_t requestId=0;std::array<ChannelEq::PreparedBandEdit,ChannelEq::bandCount> edits{};};
    EqSpsc<BankEdit,2> bankQueue_{};
    struct Edit {std::uint64_t requestId=0;ChannelEq::PreparedBandEdit prepared{};const std::atomic<uint64_t>* fence=nullptr;uint64_t generation=0;};
    ChannelEq eq_{};
    EqSpsc<Edit,32> queued_{};
    EqSpsc<Completion,32> completion_{};
    std::array<Band,ChannelEq::bandCount> accepted_{};
    double rate_=0.; // control-owned immutable after prepare
    bool ready_=false; // prepared before graph publication
    bool published_=false; // CONTROL-only, sealed by FxInstance off callback
};
} // namespace armix::builtin_fx
