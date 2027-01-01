// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "bender/NativeCore.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
namespace armix::builtin_fx {
class BenderProcessor final:public juce::AudioProcessor,public armix::mixer::RealtimeNativeFxControl {
    arsonmix::bender::NativeCore core_;
    bool sealed_=false;
public:
    static constexpr const char* catalogIdentity="armix.builtin.bender.v1";
    BenderProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
    const juce::String getName()const override{return "ArSon Bender FLUX";}
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return .15;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const juce::String getProgramName(int i)override{return i==0?"Current":"";}
    void changeProgramName(int,const juce::String&)override{}
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
    bool isBusesLayoutSupported(const BusesLayout& b)const override{const auto in=b.getMainInputChannelSet();return in==b.getMainOutputChannelSet()&&(in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo());}
    void prepareToPlay(double rate,int frames)override{if(sealed_)return;if(core_.prepare(rate,frames)){setRateAndBufferSizeDetails(rate,frames);setLatencySamples(core_.latency());}else{core_.release();setLatencySamples(0);}}
    void releaseResources()override{core_.release();sealed_=false;}
    bool isReady()const noexcept{return core_.ready();}
    void consumeRealtimeEdits()noexcept override{core_.consume();}
    bool requiresContinuousBypassProcessing()const noexcept override{return true;}
    void sealForRealtime()noexcept override{sealed_=true;}
    bool supportsLiveStateSnapshot()const noexcept override{return true;}
    bool stateSnapshotQuiescent()const noexcept override{return core_.quiescent();}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi)override{juce::ScopedNoDenormals noDenormals;midi.clear();const int n=pcm.getNumSamples(),ch=pcm.getNumChannels();if(n==0)return;if(!isReady()||(ch!=1&&ch!=2)||!core_.render(pcm.getWritePointer(0),ch==2?pcm.getWritePointer(1):nullptr,n))pcm.clear();}
    bool captureSessionIntentState(juce::MemoryBlock& out)override{
        if(!isReady())return false;
        const auto s=core_.port.encode();out.replaceAll(s.data(),s.size());return true;
    }
    void getStateInformation(juce::MemoryBlock& out)override{out.setSize(0);if(!stateSnapshotQuiescent())return;const auto s=core_.port.encode();out.replaceAll(s.data(),s.size());}
    bool restoreUnpublishedState(const void* data,int bytes){if(sealed_||bytes<=0||!core_.port.decode(data,std::size_t(bytes)))return false;if(isReady())core_.consume();return !isReady()||core_.quiescent();}
    void setStateInformation(const void* data,int bytes)override{(void)restoreUnpublishedState(data,bytes);}
    arsonmix::bender::NativeCore& core()noexcept{return core_;}
};
} // namespace armix::builtin_fx
#include "bender/Editor.h"
