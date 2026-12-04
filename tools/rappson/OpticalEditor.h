// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorViewModel.h"
#include "ParameterIds.h"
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
        auto r=b.getLocalBounds().toFloat().reduced(1);
        auto c=bg;if(over)c=c.brighter(.08f);if(down)c=c.darker(.16f);
        g.setGradientFill(ColourGradient(c.brighter(.10f),0,r.getY(),c.darker(.13f),0,r.getBottom(),false));
        g.fillRoundedRectangle(r,4);if(b.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(.65f));g.drawRoundedRectangle(r,4,1);}
    }
    Font getTextButtonFont(TextButton&,int h) override {return Font(FontOptions(jmin(11.5f,h*.48f)));}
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
          g.setColour(cyan);g.setFont(digitalFont());
          const auto value=String(roundToInt(slider.getValue())).paddedLeft('0',2);
          g.drawFittedText(value,Rectangle<float>(Readout::x,Readout::y,Readout::w,Readout::h).toNearestInt(),Justification::centred,1,.60f);
          g.setFont(Font(FontOptions(10.0f)));g.drawText(slider.getName()=="Retune Speed"?"ms":"%",45,105,78,14,Justification::centred); }
        if(slider.hasKeyboardFocus(true)){g.setColour(cyan.withAlpha(.45f));g.drawEllipse(ellipse(83),1);}
    }
};
class Chassis final : public Component {
public:
    Chassis(){setInterceptsMouseClicks(false,false);setBufferedToImage(true);}
    void paint(Graphics& g) override {
        const auto sx=getWidth()/860.f,sy=getHeight()/510.f;g.addTransform(AffineTransform::scale(sx,sy));
        auto plate=[&](Rectangle<float> r,uint32_t top,uint32_t bottom,float rad){g.setGradientFill(ColourGradient(colour(top),0,r.getY(),colour(bottom),0,r.getBottom(),false));g.fillRoundedRectangle(r,rad);};
        plate({0,0,860,510},0x525D67,0x101820,12);plate({3,3,854,504},0x414750,0x1A222B,9);
        plate({4,4,852,35},0x505965,0x28313B,7);plate({8,85,844,204},0x353E47,0x202832,9);
        plate({198,90,464,188},0x0B151D,0x35434B,11);plate({202,94,456,180},0x142B35,0x091820,8);
        g.setColour(sub);g.setFont(Font(FontOptions(16.f)));g.drawText("RappSon",18,9,100,23,Justification::centredLeft);
        g.setFont(Font(FontOptions(10.f)));g.drawText("TARGET NOTE",216,103,100,15,Justification::centredLeft);
        g.setColour(cyan);g.setFont(Font(FontOptions(36.f)));g.drawText("—",216,136,125,56,Justification::centredLeft);
        g.setFont(Font(FontOptions(11.f)));g.setColour(sub);g.drawText("NO SIGNAL",352,157,288,32,Justification::centred);
        g.setFont(Font(FontOptions(9.f)));g.drawText("UI PREVIEW  ·  DSP NOT CONNECTED",16,470,166,20,Justification::centredLeft);
        g.drawText("SCALE  ·  CLICK NOTES",680,470,164,20,Justification::centredRight);
    }
};
class Editor final : public Component,private Timer {
public:
    explicit Editor(ParameterPort& p):vm(p) {
        owned.reserve(80);placements.reserve(80);bindings.reserve(60);efx.reserve(16);motion.reserve(16);
        setLookAndFeel(&look);addAndMakeVisible(chassis);
        label("INPUT TYPE",16,43,120);label("KEY",144,43,56);label("SCALE",208,43,87);
        combo(Param::input,{"Soprano","Alto–Tenor","Low Male","Instrument","Bass Instrument"},{16,55,120,22});
        combo(Param::key,{"C","C♯","D","E♭","E","F","F♯","G","A♭","A","B♭","B"},{144,55,56,22});
        combo(Param::scale,{"Major","Minor","Chromatic","Pentatonic","Minor Pentatonic"},{208,55,87,22});
        button(Param::learn,"LEARN",{307,55,54,23});button(Param::tune,"TUNE",{367,55,54,23});
        button(Param::formant,"FORMANT",{427,55,73,23});label("TRIGGER",516,43,70);
        combo(Param::trigger,{"AUTO","MIDI","MANUAL"},{516,55,74,23});button(Param::play,"PLAY",{596,55,48,23});
        button(Param::bypass,"BYPASS",{745,9,66,23});
        label("RETUNE SPEED",16,90,168,true);label("HUMANIZE",676,90,168,true);
        slider(Param::retune,"Retune Speed",{16,108,168,168},true);slider(Param::humanize,"Humanize",{676,108,168,168},true);
        label("OUTPUT",34,277,48);slider(Param::output,"Output",{80,274,88,17},false);
        label("MIX",694,277,35);slider(Param::mix,"Mix",{729,274,103,17},false);
        textButton(efxTab,"EFX",{343,296,86,23});textButton(motionTab,"MOTION",{430,296,86,23});
        efxTab.onClick=[this]{showMotion(false);};motionTab.onClick=[this]{showMotion(true);};
        const StringArray fxNames{"Pitch & Throat","Breath","Duet","Tube","Compress","Echo","Mutate"};
        for(unsigned i=0;i<7;++i){auto& b=button(offset(Param::fx0,i),fxNames[static_cast<int>(i)],{16+119*static_cast<int>(i),324,110,25});efx.push_back(&b);}
        for(unsigned i=0;i<4;++i)efx.push_back(&slider(offset(Param::mix0,i),"FX Mix",{373+119*static_cast<int>(i),351,110,20},false));
        efx.push_back(&button(Param::fxOn,"FX ON",{762,394,62,24}));
        efx.push_back(&button(Param::solo,"SOLO",{28,394,55,24}));
        auto& efxInfo=label("FX controls preview · DSP and XY editing not connected",105,389,640,true);efx.push_back(&efxInfo);
        for(unsigned i=0;i<8;++i)motion.push_back(&slider(offset(Param::step0,i),"Motion Step "+String(i+1),{207+56*static_cast<int>(i),331,45,95},false,true));
        motion.push_back(&combo(Param::rate,{"1/2","1/4","1/8","1/16","1/32"},{674,347,72,24}));
        motion.push_back(&slider(Param::gate,"Gate",{752,347,73,24},false));
        motion.push_back(&slider(Param::motionMix,"Motion Mix",{674,392,72,24},false));
        motion.push_back(&button(Param::sync,"SYNC",{752,392,73,24}));motion.push_back(&button(Param::scaleLock,"SCALE LOCK",{674,420,151,20}));
        motion.push_back(&button(Param::play,"PLAY",{24,363,140,24}));motion.push_back(&label("STEP PITCH",24,332,140,true));
        const StringArray notes{"C","C♯","D","E♭","E","F","F♯","G","A♭","A","B♭","B"};
        constexpr int whiteNotes[]{0,2,4,5,7,9,11};
        for(unsigned i=0;i<7;++i){auto& b=button(offset(Param::note0,static_cast<unsigned>(whiteNotes[i])),notes[whiteNotes[i]],{189+69*static_cast<int>(i),451,68,43});b.setColour(TextButton::buttonColourId,colour(0x697783));b.setColour(TextButton::buttonOnColourId,colour(0xC3D5D7));b.setColour(TextButton::textColourOnId,colour(0x24343D));}
        constexpr int blackNotes[]{1,3,6,8,10}, slots[]{1,2,4,5,6};
        for(unsigned i=0;i<5;++i)button(offset(Param::note0,static_cast<unsigned>(blackNotes[i])),notes[blackNotes[i]],{189+69*slots[i]-24,451,48,27});
        showMotion(false);setSize(860,510);refresh();startTimerHz(30);
    }
    ~Editor() override {
        stopTimer();
        efxTab.onClick=nullptr;motionTab.onClick=nullptr;
        for(auto& c:owned){
            if(auto* s=dynamic_cast<Slider*>(c.get())){s->onValueChange=nullptr;s->onDragStart=nullptr;s->onDragEnd=nullptr;}
            if(auto* b=dynamic_cast<Button*>(c.get()))b->onClick=nullptr;
            if(auto* box=dynamic_cast<ComboBox*>(c.get()))box->onChange=nullptr;
        }
        vm.finishAll();
        bindings.clear();placements.clear();efx.clear();motion.clear();
        for(auto& c:owned)c->setLookAndFeel(nullptr);
        owned.clear();setLookAndFeel(nullptr);
    }
    void resized() override { chassis.setBounds(getLocalBounds()); for(const auto& a:placements)a.first->setBounds(a.second); }
    // Message-thread host sync entry; also used by native regression tests.
    void synchronizeFromModel(){refresh();}
private:
    struct Binding { Param id;std::function<void(float)> update; };
    template<class T> T& own(Rectangle<int> r) {
        auto item=std::make_unique<T>();auto& c=*item;addAndMakeVisible(c);placements.push_back({&c,r});owned.push_back(std::move(item));return c;
    }
    Label& label(String s,int x,int y,int w,bool centre=false) {
        auto& l=own<Label>({x,y,w,13});l.setText(s,dontSendNotification);l.setFont(Font(FontOptions(10.f)));l.setColour(Label::textColourId,sub);
        l.setJustificationType(centre?Justification::centred:Justification::centredLeft);l.setInterceptsMouseClicks(false,false);return l;
    }
    void textButton(TextButton& b,String s,Rectangle<int> r){addAndMakeVisible(b);b.setButtonText(s);placements.push_back({&b,r});}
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
        if(rotary){s.setRotaryParameters(MathConstants<float>::pi*1.25f,MathConstants<float>::pi*2.75f,true);s.setTextBoxStyle(Slider::NoTextBox,false,0,0);}
        else s.setTextBoxStyle(vertical?Slider::TextBoxBelow:Slider::TextBoxRight,false,vertical?40:42,17);
        s.setDoubleClickReturnValue(true,limits.initial);s.setValue(vm.value(id),dontSendNotification);
        s.setScrollWheelEnabled(false);s.setTooltip(name);s.setWantsKeyboardFocus(true);
        s.onDragStart=[this,id]{vm.begin(id);};
        s.onDragEnd=[this,id]{vm.end(id);refresh();};
        s.onValueChange=[this,id,&s]{vm.edit(id,static_cast<float>(s.getValue()));refresh();};
        bindings.push_back({id,[&s](float v){if(std::abs(s.getValue()-v)>0.0001)s.setValue(v,dontSendNotification);}});
        return s;
    }
    void refresh(){vm.refresh();const auto changed=vm.takeChanges();if(changed.none())return;for(auto& b:bindings)if(changed.test(index(b.id)))b.update(vm.value(b.id));}
    void timerCallback() override { refresh(); }
    void showMotion(bool m){vm.finishAll();for(auto* c:efx)c->setVisible(!m);for(auto* c:motion)c->setVisible(m);efxTab.setToggleState(!m,dontSendNotification);motionTab.setToggleState(m,dontSendNotification);refresh();}
    EditorViewModel vm;OpticalLook look;Chassis chassis;TextButton efxTab,motionTab;TooltipWindow tooltip{this,600};
    std::vector<std::unique_ptr<Component>> owned;std::vector<std::pair<Component*,Rectangle<int>>> placements;
    std::vector<Binding> bindings;std::vector<Component*> efx,motion;
};

} // namespace rappson
