// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "OpticV22Binary.h"
#include "ARMixReverbInterBinary.h"
#include "RappSonFonts.h"
#include <array>
#include <cmath>
namespace armix::builtin_fx::optic_v22 {
using namespace juce;
inline Colour rgb(uint32_t c){return Colour(0xff000000u|c);}
inline Typeface::Ptr inter(){
 static const auto face=[](){int n=0;const auto* b=ARMixReverbInter::getNamedResource(ARMixReverbInter::namedResourceList[0],n);return Typeface::createSystemTypefaceFor(b,size_t(n));}();
 return face;
}
inline Typeface::Ptr doto(){
 static const auto face=[](){int n=0;const auto* b=RappSonFonts::getNamedResource(RappSonFonts::namedResourceList[0],n);return Typeface::createSystemTypefaceFor(b,size_t(n));}();
 return face;
}
inline Font font(float size,bool digital=false){return Font(FontOptions(digital?doto():inter()).withHeight(size));}
inline void label(Graphics& g,const String& text,juce::Rectangle<int> r,float size,uint32_t color,Justification align=Justification::centredLeft,bool digital=false){
 g.setColour(rgb(color));g.setFont(font(size,digital));g.drawFittedText(text,r,align,1,.8f);
}
inline void surface(Graphics& g,juce::Rectangle<float> r,float rad,uint32_t top,uint32_t bottom){
 g.setGradientFill(ColourGradient(rgb(top),r.getX(),r.getY(),rgb(bottom),r.getX(),r.getBottom(),false));g.fillRoundedRectangle(r,rad);
}
inline void panel(Graphics& g,juce::Rectangle<float> r){surface(g,r,14,0x788595,0x161f29);surface(g,r.reduced(3),11,0x223044,0x0b121b);}
// Voice Changer V2.5: shared Figma planar library treatment, deliberately
// separate from the approved hardware knobs and mechanical faceplate keys.
// Glow is a bounded reflected-light gradient in the row's own lower inset,
// not an expensive blurred bitmap or an external overlapping shadow.
inline constexpr std::array<uint32_t,3> libraryMood{0x53d9e7,0xffc483,0xc59aff};
inline void libraryPanel(Graphics& g,juce::Rectangle<float> r){
 surface(g,r,5,0x53616e,0x303b46);
 surface(g,r.reduced(3),3,0x242e39,0x18232e);
}
inline juce::Rectangle<float> libraryFace(juce::Rectangle<int> bounds){
 return bounds.toFloat().withTrimmedBottom(3.f).reduced(1.f,0.f);
}
inline void libraryRow(Graphics& g,juce::Rectangle<int> bounds,uint32_t mood,bool selected,bool hover,bool down=false,bool enabled=true){
 const auto face=libraryFace(bounds);
 if(face.isEmpty())return;
 const auto ink=rgb(mood);
 // Contact line and directional mood light occupy only the reserved inset.
 g.setColour(Colours::black.withAlpha(.50f));
 g.fillRect(face.getX(),face.getBottom(),face.getWidth(),2.f);
 if(hover&&enabled){
  const float bottom=face.getBottom();
  ColourGradient light(ink.withAlpha(.45f),0,bottom-.5f,ink.withAlpha(0.f),0,bottom+3.f,false);
  g.setGradientFill(light);g.fillRect(face.getX()+2.f,bottom-.5f,face.getWidth()-4.f,3.5f);
 }
 surface(g,face,1.5f,down?0x252f38:hover&&enabled?0x37434e:selected?0x303f48:0x29333d,
                     down?0x232c35:hover&&enabled?0x303b46:selected?0x2b3741:0x27313b);
 if(selected&&enabled){
  g.setColour(ink.withAlpha(.9f));
  g.fillEllipse(face.getX()+5.f,face.getCentreY()-2.f,4.f,4.f);
 }
}
inline juce::Rectangle<int> libraryNameBounds(int w,int h){return {14,0,std::max(0,w-14-96),h-3};}
inline juce::Rectangle<int> libraryDescriptorBounds(int w,int h){return {w-93,0,60,h-3};}
inline constexpr std::array<uint32_t,3> accent{0x91f7ff,0xffd19a,0xdcadff};
inline constexpr std::array<uint32_t,3> arcStart{0x24a8f2,0xe98a44,0x885dda};
inline constexpr std::array<uint32_t,3> digits{0xb7faff,0xffe2b5,0xecd0ff};
// Exact exported layers retain original Figma shadows and optical gradients.
// Decode once on UI thread, share across editors; static chassis composition
// is cached independently from real control values, signal and gestures.
class Art final {
public:
 enum Id {lens,well,trim_rim,trim_face,power_led,signal_led,led_character,led_effect,led_space,signal_ambient,signal_bloom,signal_core,shell,chassis,preset_glass,power_key,selector,display_glass,reflection,lower_deck,key_housing,key_top,quick_key,utility_key,display_bevel,popup_bezel,popup_glass,popup_lamp_off,popup_lamp_character,popup_lamp_effect,popup_lamp_space,count};
 struct Spec{const char* name;int w,h;};
 static constexpr std::array<Spec,count> specs{{
  {"lens_png",196,201},
  {"well_png",226,226},
  {"trim_rim_png",54,54},
  {"trim_face_png",38,38},
  {"power_led_png",20,20},
  {"signal_led_png",16,16},
  {"led_character_png",21,21},
  {"led_effect_png",21,21},
  {"led_space_png",21,21},
  {"signal_ambient_png",490,108},
  {"signal_bloom_png",490,108},
  {"signal_core_png",490,108},
  {"shell_png",894,584},
  {"chassis_png",888,578},
  {"preset_glass_png",314,36},
  {"power_key_png",58,44},
  {"selector_png",238,33},
  {"display_glass_png",848,113},
  {"reflection_png",842,47},
  {"lower_deck_png",858,66},
  {"key_housing_png",110,44},
  {"key_top_png",96,29},
  {"quick_key_png",68,34},
  {"utility_key_png",54,40},
  {"display_bevel_png",872,137},
  {"popup_bezel_png",246,274},
  {"popup_glass_png",240,268},
  {"popup_lamp_off_png",6,6},
  {"popup_lamp_character_png",14,14},
  {"popup_lamp_effect_png",14,14},
  {"popup_lamp_space_png",14,14}
 }};
 std::array<Image,count> images{};
 std::array<Image,3> litLenses{};
 Image base{Image::ARGB,900,590,true};
 bool valid=true;
 Art(){
  for(size_t i=0;i<images.size();++i){int n=0;const auto* b=OpticV22Assets::getNamedResource(specs[i].name,n);if(b&&n>0)images[i]=ImageFileFormat::loadFrom(b,size_t(n));
   valid=valid&&images[i].isValid()&&images[i].getWidth()==specs[i].w&&images[i].getHeight()==specs[i].h;}
  valid=valid&&inter()!=nullptr&&doto()!=nullptr;
  // Cache the colored reflection in each approved lens. Its light is
  // steady and tied to module enable, not audio activity.
  if(images[lens].isValid())for(size_t i=0;i<litLenses.size();++i){
   litLenses[i]=images[lens].createCopy();
   Graphics lensGraphics(litLenses[i]);
   const auto tint=rgb(accent[i]);
   ColourGradient reflectionLight(tint.withAlpha(.15f),98.f,80.f,tint.withAlpha(0.f),156.f,80.f,true);
   reflectionLight.addColour(.55,tint.withAlpha(.065f));
   lensGraphics.setGradientFill(reflectionLight);
   lensGraphics.fillEllipse(40.f,22.f,116.f,116.f);
  }
  Graphics g(base);
  // Full-bleed Figma V2.4 SVG, one cached opaque chassis, no old layered
  // bitmap rim or external blur. The remaining approved assets are unchanged.
  g.fillAll(rgb(0x333d48));
  int chromeSize=0;const auto* chromeData=OpticV22Assets::getNamedResource("precision_chassis_v24_svg",chromeSize);
  auto xml=chromeData&&chromeSize>0?XmlDocument::parse(String::fromUTF8(chromeData,chromeSize)):nullptr;
  auto chrome=xml?Drawable::createFromSVG(*xml):nullptr;
  valid=valid&&chrome!=nullptr;
  if(chrome){const auto bounds=chrome->getDrawableBounds();valid=valid&&std::abs(bounds.getWidth()-900.f)<.01f&&std::abs(bounds.getHeight()-590.f)<.01f;chrome->draw(g,1.f);}
  // Caption controls draw their own shared faces; leave bare chassis here.
  put(g,preset_glass,247,22);
  put(g,display_bevel,14,65);put(g,display_glass,26,74);put(g,reflection,29,77);put(g,lower_deck,21,504);
  for(int i=0;i<3;++i)put(g,selector,53+278*i,448);
  for(int i=0;i<2;++i)put(g,utility_key,571+52*i,21);
  for(int i=0;i<6;++i)put(g,quick_key,33+68*i,529);
  key(g,686,22);key(g,755,519);
  label(g,"A R S O N M I X",{28,18,200,15},11,0xb9c6d7);
  label(g,"VOICE CHANGER",{28,32,220,25},23,0xf1f5fb);
  label(g,"VOICE DNA",{43,86,190,15},11,0x9baec8);
  label(g,"Character synthesis",{43,130,195,17},12,0x788eac);
  label(g,"IN",{754,128,55,15},10,0x8fa2ba);label(g,"OUT",{815,128,55,15},10,0x8fa2ba);
  const char* names[]={"CHARACTER","EFFECT","SPACE"};
  for(int i=0;i<3;++i)label(g,names[i],{42+278*i,201,260,21},12,0xd0d7e1,Justification::centred);
  label(g,"MIX",{523,518,58,16},11,0xaab9ca);label(g,"OUTPUT",{638,518,83,16},11,0xaab9ca);
 }
 void put(Graphics& g,Id i,int x,int y,float opacity=1.f)const{
  if(!images[i].isValid())return;
  Graphics::ScopedSaveState save(g);g.setOpacity(opacity);g.drawImageAt(images[i],x,y);
 }
 void key(Graphics& g,int x,int y)const{put(g,key_housing,x-5,y-2);put(g,key_top,x+2,y+2);}
 static const Art& get(){static const Art a;return a;}
};
class Look final:public LookAndFeel_V4 {
public:
 Look(){
  setDefaultSansSerifTypeface(inter());
  setColour(PopupMenu::backgroundColourId,rgb(0x111c28));setColour(PopupMenu::textColourId,rgb(0xe4effb));
  setColour(PopupMenu::highlightedBackgroundColourId,rgb(0x345963));setColour(PopupMenu::highlightedTextColourId,rgb(0x91f7ff));
  setColour(ComboBox::textColourId,rgb(0xeef3fb));setColour(ComboBox::backgroundColourId,Colours::transparentBlack);
  setColour(ComboBox::outlineColourId,Colours::transparentBlack);setColour(ComboBox::arrowColourId,Colours::transparentBlack);
  setColour(Label::textColourId,rgb(0xe3edf8));
  setColour(TextButton::textColourOffId,rgb(0xcfdae8));setColour(TextButton::textColourOnId,rgb(0x91f7ff));
  setColour(TextEditor::backgroundColourId,rgb(0x0a121b));setColour(TextEditor::textColourId,rgb(0xe4effb));
  setColour(TextEditor::outlineColourId,rgb(0x253442));setColour(TextEditor::focusedOutlineColourId,rgb(0x91f7ff));
  setColour(TextEditor::highlightColourId,rgb(0x345963));setColour(TextEditor::highlightedTextColourId,rgb(0xe4effb));
  setColour(CaretComponent::caretColourId,rgb(0x91f7ff));
 }
 Font getComboBoxFont(ComboBox&) override{return font(14);}
 void positionComboBoxText(ComboBox& box,Label& l)override{l.setBounds(box.getLocalBounds());l.setFont(font(14));l.setJustificationType(Justification::centred);}
 void drawComboBox(Graphics& g,int w,int h,bool down,int,int,int,int,ComboBox& box)override{
  if(down||box.hasKeyboardFocus(true)||box.isMouseOver(true)){g.setColour(Colours::white.withAlpha(down?.08f:.04f));g.fillRoundedRectangle(0,1,float(w),float(h-2),5);}
 }
 void drawButtonBackground(Graphics& g,Button& b,const Colour&,bool over,bool down)override{
  auto rect=b.getLocalBounds().toFloat().reduced(.5f);
  const bool bare=bool(b.getProperties().getWithDefault("optic.static",false));
  if(bool(b.getProperties().getWithDefault("optic.library.flat",false))){
   if(bool(b.getProperties().getWithDefault("optic.favorite",false))){
    // Favorite is an independent hit target on the same planar row.
    if(b.hasKeyboardFocus(true)){g.setColour(rgb(libraryMood[0]).withAlpha(.65f));g.fillRect(8,b.getHeight()-5,b.getWidth()-16,1);}
    return;
   }
   const bool hover=over||bool(b.getProperties().getWithDefault("optic.library.favoriteHover",false));
   libraryRow(g,b.getLocalBounds(),libraryMood[0],b.getToggleState(),hover,down,b.isEnabled());
   if(b.hasKeyboardFocus(true)){g.setColour(rgb(libraryMood[0]).withAlpha(.65f));g.fillRect(4,b.getHeight()-5,b.getWidth()-8,1);}
   return;
  }
  if(!bare){const bool selected=bool(b.getProperties().getWithDefault("optic.row",false))&&b.getToggleState();surface(g,rect,6,selected?0x62543a:b.getToggleState()?0x345963:0x394655,selected?0x352f25:b.getToggleState()?0x142d35:0x17212d);}
  if(over||down||(b.getToggleState()&&!bare)){g.setColour((b.getToggleState()?rgb(0x91f7ff):Colours::white).withAlpha(down?.15f:b.getToggleState()?.10f:.055f));g.fillRoundedRectangle(rect,6);}
  if(b.hasKeyboardFocus(true)){g.setColour(rgb(0x91f7ff).withAlpha(.75f));g.drawRoundedRectangle(rect,6,1);}
 }
 void drawButtonText(Graphics& g,TextButton& b,bool,bool)override{
  const int arrow=int(b.getProperties().getWithDefault("optic.arrow",0));
  if(arrow){Path p;const auto c=b.getLocalBounds().toFloat().getCentre();p.startNewSubPath(c.x-2.f*arrow,c.y-4);p.lineTo(c.x+2.f*arrow,c.y);p.lineTo(c.x-2.f*arrow,c.y+4);g.setColour(rgb(0xa6b2c2));g.strokePath(p,PathStrokeType(1.4f,PathStrokeType::curved,PathStrokeType::rounded));return;}
  if(bool(b.getProperties().getWithDefault("optic.favorite",false))){
   auto c=b.getLocalBounds().toFloat().getCentre();if(bool(b.getProperties().getWithDefault("optic.library.flat",false)))c.y-=1.5f;Path heart;
   heart.startNewSubPath(c.x,c.y+4.5f);heart.cubicTo(c.x-2,c.y+2.5f,c.x-6,c.y,c.x-5.5f,c.y-2.5f);
   heart.cubicTo(c.x-5,c.y-5.5f,c.x-1.5f,c.y-5,c.x,c.y-2.8f);
   heart.cubicTo(c.x+1.5f,c.y-5,c.x+5,c.y-5.5f,c.x+5.5f,c.y-2.5f);
   heart.cubicTo(c.x+6,c.y,c.x+2,c.y+2.5f,c.x,c.y+4.5f);heart.closeSubPath();
   g.setColour(rgb(b.getToggleState()?0x91f7ff:0x9aaec5));if(b.getToggleState())g.fillPath(heart);else g.strokePath(heart,PathStrokeType(1.1f));return;
  }
  if(bool(b.getProperties().getWithDefault("optic.row",false))){
   const auto t=b.getButtonText();
   if(bool(b.getProperties().getWithDefault("optic.library.flat",false))){
    label(g,t.upToFirstOccurrenceOf("\n",false,false),libraryNameBounds(b.getWidth(),b.getHeight()),13,b.getToggleState()?accent[0]:0xe4effb);
    label(g,t.fromFirstOccurrenceOf("\n",false,false),libraryDescriptorBounds(b.getWidth(),b.getHeight()),10,0x9aaec5);
   }else{
    label(g,t.upToFirstOccurrenceOf("\n",false,false),{11,2,b.getWidth()-47,16},13,b.getToggleState()?0xffd19a:0xe4effb);
    label(g,t.fromFirstOccurrenceOf("\n",false,false),{11,17,b.getWidth()-47,12},10,0x9aaec5);
   }return;
  }
  const auto size=float(double(b.getProperties().getWithDefault("optic.font",12.0)));
  g.setFont(font(size));g.setColour((b.getToggleState()?rgb(0x91f7ff):rgb(0xcfdae8)).withMultipliedAlpha(b.isEnabled()?1.f:.42f));
  auto textBounds=b.getLocalBounds().reduced(3,0);
  if(bool(b.getProperties().getWithDefault("optic.library.flat",false)))textBounds=textBounds.withTrimmedBottom(3);
  g.drawFittedText(b.getButtonText(),textBounds,bool(b.getProperties().getWithDefault("optic.left",false))?Justification::centredLeft:Justification::centred,2,.8f);
 }
 void drawToggleButton(Graphics& g,ToggleButton& b,bool over,bool)override{
  const int i=jlimit(0,2,int(b.getProperties().getWithDefault("optic.module",0)));
  if(b.getToggleState())Art::get().put(g,Art::Id(Art::led_character+i),0,0);
  else{g.setColour(rgb(0x4a5564));g.fillEllipse(7,7,7,7);}
  if(over||b.hasKeyboardFocus(true)){g.setColour(rgb(accent[size_t(i)]).withAlpha(.55f));g.drawEllipse(4,4,13,13,1);}
 }
 void drawRotarySlider(Graphics& g,int,int,int,int,float pos,float,float,Slider& slider)override{
  const auto kind=int(slider.getProperties().getWithDefault("optic.dial",0));
  const auto& a=Art::get();const float start=-MathConstants<float>::pi*.75f,end=start+MathConstants<float>::pi*1.5f*jlimit(0.f,1.f,pos);
  if(kind>=3){
   a.put(g,Art::trim_rim,0,0);a.put(g,Art::trim_face,8,5);
   Path mark;mark.addRoundedRectangle(25.f,7.f,4.f,10.f,2.f);mark.applyTransform(AffineTransform::rotation(end,27,24));
   g.setColour(rgb(0xc8f3ff));g.fillPath(mark);
   if(slider.hasKeyboardFocus(true)){g.setColour(rgb(0x91f7ff));g.drawEllipse(5,2,44,44,1);}
   return;
  }
  const size_t i=size_t(jlimit(0,2,kind));const bool on=bool(slider.getProperties().getWithDefault("optic.enabled",true));
  a.put(g,Art::well,0,0);
  constexpr float cx=113,cy=112,r=94;
  Path track;track.addCentredArc(cx,cy,r,r,0,start,start+MathConstants<float>::pi*1.5f,true);
  g.setColour(rgb(0x06080e));g.strokePath(track,PathStrokeType(10,PathStrokeType::curved,PathStrokeType::rounded));
  if(pos>0){
   Path arc;arc.addCentredArc(cx,cy,r,r,0,start,end,true);const float ex=cx+r*std::sin(end),ey=cy-r*std::cos(end);
   const auto tint=rgb(accent[i]);
   if(on){
    const bool interacting=slider.isMouseOverOrDragging()||slider.hasKeyboardFocus(true);
    g.setColour(tint.withAlpha(interacting?.13f:.085f));g.strokePath(arc,PathStrokeType(22,PathStrokeType::curved,PathStrokeType::rounded));
    g.setColour(tint.withAlpha(interacting?.33f:.24f));g.strokePath(arc,PathStrokeType(13,PathStrokeType::curved,PathStrokeType::rounded));
    ColourGradient gradient(rgb(arcStart[i]),19,178,rgb(0xf5fcff),ex,ey,false);
    gradient.addColour(.48,tint);
    g.setGradientFill(gradient);
   }else g.setColour(tint.withAlpha(.20f));
   g.strokePath(arc,PathStrokeType(7,PathStrokeType::curved,PathStrokeType::rounded));
   g.setColour(rgb(0xf4fcff).withAlpha(on?1.f:.22f));g.fillEllipse(ex-3.2f,ey-3.2f,6.4f,6.4f);
  }
  if(on&&a.litLenses[i].isValid())g.drawImageAt(a.litLenses[i],15,22);
  else a.put(g,Art::lens,15,22);
  const auto value=String(roundToInt(slider.getValue()));const auto ink=rgb(digits[i]).withAlpha(on?1.f:.48f);
  g.setFont(font(value.length()==3?49.f:60.f,true));g.setColour(rgb(accent[i]).withAlpha(on?.43f:.06f));g.drawText(value,32,71,156,64,Justification::centred,false);
  g.setColour(ink);g.drawText(value,32,70,156,64,Justification::centred,false);
  const int px=jlimit(130,184,roundToInt(110.f+GlyphArrangement::getStringWidth(g.getCurrentFont(),value)*.5f+7.f));
  label(g,"%",{px,94,15,19},17,on?digits[i]:0x788eac,Justification::centred,true);
  label(g,on?"AMOUNT":"BYPASSED",{35,130,156,17},10,on?accent[i]:0x788eac,Justification::centred);
  if(slider.isMouseOverOrDragging()||slider.hasKeyboardFocus(true)){g.setColour(rgb(accent[i]).withAlpha(slider.isMouseButtonDown()?.28f:.12f));g.drawEllipse(23,22,180,180,1);}
 }
 void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float pos,float,float,const Slider::SliderStyle,Slider& slider)override{
  const float cy=float(y)+float(h)*.5f;const size_t i=size_t(jlimit(0,2,int(slider.getProperties().getWithDefault("optic.module",0))));
  g.setColour(rgb(0x090f17));g.fillRoundedRectangle(float(x),cy-3.5f,float(w),7,4);
  g.setColour(rgb(accent[i]).withAlpha(slider.isEnabled()?.9f:.25f));g.fillRoundedRectangle(float(x),cy-3.5f,jlimit(0.f,float(w),pos-float(x)),7,4);
  g.setGradientFill(ColourGradient(rgb(0xd2e1ec),pos-6,cy-6,rgb(0x4b5b6b),pos+6,cy+6,false));g.fillEllipse(pos-6.5f,cy-6.5f,13,13);
 }
};
}
