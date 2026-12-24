// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiScalarOwner.h"
#include "enhancer/Insert.h"
#include "../core/RealtimeNativeFxControl.h"
#include "../core/PreparedMixerBlock.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <limits>
namespace armix::builtin_fx {
class EnhancerProcessor : public juce::AudioProcessor,public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* catalogIdentity="armix.builtin.enhancer.v1";
    static constexpr const char* v2CatalogIdentity="armix.builtin.enhancer.v2";
    static bool matchesCatalog(const juce::String& id){return id==catalogIdentity||id==v2CatalogIdentity;}
    explicit EnhancerProcessor(bool v2=false):juce::AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
        v2_(v2),instance_(nextInstance_.fetch_add(1,std::memory_order_relaxed)){setLatencySamples(0);}
    const juce::String getName() const override{return v2_?"Enhancer V2":"Enhancer";}
    bool isV2()const noexcept{return v2_;}
    bool acceptsMidi() const override{return false;}
    bool producesMidi() const override{return false;}
    bool isMidiEffect() const override{return false;}
    double getTailLengthSeconds() const override{return 0.;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const juce::String getProgramName(int) override{return "Current";}
    void changeProgramName(int,const juce::String&) override{}
#if defined(ARMIX_NATIVE_ENHANCER_EDITOR)
    bool hasEditor() const override{return true;}
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override{return false;}
    juce::AudioProcessorEditor* createEditor() override{return nullptr;}
#endif
    bool isBusesLayoutSupported(const BusesLayout& l) const override{
        return l.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double fs,int frames) override {
        // Host creates a fresh processor for each prepared graph lease.
        // Do not mutate a sealed live processor or discard outstanding ACKs.
        if(sealed_)return;
        if(frames<16||frames>armix::mixer::PreparedMixerBlock::hardFrameLimit||
           epoch_==std::numeric_limits<std::uint64_t>::max())return;
        const auto p=insert_?insert_->accepted():saved_;
        insert_.reset();insert_.emplace();
        if(!insert_->prepare(fs,2,epoch_+1,p,v2_)){insert_.reset();return;}
        ++epoch_;setRateAndBufferSizeDetails(fs,frames);
    }
    void releaseResources() override{
        if(insert_){
            // Host lifecycle is quiescent: retain an already-applied receipt
            // even if the control timer has not polled it yet.
            enhancer::Control::Ack ack{};(void)insert_->poll(ack);
            saved_=insert_->accepted();
        }
        insert_.reset();sealed_=false;
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override{
        juce::ScopedNoDenormals noDenormals;
        if(!insert_||pcm.getNumChannels()<2||pcm.getNumSamples()<=0)return;
        (void)insert_->process(pcm.getWritePointer(0),pcm.getWritePointer(1),static_cast<std::size_t>(pcm.getNumSamples()));
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override{}
    void consumeRealtimeEdits() noexcept override{if(insert_)insert_->consume();}
    // Preserve adaptive filter history across the existing host wet/dry fade.
    bool requiresContinuousBypassProcessing() const noexcept override{return true;}
    void onRealtimeBypass(bool requested,bool fully) noexcept override{if(insert_)insert_->onBypass(requested,fully);}
    void sealForRealtime() noexcept override{sealed_=true;if(insert_)insert_->seal();}
    bool stateSnapshotQuiescent() const noexcept override{return insert_&&insert_->quiescent();}
    bool supportsLiveStateSnapshot() const noexcept override{return true;}
    bool isReady() const noexcept{return insert_&&insert_->ready();}
    std::uint64_t instance() const noexcept{return instance_;}
    std::uint64_t epoch() const noexcept{return epoch_;}
    std::uint64_t revision() const noexcept{return insert_?insert_->revision():0;}
    enhancer::Parameters accepted() const noexcept{return insert_?insert_->accepted():saved_;}
    bool queue(enhancer::Control::Command c) noexcept{return !midiPending()&&insert_&&insert_->submit(c);}
    void settleDetachedStateStep() override {
        enhancer::Control::Ack ack{};(void)pollAck(ack);consumeRealtimeEdits();(void)pollAck(ack);
    }
    bool pollAck(enhancer::Control::Ack& a) noexcept{if(!insert_||!insert_->poll(a))return false;
        if(midiRevision_&&a.revision==midiRevision_){const auto request=midiRequest_;midiRevision_=midiRequest_=0;(void)settleMidiScalar(request,a.applied);return false;}return true;}
    size_t midiCount()const noexcept override{return 7;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,7> specs{{
            {"amount","Amount",0,1,false,0},
            {"bass","Bass",0,1,false,0},
            {"body","Body",0,1,false,0},
            {"detail","Detail",0,1,false,0},
            {"width","Width",0,1,false,0},
            {"trim","Trim",-12,6,false,0},
            {"smart","Smart",0,1,false,2},
        }};
        return i<specs.size()?std::optional<MidiScalarSpec>{specs[i]}:std::nullopt;
    }
    double midiRaw(size_t i)const noexcept override{
        const auto settings=accepted();
        switch(i){
            case 0:return settings.amount;
            case 1:return settings.bass;
            case 2:return settings.body;
            case 3:return settings.detail;
            case 4:return settings.width;
            case 5:return settings.trimDb;
            case 6:return settings.smart;
            default:return 0;
        }
    }
    void serviceMidiScalar()noexcept override{if(midiPending()){enhancer::Control::Ack ignored{};(void)pollAck(ignored);}}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i))return false;
        auto settings=accepted();
        switch(i){
            case 0:settings.amount=static_cast<float>(raw);break;
            case 1:settings.bass=static_cast<float>(raw);break;
            case 2:settings.body=static_cast<float>(raw);break;
            case 3:settings.detail=static_cast<float>(raw);break;
            case 4:settings.width=static_cast<float>(raw);break;
            case 5:settings.trimDb=static_cast<float>(raw);break;
            case 6:settings.smart=raw>=.5;break;
            default:return false;
        }
        if(!insert_||revision()==std::numeric_limits<uint64_t>::max())return false;
        const auto next=revision()+1;
        if(!insert_->submit({epoch_,next,settings,fence,generation}))return false;
        midiRevision_=next;midiRequest_=request;return true;
    }
public:
    void requestObservation() noexcept{if(insert_)insert_->requestObservation();}
    bool pollObservation(enhancer::Insert::Observation& o) noexcept{return insert_&&insert_->pollObservation(o);}
    void getStateInformation(juce::MemoryBlock& out) override{
        out.setSize(0);enhancer::StateCodec::Bytes b{};
        if(insert_&&insert_->save(b))out.append(b.data(),b.size());
    }
    bool restoreUnpublishedState(const void* data,int size) noexcept{
        return !sealed_&&insert_&&size>=0&&insert_->restore(data,static_cast<std::size_t>(size));
    }
    void setStateInformation(const void* data,int size) override{(void)restoreUnpublishedState(data,size);}
private:
    inline static std::atomic<std::uint64_t> nextInstance_{1};
    const bool v2_;
    const std::uint64_t instance_;
    std::optional<enhancer::Insert> insert_;
    enhancer::Parameters saved_{};
    std::uint64_t epoch_=0,midiRevision_=0,midiRequest_=0;bool sealed_=false;
};
class EnhancerV2Processor final : public EnhancerProcessor {
public:
    static constexpr const char* catalogIdentity=EnhancerProcessor::v2CatalogIdentity;
    EnhancerV2Processor():EnhancerProcessor(true){}
};
}

#if defined(ARMIX_NATIVE_ENHANCER_EDITOR)
#include "EnhancerNativeEditor.h"
#endif
