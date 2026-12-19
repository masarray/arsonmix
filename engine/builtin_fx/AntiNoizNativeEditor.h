// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "AntiNoizProcessor.h"
#include "../../src/NativeTitaniumFxControls.h"
#include "../../src/FxParameterGesture.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include "../../src/native_mixer/NativeSvgMenu.h"
#include <NativeAntiNoizArtwork.h>
#include <functional>
#include <optional>

namespace armix::builtin_fx {
class AntiNoizNativeEditor final: public juce::AudioProcessorEditor, private juce::Timer {
    using P=AntiNoizProcessor;
    using S=P::Core::Settings;
    using M=P::Core::Mode;
    using D=anti_noiz::ManualExpander::Settings;
    using K=P::Control::Kind;
    using B=armix::ui::BuiltInFxBypass;
public:
    struct Preset {juce::String id,name;};
    static S guidedVocalGentle(){return factory(1);} // same factory preset as the editor menu
    struct Host {
        std::function<bool()> retained,canEdit;
        std::function<B()> bypass;
        std::function<void()> enableSlot;
        std::function<bool(K,S,std::function<void(bool)>)> submit;
        std::function<std::vector<Preset>()> userPresets;
        std::function<std::optional<S>(const juce::String&)> loadPreset;
        std::function<bool(const juce::String&)> savePreset;
    };
    explicit AntiNoizNativeEditor(P& p):AudioProcessorEditor(p),processor(p){
        setOpaque(true);
        for(auto& b:{&program,&save,&lcd,&pro,&learn,&learn2,&clear,&audition,
                     &manual,&gate,&spectral,&fixed,&smart})
            mount(*b);
        power.setComponentID("an.power");addAndMakeVisible(power);
        program.accent=0xff58d7ff;save.accent=0xff61e9ae;pro.accent=0xff9e9bff;
        learn.accent=learn2.accent=0xffffbc58;clear.accent=0xffff6c92;audition.accent=0xfff27bee;
        manual.accent=gate.accent=smart.accent=0xffffbc58;spectral.accent=fixed.accent=0xff58d7ff;
        program.setComponentID("an.program");save.setComponentID("an.save");lcd.setComponentID("an.lcd");lcd.flat=true;
        pro.setComponentID("an.pro");learn.setComponentID("an.learn");learn2.setComponentID("an.learn-pro");
        clear.setComponentID("an.clear");audition.setComponentID("an.audition");
        for(unsigned i=0;i<dials.size();++i)configure(dials[i],i,mainSpecs[i],true);
        for(unsigned i=0;i<parameters.size();++i)configure(parameters[i],i,proSpecs[i],false);
        for(unsigned i=0;i<modes.size();++i){
            auto& b=modes[i];mount(b);
            constexpr std::array<juce::uint32,4> colour{0xff58d7ff,0xff61e9ae,0xff9e9bff,0xfff27bee};
            b.accent=colour[i];b.setButtonText(modeName(M(i)));b.setComponentID("an.mode-"+juce::String(int(i)));
            b.setToggleable(true);b.onClick=[this,i]{discrete([i](S& x){x.mode=M(i);});};
        }
        for(unsigned i=0;i<tabs.size();++i){
            auto& b=tabs[i];mount(b);
            constexpr std::array<juce::uint32,3> colour{0xffffbc58,0xff58d7ff,0xff9e9bff};
            b.accent=colour[i];b.setButtonText(tabNames[i]);b.setComponentID("an.tab-"+juce::String(int(i)));
            b.setToggleable(true);b.onClick=[this,i]{tab=int(i);layout();sync();};
        }
        for(auto* b:{&manual,&gate,&spectral,&fixed,&smart})b->setToggleable(true);
        manual.onClick=[this]{discrete([](S& s){s.manual.enabled=!s.manual.enabled;});};
        gate.onClick=[this]{discrete([](S& s){s.manual.gate=!s.manual.gate;});};
        smart.onClick=[this]{discrete([](S& s){s.manual.smartVoice=!s.manual.smartVoice;});};
        spectral.onClick=[this]{discrete([](S& s){s.spectralEnabled=!s.spectralEnabled;});};
        fixed.onClick=[this]{discrete([](S& s){s.spectralManual=!s.spectralManual;});};
        power.onClick=[this]{if(!canEdit())return;if(hostGate()==B::insert){if(host.enableSlot)host.enableSlot();return;}
            if(!blocked())discrete([](S& s){s.enabled=!s.enabled;});};
        lcd.setTitle("Switch between gain reduction and noise spectrum");lcd.setTooltip("Click to switch between meters and spectrum.");lcd.onClick=[this]{if(!capturing()){spectrum=!spectrum;repaint(displayBounds());}};
        pro.onClick=[this]{expanded=!expanded;layout();sync();};
        program.onClick=[this]{openPresets();};save.onClick=[this]{showSave(!naming);};
        presetName.setComponentID("an.preset-name");presetName.setTitle("Name user preset");presetName.setInputRestrictions(60);
        presetName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff142329));
        presetName.setColour(juce::TextEditor::textColourId,juce::Colour(0xffcee7e2));addChildComponent(presetName);
        presetName.onReturnKey=[this]{if(naming&&canEdit()&&host.savePreset&&host.savePreset(presetName.getText().trim()))showSave(false);};
        presetName.onEscapeKey=[this]{showSave(false);};
        learn.onClick=learn2.onClick=[this]{command(K::learn);};
        clear.onClick=[this]{command(K::clearProfile);};
        audition.onClick=[this]{command(K::audition);};
        close.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        close.setComponentID("an.close");addAndMakeVisible(close);layout();sync();
    }
    ~AntiNoizNativeEditor()override{
        stopTimer();
        for(auto& w:dials)w.slider.setLookAndFeel(nullptr);
        for(auto& w:parameters)w.slider.setLookAndFeel(nullptr);
    }
    void bindHost(Host h){host=std::move(h);refresh();}
    void setHostVisible(bool visible){if(visible){refresh();startTimerHz(12);}else stopTimer();}
    void refresh(){
        const auto serial=observation.serial;
        if(retained())observation=processor.readObservation();
        else {observation={};edits.reset();}
        if(capturing())spectrum=true;
        flushEdits();
        sync();
        if(serial!=observation.serial){
            repaint(displayBounds());
            if(expanded)repaint(19,415+proShift,532,164);
        }
    }
    bool recallFactory(unsigned i){
        if(i>=factoryNames.size())return false;
        auto s=factory(i);s.enabled=processor.acceptedSettings().enabled;
        return send(K::settings,s);
    }
    bool recallUser(const juce::String& id){
        if(!canEdit()||!host.loadPreset)return false;
        if(const auto s=host.loadPreset(id))return send(K::settings,*s);
        return false;
    }
    void paint(juce::Graphics& g)override{
        auto b=getLocalBounds();
        const auto deck=b.withTrimmedTop(36);
        armix::native_mixer::HardwareArtwork::drawPopupChassis(g,deck);
        // The same satin tile/tint as the mixer; only shape the lower chassis
        // with directional highlights. No new texture decode or blur surface.
        const auto inner=deck.toFloat();
        auto lighting=juce::ColourGradient(juce::Colour(0x326d7479),inner.getTopLeft(),
            juce::Colour(0x6405080a),inner.getBottomLeft(),false);
        lighting.addColour(.24,juce::Colours::transparentBlack);
        lighting.addColour(.84,juce::Colour(0x15060709));
        g.setGradientFill(lighting);g.fillRect(deck);
        g.setColour(juce::Colour(0xff101315));g.drawRect(b);
        g.setColour(juce::Colour(0x58788086));g.drawVerticalLine(1,37.f,float(b.getBottom()-2));
        g.setColour(juce::Colour(0x32101213));g.drawVerticalLine(b.getRight()-2,37.f,float(b.getBottom()-2));
        armix::ui::titanium_fx::paintCaption(g,getWidth());
        label(g,"Anti Noiz",{16,0,140,36},13.f,true,juce::Justification::centredLeft,juce::Colour(0xffe5f3f9));
        label(g,"PRESET",{17,52,67,24},10.f);
        if(g.clipRegionIntersects(displayBounds()))drawDisplay(g);
        if(!expanded&&g.clipRegionIntersects(knobDeckBounds().withHeight(142))){
            drawKnobDeck(g);
            for(unsigned i=0;i<dials.size();++i){
                const int x=knobColumnX(i);
                label(g,mainSpecs[i].name,{x,253,knobColumnWidth(),18},11.f,true,juce::Justification::centred);
                const auto hint=i==0?(paintedExpander?"":"Expander off in this preset")
                                    :paintedDenoiseHint;
                label(g,hint,{x,375,knobColumnWidth(),16},10.f,false,juce::Justification::centred,
                    juce::Colour(0xffadc2cc));
            }
        }
        label(g,"SOURCE",{16,sourceY(),62,30},10.f);
        if(expanded&&g.clipRegionIntersects({19,415+proShift,532,231})){
            juce::Graphics::ScopedSaveState detail(g);
            g.setOrigin(0,proShift);
            drawProfessional(g);
        }
        const auto footer=juce::Rectangle<int>{16,footerY()-5,getWidth()-32,39};
        bevel(g,footer.toFloat(),5.f);
        label(g,status,{129,footerY(),getWidth()-149,29},10.f);
    }
    void paintOverChildren(juce::Graphics& g)override{
        auto gate=hostGate();
        if(gate==B::none&&retained()&&!processor.acceptedSettings().enabled)gate=B::insert;
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),armix::ui::titanium_fx::captionHeight,gate);
    }
    void mouseDown(const juce::MouseEvent& e)override{
        moving=e.mods.isLeftButtonDown()&&e.y<armix::ui::titanium_fx::captionHeight;
        if(moving)if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())dragger.startDraggingComponent(w,e);
    }
    void mouseDrag(const juce::MouseEvent& e)override{
        if(moving)if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())dragger.dragComponent(w,e,nullptr);
    }
    void mouseUp(const juce::MouseEvent&)override{moving=false;}
private:
    struct Spec{const char* id;const char* name;const char* unit;float lo,hi,step;float S::*root;float D::*detail;int page;};
    static constexpr std::array<Spec,2> mainSpecs{{
        {"pause-threshold","EXPANDER"," dBFS",-80,0,1,nullptr,&D::thresholdDb,-1},
        {"denoise-threshold","DENOISE"," dB",-20,20,.5f,&S::noiseOffsetDb,nullptr,-1}}};
    static constexpr std::array<Spec,17> proSpecs{{
        {"threshold","Threshold"," dBFS",-80,0,1,nullptr,&D::thresholdDb,0},
        {"ratio","Ratio",":1",1,20,.5f,nullptr,&D::ratio,0},
        {"range","Range"," dB",0,96,1,nullptr,&D::rangeDb,0},
        {"attack","Attack"," ms",.5f,20,.5f,nullptr,&D::attackMs,0},
        {"hold","Hold"," ms",0,500,5,nullptr,&D::holdMs,0},
        {"release","Release"," ms",10,1000,10,nullptr,&D::releaseMs,0},
        {"knee","Knee"," dB",0,18,1,nullptr,&D::kneeDb,0},
        {"learned-pause","Learned pause"," dB",0,48,.5f,&S::silenceDb,nullptr,0},
        {"reduction","Reduction"," dB",0,40,.5f,&S::cleanDb,nullptr,1},
        {"noise-offset","Threshold offset"," dB",-20,20,.5f,&S::noiseOffsetDb,nullptr,1},
        {"artifact","Artifact control","%",0,1,.01f,&S::artifactControl,nullptr,1},
        {"vocal","Vocal protection","%",0,1,.01f,&S::vocalProtection,nullptr,1},
        {"music","Music protection","%",0,1,.01f,&S::musicProtect,nullptr,1},
        {"hpf","Detector HPF"," Hz",20,500,10,nullptr,&D::hpHz,2},
        {"lpf","Detector LPF"," Hz",1000,20000,100,nullptr,&D::lpHz,2},
        {"margin","Noise margin"," dB",3,18,1,nullptr,&D::smartMarginDb,2},
        {"lift","Max threshold lift"," dB",0,24,1,nullptr,&D::smartMaxLiftDb,2}}};
    static constexpr std::array tabNames{"Expander","Spectral","Sidechain"};
    static constexpr std::array factoryNames{"Default","Vocal / Gentle","Vocal / Live","Gate / Pause mute","Smart / Room noise","Spectral / Learn"};
    static constexpr int proShift=-44; // Align the advanced deck just below the same LCD.
    static constexpr int compactWidth=480,advancedWidth=572,sideInset=17;
    juce::Rectangle<int> displayBounds()const noexcept{return {sideInset,90,getWidth()-2*sideInset,151};}
    juce::Rectangle<int> knobDeckBounds()const noexcept{return {sideInset,250,getWidth()-2*sideInset,140};}
    int knobColumnWidth()const noexcept{return (getWidth()-2*sideInset-6)/2;}
    int knobColumnX(unsigned i)const noexcept{return sideInset+int(i)*(knobColumnWidth()+6);}

    static S factory(unsigned i){
        if(i==0)return anti_noiz::NativeSession::roomStarter();
        S s;
        if(i==1){s.mode=M::Singing;s.cleanDb=8;s.silenceDb=0;s.manual.enabled=true;s.manual.thresholdDb=-55;
            s.manual.ratio=2;s.manual.rangeDb=18;s.manual.holdMs=150;s.manual.releaseMs=250;s.manual.kneeDb=6;}
        if(i==2){s.mode=M::Voice;s.cleanDb=12;s.silenceDb=0;s.spectralManual=true;s.manual.enabled=true;s.manual.thresholdDb=-48;
            s.manual.ratio=4;s.manual.rangeDb=40;s.manual.holdMs=120;s.manual.releaseMs=180;s.manual.kneeDb=4;s.vocalProtection=.75f;}
        if(i==3){s.mode=M::Voice;s.cleanDb=0;s.silenceDb=0;s.manual.enabled=true;s.manual.gate=true;s.manual.thresholdDb=-48;
            s.manual.rangeDb=96;s.manual.holdMs=160;s.manual.releaseMs=180;}
        if(i==4){s.mode=M::Voice;s.cleanDb=12;s.silenceDb=0;s.spectralManual=true;s.manual.enabled=true;s.manual.smartVoice=true;
            s.manual.thresholdDb=-55;s.manual.rangeDb=36;s.manual.holdMs=150;s.manual.releaseMs=220;s.manual.kneeDb=6;s.vocalProtection=.75f;}
        if(i==5){s.mode=M::Voice;s.cleanDb=12;s.silenceDb=0;s.spectralManual=true;s.artifactControl=.75f;s.vocalProtection=.75f;}
        return s;
    }
    struct Art {
        juce::Image knob=juce::ImageFileFormat::loadFrom(NativeAntiNoizArtworkBinary::antinoiz_cap_png,NativeAntiNoizArtworkBinary::antinoiz_cap_pngSize);
    };
    static const Art& art(){static const Art a;return a;}
    static void label(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> r,float size=11,bool bold=false,int align=juce::Justification::centredLeft,
                      juce::Colour ink=juce::Colour(0xffc1d7d8)){
        g.setColour(ink);g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(size,bold));
        g.drawFittedText(text,r,juce::Justification(align),1,.66f);
    }
    static void bevel(juce::Graphics& g,juce::Rectangle<float> r,float radius){
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff111b21),r.getTopLeft(),
            juce::Colour(0xff818d95),r.getBottomLeft(),false));
        g.fillRoundedRectangle(r,radius);
        g.setColour(juce::Colour(0xff10171c));g.fillRoundedRectangle(r.reduced(1.f),radius-1.f);
    }
    void drawKnobDeck(juce::Graphics& g)const{
        // One continuous titanium insert against the darker mixer chassis.
        // Both surfaces share a neutral blue-grey hue; depth comes from tone.
        // Paint static optics only where invalidated; no new image/filter.
        const auto plate=knobDeckBounds().toFloat();
        g.setColour(juce::Colour(0xdb080c10));g.fillRoundedRectangle(plate.translated(0.f,1.f).withHeight(141.f),7.f);
        auto rim=juce::ColourGradient(juce::Colour(0xff78838e),0.f,plate.getY(),
            juce::Colour(0xff454e58),0.f,plate.getBottom(),false);
        rim.addColour(.22,juce::Colour(0xff4c555f));rim.addColour(.7,juce::Colour(0xff262c33));
        g.setGradientFill(rim);g.fillRoundedRectangle(plate,7.f);
        g.setColour(juce::Colour(0xff1a2026));g.fillRoundedRectangle(plate.reduced(1.f),6.f);
        const auto face=plate.reduced(2.f);
        auto titanium=juce::ColourGradient(juce::Colour(0xff484e54),0.f,face.getY(),
            juce::Colour(0xff292f35),0.f,face.getBottom(),false);
        titanium.addColour(.23,juce::Colour(0xff3d454d));titanium.addColour(.73,juce::Colour(0xff323a43));
        g.setGradientFill(titanium);g.fillRoundedRectangle(face,5.f);
        const juce::Point<float> light{face.getCentreX()-64.f,face.getY()};
        const auto sheen=juce::Colour(0xffd1dce7);
        g.setGradientFill(juce::ColourGradient(sheen.withAlpha(.13f),light,
            sheen.withAlpha(0.f),light.translated(plate.getWidth()*.46f,0.f),true));
        g.fillRoundedRectangle(face,5.f);
        g.setColour(juce::Colour(0x42d9e2ea));g.drawHorizontalLine(253,plate.getX()+9.f,plate.getRight()-9.f);
        const auto shadow=juce::Colour(0xff11171d);
        auto reveal=juce::ColourGradient(shadow.withAlpha(0.f),0.f,267.f,shadow.withAlpha(0.f),0.f,372.f,false);
        reveal.addColour(.30,shadow.withAlpha(.37f));reveal.addColour(.70,shadow.withAlpha(.37f));
        g.setGradientFill(reveal);g.fillRect(getWidth()/2-1,267,2,105);
    }
    struct Look final:juce::LookAndFeel_V4{
        Look(){
            setColour(juce::Slider::textBoxBackgroundColourId,juce::Colour(0xff0e2027));
            setColour(juce::Slider::textBoxTextColourId,juce::Colour(0xffb8f2df));
            setColour(juce::Slider::textBoxOutlineColourId,juce::Colour(0xff2c4148));
            setColour(juce::Slider::trackColourId,juce::Colour(0xff467970));
            setColour(juce::Slider::thumbColourId,juce::Colour(0xff92c9bd));
        }
        juce::Label* createSliderTextBox(juce::Slider& slider)override{
            auto* l=juce::LookAndFeel_V4::createSliderTextBox(slider);
            l->setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true,true));
            return l;
        }
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s)override{
            const auto ink=s.isEnabled()?s.findColour(juce::Slider::rotarySliderFillColourId)
                :juce::Colour(0xff718089);
            using Lamp=armix::ui::titanium_fx::KnobLamp;
            armix::ui::titanium_fx::paintKnob(g,x,y,w,h,pos,start,end,ink,art().knob,
                s.isEnabled()?Lamp::bright:Lamp::inactive,76.f);
        }
    } look;
    struct Button final:juce::Button{
        explicit Button(const char* text=""):juce::Button(text){}
        bool flat=false;
        juce::uint32 accent=0xff58d7ff;
        void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
            const auto r=getLocalBounds().toFloat();
            if(flat){if(hasKeyboardFocus(false)){g.setColour(juce::Colour(0x0dc7f1ea));g.fillRoundedRectangle(r,4);}return;}
            const auto caption=armix::ui::titanium_fx::paintKey(g,r,juce::Colour(accent),getToggleState(),isEnabled(),
                hover,pressed,hasKeyboardFocus(false));
            label(g,getButtonText(),getLocalBounds().reduced(4,0).translated(0,isEnabled()&&pressed?1:0),
                11.f,true,juce::Justification::centred,caption);
        }
    };
    struct Param{juce::Slider slider;juce::Label name;};
    static constexpr auto dialCount=mainSpecs.size();
    static float get(const S& s,Spec spec){
        return spec.root?s.*spec.root:s.manual.*spec.detail;
    }
    static void put(S& s,Spec spec,float value){
        if(spec.root)s.*spec.root=value;
        else s.manual.*spec.detail=value;
    }
    const char* denoiseHint(const S& s)const {
        if(!s.spectralEnabled)return "Enable Spectral in Pro";
        if(s.mode==M::Music||(live()&&observation.effectiveMode==M::Music))return "Unavailable in Music mode";
        if(capturing())return "Learning noise…";
        if(!live()||!observation.profile)return "Learn Noise first";
        if(s.cleanDb<=0.f)return "Set Reduction in Pro";
        if(hostGate()!=B::none||!s.enabled)return "Denoise bypassed";
        if(observation.factoryProfile)return "Built-in profile active · Learn is optional";
        return s.spectralManual?"":"Turn to use the learned profile";
    }
    bool denoiseReady(const S& s)const {
        return s.spectralEnabled&&s.enabled&&s.cleanDb>0.f&&live()&&observation.profile&&
            !observation.learning&&!observation.rackBypassed&&hostGate()==B::none&&
            s.mode!=M::Music&&observation.effectiveMode!=M::Music;
    }
    bool enabled(Spec spec,const S& s)const {
        if(spec.root==&S::noiseOffsetDb&&spec.page<0)return denoiseReady(s);
        if(spec.root==&S::silenceDb)return !s.manual.enabled;
        if(spec.root==&S::cleanDb||spec.root==&S::musicProtect)return s.spectralEnabled;

        if(spec.page==1)return s.spectralEnabled&&s.spectralManual;
        if(spec.detail){
            if(!s.manual.enabled)return false;
            if(spec.detail==&D::smartMarginDb||spec.detail==&D::smartMaxLiftDb)return s.manual.smartVoice;
            if(spec.detail==&D::ratio||spec.detail==&D::kneeDb)return !s.manual.gate;
        }
        return true;
    }
    static const char* modeName(M m){switch(m){case M::Voice:return "Voice";case M::Singing:return "Singing";case M::Music:return "Music";default:return "Auto";}}
    bool retained()const{return host.retained&&host.retained()&&processor.isReady();}
    bool canEdit()const{return retained()&&host.canEdit&&host.canEdit();}
    B hostGate()const{return retained()&&host.bypass?host.bypass():B::none;}
    bool blocked()const{const auto b=hostGate();return b==B::rack||b==B::global;}
    bool live()const{return retained()&&observation.serial!=0;}
    bool capturing()const{return live()&&hostGate()==B::none&&observation.learning;}
    bool activeAudition()const{return live()&&observation.audition&&hostGate()==B::none;}
    bool allowed(K kind)const{
        if(!canEdit()||!processor.stateSnapshotQuiescent())return false;
        if(kind==K::settings)return true;
        if(!live()||hostGate()!=B::none||observation.rackBypassed)return false;
        const auto s=processor.acceptedSettings();
        if(kind==K::learn)return s.enabled&&s.mode!=M::Music&&observation.effectiveMode!=M::Music&&!observation.learning;
        if(kind==K::clearProfile)return observation.profile||observation.learning;
        return activeAudition()||(s.enabled&&s.spectralEnabled&&s.spectralManual&&s.cleanDb>0&&observation.profile&&
            !observation.learning&&observation.effectiveMode!=M::Music&&(s.manual.enabled||s.silenceDb==0));
    }
    bool send(K kind,S s){
        if(!allowed(kind)||!host.submit)return false;
        const auto safe=juce::Component::SafePointer<AntiNoizNativeEditor>(this);
        const bool sent=host.submit(kind,s,[safe](bool applied){if(safe){
            safe->setStatus(applied?juce::String{}:"Change not applied");
            safe->refresh();
        }});
        if(sent)setStatus(juce::String::fromUTF8("Applying…"));
        sync();return sent;
    }
    void command(K kind){(void)send(kind,processor.acceptedSettings());}
    template<class Edit>void discrete(Edit edit){auto s=processor.acceptedSettings();edit(s);(void)send(K::settings,s);}
    void setStatus(juce::String next){
        if(status!=next){status=std::move(next);repaint(124,footerY(),getWidth()-144,29);}
    }
    void flushEdits(){
        if(!allowed(K::settings)||!host.submit)return;
        const auto next=edits.take();
        if(!next)return;
        const auto spec=next->index<dialCount?mainSpecs[next->index]:proSpecs[next->index-dialCount];
        auto settings=processor.acceptedSettings();
        const auto safe=juce::Component::SafePointer<AntiNoizNativeEditor>(this);
        if(enabled(spec,settings)){
            put(settings,spec,next->value);
            // Explicitly turning the front-panel sensitivity selects the
            // existing fixed-profile path; tuning and mode share one receipt.
            if(spec.root==&S::noiseOffsetDb&&spec.page<0)settings.spectralManual=true;
            if(host.submit(K::settings,settings,[safe](bool applied){if(safe){
                safe->edits.complete();
                safe->setStatus(applied?juce::String{}:"Change not applied");
                safe->refresh();
                if(safe->expanded)safe->repaint(19,415+proShift,532,164);
            }}))return;
        }
        edits.complete();
        setStatus("Change not applied");
    }
    void mount(Button& b){b.setWantsKeyboardFocus(true);addAndMakeVisible(b);}
    void configure(Param& widget,unsigned index,Spec spec,bool dial){
        auto& s=widget.slider;
        const bool percentage=spec.unit[0]=='%';const double k=percentage?100.:1.;
        s.setComponentID("an."+juce::String(spec.id));s.setTitle(spec.name);s.setWantsKeyboardFocus(true);
        s.setLookAndFeel(&look);s.setSliderStyle(dial?juce::Slider::RotaryHorizontalVerticalDrag:juce::Slider::LinearHorizontal);
        if(dial)s.setColour(juce::Slider::rotarySliderFillColourId,
            juce::Colour(index==1?0xffe0b761:0xff80d6ca));
        s.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);
        s.setTextBoxStyle(dial?juce::Slider::TextBoxBelow:juce::Slider::TextBoxRight,false,dial?88:77,dial?22:24);
        s.setTextValueSuffix(spec.unit);s.setRange(spec.lo*k,spec.hi*k,spec.step*k);
        s.setDoubleClickReturnValue(true,get(dial?factory(0):S{},spec)*k);
        if(dial)s.setTooltip(index==0?"Turn right to reduce more quiet sounds. Turn left if quiet words are cut."
                                     :"After Learn Noise, turn right to treat more of the spectrum as noise. Turning selects the learned (fixed) profile.");
        const auto id=dial?index:dialCount+index;
        s.onDragStart=[this,id]{edits.begin(id);};
        s.onDragEnd=[this,id]{edits.end(id);refresh();};
        s.onValueChange=[this,&s,id,spec,k]{
            if(syncing||!canEdit()||!enabled(spec,processor.acceptedSettings()))return;
            edits.queue(id,float(s.getValue()/k));flushEdits();sync();
        };
        addAndMakeVisible(s);
        widget.name.setText(spec.name,juce::dontSendNotification);
        widget.name.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(10.f));widget.name.setColour(juce::Label::textColourId,juce::Colour(0xffb0c7cc));
        widget.name.setInterceptsMouseClicks(false,false);
        if(!dial)addChildComponent(widget.name);
    }
    void showSave(bool show){
        naming=show;presetName.setVisible(show);program.setVisible(!show);
        if(show){presetName.setText({},false);presetName.grabKeyboardFocus();}
    }
    void openPresets(){
        if(naming||!allowed(K::settings))return;
        auto menu=armix::native_mixer::makeMixerSvgMenu();menu.addSectionHeader("FACTORY / STARTING POINTS");
        for(unsigned i=0;i<factoryNames.size();++i)menu.addItem(int(i)+1,factoryNames[i]);
        auto saved=host.userPresets?host.userPresets():std::vector<Preset>{};
        if(!saved.empty())menu.addSectionHeader("USER PRESETS");
        for(unsigned i=0;i<saved.size();++i)menu.addItem(100+int(i),saved[i].name);
        const auto safe=juce::Component::SafePointer<AntiNoizNativeEditor>(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&program).withMinimumWidth(program.getWidth()),
            [safe,saved=std::move(saved)](int i){if(!safe||i<=0)return;if(i<100)(void)safe->recallFactory(unsigned(i-1));
                else if(unsigned(i-100)<saved.size())(void)safe->recallUser(saved[unsigned(i-100)].id);});
    }
    int sourceY()const{return expanded?295+proShift:400;}
    int footerY()const{return expanded?(tab==0?738:tab==1?665:594)+proShift:487;}
    void layout(){
        setSize(expanded?advancedWidth:compactWidth,footerY()+42);
        armix::ui::titanium_fx::layoutCaption(getWidth(),power,close);
        program.setBounds(84,48,getWidth()-197,32);presetName.setBounds(program.getBounds());save.setBounds(getWidth()-106,48,88,32);
        lcd.setBounds(displayBounds());
        for(unsigned i=0;i<dials.size();++i){
            auto& slider=dials[i].slider;
            slider.setBounds(knobColumnX(i)+(knobColumnWidth()-134)/2,270,134,104);slider.setVisible(!expanded);
        }
        const int modesWidth=getWidth()-101;
        for(unsigned i=0;i<modes.size();++i){
            const int start=int(i)*modesWidth/4, end=int(i+1)*modesWidth/4;
            modes[i].setBounds(84+start,sourceY(),end-start-1,30);
        }
        pro.setBounds(17,expanded?336+proShift:440,getWidth()-34,32);
        for(unsigned i=0;i<tabs.size();++i){tabs[i].setBounds(26+int(i)*173,368+proShift,171,32);tabs[i].setVisible(expanded);}
        auto flag=[&](Button& b,int x,int y,bool yes){b.setBounds(x,y+proShift,75,23);b.setVisible(expanded&&yes);};
        flag(manual,392,416,tab==0);flag(gate,473,416,tab==0);flag(spectral,392,416,tab==1);flag(fixed,473,416,tab==1);flag(smart,473,416,tab==2);
        std::array<unsigned,3> row{};
        for(unsigned i=0;i<parameters.size();++i){
            auto& w=parameters[i];const int page=proSpecs[i].page;const auto at=row[unsigned(page)]++;
            const int x=19+int(at%2)*268,y=(page==0?591:page==1?503:483)+int(at/2)*32+proShift;
            w.name.setBounds(x,y,100,23);w.slider.setBounds(x+99,y,159,23);
            const bool show=expanded&&page==tab;w.name.setVisible(show);w.slider.setVisible(show);
        }
        learn2.setBounds(19,590+proShift,96,26);clear.setBounds(120,590+proShift,101,26);audition.setBounds(226,590+proShift,151,26);
        for(auto* b:{&learn2,&clear,&audition})b->setVisible(expanded&&tab==1);
        learn.setBounds(17,footerY(),101,29);
        repaint();
    }
    void sync(){
        const juce::ScopedValueSetter<bool> hold(syncing,true);
        const auto s=processor.acceptedSettings();const bool editable=canEdit(),quiet=processor.stateSnapshotQuiescent();
        const bool stableChrome=quiet||edits.active();
        auto set=[&](Param& w,Spec spec,std::size_t id){
            const auto k=spec.unit[0]=='%'?100.:1.;
            if(quiet&&!edits.owns(id)&&!w.slider.isMouseButtonDown())w.slider.setValue(get(s,spec)*k,juce::dontSendNotification);
            w.slider.setEnabled(editable&&(edits.owns(id)||enabled(spec,s)));};
        for(unsigned i=0;i<dials.size();++i)set(dials[i],mainSpecs[i],i);
        for(unsigned i=0;i<parameters.size();++i)set(parameters[i],proSpecs[i],dialCount+i);
        for(unsigned i=0;i<modes.size();++i){modes[i].setEnabled(editable&&stableChrome);modes[i].setToggleState(M(i)==s.mode,juce::dontSendNotification);}
        for(unsigned i=0;i<tabs.size();++i)tabs[i].setToggleState(int(i)==tab,juce::dontSendNotification);
        const auto toggle=[](Button& b,bool v,bool enabled){b.setToggleState(v,juce::dontSendNotification);b.setEnabled(enabled);};
        toggle(manual,s.manual.enabled,editable&&stableChrome);toggle(gate,s.manual.gate,editable&&stableChrome&&s.manual.enabled);
        toggle(smart,s.manual.smartVoice,editable&&stableChrome&&s.manual.enabled);
        toggle(spectral,s.spectralEnabled,editable&&stableChrome);toggle(fixed,s.spectralManual,editable&&stableChrome&&s.spectralEnabled);
        const auto acceptedBypass=hostGate()==B::none&&!s.enabled?B::insert:hostGate();
        power.present(armix::ui::captionPowerFromReadback(retained(),acceptedBypass),
            editable&&stableChrome&&!blocked());
        lcd.setEnabled(!capturing());
        if(!edits.active()){
            learn.setEnabled(allowed(K::learn));learn2.setEnabled(learn.isEnabled());
            clear.setEnabled(allowed(K::clearProfile));audition.setEnabled(allowed(K::audition));
        }
        audition.setToggleState(activeAudition(),juce::dontSendNotification);
        learn.setToggleState(capturing(),juce::dontSendNotification);
        learn2.setToggleState(capturing(),juce::dontSendNotification);
        pro.setToggleState(expanded,juce::dontSendNotification);
        const char* learnLabel=capturing()?"Capturing":"Learn noise";learn.setButtonText(learnLabel);learn2.setButtonText(learnLabel);
        audition.setButtonText(activeAudition()?"Stop noise audition":"Noise only / 2s");
        audition.setTitle("Soundcheck only: replaces channel output, including sends, for two seconds");
        const auto same=[&](const S& f){
            if(f.mode!=s.mode||f.spectralManual!=s.spectralManual||f.spectralEnabled!=s.spectralEnabled||f.manual.enabled!=s.manual.enabled||
                f.manual.gate!=s.manual.gate||f.manual.smartVoice!=s.manual.smartVoice||
                std::abs(f.silenceDb-s.silenceDb)>.0001f)return false;
            for(auto spec:mainSpecs)if(std::abs(get(f,spec)-get(s,spec))>.0001f)return false;
            for(auto spec:proSpecs)if(std::abs(get(f,spec)-get(s,spec))>.0001f)return false;
            return true;
        };
        const char* title="Custom";
        for(unsigned i=0;i<factoryNames.size();++i)if(same(factory(i))){title=factoryNames[i];break;}
        if(!edits.active())program.setButtonText(juce::String(title)+juce::String::fromUTF8("  ▾"));
        program.setEnabled(editable&&stableChrome);
        save.setEnabled(editable&&stableChrome&&bool(host.savePreset));pro.setButtonText(
            juce::String::fromUTF8(expanded?"▾  Professional controls":"▸  Professional controls"));
        if(paintedExpander!=s.manual.enabled){
            paintedExpander=s.manual.enabled;
            if(!expanded)repaint(knobColumnX(0),375,knobColumnWidth(),16);
        }
        const auto nextHint=denoiseHint(s);
        if(paintedDenoiseHint!=nextHint){
            paintedDenoiseHint=nextHint;
            if(!expanded)repaint(knobColumnX(1),375,knobColumnWidth(),16);
        }
        const auto nextGate=retained()?acceptedBypass:B::none;
        if(nextGate!=paintedGate){paintedGate=nextGate;
            constexpr auto top=armix::ui::titanium_fx::captionHeight;
            repaint(0,top,getWidth(),getHeight()-top);
        }
    }
    static float db(float a,float floor=-96.f){return std::max(floor,20.f*std::log10(std::max(1.e-9f,a)));}
    static const juce::Image& litMeterSegment(int row){
        static const auto sprites=[]{
            std::array<juce::Image,2> r;
            for(int i=0;i<2;++i){
                auto& image=r[std::size_t(i)];
                image=juce::Image(juce::Image::ARGB,23,12,true);
                juce::Graphics p(image);
                const auto ink=juce::Colour(i==0?0xff54ffdb:0xffffbb53);
                const juce::Rectangle<float> lens{2.f,2.f,19.f,8.f};
                p.setColour(ink.withAlpha(.14f));p.fillRoundedRectangle(lens.expanded(1.4f),2.6f);
                p.setColour(ink.withAlpha(.31f));p.fillRoundedRectangle(lens.expanded(.65f),1.8f);
                auto glass=juce::ColourGradient(ink.interpolatedWith(juce::Colours::white,.67f),0.f,2.f,
                    ink.darker(.26f),0.f,10.f,false);
                glass.addColour(.30,ink.interpolatedWith(juce::Colours::white,.19f));
                p.setGradientFill(glass);p.fillRoundedRectangle(lens,1.2f);
            }
            return r;
        }();
        return sprites[std::size_t(row)];
    }
    void drawDisplay(juce::Graphics& g){
        const auto r=displayBounds().toFloat();
        bevel(g,r,7.f);
        const auto glass=r.reduced(3.f);
        auto tone=juce::ColourGradient(juce::Colour(0xff22333c),glass.getTopLeft(),
            juce::Colour(0xff060b10),glass.getBottomLeft(),false);
        tone.addColour(.19,juce::Colour(0xff111f27));
        g.setGradientFill(tone);g.fillRoundedRectangle(glass,4.f);
        g.setColour(juce::Colour(0x2aa3d0de));
        g.drawHorizontalLine(juce::roundToInt(glass.getY())+1,glass.getX()+5,glass.getRight()-5);
        const bool valid=live()&&hostGate()==B::none&&!observation.rackBypassed&&processor.acceptedSettings().enabled;
        label(g,spectrum?"NOISE SPECTRUM  dBFS/bin":"GAIN REDUCTION  dB",{29,97,300,21},11.f,true);
        label(g,spectrum?"Meters":"Spectrum",{getWidth()-156,97,125,21},10.f,false,juce::Justification::centredRight);
        if(spectrum)drawSpectrum(g,valid);else{
            for(int row=0;row<2;++row){
                const auto reduction=valid?-db(row==0?observation.spectralGain:observation.residualGain):0.f;
                const int y=131+row*36;
                label(g,row==0?"Denoise":"Expander",{29,y,320,15},11.f);
                label(g,valid?juce::String(reduction,1)+" dB":juce::String::fromUTF8("—"),{getWidth()-109,y,77,15},11.f,true,juce::Justification::centredRight);
                const int cells=std::min(24,(getWidth()-60)/21);
                for(int i=0;i<cells;++i){
                    const int x=30+i*21;
                    const bool lit=reduction>float(i)*(96.f/float(cells));
                    if(lit){g.drawImageAt(litMeterSegment(row),x-2,y+14);continue;}
                    const auto cell=juce::Rectangle<float>{float(x),float(y+16),19.f,8.f};
                    g.setColour(juce::Colour(0xff060c10));g.fillRoundedRectangle(cell.expanded(.4f),1.5f);
                    g.setColour(juce::Colour(0xff1f2f39));g.fillRoundedRectangle(cell,1.2f);
                }
            }
        }
        const auto learnState=observation.learnStatus;
        if(capturing())label(g,juce::String(int(observation.spectrum.progress*100))+"% noise captured",
                            {29,214,getWidth()-60,19},10.f);
        else if(learnState==P::LearnStatus::Rejected)label(g,"No usable capture. Learn during a quiet pause.",
                            {29,214,getWidth()-60,19},10.f);
        else if(!valid&&!spectrum)label(g,"No live input",{29,214,getWidth()-60,19},10.f);
    }
    void drawSpectrum(juce::Graphics& g,bool valid){
        const juce::Rectangle<float> plot{30,124,float(getWidth()-60),82};const auto& sp=observation.spectrum;
        auto y=[&](float d){return plot.getBottom()-juce::jlimit(0.f,1.f,(d+120.f)/120.f)*plot.getHeight();};
        for(int i=0;i<5;++i){g.setColour(juce::Colour(0x64384a53));g.drawHorizontalLine(int(y(-30.f*float(i))),plot.getX(),plot.getRight());}
        // Cache the log-frequency geometry. Reuse one path per trace for
        // the two small halos and the sharp core; no image blur or new clock.
        static const auto logBins=[]{
            std::array<float,257> bins{};
            for(std::size_t i=1;i<bins.size();++i)bins[i]=std::log(float(i));
            return bins;
        }();
        auto curve=[&](const auto& a,juce::Colour ink){
            if(sp.bins<3||sp.bins>int(a.size())||sp.bins>int(logBins.size()))return;
            const float slope=plot.getWidth()/logBins[std::size_t(sp.bins-1)];
            juce::Path path;
            path.preallocateSpace(sp.bins*3);
            for(int j=1;j<sp.bins;++j){
                const float x=plot.getX()+logBins[std::size_t(j)]*slope;
                const auto at=juce::Point<float>{x,y(10.f*std::log10(std::max(1.e-12f,a[std::size_t(j)])))};
                if(j==1)path.startNewSubPath(at);else path.lineTo(at);
            }
            g.setColour(ink.withAlpha(.12f));g.strokePath(path,juce::PathStrokeType(5.f));
            g.setColour(ink.withAlpha(.27f));g.strokePath(path,juce::PathStrokeType(2.8f));
            g.setColour(ink.interpolatedWith(juce::Colours::white,.29f));g.strokePath(path,juce::PathStrokeType(1.25f));
        };
        if(valid&&sp.inputValid)curve(sp.input,juce::Colour(0xff55fadd));
        if(valid&&sp.noiseValid)curve(sp.noise,juce::Colour(0xffffb75a));
        if(!valid||(!sp.inputValid&&!sp.noiseValid))label(g,"Waiting for live spectrum",{30,154,getWidth()-60,24},11.f,false,juce::Justification::centred);
    }
    void drawProfessional(juce::Graphics& g){
        const auto s=processor.acceptedSettings();
        if(tab==0){
            label(g,"Residual dynamics",{19,415,300,25},11.f,true);
            juce::Rectangle<float> r(22,480,523,96);g.setColour(juce::Colour(0xff101a1a));g.fillRoundedRectangle(r,4);
            auto x=[&](float d){return r.getX()+juce::jlimit(0.f,1.f,(d+90.f)/90.f)*r.getWidth();};
            auto y=[&](float d){return r.getY()+juce::jlimit(0.f,1.f,-d/180.f)*r.getHeight();};
            float t=s.manual.thresholdDb;
            if(s.manual.smartVoice&&live()&&observation.sidechainReference&&observation.sidechainThreshold>0)t=db(observation.sidechainThreshold);
            g.setColour(juce::Colour(0xff294649));g.drawLine(x(t),r.getY(),x(t),r.getBottom());
            juce::Path path;
            for(int i=0;i<=180;++i){
                const float d=-90.f+float(i)*.5f,delta=t-d,k=s.manual.kneeDb;
                const float below=k<=0?std::max(0.f,delta):delta<=-k*.5f?0.f:delta>=k*.5f?delta:(delta+k*.5f)*(delta+k*.5f)/(2*k);
                const float cut=!s.manual.enabled?0.f:s.manual.gate?(d<t?s.manual.rangeDb:0.f):std::min(s.manual.rangeDb,below*(s.manual.ratio-1));
                if(i==0)path.startNewSubPath(x(d),y(d-cut));else path.lineTo(x(d),y(d-cut));
            }
            g.setColour(juce::Colour(0xff86d9bf));g.strokePath(path,juce::PathStrokeType(1.5f));
            if(live()&&hostGate()==B::none&&s.manual.enabled){const float d=db(observation.detectorLevel);g.fillEllipse(x(d)-3,y(d+db(observation.residualGain))-3,6,6);}
        }else if(tab==1){
            label(g,"Noise profile",{19,416,305,22},11.f,true);
            label(g,"Soundcheck only: Noise Only replaces channel output and sends.",{19,624,530,22},10.f);
        }else{
            const auto ref=live()&&hostGate()==B::none&&observation.sidechainReference;
            const auto state=ref?"Detector tuning / Learned peak "+juce::String(db(observation.sidechainNoisePeak),1)+" dBFS":
                "Detector tuning / Manual fallback until a matching profile is learned";
            label(g,state,{19,416,448,22},10.f,true);
        }
    }
    void timerCallback()override{refresh();}
    P& processor;
    Host host;
    P::Snapshot observation{};
    armix::ui::FxParameterGesture<mainSpecs.size()+proSpecs.size()> edits;
    B paintedGate=B::none;
    std::array<Param,mainSpecs.size()> dials;
    std::array<Param,proSpecs.size()> parameters;
    std::array<Button,4> modes;
    std::array<Button,3> tabs;
    armix::ui::FxCaptionPowerControl power{"Anti Noiz power"};
    Button program,save{"Save preset"},lcd,pro,learn{"Learn noise"},learn2{"Learn noise"},
           clear{"Reset profile"},audition{"Noise only / 2s"},manual{"Manual"},gate{"Gate"},spectral{"On"},fixed{"Fixed profile"},smart{"Smart Voice"};
    juce::TextEditor presetName;
    armix::ui::FloatingCloseButton close{"Close Anti Noiz"};
    juce::ComponentDragger dragger;
    juce::String status,paintedDenoiseHint;
    int tab=0;
    bool spectrum=false,expanded=false,syncing=false,naming=false,moving=false,paintedExpander=false;
};
inline juce::AudioProcessorEditor* AntiNoizProcessor::createEditor(){return new AntiNoizNativeEditor(*this);}
}
