// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EnhancerProcessor.h"
#include "enhancer/Presets.h"
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPowerControl.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include "../../src/native_mixer/NativeSvgMenu.h"
#include "../../src/MixerLedMeter.h"
#include "../../src/native_mixer/NativeMixerMeterArtwork.h"
#include <NativeEnhancerArtwork.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>
#include <optional>

namespace armix::builtin_fx {
// The common window hosts this view. CONTROL publishes only ACKed parameters
// from the retained live insert; neither a closed window nor this view owns DSP.
class EnhancerNativeEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    using Parameters=enhancer::Parameters;
    using Reply=std::function<void(bool)>;
    struct Host {
        std::function<bool()> canEdit;
        std::function<bool(Parameters,std::uint64_t,Reply)> submit;
        std::function<armix::ui::BuiltInFxBypass()> bypass;
        std::function<void()> toggle;
        bool detached=false;
    };
    explicit EnhancerNativeEditor(EnhancerProcessor& p):AudioProcessorEditor(p),processor(p),accepted(p.accepted()){
        setOpaque(true);setResizable(true,false);setResizeLimits(650,296,1860,846);
        if(auto* c=getConstrainer())c->setFixedAspectRatio(1860.0/846.0);
        for(unsigned i=0;i<knobs.size();++i){
            auto& k=knobs[i];auto& v=values[i];
            k.setComponentID(ids[i]);k.setName(labels[i]);k.setTitle(labels[i]);
            k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);k.setLookAndFeel(&look);
            k.setRange(i==5?-12.:0.,i==5?6.:1.,i==5?.1:.01);k.setWantsKeyboardFocus(true);
            const auto initial=Parameters{};
            k.setDoubleClickReturnValue(true,get(initial,i));
            k.onDragStart=[this,i]{dragging[i]=true;};
            k.onDragEnd=[this,i]{dragging[i]=false;update();};
            k.onValueChange=[this,i]{edit(i,float(knobs[i].getValue()));};
            addAndMakeVisible(k);
            v.setColour(juce::Label::textColourId,juce::Colour(0xfff5f5f5));
            v.setFont(juce::FontOptions(15.f,juce::Font::bold));v.setJustificationType(juce::Justification::centred);v.setComponentID(juce::String(ids[i])+".lcd");
            v.setInterceptsMouseClicks(false,false);addAndMakeVisible(v);
        }
        for(auto* k:{&prev,&next,&preset,&smart,&ab,&settings}){
            k->setLookAndFeel(&look);k->setWantsKeyboardFocus(true);addAndMakeVisible(*k);
        }
        addAndMakeVisible(close);addAndMakeVisible(power);
        prev.setComponentID("prev"); next.setComponentID("next"); preset.setComponentID("preset");
        close.setComponentID("close"); ab.setComponentID("ab"); settings.setComponentID("settings");
        prev.setTitle("Previous preset");next.setTitle("Next preset");preset.setTitle("Factory preset");
        power.setTitle("Enhancer rack power");smart.setTitle("Smart adaptive protection");
        smart.setComponentID("smart");power.setComponentID("enhancer.power");
        smart.setToggleable(true);
        prev.onClick=[this]{step(-1);};next.onClick=[this]{step(1);};
        preset.onClick=[this]{showPresets();};
        smart.onClick=[this]{auto p=shown();p.smart=!p.smart;request(p);};
        power.onClick=[this]{if(host.toggle)host.toggle();};
        close.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        ab.setToggleable(true);
        ab.setClickingTogglesState(false);
        ab.onClick=[this]{compare();};
        settings.onClick=[this]{
            auto menu=armix::native_mixer::makeMixerSvgMenu();
            menu.addItem(1,"Reset to Signature Finish");menu.addItem(2,"Reset trim to 0 dB");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&settings),
                [safe=juce::Component::SafePointer<EnhancerNativeEditor>(this)](int choice){
                    if(!safe||!safe->isShowing())return;
                    if(choice==1)safe->choosePreset(1);
                    if(choice==2){auto p=safe->shown();p.trimDb=0;safe->request(p);}
                });
        };
        close.setTitle("Close Enhancer");ab.setTitle("Compare A/B");settings.setTitle("Enhancer settings");
        setSize(930,423);update();
    }
    ~EnhancerNativeEditor()override {
        stopTimer();
        for(auto& k:knobs)k.setLookAndFeel(nullptr);
        for(auto* k:{&prev,&next,&preset,&smart,&ab,&settings})k->setLookAndFeel(nullptr);
    }
    void bindHost(Host h){host=std::move(h);update();}
    bool choosePreset(unsigned index){
        if(index>=enhancer::presets.size())return false;
        return request(enhancer::presets[index].params);
    }
    void setHostVisible(bool up){
        if(up){update();startTimerHz(24);}else{stopTimer();meters={};dragging.fill(false);knobEdit=false;draft.reset();}
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff15171b));
        juce::Graphics::ScopedSaveState saved(g);
        g.addTransform(juce::AffineTransform::scale(float(getWidth())/1860.f,float(getHeight())/846.f));
        for(float x:{333.f,1219.f}){
            const float intensity=.36f+.64f*bassPulse;
            const juce::Rectangle<float> r{x,802,310,23};
            g.setColour(juce::Colour(0xff06090f));g.fillRect(r);
            if(!look.lampsOn)continue;
            juce::ColourGradient glow(juce::Colour(0xff003c65),x,802,juce::Colour(0xff003c65),x,825,false);
            glow.addColour(.50,juce::Colour(0xff00baff).interpolatedWith(juce::Colour(0xff05111b),1.f-intensity));
            g.setGradientFill(glow);g.fillRect(r);
            g.setColour(juce::Colour(0xffb5ffff).withMultipliedAlpha(intensity));g.fillRoundedRectangle(x+19,812,272,3.6f,1.8f);
        }
        image(g,"body_bass_light_apertures_png",{0,0,1860,846});
        image(g,"brand_header_transparent_png",{82,29,648,92});
        image(g,"brand_footer_transparent_png",{670,698,446,75});
        for(float x:{66.f,265.f}){
            image(g,"tube_off_tight_png",{x,237,215,378});
            if(look.lampsOn&&heater>0){juce::Graphics::ScopedSaveState optics(g);g.setOpacity(heater);image(g,"tube_on_tight_png",{x,237,215,378});}
        }
        title(g,"HARMONIC CORE",{82,184,370,42},25);
        title(g,"SIGNATURE VOICING",{510,184,728,42},26);
        title(g,"MUSICAL FINISHER",{1275,184,309,42},25);
        title(g,"OUTPUT",{1612,184,184,42},25);
        for(unsigned i=0;i<6;++i){
            const auto r=valueRects[i];
            image(g,i==0?"display_enhance_png":i==5?"display_trim_png":"display_blank_png",r);
            if(i<5)title(g,labels[i],r.translated(0,r.getHeight()+2).withHeight(34),25);
        }
        title(g,"TRIM",{1315,711,136,45},26,juce::Colour(0xff21160f));
        paintMeters(g);
        if(message.isNotEmpty())title(g,message,{650,766,470,28},20,juce::Colour(0xffffc778));
    }
    void paintOverChildren(juce::Graphics& g)override{
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),scaled({0,0,1860,145}).getHeight(),state);
    }
    void resized()override{
        prev.setBounds(scaled({750,45,79,79}));preset.setBounds(scaled({833,45,356,79}));
        next.setBounds(scaled({1193,45,79,79}));power.setBounds(scaled({1359,45,79,79}));
        ab.setBounds(scaled({1476,45,141,79}));settings.setBounds(scaled({1625,45,79,79}));close.setBounds(scaled({1708,45,79,79}));
        smart.setBounds(scaled({73,691,231,93}));
        const std::array<juce::Rectangle<float>,6> dial{{{1285,240,284,284},{490,279,186,186},{688,279,186,186},{886,279,186,186},{1084,279,186,186},{1445.5f,682.5f,105,105}}};
        for(unsigned i=0;i<6;++i){
            knobs[i].setBounds(scaled(dial[i]));values[i].setBounds(scaled(valueRects[i]));
            values[i].setFont(juce::FontOptions(float(getHeight())/846.f*(i==5?31.f:30.f),juce::Font::bold));
        }
    }
private:
    static constexpr int meterRows=20;
    inline static constexpr std::array<const char*,6> ids{"amount","bass","body","detail","width","trimDb"};
    inline static constexpr std::array<const char*,6> labels{"ENHANCE","BASS","BODY","DETAIL","WIDTH","TRIM"};
    inline static const std::array<juce::Rectangle<float>,6> valueRects{{{1340,536,175,43},{519,488,128,55},{717,488,128,55},{915,488,128,55},{1113,488,128,55},{1568,697,225,70}}};
    juce::Rectangle<int> scaled(juce::Rectangle<float> r)const {
        return r.transformedBy(juce::AffineTransform::scale(float(getWidth())/1860.f,float(getHeight())/846.f)).getSmallestIntegerContainer();
    }
    static void image(juce::Graphics& g,const char* name,juce::Rectangle<float> r){
        // Cache original decoded RGBA at full precision; no tint, overlay, or
        // intermediate low-opacity canvas on the active face.
        int length=0;auto* data=NativeEnhancerArtworkBinary::getNamedResource(name,length);
        if(data&&length>0)g.drawImage(juce::ImageCache::getFromMemory(data,length),r,juce::RectanglePlacement::stretchToFit);
    }
    static void title(juce::Graphics& g,const juce::String& t,juce::Rectangle<float> r,float size,juce::Colour ink=juce::Colour(0xfff2f3f5)){
        g.setColour(ink);g.setFont(juce::FontOptions(size,juce::Font::bold));g.drawText(t,r,juce::Justification::centred);
    }
    static void approvedPowerFace(juce::Graphics& g,juce::Rectangle<float> r,armix::ui::FxCaptionPower state,bool enabled,bool over,bool down,bool focus){
        using Power=armix::ui::FxCaptionPower;
        const bool active=state==Power::active,bypassed=state==Power::bypassed||state==Power::inheritedBypass;
        const bool interactive=enabled&&(active||state==Power::bypassed);
        over=over&&interactive;down=down&&interactive;
        const auto asset=active?(down?"key_power_on_pressed_png":over?"key_power_on_hover_png":"key_power_on_png"):
            bypassed?(down?"key_power_off_pressed_png":over?"key_power_off_hover_png":"key_power_off_png"):"key_neutral_png";
        image(g,asset,r);
        const auto centre=r.getCentre();const float u=r.getHeight()/79.f;
        if(enabled&&focus&&!over&&!down){
            const auto edge=juce::Colour(0xffa2dce9);
            g.setGradientFill(juce::ColourGradient(edge.withAlpha(.52f),centre.x,centre.y,
                edge.withAlpha(0.f),centre.x+r.getWidth()*.44f,centre.y,true));
            g.fillRoundedRectangle(r.reduced(3*u),4*u);
        }
        // Retain the approved machined PNG face; use the canonical accepted power ink.
        g.setColour(armix::ui::sonKuCaptionInk(state,enabled,over,down).ink);
        juce::Path icon;icon.addCentredArc(centre.x,centre.y,14*u,14*u,0,
            juce::degreesToRadians(38.f),juce::degreesToRadians(322.f),true);
        icon.startNewSubPath(centre.x,centre.y-17*u);icon.lineTo(centre.x,centre.y-u);
        g.strokePath(icon,juce::PathStrokeType(4*u,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    class Look final : public juce::LookAndFeel_V4 {
    public:
        bool lampsOn=true;
        void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool over,bool down)override{
            const auto id=b.getComponentID();const char* name=nullptr;
            if(id=="smart")name=!lampsOn?"smart_wide_off_png":down?"smart_wide_pressed_png":over?"smart_wide_hover_png":b.getToggleState()?"smart_wide_on_png":"smart_wide_off_png";
            else if(id=="ab")name=!lampsOn?"header_ab_normal_png":down?"header_ab_pressed_png":over?"header_ab_hover_png":b.getToggleState()?"header_ab_selected_png":"header_ab_normal_png";
            else if(id=="preset")name=down?"header_preset_pressed_png":over?"header_preset_hover_png":"header_preset_normal_png";
            else name=down?"key_pressed_png":over?"key_hover_png":"key_neutral_png";
            image(g,name,b.getLocalBounds().toFloat());
        }
        void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool,bool)override{
            const auto id=b.getComponentID();
            const auto r=b.getLocalBounds().toFloat();const auto c=r.getCentre();
            const float u=r.getHeight()/79.f;
            g.setColour(juce::Colour(0xfff3f5f8));
            juce::Path icon;
            const auto line=[&](float x,float y){icon.lineTo(c.x+x*u,c.y+y*u);};
            auto begin=[&](float x,float y){icon.startNewSubPath(c.x+x*u,c.y+y*u);};
            if(id=="prev"||id=="next"){float d=id=="prev"?1.f:-1.f;begin(7*d,-12);line(-5*d,0);line(7*d,12);}
            else if(id=="settings"){
                for(int i=0;i<32;++i){float a=float(i)*juce::MathConstants<float>::twoPi/32.f;float radius=(i%4==0||i%4==3)?15.f:11.5f;float x=std::cos(a)*radius,y=std::sin(a)*radius;if(i==0)begin(x,y);else line(x,y);}icon.closeSubPath();
                icon.addEllipse(c.x-5*u,c.y-5*u,10*u,10*u);
            }else if(id=="preset"){
                g.setFont(juce::FontOptions(25*u,juce::Font::bold));g.drawFittedText(b.getButtonText(),r.reduced(18*u,0).withTrimmedRight(25*u).toNearestInt(),juce::Justification::centred,1);
                icon.startNewSubPath(r.getRight()-38*u,c.y-4*u);icon.lineTo(r.getRight()-30*u,c.y+4*u);icon.lineTo(r.getRight()-22*u,c.y-4*u);
            }else{title(g,b.getButtonText(),r,26*u,id=="smart"&&!lampsOn?juce::Colour(0xff8c9498):id=="smart"&&b.getToggleState()?juce::Colour(0xffffc36a):juce::Colour(0xfff3f5f8));}
            if(!icon.isEmpty())g.strokePath(icon,juce::PathStrokeType(4*u,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
        void drawRotarySlider(juce::Graphics& g,int,int,int,int,float pos,float,float,juce::Slider& s)override{
            const float d=float(std::min(s.getWidth(),s.getHeight()));const auto r=s.getLocalBounds().toFloat().withSizeKeepingCentre(d,d);
            juce::Graphics::ScopedSaveState saved(g);
            g.addTransform(juce::AffineTransform::scale(d/325.f).translated(r.getX(),r.getY()));
            const juce::Point<float> c{162.5f,162.5f};
            g.setColour(juce::Colour(0xff080e16));g.fillEllipse(12,12,301,301);
            const int lit=lampsOn?juce::roundToInt(pos*20.f):0;
            struct Band{float inner,outer;juce::uint32 colour;};
            constexpr Band bands[]={{117,146,0xff006bc9},{119.5f,144,0xff02a8fd},{122,141.5f,0xff00c9ff},{124,139.5f,0xff23e4ff},{126.3f,137.5f,0xff6ef6ff},{129,135,0xffc2ffff},{131,133,0xffecffff}};
            const float start=juce::degreesToRadians(225.f),end=juce::degreesToRadians(225.f+lit*13.5f);
            if(lit>0)for(const auto& b:bands){
                juce::Path path;path.addPieSegment(c.x-b.outer,c.y-b.outer,b.outer*2,b.outer*2,start,end,b.inner/b.outer);
                g.setColour(juce::Colour(b.colour));g.fillPath(path);
            }
            image(g,"knob_grille_270_png",{0,0,325,325});
            const float cap=325.f*.773f;const juce::Rectangle<float> cr{c.x-cap/2,c.y-cap/2,cap,cap};
            // Material and directional highlights belong to the stationary cap.
            image(g,"knob_cap_png",cr);
            const float markerAngle=juce::degreesToRadians(135.f+270.f*pos);
            const juce::Point<float> axis{std::cos(markerAngle),std::sin(markerAngle)};
            // Only the inset LED moves. Each vector stroke has rounded machined
            // ends; bounded width/alpha avoids a blur image or rotating metal.
            const auto stroke=[&](float width,float inner,float outer,juce::Colour colour){
                juce::Path pointer;pointer.startNewSubPath(c+axis*(cap*inner));
                pointer.lineTo(c+axis*(cap*outer));
                g.setColour(colour);
                g.strokePath(pointer,juce::PathStrokeType(cap*width,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            };
            stroke(.084f,.285f,.413f,juce::Colour(0x990c0804));
            stroke(.073f,.2915f,.4085f,juce::Colour(0xff050709));
            stroke(.054f,.302f,.400f,juce::Colour(0xff052631));
            if(lampsOn){
                stroke(.049f,.3035f,.3965f,juce::Colour(0xb300d1ff));
                stroke(.039f,.3015f,.3985f,juce::Colour(0xff06f0ff));
                stroke(.020f,.299f,.401f,juce::Colour(0xffdcffff));
            }else stroke(.039f,.3015f,.3985f,juce::Colour(0xff26353a));
        }
    } look;
    EnhancerProcessor& processor;Host host;
    std::array<juce::Slider,6> knobs;
    std::array<juce::Label,6> values;
    juce::TextButton prev{juce::String::fromUTF8("\xe2\x80\xb9")},next{juce::String::fromUTF8("\xe2\x80\xba")},preset{"Factory preset"},
        smart{"SMART"},ab{"A / B"},settings{""};
    armix::ui::FxCaptionPowerControl power{"Enhancer rack power",armix::ui::FxCaptionPowerFace::graphite,&approvedPowerFace};
    armix::ui::FloatingCloseButton close{"Close Enhancer"};
    std::optional<Parameters> alternate;
    Parameters accepted;std::optional<Parameters> flight,draft;
    armix::ui::BuiltInFxBypass state=armix::ui::BuiltInFxBypass::none;
    juce::String message;
    std::uint64_t draftBase=0,flightRevision=0;
    std::array<armix::ui::meter::LaneState,2> meters{};
    float heater=0.f,bassPulse=0.f;
    juce::Rectangle<int> tubeBounds()const{return scaled({60,237,430,378});}
    bool syncing=false;
    static float get(Parameters p,unsigned i){
        switch(i){case 0:return p.amount;case 1:return p.bass;case 2:return p.body;case 3:return p.detail;
            case 4:return p.width;default:return p.trimDb;}
    }
    static bool same(Parameters a,Parameters b){
        for(unsigned i=0;i<6;++i)if(get(a,i)!=get(b,i))return false;
        return a.smart==b.smart;
    }
    Parameters shown()const{return draft.value_or(flight.value_or(accepted));}
    std::array<bool,ids.size()> dragging{};
    bool knobEdit=false;
    bool gestureActive()const{
        return std::any_of(dragging.begin(),dragging.end(),[](bool value){return value;});
    }
    void setMessage(juce::String next){
        if(message==next)return;
        message=std::move(next);
        repaint(scaled({650,766,470,28}));
    }
    void edit(unsigned i,float v){
        if(syncing)return;
        knobEdit=true;
        auto p=shown();switch(i){case 0:p.amount=v;break;case 1:p.bass=v;break;case 2:p.body=v;break;
            case 3:p.detail=v;break;case 4:p.width=v;break;default:p.trimDb=v;break;}
        request(p);
    }
    bool request(Parameters p){
        if(!host.canEdit||!host.canEdit()||!p.valid()){update();return false;}
        if(!same(p,shown())){
            if(!draft)draftBase=flight?flightRevision:processor.revision();
            draft=p;
        }
        // Detached edits have a synchronous CONTROL receipt. Do not lose
        // the final knob turn when the user closes before the next UI tick.
        setMessage({});
        if(host.detached)drain();
        update();return !host.detached||message.isEmpty();
    }
    void compare(){
        if(!host.canEdit||!host.canEdit()||draft||flight||gestureActive())return;
        const auto from=processor.accepted();
        const auto to=alternate.value_or(Parameters{});
        if(same(from,to))return;
        draftBase=processor.revision();draft=to;
        setMessage({});
        drain(from); // no optimistic A/B swap; only the matching PCM receipt commits it
        update();
    }
    void drain(std::optional<Parameters> compareFrom={}){
        if(!draft||flight||!host.submit)return;
        if(!host.canEdit||!host.canEdit()){draft.reset();update();return;}
        const auto nextValue=*draft;draft.reset();
        if(draftBase!=processor.revision()){
            setMessage("State changed; adjust again");update();return;
        }
        if(same(nextValue,accepted))return;
        if(draftBase==std::numeric_limits<std::uint64_t>::max())return;
        flight=nextValue;flightRevision=draftBase+1;
        const auto completion=[safe=juce::Component::SafePointer<EnhancerNativeEditor>(this),compareFrom,nextValue,revision=flightRevision](bool ok){
            if(!safe)return;
            if(compareFrom&&ok&&safe->processor.revision()==revision&&same(safe->processor.accepted(),nextValue)){
                safe->alternate=*compareFrom;
                safe->ab.setToggleState(!safe->ab.getToggleState(),juce::dontSendNotification);
            }
            safe->flight.reset();
            if(!ok){safe->draft.reset();safe->setMessage("Edit not accepted");}
            safe->update();
        };
        if(!host.submit(nextValue,draftBase,completion)){
            flight.reset();setMessage("Mixer busy; try again");update();
        }
    }
    int factoryIndex(Parameters p)const{
        for(std::size_t i=0;i<enhancer::presets.size();++i)if(same(enhancer::presets[i].params,p))return int(i);
        return -1;
    }
    void step(int delta){
        const int n=int(enhancer::presets.size()), i=factoryIndex(shown());
        choosePreset(unsigned((i<0?(delta>0?0:n-1):(i+delta+n)%n)));
    }
    void showPresets(){
        auto menu=armix::native_mixer::makeMixerSvgMenu();const int i=factoryIndex(shown());
        for(std::size_t n=0;n<enhancer::presets.size();++n)
            menu.addItem(int(n+1),juce::String(std::string(enhancer::presets[n].name)),true,i==int(n));
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset)
            .withMinimumWidth(preset.getWidth()).withMaximumNumColumns(1),[safe=juce::Component::SafePointer<EnhancerNativeEditor>(this)](int choice){
            if(safe&&safe->isShowing()&&choice>0)safe->choosePreset(unsigned(choice-1));
        });
    }
    void update(){
        accepted=processor.accepted();const auto p=shown();
        const bool available=host.canEdit&&host.canEdit();
        const auto previous=state;
        state=host.bypass?host.bypass():armix::ui::BuiltInFxBypass::none;
        const bool lamps=state==armix::ui::BuiltInFxBypass::none;
        if(previous!=state){
            meters={};
            look.lampsOn=lamps;
            if(!lamps){heater=0.f;bassPulse=0.f;}
            power.repaint();smart.repaint();ab.repaint();
            for(auto& k:knobs)k.repaint();
            for(auto& v:values)v.setVisible(lamps);
            repaint();
        }
        // ENHANCE owns tube luminosity; live bass contributes only a small
        // modulation. Cold and hot photographs are composited, never tinted.
        const float baseHeat=.04f+.88f*std::pow(juce::jlimit(0.f,1.f,shown().amount),.66f);
        const float nextHeater=lamps&&host.canEdit?juce::jlimit(0.f,1.f,baseHeat+.08f*bassPulse):0.f;
        if(std::abs(heater-nextHeater)>.002f){heater=nextHeater;repaint(tubeBounds());}
        juce::ScopedValueSetter<bool> guard(syncing,true);
        for(unsigned i=0;i<knobs.size();++i){
            auto& k=knobs[i];
            if(!dragging[i]&&!k.isMouseButtonDown())k.setValue(get(p,i),juce::dontSendNotification);
            k.setEnabled(available);
            const auto v=k.getValue();
            values[i].setText(i==5?juce::String(v,1)+" dB":juce::String(juce::roundToInt(v*100))+"%",juce::dontSendNotification);
        }
        const bool drag=gestureActive();
        if(!drag&&!draft&&!flight)knobEdit=false;
        if(!drag&&!knobEdit){
            const auto index=factoryIndex(p);
            const auto label=index<0?juce::String("Custom"):juce::String(std::string(enhancer::presets[std::size_t(index)].name));
            if(preset.getButtonText()!=label)preset.setButtonText(label);
        }
        smart.setToggleState(p.smart,juce::dontSendNotification);
        power.present(armix::ui::captionPowerFromReadback(bool(host.bypass),state),
            available&&bool(host.bypass)&&bool(host.toggle)&&state!=armix::ui::BuiltInFxBypass::global&&state!=armix::ui::BuiltInFxBypass::rack);
        for(auto* b:{&prev,&next,&preset,&smart,&settings})b->setEnabled(available);
        ab.setEnabled(available&&!drag&&!draft&&!flight);
    }
    void paintMeters(juce::Graphics& g){
        constexpr float x=1610,y=240;
        image(g,"meter_housing_png",{x,y,184,360});
        for(unsigned side=0;side<2;++side){
            const float sx=x+6+25+38*float(side);
            juce::ColourGradient ramp(juce::Colour(0xfff74c25),sx,y+37,juce::Colour(0xff51ff28),sx,y+322,false);
            ramp.addColour(.22,juce::Colour(0xffffae25));ramp.addColour(.45,juce::Colour(0xffffff50));ramp.addColour(.68,juce::Colour(0xffbdff25));
            for(int row=0;row<meterRows;++row){
                const int fromBottom=meterRows-1-row;
                if(look.lampsOn&&(fromBottom<meters[side].lit||fromBottom==meters[side].markerRow(meterRows)))g.setGradientFill(ramp);
                else g.setColour(juce::Colour(0xff12202b));
                g.fillRect(sx-1,y+37+row*14.4f-1,20.f,13.f);
            }
        }
        image(g,"meter_grille_20x2_png",{x+6,y+9,184,360});
        g.setFont(juce::FontOptions(20.f));g.setColour(juce::Colour(0xfff2f3f5));
        for(int i=0;i<=5;++i)g.drawText(juce::String(-12*i),juce::Rectangle<float>{1697,y+26+56.f*i,66,28},juce::Justification::centred);
    }
    void timerCallback()override{
        enhancer::Insert::Observation o;
        const bool fresh=processor.pollObservation(o)&&o.epoch==processor.epoch();
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const auto db=[](float peak){return std::isfinite(peak)&&peak>0.f?20.f*std::log10(peak):-120.f;};
        bool changed=false;
        if(state!=armix::ui::BuiltInFxBypass::none||(fresh&&o.bypassed)){
            changed=meters[0].peak||meters[1].peak||meters[0].lit||meters[1].lit;
            meters={};
        }else{
            changed=meters[0].observe(fresh,fresh?db(o.peakL):-120.f,now,meterRows);
            changed=meters[1].observe(fresh,fresh?db(o.peakR):-120.f,now,meterRows)||changed;
        }
        if(!host.detached&&host.canEdit&&host.canEdit())processor.requestObservation();
        if(changed)repaint(scaled({1610,240,196,360}));
        const float target=look.lampsOn&&fresh&&!o.bypassed?o.bassPulse:0.f;
        const float nextPulse=bassPulse+(target-bassPulse)*(target>bassPulse?.85f:.24f);
        if(std::abs(nextPulse-bassPulse)>.002f){bassPulse=nextPulse;repaint(scaled({325,795,1210,44}));}
        update();drain();
    }
};
inline juce::AudioProcessorEditor* EnhancerProcessor::createEditor(){return new EnhancerNativeEditor(*this);}
} // namespace armix::builtin_fx
