// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../tools/rappson/NativeSmartCore.h"
#include "../../tools/rappson/OpticalEditor.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace armix::builtin_fx {
class RappSonNativeEditor;
class RappSonProcessor final:public juce::AudioProcessor,public armix::mixer::RealtimeNativeFxControl {
public:
    static constexpr const char* catalogIdentity="armix.builtin.rappson.v1";
    RappSonProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
        storage_(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("ArSonMix").getChildFile("RappSon")){}
    const juce::String getName()const override{return "RappSon Smart";}
    bool acceptsMidi()const override{return false;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return .20;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const juce::String getProgramName(int i)override{return i==0?"Default":"";}
    void changeProgramName(int,const juce::String&)override{}
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
    bool isBusesLayoutSupported(const BusesLayout& b)const override{
        const auto in=b.getMainInputChannelSet();
        return in==b.getMainOutputChannelSet()&&(in==juce::AudioChannelSet::stereo()||in==juce::AudioChannelSet::mono());
    }
    void prepareToPlay(double rate,int frames)override {
        if(sealed_)return; // published lease latency is immutable
        maxFrames_=frames;
        if(frames<16||frames>8192||!core_.prepare(rate))return;
        setRateAndBufferSizeDetails(rate,frames);setLatencySamples(core_.latency());
    }
    void releaseResources()override{core_.release();}
    bool isReady()const noexcept{return core_.ready();}
    void consumeRealtimeEdits()noexcept override{core_.consume();}
    bool requiresContinuousBypassProcessing()const noexcept override{return true;}
    void onRealtimeBypass(bool requested,bool fully)noexcept override{hostBypassed_=requested||fully;}
    void sealForRealtime()noexcept override{sealed_=true;}
    bool supportsLiveStateSnapshot()const noexcept override{return true;}
    bool stateSnapshotQuiescent()const noexcept override{return isReady()&&(!sealed_||core_.quiescent());}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi)override{
        juce::ScopedNoDenormals noDenormals;
        midi.clear();const int n=pcm.getNumSamples(),ch=pcm.getNumChannels();
        if(!isReady()||n<=0||n>maxFrames_||(ch!=1&&ch!=2))return;
        core_.render(pcm.getWritePointer(0),ch==2?pcm.getWritePointer(1):nullptr,n,hostBypassed_);
    }
    bool captureSessionIntentState(juce::MemoryBlock& out)override{
        if(!isReady())return false;
        const auto text=core_.port.encode();out.replaceAll(text.data(),text.size());return true;
    }
    void getStateInformation(juce::MemoryBlock& out)override{
        out.setSize(0);if(!stateSnapshotQuiescent())return;
        const auto text=core_.port.encode();out.replaceAll(text.data(),text.size());
    }
    bool restoreUnpublishedState(const void* data,int bytes){
        if(sealed_||!data||bytes<=0||bytes>16384)return false;
        if(!core_.port.decode({static_cast<const char*>(data),std::size_t(bytes)}))return false;
        if(isReady())core_.consume();return true;
    }
    void setStateInformation(const void* data,int bytes)override{(void)restoreUnpublishedState(data,bytes);}
    std::uint64_t musicSourceChannel()const noexcept{return core_.musicSourceChannel();}
    void setMusicSourceChannel(std::uint64_t source){core_.port.setSource(source);}
    bool freshMusicGuide(std::uint64_t source)const noexcept{return core_.freshGuide(source);}
    void observeMusicEstimate(std::uint64_t source,armix::harmony::MusicKeyEstimate key,
                              armix::harmony::MusicChordEstimate chord,
                              armix::harmony::MusicKeyEstimate scaleEvidence={})noexcept{core_.observeEstimate(source,key,chord,scaleEvidence);}
    rappson::NativeSmartCore& core()noexcept{return core_;}
    rappson::PresetFiles& storage()noexcept{return storage_;}
private:
    rappson::NativeSmartCore core_;
    rappson::PresetFiles storage_;
    int maxFrames_=0;bool sealed_=false,hostBypassed_=false;
};
class RappSonNativeEditor final:public juce::AudioProcessorEditor {
public:
    explicit RappSonNativeEditor(RappSonProcessor& p):AudioProcessorEditor(p),
        panel_(p.core().port,&p.storage(),&p.core().meters,&p.core().profile,[](unsigned){},true,true) {
        addAndMakeVisible(panel_);setSize(860,430);
        panel_.bindNativeGuideReadback([&p]{return p.core().guideReadback();},[&p]{return p.core().port.source();});
    }
    void resized()override{panel_.setBounds(getLocalBounds());}
    using MusicSource=rappson::Editor::MusicSource;
    void bindMusicSources(std::function<std::vector<MusicSource>()> list,std::function<bool(const MusicSource&)> select){
        panel_.bindNativeMusicSources(std::move(list),std::move(select));
    }
    void bindHostPower(std::function<bool(bool)> write,std::function<int()> read){panel_.bindNativePower(std::move(write),std::move(read));}
private:rappson::Editor panel_;
};
inline juce::AudioProcessorEditor* RappSonProcessor::createEditor(){return new RappSonNativeEditor(*this);}
}
