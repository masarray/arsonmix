// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPowerControl.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include "../../src/native_mixer/NativeSvgMenu.h"
#include "HarmoniceKeyDeckLook.h"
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
        bool detached=false;
    };
    explicit LegacyHarmonyNativeEditor(P& p):AudioProcessorEditor(p),proc(p) {
        setOpaque(true);
        for(int i=0;i<12;++i)mount(notes[i],keys[i],"note-"+juce::String(i),[this,i]{edit([i](S& s){s.key=i;manual(s);});},true);
        for(const auto k:keydeck::sharps)notes[k].toFront(false);
        for(int i=0;i<4;++i){
            mount(voices[i],juce::String(i+2),"voices-"+juce::String(i+2),[this,i]{edit([i](S& s){s.voices=i+2;});},true);
            voices[i].light=true;voices[i].voicing=true;voices[i].setTitle(juce::String(i+2)+" harmony voices");
            auto& d=dials[i];d.setLookAndFeel(&dialLook);d.setSliderStyle(juce::Slider::RotaryVerticalDrag);
            d.setTextBoxStyle(juce::Slider::NoTextBox,true,0,0);d.getProperties().set("keydeckDial",i);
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
            scale[i].light=true;scale[i].voicing=true;
        }
        mount(tune,"PITCH TUNE","tune",[this]{edit([](S& s){s.correction=!s.correction;});},true);
        tune.light=true;
        mount(source,"GUIDE : MANUAL","source",[this]{sourceMenu();},false);source.light=true;source.dropdown=true;
        mount(program,"Custom","program",[this]{presetMenu();},false);program.dropdown=true;
        mount(save,"SAVE AS","save",[this]{openForm(0);},false);
        mount(manage,"...","manage",[this]{manageMenu();},false);manage.setTitle("Manage user preset");
        power.setComponentID("harm.power");
        power.onClick=[this]{if(canEdit()&&host.toggle&&gate()!=B::rack&&gate()!=B::global)host.toggle();};
        addAndMakeVisible(power);
        close.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        close.setComponentID("harm.close");
        addAndMakeVisible(close);
        mount(confirm,"Save","preset-confirm",[this]{commitForm();},false);confirm.light=true;
        mount(cancel,"Cancel","preset-cancel",[this]{hideForm();},false);cancel.light=true;
        name.setComponentID("harm.preset-name");name.setTitle("User preset name");name.setInputRestrictions(80);
        name.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff18323d));
        name.setColour(juce::TextEditor::textColourId,juce::Colour(0xffd6ebe9));
        name.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff527d80));
        name.onReturnKey=[this]{commitForm();};name.onEscapeKey=[this]{hideForm();};
        addChildComponent(choices);
        addChildComponent(formPanel);
        formPanel.addAndMakeVisible(name);formPanel.addAndMakeVisible(confirm);formPanel.addAndMakeVisible(cancel);
        hideForm();
        setSize(keydeck::width,keydeck::height);refresh();
    }
    ~LegacyHarmonyNativeEditor()override {stopTimer();for(auto& d:dials)d.setLookAndFeel(nullptr);}
    void bindHost(Host h){host=std::move(h);refresh();}
    void setHostVisible(bool visible){
        if(visible){refresh();startTimerHz(12);}else{stopTimer();latestDials={};hideForm();choices.hide();}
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
            if(value!=dialValues[i]){dialValues[i]=value;repaint(keydeck::dialX[unsigned(i)]+101,259,74,51);}
        }
        for(int i=0;i<2;++i){
            mode[i].setEnabled(steady);set(mode[i],s.voiceMode==i);
            scale[i].setEnabled(steady&&harmony);set(scale[i],s.scale==i);

        }
        tune.setEnabled(steady);set(tune,s.correction);
        tune.setButtonText(s.correction?"TUNE ON":"TUNE OFF");
        const bool music=harmony&&s.guideMode==1;
        source.setEnabled(steady&&harmony);
        if(music&&sourceId!=s.guideChannelId){
            sourceId=s.guideChannelId;sourceName="MUSIC";
            if(host.sources)for(const auto& item:host.sources())if(item.id==sourceId){sourceName=item.name;break;}
        }else if(!music){sourceId=0;sourceName=harmony?"MANUAL":"DOUBLER";}
        source.setButtonText("GUIDE : "+sourceName);
        if(!ready||!harmony)choices.hideGuide();
        if(!ready)choices.hide();
        const auto b=gate();
        power.present(armix::ui::captionPowerFromReadback(live,b),
            access&&bool(host.toggle)&&b!=B::global&&b!=B::rack);
        program.setEnabled(steady);save.setEnabled(steady&&!!host.write);
        manage.setVisible(selectedId.isNotEmpty()&&!!host.write);
        manage.setEnabled(steady&&manage.isVisible());
        confirm.setEnabled(steady);
        const auto actual=live?proc.effectiveKeyCode():-1;
        const auto note=live&&!host.detached?proc.observedNote():-1;
        const auto observed=live&&music&&!host.detached?proc.observedMusicKey():-1;
        const auto scaleHint=live&&music&&!host.detached?proc.observedMusicScale():-1;
        const auto headline=!live?juce::String("-"):!harmony?"UNI":key(actual<0?-1:actual%12);
        const juce::String caption=!harmony?"UNISON":actual<0?"KEY":actual/12==0?"MAJOR":"MINOR";
        const juce::String guideText=!harmony?"VOCAL DOUBLER":!music?"MANUAL ROOT SELECT":"MUSIC REFERENCE";
        const auto tracking=music?(host.detached?juce::String("NO AUDIO DEVICE"):observed>=0&&scaleHint>=0?
            "DETECTED "+key(observed)+(scaleHint==0?" MAJ":" MIN"):"LISTENING") :
            host.detached?juce::String("NO AUDIO DEVICE"):note<0?juce::String("VOICE WAITING"):"TRACKING "+key(note%12)+juce::String(note/12-1);
        const juce::String status=!live?"UNAVAILABLE":!proc.stateSnapshotQuiescent()?"APPLYING":b!=B::none?"BYPASSED":host.detached?"OFFLINE":"ACTIVE";
        const auto latency=live?juce::String(proc.getLatencySamples())+" SAMPLES":juce::String{};
        if(headline!=readout||caption!=keyMode||guideText!=guideStatus||tracking!=trackStatus||
           status!=liveStatus||latency!=latencyText||b!=lastGate||doubler==harmony){
            const bool dimChanged=b!=lastGate;
            readout=headline;keyMode=caption;guideStatus=guideText;trackStatus=tracking;liveStatus=status;latencyText=latency;
            lastGate=b;doubler=!harmony;
            if(dimChanged)repaint();else{repaint(240,63,564,141);repaint(26,140,189,24);repaint(29,309,178,17);}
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
        program.setBounds(336,7,358,27);save.setBounds(707,7,78,27);manage.setBounds(796,7,27,27);
        close.setBounds(getWidth()-16-close.extent,8,close.extent,close.extent);
        power.setBounds(close.getX()-5-power.extent,8,power.extent,power.extent);
        for(int i=0;i<4;++i){
            constexpr std::array<int,4> voiceX{{835,880,925,970}};
            voices[i].setBounds(voiceX[unsigned(i)],90,39,27);
            dials[i].setBounds(keydeck::dialX[unsigned(i)],233,100,100);
        }
        for(int i=0;i<2;++i){
            mode[i].setBounds(31,175+i*30,181,25);scale[i].setBounds(835+i*95,147,84,27);
        }
        for(int i=0;i<12;++i)notes[i].setBounds(keydeck::keys[unsigned(i)]);
        tune.setBounds(31,247,181,24);source.setBounds(31,277,181,24);
        choices.setBounds(getLocalBounds());
        formPanel.setBounds(650,44,349,86);
        name.setBounds(13,7,181,25);confirm.setBounds(202,7,62,25);cancel.setBounds(270,7,65,25);
    }
    void paint(juce::Graphics& g)override {
        using namespace keydeck;
        g.fillAll(ink(0xff111719));g.drawImageAt(plate(),0,0);
        text(g,"HARMONICE",{20,0,126,40},11,0xffe8eee8,true);
        text(g,"KEYDECK / STUDIO SERIES",{158,0,175,40},9,0xffacbdb6);
        text(g,"ARSONMIX : STUDIO",{31,76,171,15},9,0xffd5c7ad,true);
        text(g,"Harmonice",{30,92,181,38},28,0xfff0eee4,true);
        static const auto lens=svg(art::keydeck_lens_svg,art::keydeck_lens_svgSize);
        if(liveStatus=="ACTIVE")authored(g,lens.get(),{27,144,16,16});
        else solid(g,{32,149,6,6},3,liveStatus=="BYPASSED"?0xffcc9e5c:0xff657471);
        text(g,liveStatus,{45,142,162,20},10,0xffc7e8d8,true);
        text(g,latencyText.isEmpty()?"STUDIO / 01":"STUDIO / "+latencyText,{31,310,174,16},9,0xff9eada6);
        text(g,"KEYDECK",{257,71,133,14},9,0xffa8c9bd,true);
        text(g,guideStatus,{391,73,247,14},9,0xffaecdc1,true);
        text(g,host.channel.isNotEmpty()?host.channel:trackStatus,{669,73,119,14},9,0xffa7bdb5,false,juce::Justification::centredRight);
        text(g,readout,{255,92,103,60},42,0xffe2f6e5,true);
        text(g,keyMode,{258,150,104,18},10,0xffa5d4bf);
        text(g,guideStatus=="MUSIC REFERENCE"?trackStatus:"ROOT NOTE",{257,173,110,11},9,0xffa7bdb5);
        text(g,"VOICING",{835,66,180,19},11,0xff222f2a,true);
        text(g,"SCALE",{836,126,174,11},9,0xff2e4037,true);
        text(g,"TONE / MIX",{250,220,131,11},9,0xffced4c8,true);
        text(g,"LEAD + BACKING",{901,220,110,10},8,0xffafbeb3,false,juce::Justification::centredRight);
        for(int i=0;i<4;++i){
            const int x=dialX[unsigned(i)]+101;
            text(g,dialLabels[unsigned(i)],{x,263,75,17},10,0xffeef1e9,true);
            text(g,dialValues[unsigned(i)],{x,282,75,17},10,0xffd7e3dc);
        }
    }
    void paintOverChildren(juce::Graphics& g)override{
        if(doubler&&lastGate==B::none&&!choices.isVisible()){
            keydeck::solid(g,{386,92,403,94},6,0xc5122421);
            text(g,"UNISON DOUBLER",{390,109,390,65},13,0xffb2d4c2,true,true);
        }
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),keydeck::header,gate());
    }
    void mouseDown(const juce::MouseEvent& e)override{
        moving=e.mods.isLeftButtonDown()&&e.y<keydeck::header;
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
        bool light=false,dropdown=false,piano=false,sharp=false,modeKey=false,voicing=false;
        void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
            using namespace keydeck;
            const bool on=getToggleState(),hot=isEnabled()&&(hover||hasKeyboardFocus(false));
            const auto r=voicing?getLocalBounds().toFloat().reduced(1.f,1.5f):getLocalBounds().toFloat().reduced(.4f);
            Ink c=light?0xff263932:0xffe6eee9;
            if(piano){
                if(on){
                    fill(g,r,4,{{0,0xff4ec395},{.24f,0xff9affcf},{.76f,0xff71efb8},{1,0xff34a879}});
                    auto glow=juce::ColourGradient(ink(0x8ae7fff1),r.getCentreX(),r.getY()+7.f,
                        ink(0x00e7fff1),r.getCentreX(),r.getBottom(),true);
                    g.setGradientFill(glow);g.fillRoundedRectangle(r.reduced(1.f),3.f);
                }
                else if(sharp){fill(g,r,4,{{0,0xff495b55},{.10f,0xff273c35},{.81f,0xff1b2b28},{1,0xff15241f}});c=0xffe6eee9;}
                else fill(g,r,4,{{0,0xffbeccc3},{.13f,0xffe8eae1},{.78f,0xffd5dbd1},{1,0xffa2b4aa}});
            }else if(voicing){
                if(!pressed){
                    solid(g,r.translated(0.f,1.1f),4,0x580a1510);
                    solid(g,r.reduced(.5f).translated(0.f,1.55f),4,0x420a1510);
                }
                if(on)fill(g,r,4,{{0,0xffc3ecce},{.18f,0xffacd8bd},{1,0xff81aa93}});
                else fill(g,r,4,{{0,0xffeaede6},{.16f,0xffd8ded4},{1,0xffb8c1b7}});
            }else if(modeKey)solid(g,r,4,on?0xff234c43:0xff223238);
            else if(light&&on)solid(g,r,4,0xff9cc6ae);
            else if(light&&!dropdown&&getHeight()>=27)solid(g,r,4,0xffccd0c8);
            else if(light)fill(g,r,4,{{0,0xffe0e0d9},{.48f,0xffcbcdca},{1,0xffb3b7b2}});
            else fill(g,r,4,{{0,0xff394849},{.18f,0xff2a383a},{.88f,0xff18252a},{1,0xff182127}});
            if(hot)solid(g,r,4,light?0x34f6ffed:0x297bd1ae);
            if(pressed)solid(g,r,4,0x30081412);
            if(!isEnabled()&&!piano)solid(g,r,4,light?0x538c9189:0x38101615);
            auto box=getLocalBounds().reduced(4,0);
            if(dropdown){
                const auto at=box.removeFromRight(light?12:27).toFloat().getCentre();
                static const auto chevron=juce::Drawable::parseSVGPath("M1 1.5 L4 4.3 L7 1.5");
                g.setColour(ink(light?0xff38594e:0xffb5dcce));
                g.strokePath(chevron,juce::PathStrokeType(1.f),juce::AffineTransform::translation(at.x-4,at.y-3));
                if(light)box.removeFromLeft(5);
            }
            if(piano){box.removeFromTop(getHeight()-(sharp?18:23));box.removeFromBottom(4);}
            const auto name=getButtonText();
            keydeck::text(g,name,box,piano?9.f:10.f,c,true,
                          light&&dropdown?juce::Justification::centredLeft:juce::Justification::centred);
        }
    };
    class ChoiceLayer final:public juce::Component {
    public:
        struct Item{juce::String name,id;std::function<void()> apply;bool active;};
        ChoiceLayer(){setWantsKeyboardFocus(true);addAndMakeVisible(view);view.setViewedComponent(&rows,false);
            view.setScrollBarsShown(true,false);rows.addChildComponent(section);
            section.setFont(keydeck::font(9.f,true));section.setColour(juce::Label::textColourId,juce::Colour(0xffb8cfc3));}
        ~ChoiceLayer()override{view.setViewedComponent(nullptr,false);}
        void show(juce::Component& anchor,juce::Rectangle<int> r,juce::String title,int cols,bool isGuide,std::vector<Item> options){
            invoker=&anchor;panel=r;heading=std::move(title);guide=isGuide;
            buttons.clear();view.setBounds(r.reduced(8,0).withTrimmedTop(30).withTrimmedBottom(7));
            const int pageH=view.getHeight(),rowHeight=guide?33:40;
            const int per=cols==2?6:int(options.size());
            const int optionCount=int(options.size());
            const int factoryRows=6,musicLabelSpace=30;
            const int needed=guide?optionCount*rowHeight+musicLabelSpace:
                (factoryRows+(juce::jmax(0,optionCount-12)+1)/2)*rowHeight;
            const int avail=view.getWidth()-(needed>pageH?view.getScrollBarThickness():0);
            rows.setSize(avail,juce::jmax(pageH,needed));
            section.setVisible(guide);section.setBounds(2,34,avail-4,24);
            if(guide)section.setText(optionCount>1?"MUSIC REFERENCE":"NO ELIGIBLE MUSIC INPUT",juce::dontSendNotification);
            for(int i=0;i<int(options.size());++i){
                auto& o=options[unsigned(i)];auto b=std::make_unique<Button>();
                b->setComponentID(o.id);b->setButtonText(o.name);b->setWantsKeyboardFocus(true);
                b->setToggleable(true);b->setToggleState(o.active,juce::dontSendNotification);b->modeKey=true;
                const int col=cols==1?0:i<12?i/per:(i-12)%2;
                const int row=cols==1?i:i<12?i%per:6+(i-12)/2;
                b->setBounds(col*(avail/cols),row*rowHeight+(guide&&i>0?musicLabelSpace:0),avail/cols-4,rowHeight-4);
                b->onClick=[this,apply=std::move(o.apply)]{hide(true);if(apply)apply();};
                rows.addAndMakeVisible(*b);buttons.push_back(std::move(b));
            }
            view.setViewPosition(0,0);setVisible(true);toFront(false);
            if(isShowing()&&!buttons.empty())buttons.front()->grabKeyboardFocus();
            repaint();
        }
        void hide(bool focus=false){
            if(!isVisible())return;
            setVisible(false);
            if(focus)if(auto* c=invoker.getComponent();c&&c->isShowing()&&c->isEnabled())c->grabKeyboardFocus();
        }
        void hideGuide(){if(guide)hide();}
        bool keyPressed(const juce::KeyPress& k)override{if(k.getKeyCode()!=juce::KeyPress::escapeKey)return false;hide(true);return true;}
        void mouseDown(const juce::MouseEvent& e)override{if(!panel.contains(e.getPosition()))hide(true);}
        void paint(juce::Graphics& g)override{
            const auto r=panel.toFloat();
            juce::DropShadow(juce::Colour(0xaa0b1210),7,{0,4}).drawForPath(g,keydeck::shell(r,5));
            keydeck::fill(g,r,5,{{0,0xff2b3936},{1,0xff171f1d}});
            keydeck::text(g,heading,panel.reduced(9,0).withHeight(29),10,0xffd0e6da,true);
        }
    private:
        juce::Component rows;juce::Viewport view;juce::Label section;std::vector<std::unique_ptr<Button>> buttons;
        juce::Component::SafePointer<juce::Component> invoker;
        juce::Rectangle<int> panel;juce::String heading;
        bool guide=false;
    };
    class DialLook final:public juce::LookAndFeel_V4 {
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float norm,float,float,juce::Slider& s)override{
            const int i=juce::jlimit(0,3,int(s.getProperties().getWithDefault("keydeckDial",0)));
            static const keydeck::Dials art;
            art.draw(g,i,{float(x),float(y),float(w),float(h)},norm);
            if(s.hasKeyboardFocus(false)){
                g.setColour(juce::Colour(0x4089dbb3));g.drawEllipse(float(x+3),float(y+3),float(w-6),float(h-6),1.2f);
            }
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
        if(id.startsWith("note-")){
            b.piano=true;b.light=true;
            b.sharp=std::find(keydeck::sharps.begin(),keydeck::sharps.end(),id.fromLastOccurrenceOf("-",false,false).getIntValue())!=keydeck::sharps.end();
        }
        if(id.startsWith("mode-"))b.modeKey=true;
    }
    template<class F>bool edit(F&& patch){
        if(!canEdit()||gate()!=B::none||!proc.stateSnapshotQuiescent()||!host.submit)return false;
        auto s=proc.acceptedSettings();patch(s);
        if(!armix::harmony::valid(s)||!host.submit(s))return false;
        lastRequest=s;
        program.setButtonText(selectedId.isEmpty()?"Custom":"Custom (modified)");return true;
    }
    bool setSource(std::uint64_t id){
        if(proc.acceptedSettings().voiceMode!=0)return false;
        return edit([id](S& s){s.guideMode=id?1:0;s.guideChannelId=id;});
    }
    void sourceMenu(){
        if(!canEdit()||gate()!=B::none||proc.acceptedSettings().voiceMode!=0||!host.sources)return;
        std::vector<ChoiceLayer::Item> items;
        items.push_back({"Manual Key","harm.source-manual",[this]{setSource(0);},sourceId==0});
        const auto list=host.sources();
        for(const auto& item:list)items.push_back({item.name,"harm.source-"+juce::String(std::to_string(item.id)),
                                                   [this,id=item.id]{setSource(id);},item.id==sourceId});
        choices.show(source,{31,91,266,183},"GUIDE",1,true,std::move(items));
    }
    void presetMenu(){
        if(!canEdit()||gate()!=B::none)return;
        std::vector<ChoiceLayer::Item> items;
        items.push_back({"Custom","harm.preset-custom",[this]{selectedId={};program.setButtonText("Custom");},program.getButtonText()=="Custom"});
        for(unsigned i=0;i<factory.size();++i)items.push_back({factory[i].name,"harm.factory-"+juce::String(int(i)),
            [this,i]{recallFactory(i);},program.getButtonText()==factory[i].name});
        if(host.presets)for(const auto& item:host.presets())items.push_back({item.name,"harm.user-"+item.id,
            [this,item]{recallUser(item.id,item.name);},item.id==selectedId});
        choices.show(program,{336,38,358,276},"PRESETS",2,false,std::move(items));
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
    std::array<Button,2> mode,scale;
    std::array<juce::Slider,4> dials;
    Button tune,source,program,save,manage,confirm,cancel;
    armix::ui::FxCaptionPowerControl power{"Harmonice power"};
    armix::ui::FloatingCloseButton close;
    juce::TextEditor name;
    PresetForm formPanel{*this};
    ChoiceLayer choices;
    juce::ComponentDragger dragger;
    std::array<std::optional<float>,4> latestDials;
    std::array<juce::String,4> dialValues;
    juce::String sourceName,readout,keyMode,guideStatus,trackStatus,liveStatus,latencyText,selectedId,selectedName,formTarget,formError;
    std::uint64_t sourceId=0;
    int form=-1;
    bool moving=false,doubler=false;
    B lastGate=B::none;
};
}
