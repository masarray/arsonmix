// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiScalarOwner.h"
#include "anti_noiz/AntiNoizNativeSession.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
namespace armix::builtin_fx {
// Actual JUCE adapter for the existing native FX registry and approved
// inline editor. No new render graph or private audio callback.
class AntiNoizProcessor final : public juce::AudioProcessor,
                               public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* catalogIdentity="armix.builtin.anti-noiz.v1";
    using Core=anti_noiz::Core;
    using Control=anti_noiz::Control;
    using Completion=Control::Completion;
    using Snapshot=anti_noiz::NativeSession::Snapshot;
    using LearnStatus=anti_noiz::NativeSession::LearnStatus;
    AntiNoizProcessor():juce::AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
    const juce::String getName() const override {return "Anti Noiz";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return session_.rate()>0?double(getLatencySamples())/session_.rate():0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Current";}
    void changeProgramName(int,const juce::String&) override {}
#if defined(ARMIX_NATIVE_ANTI_NOIZ_EDITOR)
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override {return false;} // approved WebView owner
    juce::AudioProcessorEditor* createEditor() override {return nullptr;}
#endif
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        auto in=b.getMainInputChannelSet();
        return in==b.getMainOutputChannelSet()&&(in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo());
    }
    void prepareToPlay(double rate,int frames) override {
        if(sealed_)return; // published graph leases are replaced, not re-prepared
        if(frames<=0){session_.release();return;}
        if(!session_.prepare(rate,getTotalNumInputChannels(),sourceRole_))return;
        setRateAndBufferSizeDetails(rate,frames);setLatencySamples(session_.latency());
    }
    void releaseResources() override {session_.release();}
    bool setUnpublishedSourceRole(Core::SourceRole role) noexcept {
        if(sealed_||session_.ready()||static_cast<unsigned>(role)>4u)return false;
        sourceRole_=role;return true;
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if(!session_.ready()||pcm.getNumChannels()!=session_.channels()||pcm.getNumSamples()<=0)return;
        session_.process(pcm.getWritePointer(0),pcm.getNumChannels()==2?pcm.getWritePointer(1):nullptr,pcm.getNumSamples());
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override {}
    void consumeRealtimeEdits() noexcept override {session_.consume();}
    bool requiresContinuousBypassProcessing() const noexcept override {return true;}
    void onRealtimeBypass(bool requested,bool fully) noexcept override {session_.onBypass(requested,fully);}
    void sealForRealtime() noexcept override {sealed_=true;session_.seal();}
    // getStateInformation serializes only the accepted CONTROL settings;
    // the live spectral/history data isn't part of the durable plug-in state.
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    bool stateSnapshotQuiescent() const noexcept override {return session_.quiescent();}
    bool isReady() const noexcept {return session_.ready();}
    Core::Settings acceptedSettings() const noexcept {return session_.acceptedSettings();}
    bool queueSettings(Core::Settings s,std::uint64_t id) noexcept {return !midiPending()&&session_.submit({id,Control::Kind::settings,s});}
    bool queueLearn(std::uint64_t id) noexcept {return !midiPending()&&session_.submit({id,Control::Kind::learn,{}});}
    bool queueClearProfile(std::uint64_t id) noexcept {return !midiPending()&&session_.submit({id,Control::Kind::clearProfile,{}});}
    bool queueAudition(std::uint64_t id) noexcept {return !midiPending()&&session_.submit({id,Control::Kind::audition,{}});}
    void settleDetachedStateStep() override {
        Completion completion{};
        (void)pollCompletion(completion);
        consumeRealtimeEdits();
        (void)pollCompletion(completion);
    }
    bool pollCompletion(Control::Completion& c) noexcept {if(!session_.poll(c))return false;return !settleMidiScalar(c.id,c.applied);}
    size_t midiCount()const noexcept override{return 8;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,8> specs{{
            {"clean","Clean",0,40,false,0},
            {"silence","Silence",0,48,false,0},
            {"music-protect","Music Protect",0,1,false,0},
            {"noise-offset","Noise Offset",-20,20,false,0},
            {"artifact","Artifact Control",0,1,false,0},
            {"vocal-protect","Vocal Protection",0,1,false,0},
            {"enabled","Power",0,1,false,2},
            {"spectral","Spectral Enable",0,1,false,2},
        }};
        return i<specs.size()?std::optional<MidiScalarSpec>{specs[i]}:std::nullopt;
    }
    double midiRaw(size_t i)const noexcept override{
        const auto settings=session_.acceptedSettings();
        switch(i){
            case 0:return settings.cleanDb;
            case 1:return settings.silenceDb;
            case 2:return settings.musicProtect;
            case 3:return settings.noiseOffsetDb;
            case 4:return settings.artifactControl;
            case 5:return settings.vocalProtection;
            case 6:return settings.enabled;
            case 7:return settings.spectralEnabled;
            default:return 0;
        }
    }
    void serviceMidiScalar()noexcept override{if(midiPending()){Completion ignored{};(void)pollCompletion(ignored);}}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i))return false;
        auto settings=session_.acceptedSettings();
        switch(i){
            case 0:settings.cleanDb=static_cast<float>(raw);break;
            case 1:settings.silenceDb=static_cast<float>(raw);break;
            case 2:settings.musicProtect=static_cast<float>(raw);break;
            case 3:settings.noiseOffsetDb=static_cast<float>(raw);break;
            case 4:settings.artifactControl=static_cast<float>(raw);break;
            case 5:settings.vocalProtection=static_cast<float>(raw);break;
            case 6:settings.enabled=raw>=.5;break;
            case 7:settings.spectralEnabled=raw>=.5;break;
            default:return false;
        }
        return session_.submit({request,Control::Kind::settings,settings,fence,generation});
    }
public:
    bool pollTelemetry(Snapshot& s) noexcept {return session_.pollTelemetry(s);}
    // CONTROL-only bounded drain. No DSP state read on this thread.
    Snapshot readObservation() noexcept {
        Snapshot s;
        for(int i=0;i<2;++i)if(!session_.pollTelemetry(s))break;
        return session_.observed();
    }
    void getStateInformation(juce::MemoryBlock& out) override {
        out.reset();if(!session_.quiescent())return;
        if(session_.savesFactoryProfile()){
            const auto bytes=anti_noiz::NativeState::encodeFactory(session_.acceptedSettings());
            out.append(bytes.data(),bytes.size());return;
        }
        const auto bytes=anti_noiz::NativeState::encode(session_.acceptedSettings());
        out.append(bytes.data(),bytes.size());
    }
    bool restoreUnpublishedState(const void* data,int bytes) noexcept {
        if(!data||(bytes!=static_cast<int>(anti_noiz::NativeState::size)&&bytes!=static_cast<int>(anti_noiz::NativeState::legacySize)&&bytes!=static_cast<int>(anti_noiz::NativeState::v2Size)&&bytes!=static_cast<int>(anti_noiz::NativeState::v3Size)&&bytes!=static_cast<int>(anti_noiz::NativeState::factorySize)))return false;
        return session_.restore({static_cast<const std::uint8_t*>(data),static_cast<std::size_t>(bytes)});
    }
    void setStateInformation(const void* data,int bytes) override {(void)restoreUnpublishedState(data,bytes);}
private:
#if defined(ARMIX_NATIVE_ANTI_NOIZ_EDITOR)
    anti_noiz::NativeSession session_{true};
#else
    anti_noiz::NativeSession session_;
#endif
    Core::SourceRole sourceRole_=Core::SourceRole::Unknown;
    bool sealed_=false;
};
}

#if defined(ARMIX_NATIVE_ANTI_NOIZ_EDITOR)
#include "AntiNoizNativeEditor.h"
#endif
