// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "dynamic_eq/DynamicEqEditor.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
namespace armix::builtin_fx {
class DynamicEqProcessor final : public juce::AudioProcessor,
    public armix::mixer::RealtimeNativeFxControl, private juce::Timer {
public:
    static constexpr const char* catalogIdentity="armix.builtin.dynamic-eq.v1";
    DynamicEqProcessor():AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
    ~DynamicEqProcessor() override {stopTimer();}
    const juce::String getName() const override {return "Dynamic EQ";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Default";}
    void changeProgramName(int,const juce::String&) override {}
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        return b.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
            b.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate,int frames) override {
        if(sealed_)return;
        const auto saved=session_.desired();
        ready_=frames>=16&&dynamic_eq::Core::validRate(rate)&&session_.prepare(rate);
        if(ready_)ready_=session_.restoreUnpublished(saved);
        setLatencySamples(0);
    }
    void releaseResources() override {ready_=false;}
    bool isReady() const noexcept {return ready_;}
    void sealForRealtime() noexcept override {sealed_=true;}
    void consumeRealtimeEdits() noexcept override {if(ready_)session_.consume();}
    bool requiresContinuousBypassProcessing() const noexcept override {return true;}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals guard;midi.clear();
        if(!ready_||pcm.getNumChannels()!=2||pcm.getNumSamples()<=0)return;
        session_.processStereo(pcm.getWritePointer(0),pcm.getWritePointer(1),
            static_cast<std::size_t>(pcm.getNumSamples()));
    }
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    bool stateSnapshotQuiescent() const noexcept override {return ready_&&session_.quiescent();}
    bool captureSessionIntentState(juce::MemoryBlock& out) override {
        if(!ready_)return false;
        // desired() is the validated CONTROL program; flush/apply progress
        // may trail a drag but durable project intent does not depend on it.
        const auto bytes=dynamic_eq::StateCodec::encode(session_.desired());
        dynamic_eq::ProgramState verified;
        if(!dynamic_eq::StateCodec::decode(bytes.data(),bytes.size(),session_.rate(),verified))return false;
        out.replaceAll(bytes.data(),bytes.size());return true;
    }
    void getStateInformation(juce::MemoryBlock& out) override {
        out.reset();if(!stateSnapshotQuiescent())return;
        const auto bytes=dynamic_eq::StateCodec::encode(session_.desired());
        out.replaceAll(bytes.data(),bytes.size());
    }
    bool restoreUnpublishedState(const void* data,int size) {
        if(sealed_||!ready_||size<=0)return false;
        dynamic_eq::ProgramState p;
        return dynamic_eq::StateCodec::decode(data,static_cast<std::size_t>(size),session_.rate(),p)&&
            session_.restoreUnpublished(p);
    }
    void setStateInformation(const void* data,int size) override {(void)restoreUnpublishedState(data,size);}
    dynamic_eq::Session& session() noexcept {return session_;}
    // Serialized message thread; no idle timer after outstanding edits drain.
    void settleDetachedStateStep() override {
        session_.flush();consumeRealtimeEdits();session_.flush();
    }
    void finishEditorEdits() {
        session_.flush();if(session_.hasUnqueued())startTimerHz(30);else stopTimer();
    }
private:
    void timerCallback() override {finishEditorEdits();}
    dynamic_eq::Session session_{};
    bool ready_=false,sealed_=false;
};
class DynamicEqNativeEditor final : public juce::AudioProcessorEditor {
public:
    explicit DynamicEqNativeEditor(DynamicEqProcessor& p):AudioProcessorEditor(p),panel_(p.session()){
        panel_.onClosed=[&p]{p.finishEditorEdits();};
        panel_.requestSize=[this](int w,int h){setSize(w,h);};
        addAndMakeVisible(panel_);setSize(960,560);
    }
    void resized() override {panel_.setBounds(getLocalBounds());}
    void bindHostPower(std::function<bool(bool)> set,std::function<int()> read){panel_.bindHostPower(std::move(set),std::move(read));}
private:
    dynamic_eq::Editor panel_;
};
inline juce::AudioProcessorEditor* DynamicEqProcessor::createEditor(){return new DynamicEqNativeEditor(*this);}
}
