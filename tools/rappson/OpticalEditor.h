// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorViewModel.h"
#include "ParameterIds.h"
#include "CreativeControls.h"
#include "PresetFiles.h"
#include "SessionProfile.h"
#include "MeterMailbox.h"
#include "PitchDisplay.h"
#include "HostChrome.h"
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPowerControl.h"
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
#include "NativeSmartCore.h"
#endif
#include "dsp/NoteDecision.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>
#include <vector>
#if defined(ARMIX_RAPPSON_SHARED_INTER)
#include "ARMixReverbInterBinary.h"
namespace RappSonInter=ARMixReverbInter;
#else
#include "RappSonInter.h"
#endif
#ifdef RAPPSON_EMBED_DIGITAL_FONT
#include "RappSonFonts.h"
#endif

namespace rappson {
using namespace juce;
static Colour colour(uint32_t rgb) { return Colour(0xff000000u|rgb); }
static const auto cyan=colour(0xCEF9F3), sub=colour(0xA6B6C0), violet=colour(0xBEB0E6);
static String glyph(juce_wchar code){return String::charToString(code);}
// ASCII accidentals are in the checked-in Inter cmap; U+266D/U+266F are not.
static const StringArray& noteNames(){static const StringArray names{"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};return names;}
// Single embedded UI face; no dependence on installed OS typefaces.
static Typeface::Ptr interFace(){
    static const auto face=[] { int size=0;const auto* bytes=RappSonInter::getNamedResource(RappSonInter::namedResourceList[0],size);
        return Typeface::createSystemTypefaceFor(bytes,static_cast<size_t>(size)); }();
    return face;
}
static Font uiFont(float height){return Font(FontOptions(interFace()).withHeight(height));}
static Font digitalFont() {
#ifdef RAPPSON_EMBED_DIGITAL_FONT
    static auto face=[] { int size=0;const char* data=RappSonFonts::getNamedResource(RappSonFonts::namedResourceList[0],size);
        return Typeface::createSystemTypefaceFor(data,static_cast<size_t>(size)); }();
    if(face!=nullptr)return Font(FontOptions(face).withHeight(32.0f));
#endif
    return Font(FontOptions(Font::getDefaultMonospacedFontName(),32.0f,Font::plain));
}
class OpticalLook final : public LookAndFeel_V4 {
public:
    OpticalLook() {
        setDefaultSansSerifTypeface(interFace());
        setColour(TextButton::buttonColourId,colour(0x323D47));setColour(TextButton::buttonOnColourId,colour(0x38575D));
        setColour(TextButton::textColourOffId,sub);setColour(TextButton::textColourOnId,cyan);
        setColour(ComboBox::backgroundColourId,colour(0x19242D));setColour(ComboBox::textColourId,Colours::white);
        setColour(ComboBox::outlineColourId,Colours::transparentBlack);setColour(PopupMenu::backgroundColourId,colour(0x24333D));
        setColour(PopupMenu::highlightedBackgroundColourId,colour(0x38575D));setColour(PopupMenu::highlightedTextColourId,cyan);
        setColour(Slider::trackColourId,colour(0x83D6D5));setColour(Slider::thumbColourId,cyan);
        setColour(Slider::backgroundColourId,colour(0x111B23));setColour(Slider::textBoxTextColourId,cyan);
        setColour(Slider::textBoxBackgroundColourId,colour(0x17222B));setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
    }
    void drawButtonBackground(Graphics& g,Button& b,const Colour& bg,bool over,bool down) override {
        auto r=b.getLocalBounds().toFloat().reduced(.5f);
        const auto kind=b.getProperties().getWithDefault("optical",String()).toString();
        if(kind=="white"||kind=="black"){
            const bool black=kind=="black";
            const bool scaleEnabled=b.getProperties().contains("guideScale")?static_cast<bool>(b.getProperties()["guideScale"]):b.getToggleState();
            const auto intensity=[&](const char* id){return std::clamp(static_cast<float>(b.getProperties().getWithDefault(id,0.f)),0.f,1.f);};
            const float target=intensity("targetLight"),input=intensity("inputLight");
            const auto light=colour(0x86f3e4),amber=colour(0xf8cc91);
            g.setColour(colour(0x071015));g.fillRoundedRectangle(r,black?3.f:2.f);
            // Fixed black mechanical clearance; no coloured selection outline.
            auto key=r.reduced(1.3f,1.f).translated(0,down?1.f:0.f);
            auto top=colour(black?0x465761:scaleEnabled?0xe6ecee:0x9aa8b0);
            auto bottom=colour(black?0x101b23:scaleEnabled?0xa8bac3:0x687781);
            if(over||b.hasKeyboardFocus(true)){top=top.brighter(.09f);bottom=bottom.brighter(.07f);}
            if(down){top=top.darker(.12f);bottom=bottom.darker(.12f);}
            top=top.interpolatedWith(light,target*.48f);bottom=bottom.interpolatedWith(light,target*.70f);
            ColourGradient surface(top,0,key.getY(),bottom,0,key.getBottom(),false);
            surface.addColour(.18,top.darker(.07f));surface.addColour(.82,bottom.brighter(.09f));
            g.setGradientFill(surface);g.fillRoundedRectangle(key,black?3.f:1.6f);
            g.setColour(Colours::white.withAlpha(black?.24f:.45f));g.drawHorizontalLine(static_cast<int>(key.getY()+1),key.getX()+3,key.getRight()-3);
            g.setColour(Colours::black.withAlpha(.36f));g.fillRoundedRectangle(key.withTop(key.getBottom()-2.8f),1.f);
            // Under-key light spill, not a flat border or a flashing rectangle.
            const auto glow=[&](Colour c,float a,float y){
                if(a<=.005f)return;
                ColourGradient glow(c.withAlpha(.64f*a),key.getCentreX(),y,c.withAlpha(0.f),key.getCentreX()+key.getWidth()*.56f,y,true);
                g.setGradientFill(glow);g.fillRoundedRectangle(key,2.f);
            };
            glow(light,target,key.getBottom()-4.f);glow(amber,input,key.getY()+key.getHeight()*.28f);
            if(scaleEnabled&&!black){g.setColour(light.withAlpha(.16f));g.fillRoundedRectangle(key.withTop(key.getBottom()-5.f).reduced(3,0),1.f);}
            return;
        }
        if(kind=="led"){
            const bool audible=b.getToggleState()&&!static_cast<bool>(b.getProperties().getWithDefault("masterOff",false));
            const auto c=audible?colour(0x9de4cc):colour(0x63717c);
            const auto pt=r.getCentre();
            if(audible){g.setColour(c.withAlpha(.20f));g.fillEllipse(pt.x-5,pt.y-5,10,10);}
            g.setColour(over?c.brighter(.2f):c);g.fillEllipse(pt.x-3,pt.y-3,6,6);
            if(b.hasKeyboardFocus(true)){g.setColour(cyan);g.drawRoundedRectangle(r,3,1);}
            return;
        }
        if(kind=="flat"||kind=="fxname"||kind=="fxmenu"){
            if(b.getToggleState()||over||down){
                g.setColour((b.getToggleState()?colour(0x93ddd7):Colours::white).withAlpha(down?.06f:b.getToggleState()?.13f:.07f));
                g.fillRoundedRectangle(r,3);
            }
            if(b.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(.08f));g.fillRoundedRectangle(r,3);}
            return;
        }
        auto c=bg;if(over)c=c.brighter(.08f);if(down)c=c.darker(.16f);
        g.setColour(colour(0x081116));g.fillRoundedRectangle(r,4);
        r=r.reduced(1.3f,1.4f);if(down)r.translate(0,1.f);
        ColourGradient metal(c.brighter(.20f),0,r.getY(),c.darker(.22f),0,r.getBottom(),false);
        metal.addColour(.18,c.brighter(.06f));metal.addColour(.72,c.darker(.10f));
        g.setGradientFill(metal);g.fillRoundedRectangle(r,3);
        g.setColour(Colours::white.withAlpha(.13f));g.drawHorizontalLine(static_cast<int>(r.getY()+1),r.getX()+3,r.getRight()-3);
        g.setColour(Colours::black.withAlpha(.36f));g.fillRoundedRectangle(r.withTop(r.getBottom()-1.8f),1.f);
        if(b.getToggleState()||b.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(b.getToggleState()?.09f:.06f));g.fillRoundedRectangle(r,3);}
    }
    Font getTextButtonFont(TextButton&,int h) override {return uiFont(jmin(11.5f,h*.48f));}
    Font getComboBoxFont(ComboBox& c) override {return uiFont(jmin(13.5f,c.getHeight()*.60f));}
    Font getPopupMenuFont() override {return uiFont(13.f);}
    void drawTooltip(Graphics& g,const String& text,int w,int h) override {
        g.fillAll(colour(0x17252d));g.setColour(colour(0x6f9197));g.drawRect(0,0,w,h,1);
        g.setColour(cyan);g.setFont(uiFont(12.f));g.drawFittedText(text,juce::Rectangle<int>(0,0,w,h).reduced(6,3),Justification::centredLeft,3);
    }
    void drawButtonText(Graphics& g,TextButton& b,bool over,bool down) override {
        const auto kind=b.getProperties().getWithDefault("optical",String()).toString();
        if(kind=="led")return;
        if(kind=="white"||kind=="black"){
            const bool black=kind=="black";
            const bool target=static_cast<bool>(b.getProperties().getWithDefault("liveTarget",false));
            g.setColour(colour(target?0x153b40:black?0xc6d3da:0x283844));
            g.setFont(uiFont(9.f));
            auto r=b.getLocalBounds();g.drawFittedText(b.getButtonText(),r.removeFromBottom(black?19:13).reduced(2,2),Justification::centred,1);return;
        }
        if(kind=="fxname"){
            g.setFont(uiFont(10.5f));g.setColour(b.getToggleState()?cyan:colour(0xd2dee5));
            g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(2,0),Justification::centredLeft,1);return;
        }
        LookAndFeel_V4::drawButtonText(g,b,over,down);
    }
    void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float pos,float minPos,float maxPos,const Slider::SliderStyle style,Slider& s) override {
        if(s.getProperties().getWithDefault("optical",String()).toString()!="motion"){
            LookAndFeel_V4::drawLinearSlider(g,x,y,w,h,pos,minPos,maxPos,style,s);return;
        }
        auto b=juce::Rectangle<float>(static_cast<float>(x),static_cast<float>(y),static_cast<float>(w),static_cast<float>(h)).reduced(3,1);
        g.setGradientFill(ColourGradient(colour(0x293a48),0,b.getY(),colour(0x182732),0,b.getBottom(),false));g.fillRoundedRectangle(b,4);
        const float baseline=b.getCentreY();
        const float v=static_cast<float>(s.getValue()/12.0);
        const float height=std::abs(v)*(b.getHeight()*.43f);
        auto bar=juce::Rectangle<float>(b.getX()+6,v>=0?baseline-height:baseline,b.getWidth()-12,std::max(3.f,height));
        g.setGradientFill(ColourGradient(colour(0xc2b4e8),0,bar.getY(),colour(0x8676b7),0,bar.getBottom(),false));g.fillRoundedRectangle(bar,2);
        if(s.hasKeyboardFocus(true)){g.setColour(violet);g.drawRoundedRectangle(b,4,1);}
    }
    Slider::SliderLayout getSliderLayout(Slider& s) override {
        if(s.getSliderStyle()==Slider::RotaryVerticalDrag)
            return {s.getLocalBounds(),juce::Rectangle<float>(Readout::x,Readout::y,Readout::w,Readout::h).toNearestInt()};
        return LookAndFeel_V4::getSliderLayout(s);
    }
    Label* createSliderTextBox(Slider& s) override {
        auto* l=LookAndFeel_V4::createSliderTextBox(s);
        l->setFont(uiFont(12.f));
        if(s.getSliderStyle()==Slider::RotaryVerticalDrag){
            l->setFont(digitalFont());l->setBorderSize(BorderSize<int>(0));
            l->setJustificationType(Justification::centred);l->getProperties().set("opticalDigital",true);
            l->setColour(Label::backgroundColourId,Colours::transparentBlack);
            l->setColour(Label::outlineColourId,Colours::transparentBlack);
            l->setColour(Label::textColourId,cyan);
            l->setColour(TextEditor::backgroundColourId,colour(0x102630));
            l->setColour(TextEditor::textColourId,cyan);
            l->setTooltip("Click to enter value; drag ring to adjust");
        }
        return l;
    }
    void drawLabel(Graphics& g,Label& l) override {
        if(!static_cast<bool>(l.getProperties().getWithDefault("opticalDigital",false))||l.isBeingEdited()){
            LookAndFeel_V4::drawLabel(g,l);return;
        }
        g.setFont(l.getFont());const auto b=l.getLocalBounds();
        for(auto offset:{juce::Point<int>{-1,0},juce::Point<int>{1,0},juce::Point<int>{0,-1},juce::Point<int>{0,1}}){
            g.setColour(cyan.withAlpha(.12f));g.drawFittedText(l.getText(),b.translated(offset.x,offset.y),Justification::centred,1);
        }
        g.setColour(colour(0xdafaf3));g.drawFittedText(l.getText(),b,Justification::centred,1);
    }
    void drawRotarySlider(Graphics& g,int x,int y,int w,int h,float pos,float start,float end,Slider& slider) override {
        Graphics::ScopedSaveState saved(g);
        const auto scale=std::min(w,h)/168.0f;
        g.addTransform(AffineTransform::scale(scale).translated(x+(w-168*scale)*.5f,y+(h-168*scale)*.5f));
        auto ellipse=[](float r){return juce::Rectangle<float>(84-r,84-r,2*r,2*r);};
        g.setColour(colour(0x080f14));g.fillEllipse(ellipse(68.5f));
        for(float r:{67.f,66.f,65.f}){g.setColour(Colours::black.withAlpha(.27f));g.fillEllipse(ellipse(r).translated(0,2));}
        ColourGradient rim(colour(0xa2aeb6),62,24,colour(0x151f26),112,145,false);
        rim.addColour(.27,colour(0x5d6c77));rim.addColour(.55,colour(0x35434e));rim.addColour(.86,colour(0x26333c));
        g.setGradientFill(rim);g.fillEllipse(ellipse(63.5f));
        ColourGradient machined(colour(0x596973),56,29,colour(0x1b2730),112,142,false);
        machined.addColour(.37,colour(0x3b4b55));machined.addColour(.75,colour(0x2d3943));
        g.setGradientFill(machined);g.fillEllipse(ellipse(60.5f));
        g.setColour(Colours::black.withAlpha(.6f));g.drawEllipse(ellipse(51.8f),2);
        ColourGradient glassFill(colour(0x284650),72,46,colour(0x08171e),120,133,true);
        glassFill.addColour(.52,colour(0x132d36));g.setGradientFill(glassFill);g.fillEllipse(ellipse(51));
        auto arc=[&](float a,float b,float width,Colour c){if(b<=a)return;Path p;p.addCentredArc(84,84,70,70,0,a,b,true);g.setColour(c);g.strokePath(p,PathStrokeType(width,PathStrokeType::curved,PathStrokeType::rounded));};
        const auto angle=start+std::clamp(pos,0.0f,1.0f)*(end-start);
        arc(start,end,6,colour(0x17222B));arc(start,angle,10,colour(0x83D8D8).withAlpha(.10f));arc(start,angle,5.3f,colour(0x92E1E1));
        for(int i=0;i<=12;++i){const auto a=start+(end-start)*i/12.f;const bool major=i%3==0;
            g.setColour(sub.withAlpha(major?.65f:.28f));
            g.drawLine(84+std::sin(a)*(major?77:79),84-std::cos(a)*(major?77:79),84+std::sin(a)*82,84-std::cos(a)*82,major?1.4f:.8f);}
        const juce::Point<float> dot(84+70*std::sin(angle),84-70*std::cos(angle));
        for(float r:{7.0f,5.0f,3.7f}){g.setColour(cyan.withAlpha(r>6?.07f:r>4?.22f:1.0f));g.fillEllipse(dot.x-r,dot.y-r,2*r,2*r);}
        { Graphics::ScopedSaveState clip(g); Path glass;glass.addEllipse(ellipse(51));g.reduceClipRegion(glass);
          g.setColour(cyan);
          g.setFont(uiFont(10.0f));g.drawText(slider.getName()=="Retune Speed"?"ms":"%",45,105,78,14,Justification::centred); }
        if(slider.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(.45f));g.drawEllipse(ellipse(83),1);}
    }
};
class Chassis final : public Component {
public:
    Chassis():texture(Image::ARGB,854,504,true){
        // Fine, horizontally correlated satin brushing, not isotropic sandpaper.
        // One baked texture per editor; no random generation in paint or DSP.
        std::uint32_t seed=0x73a9b51u;
        const auto noise=[&]() noexcept {
            seed=seed*1664525u+1013904223u;
            return static_cast<float>((seed>>16)&65535u)*(2.f/65535.f)-1.f;
        };
        Image::BitmapData pixels(texture,Image::BitmapData::writeOnly);
        for(int y=0;y<texture.getHeight();++y){
            const float row=noise();float along=noise();
            for(int x=0;x<texture.getWidth();++x){
                along+=.08f*(noise()-along);
                const float v=.024f*row+.017f*along+.0015f*noise();
                pixels.setPixelColour(x,y,(v>=0.f?Colours::white:Colours::black).withAlpha(std::abs(v)));
            }
        }
        inputPath.preallocateSpace(static_cast<int>(PitchDisplay::capacity*10));
        gapPath.preallocateSpace(static_cast<int>(PitchDisplay::capacity*10));
        // One tiny cached optical sprite; no full-surface blur or animation shader.
        dotGlow=Image(Image::ARGB,20,20,true);
        Graphics dot(dotGlow);
        ColourGradient glow(cyan.withAlpha(.47f),10.f,10.f,cyan.withAlpha(0.f),20.f,10.f,true);
        glow.addColour(.38,colour(0x8de6df).withAlpha(.23f));
        dot.setGradientFill(glow);dot.fillEllipse(0.f,0.f,20.f,20.f);
        dot.setColour(colour(0xe4fff9));dot.fillEllipse(7.1f,7.1f,5.8f,5.8f);
        setInterceptsMouseClicks(false,false);setBufferedToImage(true);
    }
    void setSmart(bool value){smart=value;repaint();}
    void setMotion(bool value){if(motion!=value){motion=value;repaint();}}
    void setLive(bool value){live=value;repaint();}
    void setProfileControls(bool value){profileControls=value;repaint();}
    void setMeter(MeterFrame value,bool redraw=true){
        meter=value;history.push(value);
        if(redraw){
            rebuildPitchPaths();
            repaint(198,90,464,188);repaint(675,50,158,27);
        }
    }
    std::size_t displayedFrames()const noexcept{return history.size();}
    void paint(Graphics& g) override {
        const int height=smart?430:510;
        const int footer=smart?-80:0;
        const auto sx=getWidth()/860.f,sy=getHeight()/static_cast<float>(height);g.addTransform(AffineTransform::scale(sx,sy));
        auto plate=[&](juce::Rectangle<float> r,uint32_t top,uint32_t bottom,float rad){g.setGradientFill(ColourGradient(colour(top),0,r.getY(),colour(bottom),0,r.getBottom(),false));g.fillRoundedRectangle(r,rad);};
        // Square outer client area, native host titlebar owns window corners.
        g.fillAll(colour(smart?0x101419:0x151f26));
        ColourGradient shell(colour(smart?0x535b63:0x67727c),0,0,colour(smart?0x090c10:0x0e171e),0,static_cast<float>(height),false);
        shell.addColour(.06,colour(smart?0x262c32:0x303943));shell.addColour(.78,colour(smart?0x151a20:0x202a32));
        g.setGradientFill(shell);g.fillRect(0,0,860,height);
        ColourGradient body(colour(smart?0x30363d:0x414952),0,3,colour(smart?0x11161b:0x18232b),0,static_cast<float>(height-3),false);
        body.addColour(.13,colour(smart?0x242a30:0x303a43));body.addColour(.58,colour(smart?0x1a2026:0x242e37));
        g.setGradientFill(body);g.fillRect(3,3,854,height-6);
        g.setOpacity(smart?1.f:.44f);g.drawImageAt(texture,3,3);
        g.setColour(Colours::white.withAlpha(.14f));g.drawHorizontalLine(1,1,859);
        g.setColour(Colours::black.withAlpha(.40f));g.drawRect(0,0,860,height,1);
        g.setColour(colour(0x10191f));g.fillRoundedRectangle(4,4,852,35,4);
        const auto brushedInset=[&](juce::Rectangle<float> r,float radius,float opacity){
            Graphics::ScopedSaveState saved(g);
            Path clip;clip.addRoundedRectangle(r,radius);g.reduceClipRegion(clip);
            g.setOpacity(opacity);g.drawImageAt(texture,3,3);
        };
        plate({6,5,848,32},smart?0x343c44:0x58636d,smart?0x151a20:0x222c34,3);
        brushedInset({6,5,848,32},3,smart?.95f:.20f);
        if(smart){g.setColour(Colours::white.withAlpha(.12f));g.drawHorizontalLine(6,10,850);}
        g.setColour(colour(0x10191f));g.fillRoundedRectangle(8,85,844,204,7);
        plate({10,87,840,200},smart?0x292f36:0x343e47,smart?0x13181e:0x1a252d,6);
        brushedInset({10,87,840,200},6,smart?.85f:.16f);
        g.setColour(Colours::white.withAlpha(.09f));g.drawHorizontalLine(88,18,842);
        g.setColour(Colours::black.withAlpha(.28f));g.fillRoundedRectangle(198,93,464,188,9);
        g.setColour(colour(0x050b0f));g.fillRoundedRectangle(196,88,468,192,11);
        plate({198,90,464,188},0x0a1116,0x52616a,9);
        plate({202,94,456,180},0x17313a,0x09171e,7);
        g.setColour(Colours::white.withAlpha(.10f));g.drawRoundedRectangle(202,94,456,180,7,.8f);
        if(smart){
            plate({16,302,828,59},0x10151a,0x1b2229,5);
            g.setColour(Colours::white.withAlpha(.09f));g.drawHorizontalLine(303,21,839);
        }else{
        plate({343,294,175,24},0x111a22,0x1c2730,5);
        if(motion){
            plate({16,324,174,117},0x18232d,0x101a23,6);
            plate({198,326,462,115},0x142631,0x101b25,7);
            plate({666,326,178,115},0x1d2b35,0x16222c,6);
        }else{
            for(int i=0;i<7;++i){
                const float x=16.f+119.f*i;
                g.setColour(Colours::black.withAlpha(.25f));g.fillRoundedRectangle(x,327,110,44,4);
                plate({x,325,110,44},0x505b65,0x26323b,4);
                g.setColour(Colours::white.withAlpha(.13f));g.drawHorizontalLine(326,x+4,x+106);
                g.setColour(Colours::black.withAlpha(.35f));g.drawRoundedRectangle(x,325,110,44,4,.7f);
            }
            plate({16,376,828,65},0x18232d,0x101b24,7);
        }
        }
        g.setColour(colour(0x060d12));g.fillRoundedRectangle(RegisterLayout::trayX,static_cast<float>(448+footer),RegisterLayout::trayWidth,49,5);
        plate({static_cast<float>(RegisterLayout::trayX+2),static_cast<float>(450+footer),static_cast<float>(RegisterLayout::trayWidth-4),47},0x101c24,0x293943,3);
        // No simulated signal levels in an offline editor.
        plate({675,54,157,5},0x111a22,0x111a22,2);
        plate({675,72,157,5},0x111a22,0x111a22,2);
        g.setColour(sub);g.setFont(uiFont(9.f));
        g.drawText("IN",650,50,22,12,Justification::centredRight);
        g.drawText("OUT",646,68,26,12,Justification::centredRight);
        g.setColour(colour(0xe0e8ed));g.setFont(uiFont(16.f));g.drawText(smart?"RappSon Smart":"RappSon",18,9,130,23,Justification::centredLeft);
        g.setColour(sub);g.setFont(uiFont(9.f));
        g.drawText(live?(meter.active?(meter.limited?"LIMIT":meter.voiced?(meter.note>=0&&meter.note<=127?"LOCKED":"TRACKING"):meter.input>.001f?"NO LOCK":"WAITING"):"STANDBY"):"OFFLINE",570,103,75,13,Justification::centredRight);
        g.drawText(meter.voiced?"IN "+String(meter.hz,1)+" Hz":"IN -- Hz",216,240,100,15,Justification::centredLeft);
        g.drawText(meter.voiced&&meter.note>=0&&meter.note<=127&&meter.correctionEnabled?"CMD "+String(meter.correction,0)+" ct":"CMD -- ct",555,240,90,15,Justification::centredRight);
        g.setFont(uiFont(10.f));g.drawText("TARGET NOTE",216,103,100,15,Justification::centredLeft);
        g.setColour(cyan);g.setFont(uiFont(36.f));g.drawText(meter.voiced&&meter.note>=0&&meter.note<=127?noteNames()[meter.note%12]+String(meter.note/12-1):glyph(0x2014),216,136,125,56,Justification::centredLeft);
        g.setFont(uiFont(9.f));g.setColour(sub);g.drawText("INPUT PITCH",352,112,120,13,Justification::centredLeft);
        drawPitchHistory(g);
        g.setFont(uiFont(9.f));g.setColour(sub);
        if(!profileControls)g.drawText(live?"VOCAL EFX": "PREVIEW / NO DSP",16,470+footer,140,20,Justification::centredLeft);
        g.setColour(cyan);g.fillEllipse(610.f,static_cast<float>(501+footer),4.f,4.f);g.setColour(sub);g.drawText("TARGET NOTE",618,497+footer,104,12,Justification::centredLeft);
        g.setColour(colour(0xffd49a));g.fillEllipse(746.f,static_cast<float>(501+footer),4.f,4.f);g.setColour(sub);g.drawText("INPUT NOTE",754,497+footer,88,12,Justification::centredLeft);
        if(live){
            const auto width=[](float peak){return 157.f*std::clamp((20.f*std::log10(std::max(.001f,peak))+60.f)/60.f,0.f,1.f);};
            g.setColour(colour(0x8edbd1));g.fillRoundedRectangle(675.f,54.f,width(meter.input),5.f,2.f);
            g.setColour(meter.output>1.f?colour(0xf6b18a):colour(0x8edbd1));g.fillRoundedRectangle(675.f,72.f,width(meter.output),5.f,2.f);
        }
    }
private:
    static constexpr float plotX=352.f,plotY=128.f,plotW=290.f,plotH=106.f;
    float pitchY(float p)const noexcept {
        return plotY+plotH-8.f-(plotH-16.f)*std::clamp((p-history.low())/(history.high()-history.low()),0.f,1.f);
    }
    void rebuildPitchPaths(){
        inputPath.clear();gapPath.clear();dotCount=0;
        using T=PitchDisplay::Trace;
        const auto xFor=[&](std::size_t i){return plotX+8.f+(plotW-16.f)*static_cast<float>(PitchDisplay::capacity-history.size()+i)/static_cast<float>(PitchDisplay::capacity-1);};
        const auto addDot=[&](std::size_t i){
            if(dotCount<dots.size())dots[dotCount++]={xFor(i),pitchY(history.at(i).input)};
        };
        std::size_t previous=history.size();
        for(std::size_t i=0;i<history.size();++i){
            if(!history.valid(i,T::input))continue;
            const float x=xFor(i),y=pitchY(history.at(i).input);
            if(previous<history.size()&&i==previous+1){
                const float x0=xFor(previous),third=(x-x0)/3.f;
                const auto c=history.curve(previous,T::input);
                inputPath.cubicTo(x0+third,pitchY(c.c1),x-third,pitchY(c.c2),x,y);
            }else{
                if(previous<history.size()&&history.bridgeEnd(previous)==i){
                    const float x0=xFor(previous),y0=pitchY(history.at(previous).input),third=(x-x0)/3.f;
                    gapPath.startNewSubPath(x0,y0);gapPath.cubicTo(x0+third,y0,x-third,y,x,y);
                }else addDot(i); // actual voiced onset / isolated detected F0
                inputPath.startNewSubPath(x,y);
            }
            previous=i;
        }
        if(previous<history.size()&&previous+1==history.size()&&
           (dotCount==0||dots[dotCount-1].x!=xFor(previous)))addDot(previous);
    }
    void drawPitchHistory(Graphics& g)const{
        const juce::Rectangle<float> graph(plotX,plotY,plotW,plotH);
        g.setColour(colour(0x06151b).withAlpha(.48f));g.fillRoundedRectangle(graph,3);
        Graphics::ScopedSaveState clipped(g);g.reduceClipRegion(graph.toNearestInt());
        // Exactly one input-pitch contour. Inferred short gaps are dimmed;
        // true unvoiced intervals remain blank. No command/target/grid traces.
        const PathStrokeType stroke(2.5f,PathStrokeType::curved,PathStrokeType::rounded);
        g.setColour(cyan.withAlpha(.37f));g.strokePath(gapPath,stroke);
        g.setColour(cyan);g.strokePath(inputPath,stroke);
        for(std::size_t i=0;i<dotCount;++i)
            g.drawImageTransformed(dotGlow,AffineTransform::translation(dots[i].x-10.f,dots[i].y-10.f));
        g.setColour(sub);g.setFont(uiFont(9.f));
        // Draw label outside the plot clip in the main chassis paint.
    }
    bool motion=false,live=false,profileControls=false,smart=false;MeterFrame meter{};
    Image texture;
    PitchDisplay history;
    Path inputPath,gapPath;
    Image dotGlow;std::array<juce::Point<float>,PitchDisplay::capacity> dots{};std::size_t dotCount=0;
};
class Editor final : public Component,private Timer {
public:
    explicit Editor(ParameterPort& p,PresetFiles* files=nullptr,const MeterMailbox* meters=nullptr,
                    const ProfileSelection* profiles=nullptr,std::function<void(unsigned)> requestProfile={},bool smart=false,bool native=false):
        vm(p),storage(files),otherBank(p.capture()),meterSource(meters),profiles_(profiles),requestProfile_(std::move(requestProfile)),smart_(smart),native_(native) {
        chassis.setSmart(smart_);chassis.setLive(meters!=nullptr);
        owned.reserve(124);placements.reserve(124);bindings.reserve(84);efx.reserve(48);motion.reserve(24);
        setLookAndFeel(&look);setOpaque(true);addAndMakeVisible(canvas);canvas.addAndMakeVisible(chassis);
        if(smart_){
            headerDrag.setComponentID("smart.window.drag");
            headerDrag.setMouseCursor(MouseCursor::DraggingHandCursor);
            canvas.addAndMakeVisible(headerDrag);placements.push_back({&headerDrag,{4,4,852,35}});
            headerDrag.addMouseListener(this,false);
        }
        buildPresetHeader();
        label("INPUT TYPE",16,43,120);label("KEY",144,43,56);label("SCALE",208,43,87);
        combo(Param::input,{"Soprano","Alto-Tenor","Low Male","Instrument","Bass Instrument"},{16,55,120,22});
        combo(Param::key,noteNames(),{144,55,56,22});
        combo(Param::scale,{"Major","Minor","Chromatic","Pentatonic","Minor Pentatonic"},{208,55,87,22});
        if(smart_){
            button(Param::tune,"TUNE",{307,55,74,23});button(Param::formant,"FORMANT",{389,55,92,23});
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
            if(native_){
                label("KEY SOURCE",498,43,140);
                guideButton_=&action("Manual",{498,55,135,22},[this]{chooseNativeSource();});
                guideButton_->setComponentID("native.rappson.music.source");guideButton_->setEnabled(false);
                guideStatus_=&label("",216,202,130);guideStatus_->setFont(uiFont(9.f));
                chordStatus_=&label("",216,216,130);chordStatus_->setFont(uiFont(10.f));
            }else
#endif
                label("ADAPTIVE VOCAL",498,60,143);
        }else{
            button(Param::learn,"LEARN",{307,55,54,23});button(Param::tune,"TUNE",{367,55,54,23});
            button(Param::formant,"FORMANT",{427,55,73,23});label("TRIGGER",516,43,70);
            combo(Param::trigger,{"AUTO","MIDI","MANUAL"},{516,55,74,23});button(Param::play,"PLAY",{596,55,48,23});
        }
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
        if(native_){
            auto key=std::make_unique<armix::ui::FxCaptionPowerControl>("RappSon FX power");
            nativePower_=key.get();nativePower_->setComponentID("native.rappson.power");
            nativePower_->onClick=[this]{
                if(writePower_&&readPower_){const int state=readPower_();if(state>=0&&state<2)writePower_(state==0);}
                syncNativeControls();
            };
            canvas.addAndMakeVisible(*nativePower_);
            placements.push_back({nativePower_,{795,9,24,24}});
            owned.push_back(std::move(key));
        }else
#endif
            button(Param::bypass,"BYPASS",{745,9,66,23});
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
        if(nativePower_)nativePower_->setEnabled(false);
#endif
        if(smart_){
            auto close=std::make_unique<armix::ui::FloatingCloseButton>("Close RappSon Smart editor");
            closeButton_=close.get();closeButton_->setComponentID("smart.window.close");
            closeButton_->onClick=[this]{
                if(native_){
                    if(auto* window=findParentComponentOfClass<DocumentWindow>()){
                        Component::SafePointer<DocumentWindow> safe(window);
                        MessageManager::callAsync([safe]{if(safe!=nullptr)safe->closeButtonPressed();});
                    }
                }else hostChrome::requestClose(*this);
            };
            constexpr int closeSize=armix::ui::FloatingCloseButton::extent;
            canvas.addChildComponent(*closeButton_);
            placements.push_back({closeButton_,{835-closeSize/2,21-closeSize/2,closeSize,closeSize}});
            owned.push_back(std::move(close));
        }
        label("RETUNE SPEED",16,90,168,true);label("HUMANIZE",676,90,168,true);
        slider(Param::retune,"Retune Speed",{16,108,168,168},true);slider(Param::humanize,"Humanize",{676,108,168,168},true);
        label("OUTPUT",34,277,48);slider(Param::output,"Output",{80,274,88,17},false);
        label("MIX",694,277,35);slider(Param::mix,"Mix",{729,274,103,17},false);
        if(!smart_){
        textButton(efxTab,"EFX",{343,296,86,23});textButton(motionTab,"MOTION",{430,296,86,23});efxTab.setComponentID("workspace.efx");motionTab.setComponentID("workspace.motion");
        efxTab.onClick=[this]{showMotion(false);};motionTab.onClick=[this]{showMotion(true);};
        buildFxWorkspace();
        for(unsigned i=0;i<8;++i){
            auto& step=slider(offset(Param::step0,i),"Motion Step "+String(i+1),{207+56*static_cast<int>(i),331,50,82},false,true);
            step.getProperties().set("optical","motion");step.setTextBoxStyle(Slider::TextBoxAbove,false,44,18);
            motion.push_back(&step);motion.push_back(&label(String(i+1),207+56*static_cast<int>(i),421,50,true));
        }
        motion.push_back(&combo(Param::rate,{"1/2","1/4","1/8","1/16","1/32"},{674,347,72,24}));
        motion.push_back(&slider(Param::gate,"Gate",{752,347,73,24},false));
        motion.push_back(&slider(Param::motionMix,"Motion Mix",{674,392,72,24},false));
        motion.push_back(&button(Param::sync,"SYNC",{752,392,73,24}));motion.push_back(&button(Param::scaleLock,"SCALE LOCK",{674,420,151,20}));
        motion.push_back(&label("PATTERN",26,332,140));
        patternLabel=&label("Trap Octave",26,348,146);patternLabel->setColour(Label::textColourId,colour(0xe2eaf0));patternLabel->setFont(uiFont(13.f));motion.push_back(patternLabel);
        motion.push_back(&action("<",{26,373,29,24},[this]{changePattern(-1);}));
        auto& patternNext=action(">",{59,373,29,24},[this]{changePattern(1);});patternNext.setComponentID("motion.pattern.next");motion.push_back(&patternNext);
        motion.push_back(&button(Param::play,"PLAY",{95,373,83,24}));motion.push_back(&button(Param::motionLoop,"LOOP",{26,410,55,20}));
        motion.push_back(&label("RATE",674,332,72,true));motion.push_back(&label("GATE",752,332,73,true));motion.push_back(&label("MIX",674,377,72,true));
        }else{
            label("VOCAL CHARACTER",28,309,135);
            const auto style=[&](const char* name,int x,unsigned presetIndex){
                auto& b=action(name,{x,325,112,24},[this,presetIndex]{
                    if(vm.auditioning())vm.commitAudition();
                    auto next=vm.capture();const auto style=smartFactoryPreset(presetIndex);
                    next[index(Param::retune)]=style[index(Param::retune)];next[index(Param::humanize)]=style[index(Param::humanize)];
                    vm.finishAll();vm.replace(next);refresh();
                });b.setComponentID("smart.style."+String(presetIndex));
                b.setTooltip("Set Retune and Humanize only; keeps key, scale, formant and mix.");
            };
            style("HARD",171,1);style("FREESTYLE",291,0);style("NATURAL",411,2);
            label("RETUNE + HUMANIZE",552,313,245);
            label("Adaptive note transitions / single vocal voice",552,331,285);
        }
        const int footer=smart_?-80:0;
        const auto& notes=noteNames();
        constexpr int whiteNotes[]{0,2,4,5,7,9,11};
        constexpr int blackNotes[]{1,3,6,8,10}, slots[]{1,2,4,5,6};
        const auto key=[&](int octave,int pc,bool black,juce::Rectangle<int> bounds){
            const auto id=offset(Param::note0,static_cast<unsigned>(pc));
            auto& b=button(id,notes[pc],bounds);
            // Keep all twelve original control IDs on the upper octave.
            // Lower duplicates share the same canonical param, never a second mask.
            if(octave==0)b.setComponentID("register.lower."+b.getComponentID());
            b.getProperties().set("optical",black?"black":"white");
            piano[static_cast<std::size_t>(12*octave+pc)]=&b;
        };
        using K=RegisterLayout;
        for(int oct=0;oct<2;++oct)for(int i=0;i<7;++i){
            const int n=oct*7+i,x=K::boundary(n);
            key(oct,whiteNotes[i],false,{x,K::keyY+footer,K::boundary(n+1)-x,K::whiteHeight});
        }
        for(int oct=0;oct<2;++oct)for(int i=0;i<5;++i)
            key(oct,blackNotes[i],true,{K::boundary(oct*7+slots[i])-K::blackWidth/2,K::keyY+footer,K::blackWidth,K::blackHeight});
        refreshRegisterLabels();
        if(profiles_&&requestProfile_){
            chassis.setProfileControls(true);
            auto& choice=own<ComboBox>({16,452+footer,140,22});profileChoice_=&choice;
            choice.setComponentID("session.profile");
            for(unsigned i=0;i<sessionProfileNames.size();++i)if((!native_||i==1)&&(!smart_||validSmartProfile(i)))choice.addItem(sessionProfileNames[i],static_cast<int>(i+1));
            if(native_)choice.setEnabled(false);
            choice.setTooltip("DSP latency / quality. Applies when the host reinitializes audio. Fast12 supports estimated F0 >=160 Hz.");
            choice.onChange=[this]{if(profileChoice_->getSelectedId()>0)requestProfile_(static_cast<unsigned>(profileChoice_->getSelectedId()-1));syncProfile();};
            profileStatus_=&label("",16,478+footer,140);
            profileStatus_->setComponentID("session.profile.status");
            syncProfile();
        }
        if(!smart_)showMotion(false);
        setSize(860,smart_?430:510);refresh();syncFxMaster();startTimerHz(30);
    }
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
    struct MusicSource{std::uint64_t id=0,epoch=0,revision=0;String name;};
    void bindNativeMusicSources(std::function<std::vector<MusicSource>()> list,std::function<bool(const MusicSource&)> select){
        listSources_=std::move(list);selectSource_=std::move(select);
        if(guideButton_)guideButton_->setEnabled(bool(listSources_)&&bool(selectSource_));
        if(readSource_&&listSources_){const auto current=readSource_();for(const auto& s:listSources_())if(s.id==current){sourceName_=s.name;namedSource_=current;break;}}
        syncNativeControls();
    }
    void bindNativeGuideReadback(std::function<NativeGuideReadback()> guide,std::function<std::uint64_t()> source){
        readGuide_=std::move(guide);readSource_=std::move(source);
    }
    void bindNativePower(std::function<bool(bool)> write,std::function<int()> read){
        writePower_=std::move(write);readPower_=std::move(read);syncNativeControls();
    }
#endif
    ~Editor() override {
        headerDrag.removeMouseListener(this);
        stopTimer();
        for(auto& w:fxWidgets)if(w.handle){w.handle->ghost=nullptr;w.handle->preview=nullptr;w.handle->move=nullptr;}
        if(pad){pad->changed=nullptr;pad->endDrag();}
        efxTab.onClick=nullptr;motionTab.onClick=nullptr;
        for(auto& c:owned){
            if(auto* s=dynamic_cast<Slider*>(c.get())){s->onValueChange=nullptr;s->onDragStart=nullptr;s->onDragEnd=nullptr;}
            if(auto* b=dynamic_cast<Button*>(c.get()))b->onClick=nullptr;
            if(auto* box=dynamic_cast<ComboBox*>(c.get()))box->onChange=nullptr;
        }
        vm.finishAll();if(vm.auditioning())vm.cancelAudition();
        bindings.clear();placements.clear();efx.clear();motion.clear();dialControls.clear();
        for(auto& c:owned)c->setLookAndFeel(nullptr);
        owned.clear();setLookAndFeel(nullptr);
    }
    void paint(Graphics& g) override {g.fillAll(colour(smart_?0x101419:0x101820));}
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
    void paintOverChildren(Graphics& g) override {
        if(!native_)return;
        juce::Graphics::ScopedSaveState clip(g);
        g.addTransform(canvas.getTransform());
        armix::ui::paintBuiltInFxBypass(g,canvas.getLocalBounds(),39,
            armix::ui::builtInFxBypass(shownPower_>=0,shownPower_==1,shownPower_==2,false));
    }
#endif
    void resized() override {
        const int height=smart_?430:510;
        const float scale=std::min(getWidth()/860.f,getHeight()/static_cast<float>(height));
        if(scale<=0)return;
        canvas.setBounds(0,0,860,height);
        canvas.setTransform(AffineTransform::scale(scale).translated((getWidth()-860*scale)*.5f,(getHeight()-height*scale)*.5f));
        chassis.setBounds(0,0,860,height);
        for(const auto& a:placements)a.first->setBounds(a.second);
    }
    Component* control(const String& id) const {return canvas.findChildWithID(id);}
    // Message-thread host sync entry; also used by native regression tests.
    void synchronizeFromModel(){refresh();}
    // Same message-thread update used by live timer and component regression.
    void presentMeter(MeterFrame next){
        chassis.setMeter(next);
        const bool voiced=next.active&&next.voiced&&std::isfinite(next.hz)&&next.hz>0;
        const int input=inputDisplay_.update(voiced?PitchRegister::midi(next.hz):-1,next.active);
        const int target=targetDisplay_.update(voiced&&next.note>=0&&next.note<=127?next.note:-1,next.active);
        if(register_.follow(target>=0?target:input)){
            refreshRegisterLabels();
            // Never leave a light at its old absolute pitch after a bank shift.
            for(auto* b:piano)if(b){auto& p=b->getProperties();p.set("inputLight",0.f);p.set("targetLight",0.f);b->repaint();}
        }
        for(int n=0;n<PitchRegister::keys;++n)if(auto* b=piano[static_cast<std::size_t>(n)]){
            const bool a=register_.slot(input)==n,t=register_.slot(target)==n;
            auto& props=b->getProperties();
            const auto approach=[&](const char* id,bool on){
                const float old=static_cast<float>(props.getWithDefault(id,0.f));
                float value=next.active?old+(on?1.f-old:-old)*(on?.72f:.38f):0.f;
                if(value<.012f)value=0.f;if(value>.988f)value=1.f;
                props.set(id,value);return std::abs(value-old)>.001f;
            };
            const bool changedInput=approach("inputLight",a),changedTarget=approach("targetLight",t);
            const bool changed=static_cast<bool>(props.getWithDefault("liveInput",false))!=a||static_cast<bool>(props.getWithDefault("liveTarget",false))!=t;
            if(changed){props.set("liveInput",a);props.set("liveTarget",t);}
            if(changed||changedInput||changedTarget)b->repaint();
        }
    }
    std::size_t displayedMeterFrames()const noexcept{return chassis.displayedFrames();}
    int displayedRegisterBase()const noexcept{return register_.base();}
    void removeCreative(unsigned algorithm){applyTopology(removeFx(static_cast<unsigned>(vm.value(Param::fxOrder)),algorithm));}
    void installCreative(unsigned slot,unsigned algorithm){applyTopology(replaceFx(static_cast<unsigned>(vm.value(Param::fxOrder)),slot,algorithm));}
private:
    void refreshRegisterLabels(){
        const auto& names=noteNames();
        for(int i=0;i<PitchRegister::keys;++i)if(auto* b=piano[static_cast<std::size_t>(i)]){
            const int midi=register_.base()+i;const auto name=names[i%12]+String(midi/12-1);
            b->setButtonText(i%12==0?name:names[i%12]);
            b->setTooltip(name+" / Toggle pitch class across all octaves");
            b->setEnabled(midi<=127);
        }
    }
    struct Binding { Param id;std::function<void(float)> update; };
    template<class T> T& own(juce::Rectangle<int> r) {
        auto item=std::make_unique<T>();auto& c=*item;canvas.addAndMakeVisible(c);placements.push_back({&c,r});owned.push_back(std::move(item));return c;
    }
    Label& label(String s,int x,int y,int w,bool centre=false) {
        auto& l=own<Label>({x,y,w,13});l.setText(s,dontSendNotification);l.setFont(uiFont(10.f));l.setColour(Label::textColourId,sub);
        l.setJustificationType(centre?Justification::centred:Justification::centredLeft);l.setInterceptsMouseClicks(false,false);return l;
    }
    void textButton(TextButton& b,String s,juce::Rectangle<int> r){canvas.addAndMakeVisible(b);b.setButtonText(s);placements.push_back({&b,r});}
    TextButton& button(Param id,String text,juce::Rectangle<int> r) {
        auto& b=own<TextButton>(r);b.setButtonText(text);b.setComponentID(String::fromUTF8(parameterId(id).data(),static_cast<int>(parameterId(id).size())));b.setClickingTogglesState(true);b.setToggleState(vm.value(id)>0,dontSendNotification);
        b.onClick=[this,id,&b]{vm.edit(id,b.getToggleState()?1.f:0.f);refresh();};
        bindings.push_back({id,[&b](float v){b.setToggleState(v>0,dontSendNotification);}});return b;
    }
    ComboBox& combo(Param id,StringArray items,juce::Rectangle<int> r) {
        auto& c=own<ComboBox>(r);c.setComponentID(String::fromUTF8(parameterId(id).data(),static_cast<int>(parameterId(id).size())));c.addItemList(items,1);c.setSelectedId(1+roundToInt(vm.value(id)),dontSendNotification);
        c.onChange=[this,id,&c]{if(c.getSelectedId()>0){vm.edit(id,static_cast<float>(c.getSelectedId()-1));refresh();}};
        bindings.push_back({id,[&c](float v){c.setSelectedId(1+roundToInt(v),dontSendNotification);}});return c;
    }
    Slider& slider(Param id,String name,juce::Rectangle<int> r,bool rotary,bool vertical=false) {
        auto& s=own<Slider>(r);s.setName(name);s.setComponentID(String::fromUTF8(parameterId(id).data(),static_cast<int>(parameterId(id).size())));auto limits=range(id);s.setRange(limits.lo,limits.hi,limits.step);
        s.setSliderStyle(rotary?Slider::RotaryVerticalDrag:vertical?Slider::LinearVertical:Slider::LinearHorizontal);
        if(rotary){
            s.setRotaryParameters(MathConstants<float>::pi*1.25f,MathConstants<float>::pi*2.75f,true);
            s.textFromValueFunction=[](double v){return String(roundToInt(v)).paddedLeft('0',2);};
            s.valueFromTextFunction=[&s](const String& input){
                const auto t=input.trim();if(t.isEmpty()||t.length()>3||!t.containsOnly("0123456789"))return s.getValue();
                return static_cast<double>(t.getIntValue());
            };
            s.setTextBoxStyle(Slider::TextBoxAbove,false,78,32);
            s.setVelocityModeParameters(.35,1,0.0,true,ModifierKeys::shiftModifier);
        }
        else s.setTextBoxStyle(vertical?Slider::TextBoxBelow:Slider::TextBoxRight,false,vertical?40:42,17);
        s.setDoubleClickReturnValue(true,limits.initial);s.setValue(vm.value(id),dontSendNotification);
        s.setScrollWheelEnabled(false);s.setTooltip(name);s.setWantsKeyboardFocus(true);
        s.onDragStart=[this,id]{vm.begin(id);};
        s.onDragEnd=[this,id]{vm.end(id);refresh();};
        s.onValueChange=[this,id,&s]{vm.edit(id,static_cast<float>(s.getValue()));refresh();};
        bindings.push_back({id,[&s](float v){if(!s.hasKeyboardFocus(true)||!hasTextEditor(s)){if(std::abs(s.getValue()-v)>0.0001)s.setValue(v,dontSendNotification);}}});
        if(rotary)dialControls.push_back({id,&s});
        return s;
    }
    static bool hasTextEditor(Component& c){
        if(auto* l=dynamic_cast<Label*>(&c))return l->isBeingEdited();
        for(int i=0;i<c.getNumChildComponents();++i)if(hasTextEditor(*c.getChildComponent(i)))return true;
        return false;
    }
    void place(Component* c,juce::Rectangle<int> r){
        if(!c)return;
        for(auto& a:placements)if(a.first==c){a.second=r;c->setBounds(r);return;}
    }
    TextButton& action(String text,juce::Rectangle<int> r,std::function<void()> callback){
        auto& b=own<TextButton>(r);b.setButtonText(text);b.onClick=std::move(callback);return b;
    }
    void buildPresetHeader(){
        for(unsigned i=0;i<factoryBank.size();++i)factoryBank[i]=smart_?smartFactoryPreset(i):factoryPreset(i);
        auto& c=own<ComboBox>({279,9,302,24});preset=&c;c.setComponentID("preset.browser");
        c.setTextWhenNothingSelected("Custom");
        for(unsigned i=0;i<factoryBank.size();++i)c.addItem(uiText(smart_?smartFactoryNames[i]:factoryNames[i]),static_cast<int>(i+1));
        for(unsigned i=0;i<userBank.size();++i){
            userValid[i]=storage&&storage->loadUser(i,userBank[i])&&(!smart_||validSmartSnapshot(userBank[i]));
            c.addItem("User "+String(i+1),static_cast<int>(i+6));c.setItemEnabled(static_cast<int>(i+6),userValid[i]);
        }
        c.setEnabled(vm.canRestore());c.onChange=[this]{selectPreset(preset->getSelectedId());};
        auto& prev=action("<",{244,9,31,24},[this]{relativePreset(-1);});prev.setEnabled(vm.canRestore());
        auto& next=action(">",{585,9,31,24},[this]{relativePreset(1);});next.setEnabled(vm.canRestore());
        compareButton=&action("A/B",{620,9,37,24},[this]{swapBank();});compareButton->setEnabled(vm.canRestore());
        compareButton->setComponentID("preset.compare");
        auto& save=action("SAVE",{661,9,37,24},[this]{saveMenu();});saveButton=&save;save.setEnabled(vm.canRestore()&&storage);save.setComponentID("preset.save");
        applyButton=&action("KEEP",{151,9,42,24},[this]{if(pad)pad->endDrag();vm.commitAudition();refresh();});applyButton->setComponentID("preset.keep");
        cancelButton=&action("CANCEL",{195,9,46,24},[this]{if(pad)pad->endDrag();vm.cancelAudition();refresh();});cancelButton->setComponentID("preset.cancel");
        applyButton->setVisible(false);cancelButton->setVisible(false);
        undoButton=&action("UNDO",{702,9,40,24},[this]{if(pad)pad->endDrag();vm.undo();refresh();});undoButton->setComponentID("preset.undo");
        syncPreset();
    }
    void selectPreset(int id){
        if(pad)pad->endDrag();
        if(id>=1&&id<=5)vm.audition(factoryBank[static_cast<unsigned>(id-1)]);
        else if(id>=6&&id<=9&&userValid[static_cast<unsigned>(id-6)])vm.audition(userBank[static_cast<unsigned>(id-6)]);
        refresh();syncPreset();
    }
    void relativePreset(int dir){
        int id=preset->getSelectedId();
        for(int i=0;i<9;++i){id=(id-1+dir+9)%9+1;if(id<=5||userValid[static_cast<unsigned>(id-6)]){selectPreset(id);return;}}
    }
    void syncPreset(){
        if(!preset)return;
        auto s=soundSnapshot(vm.capture());int selected=0;
        for(unsigned i=0;i<userBank.size();++i)if(userValid[i]&&soundSnapshot(userBank[i])==s){selected=static_cast<int>(i+6);break;}
        if(!selected)for(unsigned i=0;i<factoryBank.size();++i)if(soundSnapshot(factoryBank[i])==s){selected=static_cast<int>(i+1);break;}
        preset->setSelectedId(selected,dontSendNotification);
    }
    void swapBank(){
        if(vm.auditioning())return;
        if(pad)pad->endDrag();
        vm.finishAll();const auto current=vm.capture();
        if(vm.replace(otherBank)){otherBank=current;bankB=!bankB;compareButton->setButtonText(bankB?"B":"A");refresh();}
    }
    void saveMenu(){
        if(!storage||vm.auditioning())return;
        PopupMenu menu;
        for(unsigned i=0;i<userBank.size();++i)menu.addItem(static_cast<int>(i+1),"Save to User "+String(i+1)+(userValid[i]?" (replace)":""));
        auto safe=Component::SafePointer<Editor>(this);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(control("preset.save")),[safe](int id){if(safe&&id>=1&&id<=4)safe->saveUser(static_cast<unsigned>(id-1));});
    }
    void saveUser(unsigned i){
        if(!storage||vm.auditioning()||i>=userBank.size())return;
        if(pad)pad->endDrag();
        vm.finishAll();auto s=soundSnapshot(vm.capture());
        if(storage->saveUser(i,s)){
            userBank[i]=s;userValid[i]=true;preset->setItemEnabled(static_cast<int>(i+6),true);syncPreset();
        }else AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"RappSon","Could not save preset. Previous file is unchanged.","OK",this);
    }
    void buildFxWorkspace(){
        for(unsigned i=0;i<fxWidgets.size();++i){
            auto& w=fxWidgets[i];
            w.select=&action(uiText(fxSpecs[i].name),{},[this,i]{if(pad)pad->endDrag();vm.edit(Param::fxSelected,static_cast<float>(i));refresh();});
            w.select->setComponentID("fx.select."+String(i));efx.push_back(w.select);
            w.select->getProperties().set("optical","fxname");
            w.power=&button(offset(Param::fx0,i),"",{});w.power->getProperties().set("optical","led");w.power->setName("Enable "+uiText(fxSpecs[i].name));w.power->setTooltip(w.power->getName());efx.push_back(w.power);
            if(i>=3){
                w.mix=&slider(offset(Param::mix0,i-3),"FX Mix",{},false);efx.push_back(w.mix);
                w.handle=&own<FxDragHandle>({});w.handle->setComponentID("fx.drag."+String(i-3));efx.push_back(w.handle);
                w.handle->move=[this,i](int to){moveCreative(i-3,to);};
                w.handle->relativeMove=[this,i](int delta){
                    auto order=decodeOrder(static_cast<unsigned>(vm.value(Param::fxOrder)));
                    const int from=static_cast<int>(std::find(order.begin(),order.end(),i-3)-order.begin());
                    moveCreative(i-3,std::clamp(from+delta,0,3));
                };
                w.handle->preview=[this](int to){showInsertion(to);};
                w.handle->ghost=[this,i](juce::Point<int> delta,bool active){showDragGhost(i,delta,active);};
                w.menu=&action("x",{},[this,i]{openFxMenu(i-3);});w.menu->getProperties().set("optical","fxmenu");w.menu->setComponentID("fx.menu."+String(i-3));w.menu->setTooltip("Remove or replace effect");efx.push_back(w.menu);
            }
        }
        // Label overlay is a narrow optical insertion marker, non-interactive.
        auto& line=own<Label>({});line.setColour(Label::backgroundColourId,cyan);line.setInterceptsMouseClicks(false,false);line.setVisible(false);
        insertion=&line;
        dragGhost.setComponentID("fx.drag.ghost");dragGhost.setInterceptsMouseClicks(false,false);dragGhost.setAlpha(.94f);
        canvas.addChildComponent(dragGhost);
        auto p=std::make_unique<FxPad>(vm);pad=p.get();canvas.addAndMakeVisible(*pad);
        placements.push_back({pad,{280,386,264,48}});owned.push_back(std::move(p));efx.push_back(pad);
        pad->changed=[this]{refresh();};
        fxTitle=&label("PITCH & THROAT",28,385,150);efx.push_back(fxTitle);
        fxXName=&label("PITCH",194,386,76);efx.push_back(fxXName);
        fxXValue=&label("0 st",194,406,76);efx.push_back(fxXValue);
        fxYName=&label("THROAT",557,386,110);efx.push_back(fxYName);
        fxYValue=&label("100%",557,406,110);efx.push_back(fxYValue);
        fxXValue->setColour(Label::textColourId,cyan);fxYValue->setColour(Label::textColourId,cyan);
        efx.push_back(&button(Param::solo,"SOLO",{28,407,55,23}));
        fxMaster=&button(Param::fxOn,"FX ON",{762,397,62,24});efx.push_back(fxMaster);
        fxMaster->setTooltip("Creative effects master. OFF = clean tuning; individual settings are retained.");
        layoutFx();pad->sync();updateFxReadout();
    }
    void moveCreative(unsigned algorithm,int to){
        if(to<0||to>=4)return;
        if(pad)pad->endDrag();
        auto order=decodeOrder(static_cast<unsigned>(vm.value(Param::fxOrder)));
        const auto it=std::find(order.begin(),order.end(),algorithm);
        if(it==order.end())return;
        const auto from=static_cast<unsigned>(it-order.begin());
        const auto topology=static_cast<unsigned>(vm.value(Param::fxOrder));
        vm.edit(Param::fxOrder,static_cast<float>(withFxOrder(topology,moveFx(order,from,static_cast<unsigned>(to)))));refresh();
    }
    void openFxMenu(unsigned algorithm){
        if(pad)pad->endDrag();
        const auto t=static_cast<unsigned>(vm.value(Param::fxOrder));
        const auto order=decodeOrder(t);
        const unsigned slot=static_cast<unsigned>(std::find(order.begin(),order.end(),algorithm)-order.begin());
        if(slot>=4)return;
        PopupMenu menu;menu.addItem(1,"Remove",fxPresent(t,algorithm));
        menu.addSeparator();
        for(unsigned i=0;i<4;++i)menu.addItem(static_cast<int>(i+2),
            String(fxPresent(t,i)?"Swap / ":"Install / ")+uiText(fxSpecs[i+3].name),i!=algorithm||!fxPresent(t,i));
        auto safe=Component::SafePointer<Editor>(this);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(fxWidgets[algorithm+3].menu),[safe,algorithm,slot,t](int id){
            if(!safe||id==0)return;
            // Ignore stale menu if topology changed externally while open.
            safe->vm.refresh();if(static_cast<unsigned>(safe->vm.value(Param::fxOrder))!=t){safe->refresh();return;}
            if(id==1)safe->applyTopology(removeFx(t,algorithm));
            else if(id>=2&&id<=5)safe->applyTopology(replaceFx(t,slot,static_cast<unsigned>(id-2)));
        });
    }
    void applyTopology(unsigned t){
        if(t>=fxTopologyCount)return;
        if(pad)pad->endDrag();
        vm.edit(Param::fxOrder,static_cast<float>(t));refresh();
    }
    void changePattern(int direction){
        const auto current=motionPatternIndex(vm.capture());
        const auto next=static_cast<unsigned>(current<0?0:(current+direction+static_cast<int>(motionPatterns.size()))%static_cast<int>(motionPatterns.size()));
        // Eight gestures share one bounded undo transaction.
        vm.finishAll();
        for(unsigned i=0;i<8;++i)vm.begin(offset(Param::step0,i));
        for(unsigned i=0;i<8;++i)vm.edit(offset(Param::step0,i),static_cast<float>(motionPatterns[next][i]));
        vm.finishAll();refresh();
    }
    void syncPattern(){
        if(!patternLabel)return;
        const int i=motionPatternIndex(vm.capture());
        patternLabel->setText(i<0?"Custom":uiText(motionPatternNames[static_cast<unsigned>(i)]),dontSendNotification);
    }
    void showDragGhost(unsigned algorithm,juce::Point<int> delta,bool active){
        if(!active){dragGhost.setVisible(false);dragGhost.setImage(Image{});return;}
        if(algorithm>=fxWidgets.size()||!fxWidgets[algorithm].handle)return;
        if(!dragGhost.isVisible()){
            const int x=fxWidgets[algorithm].handle->getX()-1;
            ghostOrigin={x,325,110,44};
            dragGhost.setImage(canvas.createComponentSnapshot(ghostOrigin,true,1.f));
            dragGhost.setVisible(true);
        }
        dragGhost.setBounds(ghostOrigin.translated(delta.x,delta.y));dragGhost.toFront(false);
    }
    void showInsertion(int to){
        if(!insertion)return;
        insertion->setVisible(to>=0&&to<4);
        if(to>=0&&to<4){place(insertion,{372+119*to,322,3,51});insertion->toFront(false);if(dragGhost.isVisible())dragGhost.toFront(false);}
    }
    void layoutFx(){
        if(smart_)return;
        const auto order=decodeOrder(static_cast<unsigned>(vm.value(Param::fxOrder)));
        for(unsigned slot=0;slot<7;++slot){
            const unsigned i=slot<3?slot:order[slot-3]+3;auto& w=fxWidgets[i];
            const int x=16+119*static_cast<int>(slot);
            const bool present=slot<3||fxPresent(static_cast<unsigned>(vm.value(Param::fxOrder)),i-3);
            place(w.select,{x+15,326,slot>=3?76:94,21});
            place(w.power,{x+1,326,15,21});
            w.select->setButtonText(present?uiText(fxSpecs[i].name):"Empty");
            w.select->setEnabled(present);w.power->setEnabled(present);
            w.power->setVisible(!motionShown&&present);
            if(w.mix){place(w.mix,{x+18,349,87,17});w.mix->setVisible(!motionShown&&present);}
            if(w.handle){place(w.handle,{x+1,347,14,20});w.handle->setVisible(!motionShown&&present);}
            if(w.menu){place(w.menu,{x+91,326,17,21});w.menu->setButtonText(present?"x":"+");}
        }
    }
    void updateFxReadout(){
        if(!fxTitle)return;
        const auto i=pad?pad->selectedForDisplay():static_cast<unsigned>(vm.value(Param::fxSelected));
        for(unsigned n=0;n<fxWidgets.size();++n)fxWidgets[n].select->setToggleState(n==i,dontSendNotification);
        const bool available=i<3||fxPresent(static_cast<unsigned>(vm.value(Param::fxOrder)),i-3);
        if(pad){pad->setEnabled(available);}
        const auto& spec=fxSpecs[i];
        fxTitle->setText(available?uiText(spec.name).toUpperCase():"FX REMOVED",dontSendNotification);
        fxXName->setText(uiText(spec.xName).toUpperCase(),dontSendNotification);
        fxYName->setText(uiText(spec.yName).toUpperCase(),dontSendNotification);
        fxXValue->setText(available?String(roundToInt(vm.value(offset(Param::fxX0,i))))+" "+uiText(spec.xUnit):"--",dontSendNotification);
        fxYValue->setText(available?String(roundToInt(vm.value(offset(Param::fxY0,i))))+" "+uiText(spec.yUnit):"--",dontSendNotification);
    }
    void refresh(){
        vm.refresh();const auto changed=vm.takeChanges();
        if(changed.any()){
            for(auto& b:bindings)if(changed.test(index(b.id)))b.update(vm.value(b.id));
            if(changed.test(index(Param::fxOrder))){for(auto& w:fxWidgets)if(w.handle)w.handle->cancelDrag();layoutFx();}
            if(changed.test(index(Param::fxOn)))syncFxMaster();
            if(pad){
                const auto i=pad->selectedForDisplay();
                if(i!=lastFxDisplay||changed.test(index(Param::fxOrder))||changed.test(index(Param::fxSelected))||
                   changed.test(index(offset(Param::fxX0,i)))||changed.test(index(offset(Param::fxY0,i)))){
                    pad->sync();updateFxReadout();lastFxDisplay=i;
                }
            }
            syncPreset();syncPattern();
        }
        if(undoButton)undoButton->setEnabled(vm.canUndo());
        const auto audition=vm.auditioning();
        if(applyButton)applyButton->setVisible(audition);
        if(cancelButton)cancelButton->setVisible(audition);
        if(saveButton)saveButton->setEnabled(vm.canRestore()&&storage&&!audition);
        if(compareButton)compareButton->setEnabled(vm.canRestore()&&!audition);
    }
    void syncFxMaster(){
        const bool on=vm.value(Param::fxOn)>.5f;
        if(fxMaster)fxMaster->setButtonText(on?"FX ON":"FX OFF");
        for(auto& w:fxWidgets)if(w.power){w.power->getProperties().set("masterOff",!on);w.power->repaint();}
    }
    void syncProfile(){
        if(!profileChoice_)return;
        const auto requested=profiles_->requested();const auto active=profiles_->active();
        if(requested==shownProfile_&&active==shownActiveProfile_)return;
        shownProfile_=requested;shownActiveProfile_=active;
        profileChoice_->setSelectedId(static_cast<int>(requested+1),dontSendNotification);
        const auto text=active<0?String("Applies on host prepare"):
            active==static_cast<int>(requested)?String("Active: ")+sessionProfileNames[requested]:
            String("Active ")+sessionProfileNames[static_cast<unsigned>(active)]+" *";
        profileStatus_->setText(text,dontSendNotification);
        profileStatus_->setColour(Label::textColourId,active>=0&&active!=static_cast<int>(requested)?colour(0xf6b18a):sub);
        profileChoice_->setTooltip(active>=0&&active!=static_cast<int>(requested)?
            "Pending: stop audio and reinitialize the host audio engine, or save/reload the session. Verify Active before performing.":
            "DSP latency / quality. Applies at host prepare. Fast12 supports estimated F0 >=160 Hz; low voices may remain dry.");
    }
    void mouseDown(const MouseEvent& event) override {
        if(!smart_||event.eventComponent!=&headerDrag||!event.mods.isLeftButtonDown())return;
        if(native_){
            if(auto* window=findParentComponentOfClass<DocumentWindow>()){
                dragWindow_=window;
                dragOffset_=event.getScreenPosition()-window->getScreenPosition();
            }
        }else hostChrome::requestMove(*this,event.getScreenPosition());
    }
    void mouseDrag(const MouseEvent& event)override{
        if(native_&&dragWindow_!=nullptr&&event.eventComponent==&headerDrag&&event.mods.isLeftButtonDown())
            dragWindow_->setTopLeftPosition(event.getScreenPosition()-dragOffset_);
    }
    void mouseUp(const MouseEvent&)override{dragWindow_=nullptr;}
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
    void chooseNativeSource(){
        if(!listSources_||!selectSource_)return;
        auto sources=listSources_();if(sources.empty())return;
        PopupMenu menu;const auto current=readSource_?readSource_():0;
        for(std::size_t i=0;i<sources.size();++i)menu.addItem(int(i+1),sources[i].name,true,sources[i].id==current);
        Component::SafePointer<Editor> safe(this);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(guideButton_),[safe,sources=std::move(sources)](int choice){
            if(safe==nullptr||choice<=0||std::size_t(choice)>sources.size()||!safe->selectSource_)return;
            const auto& s=sources[std::size_t(choice-1)];
            if(safe->selectSource_(s)){safe->sourceName_=s.name;safe->namedSource_=s.id;safe->syncNativeControls();}
        });
    }
    void syncNativeControls(){
        if(!native_)return;
        if(nativePower_&&readPower_){
            const int state=readPower_();if(state!=shownPower_){
                shownPower_=state;
                const auto gate=armix::ui::builtInFxBypass(state>=0,state==1,state==2,false);
                nativePower_->present(armix::ui::captionPowerFromReadback(state>=0,gate),state==0||state==1);
                repaint();
            }
        }
        if(!guideButton_||!readSource_||!readGuide_)return;
        const auto source=readSource_();const auto g=readGuide_();const auto packet=g.encode();
        if(source==shownSource_&&packet==shownGuide_)return;
        shownSource_=source;shownGuide_=packet;
        guideButton_->setButtonText(source==0?"Manual":namedSource_==source?sourceName_:"CH "+String(std::to_string(source)));
        String status;
        if(source){
            if(!g.following)status="GUIDE: LISTENING";
            else if(g.scaleOnly){
                const int major=(g.key+(g.scale==1?3:0))%12;
                status="SCALE  "+noteNames()[major]+" / "+noteNames()[(major+9)%12]+"m";
            }else status="KEY  "+noteNames()[g.key]+(g.scale==0?" Major":" Minor");
        }
        guideStatus_->setText(status,dontSendNotification);
        chordStatus_->setText(source&&g.chord>=0?"CHORD  "+noteNames()[g.chord]+(g.quality==1?"m":""):"",dontSendNotification);
        const bool follow=source&&g.following;const unsigned mask=follow?g.noteMask:0;
        for(std::size_t i=0;i<piano.size();++i)if(auto* b=piano[i]){
            auto& properties=b->getProperties();
            if(follow){const bool enabled=(mask&(1u<<(i%12)))!=0;if(!properties.contains("guideScale")||bool(properties["guideScale"])!=enabled){properties.set("guideScale",enabled);b->repaint();}}
            else if(properties.contains("guideScale")){properties.remove("guideScale");b->repaint();}
        }
    }
#endif
    void timerCallback() override {
        if(closeButton_){const bool attached=native_||!!hostChrome::owner(*this);if(closeButton_->isVisible()!=attached)closeButton_->setVisible(attached);}
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
        syncNativeControls();
#endif
        refresh();syncProfile();
        if(meterSource){
            MeterFrame next{},last{};bool got=false,overrun=false;
            // Drain a bounded number of distinct observations, rebuilding
            // native paths and keyboard only once on the newest frame.
            for(std::uint32_t i=0;i<MeterMailbox::capacity&&meterSource->readNext(next,meterRevision,overrun);++i){
                if(overrun){chassis.setMeter({},false);got=false;}
                if(got)chassis.setMeter(last,false);
                last=next;got=true;
            }
            if(got){meterIdle=0;presentMeter(last);}
            else if(meterIdle<15&&++meterIdle==15)presentMeter({});
        }
        for(auto [id,s]:dialControls)
            if(std::abs(s->getValue()-vm.value(id))>.0001&&!vm.editing(id)&&!hasTextEditor(*s))s->setValue(vm.value(id),dontSendNotification);
    }
    void showMotion(bool m){if(pad)pad->endDrag();showInsertion(-1);vm.finishAll();motionShown=m;chassis.setMotion(m);for(auto* c:efx)c->setVisible(!m);for(auto* c:motion)c->setVisible(m);efxTab.setToggleState(!m,dontSendNotification);motionTab.setToggleState(m,dontSendNotification);layoutFx();refresh();}
    EditorViewModel vm;OpticalLook look;Component canvas;Chassis chassis;TextButton efxTab,motionTab;TooltipWindow tooltip{this,600};
    PresetFiles* storage=nullptr;
    Snapshot otherBank{};
    const MeterMailbox* meterSource=nullptr;std::uint32_t meterRevision=0;unsigned meterIdle=0;
    const ProfileSelection* profiles_=nullptr;std::function<void(unsigned)> requestProfile_;
    ComboBox* profileChoice_=nullptr;Label* profileStatus_=nullptr;
    unsigned shownProfile_=~0u;int shownActiveProfile_=-2;
    std::array<Snapshot,5> factoryBank{};
    std::array<Snapshot,4> userBank{};
    std::array<bool,4> userValid{};
    bool bankB=false,motionShown=false;
    Button* closeButton_=nullptr;
    const bool smart_,native_;
    Component headerDrag;Component::SafePointer<DocumentWindow> dragWindow_;juce::Point<int> dragOffset_{};
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
    TextButton* guideButton_=nullptr;
    armix::ui::FxCaptionPowerControl* nativePower_=nullptr;
    Label *guideStatus_=nullptr,*chordStatus_=nullptr;
    std::function<std::vector<MusicSource>()> listSources_;std::function<bool(const MusicSource&)> selectSource_;
    std::function<NativeGuideReadback()> readGuide_;std::function<std::uint64_t()> readSource_;
    std::function<bool(bool)> writePower_;std::function<int()> readPower_;
    String sourceName_;std::uint64_t namedSource_=0,shownSource_=~std::uint64_t{0};unsigned shownGuide_=~0u;int shownPower_=-2;
#endif
    Label* patternLabel=nullptr;
    ComboBox* preset=nullptr;
    TextButton* undoButton=nullptr;
    TextButton* compareButton=nullptr;
    TextButton *applyButton=nullptr,*cancelButton=nullptr,*saveButton=nullptr;
    FxPad* pad=nullptr;
    unsigned lastFxDisplay=7;
    Label *fxTitle=nullptr,*fxXName=nullptr,*fxYName=nullptr,*fxXValue=nullptr,*fxYValue=nullptr;
    Component* insertion=nullptr;
    ImageComponent dragGhost;juce::Rectangle<int> ghostOrigin{};
    TextButton* fxMaster=nullptr;
    std::array<TextButton*,PitchRegister::keys> piano{};
    PitchRegister register_;
    dsp::DisplayNote inputDisplay_,targetDisplay_;
    struct FxWidgets {TextButton* select=nullptr;TextButton* power=nullptr;Slider* mix=nullptr;FxDragHandle* handle=nullptr;TextButton* menu=nullptr;};
    std::array<FxWidgets,7> fxWidgets{};
    std::vector<std::unique_ptr<Component>> owned;std::vector<std::pair<Component*,juce::Rectangle<int>>> placements;
    std::vector<Binding> bindings;
    std::vector<std::pair<Param,Slider*>> dialControls;std::vector<Component*> efx,motion;
};

} // namespace rappson
