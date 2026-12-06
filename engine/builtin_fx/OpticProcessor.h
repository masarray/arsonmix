// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "optic/OpticNativeCore.h"
#include "../core/RealtimeNativeFxControl.h"
#include "../core/PreparedMixerBlock.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace armix::builtin_fx {
class OpticProcessor final:public juce::AudioProcessor,public armix::mixer::RealtimeNativeFxControl {
public:
 static constexpr const char* catalogIdentity="armix.builtin.optic.v1";
 OpticProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)){}
 const juce::String getName()const override{return "OPTIC Voice Changer";}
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
  if(core_.prepare(rate,frames)){setRateAndBufferSizeDetails(rate,frames);setLatencySamples(core_.latency());}
  else{core_.release();setLatencySamples(0);}
 }
 void releaseResources()override{core_.release();sealed_=false;}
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
  if(!isReady()||(ch!=1&&ch!=2)||!core_.render(pcm.getWritePointer(0),ch==2?pcm.getWritePointer(1):nullptr,n))pcm.clear();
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
private:
 arsonmix::optic::NativeCore core_;
 bool sealed_=false;
};
// Private FIELD control surface. Uses the existing owned host window rather
// than pretending an unqualified Figma export is the production editor.
// No second audio owner, fake waveform, external dependencies, or custom bypass.
class OpticFieldEditor final:public juce::AudioProcessorEditor,private juce::Timer {
 using Settings=arsonmix::optic::Settings;
 OpticProcessor& p_;
 juce::ComboBox preset_;
 std::array<juce::ComboBox,3> choice_;
 std::array<juce::Slider,3> amount_;
 std::array<juce::ToggleButton,3> enabled_;
 std::array<juce::Slider,3> trim_;
 std::array<juce::Label,3> trimLabels_;
 juce::Label status_;
 std::uint64_t seen_=0;
 void update(const Settings& s){
  (void)p_.port().submit(s);refresh();
 }
 void refresh(){
  using namespace arsonmix::optic;
  const auto s=p_.port().requested();seen_=p_.port().revision();
  int factory=0;for(std::size_t i=0;i<presets.size();++i)if(encodeWords(s)==encodeWords(fieldPreset(i))){factory=int(i)+1;break;}
  preset_.setSelectedId(factory,juce::dontSendNotification);
  if(factory==0)preset_.setText("Custom",juce::dontSendNotification);
  const unsigned selected[]={unsigned(s.character),unsigned(s.effect),unsigned(s.space)};
  const float a[]={s.characterAmount,s.effectAmount,s.spaceAmount};
  const bool on[]={s.characterOn,s.effectOn,s.spaceOn};
  for(unsigned i=0;i<3;++i){choice_[i].setSelectedId(int(selected[i])+1,juce::dontSendNotification);amount_[i].setValue(100*a[i],juce::dontSendNotification);enabled_[i].setToggleState(on[i],juce::dontSendNotification);}
  trim_[0].setValue(100*s.voicing,juce::dontSendNotification);trim_[0].setEnabled(s.character==Character::banana||s.character==Character::demon);
  trim_[1].setValue(100*s.mix,juce::dontSendNotification);trim_[2].setValue(s.outputDb,juce::dontSendNotification);
 }
 void timerCallback()override{
  if(seen_!=p_.port().revision())refresh();
  const juce::String text=p_.stateSnapshotQuiescent()?"APPLIED   |   32 ms PDC":"PENDING AUDIO ACK";
  if(status_.getText()!=text)status_.setText(text,juce::dontSendNotification);
 }
 static void style(juce::Slider& s){
  s.setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(0xff6bb5bd));
  s.setColour(juce::Slider::rotarySliderOutlineColourId,juce::Colour(0xff303c44));
  s.setColour(juce::Slider::thumbColourId,juce::Colour(0xffc6d4d6));
  s.setColour(juce::Slider::textBoxTextColourId,juce::Colour(0xffd9e7e9));
  s.setColour(juce::Slider::textBoxBackgroundColourId,juce::Colour(0xff161e24));
  s.setColour(juce::Slider::textBoxOutlineColourId,juce::Colour(0xff39474f));
 }
public:
 explicit OpticFieldEditor(OpticProcessor& p):AudioProcessorEditor(p),p_(p){
  using namespace arsonmix::optic;
  addAndMakeVisible(preset_);preset_.setTextWhenNothingSelected("Custom");
  for(std::size_t i=0;i<presets.size();++i)preset_.addItem(presets[i].name,int(i)+1);
  preset_.onChange=[this]{const int i=preset_.getSelectedId();if(i>0){p_.port().recall(std::size_t(i-1));refresh();}};
  for(std::size_t i=0;i<characters.size();++i)choice_[0].addItem(characters[i].name,int(i)+1);
  const char* effects[]={"Clean","Elastic","Grit","Ring","Mechanical","Radio","Megaphone","Underwater","Glitch","Whisper"};
  const char* spaces[]={"Dry","Studio","Room","Cavern","Station"};
  for(int i=0;i<10;++i)choice_[1].addItem(effects[i],i+1);
  for(int i=0;i<5;++i)choice_[2].addItem(spaces[i],i+1);
  const char* modules[]={"CHARACTER","EFFECT","SPACE"};
  for(unsigned i=0;i<3;++i){
   addAndMakeVisible(choice_[i]);addAndMakeVisible(amount_[i]);addAndMakeVisible(enabled_[i]);
   enabled_[i].setButtonText(modules[i]);
   amount_[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);amount_[i].setTextBoxStyle(juce::Slider::TextBoxBelow,false,68,21);
   amount_[i].setRange(0.,100.,.1);amount_[i].setTextValueSuffix("%");style(amount_[i]);
   choice_[i].onChange=[this,i]{const int v=choice_[i].getSelectedId()-1;if(v<0)return;auto s=p_.port().requested();
    if(i==0){s.character=Character(v);s.voicing=(s.character==Character::banana||s.character==Character::demon)?1.f:0.f;}
    else if(i==1)s.effect=Effect(v);else s.space=Space(v);update(s);};
   amount_[i].onValueChange=[this,i]{auto s=p_.port().requested();const float v=float(amount_[i].getValue()*.01);
    if(i==0)s.characterAmount=v;else if(i==1)s.effectAmount=v;else s.spaceAmount=v;update(s);};
   enabled_[i].onClick=[this,i]{auto s=p_.port().requested();const bool v=enabled_[i].getToggleState();
    if(i==0)s.characterOn=v;else if(i==1)s.effectOn=v;else s.spaceOn=v;update(s);};
  }
  const char* labels[]={"Character tone","Mix","Output"};
  for(unsigned i=0;i<3;++i){
   addAndMakeVisible(trimLabels_[i]);trimLabels_[i].setText(labels[i],juce::dontSendNotification);
   trimLabels_[i].setColour(juce::Label::textColourId,juce::Colour(0xffb2c1c8));
   addAndMakeVisible(trim_[i]);trim_[i].setSliderStyle(juce::Slider::LinearHorizontal);trim_[i].setTextBoxStyle(juce::Slider::TextBoxRight,false,66,22);
   trim_[i].setRange(i==2?-24.:0.,i==2?6.:100.,.1);trim_[i].setTextValueSuffix(i==2?" dB":"%");style(trim_[i]);
   trim_[i].onValueChange=[this,i]{auto s=p_.port().requested();const float v=float(trim_[i].getValue());
    if(i==0)s.voicing=v*.01f;else if(i==1)s.mix=v*.01f;else s.outputDb=v;update(s);};
  }
  addAndMakeVisible(status_);status_.setColour(juce::Label::textColourId,juce::Colour(0xff90aeb7));status_.setJustificationType(juce::Justification::centredRight);
  setSize(684,354);refresh();timerCallback();startTimerHz(15);
 }
 ~OpticFieldEditor()override{stopTimer();}
 void paint(juce::Graphics& g)override{
  g.setGradientFill(juce::ColourGradient(juce::Colour(0xff38444c),0,0,juce::Colour(0xff171d22),0,float(getHeight()),false));g.fillAll();
  g.setColour(juce::Colour(0xff11191e));g.fillRoundedRectangle(12.f,53.f,float(getWidth()-24),40.f,5.f);
  g.setColour(juce::Colour(0xffdeeaed));g.setFont(juce::FontOptions(20.f,juce::Font::bold));g.drawText("OPTIC",18,10,145,30,juce::Justification::centredLeft);
  g.setColour(juce::Colour(0xffaebfc7));g.setFont(juce::FontOptions(11.f));g.drawText("VOICE CHANGER / FIELD",18,34,185,17,juce::Justification::centredLeft);
  g.drawText("Wet character synthesis",24,58,220,29,juce::Justification::centredLeft);
  g.setColour(juce::Colour(0xff131b20));g.fillRoundedRectangle(12.f,100.f,float(getWidth()-24),182.f,6.f);
  g.setColour(juce::Colour(0xff56646b));g.drawRoundedRectangle(12.f,100.f,float(getWidth()-24),182.f,6.f,1.f);
 }
 void resized()override{
  preset_.setBounds(220,15,getWidth()-238,30);status_.setBounds(260,56,getWidth()-284,34);
  const int w=(getWidth()-36)/3;
  for(int i=0;i<3;++i){const int x=18+i*w;enabled_[i].setBounds(x+8,104,w-16,24);amount_[i].setBounds(x+22,128,w-44,116);choice_[i].setBounds(x+8,248,w-16,26);}
  for(int i=0;i<3;++i){const int x=18+i*w;trimLabels_[i].setBounds(x+8,288,w-16,20);trim_[i].setBounds(x+8,309,w-16,27);}
 }
};
inline juce::AudioProcessorEditor* OpticProcessor::createEditor(){return new OpticFieldEditor(*this);}
}
