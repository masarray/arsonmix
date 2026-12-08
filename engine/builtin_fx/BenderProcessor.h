// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "bender/NativeCore.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
namespace armix::builtin_fx {
class BenderProcessor final:public juce::AudioProcessor,public armix::mixer::RealtimeNativeFxControl {
    arsonmix::bender::NativeCore core_;
    bool sealed_=false;
    // A rejected serialized state is retained verbatim, never replaced with a
    // factory sound. This owner is a zero-latency dry slot, not a running FLUX.
    std::optional<juce::MemoryBlock> unavailableState_;
public:
    static constexpr const char* catalogIdentity="armix.builtin.bender.v1";
    BenderProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
    explicit BenderProcessor(const juce::MemoryBlock& unavailableState)
        :BenderProcessor(){unavailableState_.emplace(unavailableState);}
    bool unavailableState()const noexcept{return unavailableState_.has_value();}
    const juce::String getName()const override{return unavailableState()?"FLUX [Dry: state unavailable]":"ArSon Bender FLUX";}
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return unavailableState()?0.:.15;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const juce::String getProgramName(int i)override{return i==0?"Current":"";}
    void changeProgramName(int,const juce::String&)override{}
    bool hasEditor()const override{return !unavailableState();}
    juce::AudioProcessorEditor* createEditor()override;
    bool isBusesLayoutSupported(const BusesLayout& b)const override{const auto in=b.getMainInputChannelSet();return in==b.getMainOutputChannelSet()&&(in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo());}
    void prepareToPlay(double rate,int frames)override{if(sealed_||unavailableState())return;if(core_.prepare(rate,frames)){setRateAndBufferSizeDetails(rate,frames);setLatencySamples(core_.latency());}else{core_.release();setLatencySamples(0);}}
    void releaseResources()override{core_.release();sealed_=false;}
    bool isReady()const noexcept{return core_.ready();}
    void consumeRealtimeEdits()noexcept override{core_.consume();}
    bool requiresContinuousBypassProcessing()const noexcept override{return !unavailableState();}
    void sealForRealtime()noexcept override{sealed_=true;}
    bool supportsLiveStateSnapshot()const noexcept override{return true;}
    bool supportsExactIdle()const noexcept override{return unavailableState();}
    bool tryExactIdle(const float*,const float*,int)noexcept override{return unavailableState();}
    bool stateSnapshotQuiescent()const noexcept override{return unavailableState()||core_.quiescent();}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi)override{juce::ScopedNoDenormals noDenormals;midi.clear();if(unavailableState())return;const int n=pcm.getNumSamples(),ch=pcm.getNumChannels();if(n==0)return;if(!isReady()||(ch!=1&&ch!=2)||!core_.render(pcm.getWritePointer(0),ch==2?pcm.getWritePointer(1):nullptr,n))pcm.clear();}
    void getStateInformation(juce::MemoryBlock& out)override{if(unavailableState()){out=*unavailableState_;return;}out.setSize(0);if(!stateSnapshotQuiescent())return;const auto s=core_.port.encode();out.replaceAll(s.data(),s.size());}
    bool restoreUnpublishedState(const void* data,int bytes){if(sealed_||unavailableState()||bytes<=0||!core_.port.decode(data,std::size_t(bytes)))return false;if(isReady())core_.consume();return !isReady()||core_.quiescent();}
    void setStateInformation(const void* data,int bytes)override{(void)restoreUnpublishedState(data,bytes);}
    arsonmix::bender::NativeCore& core()noexcept{return core_;}
};
} // namespace armix::builtin_fx
#include "bender/Editor.h"
