// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include "../../src/native_mixer/NativeSvgMenu.h"
#include <functional>
#include <optional>

namespace armix::builtin_fx {
class LegacyHarmonyNativeEditor final: public juce::AudioProcessorEditor, private juce::Timer {
    using P=ChannelHarmonyProcessor;
    using S=armix::harmony::Settings;
    using B=armix::ui::BuiltInFxBypass;
public:
    struct Source {std::uint64_t id;juce::String name;};
    struct Preset {juce::String id,name;};
    struct Host {
        juce::String channel;
        std::function<bool()> retained,canEdit;
        std::function<bool(S)> submit;
        std::function<B()> bypass;
        std::function<void()> toggle;
        std::function<std::vector<Source>()> sources;
        std::function<std::vector<Preset>()> presets;
        std::function<std::optional<S>(const juce::String&)> read;
        std::function<juce::String(int,juce::String&,const juce::String&)> write;
    };
    explicit LegacyHarmonyNativeEditor(P& p):AudioProcessorEditor(p),proc(p) {
        setOpaque(true);
        for(int i=0;i<12;++i)mount(notes[i],keys[i],"note-"+juce::String(i),[this,i]{edit([i](S& s){s.key=i;manual(s);});},true);
        for(int i=0;i<4;++i){
            mount(voices[i],juce::String(i+2),"voices-"+juce::String(i+2),[this,i]{edit([i](S& s){s.voices=i+2;});},true);
            voices[i].voice=true;voices[i].setTitle(juce::String(i+2)+" harmony voices");
            auto& d=dials[i];d.setLookAndFeel(&dialLook);d.setSliderStyle(juce::Slider::RotaryVerticalDrag);
            d.setTextBoxStyle(juce::Slider::NoTextBox,true,0,0);
            d.setRange(i==3?-24.:0.,i==3?12.:100.,.1);d.setDoubleClickReturnValue(true,defaultDial[i]);
            d.setComponentID("harm.dial-"+juce::String(i));d.setTitle(dialLabels[i]);d.setWantsKeyboardFocus(true);
            d.onValueChange=[this,i]{
                if(!canEdit()||gate()!=B::none)return;
                const auto v=float(dials[i].getValue())/(i==3?1.f:100.f);
                if(!proc.stateSnapshotQuiescent()){latestDials[i]=v;return;}
                edit([i,v](S& s){s.*dialFields[i]=v;});
            };
            addAndMakeVisible(d);
        }
        for(int i=0;i<2;++i){
            mount(mode[i],i?"DOUBLER":"HARMONY","mode-"+juce::String(i),[this,i]{edit([i](S& s){s.voiceMode=i;if(i)manual(s);});},true);
            mount(scale[i],i?"Minor":"Major","scale-"+juce::String(i),[this,i]{edit([i](S& s){s.scale=i;manual(s);});},true);
            scale[i].light=true;
            mount(guide[i],i?"Music":"Manual","guide-"+juce::String(i),[this,i]{if(i)chooseMusic();else edit(manual);},true);
            guide[i].light=true;
        }
        mount(tune,"PITCH TUNE","tune",[this]{edit([](S& s){s.correction=!s.correction;});},true);
        tune.switchFace=true;
        mount(source,"Choose track","source",[this]{sourceMenu();},false);source.light=true;source.dropdown=true;
        mount(program,"Custom","program",[this]{presetMenu();},false);program.dropdown=true;
        mount(save,"+ Save As","save",[this]{openForm(0);},false);
        mount(manage,"...","manage",[this]{manageMenu();},false);manage.setTitle("Manage user preset");
        mount(power,{},"power",[this]{if(canEdit()&&host.toggle&&gate()!=B::rack&&gate()!=B::global)host.toggle();},true);
        power.power=true;power.setTitle("Harmonice power");
        close.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        addAndMakeVisible(close);
        mount(confirm,"Save","preset-confirm",[this]{commitForm();},false);confirm.light=true;
        mount(cancel,"Cancel","preset-cancel",[this]{hideForm();},false);cancel.light=true;
        name.setComponentID("harm.preset-name");name.setTitle("User preset name");name.setInputRestrictions(80);
        name.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff18323d));
        name.setColour(juce::TextEditor::textColourId,juce::Colour(0xffd6ebe9));
        name.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff527d80));
        name.onReturnKey=[this]{commitForm();};name.onEscapeKey=[this]{hideForm();};
        addChildComponent(formPanel);
        formPanel.addAndMakeVisible(name);formPanel.addAndMakeVisible(confirm);formPanel.addAndMakeVisible(cancel);
        hideForm();
        setSize(800,345);refresh();
    }
    ~LegacyHarmonyNativeEditor()override {stopTimer();for(auto& d:dials)d.setLookAndFeel(nullptr);}
    void bindHost(Host h){host=std::move(h);refresh();}
    void setHostVisible(bool visible){
        if(visible){refresh();startTimerHz(12);}else{stopTimer();latestDials={};hideForm();}
    }
    void refresh(){
        const bool live=retained();
        if(!live||gate()!=B::none)latestDials={};
        if(!live) pendingPreset.reset();
        else if(pendingPreset&&proc.stateSnapshotQuiescent()){
            const auto result=std::exchange(pendingPreset,{});
            if(equal(result->expected,proc.acceptedSettings())){
                selectedId=result->id;selectedName=result->name;program.setButtonText(result->name);
            }
        }
        if(live&&canEdit()&&proc.stateSnapshotQuiescent()&&hasDialDraft()){
            const auto draft=std::exchange(latestDials,{});
            edit([&draft](S& s){for(unsigned i=0;i<draft.size();++i)if(draft[i])s.*dialFields[i]=*draft[i];});
        }
        const auto s=live?proc.acceptedSettings():S{};
        const bool access=canEdit(),ready=access&&gate()==B::none;
        const bool steady=ready&&proc.stateSnapshotQuiescent();
        const bool harmony=s.voiceMode==0;
        for(int i=0;i<12;++i){notes[i].setEnabled(steady&&harmony);set(notes[i],s.key==i);}
        for(int i=0;i<4;++i){
            voices[i].setEnabled(steady&&harmony);set(voices[i],s.voices==i+2);
            dials[i].setEnabled(ready);
            if(!dials[i].isMouseButtonDown()&&!latestDials[i]&&(!live||proc.stateSnapshotQuiescent()))
                dials[i].setValue((s.*dialFields[i])*(i==3?1.:100.),juce::dontSendNotification);
            const auto value=juce::String((s.*dialFields[i])*(i==3?1.:100.),i==3?1:0)+(i==3?" dB":"%");
            if(value!=dialValues[i]){dialValues[i]=value;repaint(dials[i].getX(),dials[i].getBottom(),88,30);}
        }
        for(int i=0;i<2;++i){
            mode[i].setEnabled(steady);set(mode[i],s.voiceMode==i);
            scale[i].setEnabled(steady&&harmony);set(scale[i],s.scale==i);
            guide[i].setEnabled(steady&&harmony);set(guide[i],s.guideMode==i);
        }
        tune.setEnabled(steady);set(tune,s.correction);
        const bool music=harmony&&s.guideMode==1;
        source.setVisible(music);source.setEnabled(steady&&music);
        if(music&&sourceId!=s.guideChannelId){
            sourceId=s.guideChannelId;sourceName="Current source";
            if(host.sources)for(const auto& item:host.sources())if(item.id==sourceId){sourceName=item.name;break;}
            source.setButtonText(sourceName);
        }else if(!music)sourceId=0;
        const auto b=gate();
        power.setEnabled(access&&b!=B::global&&b!=B::rack);set(power,live&&b==B::none);
        program.setEnabled(steady);save.setEnabled(steady&&!!host.write);
        manage.setEnabled(steady&&selectedId.isNotEmpty()&&!!host.write);
        confirm.setEnabled(steady);
        const auto actual=live?proc.effectiveKeyCode():-1;
        const auto note=live?proc.observedNote():-1;
        const auto observed=live&&music?proc.observedMusicKey():-1;
        const auto scaleHint=live&&music?proc.observedMusicScale():-1;
        const auto headline=!live?juce::String("-"):s.voiceMode==1?"UNI":key(actual<0?-1:actual%12);
        const juce::String caption=s.voiceMode==1?"UNISON":actual<0?"KEY":actual/12==0?"MAJOR":"MINOR";
        const auto guideText=!music?"MANUAL":observed>=0&&scaleHint>=0?
            "MUSIC  "+key(observed)+(scaleHint==0?" MAJOR":" MINOR"):"LISTENING  /  MANUAL FALLBACK";
        const auto tracking=note<0?juce::String("VOICE WAITING"):"TRACKING "+key(note%12)+juce::String(note/12-1);
        const juce::String status=!live?"INSTANCE UNAVAILABLE":!proc.stateSnapshotQuiescent()?"APPLYING":"NATIVE DSP ACCEPTED";
        const auto latency=live?juce::String(proc.getLatencySamples())+" samples":juce::String{};
        if(headline!=readout||caption!=keyMode||guideText!=guideStatus||tracking!=trackStatus||
           status!=liveStatus||latency!=latencyText||b!=lastGate){
            const bool dimChanged=b!=lastGate;
            readout=headline;keyMode=caption;guideStatus=guideText;trackStatus=tracking;liveStatus=status;latencyText=latency;lastGate=b;
            if(dimChanged)repaint();else{repaint(571,37,221,206);repaint(1,286,798,58);}
        }
    }
    bool recallFactory(unsigned i){
        if(i>=factory.size())return false;
        const auto& f=factory[i];
        const bool queued=edit([&f](S& s){s.color=f.color;s.space=f.space;s.wet=f.wet;s.gainDb=f.gain;
            s.voiceMode=f.mode;if(f.voices)s.voices=f.voices;if(f.mode==1)manual(s);});
        if(queued)pendingPreset=PresetReceipt{lastRequest,{},f.name};
        return queued;
    }
    bool recallUser(const juce::String& id,const juce::String& label){
        if(!canEdit()||!host.read)return false;
        const auto preset=host.read(id);if(!preset)return false;
        const bool queued=edit([this,&preset](S& s){
            const auto old=s;s=*preset;
            if(!s.voiceMode&&old.guideMode==1&&host.sources)
                for(const auto& item:host.sources())if(item.id==old.guideChannelId){s.guideMode=1;s.guideChannelId=item.id;break;}
        });
        if(queued)pendingPreset=PresetReceipt{lastRequest,id,label};
        return queued;
    }
    void resized()override{
        program.setBounds(516,5,120,23);save.setBounds(644,5,60,23);manage.setBounds(712,5,22,23);
        power.setBounds(741,5,24,24);close.setBounds(769,5,24,24);
        for(int i=0;i<4;++i){
            voices[i].setBounds(13+i*32,162,29,30);
            dials[i].setBounds(218+(i%2)*191,36+(i/2)*121,88,85);
        }
        for(int i=0;i<2;++i){
            mode[i].setBounds(13+i*64,203,61,24);scale[i].setBounds(595+i*90,247,85,28);
            guide[i].setBounds(16+i*61,290,58,24);
        }
        for(int i=0;i<12;++i){
            const float a=float(i)*juce::MathConstants<float>::twoPi/12.f;
            notes[i].setBounds(juce::roundToInt(682.f+70.f*std::sin(a))-15,
                               juce::roundToInt(141.f-70.f*std::cos(a))-15,30,30);
        }
        tune.setBounds(13,246,124,25);source.setBounds(147,290,181,24);
        formPanel.setBounds(430,40,349,86);
        name.setBounds(13,7,181,25);confirm.setBounds(202,7,62,25);cancel.setBounds(270,7,65,25);
    }
    void paint(juce::Graphics& g)override {
        g.fillAll(juce::Colour(0xffc4cfd2));
        gradient(g,{1,1,798,32},0xff334d5b,0xff203743);
        gradient(g,{1,33,149,250},0xff294c59,0xff112a36);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe8eded),351,109,juce::Colour(0xffaebfc4),690,370,true));
        g.fillRect(150,33,649,250);
        g.setColour(juce::Colour(0xffa8babf));g.drawVerticalLine(564,33,283);
        gradient(g,{1,284,798,37},0xffdce5e6,0xffdbe4e5);
        gradient(g,{1,322,798,22},0xff263d48,0xff1f3741);
        g.setColour(juce::Colour(0xff8a9ea5));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),6,1);
        text(g,juce::String::fromUTF8("◈"),{10,1,17,32},14,0xff93d0c4,true);
        text(g,"Harmonice",{32,1,70,32},12,0xfff1f7f8,true);
        text(g,host.channel,{102,1,390,32},10,0xffa7bbc2);
        text(g,"A R S O N M I X",{13,49,130,17},10,0xff9bd2c8);
        text(g,"HARMONICE",{13,67,133,21},16,0xffe3f0ef);
        text(g,"V O C A L  E N G I N E",{13,89,133,14},8,0xff91b2b8);
        text(g,"VOICES",{13,137,80,20},10,0xffb8ced2);
        for(int i=0;i<4;++i){
            const int x=dials[i].getX(),y=dials[i].getBottom()+4;
            text(g,dialLabels[i],{x,y,88,13},10,0xff244653,false,true);
            text(g,dialValues[i],{x,y+13,88,13},11,0xff173747,false,true);
        }
        const juce::Rectangle<float> rim(579,38,206,205);
        g.setColour(juce::Colour(0xffdfe9eb));g.fillEllipse(rim);
        g.setColour(juce::Colour(0xff7596a4));g.drawEllipse(rim.reduced(5),1.8f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff40798a),711,94,juce::Colour(0xff103442),607,222,true));
        g.fillEllipse(rim.reduced(11));
        g.setColour(juce::Colour(0xff092632));g.fillEllipse(rim.reduced(57));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1b4556),681,121,juce::Colour(0xff0c2835),681,187,true));
        g.fillEllipse(rim.reduced(64));
        g.setColour(juce::Colour(0xff4b7483));g.drawEllipse(rim.reduced(64),1);
        text(g,readout,{642,116,80,36},28,0xffd8f7ee,false,true);
        text(g,keyMode,{642,149,80,12},9,0xff9fbec8,false,true);
        const auto guideWidth=juce::TextLayout::getStringWidth(juce::Font(juce::FontOptions(10.f)),guideStatus);
        g.setColour(juce::Colour(0xff789da4));g.fillEllipse(778.f-guideWidth,299,6,6);
        text(g,guideStatus,{450,289,337,24},10,0xff587e87,false,false,true);
        text(g,liveStatus,{12,323,310,20},9,0xffacc7cd);
        text(g,trackStatus,{371,323,196,20},9,0xff8ec6c1,false,true);
        text(g,latencyText,{655,323,132,20},9,0xffacc7cd,false,false,true);

    }
    void paintOverChildren(juce::Graphics& g)override{armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),33,gate());}
    void mouseDown(const juce::MouseEvent& e)override{
        moving=e.mods.isLeftButtonDown()&&e.y<33;
        if(moving)if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())dragger.startDraggingComponent(w,e);
    }
    void mouseDrag(const juce::MouseEvent& e)override{if(moving)if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())dragger.dragComponent(w,e,nullptr);}
    void mouseUp(const juce::MouseEvent&)override{moving=false;}

private:
    static void gradient(juce::Graphics& g,juce::Rectangle<int> r,juce::uint32 a,juce::uint32 b){
        g.setGradientFill(juce::ColourGradient(juce::Colour(a),0,float(r.getY()),juce::Colour(b),0,float(r.getBottom()),false));g.fillRect(r);
    }
    static void text(juce::Graphics& g,const juce::String& name,juce::Rectangle<int> r,float size,juce::uint32 c,
                     bool bold=false,bool centre=false,bool right=false){
        g.setColour(juce::Colour(c));g.setFont(juce::Font(juce::FontOptions(size,bold?juce::Font::bold:juce::Font::plain)));
        g.drawFittedText(name,r,centre?juce::Justification::centred:right?juce::Justification::centredRight:juce::Justification::centredLeft,1,.84f);
    }
    struct PresetForm final:juce::Component {
        explicit PresetForm(LegacyHarmonyNativeEditor& editor):owner(editor){setOpaque(true);}
        void paint(juce::Graphics& g)override{
            gradient(g,getLocalBounds(),0xff2f4d59,0xff193541);
            const auto action=owner.form;
            text(g,action==3?"Delete this user preset?":action==1?"Overwrite this user preset?":action==2?"Rename user preset":"My Presets",
                {13,42,323,14},11,0xffd1e8e8);
            text(g,owner.formError,{13,61,323,16},10,0xffffd4ba);
        }
        LegacyHarmonyNativeEditor& owner;
    };
    struct Button final:juce::Button {
        Button():juce::Button(""){}
        bool light=false,voice=false,power=false,dropdown=false,round=false,switchFace=false;
        void paintButton(juce::Graphics& g,bool hover,bool pressed)override {
            auto r=getLocalBounds().toFloat().reduced(.5f);
            const bool on=getToggleState(),hot=isEnabled()&&(hover||hasKeyboardFocus(false));
            if(switchFace){
                const auto y=float(getHeight())*.5f;
                const juce::Rectangle<float> track(.5f,y-7.5f,31,15);
                if(hot){g.setColour(juce::Colour(0x1e93c8ba));g.fillRoundedRectangle(r,4);}
                g.setColour(juce::Colour(on?0xff368f7d:0xff142f39));g.fillRoundedRectangle(track,8);
                g.setColour(juce::Colour(on?0xffaadaca:0xff75969d));g.drawRoundedRectangle(track,8,.8f);
                g.setColour(juce::Colour(on?0xffe0faee:0xffb0c9cd));g.fillEllipse(on?20.f:3.f,y-5.f,10.f,10.f);
                LegacyHarmonyNativeEditor::text(g,getButtonText(),{39,0,83,getHeight()},10,isEnabled()?0xffc5dadd:0xff8ea8ac);
                return;
            }
            auto a=juce::Colour(on?(round?0xffa0edc9:0xff559b8d):light?0xffe5eeee:0xff34515d);
            const auto b=juce::Colour(on?(round?0xff61caa0:0xff32736a):light?0xffc8d9db:0xff1a343f);
            if(round&&!on)a=a.withAlpha(hot?.52f:.27f);
            if(hot)a=a.brighter(.16f);
            if(pressed)a=a.darker(.28f);
            const float rad=round?r.getHeight()*.5f:4.f;
            g.setGradientFill(juce::ColourGradient(a,0,0,round&&!on?b.withAlpha(.30f):b,0,r.getHeight(),false));
            g.fillRoundedRectangle(r,rad);
            g.setColour(juce::Colour(on?0xff9ec6bc:light?0xff8ca9af:0xff5d7a86).withAlpha(round&&!on?.25f:.85f));
            g.drawRoundedRectangle(r,rad,.8f);
            const auto ink=juce::Colour(round&&on?0xff254d49:light&&!on?0xff274950:0xffe2f4f3)
                .withMultipliedAlpha(isEnabled()?1.f:.56f);
            if(power){
                const float cx=r.getCentreX(),cy=r.getCentreY();
                juce::Path p;p.addCentredArc(cx,cy+.7f,6,6,0,.62f,juce::MathConstants<float>::twoPi-.62f,true);
                g.setColour(juce::Colour(on?0xff79f8b1:0xffdc9b9a).withMultipliedAlpha(isEnabled()?1.f:.56f));
                g.strokePath(p,juce::PathStrokeType(1.6f));g.drawLine(cx,cy-7,cx,cy,1.5f);return;
            }
            auto box=getLocalBounds().reduced(3,0);
            if(voice){
                static const auto mic=juce::Drawable::parseSVGPath("M10.4 3.1a3.2 3.2 0 1 1 0 6.4 3.2 3.2 0 0 1 0-6.4ZM6.7 11.2c2.2-1.3 5.7-1.3 7.8 0 1.9 1.3 3 4.2 3 7.7H3.8c0-3.5 1.1-6.4 2.9-7.7Z M16.5 10.7l2-1.6 1 1.1-1.9 1.6-1.1-1.1Z");
                g.setColour(ink);g.fillPath(mic,juce::AffineTransform::scale(.48f).translated(4,9));box.removeFromLeft(12);
            }
            if(dropdown){
                const auto a2=box.removeFromRight(13).toFloat().getCentre();
                juce::Path arrow;arrow.startNewSubPath(a2.x-3,a2.y-1.5f);arrow.lineTo(a2.x,a2.y+2);arrow.lineTo(a2.x+3,a2.y-1.5f);
                g.setColour(ink);g.strokePath(arrow,juce::PathStrokeType(1.25f));box.removeFromLeft(6);
            }
            LegacyHarmonyNativeEditor::text(g,getButtonText(),box,round?(on?14.f:10.f):11.f,ink.getARGB(),round&&on,!dropdown);
        }
    };
    class DialLook final:public juce::LookAndFeel_V4 {
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float norm,float,float,juce::Slider& s)override{
            const float cx=x+w*.5f,cy=y+h*.5f,span=juce::MathConstants<float>::pi*1.5f,start=-span*.5f;
            g.setColour(juce::Colour(0x223a5c65));g.fillEllipse(cx-34,cy-31,68,70);
            juce::Path well;well.addCentredArc(cx,cy,38.1f,38.1f,0,start,-start,true);
            g.setColour(juce::Colour(0xff244350));g.strokePath(well,juce::PathStrokeType(5.2f));
            if(norm>.001f){
                juce::Path fill;fill.addCentredArc(cx,cy,38.1f,38.1f,0,start,start+norm*span,true);
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff43c4a6),cx,cy-40,juce::Colour(0xff94efcf),cx,cy+39,false));g.strokePath(fill,juce::PathStrokeType(5.2f));
            }
            g.setColour(juce::Colour(0xff658590));g.fillEllipse(cx-35,cy-35,70,70);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff0f5f5),cx-12,cy-20,juce::Colour(0xffa1b4ba),cx+24,cy+27,true));
            g.fillEllipse(cx-32,cy-32,64,64);
            g.setColour(juce::Colour(0xffe1ebee));g.drawEllipse(cx-32,cy-32,64,64,.85f);
            const float angle=start+span*norm;
            auto p=[=](float radius){return juce::Point<float>{cx+radius*std::sin(angle),cy-radius*std::cos(angle)};};
            g.setColour(juce::Colour(0xff33545e));g.drawLine({p(3),p(24)},3.f);
            if(s.hasKeyboardFocus(false)){g.setColour(juce::Colour(0x354bdbb2));g.drawEllipse(cx-42,cy-42,84,84,2);}
        }
    } dialLook;
    struct Factory{const char* name;float color,space,wet,gain;int mode,voices;};
    static constexpr std::array<Factory,11> factory{{
        {"Double Light",.74f,.48f,.36f,0,1,0},{"Double Wide",.80f,.82f,.52f,0,1,0},
        {"Natural Duo",.75f,.68f,.52f,0,0,2},{"Soft Trio",.75f,.77f,.65f,.6f,0,3},
        {"Wide Quartet",.78f,.85f,.6f,-.5f,0,4},{"Lush Five",.76f,.88f,.66f,-1,0,5},
        {"Tight Choir",.68f,.58f,.56f,-.5f,0,4},{"Close Blend",.68f,.44f,.34f,0,0,2},
        {"Warm Ballad",.66f,.68f,.48f,0,0,3},{"Pop Chorus",.82f,.85f,.58f,0,0,3},
        {"Gospel Ensemble",.73f,.88f,.69f,-1,0,5}
    }};
    static constexpr std::array<const char*,12> keys{{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"}};
    static constexpr std::array<const char*,4> dialLabels{{"COLOR","SPACE","WET","GAIN"}};
    static constexpr std::array<float S::*,4> dialFields{{&S::color,&S::space,&S::wet,&S::gainDb}};
    static constexpr std::array<double,4> defaultDial{{50,60,45,0}};
    static juce::String key(int id){return juce::isPositiveAndBelow(id,12)?keys[unsigned(id)]:"-";}
    static bool equal(const S& a,const S& b){
        return a.key==b.key&&a.scale==b.scale&&a.voices==b.voices&&a.voiceMode==b.voiceMode&&
               a.correction==b.correction&&a.guideMode==b.guideMode&&a.guideChannelId==b.guideChannelId&&
               a.wet==b.wet&&a.space==b.space&&a.color==b.color&&a.gainDb==b.gainDb;
    }
    static void manual(S& s){s.guideMode=0;s.guideChannelId=0;}
    bool retained()const{return host.retained&&host.retained();}
    bool canEdit()const{return retained()&&proc.isReady()&&host.canEdit&&host.canEdit();}
    B gate()const{return host.bypass?host.bypass():B::none;}
    bool hasDialDraft()const{return std::any_of(latestDials.begin(),latestDials.end(),[](const auto& v){return v.has_value();});}
    void timerCallback()override{refresh();}
    static void set(Button& b,bool on){b.setToggleState(on,juce::dontSendNotification);}
    void mount(Button& b,juce::String label,juce::String id,std::function<void()> fn,bool toggle){
        b.setButtonText(label);b.setComponentID("harm."+id);b.setToggleable(toggle);b.setWantsKeyboardFocus(true);
        b.onClick=std::move(fn);addAndMakeVisible(b);
        if(id.startsWith("note-"))b.round=true;
    }
    template<class F>bool edit(F&& patch){
        if(!canEdit()||gate()!=B::none||!proc.stateSnapshotQuiescent()||!host.submit)return false;
        auto s=proc.acceptedSettings();patch(s);
        if(!armix::harmony::valid(s)||!host.submit(s))return false;
        lastRequest=s;
        program.setButtonText(selectedId.isEmpty()?"Custom":"Custom (modified)");return true;
    }
    void chooseMusic(){
        if(!canEdit()||!host.sources)return;
        const auto candidates=host.sources();
        if(candidates.empty()){guideStatus="ADD MUSIC INPUT TRACK";repaint(400,285,392,34);return;}
        if(proc.acceptedSettings().guideMode==1){sourceMenu();return;}
        setSource(candidates.front().id);
    }
    bool setSource(std::uint64_t id){
        return edit([id](S& s){if(s.voiceMode==0){s.guideMode=id?1:0;s.guideChannelId=id;}});
    }
    void sourceMenu(){
        if(!canEdit()||!host.sources)return;
        const auto choices=host.sources();
        auto m=armix::native_mixer::makeMixerSvgMenu();m.addItem(1,"Manual key");
        for(int i=0;i<int(choices.size());++i)m.addItem(i+2,choices[i].name,true,choices[i].id==proc.acceptedSettings().guideChannelId);
        auto safe=juce::Component::SafePointer<LegacyHarmonyNativeEditor>(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(source).withMinimumWidth(181),
            [safe,choices](int id){if(safe&&id>0&&id<=int(choices.size())+1)safe->setSource(id==1?0:choices[id-2].id);});
    }
    void presetMenu(){
        if(!canEdit())return;
        auto m=armix::native_mixer::makeMixerSvgMenu();m.addSectionHeader("Factory");
        for(int i=0;i<int(factory.size());++i)m.addItem(i+1,factory[i].name);
        const auto users=host.presets?host.presets():std::vector<Preset>{};
        if(!users.empty()){m.addSectionHeader("My Presets");for(int i=0;i<int(users.size());++i)m.addItem(i+100,users[i].name);}
        auto safe=juce::Component::SafePointer<LegacyHarmonyNativeEditor>(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(program).withMinimumWidth(170),
            [safe,users](int i){if(!safe||i<=0)return;
                if(i<100)safe->recallFactory(unsigned(i-1));
                else if(i-100<int(users.size()))safe->recallUser(users[i-100].id,users[i-100].name);
            });
    }
    void manageMenu(){
        if(!canEdit()||selectedId.isEmpty())return;
        auto m=armix::native_mixer::makeMixerSvgMenu();
        m.addItem(1,"Save / Overwrite");m.addItem(2,"Rename");m.addItem(3,"Delete");
        auto safe=juce::Component::SafePointer<LegacyHarmonyNativeEditor>(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(manage),[safe](int id){if(safe&&id>0)safe->openForm(id);});
    }
    void openForm(int operation){
        if(!canEdit()||gate()!=B::none||!proc.stateSnapshotQuiescent()||(operation&&selectedId.isEmpty()))return;
        form=operation;formTarget=selectedId;formError={};
        name.setText(operation==2?selectedName:juce::String{},false);name.setVisible(operation==0||operation==2);
        confirm.setButtonText(operation==3?"Delete":operation==2?"Rename":"Save");
        formPanel.setVisible(true);formPanel.toFront(false);
        for(juce::Component* c:std::array<juce::Component*,3>{&name,&confirm,&cancel})c->toFront(false);
        // The preset form owns this part of the front panel while open.
        if(isShowing()){if(name.isVisible())name.grabKeyboardFocus();else confirm.grabKeyboardFocus();}
        formPanel.repaint();
    }
    void hideForm(){form=-1;formError={};formPanel.setVisible(false);}
    void commitForm(){
        if(form<0||!canEdit()||gate()!=B::none||!proc.stateSnapshotQuiescent()||!host.write)return;
        const auto input=name.getText().trim();
        formError=host.write(form,formTarget,input);
        if(formError.isEmpty()){
            if(form==3){selectedId={};program.setButtonText("Custom");}
            if(form==0||form==2){selectedId=formTarget;selectedName=input;program.setButtonText(input);}
            hideForm();
        }else formPanel.repaint();
    }
    struct PresetReceipt {S expected;juce::String id,name;};
    std::optional<PresetReceipt> pendingPreset;
    S lastRequest;
    P& proc;Host host;
    std::array<Button,12> notes;
    std::array<Button,4> voices;
    std::array<Button,2> mode,scale,guide;
    std::array<juce::Slider,4> dials;
    Button tune,source,program,save,manage,power,confirm,cancel;
    armix::ui::FloatingCloseButton close;
    juce::TextEditor name;
    PresetForm formPanel{*this};
    juce::ComponentDragger dragger;
    std::array<std::optional<float>,4> latestDials;
    std::array<juce::String,4> dialValues;
    juce::String sourceName,readout,keyMode,guideStatus,trackStatus,liveStatus,latencyText,selectedId,selectedName,formTarget,formError;
    std::uint64_t sourceId=0;
    int form=-1;
    bool moving=false;
    B lastGate=B::none;
};
}
