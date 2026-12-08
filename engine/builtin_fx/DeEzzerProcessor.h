// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiScalarOwner.h"
#include "de_ezzer/DeEzzerInsert.h"
#include "../core/RealtimeNativeFxControl.h"
#include "../core/NativeFxCueBus.h"
#include <juce_audio_processors/juce_audio_processors.h>
namespace armix::builtin_fx {
// Existing FxInstance owns this processor and its single stereo PCM callback.
class DeEzzerProcessor final : public juce::AudioProcessor,public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* catalogIdentity="armix.builtin.de-ezzer.v1";
    DeEzzerProcessor():juce::AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
        instance_(nextInstance_.fetch_add(1,std::memory_order_relaxed)) {setLatencySamples(0);}
    const juce::String getName() const override {return "de-Ezzer";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Current";}
    void changeProgramName(int,const juce::String&) override {}
#if defined(ARMIX_NATIVE_MIXER_PRIMARY)
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override {return false;}
    juce::AudioProcessorEditor* createEditor() override {return nullptr;}
#endif
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
               layout.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate,int frames) override {
        const auto epoch=insert_.identity().epoch;
        ready_=epoch!=std::numeric_limits<std::uint64_t>::max()&&
            insert_.prepare({instance_,epoch+1},rate,2,frames);
        if(ready_)setRateAndBufferSizeDetails(rate,frames);
        submittedSequence_=0;fullyBypassed_=false;cueBypassed_=false;audioEpoch_=ready_?epoch+1:0;
    }
    void releaseResources() override {ready_=false;audioEpoch_=0;}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if(!ready_||pcm.getNumChannels()<2||pcm.getNumSamples()<=0)return;
        // FxInstance calls the edit hook itself only when fully bypassed.
        if(!fullyBypassed_)consumeRealtimeEdits();
        auto* l=pcm.getWritePointer(0);auto* r=pcm.getWritePointer(1);const int n=pcm.getNumSamples();
        if(!cueBypassed_){
            if(auto* cue=armix::mixer::FxCueScope::claim(instance_,audioEpoch_,n)){
                const auto mode=static_cast<de_ezzer::CueMode>(cue->mode);
                if(insert_.processAudioWithCue(l,r,n,mode,cue->left,cue->right)){
                    cue->written=true;return;
                }
            }
        }
        (void)insert_.processAudio(l,r,n);
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override {}
    void consumeRealtimeEdits() noexcept override {if(ready_)insert_.consumeRealtimeEdits();}
    bool requiresContinuousBypassProcessing() const noexcept override {return true;}
    void onRealtimeBypass(bool requested,bool fully) noexcept override {fullyBypassed_=fully;cueBypassed_=requested||fully;}
    void sealForRealtime() noexcept override {insert_.seal();}
    bool stateSnapshotQuiescent() const noexcept override {return insert_.stateSnapshotQuiescent();}
    bool isReady() const noexcept {return ready_;}
    bool queue(const de_ezzer::Command& cmd) noexcept {if(midiPending()||!ready_||!insert_.submit(cmd))return false;
        submittedSequence_=std::max(submittedSequence_,cmd.sequence);return true;}
    std::uint64_t queueNativeEditor(de_ezzer::Settings settings) noexcept {
        if(!stateSnapshotQuiescent()||submittedSequence_==std::numeric_limits<std::uint64_t>::max())return 0;
        const auto next=submittedSequence_+1;
        return queue({identity(),next,settings,de_ezzer::Audition::Normal})?next:0;
    }
    void settleDetachedStateStep() override {
        de_ezzer::Ack ack{};(void)pollAck(ack);consumeRealtimeEdits();(void)pollAck(ack);
    }
    bool pollAck(de_ezzer::Ack& ack) noexcept {if(!insert_.pollAck(ack))return false;
        if(midiSequence_&&ack.sequence==midiSequence_){const auto request=midiRequest_;midiSequence_=midiRequest_=0;(void)settleMidiScalar(request,ack.code==de_ezzer::AckCode::Applied);return false;}return true;}
    size_t midiCount()const noexcept override{return 4;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,4> specs{{
            {"amount","Amount",0,1,false,0},
            {"sensitivity","Sensitivity",0,1,false,0},
            {"range","Range",0,18,false,0},
            {"enabled","Power",0,1,false,2},
        }};
        return i<specs.size()?std::optional<MidiScalarSpec>{specs[i]}:std::nullopt;
    }
    double midiRaw(size_t i)const noexcept override{
        const auto settings=insert_.acceptedSettings();
        switch(i){
            case 0:return settings.amount;
            case 1:return settings.sensitivity;
            case 2:return settings.rangeDb;
            case 3:return settings.enabled;
            default:return 0;
        }
    }
    void serviceMidiScalar()noexcept override{if(midiPending()){de_ezzer::Ack ignored{};(void)pollAck(ignored);}}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i))return false;
        auto settings=insert_.acceptedSettings();
        switch(i){
            case 0:settings.amount=static_cast<float>(raw);break;
            case 1:settings.sensitivity=static_cast<float>(raw);break;
            case 2:settings.rangeDb=static_cast<float>(raw);break;
            case 3:settings.enabled=raw>=.5;break;
            default:return false;
        }
        if(submittedSequence_==std::numeric_limits<uint64_t>::max())return false;
        const auto next=submittedSequence_+1;
        if(!insert_.submit({identity(),next,settings,de_ezzer::Audition::Normal,fence,generation}))return false;
        submittedSequence_=midiSequence_=next;midiRequest_=request;return true;
    }
public:
    void requestAnalysis() noexcept {if(ready_)insert_.requestAnalysis();}
    de_ezzer::Snapshot readback() noexcept {return insert_.readback();}
    de_ezzer::Identity identity() const noexcept {return insert_.identity();}
    void getStateInformation(juce::MemoryBlock& out) override {
        out.setSize(0);if(!stateSnapshotQuiescent())return;
        const auto bytes=insert_.acceptedState();out.append(bytes.data(),bytes.size());
    }
    bool restoreUnpublishedState(const void* data,int size) {
        const bool ok=size>=0&&insert_.restoreUnpublished(data,static_cast<std::size_t>(size));
        if(ok&&ready_)audioEpoch_=insert_.identity().epoch;
        return ok;
    }
    void setStateInformation(const void* data,int size) override {(void)restoreUnpublishedState(data,size);}
private:
    inline static std::atomic<std::uint64_t> nextInstance_{1};
    de_ezzer::Insert insert_;
    const std::uint64_t instance_;
    std::uint64_t submittedSequence_=0,midiSequence_=0,midiRequest_=0;
    std::uint64_t audioEpoch_=0; // set only while quiescent, read on audio
    bool ready_=false,fullyBypassed_=false,cueBypassed_=false;
};
} // namespace armix::builtin_fx

#if defined(ARMIX_NATIVE_MIXER_PRIMARY)
#include "de_ezzer/DeEzzerNativeEditor.h"
#endif
