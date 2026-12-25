// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"
#include "NativeSoundPadEditPopover.h"
#include "NativeFaderPanel.h"
#include "CanonicalMixerProjection.h"
#include "../ArSonFloatingCloseButton.h"

namespace armix::native_mixer {
// Native presentation of the owner's 172 x 876 SoundPad design. The sole
// runtime/controller already owns the sample bank, ChannelId and readback.
class NativeSoundPadStrip final : public juce::Component {
    class Cap final : public juce::Button {
    public:
        Cap():Button("SoundPad"){
            setWantsKeyboardFocus(true);
            setTriggeredOnMouseDown(true); // one trigger per press, never on release
        }
        std::function<void(juce::Point<int>)> menu;
        void update(juce::String text,juce::Colour hue,const juce::Drawable* icon,
                    const juce::Drawable* loopIcon,bool occupied,bool playable,bool playing,bool preparing,std::uint64_t sequence){
            const bool newVoice=sequence!=lastPlayback;
            lastPlayback=sequence;
            if(playing||newVoice)playbackSeenSincePress=true;
            if(!newVoice&&label==text&&tone==hue&&glyph==icon&&loop==loopIcon&&loaded==occupied&&
               ready==playable&&active==playing&&loading==preparing)return;
            label=std::move(text);tone=hue;glyph=icon;loop=loopIcon;
            loaded=occupied;ready=playable;active=playing;loading=preparing;
            setTitle(label);setDescription(loading?"Loading":active?"Playing":juce::String{});
            setToggleState(active,juce::dontSendNotification);repaint();
        }
        void mouseDown(const juce::MouseEvent& e)override{
            if(e.mods.isPopupMenu()){if(menu)menu(e.getScreenPosition());return;}
            if(e.mods.isLeftButtonDown()){
                playbackSeenSincePress=false;
                Button::mouseDown(e);
            }
        }
        void mouseUp(const juce::MouseEvent& e)override{
            if(!e.mods.isPopupMenu())Button::mouseUp(e);
        }
        void rejectPress(){if(!playbackSeenSincePress){playbackSeenSincePress=true;repaint();}}
        bool keyPressed(const juce::KeyPress& k)override{
            if(k==juce::KeyPress(juce::KeyPress::F10Key,juce::ModifierKeys::shiftModifier,0)){
                if(menu)menu(getScreenBounds().getBottomLeft());return true;
            }
            return Button::keyPressed(k);
        }
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            if(getWidth()<=0||getHeight()<=0)return;
            // Fit the cap's face, not the entire mixer strip or meter deck.
            auto r=getLocalBounds().toFloat();
            g.setColour(juce::Colour(0xff101213));g.fillRoundedRectangle(r,5);
            g.setColour(juce::Colour(0xff24282a));g.drawRoundedRectangle(r.reduced(.5f),5,1);
            auto silicone=r.reduced(2,1).withTrimmedBottom(2);
            if(down)silicone.translate(0,1);
            // Click shares the live lamp appearance for immediate feedback.
            // Render readback then owns the lamp even if playback ends
            // before the mouse is released.
            const bool lit=active||(down&&ready&&!playbackSeenSincePress);
            const auto white=juce::Colour(loading&&!active?0xffe3e4e1:0xfff1f1ed);
            const auto light=tone.withMultipliedSaturation(1.26f);
            const auto tint=white.interpolatedWith(tone,!loaded?0.f:hover?.23f:.12f);
            const auto p=silicone.withTrimmedBottom(2.f);
            const auto c=p.getCentre(); // align optical core to the center of the silicone face
            const auto focus=hasKeyboardFocus(false);
            if(lit){
                // RGB under translucent silicone: light in the socket, a
                // darker physical skirt, then bright diffusion inside the cap.
                // This is painted only on state/size changes, with no blur,
                // image allocation, animation timer or extra layers at idle.
                const auto led=light.interpolatedWith(juce::Colours::white,.12f);
                g.setColour(light.withAlpha(.34f));g.drawRoundedRectangle(silicone.expanded(1.1f),6.f,2.3f);
                g.setColour(led.withAlpha(.78f));g.drawRoundedRectangle(silicone.expanded(.15f),5.1f,1.35f);
                g.setGradientFill(juce::ColourGradient(led,0.f,p.getY(),light.darker(.42f),0.f,silicone.getBottom(),false));
                g.fillRoundedRectangle(silicone,5.f);
                const auto core=light.interpolatedWith(juce::Colours::white,down?.73f:.65f);
                juce::ColourGradient transmission(core,c.x,c.y,light.darker(.17f),
                    c.x+std::max(1.f,std::hypot(p.getWidth(),p.getHeight())*.55f),c.y,true);
                transmission.addColour(.15,light.interpolatedWith(juce::Colours::white,.42f));
                transmission.addColour(.43,light.interpolatedWith(juce::Colours::white,.17f));
                transmission.addColour(.78,led);
                g.setGradientFill(transmission);g.fillRoundedRectangle(p,4.5f);
                const auto rim=led.interpolatedWith(juce::Colours::white,.56f);
                g.setColour(rim.withAlpha(.76f));g.drawRoundedRectangle(p.reduced(.8f),4,1.20f);
            }else{
                const auto mix=[&](juce::uint32 value,float fraction){return tint.interpolatedWith(juce::Colour(value),fraction);};
                juce::ColourGradient edge(mix(0xfffff4e7,.30f),0,p.getY(),mix(0xff182027,.55f),0,silicone.getBottom(),false);
                edge.addColour(.42,mix(0xff8b9092,.25f));g.setGradientFill(edge);g.fillRoundedRectangle(silicone,5);
                juce::ColourGradient face(tint,c.x,c.y,mix(0xfffffaf6,hover?.30f:.25f),c.x+43,c.y,true);
                face.addColour(.67,mix(0xffffffff,.08f));g.setGradientFill(face);g.fillRoundedRectangle(p,4.5f);
                juce::ColourGradient rim(juce::Colour(0xaffff7ea),0,p.getY(),juce::Colour(0x1afff6ee),0,p.getBottom(),false);
                rim.addColour(.18,juce::Colour(0x50fffdf6));rim.addColour(.76,juce::Colour(0x08ffffff));
                g.setGradientFill(rim);g.drawRoundedRectangle(p.reduced(.8f),4,1.45f);
            }
            if(focus){
                g.setColour(juce::Colour(0xffc9edf4));g.fillEllipse(r.getCentreX()-.65f,r.getBottom()-2,1.3f,1.3f);
            }
            const float capScale=std::min({1.f,r.getWidth()/78.f,r.getHeight()/76.f});
            if(getHeight()<29){
                g.setColour(juce::Colour(0xff253033));g.setFont(juce::FontOptions(8.f,juce::Font::bold));
                g.drawFittedText(loading?"Loading":label,getLocalBounds().reduced(4,0),juce::Justification::centred,1,.72f);
                return;
            }
            const float icon=20.f*capScale, centreY=r.getCentreY()+(down?1.f:0.f);
            if(glyph)glyph->drawWithin(g,{r.getCentreX()-icon*.5f,centreY-18.6f*capScale,icon,icon},
                                      juce::RectanglePlacement::centred,1.f);
            if(loop)loop->drawWithin(g,{r.getRight()-17.f,6.f,10.f,10.f},juce::RectanglePlacement::centred,.7f);
            g.setColour(juce::Colour(0xff253033));g.setFont(juce::FontOptions(std::max(8.f,10.f*capScale),juce::Font::bold));
            g.drawFittedText(loading?"Loading":label,{5,static_cast<int>(centreY+3.f*capScale),std::max(0,getWidth()-10),13},juce::Justification::centred,1,.72f);
        }
    private:
        juce::String label;
        juce::Colour tone{0xffe9838d};
        const juce::Drawable *glyph=nullptr,*loop=nullptr;
        std::uint64_t lastPlayback=0;
        bool loaded=false,ready=false,active=false,loading=false,playbackSeenSincePress=false;
    };
    class Tool final:public juce::Button {
    public:
        Tool(const char* label,const char* shape):Button(label),path(juce::Drawable::parseSVGPath(shape)){setTitle(label);setWantsKeyboardFocus(true);}
        void paintButton(juce::Graphics& g,bool over,bool down)override{
            auto r=getLocalBounds().toFloat().reduced(.6f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(over?0xff41474b:0xff303436),0,r.getY(),juce::Colour(0xff202426),0,r.getBottom(),false));
            g.fillRoundedRectangle(r,2);
            g.setColour(juce::Colour(0xffd8dbda).withAlpha(isEnabled()?1.f:.45f));
            const auto c=r.getCentre();
            const auto p=juce::AffineTransform::scale(.43f).translated(c.x-5.16f,c.y-5.16f+(down?1.f:0.f));
            g.strokePath(path,juce::PathStrokeType(1.35f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded),p);
            if(hasKeyboardFocus(false)){g.setColour(juce::Colour(0xffc9edf4));g.fillEllipse(c.x-.8f,r.getBottom()-2,1.6f,1.6f);}
        }
    private:
        juce::Path path;
    };
public:
    static constexpr int width=172,height=876,levelTop=485,levelHeight=359,footerHeight=32;
    explicit NativeSoundPadStrip(const HardwareArtwork& a):artwork(a),level(a),
        mute(a,KeyKind::mute,"Mute SoundPad"),solo(a,KeyKind::solo,"Solo SoundPad"),pfl(a,KeyKind::pfl,"PFL SoundPad"){
        setSize(width,height);setOpaque(true);setTitle("ArSon SoundPad");
        selectionMouse.pick=[this]{requestSelection();};
        addMouseListener(&selectionMouse,true);
        for(int i=0;i<10;++i){
            auto& c=caps[std::size_t(i)];addAndMakeVisible(c);
            c.onClick=[this,i]{trigger(page*10+i);};c.menu=[this,i](juce::Point<int> at){openPadEditor(page*10+i,at);};
        }
        for(auto* c:std::array<juce::Component*,9>{&prev,&next,&stop,&move,&close,&mute,&solo,&pfl,&level})addAndMakeVisible(*c);
        prev.onClick=[this]{changePage(0);};next.onClick=[this]{changePage(1);};
        stop.onClick=[this]{emit(auxiliaryCommand("soundPadStopAll"));};
        move.onClick=[this]{if(onMove)onMove();};close.onClick=[this]{if(onClose)onClose();};
        mute.onClick=[this]{switchKey("mute");};solo.onClick=[this]{switchKey("solo");};pfl.onClick=[this]{switchKey("pfl");};
        level.onIntent=[this](FaderIntent intent){sendFader(intent);};
        refreshPads();
    }
    ~NativeSoundPadStrip() override{removeMouseListener(&selectionMouse);dismissPadPopover();}
    std::function<void(const juce::var&)> dispatch;
    std::function<void(const juce::String&)> playbackUnavailable;
    std::function<void()> onClose,onMove,onSelect;
    bool isVisuallySelected()const noexcept{return selected;}
    void setVisualSelected(bool value){
        if(selected==value)return;
        selected=value;repaint();
    }
    void mouseDown(const juce::MouseEvent& e)override{
        if(e.mods.isLeftButtonDown()||e.mods.isPopupMenu())requestSelection();
    }
    std::function<std::unique_ptr<juce::Component>(int,const juce::String&)> editShortcut;
    std::function<std::optional<ChannelIdentityFace>(std::uint64_t)> readIdentity;
    int pageIndex()const noexcept{return page;}
    void changePage(int value){const auto p=juce::jlimit(0,1,value);if(p==page)return;dismissPadPopover();++presentation;page=p;refreshPads();repaint(pageLabelBounds());}
    void setDetached(bool detached){move.setTitle(detached?"Dock SoundPad":"Detach SoundPad");}
    void receive(const juce::var& nextState){
        const auto rows=nextState.getProperty("pads",{});
        if(!rows.isArray()||rows.size()!=20)return;
        const auto old=state.getProperty("fader",{});const auto f=nextState.getProperty("fader",{});
        if(!sameContext(old,f)){level.cancelGesture();faderLease=juce::var{};}
        const auto previousProblem=state.getProperty("error",{});
        const auto editorPad=padEditor?padEditor->pad():-1;
        const auto previousRow=row(editorPad);
        state=nextState;
        if(editorPad>=0&&previousRow.getProperty("generation",{})!=row(editorPad).getProperty("generation",{}))
            dismissPadPopover();
        refreshPadRecordState();refreshPads();refreshLevel();
        if(previousProblem!=state.getProperty("error",{}))setDescription(state.getProperty("error","").toString());
    }
    void advanceMeters(){
        if(!isShowing())return;
        if(refreshIdentity())refreshLevel();
        else level.advanceMeterHold();
    }
    void placeScaled(float scale,juce::Point<int> parentOrigin){
        setTransform(juce::AffineTransform::scale(scale).translated(float(parentOrigin.x),float(parentOrigin.y)));
    }
    // Docked presentation takes the exact shared bank row boundaries.
    // Attached children do not get a scale transform, unlike the detached preview.
    void placeInBank(juce::Rectangle<int> bounds,const Layout& rows){
        const int nextKeys=static_cast<int>(std::round(rows.top(Row::keys)));
        const int nextLevel=static_cast<int>(std::round(rows.top(Row::fader)));
        const int nextFooter=static_cast<int>(std::round(rows.top(Row::footer)));
        const bool changed=!inBank||keysY!=nextKeys||levelY!=nextLevel||footerY!=nextFooter;
        inBank=true;keysY=nextKeys;levelY=nextLevel;footerY=nextFooter;
        const bool resizedByBounds=getWidth()!=bounds.getWidth()||getHeight()!=bounds.getHeight();
        setBounds(bounds);
        if(changed&&!resizedByBounds){resized();repaint();}
    }
    void reset(){setVisualSelected(false);dismissPadPopover();state=juce::var{};acceptedChannel=0;refreshIdentity();faderLease=juce::var{};requests.fill(juce::String{});++presentation;level.cancelGesture();refreshLevel();refreshPads();}
    void ack(const juce::var& v){
        const auto id=v.getProperty("requestId",{}).toString();
        if(id.isEmpty())return;
        for(std::size_t i=0;i<requests.size();++i)if(requests[i]==id){
            requests[i].clear();
            if(v.getProperty("ok",false)!=juce::var(true)){
                if(i/10==std::size_t(page))caps[i%10].rejectPress();
                const auto why=v.getProperty("error","").toString();
                const auto message=why.isNotEmpty()?why:juce::String("SoundPad tidak bisa diputar. Periksa rute atau file audio.");
                setDescription(message);
                if(playbackUnavailable)playbackUnavailable(message);
            }
            return;
        }
    }
    void resized()override{
        if(inBank){
            const auto w=getWidth();
            // A single centered square-key module, not vertically stretched
            // across the available body. Keep equal breathing room from the
            // header and pager while preserving the shared channel key/fader rows.
            constexpr int bodyTop=25,margin=10,gap=6;
            const int pagerTop=keysY-24;
            const int bodyHeight=std::max(0,pagerTop-bodyTop);
            const int side=std::max(0,std::min((w-2*margin-gap)/2,
                                               (bodyHeight-2*margin-4*gap)/5));
            const int gridLeft=(w-(2*side+gap))/2;
            const int gridTop=bodyTop+(bodyHeight-(5*side+4*gap))/2;
            for(int i=0;i<10;++i){
                const int col=i%2,row=i/2;
                caps[std::size_t(i)].setBounds(gridLeft+col*(side+gap),gridTop+row*(side+gap),side,side);
            }
            layoutPager(pagerTop);
            auto r=juce::Rectangle<int>(0,keysY,w,levelY-keysY).reduced(5,5);
            const auto part=(r.getWidth()-8)/3;
            mute.setBounds(r.removeFromLeft(part));r.removeFromLeft(4);
            solo.setBounds(r.removeFromLeft(part));r.removeFromLeft(4);pfl.setBounds(r);
            level.setBounds(0,levelY,w-1,footerY-levelY);
            return;
        }
        for(int i=0;i<10;++i)caps[std::size_t(i)].setBounds(i%2?87:5,28+80*(i/2),78,76);
        layoutPager(422);
        mute.setBounds(5,450,50,29);solo.setBounds(59,450,50,29);pfl.setBounds(113,450,50,29);
        level.setBounds(0,levelTop,width-1,levelHeight);
    }
    void paint(juce::Graphics& g)override{
        artwork.drawConsoleChassis(g,getLocalBounds());
        const juce::Rectangle<int> footer(0,footerY,getWidth(),getHeight()-footerY);
        paintChannelIdentityHeader(g,{0,0,getWidth()-1,25},face);
        if(!inBank)artwork.drawFaderMetal(g,footer);
        paintChannelIdentityFooter(g,inBank?footer.withTrimmedRight(1):footer,face,inBank,selected);
        artwork.drawSwitchSocket(g,{0,keysY,getWidth()-1,levelY-keysY});
        g.setColour(juce::Colour(0xfffff3de));
        g.setFont(juce::FontOptions(8.f));
        g.drawText(juce::String(page+1)+" / 2",pageLabelBounds(),juce::Justification::centred);
    }
    void paintOverChildren(juce::Graphics& g)override{
        if(selected){g.setColour(face.accent.withAlpha(.9f));g.drawRect(getLocalBounds(),1);}
    }
private:
    struct SelectionMouse final:juce::MouseListener{
        std::function<void()> pick;
        void mouseDown(const juce::MouseEvent& e)override{
            if((e.mods.isLeftButtonDown()||e.mods.isPopupMenu())&&pick)pick();
        }
    } selectionMouse;
    bool selected=false;
    void requestSelection(){if(onSelect)onSelect();else setVisualSelected(true);}
    void layoutPager(int top){
        close.setVisible(!inBank);
        const int extra=std::max(0,getWidth()-(inBank?84:108));
        const int gap=extra/(inBank?4:5);
        const int x=4,y=top+4;
        prev.setBounds(x,y,15,15);
        const int textX=prev.getRight()+gap;
        pageText={textX,y,20,15};
        next.setBounds(pageText.getRight()+gap,y,15,15);
        stop.setBounds(next.getRight()+gap,y,15,15);
        move.setBounds(stop.getRight()+gap,y,15,15);
        close.setBounds(inBank?juce::Rectangle<int>{}:juce::Rectangle<int>{getWidth()-24,top,24,24});
    }
    juce::Rectangle<int> pageLabelBounds()const{return pageText;}
    juce::Rectangle<int> pageText;
    bool inBank=false;
    int keysY=445,levelY=levelTop,footerY=height-footerHeight;
    const HardwareArtwork& artwork;
    struct SiliconeGlyphAtlas final:SoundPadGlyphAtlas {
        SiliconeGlyphAtlas():SoundPadGlyphAtlas(juce::Colour(0xff253033)){}
    };
    juce::SharedResourcePointer<SiliconeGlyphAtlas> glyphs;
    std::array<Cap,10> caps;
    NativeFaderPanel level;
    HardwareKey mute,solo,pfl;
    Tool prev{"Previous SoundPad page","M15 4l-8 8 8 8"},next{"Next SoundPad page","M9 4l8 8-8 8"};
    Tool stop{"Stop all SoundPad samples","M6 6h12v12H6z"},move{"Detach SoundPad","M7 17 17 7 M7 7h10v10"};
    armix::ui::FloatingCloseButton close{"Close SoundPad"};
    juce::var state,faderLease;
    std::array<juce::String,20> requests;
    std::uint64_t acceptedChannel=0;
    ChannelIdentityFace face=channelIdentityFace("Sound FX",{},"INPUT",{});
    bool refreshIdentity(){
        const auto canonical=acceptedChannel&&readIdentity?readIdentity(acceptedChannel):std::optional<ChannelIdentityFace>{};
        auto next=canonical.value_or(channelIdentityFace("Sound FX",{},"INPUT",{}));
        if(next==face)return false;
        face=std::move(next);
        repaint(0,0,getWidth(),25);repaint(0,footerY,getWidth(),getHeight()-footerY);
        return true;
    }
    int page=0;std::uint64_t presentation=0;juce::uint32 lastFader=0;
    juce::Component::SafePointer<juce::CallOutBox> padPopover;
    void dismissPadPopover(){if(padPopover)padPopover->dismiss();padPopover=nullptr;}
    static bool sameContext(const juce::var& a,const juce::var& b){
        for(const auto* k:{"channel","deviceEpoch","graphRevision"})if(a.getProperty(k,{})!=b.getProperty(k,{}))return false;
        return true;
    }
    void emit(const juce::var& q){if(dispatch&&q.isObject())dispatch(q);}
    juce::var row(int i)const{
        const auto rows=state.getProperty("pads",{});
        if(!rows.isArray()||i<0||i>=rows.size())return {};
        const auto p=rows[i];return p.getProperty("id",{})==juce::var(i)?p:juce::var{};
    }
    void padAction(const char* action,int id,const juce::var& value={}){
        auto q=auxiliaryCommand(action);q.getDynamicObject()->setProperty("pad",id);
        q.getDynamicObject()->setProperty("value",value);emit(q);
    }
    void trigger(int id){
        const auto p=row(id);if(!p.isObject())return;
        if(bool(p.getProperty("loading",false))){
            if(playbackUnavailable)playbackUnavailable("Efek masih disiapkan.");
            return;
        }
        const auto loadError=p.getProperty("loadError","").toString();
        if(!bool(p.getProperty("ready",false))&&loadError.isNotEmpty()){
            if(bool(p.getProperty("needsFile",false))){
                if(playbackUnavailable)playbackUnavailable("File efek hilang atau tidak valid. Pilih file pengganti.");
                padAction("soundPadLoad",id);
            }else if(playbackUnavailable)playbackUnavailable(loadError);
            return;
        }
        if(p.getProperty("loaded",{})==juce::var(false)){padAction("soundPadLoad",id);return;}
        auto request=soundPadTriggerRequest(state,id);
        if(request.isObject()){
            requests[std::size_t(id)]=request.getProperty("requestId",{}).toString();
            emit(request);
        }else if(playbackUnavailable)playbackUnavailable("Efek belum siap. Pastikan output mixer aktif.");
    }
    juce::Component::SafePointer<NativeSoundPadEditPopover> padEditor;
    void refreshPadRecordState(){
        if(padEditor){
            padEditor->updateRecording(int(state.getProperty("recordPad",-1)),
                bool(state.getProperty("recordFinalizing",false)));
            padEditor->refreshPlayback(row(padEditor->pad()));
        }
    }
    void openPadEditor(int id,juce::Point<int> at){
        requestSelection();
        const auto p=row(id);if(!p.isObject())return;
        dismissPadPopover();
        const auto epoch=state.getProperty("epoch",{}),gen=p.getProperty("generation",{});
        const auto view=++presentation;
        const auto stillCurrent=[safe=juce::Component::SafePointer<NativeSoundPadStrip>(this),id,epoch,gen,view](){
            if(!safe||view!=safe->presentation||!safe->isShowing()||safe->pageIndex()!=id/10||
               epoch!=safe->state.getProperty("epoch",{}))return juce::var{};
            const auto now=safe->row(id);
            return now.isObject()&&now.getProperty("generation",{})==gen?now:juce::var{};
        };
        const auto safe=juce::Component::SafePointer<NativeSoundPadStrip>(this);
        std::function<void()> more;
        if(editShortcut)more=[safe,stillCurrent,id,at]{if(stillCurrent().isObject())safe->showMoreMenu(id,at);};
        auto editor=std::make_unique<NativeSoundPadEditPopover>(p,id,
            [safe,stillCurrent,id](const char* action,const juce::var& value){
                if(stillCurrent().isObject())safe->padAction(action,id,value);
            },std::move(more));
        padEditor=editor.get();
        refreshPadRecordState();
        // Full cap screen rectangle, not the raw cursor: the notch points
        // at the selected pad and JUCE can flip sides at a screen edge.
        openPadPopover(std::move(editor),caps[std::size_t(id%10)].getScreenBounds());
    }
    void showMoreMenu(int id,juce::Point<int> at){
        const auto p=row(id);if(!p.isObject())return;
        const auto gen=p.getProperty("generation",{}),epoch=state.getProperty("epoch",{});
        const auto view=presentation;
        auto menu=makeSoundPadContextMenu();
        if(editShortcut)menu.addItem(1,juce::String::fromUTF8("Assign hotkey…"));
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&caps[std::size_t(id%10)])
            .withTargetScreenArea({at.x,at.y,1,1}),
            [safe=juce::Component::SafePointer<NativeSoundPadStrip>(this),id,view,gen,epoch](int answer){
                if(!answer||!safe||view!=safe->presentation||safe->pageIndex()!=id/10||
                   !safe->isShowing()||epoch!=safe->state.getProperty("epoch",{}))return;
                const auto now=safe->row(id);
                if(!now.isObject()||now.getProperty("generation",{})!=gen)return;
                if(answer==1&&safe->editShortcut){
                    const auto name=now.getProperty("label","").toString();
                    const auto label="Pad "+juce::String(id+1)+(name.isNotEmpty()?" | "+name:juce::String{});
                    if(auto panel=safe->editShortcut(id,label))safe->openPadPopover(std::move(panel),safe->caps[std::size_t(id%10)].getScreenBounds());
                }
            });
    }
    void openPadPopover(std::unique_ptr<juce::Component> panel,juce::Rectangle<int> padScreen){
        auto& box=juce::CallOutBox::launchAsynchronously(std::move(panel),padScreen,nullptr);
        static SoundPadCalloutLook look;
        box.setLookAndFeel(&look);
        box.setArrowSize(9.f);
        const auto& displays=juce::Desktop::getInstance().getDisplays();
        if(const auto* screen=displays.getDisplayForRect(padScreen))
            box.updatePosition(padScreen,screen->userBounds.getLargestIntegerWithin());
        padPopover=&box;
    }
    juce::var levelCommand(const char* action,const juce::var& f)const{
        auto q=auxiliaryCommand(action);auto* o=q.getDynamicObject();
        for(const auto* k:{"channel","deviceEpoch","graphRevision"})o->setProperty(k,f.getProperty(k,{}));
        return q;
    }
    void switchKey(const char* kind){
        const auto f=state.getProperty("fader",{});
        if(!decimalId(f.getProperty("channel",{}))||!decimalId(f.getProperty("deviceEpoch",{}))||
           !decimalId(f.getProperty("graphRevision",{})))return;
        auto q=levelCommand("soundPadSwitch",f);q.getDynamicObject()->setProperty("kind",kind);
        q.getDynamicObject()->setProperty("enabled",!bool(f.getProperty(juce::String(kind)=="pfl"?"pflRequested":kind,false)));emit(q);
    }
    void sendFader(FaderIntent i){
        const auto f=state.getProperty("fader",{});
        if(decimalId(f.getProperty("channel",{})).value_or(0)!=i.channel||!i.channel)return;
        if(!faderLease.isObject())faderLease=f;
        if(!sameContext(faderLease,f)){faderLease=juce::var{};return;}
        const auto now=juce::Time::getMillisecondCounter();
        if(!i.final&&now-lastFader<32)return;
        lastFader=now;auto q=levelCommand("soundPadFader",faderLease);
        if(i.final)faderLease=juce::var{};
        q.getDynamicObject()->setProperty("db",double(i.db));emit(q);
    }
    void refreshLevel(){
        const auto f=state.getProperty("fader",{});
        FaderProjection nextFader;nextFader.channel=decimalId(f.getProperty("channel",{})).value_or(0);
        acceptedChannel=nextFader.channel;refreshIdentity();nextFader.accent=face.accent;
        nextFader.stereo=true;nextFader.meterEpoch=decimalId(f.getProperty("deviceEpoch",{})).value_or(0);
        nextFader.meterWorkspace=decimalId(f.getProperty("graphRevision",{})).value_or(0);
        nextFader.db=float(finiteNumber(f.getProperty("db",{})).value_or(-60.));
        nextFader.available=nextFader.channel>0&&nextFader.meterEpoch>0&&nextFader.meterWorkspace>0;
        if(f.getProperty("meterValid",false)==juce::var(true)){
            nextFader.meterLeft=amplitudeDb(f.getProperty("peakL",{}));
            nextFader.meterRight=amplitudeDb(f.getProperty("peakR",{}));
            nextFader.clip=double(f.getProperty("peakL",0.))>=1.||double(f.getProperty("peakR",0.))>=1.;
        }
        level.setAccepted(nextFader);
        mute.setIntentAvailable(nextFader.available);solo.setIntentAvailable(nextFader.available);
        pfl.setIntentAvailable(nextFader.available&&bool(f.getProperty("pflAvailable",false)));
        mute.setAcceptedFace(bool(f.getProperty("mute",false))?KeyFace::on:KeyFace::off);
        solo.setAcceptedFace(bool(f.getProperty("solo",false))?KeyFace::on:KeyFace::off);
        pfl.setAcceptedFace(bool(f.getProperty("pflApplied",false))?KeyFace::on:KeyFace::off);
    }
    void refreshPads(){
        for(int i=0;i<10;++i){
            const auto id=page*10+i;const auto p=row(id);auto& cap=caps[std::size_t(i)];
            const auto raw=effectiveSoundPadColour(p,id);
            const auto hue=juce::Colour::fromString("ff"+raw.substring(1));
            const auto* icon=glyphs->find(p.getProperty("icon","wave").toString());
            cap.update(p.getProperty("label","Pad "+juce::String(id+1)).toString(),hue,icon?icon:glyphs->find("wave"),
                bool(p.getProperty("loop",false))?glyphs->find("__loop"):nullptr,
                bool(p.getProperty("loaded",false)),bool(p.getProperty("ready",false)),
                bool(p.getProperty("active",false)),bool(p.getProperty("loading",false)),
                decimalId(p.getProperty("lastTrigger",{}),true).value_or(0));
            cap.setEnabled(p.isObject());
        }
        prev.setEnabled(page>0);next.setEnabled(page<1);
    }
};
// Own its layout but not a second sample bank. The same strip is visible in
// one presentation at a time and scales inside a modeless desktop peer.
class NativeSoundPadFloatingPanel final:public juce::Component {
public:
    explicit NativeSoundPadFloatingPanel(const HardwareArtwork& art):strip(art){addAndMakeVisible(strip);strip.setDetached(true);}
    NativeSoundPadStrip strip;
    void reset(){strip.reset();}
    void resized()override{
        const float scale=std::min(float(getWidth())/NativeSoundPadStrip::width,float(getHeight())/NativeSoundPadStrip::height);
        if(scale<=0.f)return;
        strip.placeScaled(scale,{int((getWidth()-NativeSoundPadStrip::width*scale)*.5f),0});
    }
};

}
