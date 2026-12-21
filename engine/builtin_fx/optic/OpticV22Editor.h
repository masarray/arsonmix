// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "OpticV22Art.h"
#include "OpticLiquidLightRenderer.h"
#include "OpticV22ModulePopup.h"
#include "../../../src/ArSonWindowChrome.h"
#include "../../../src/ArSonFloatingCloseButton.h"
#include "../../../src/FxCaptionPowerControl.h"
#include <functional>
#include <optional>
#include <cstdlib>

namespace armix::builtin_fx {
namespace optic_v22 {
class PresetBox final : public juce::ComboBox {
public:
 std::function<void()> open;
 void showPopup() override { if(open)open();else juce::ComboBox::showPopup(); }
};
class Dial final : public juce::Slider {
public:
 std::function<void()> edit;
 void mouseDoubleClick(const juce::MouseEvent& e) override {if(edit)edit();else juce::Slider::mouseDoubleClick(e);}
};
class Layer final:public juce::Component {
public:
 std::function<void(juce::Graphics&)> draw;
 void paint(juce::Graphics& g)override{if(draw)draw(g);}
};
}
class OpticV22Editor final:public juce::AudioProcessorEditor,private juce::Timer {
 using Settings=arsonmix::optic::Settings;
 using Button=juce::TextButton;
 using Dial=optic_v22::Dial;
 using R=juce::Rectangle<int>;
 using String=juce::String;
 using Layer=optic_v22::Layer;
 OpticProcessor& p_;
 optic_v22::Look look_;
 optic_v22::PresetBox preset_;
 std::array<optic_v22::PresetBox,3> choice_;
 optic_v22::ModulePopup modulePopup_;
 optic_v22::PopupDismiss popupDismiss_;
 std::array<Dial,3> amount_;
 std::array<juce::ToggleButton,3> enabled_;
 Dial mix_,output_,tone_;
 std::array<Button,8> arrows_;
 std::array<Button,6> quick_;
 Button ab_,undo_,surprise_,advanced_,performance_;
 armix::ui::FxCaptionPowerControl power_{"FX power"};
 armix::ui::FloatingCloseButton close_{"Close Voice Changer"};
 juce::ComponentDragger dragger_;
 Layer libraryScrim_,library_,advancedPanel_,surprisePanel_,performancePanel_;
 juce::TextEditor search_,entry_;
 std::array<Button,7> categories_;
 std::array<Button,18> rows_,stars_;
 std::array<bool,18> favorites_{};
 Button libClose_,apply_,cancel_,advBack_,perfBack_,holdMode_,clear_,try_,keep_,discard_;
 std::array<Button,3> locks_,resets_;
 std::array<Button,8> pads_;
 std::array<Dial,3> advAmount_;
 std::array<Settings,32> history_{};
 int count_=0,category_=0,selected_=-1,heldPad_=-1;
 Settings alternate_{},gestureStart_{};
 bool bActive_=false,gesturing_=false,hold_=false;
 std::optional<Settings> preview_,randomBase_,held_;
 std::array<bool,3> locked_{true,false,false};
 std::uint32_t rng_=0x91e10da5u;
 std::uint64_t seen_=0,meterSeen_=0;
 double meterTime_=0,visualTime_=0,visualTick_=0;
 arsonmix::optic::visual::Motion liquid_;
 arsonmix::optic::visual::Frame visualFrame_;
 std::uint64_t visualEpoch_=0;
 float in_=0,out_=0;
 bool meterLive_=false,ack_=false,hostVisible_=false,meterActive_=false;
 Dial* editing_=nullptr;
 std::function<bool(bool)> setPower_;
 std::function<int()> readPower_;
 int powerState_=-1;
 static constexpr std::array<const char*,10> effects_{"Clean","Elastic","Grit","Ring","Mechanical","Radio","Megaphone","Underwater","Glitch","Whisper"};
 static constexpr std::array<const char*,5> spaces_{"Dry","Studio","Room","Cavern","Station"};
 static constexpr std::array<const char*,7> cats_{"All","Favorites","Cartoon","Human","Creature","Machine","World"};
 static constexpr std::array<const char*,3> modules_{"CHARACTER","EFFECT","SPACE"};
 static constexpr std::array<int,6> quickIds_{6,12,9,11,0,13};
 static constexpr std::array<int,8> padIds_{0,2,1,9,11,8,15,17};
 Settings current()const{return p_.port().requested();}
 static bool same(const Settings& a,const Settings& b){return arsonmix::optic::encodeWords(a)==arsonmix::optic::encodeWords(b);}
 static int factory(const Settings& s){using namespace arsonmix::optic;for(size_t i=0;i<presets.size();++i)if(same(s,fieldPreset(i)))return int(i);return -1;}
 static bool voiced(const Settings& s){using C=arsonmix::optic::Character;return s.character==C::banana||s.character==C::demon;}
 void remember(const Settings& s){if(count_==int(history_.size())){for(size_t i=1;i<history_.size();++i)history_[i-1]=history_[i];--count_;}history_[size_t(count_++)]=s;}
 void apply(const Settings& s,bool record=true){auto old=current();if(same(old,s))return;if(p_.port().submit(s)){if(record&&!gesturing_)remember(old);refresh();}}
 void recall(int i,bool record=true){using namespace arsonmix::optic;if(i>=0&&i<int(presets.size()))apply(fieldPreset(size_t(i)),record);}
 void refresh(){
  auto s=current();seen_=p_.port().revision();const int f=factory(s);
  preset_.setSelectedId(f+1,juce::dontSendNotification);if(f<0)preset_.setText("Custom",juce::dontSendNotification);
  const unsigned v[]{unsigned(s.character),unsigned(s.effect),unsigned(s.space)};
  const float a[]{s.characterAmount,s.effectAmount,s.spaceAmount};const bool on[]{s.characterOn,s.effectOn,s.spaceOn};
  for(int i=0;i<3;++i){choice_[i].setSelectedId(int(v[i])+1,juce::dontSendNotification);
   amount_[i].setValue(a[i]*100,juce::dontSendNotification);amount_[i].getProperties().set("optic.enabled",on[i]);amount_[i].repaint();
   enabled_[i].setToggleState(on[i],juce::dontSendNotification);advAmount_[i].setValue(a[i]*100,juce::dontSendNotification);}
  tone_.setValue(100*s.voicing,juce::dontSendNotification);tone_.setEnabled(voiced(s));
  mix_.setValue(100*s.mix,juce::dontSendNotification);output_.setValue(s.outputDb,juce::dontSendNotification);
  undo_.setEnabled(count_>0);ab_.setButtonText(bActive_?"B / A":"A / B");
  for(int i=0;i<8;++i)pads_[i].setToggleState(f==padIds_[i],juce::dontSendNotification);
  repaint(26,74,848,113);repaint(42,480,816,18);repaint(523,533,218,26);
  if(advancedPanel_.isVisible())advancedPanel_.repaint();
  if(library_.isVisible())refreshLibrary();
 }
 void changeAmount(int i,double v){auto s=current();auto a=float(v*.01);if(i==0)s.characterAmount=a;else if(i==1)s.effectAmount=a;else s.spaceAmount=a;apply(s);}
 void changeChoice(int i,int v){using namespace arsonmix::optic;if(v<0)return;auto s=current();if(i==0){s.character=Character(v);s.voicing=voiced(s)?1.f:0.f;}else if(i==1)s.effect=Effect(v);else s.space=Space(v);apply(s);}
 void timerCallback()override{
  if(seen_!=p_.port().revision())refresh();
  const int ps=readPower_?readPower_():-1;
  if(ps!=powerState_){
   powerState_=ps;
   const auto gate=armix::ui::builtInFxBypass(ps>=0,ps==1,ps==2,false);
   power_.present(armix::ui::captionPowerFromReadback(ps>=0,gate),ps==0||ps==1);
   repaint();
  }
  const bool visible=isShowing();
  // The owning window also explicitly suspends us on hide. A minimised
  // native peer can become non-showing without changing this child's flag.
  if(hostVisible_&&visible!=meterActive_){meterActive_=visible;p_.setMetering(visible);startTimerHz(visible?30:4);}
  auto m=p_.meters();auto now=juce::Time::getMillisecondCounterHiRes();
  if(m.serial!=meterSeen_){meterSeen_=m.serial;meterTime_=now;}
  auto live=m.serial!=0&&now-meterTime_<250;
  auto ack=p_.stateSnapshotQuiescent();
  const float ni=live?m.input:0.f,no=live?m.output:0.f;
  if(live!=meterLive_||ni!=in_||no!=out_||ack!=ack_){meterLive_=live;in_=ni;out_=no;ack_=ack;repaint(26,74,848,113);}
  const auto epoch=p_.visualToken();
  const bool wasActive=liquid_.active();
  if(epoch!=visualEpoch_){visualEpoch_=epoch;visualFrame_={};visualTime_=0;liquid_.reset();}
  arsonmix::optic::visual::Frame next;
  if(p_.readVisualFrame(next)&&next.epoch==epoch&&next.serial!=visualFrame_.serial){visualFrame_=next;visualTime_=now;}
  const bool bypass=powerState_==1||powerState_==2;
  const bool fresh=visualFrame_.serial&&visualTime_>0&&now-visualTime_<250&&(epoch&1u);
  const float dt=visualTick_>0?float((now-visualTick_)*.001):1.f/60.f;
  visualTick_=now;
  if(bypass||!(epoch&1u)){liquid_.reset();visualTime_=0;}
  else liquid_.advance(fresh?&visualFrame_:nullptr,dt);
  if(wasActive||liquid_.active())repaint(250,78,490,108);
  const int hz=liquid_.active()&&!bypass?60:30;
  if(meterActive_&&getTimerInterval()!=1000/hz)startTimerHz(hz);
 }
 void button(juce::Component& parent,Button& b,const String& name,R bounds,std::function<void()> fn,bool bare=false){
  b.setButtonText(name);b.setBounds(bounds);b.getProperties().set("optic.static",bare);b.onClick=std::move(fn);parent.addAndMakeVisible(b);
 }
 void dial(juce::Component& parent,Dial& d,R bounds,int kind,double min,double max,double step,std::function<void()> fn,bool linear=false){
  d.setSliderStyle(linear?juce::Slider::LinearHorizontal:juce::Slider::RotaryHorizontalVerticalDrag);d.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
  d.setRange(min,max,step);d.setBounds(bounds);d.setMouseDragSensitivity(200);
  d.setVelocityModeParameters(.25,1,0.0,true,juce::ModifierKeys::shiftModifier);d.getProperties().set("optic.dial",kind);d.getProperties().set("optic.module",kind);
  d.onValueChange=std::move(fn);d.onDragStart=[this]{gestureStart_=current();gesturing_=true;};
  d.onDragEnd=[this]{gesturing_=false;if(!same(gestureStart_,current())){remember(gestureStart_);refresh();}};
  d.edit=[this,&d]{editing_=&d;entry_.setText(String(d.getValue(),1),false);auto r=getLocalArea(d.getParentComponent(),d.getBounds());entry_.setBounds(r.getCentreX()-48,r.getCentreY()-14,96,28);entry_.setVisible(true);entry_.toFront(true);entry_.grabKeyboardFocus();entry_.selectAll();};
  parent.addAndMakeVisible(d);
 }
 void finishEntry(bool accept){
  auto* d=editing_;editing_=nullptr;auto text=entry_.getText().trim().toStdString();entry_.setVisible(false);
  if(accept&&d){char* end=nullptr;double v=std::strtod(text.c_str(),&end);if(end!=text.c_str()&&*end=='\0'&&std::isfinite(v))d->setValue(v,juce::sendNotificationSync);}
 }
 void closeModule(){modulePopup_.setVisible(false);popupDismiss_.setVisible(false);}
 void openModule(int i){
  using namespace arsonmix::optic;
  closeLayers();juce::StringArray names,details;
  for(int j=0;j<choice_[i].getNumItems();++j){names.add(choice_[i].getItemText(j));
   if(i==0){const auto& v=characters[size_t(j)];details.add("Pitch "+String(v.pitch,1)+" st / Formant "+String(v.formant,2));}
   else if(i==1){static const char* d[]{"No added texture","Elastic texture","Grit / saturation","Ring modulation","Metallic texture","Band-limited radio","Megaphone","Underwater","Creative stutter","Breathy texture"};details.add(d[j]);}
   else{static const char* d[]{"No environment","Small / intimate","Room ambience","Large / dark","Metallic / wide"};details.add(d[j]);}}
  modulePopup_.setBounds(49+i*278,174,246,274);
  modulePopup_.open(i,std::move(names),std::move(details),choice_[i].getSelectedId()-1,[this,i](int index){closeModule();changeChoice(i,index);},[this]{closeModule();});
  popupDismiss_.setVisible(true);popupDismiss_.toFront(false);modulePopup_.setVisible(true);modulePopup_.toFront(false);modulePopup_.focusList();
 }
 void closeLayers(){closeModule();if(preview_){auto s=*preview_;preview_.reset();apply(s,false);}if(randomBase_){auto s=*randomBase_;randomBase_.reset();apply(s,false);}releasePad();library_.setVisible(false);libraryScrim_.setVisible(false);advancedPanel_.setVisible(false);surprisePanel_.setVisible(false);performancePanel_.setVisible(false);finishEntry(false);}
 void openLibrary(){closeLayers();preview_=current();selected_=factory(*preview_);category_=0;search_.setText("",false);libraryScrim_.setVisible(true);libraryScrim_.toFront(false);library_.setVisible(true);library_.toFront(false);refreshLibrary();}
 void refreshLibrary(){
  using namespace arsonmix::optic;
  int n=0;auto query=search_.getText().trim();
  for(int i=0;i<int(presets.size());++i){auto& p=presets[size_t(i)];bool visible=(category_==0||(category_==1?favorites_[i]:String(p.category)==cats_[category_]))&&(query.isEmpty()||String(p.name).containsIgnoreCase(query)||String(p.category).containsIgnoreCase(query));
   rows_[i].setVisible(visible);stars_[i].setVisible(visible);if(!visible)rows_[i].getProperties().set("optic.library.favoriteHover",false);if(visible){int x=17+(n/9)*251,y=132+(n%9)*34;rows_[i].setBounds(x,y,244,32);stars_[i].setBounds(x+212,y,32,32);++n;}
   rows_[i].setToggleState(i==selected_,juce::dontSendNotification);stars_[i].setToggleState(favorites_[i],juce::dontSendNotification);stars_[i].setButtonText(favorites_[i]?"Remove favorite":"Add favorite");}
  for(int i=0;i<7;++i)categories_[i].setToggleState(i==category_,juce::dontSendNotification);
  apply_.setEnabled(selected_>=0);library_.repaint();
 }
 void finishLibrary(bool keep){if(!preview_)return;auto old=*preview_;preview_.reset();library_.setVisible(false);libraryScrim_.setVisible(false);if(keep){if(!same(old,current()))remember(old);}else apply(old,false);refresh();}
 void nextSurprise(){
  if(!randomBase_)return;using namespace arsonmix::optic;
  rng_^=rng_<<13;rng_^=rng_>>17;rng_^=rng_<<5;auto s=fieldPreset(size_t(rng_%presets.size()));auto o=*randomBase_;
  if(locked_[0]){s.character=o.character;s.characterAmount=o.characterAmount;s.characterOn=o.characterOn;s.voicing=o.voicing;}
  if(locked_[1]){s.effect=o.effect;s.effectAmount=o.effectAmount;s.effectOn=o.effectOn;}
  if(locked_[2]){s.space=o.space;s.spaceAmount=o.spaceAmount;s.spaceOn=o.spaceOn;}
  s.mix=o.mix;s.outputDb=o.outputDb;apply(s,false);surprisePanel_.repaint();
 }
 void finishSurprise(bool keep){if(!randomBase_)return;auto old=*randomBase_;randomBase_.reset();surprisePanel_.setVisible(false);if(keep){if(!same(old,current()))remember(old);}else apply(old,false);refresh();}
 void releasePad(){heldPad_=-1;if(held_){auto s=*held_;held_.reset();apply(s,false);}}
 void openPanel(Layer& panel){const bool was=panel.isVisible();closeLayers();if(!was){panel.setVisible(true);panel.toFront(false);}}
 static String db(float v){return v>0.0001f?String(juce::roundToInt(juce::Decibels::gainToDecibels(v)))+" dB":"-inf dB";}
public:
 static bool assetsValid(){return optic_v22::Art::get().valid;}
 void bindHostPower(std::function<bool(bool)> set,std::function<int()> read){setPower_=std::move(set);readPower_=std::move(read);timerCallback();}
 explicit OpticV22Editor(OpticProcessor& p):AudioProcessorEditor(p),p_(p){
  using namespace arsonmix::optic;using namespace optic_v22;
  setLookAndFeel(&look_);setOpaque(true);setWantsKeyboardFocus(true);
  (void)Art::get();alternate_=current();
  preset_.setComponentID("optic.preset");preset_.setTextWhenNothingSelected("Custom");preset_.setBounds(281,22,246,34);addAndMakeVisible(preset_);
  for(size_t i=0;i<presets.size();++i)preset_.addItem(String(presets[i].category)+"  /  "+presets[i].name,int(i)+1);
  preset_.onChange=[this]{int i=preset_.getSelectedId()-1;if(i>=0)recall(i);};preset_.open=[this]{openLibrary();};
  auto arrow=[this](int n,int x,int y,int h,int d,std::function<void()> fn){button(*this,arrows_[n],d<0?"Previous":"Next",{x,y,30,h},std::move(fn),true);arrows_[n].getProperties().set("optic.arrow",d);};
  for(int d:{-1,1})arrow(d<0?0:1,d<0?248:530,22,34,d,[this,d]{closeLayers();int f=factory(current());recall(f<0?(d>0?0:17):(f+18+d)%18);});
  for(size_t i=0;i<characters.size();++i)choice_[0].addItem(characters[i].name,int(i)+1);
  for(size_t i=0;i<effects_.size();++i)choice_[1].addItem(effects_[i],int(i)+1);
  for(size_t i=0;i<spaces_.size();++i)choice_[2].addItem(spaces_[i],int(i)+1);
  for(int i=0;i<3;++i){int x=278*i;
   choice_[i].setComponentID("optic.module."+String(i)+".choice");choice_[i].setBounds(84+x,448,176,31);choice_[i].onChange=[this,i]{changeChoice(i,choice_[i].getSelectedId()-1);};choice_[i].open=[this,i]{openModule(i);};addAndMakeVisible(choice_[i]);
   for(int d:{-1,1})arrow(2+2*i+(d>0),x+(d<0?54:260),448,31,d,[this,i,d]{auto& c=choice_[i];int n=c.getNumItems();changeChoice(i,(c.getSelectedId()-1+n+d)%n);});
   dial(*this,amount_[i],{59+x,224,226,226},i,0,100,.1,[this,i]{changeAmount(i,amount_[i].getValue());});amount_[i].setComponentID("optic.module."+String(i)+".amount");amount_[i].setName(String(modules_[i])+" amount");
   enabled_[i].setBounds(248+x,201,21,21);enabled_[i].setName(String(modules_[i])+" enabled");enabled_[i].setComponentID("optic.module."+String(i)+".enable");enabled_[i].getProperties().set("optic.module",i);enabled_[i].setClickingTogglesState(true);enabled_[i].onClick=[this,i]{auto s=current();bool v=enabled_[i].getToggleState();if(i==0)s.characterOn=v;else if(i==1)s.effectOn=v;else s.spaceOn=v;apply(s);};addAndMakeVisible(enabled_[i]);
  }
  button(*this,ab_,"A / B",{574,22,48,34},[this]{closeLayers();auto old=current();apply(alternate_);alternate_=old;bActive_=!bActive_;refresh();},true);ab_.setComponentID("optic.ab");
  button(*this,undo_,"Undo",{626,22,48,34},[this]{closeLayers();if(count_){auto s=history_[size_t(--count_)];apply(s,false);refresh();}},true);undo_.setComponentID("optic.undo");
  button(*this,surprise_,"Surprise",{686,22,100,34},[this]{closeLayers();randomBase_=current();surprisePanel_.setVisible(true);surprisePanel_.toFront(false);nextSurprise();},true);surprise_.setComponentID("optic.surprise");
  constexpr int captionRight=888,captionTop=27,captionGap=6;
  const juce::Rectangle<int> closeBounds{captionRight-close_.extent,captionTop,close_.extent,close_.extent};
  addAndMakeVisible(power_);power_.setBounds(closeBounds.getX()-captionGap-power_.extent,captionTop,power_.extent,power_.extent);power_.onClick=[this]{if(setPower_&&(powerState_==0||powerState_==1)){setPower_(powerState_==0);timerCallback();}};power_.setComponentID("optic.power");power_.setEnabled(false);
  close_.setBounds(closeBounds);close_.setComponentID("optic.close");close_.setTitle("Close Voice Changer");close_.setDescription("Hide the editor without removing the effect");close_.onClick=[this]{closeLayers();if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};addAndMakeVisible(close_);
  dial(*this,mix_,{464,513,54,54},3,0,100,.1,[this]{auto s=current();s.mix=float(mix_.getValue()*.01);apply(s);});mix_.setComponentID("optic.mix");mix_.setName("Mix");
  dial(*this,output_,{579,513,54,54},4,-24,6,.1,[this]{auto s=current();s.outputDb=float(output_.getValue());apply(s);});output_.setComponentID("optic.output");output_.setName("Output dB");output_.setSkewFactorFromMidPoint(0.0);
  const char* qs[]{"Human","Monster","Robot","Alien","Cartoon","Ghost"};
  for(int i=0;i<6;++i)button(*this,quick_[i],qs[i],{36+68*i,530,62,28},[this,i]{closeLayers();recall(quickIds_[i]);},true);
  button(*this,performance_,"QUICK CHARACTERS",{33,505,126,24},[this]{openPanel(performancePanel_);},true);performance_.getProperties().set("optic.left",true);performance_.getProperties().set("optic.font",10.0);
  button(*this,advanced_,"Advanced >",{755,519,100,34},[this]{openPanel(advancedPanel_);},true);advanced_.setComponentID("optic.advanced");
  auto layer=[this](Layer& l,R r,std::function<void(juce::Graphics&)> draw){l.setBounds(r);l.draw=std::move(draw);addChildComponent(l);};
  layer(libraryScrim_,{8,8,884,574},[](juce::Graphics& g){g.setColour(juce::Colours::black.withAlpha(.57f));g.fillRoundedRectangle(0,0,884,574,15);});libraryScrim_.setComponentID("optic.library.scrim");
  layer(library_,{38,60,824,470},[this](juce::Graphics& g){
   libraryPanel(g,library_.getLocalBounds().toFloat());label(g,"PRESET LIBRARY",{19,11,500,25},20,0xeef7ff);label(g,"18 original factory voices  /  choose a character, then audition",{19,35,680,19},12,0x9aaec5);
   g.setColour(rgb(0x131e28));g.fillRoundedRectangle(525,60,281,376,2);
   if(selected_>=0){auto& p=presets[size_t(selected_)];auto s=fieldPreset(size_t(selected_));
    label(g,String(p.category).toUpperCase(),{541,72,250,18},11,0xffd19a);label(g,p.name,{541,96,250,32},25,0xffe2b5);
    const char* names[]{characters[size_t(s.character)].name,effects_[size_t(s.effect)],spaces_[size_t(s.space)]};float a[]{s.characterAmount,s.effectAmount,s.spaceAmount};
    for(int i=0;i<3;++i){label(g,modules_[i],{541,178+i*48,230,16},10,accent[i]);label(g,names[i],{541,194+i*48,190,22},14,0xe4effb);label(g,String(juce::roundToInt(a[i]*100)),{733,191+i*48,58,28},22,digits[i],juce::Justification::centredRight,true);}
   }else label(g,"Select a factory voice",{541,96,250,32},17,0xe4effb);
   label(g,"Preview / cancel restores previous voice.",{541,335,250,24},11,0x9aaec5);label(g,"Voice Changer / native factory presets",{19,446,500,17},11,0x9aaec5);
  });
  search_.setBounds(17,60,494,29);search_.setFont(font(13));search_.setTextToShowWhenEmpty("Search voices...",rgb(0x7d91a8));search_.onTextChange=[this]{refreshLibrary();};library_.addAndMakeVisible(search_);
  button(library_,libClose_,"Close",{726,13,78,29},[this]{finishLibrary(false);});libClose_.getProperties().set("optic.library.flat",true);
  for(int i=0;i<7;++i){button(library_,categories_[i],cats_[i],{17+70*i,97,66,26},[this,i]{category_=i;refreshLibrary();});categories_[i].getProperties().set("optic.library.flat",true);}
  for(int i=0;i<18;++i){button(library_,rows_[i],String(presets[size_t(i)].name)+"\n"+presets[size_t(i)].category,{0,0,211,32},[this,i]{selected_=i;recall(i,false);refreshLibrary();});rows_[i].setComponentID("optic.voice."+String(i));rows_[i].getProperties().set("optic.row",true);rows_[i].getProperties().set("optic.library.flat",true);button(library_,stars_[i],"Add favorite",{0,0,32,32},[this,i]{favorites_[i]=!favorites_[i];refreshLibrary();},true);stars_[i].getProperties().set("optic.favorite",true);stars_[i].setComponentID("optic.favorite."+String(i));stars_[i].getProperties().set("optic.library.flat",true);
   stars_[i].onStateChange=[this,i]{const bool hover=stars_[i].isVisible()&&stars_[i].isMouseOver();auto& props=rows_[i].getProperties();if(bool(props.getWithDefault("optic.library.favoriteHover",false))!=hover){props.set("optic.library.favoriteHover",hover);rows_[i].repaint();}};
  }
  button(library_,cancel_,"Cancel",{541,376,109,34},[this]{finishLibrary(false);});cancel_.setComponentID("optic.library.cancel");
  button(library_,apply_,"Apply voice",{659,376,130,34},[this]{finishLibrary(true);});apply_.setComponentID("optic.library.apply");apply_.setToggleState(true,juce::dontSendNotification);cancel_.getProperties().set("optic.library.flat",true);apply_.getProperties().set("optic.library.flat",true);
  layer(advancedPanel_,{22,199,856,296},[this](juce::Graphics& g){
   panel(g,advancedPanel_.getLocalBounds().toFloat());label(g,"ADVANCED",{17,8,120,23},13,0xeaf3fc);label(g,"Fine-tune the available native parameters",{114,8,550,23},12,0x9aaec5);
   auto s=current();auto& voice=characters[size_t(s.character)];float a[]{s.characterAmount,s.effectAmount,s.spaceAmount};
   for(int i=0;i<3;++i){int x=17+i*280;label(g,modules_[i],{x,45,252,20},11,accent[i]);label(g,"Amount",{x,72,170,20},12,0x9aaec5);label(g,String(100*a[i],1)+"%",{x+172,69,80,24},18,digits[i],juce::Justification::centredRight,true);}
   label(g,"Pitch / formant (derived)",{17,121,252,20},12,0x9aaec5);label(g,String((s.characterOn?s.characterAmount:0)*voice.pitch,1)+" st / "+String((s.characterOn?s.characterAmount:0)*voice.formant,2),{17,142,252,24},18,digits[0],juce::Justification::centredLeft,true);
   label(g,"Character tone",{17,191,170,20},12,0x9aaec5);label(g,String(100*s.voicing,1)+"%",{189,188,80,24},18,digits[0],juce::Justification::centredRight,true);
   label(g,effects_[size_t(s.effect)],{297,132,252,23},14,digits[1]);label(g,spaces_[size_t(s.space)],{577,132,252,23},14,digits[2]);
   label(g,"Additional controls are defined by the active engine preset.",{297,165,530,36},12,0x9aaec5);
  });
  button(advancedPanel_,advBack_,"Back to Play",{716,8,122,30},[this]{closeLayers();});advBack_.setToggleState(true,juce::dontSendNotification);
  for(int i=0;i<3;++i){dial(advancedPanel_,advAmount_[i],{17+280*i,90,252,23},i,0,100,.1,[this,i]{changeAmount(i,advAmount_[i].getValue());},true);button(advancedPanel_,resets_[i],"Reset module",{17+280*i,264,116,24},[this,i]{auto s=current();if(i==0){s.character=Character::natural;s.characterAmount=1;s.voicing=0;s.characterOn=true;}else if(i==1){s.effect=Effect::clean;s.effectAmount=0;s.effectOn=true;}else{s.space=Space::dry;s.spaceAmount=0;s.spaceOn=true;}apply(s);});}
  dial(advancedPanel_,tone_,{17,210,252,23},0,0,100,.1,[this]{auto s=current();s.voicing=float(tone_.getValue()*.01);apply(s);},true);tone_.setComponentID("optic.tone");
  layer(performancePanel_,{22,199,856,296},[this](juce::Graphics& g){panel(g,performancePanel_.getLocalBounds().toFloat());label(g,"PERFORMANCE",{18,9,125,24},14,0xeaf3fc);label(g,"Instant voices / press and hold for temporary effect",{145,9,540,24},12,0x9aaec5);label(g,hold_?"Hold releases to the previous sound.":"Latch retains the selected voice.",{18,259,650,24},12,0x9aaec5);});
  button(performancePanel_,perfBack_,"Back to Play",{718,8,120,30},[this]{closeLayers();});
  for(int i=0;i<8;++i){int id=padIds_[i];auto& pad=pads_[i];button(performancePanel_,pad,presets[size_t(id)].name,{18+208*(i%4),55+76*(i/4),198,66},[this,id]{if(!hold_)recall(id);});pad.getProperties().set("optic.font",15.0);pad.onStateChange=[this,i,id]{if(!hold_)return;bool down=pads_[i].isDown();if(down&&heldPad_!=i){releasePad();held_=current();heldPad_=i;recall(id,false);}else if(!down&&heldPad_==i)releasePad();};}
  button(performancePanel_,holdMode_,"Mode: Latch",{18,221,170,30},[this]{releasePad();hold_=!hold_;holdMode_.setButtonText(hold_?"Mode: Hold":"Mode: Latch");performancePanel_.repaint();});button(performancePanel_,clear_,"Clear voice",{242,221,118,30},[this]{releasePad();apply(Settings{});});
  layer(surprisePanel_,{22,70,856,121},[this](juce::Graphics& g){panel(g,surprisePanel_.getLocalBounds().toFloat());label(g,"SURPRISE / LOCK WHAT YOU LOVE",{18,11,550,22},14,0x91f7ff);label(g,"Keep the character, explore new texture and space.",{18,33,670,22},12,0x9aaec5);});
  const R lockBounds[]{{18,65,177,35},{204,65,160,35},{373,65,160,35}};
  for(int i=0;i<3;++i){button(surprisePanel_,locks_[i],String(modules_[i])+(locked_[i]?" / Locked":" / Free"),lockBounds[i],[this,i]{locked_[i]=!locked_[i];locks_[i].setButtonText(String(modules_[i])+(locked_[i]?" / Locked":" / Free"));locks_[i].setToggleState(locked_[i],juce::dontSendNotification);});locks_[i].setToggleState(locked_[i],juce::dontSendNotification);}
  button(surprisePanel_,try_,"Try another",{549,65,112,35},[this]{nextSurprise();});button(surprisePanel_,keep_,"Keep",{670,65,76,35},[this]{finishSurprise(true);});keep_.setToggleState(true,juce::dontSendNotification);button(surprisePanel_,discard_,"Discard",{754,65,84,35},[this]{finishSurprise(false);});discard_.setComponentID("optic.surprise.discard");
  popupDismiss_.setBounds(0,0,900,590);popupDismiss_.dismiss=[this]{closeModule();};addChildComponent(popupDismiss_);addChildComponent(modulePopup_);modulePopup_.setComponentID("optic.module.library");
  entry_.setFont(font(18,true));entry_.setInputRestrictions(8,"0123456789.-");entry_.onReturnKey=[this]{finishEntry(true);};entry_.onEscapeKey=[this]{finishEntry(false);};entry_.onFocusLost=[this]{if(editing_)finishEntry(true);};addChildComponent(entry_);
  setSize(900,590);refresh();
 }
 ~OpticV22Editor()override{stopTimer();closeLayers();p_.setMetering(false);setLookAndFeel(nullptr);}
 // The host owns the real HWND, so hiding that parent must explicitly
 // settle temporary auditions/hold pads and stop metering even when JUCE
 // does not emit a visibility event for the editor child.
 void setHostVisible(bool visible){
  if(visible==hostVisible_)return;
  hostVisible_=visible;
  if(visible){meterActive_=isShowing();p_.setMetering(meterActive_);startTimerHz(meterActive_?30:4);timerCallback();}
  else{stopTimer();meterActive_=false;p_.setMetering(false);closeLayers();meterLive_=false;in_=out_=0;liquid_.reset();visualFrame_={};visualTime_=visualTick_=0;repaint(26,74,848,113);}
 }
 void visibilityChanged()override{if(isShowing())setHostVisible(true);else if(hostVisible_)setHostVisible(false);}
 void refreshDisplay(){timerCallback();}
 bool keyPressed(const juce::KeyPress& k)override{if(k==juce::KeyPress::escapeKey&&modulePopup_.isVisible()){closeModule();return true;}if(k==juce::KeyPress::escapeKey&&(editing_||preview_||randomBase_||advancedPanel_.isVisible()||performancePanel_.isVisible())){closeLayers();return true;}return false;}
 void mouseDown(const juce::MouseEvent& e)override{if(e.y<60&&e.mods.isLeftButtonDown())if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())dragger_.startDraggingComponent(w,e);}
 void mouseDrag(const juce::MouseEvent& e)override{if(e.getMouseDownY()<60&&e.mods.isLeftButtonDown())if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())dragger_.dragComponent(w,e,nullptr);}
 void paint(juce::Graphics& g)override{
  using namespace optic_v22;using namespace arsonmix::optic;
  const auto& art=Art::get();g.fillAll(rgb(0x202630));g.drawImageAt(art.base,0,0);auto s=current();int f=factory(s);
  label(g,(f>=0?String(presets[size_t(f)].name):String(characters[size_t(s.character)].name)).toUpperCase(),{43,102,205,28},20,0xeaf3ff);
  const bool bypass=powerState_==1||powerState_==2;const bool live=meterLive_&&!bypass;

  if(live)art.put(g,Art::signal_led,806,87);
  label(g,bypass?"BYPASS":!p_.stateSnapshotQuiescent()?"EDIT":live?"LIVE":"IDLE",{823,86,46,18},11,live?0x91f7ff:0x9baec8);
  // Figma V2.3 Liquid Light: dynamic native vector paths from actual PCM features.
  if(!bypass)optic_v22::paintLiquidLight(g,liquid_);
  label(g,db(in_),{754,142,56,19},13,0xd9f0ff);label(g,bypass?"--":db(out_),{815,142,56,19},13,0xd9f0ff);
  auto& v=characters[size_t(s.character)];float a=s.characterOn?s.characterAmount:0;
  label(g,"Pitch "+String(v.pitch*a,1)+" st / Formant "+String(v.formant*a,2),{42,480,260,17},11,0xa0acbe,juce::Justification::centred);
  label(g,"Amount "+String(s.effectAmount*100,1)+"%",{320,480,260,17},11,0xa0acbe,juce::Justification::centred);label(g,"Amount "+String(s.spaceAmount*100,1)+"%",{598,480,260,17},11,0xa0acbe,juce::Justification::centred);
  label(g,String(juce::roundToInt(s.mix*100))+"%",{523,533,58,23},16,0xe3edf8);label(g,String(s.outputDb,1)+" dB",{638,533,110,23},16,0xe3edf8);
  if(!art.valid)label(g,"VOICE CHANGER V2.2 ASSET ERROR",{43,156,400,20},12,0xffbf7d);
 }
 void paintOverChildren(juce::Graphics& g) override {
  armix::ui::paintBuiltInFxBypass(g,getLocalBounds().reduced(12),48,
      armix::ui::builtInFxBypass(powerState_>=0,powerState_==1,powerState_==2,false));
 }
};
inline juce::AudioProcessorEditor* OpticProcessor::createEditor(){return new OpticV22Editor(*this);}
}
