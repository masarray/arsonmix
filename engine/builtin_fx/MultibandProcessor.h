// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "multiband/MultibandViewModel.h"
#include "multiband/MultibandStateCodec.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace armix::builtin_fx {
// One existing ChannelId/FX lease and primary PCM callback. No APVTS
// shadow, WebView transport, worker render graph or VST3 wrapper.
class MultibandProcessor final : public juce::AudioProcessor,
                                 public armix::mixer::RealtimeNativeFxControl {
public:
    static constexpr const char* catalogIdentity="armix.builtin.multiband-dynamics.v1";
    using Settings=multiband::Settings;
    MultibandProcessor():AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {
        for(auto& b:desired_.band)b.compressor.ratio=1.; // neutral dynamics on insert
        setLatencySamples(multiband::Core::addedLatencySamples);
    }
    const juce::String getName() const override {return "Multiband Dynamics";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Current";}
    void changeProgramName(int,const juce::String&) override {}
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        return b.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
               b.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate,int frames) override {
        if(sealed_)return;
        if(ready_)releaseResources();
        if(frames<=0||rate<32000.||rate>192000.)return;
        desired_.soloMask=0;desired_.bypass=false;
        rate_=rate;nextRevision_=2;pending_=false;
        ready_=binding_.prepare(desired_,rate_,++generation_);
        if(ready_)setRateAndBufferSizeDetails(rate,frames);
        consumed_=hostDry_=false;
    }
    // Only lifecycle owner calls this after audio graph retirement.
    void releaseResources() override {
        if(ready_){
            for(unsigned i=0;i<18&&!stateSnapshotQuiescent();++i){
                binding_.consumeRealtimeEdits();serviceControl();
            }
            desired_=binding_.acceptedSettings();desired_.soloMask=0;
        }
        binding_.setSpectrumEnabled(false);
        multiband::Binding::Snapshot meter;while(binding_.pollMeter(meter)){}
        multiband::SpectrumFrame spectrum;while(binding_.pollSpectrum(spectrum)){}
        ready_=sealed_=pending_=consumed_=hostDry_=false;
    }
    bool isReady() const noexcept {return ready_;}
    void sealForRealtime() noexcept override {sealed_=true;}
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    bool requiresContinuousBypassProcessing() const noexcept override {return true;}
    void onRealtimeBypass(bool requested,bool fully) noexcept override {
        hostDry_=requested&&fully;consumed_=false;
    }
    void consumeRealtimeEdits() noexcept override {
        if(ready_&&!consumed_){binding_.consumeRealtimeEdits();consumed_=true;}
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if(!ready_||pcm.getNumChannels()!=2||pcm.getNumSamples()<=0){consumed_=false;return;}
        consumeRealtimeEdits();
        binding_.processAudio(pcm.getWritePointer(0),pcm.getWritePointer(1),
                              static_cast<std::size_t>(pcm.getNumSamples()),hostDry_);
        consumed_=false;
    }
    // CONTROL-only coalescing: keep the latest validated intent when the
    // bounded queue is full, flush on timer/Show capture; do not bounce
    // controls back to an older ACK in the middle of a gesture.
    bool submit(Settings settings) noexcept {
        if(!ready_||settings.bypass)return false; // host owns global bypass
        multiband::Prepared validation;
        if(!multiband::Core::prepareSettings(settings,rate_,nextRevision_,validation))return false;
        serviceControl();
        if(settings==desired_)return true;
        desired_=settings;pending_=true;flush();return true;
    }
    void settleDetachedStateStep() override {
        if(ready_){serviceControl();binding_.consumeRealtimeEdits();serviceControl();}
        consumed_=false;
    }
    void serviceControl() const noexcept {
        if(!ready_)return;
        multiband::Binding::Ack ack;
        for(unsigned i=0;i<8&&binding_.pollAck(ack);++i){}
        flush();
        if(!pending_&&binding_.quiescent())desired_=binding_.acceptedSettings();
    }
    bool stateSnapshotQuiescent() const noexcept override {
        serviceControl();return ready_&&!pending_&&binding_.quiescent();
    }
    Settings requested() const noexcept {serviceControl();return desired_;}
    Settings accepted() const noexcept {serviceControl();return binding_.acceptedSettings();}
    std::uint64_t revision() const noexcept {serviceControl();return binding_.acceptedRevision();}
    bool pollMeter(multiband::Binding::Snapshot& m) noexcept {return binding_.pollMeter(m);}
    bool pollMeterWindow(multiband::Binding::Snapshot& m) noexcept {return binding_.pollMeterWindow(m);}
    bool pollSpectrum(multiband::SpectrumFrame& f) noexcept {return binding_.pollSpectrum(f);}
    void setAnalyzerVisible(bool v) noexcept {binding_.setSpectrumEnabled(v);}
    void resetHolds() noexcept {binding_.requestResetHolds();}
    void getStateInformation(juce::MemoryBlock& out) override {
        out.setSize(0);
        if(!stateSnapshotQuiescent())return;
        const auto data=multiband::StateCodec::encode(binding_.acceptedSettings());
        out.replaceAll(data.data(),data.size());
    }
    bool restoreUnpublishedState(const void* data,int bytes) {
        if(sealed_||bytes<0)return false;
        Settings s;
        if(!multiband::StateCodec::decode(data,static_cast<std::size_t>(bytes),rate_>0.?rate_:48000.,s))return false;
        if(ready_){
            if(!binding_.prepare(s,rate_,generation_+1))return false;
            ++generation_;nextRevision_=2;pending_=false;
        }
        desired_=s;return true;
    }
    void setStateInformation(const void* data,int size) override {(void)restoreUnpublishedState(data,size);}
private:
    void flush() const noexcept {
        if(pending_&&binding_.submit(desired_,generation_,nextRevision_)){++nextRevision_;pending_=false;}
    }
    mutable multiband::Binding binding_{};
    mutable Settings desired_{};
    mutable std::uint64_t nextRevision_=2;
    std::uint64_t generation_=0;
    double rate_=0.;
    mutable bool pending_=false;
    bool ready_=false,sealed_=false,hostDry_=false,consumed_=false;
};
}
#include "multiband/MultibandV41Editor.h"
