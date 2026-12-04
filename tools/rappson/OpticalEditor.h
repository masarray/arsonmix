// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorViewModel.h"
#include "ParameterIds.h"
#include "CreativeControls.h"
#include "PresetFiles.h"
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
    void setMotion(bool value){if(motion!=value){motion=value;repaint();}}
    void paint(Graphics& g) override {
        const auto sx=getWidth()/860.f,sy=getHeight()/510.f;g.addTransform(AffineTransform::scale(sx,sy));
        auto plate=[&](Rectangle<float> r,uint32_t top,uint32_t bottom,float rad){g.setGradientFill(ColourGradient(colour(top),0,r.getY(),colour(bottom),0,r.getBottom(),false));g.fillRoundedRectangle(r,rad);};
        plate({0,0,860,510},0x525D67,0x101820,12);plate({3,3,854,504},0x414750,0x1A222B,9);
        plate({4,4,852,35},0x505965,0x28313B,7);plate({8,85,844,204},0x353E47,0x202832,9);
        plate({198,90,464,188},0x0B151D,0x35434B,11);plate({202,94,456,180},0x142B35,0x091820,8);
        plate({16,324,828,50},0x303a43,0x202b34,6);
        if(motion){
            plate({16,380,174,61},0x18232d,0x101a23,6);
            plate({198,326,462,115},0x142631,0x101b25,7);
            plate({666,326,178,115},0x1d2b35,0x16222c,6);
        }else plate({16,380,828,61},0x18232d,0x101b24,7);
        plate({186,448,488,51},0x0c161e,0x26343d,5);
        // No simulated signal levels in an offline editor.
        plate({675,54,157,5},0x111a22,0x111a22,2);
        plate({675,72,157,5},0x111a22,0x111a22,2);
        g.setColour(sub);g.setFont(Font(FontOptions(9.f)));
        g.drawText("IN",650,50,22,12,Justification::centredRight);
        g.drawText("OUT",646,68,26,12,Justification::centredRight);
        g.setColour(sub);g.setFont(Font(FontOptions(16.f)));g.drawText("RappSon",18,9,100,23,Justification::centredLeft);
        g.setFont(Font(FontOptions(10.f)));g.drawText("TARGET NOTE",216,103,100,15,Justification::centredLeft);
        g.setColour(cyan);g.setFont(Font(FontOptions(36.f)));g.drawText("—",216,136,125,56,Justification::centredLeft);
        g.setFont(Font(FontOptions(11.f)));g.setColour(sub);g.drawText("NO SIGNAL",352,157,288,32,Justification::centred);
        g.setFont(Font(FontOptions(9.f)));g.drawText("UI PREVIEW  ·  DSP NOT CONNECTED",16,470,166,20,Justification::centredLeft);
        g.drawText("SCALE  ·  CLICK NOTES",680,470,164,20,Justification::centredRight);
    }
private: bool motion=false;
};
class Editor final : public Component,private Timer {
public:
    explicit Editor(ParameterPort& p,PresetFiles* files=nullptr):vm(p),storage(files),otherBank(p.capture()) {
        owned.reserve(112);placements.reserve(112);bindings.reserve(72);efx.reserve(48);motion.reserve(24);
        setLookAndFeel(&look);setOpaque(true);addAndMakeVisible(canvas);canvas.addAndMakeVisible(chassis);
        buildPresetHeader();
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
        textButton(efxTab,"EFX",{343,296,86,23});textButton(motionTab,"MOTION",{430,296,86,23});efxTab.setComponentID("workspace.efx");motionTab.setComponentID("workspace.motion");
        efxTab.onClick=[this]{showMotion(false);};motionTab.onClick=[this]{showMotion(true);};
        buildFxWorkspace();
        for(unsigned i=0;i<8;++i)motion.push_back(&slider(offset(Param::step0,i),"Motion Step "+String(i+1),{207+56*static_cast<int>(i),331,45,95},false,true));
        motion.push_back(&combo(Param::rate,{"1/2","1/4","1/8","1/16","1/32"},{674,347,72,24}));
        motion.push_back(&slider(Param::gate,"Gate",{752,347,73,24},false));
        motion.push_back(&slider(Param::motionMix,"Motion Mix",{674,392,72,24},false));
        motion.push_back(&button(Param::sync,"SYNC",{752,392,73,24}));motion.push_back(&button(Param::scaleLock,"SCALE LOCK",{674,420,151,20}));
        motion.push_back(&button(Param::play,"PLAY",{24,363,140,24}));motion.push_back(&button(Param::motionLoop,"LOOP",{24,391,140,24}));motion.push_back(&label("STEP PITCH",24,332,140,true));
        motion.push_back(&label("RATE",674,332,72,true));motion.push_back(&label("GATE",752,332,73,true));motion.push_back(&label("MIX",674,377,72,true));
        const StringArray notes{"C","C♯","D","E♭","E","F","F♯","G","A♭","A","B♭","B"};
        constexpr int whiteNotes[]{0,2,4,5,7,9,11};
        for(unsigned i=0;i<7;++i){auto& b=button(offset(Param::note0,static_cast<unsigned>(whiteNotes[i])),notes[whiteNotes[i]],{189+69*static_cast<int>(i),451,68,43});b.setColour(TextButton::buttonColourId,colour(0x697783));b.setColour(TextButton::buttonOnColourId,colour(0xC3D5D7));b.setColour(TextButton::textColourOnId,colour(0x24343D));}
        constexpr int blackNotes[]{1,3,6,8,10}, slots[]{1,2,4,5,6};
        for(unsigned i=0;i<5;++i)button(offset(Param::note0,static_cast<unsigned>(blackNotes[i])),notes[blackNotes[i]],{189+69*slots[i]-24,451,48,27});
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
        bindings.clear();placements.clear();efx.clear();motion.clear();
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
        auto& prev=action("‹",{244,9,31,24},[this]{relativePreset(-1);});prev.setEnabled(vm.canRestore());
        auto& next=action("›",{585,9,31,24},[this]{relativePreset(1);});next.setEnabled(vm.canRestore());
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
            w.power=&button(offset(Param::fx0,i),"•",{});w.power->setTooltip("Enable "+uiText(fxSpecs[i].name));efx.push_back(w.power);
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
        vm.edit(Param::fxOrder,static_cast<float>(encodeOrder(moveFx(order,from,static_cast<unsigned>(to)))));refresh();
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
            place(w.select,{x+(slot>=3?14:0),326,slot>=3?75:89,23});
            place(w.power,{x+91,326,18,23});
            if(w.mix)place(w.mix,{x,352,110,20});
            if(w.handle)place(w.handle,{x,326,14,23});
        }
    }
    void updateFxReadout(){
        if(!fxTitle)return;
        const auto i=pad?pad->selectedForDisplay():static_cast<unsigned>(vm.value(Param::fxSelected));
        for(unsigned n=0;n<fxWidgets.size();++n)fxWidgets[n].select->setToggleState(n==i,dontSendNotification);
        const auto& spec=fxSpecs[i];
        fxTitle->setText(uiText(spec.name).toUpperCase(),dontSendNotification);
        fxXName->setText(uiText(spec.xName).toUpperCase(),dontSendNotification);
        fxYName->setText(uiText(spec.yName).toUpperCase(),dontSendNotification);
        fxXValue->setText(String(roundToInt(vm.value(offset(Param::fxX0,i))))+" "+uiText(spec.xUnit),dontSendNotification);
        fxYValue->setText(String(roundToInt(vm.value(offset(Param::fxY0,i))))+" "+uiText(spec.yUnit),dontSendNotification);
    }
    void refresh(){
        vm.refresh();const auto changed=vm.takeChanges();
        if(changed.any()){
            for(auto& b:bindings)if(changed.test(index(b.id)))b.update(vm.value(b.id));
            if(changed.test(index(Param::fxOrder)))layoutFx();
            if(pad){pad->sync();updateFxReadout();}
            syncPreset();
        }
        if(undoButton)undoButton->setEnabled(vm.canUndo());
        const auto audition=vm.auditioning();
        if(applyButton)applyButton->setVisible(audition);
        if(cancelButton)cancelButton->setVisible(audition);
        if(saveButton)saveButton->setEnabled(vm.canRestore()&&storage&&!audition);
        if(compareButton)compareButton->setEnabled(vm.canRestore()&&!audition);
    }
    void timerCallback() override { refresh(); }
    void showMotion(bool m){if(pad)pad->endDrag();showInsertion(-1);vm.finishAll();chassis.setMotion(m);for(auto* c:efx)c->setVisible(!m);for(auto* c:motion)c->setVisible(m);efxTab.setToggleState(!m,dontSendNotification);motionTab.setToggleState(m,dontSendNotification);refresh();}
    EditorViewModel vm;OpticalLook look;Component canvas;Chassis chassis;TextButton efxTab,motionTab;TooltipWindow tooltip{this,600};
    PresetFiles* storage=nullptr;
    Snapshot otherBank{};
    std::array<Snapshot,5> factoryBank{};
    std::array<Snapshot,4> userBank{};
    std::array<bool,4> userValid{};
    bool bankB=false;
    ComboBox* preset=nullptr;
    TextButton* undoButton=nullptr;
    TextButton* compareButton=nullptr;
    TextButton *applyButton=nullptr,*cancelButton=nullptr,*saveButton=nullptr;
    FxPad* pad=nullptr;
    Label *fxTitle=nullptr,*fxXName=nullptr,*fxYName=nullptr,*fxXValue=nullptr,*fxYValue=nullptr;
    Component* insertion=nullptr;
    struct FxWidgets {TextButton* select=nullptr;TextButton* power=nullptr;Slider* mix=nullptr;FxDragHandle* handle=nullptr;};
    std::array<FxWidgets,7> fxWidgets{};
    std::vector<std::unique_ptr<Component>> owned;std::vector<std::pair<Component*,Rectangle<int>>> placements;
    std::vector<Binding> bindings;std::vector<Component*> efx,motion;
};

} // namespace rappson
