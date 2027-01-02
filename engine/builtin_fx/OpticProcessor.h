// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "optic/OpticNativeCore.h"
#include "optic/OpticLiquidLight.h"
#include "../core/RealtimeNativeFxControl.h"
#include "../core/PreparedMixerBlock.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace armix::builtin_fx {
class OpticProcessor final:public juce::AudioProcessor,public armix::mixer::RealtimeNativeFxControl {
public:
 static constexpr const char* catalogIdentity="armix.builtin.optic.v1";
 OpticProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
 const juce::String getName()const override{return "Voice Changer";}
 bool acceptsMidi()const override{return false;}
 bool producesMidi()const override{return false;}
 bool isMidiEffect()const override{return false;}
 double getTailLengthSeconds()const override{return 1.2;}
 int getNumPrograms()override{return 1;}
 int getCurrentProgram()override{return 0;}
 void setCurrentProgram(int)override{}
 const juce::String getProgramName(int i)override{return i==0?"Current":"";}
 void changeProgramName(int,const juce::String&)override{}
 bool hasEditor()const override{return true;}
 juce::AudioProcessorEditor* createEditor()override;
 bool isBusesLayoutSupported(const BusesLayout& b)const override{
  const auto in=b.getMainInputChannelSet();return in==b.getMainOutputChannelSet()&&(in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo());
 }
 void prepareToPlay(double rate,int frames)override{
  if(sealed_)return;
  if(core_.prepare(rate,frames)){visual_.prepare(rate);setRateAndBufferSizeDetails(rate,frames);setLatencySamples(core_.latency());}
  else{core_.release();visual_.invalidate();setLatencySamples(0);}
 }
 void releaseResources()override{core_.release();sealed_=false;visual_.invalidate();peaks_.store(0);}
 bool isReady()const noexcept{return core_.ready();}
 void consumeRealtimeEdits()noexcept override{core_.consume();}
 bool requiresContinuousBypassProcessing()const noexcept override{return true;}
 void sealForRealtime()noexcept override{sealed_=true;}
 bool supportsLiveStateSnapshot()const noexcept override{return true;}
 bool stateSnapshotQuiescent()const noexcept override{return isReady()&&core_.quiescent();}
 void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi)override{
  juce::ScopedNoDenormals noDenormals;midi.clear();
  const int n=pcm.getNumSamples(),ch=pcm.getNumChannels();
  if(n<=0)return;
  const auto token=visual_.token();
  const bool meter=(token&1u)&&(ch==1||ch==2)&&n<=8192;
  auto peak=[&]{float v=0;for(int c=0;c<ch;++c)v=std::max(v,pcm.getMagnitude(c,0,n));return std::isfinite(v)?v:0.f;};
  const float input=meter?peak():0.f;
  if(meter)visual_.begin(token,pcm.getReadPointer(0),ch==2?pcm.getReadPointer(1):nullptr,n);
  if(!isReady()||(ch!=1&&ch!=2)||!core_.render(pcm.getWritePointer(0),ch==2?pcm.getWritePointer(1):nullptr,n))pcm.clear();
  if(meter){visual_.end(token,pcm.getReadPointer(0),ch==2?pcm.getReadPointer(1):nullptr,n);peaks_.store((std::uint64_t(arsonmix::optic::bits(input))<<32)|arsonmix::optic::bits(peak()),std::memory_order_relaxed);serial_.store(serial_.load(std::memory_order_relaxed)+1,std::memory_order_release);}
 }
 bool captureSessionIntentState(juce::MemoryBlock& out)override{
  if(!isReady())return false;
  const auto state=core_.port.encode();out.replaceAll(state.data(),state.size());return true;
 }
 void getStateInformation(juce::MemoryBlock& out)override{
  out.setSize(0);if(!stateSnapshotQuiescent())return;
  const auto state=core_.port.encode();out.replaceAll(state.data(),state.size());
 }
 bool restoreUnpublishedState(const void* data,int bytes){
  if(sealed_||bytes<=0||!core_.port.decode(data,std::size_t(bytes)))return false;
  if(isReady())core_.consume();return !isReady()||core_.quiescent();
 }
 void setStateInformation(const void* data,int bytes)override{(void)restoreUnpublishedState(data,bytes);}
 arsonmix::optic::NativePort& port()noexcept{return core_.port;}
 struct Meter {float input,output;std::uint64_t serial;};
 void setMetering(bool b)noexcept{visual_.enable(b);}
 bool readVisualFrame(arsonmix::optic::visual::Frame& f)const noexcept{return visual_.read(f);}
 std::uint64_t visualToken()const noexcept{return visual_.token();}
 Meter meters()const noexcept{const auto s=serial_.load(std::memory_order_acquire);const auto v=peaks_.load(std::memory_order_relaxed);return {arsonmix::optic::value(std::uint32_t(v>>32)),arsonmix::optic::value(std::uint32_t(v)),s};}
private:
 arsonmix::optic::visual::Capture visual_;
 std::atomic<std::uint64_t> peaks_{0},serial_{0};
 arsonmix::optic::NativeCore core_;
 bool sealed_=false;
};
}
#include "optic/OpticV22Editor.h"
