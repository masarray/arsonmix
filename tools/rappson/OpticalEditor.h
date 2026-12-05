// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorViewModel.h"
#include "ParameterIds.h"
#include "CreativeControls.h"
#include "PresetFiles.h"
#include "SessionProfile.h"
#include "MeterMailbox.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>
#include <vector>
#ifdef RAPPSON_EMBED_DIGITAL_FONT
#include "RappSonFonts.h"
#endif

namespace rappson {
using namespace juce;
static Colour colour(uint32_t rgb) { return Colour(0xff000000u|rgb); }
static const auto cyan=colour(0xCEF9F3), sub=colour(0xA6B6C0), violet=colour(0xBEB0E6);
static String glyph(juce_wchar code){return String::charToString(code);}
static StringArray noteNames(){return {"C","C"+glyph(0x266f),"D","E"+glyph(0x266d),"E","F","F"+glyph(0x266f),"G","A"+glyph(0x266d),"A","B"+glyph(0x266d),"B"};}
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
            auto top=colour(black?0x53616c:0xbac8d0),bottom=colour(black?0x202c35:0x788994);
            if(over){top=top.brighter(.07f);bottom=bottom.brighter(.07f);}
            if(down){top=top.darker(.16f);bottom=bottom.darker(.16f);}
            if(black){g.setColour(Colours::black.withAlpha(.24f));g.fillRoundedRectangle(r.translated(0,1.7f),3);}
            g.setGradientFill(ColourGradient(top,0,r.getY(),bottom,0,r.getBottom(),false));g.fillRoundedRectangle(r,black?3.f:1.5f);
            if(b.getToggleState()){
                g.setColour(cyan.withAlpha(.14f));g.fillRect(r.withTop(r.getBottom()-5).reduced(3,0));
                g.setColour(cyan);g.fillRoundedRectangle(r.withTop(r.getBottom()-2.5f).reduced(4,0),.8f);
            }
            if(b.hasKeyboardFocus(true)){g.setColour(cyan);g.drawRoundedRectangle(r,2,1);}
            return;
        }
        if(kind=="led"){
            const auto c=b.getToggleState()?colour(0x9de4cc):colour(0x63717c);
            const auto pt=r.getCentre();
            if(b.getToggleState()){g.setColour(c.withAlpha(.12f));g.fillEllipse(pt.x-5,pt.y-5,10,10);}
            g.setColour(over?c.brighter(.2f):c);g.fillEllipse(pt.x-3,pt.y-3,6,6);
            if(b.hasKeyboardFocus(true)){g.setColour(cyan);g.drawRoundedRectangle(r,3,1);}
            return;
        }
        if(kind=="flat"||kind=="fxname"||kind=="fxmenu"){
            if(b.getToggleState()||over||down){
                g.setColour((b.getToggleState()?colour(0x93ddd7):Colours::white).withAlpha(down?.06f:b.getToggleState()?.13f:.07f));
                g.fillRoundedRectangle(r,3);
            }
            if(b.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(.7f));g.drawRoundedRectangle(r,3,1);}
            return;
        }
        auto c=bg;if(over)c=c.brighter(.08f);if(down)c=c.darker(.16f);
        g.setGradientFill(ColourGradient(c.brighter(.10f),0,r.getY(),c.darker(.13f),0,r.getBottom(),false));
        g.fillRoundedRectangle(r,4);if(b.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(.65f));g.drawRoundedRectangle(r,4,1);}
    }
    Font getTextButtonFont(TextButton&,int h) override {return Font(FontOptions(jmin(11.5f,h*.48f)));}
    void drawButtonText(Graphics& g,TextButton& b,bool over,bool down) override {
        const auto kind=b.getProperties().getWithDefault("optical",String()).toString();
        if(kind=="led")return;
        if(kind=="white"||kind=="black"){
            const bool black=kind=="black";g.setColour(colour(black?0xb5c6ce:0x293945));
            g.setFont(Font(FontOptions(9.f)));
            auto r=b.getLocalBounds();g.drawFittedText(b.getButtonText(),r.removeFromBottom(black?19:13).reduced(2,2),Justification::centred,1);return;
        }
        if(kind=="fxname"){
            g.setFont(Font(FontOptions(10.5f)));g.setColour(b.getToggleState()?cyan:colour(0xd2dee5));
            g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(2,0),Justification::centredLeft,1);return;
        }
        LookAndFeel_V4::drawButtonText(g,b,over,down);
    }
    void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float pos,float minPos,float maxPos,const Slider::SliderStyle style,Slider& s) override {
        if(s.getProperties().getWithDefault("optical",String()).toString()!="motion"){
            LookAndFeel_V4::drawLinearSlider(g,x,y,w,h,pos,minPos,maxPos,style,s);return;
        }
        auto b=Rectangle<float>(static_cast<float>(x),static_cast<float>(y),static_cast<float>(w),static_cast<float>(h)).reduced(3,1);
        g.setGradientFill(ColourGradient(colour(0x293a48),0,b.getY(),colour(0x182732),0,b.getBottom(),false));g.fillRoundedRectangle(b,4);
        const float baseline=b.getCentreY();
        const float v=static_cast<float>(s.getValue()/12.0);
        const float height=std::abs(v)*(b.getHeight()*.43f);
        auto bar=Rectangle<float>(b.getX()+6,v>=0?baseline-height:baseline,b.getWidth()-12,std::max(3.f,height));
        g.setGradientFill(ColourGradient(colour(0xc2b4e8),0,bar.getY(),colour(0x8676b7),0,bar.getBottom(),false));g.fillRoundedRectangle(bar,2);
        if(s.hasKeyboardFocus(true)){g.setColour(violet);g.drawRoundedRectangle(b,4,1);}
    }
    Slider::SliderLayout getSliderLayout(Slider& s) override {
        if(s.getSliderStyle()==Slider::RotaryVerticalDrag)
            return {s.getLocalBounds(),Rectangle<float>(Readout::x,Readout::y,Readout::w,Readout::h).toNearestInt()};
        return LookAndFeel_V4::getSliderLayout(s);
    }
    Label* createSliderTextBox(Slider& s) override {
        auto* l=LookAndFeel_V4::createSliderTextBox(s);
        if(s.getSliderStyle()==Slider::RotaryVerticalDrag){
            l->setFont(digitalFont());l->setBorderSize(BorderSize<int>(0));
            l->setColour(Label::backgroundColourId,Colours::transparentBlack);
            l->setColour(Label::outlineColourId,Colours::transparentBlack);
            l->setColour(Label::textColourId,cyan);
            l->setColour(TextEditor::backgroundColourId,colour(0x102630));
            l->setColour(TextEditor::textColourId,cyan);
            l->setTooltip("Click to enter value; drag ring to adjust");
        }
        return l;
    }
    void drawRotarySlider(Graphics& g,int x,int y,int w,int h,float pos,float start,float end,Slider& slider) override {
        Graphics::ScopedSaveState saved(g);
        const auto scale=std::min(w,h)/168.0f;
        g.addTransform(AffineTransform::scale(scale).translated(x+(w-168*scale)*.5f,y+(h-168*scale)*.5f));
        auto ellipse=[](float r){return Rectangle<float>(84-r,84-r,2*r,2*r);};
        g.setColour(Colours::black.withAlpha(.24f));g.fillEllipse(ellipse(64).translated(0,3));
        g.setGradientFill(ColourGradient(colour(0x73828B),64,28,colour(0x202C35),112,145,true));g.fillEllipse(ellipse(63));
        g.setGradientFill(ColourGradient(colour(0x465660),60,25,colour(0x202C36),108,142,true));g.fillEllipse(ellipse(61.6f));
        g.setGradientFill(ColourGradient(colour(0x203B43),73,58,colour(0x0D1D26),122,130,true));g.fillEllipse(ellipse(51));
        auto arc=[&](float a,float b,float width,Colour c){if(b<=a)return;Path p;p.addCentredArc(84,84,70,70,0,a,b,true);g.setColour(c);g.strokePath(p,PathStrokeType(width,PathStrokeType::curved,PathStrokeType::rounded));};
        const auto angle=start+std::clamp(pos,0.0f,1.0f)*(end-start);
        arc(start,end,6,colour(0x17222B));arc(start,angle,10,colour(0x83D8D8).withAlpha(.10f));arc(start,angle,5.3f,colour(0x92E1E1));
        for(int i=0;i<=12;++i){const auto a=start+(end-start)*i/12.f;const bool major=i%3==0;
            g.setColour(sub.withAlpha(major?.65f:.28f));
            g.drawLine(84+std::sin(a)*(major?77:79),84-std::cos(a)*(major?77:79),84+std::sin(a)*82,84-std::cos(a)*82,major?1.4f:.8f);}
        const Point<float> dot(84+70*std::sin(angle),84-70*std::cos(angle));
        for(float r:{7.0f,5.0f,3.7f}){g.setColour(cyan.withAlpha(r>6?.07f:r>4?.22f:1.0f));g.fillEllipse(dot.x-r,dot.y-r,2*r,2*r);}
        { Graphics::ScopedSaveState clip(g); Path glass;glass.addEllipse(ellipse(51));g.reduceClipRegion(glass);
          g.setColour(cyan);
          g.setFont(Font(FontOptions(10.0f)));g.drawText(slider.getName()=="Retune Speed"?"ms":"%",45,105,78,14,Justification::centred); }
        if(slider.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(.45f));g.drawEllipse(ellipse(83),1);}
    }
};
class Chassis final : public Component {
public:
    Chassis(){setInterceptsMouseClicks(false,false);setBufferedToImage(true);}
    void setMotion(bool value){if(motion!=value){motion=value;repaint();}}
    void setLive(bool value){live=value;repaint();}
    void setProfileControls(bool value){profileControls=value;repaint();}
    void setMeter(MeterFrame value){meter=value;repaint(198,90,464,188);repaint(675,50,158,27);}
    void paint(Graphics& g) override {
        const auto sx=getWidth()/860.f,sy=getHeight()/510.f;g.addTransform(AffineTransform::scale(sx,sy));
        auto plate=[&](Rectangle<float> r,uint32_t top,uint32_t bottom,float rad){g.setGradientFill(ColourGradient(colour(top),0,r.getY(),colour(bottom),0,r.getBottom(),false));g.fillRoundedRectangle(r,rad);};
        plate({0,0,860,510},0x525D67,0x101820,12);plate({3,3,854,504},0x414750,0x1A222B,9);
        plate({4,4,852,35},0x505965,0x28313B,7);plate({8,85,844,204},0x353E47,0x202832,9);
        plate({198,90,464,188},0x0B151D,0x35434B,11);plate({202,94,456,180},0x142B35,0x091820,8);
        plate({343,294,175,24},0x111a22,0x1c2730,5);
        if(motion){
            plate({16,324,174,117},0x18232d,0x101a23,6);
            plate({198,326,462,115},0x142631,0x101b25,7);
            plate({666,326,178,115},0x1d2b35,0x16222c,6);
        }else{
            for(int i=0;i<7;++i){
                plate({16.f+119.f*i,325,110,44},0x44515d,0x27343e,4);
            }
            plate({16,376,828,65},0x18232d,0x101b24,7);
        }
        plate({186,448,488,51},0x0c161e,0x26343d,5);
        // No simulated signal levels in an offline editor.
        plate({675,54,157,5},0x111a22,0x111a22,2);
        plate({675,72,157,5},0x111a22,0x111a22,2);
        g.setColour(sub);g.setFont(Font(FontOptions(9.f)));
        g.drawText("IN",650,50,22,12,Justification::centredRight);
        g.drawText("OUT",646,68,26,12,Justification::centredRight);
        g.setColour(colour(0xe0e8ed));g.setFont(Font(FontOptions(16.f,Font::bold)));g.drawText("RappSon",18,9,100,23,Justification::centredLeft);
        g.setColour(sub);g.setFont(Font(FontOptions(9.f)));
        g.drawText(live?(meter.active?(meter.limited?"LIMIT":"LIVE"):"STANDBY"):"OFFLINE",570,103,75,13,Justification::centredRight);
        g.drawText(meter.voiced?"IN "+String(meter.hz,1)+" Hz":"IN -- Hz",216,240,100,15,Justification::centredLeft);
        g.drawText(meter.voiced?"CORR "+String(meter.correction,0)+" ct":"CORR -- ct",555,240,90,15,Justification::centredRight);
        g.setFont(Font(FontOptions(10.f)));g.drawText("TARGET NOTE",216,103,100,15,Justification::centredLeft);
        g.setColour(cyan);g.setFont(Font(FontOptions(36.f)));g.drawText(meter.voiced&&meter.note>=0?noteNames()[meter.note%12]+String(meter.note/12-1):glyph(0x2014),216,136,125,56,Justification::centredLeft);
        g.setFont(Font(FontOptions(11.f)));g.setColour(sub);g.drawText(meter.voiced?"PITCH LOCK":(meter.active?"LISTENING":"NO SIGNAL"),352,157,288,32,Justification::centred);
        g.setFont(Font(FontOptions(9.f)));if(!profileControls)g.drawText(live?"VOCAL EFX": "PREVIEW / NO DSP",16,470,166,20,Justification::centredLeft);
        g.drawText("GLOW = ENABLED",680,470,164,20,Justification::centredRight);
        if(live){
            const auto width=[](float peak){return 157.f*std::clamp((20.f*std::log10(std::max(.001f,peak))+60.f)/60.f,0.f,1.f);};
            g.setColour(colour(0x8edbd1));g.fillRoundedRectangle(675.f,54.f,width(meter.input),5.f,2.f);
            g.setColour(meter.output>1.f?colour(0xf6b18a):colour(0x8edbd1));g.fillRoundedRectangle(675.f,72.f,width(meter.output),5.f,2.f);
        }
    }
private: bool motion=false,live=false,profileControls=false;MeterFrame meter{};
};
class Editor final : public Component,private Timer {
public:
    explicit Editor(ParameterPort& p,PresetFiles* files=nullptr,const MeterMailbox* meters=nullptr,
                    const ProfileSelection* profiles=nullptr,std::function<void(unsigned)> requestProfile={}):
        vm(p),storage(files),otherBank(p.capture()),meterSource(meters),profiles_(profiles),requestProfile_(std::move(requestProfile)) {
        chassis.setLive(meters!=nullptr);
        owned.reserve(112);placements.reserve(112);bindings.reserve(72);efx.reserve(48);motion.reserve(24);
        setLookAndFeel(&look);setOpaque(true);addAndMakeVisible(canvas);canvas.addAndMakeVisible(chassis);
        buildPresetHeader();
        label("INPUT TYPE",16,43,120);label("KEY",144,43,56);label("SCALE",208,43,87);
        combo(Param::input,{"Soprano","Alto-Tenor","Low Male","Instrument","Bass Instrument"},{16,55,120,22});
        combo(Param::key,noteNames(),{144,55,56,22});
        combo(Param::scale,{"Major","Minor","Chromatic","Pentatonic","Minor Pentatonic"},{208,55,87,22});
        button(Param::learn,"LEARN",{307,55,54,23});button(Param::tune,"TUNE",{367,55,54,23});
        button(Param::formant,"FORMANT",{427,55,73,23});label("TRIGGER",516,43,70);
        combo(Param::trigger,{"AUTO","MIDI","MANUAL"},{516,55,74,23});button(Param::play,"PLAY",{596,55,48,23});
        button(Param::bypass,"BYPASS",{745,9,66,23});
        label("RETUNE SPEED",16,90,168,true);label("HUMANIZE",676,90,168,true);
        slider(Param::retune,"Retune Speed",{16,108,168,168},true);slider(Param::humanize,"Humanize",{676,108,168,168},true);
        label("OUTPUT",34,277,48);slider(Param::output,"Output",{80,274,88,17},false);
        label("MIX",694,277,35);slider(Param::mix,"Mix",{729,274,103,17},false);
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
        patternLabel=&label("Trap Octave",26,348,146);patternLabel->setColour(Label::textColourId,colour(0xe2eaf0));patternLabel->setFont(Font(FontOptions(13.f)));motion.push_back(patternLabel);
        motion.push_back(&action("<",{26,373,29,24},[this]{changePattern(-1);}));
        auto& patternNext=action(">",{59,373,29,24},[this]{changePattern(1);});patternNext.setComponentID("motion.pattern.next");motion.push_back(&patternNext);
        motion.push_back(&button(Param::play,"PLAY",{95,373,83,24}));motion.push_back(&button(Param::motionLoop,"LOOP",{26,410,55,20}));
        motion.push_back(&label("RATE",674,332,72,true));motion.push_back(&label("GATE",752,332,73,true));motion.push_back(&label("MIX",674,377,72,true));
        const auto notes=noteNames();
        constexpr int whiteNotes[]{0,2,4,5,7,9,11};
        for(unsigned i=0;i<7;++i){auto& b=button(offset(Param::note0,static_cast<unsigned>(whiteNotes[i])),notes[whiteNotes[i]],{189+69*static_cast<int>(i),451,69,43});b.getProperties().set("optical","white");}
        constexpr int blackNotes[]{1,3,6,8,10}, slots[]{1,2,4,5,6};
        for(unsigned i=0;i<5;++i){auto& b=button(offset(Param::note0,static_cast<unsigned>(blackNotes[i])),notes[blackNotes[i]],{189+69*slots[i]-24,451,48,27});b.getProperties().set("optical","black");}
        if(profiles_&&requestProfile_){
            chassis.setProfileControls(true);
            auto& choice=own<ComboBox>({16,452,164,22});profileChoice_=&choice;
            choice.setComponentID("session.profile");
            for(unsigned i=0;i<sessionProfileNames.size();++i)choice.addItem(sessionProfileNames[i],static_cast<int>(i+1));
            choice.setTooltip("DSP latency / quality. Applies when the host reinitializes audio. Fast12 supports estimated F0 >=160 Hz.");
            choice.onChange=[this]{if(profileChoice_->getSelectedId()>0)requestProfile_(static_cast<unsigned>(profileChoice_->getSelectedId()-1));syncProfile();};
            profileStatus_=&label("",16,478,164);
            profileStatus_->setComponentID("session.profile.status");
            syncProfile();
        }
        showMotion(false);setSize(860,510);refresh();startTimerHz(30);
    }
    ~Editor() override {
        stopTimer();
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
    void paint(Graphics& g) override {g.fillAll(colour(0x101820));}
    void resized() override {
        const float scale=std::min(getWidth()/860.f,getHeight()/510.f);
        if(scale<=0)return;
        canvas.setBounds(0,0,860,510);
        canvas.setTransform(AffineTransform::scale(scale).translated((getWidth()-860*scale)*.5f,(getHeight()-510*scale)*.5f));
        chassis.setBounds(0,0,860,510);
        for(const auto& a:placements)a.first->setBounds(a.second);
    }
    Component* control(const String& id) const {return canvas.findChildWithID(id);}
    // Message-thread host sync entry; also used by native regression tests.
    void synchronizeFromModel(){refresh();}
    void removeCreative(unsigned algorithm){applyTopology(removeFx(static_cast<unsigned>(vm.value(Param::fxOrder)),algorithm));}
    void installCreative(unsigned slot,unsigned algorithm){applyTopology(replaceFx(static_cast<unsigned>(vm.value(Param::fxOrder)),slot,algorithm));}
private:
    struct Binding { Param id;std::function<void(float)> update; };
    template<class T> T& own(Rectangle<int> r) {
        auto item=std::make_unique<T>();auto& c=*item;canvas.addAndMakeVisible(c);placements.push_back({&c,r});owned.push_back(std::move(item));return c;
    }
    Label& label(String s,int x,int y,int w,bool centre=false) {
        auto& l=own<Label>({x,y,w,13});l.setText(s,dontSendNotification);l.setFont(Font(FontOptions(10.f)));l.setColour(Label::textColourId,sub);
        l.setJustificationType(centre?Justification::centred:Justification::centredLeft);l.setInterceptsMouseClicks(false,false);return l;
    }
    void textButton(TextButton& b,String s,Rectangle<int> r){canvas.addAndMakeVisible(b);b.setButtonText(s);placements.push_back({&b,r});}
    TextButton& button(Param id,String text,Rectangle<int> r) {
        auto& b=own<TextButton>(r);b.setButtonText(text);b.setComponentID(String::fromUTF8(parameterId(id).data(),static_cast<int>(parameterId(id).size())));b.setClickingTogglesState(true);b.setToggleState(vm.value(id)>0,dontSendNotification);
        b.onClick=[this,id,&b]{vm.edit(id,b.getToggleState()?1.f:0.f);refresh();};
        bindings.push_back({id,[&b](float v){b.setToggleState(v>0,dontSendNotification);}});return b;
    }
    ComboBox& combo(Param id,StringArray items,Rectangle<int> r) {
        auto& c=own<ComboBox>(r);c.setComponentID(String::fromUTF8(parameterId(id).data(),static_cast<int>(parameterId(id).size())));c.addItemList(items,1);c.setSelectedId(1+roundToInt(vm.value(id)),dontSendNotification);
        c.onChange=[this,id,&c]{if(c.getSelectedId()>0){vm.edit(id,static_cast<float>(c.getSelectedId()-1));refresh();}};
        bindings.push_back({id,[&c](float v){c.setSelectedId(1+roundToInt(v),dontSendNotification);}});return c;
    }
    Slider& slider(Param id,String name,Rectangle<int> r,bool rotary,bool vertical=false) {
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
    void place(Component* c,Rectangle<int> r){
        if(!c)return;
        for(auto& a:placements)if(a.first==c){a.second=r;c->setBounds(r);return;}
    }
    TextButton& action(String text,Rectangle<int> r,std::function<void()> callback){
        auto& b=own<TextButton>(r);b.setButtonText(text);b.onClick=std::move(callback);return b;
    }
    void buildPresetHeader(){
        for(unsigned i=0;i<factoryBank.size();++i)factoryBank[i]=factoryPreset(i);
        auto& c=own<ComboBox>({279,9,302,24});preset=&c;c.setComponentID("preset.browser");
        c.setTextWhenNothingSelected("Custom");
        for(unsigned i=0;i<factoryBank.size();++i)c.addItem(uiText(factoryNames[i]),static_cast<int>(i+1));
        for(unsigned i=0;i<userBank.size();++i){
            userValid[i]=storage&&storage->loadUser(i,userBank[i]);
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
        }else AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"RappSon","Could not save preset. Previous file is unchanged.");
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
                w.menu=&action("x",{},[this,i]{openFxMenu(i-3);});w.menu->getProperties().set("optical","fxmenu");w.menu->setComponentID("fx.menu."+String(i-3));w.menu->setTooltip("Remove or replace effect");efx.push_back(w.menu);
            }
        }
        // Label overlay is a narrow optical insertion marker, non-interactive.
        auto& line=own<Label>({});line.setColour(Label::backgroundColourId,cyan);line.setInterceptsMouseClicks(false,false);line.setVisible(false);
        insertion=&line;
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
        efx.push_back(&button(Param::fxOn,"FX ON",{762,397,62,24}));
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
    void showInsertion(int to){
        if(!insertion)return;
        insertion->setVisible(to>=0&&to<4);
        if(to>=0&&to<4){place(insertion,{372+119*to,322,3,51});insertion->toFront(false);}
    }
    void layoutFx(){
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
            if(changed.test(index(Param::fxOrder)))layoutFx();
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
    void syncProfile(){
        if(!profileChoice_)return;
        const auto requested=profiles_->requested();const auto active=profiles_->active();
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
    void timerCallback() override {
        refresh();syncProfile();
        if(meterSource){
            MeterFrame next{};
            if(meterSource->read(next,meterRevision)){meterIdle=0;chassis.setMeter(next);}
            else if(++meterIdle==15)chassis.setMeter({});
        }
        for(auto [id,s]:dialControls)
            if(!vm.editing(id)&&!hasTextEditor(*s)&&std::abs(s->getValue()-vm.value(id))>.0001)s->setValue(vm.value(id),dontSendNotification);
    }
    void showMotion(bool m){if(pad)pad->endDrag();showInsertion(-1);vm.finishAll();motionShown=m;chassis.setMotion(m);for(auto* c:efx)c->setVisible(!m);for(auto* c:motion)c->setVisible(m);efxTab.setToggleState(!m,dontSendNotification);motionTab.setToggleState(m,dontSendNotification);layoutFx();refresh();}
    EditorViewModel vm;OpticalLook look;Component canvas;Chassis chassis;TextButton efxTab,motionTab;TooltipWindow tooltip{this,600};
    PresetFiles* storage=nullptr;
    Snapshot otherBank{};
    const MeterMailbox* meterSource=nullptr;std::uint32_t meterRevision=0;unsigned meterIdle=0;
    const ProfileSelection* profiles_=nullptr;std::function<void(unsigned)> requestProfile_;
    ComboBox* profileChoice_=nullptr;Label* profileStatus_=nullptr;
    std::array<Snapshot,5> factoryBank{};
    std::array<Snapshot,4> userBank{};
    std::array<bool,4> userValid{};
    bool bankB=false,motionShown=false;
    Label* patternLabel=nullptr;
    ComboBox* preset=nullptr;
    TextButton* undoButton=nullptr;
    TextButton* compareButton=nullptr;
    TextButton *applyButton=nullptr,*cancelButton=nullptr,*saveButton=nullptr;
    FxPad* pad=nullptr;
    unsigned lastFxDisplay=7;
    Label *fxTitle=nullptr,*fxXName=nullptr,*fxYName=nullptr,*fxXValue=nullptr,*fxYValue=nullptr;
    Component* insertion=nullptr;
    struct FxWidgets {TextButton* select=nullptr;TextButton* power=nullptr;Slider* mix=nullptr;FxDragHandle* handle=nullptr;TextButton* menu=nullptr;};
    std::array<FxWidgets,7> fxWidgets{};
    std::vector<std::unique_ptr<Component>> owned;std::vector<std::pair<Component*,Rectangle<int>>> placements;
    std::vector<Binding> bindings;
    std::vector<std::pair<Param,Slider*>> dialControls;std::vector<Component*> efx,motion;
};

} // namespace rappson
