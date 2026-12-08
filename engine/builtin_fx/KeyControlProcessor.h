// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "key_control/KeyControlCore.h"
#include "FxSpsc.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>

namespace armix::builtin_fx {
// Unregistered candidate adapter. Host admission/ACK bridge remain separate;
// only accepted mailbox receipts may update persistent/UI state.
class KeyControlProcessor final : public juce::AudioProcessor,
                                  public armix::mixer::RealtimeNativeFxControl {
public:
    static constexpr const char* catalogIdentity="armix.builtin.key-control.v1";
    struct Completion {std::uint64_t requestId=0;int semitones=0;bool applied=false;};
    struct MidiReceipt {int accepted=0,pending=0,settled=0;std::uint64_t pendingTicket=0,settledTicket=0;bool settledOk=false;};
    KeyControlProcessor():juce::AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
    const juce::String getName() const override {return "KeyControl";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {
        return rate_>0?double(getLatencySamples())/rate_:0.;
    }
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Current";}
    void changeProgramName(int,const juce::String&) override {}
#if defined(ARMIX_NATIVE_KEYCONTROL_EDITOR)
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override {return false;}
    juce::AudioProcessorEditor* createEditor() override {return nullptr;}
#endif
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        return b.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
               b.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate,int frames) override {
        if(sealed_)return;
        core_.release();
        ready_=false;setLatencySamples(0);
        if(!core_.prepare(rate,frames,accepted_))return;
        rate_=rate;ready_=true;fault_.store(false,std::memory_order_relaxed);
        setRateAndBufferSizeDetails(rate,frames);setLatencySamples(core_.latency());
    }
    void releaseResources() override {core_.release();ready_=false;}
    bool isReady() const noexcept {return ready_;}
    bool requiresContinuousBypassProcessing() const noexcept override {return true;}
    void sealForRealtime() noexcept override {sealed_=true;}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals guard;
        if(!ready_||pcm.getNumChannels()!=2||pcm.getNumSamples()<=0)return;
        // The host drains the mailbox while fully bypassed; active/fading
        // blocks must consume it here, as with other native FX adapters.
        consumeRealtimeEdits();
        if(!core_.process(pcm.getWritePointer(0),pcm.getWritePointer(1),pcm.getNumSamples()))
            fault_.store(true,std::memory_order_release);
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override {}
    bool faulted() const noexcept {return fault_.load(std::memory_order_acquire);}
    bool queueKey(int key,std::uint64_t request) noexcept {
        if(!ready_||!request||faulted()||!key_control::Core::validKey(key)||!controlEditsSettled())return false;
        return trackControlEdit(queue_.push({request,key}));
    }
    void consumeRealtimeEdits() noexcept override {
        Edit e;
        if(!ready_||!completion_.canPush()||!queue_.pop(e))return;
        const bool ok=(!e.fence||e.fence->load(std::memory_order_acquire)==e.generation)&&!core_.faulted()&&core_.setKey(e.key);
        (void)completion_.push({e.id,core_.targetKey(),ok});
    }
    void settleDetachedStateStep() override {
        Completion completion{};
        (void)pollCompletion(completion);
        consumeRealtimeEdits();
        (void)pollCompletion(completion);
    }
    bool pollCompletion(Completion& out) noexcept {
        if(!settleControlEdit(completion_.pop(out)))return false;
        if(out.applied){accepted_=out.semitones;++acceptedRevision_;}
        else out.semitones=accepted_;
        // One native completion consumer; GUI orphan drain and MIDI service
        // both settle the same receipt, never a second parameter owner.
        if(midiFlight_){
            const auto completed=midiFlight_;midiFlight_=0;
            const bool current=midiFence_&&midiFence_->load(std::memory_order_acquire)==midiGeneration_;
            if(current&&midiPending_!=completed&&midiDesired_!=accepted_&&enqueueMidi())return true;
            midiSettled_=midiPending_;midiSettledKey_=accepted_;
            midiSettledOk_=current&&out.applied&&out.requestId==completed&&accepted_==midiDesired_;
            midiPending_=0;midiFence_.reset();
        }
        return true;
    }
    // CONTROL-only; keep one in-flight callback edit plus latest intent.
    // AUDIO reads only a retained raw atomic fence, no shared_ptr operations.
    bool queueMidiKey(int key,const std::shared_ptr<std::atomic<std::uint64_t>>& fence,std::uint64_t generation) noexcept {
        if(!ready_||faulted()||!key_control::Core::validKey(key)||!fence||
           fence->load(std::memory_order_acquire)!=generation)return false;
        if(midiFlight_){
            if(fence!=midiFence_||generation!=midiGeneration_)return false;
            if(key!=midiDesired_){midiDesired_=key;midiPending_=++midiSerial_;}
            return true;
        }
        if(!controlEditsSettled())return false;
        if(key==accepted_)return true;
        midiFence_=fence;midiGeneration_=generation;midiDesired_=key;midiPending_=++midiSerial_;
        if(enqueueMidi())return true;
        midiPending_=0;midiFence_.reset();return false;
    }
    bool midiPending() const noexcept {return midiFlight_!=0;}
    void serviceMidiKey() noexcept {if(midiFlight_){Completion ignored{};(void)pollCompletion(ignored);}}
    MidiReceipt midiReceipt() const noexcept {return {accepted_,midiDesired_,midiSettledKey_,midiPending_,midiSettled_,midiSettledOk_};}
    int acceptedKey() const noexcept {return accepted_;}
    std::uint64_t acceptedRevision() const noexcept {return acceptedRevision_;}
    bool stateSnapshotQuiescent() const noexcept override {return controlEditsSettled();}
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    void getStateInformation(juce::MemoryBlock& out) override {
        out.reset();
        if(!stateSnapshotQuiescent())return;
        const std::array<std::uint8_t,8> state{'A','K','E','Y',1,std::uint8_t(accepted_+6),0,0};
        out.append(state.data(),state.size());
    }
    bool restoreUnpublishedState(const void* ptr,int size) noexcept {
        if(sealed_||!ptr||size!=8||!stateSnapshotQuiescent())return false;
        const auto* p=static_cast<const std::uint8_t*>(ptr);
        if(std::memcmp(p,"AKEY",4)!=0||p[4]!=1||p[5]>12||p[6]||p[7])return false;
        return setUnpublishedKey(int(p[5])-6);
    }
    bool setUnpublishedKey(int key) noexcept {
        if(sealed_||!stateSnapshotQuiescent()||!key_control::Core::validKey(key))return false;
        if(ready_&&!core_.setInitialKey(key))return false;
        accepted_=key;return true;
    }
    void setStateInformation(const void* p,int size) override {(void)restoreUnpublishedState(p,size);}
private:
    struct Edit {std::uint64_t id=0;int key=0;const std::atomic<std::uint64_t>* fence=nullptr;std::uint64_t generation=0;};
    bool enqueueMidi() noexcept {
        if(!ready_||faulted()||!midiFence_||midiFence_->load(std::memory_order_acquire)!=midiGeneration_||
           !trackControlEdit(queue_.push({midiPending_,midiDesired_,midiFence_.get(),midiGeneration_})))return false;
        midiFlight_=midiPending_;return true;
    }
    std::shared_ptr<std::atomic<std::uint64_t>> midiFence_;
    std::uint64_t midiGeneration_=0,midiSerial_=0,midiFlight_=0,midiPending_=0,midiSettled_=0;
    int midiDesired_=0,midiSettledKey_=0;
    bool midiSettledOk_=false;
    key_control::Core core_;
    FxSpsc<Edit,4> queue_;
    FxSpsc<Completion,4> completion_;
    static_assert(std::atomic<bool>::is_always_lock_free);
    std::atomic<bool> fault_{false};
    std::uint64_t acceptedRevision_=0;
    int accepted_=0;double rate_=0.;
    bool ready_=false,sealed_=false;
};
}

#if defined(ARMIX_NATIVE_KEYCONTROL_EDITOR)
#include "KeyControlNativeEditor.h"
#endif
