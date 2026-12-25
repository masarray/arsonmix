// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <deque>
#include "NativeSoundPadStrip.h"
#include "MixerRibbonGeometry.h"
#include "NativeRoutingNavigator.h"
#include "../../engine/core/WetReturnCatalog.h"
#include "CanonicalMixerProjection.h"
#if defined(ARMIX_ARSONLINK_LAN_DEV)
#include "../remote/NativeRemoteLinkedOwnership.h"
#endif
#include "NativePhysicalPatch.h"
#include "NativeLogicalIoIntent.h"
#include "NativeFxCatalogPicker.h"
#include "NativeProjectIntent.h"
#include "NativeGroupConfirmation.h"
#include "NativeFxStereoMeter.h"
#include "NativeFxManager.h"
#include "NativeFxShortcutPanel.h"
#include "NativeAuxiliaryWindow.h"
#include "NativeFaderPanel.h"
#include "NativeWireLayer.h"
#include "NativeWireBusChoice.h"
#include "NativePanelLook.h"
#include "ScalarGestureQueue.h"
#include "MixerBankNavigation.h"
#include <memory>
#include <utility>
#include <unordered_map>
#include <unordered_set>

namespace armix::native_mixer {
enum class WireGesturePhase {begin,move,end,cancel};
enum class FxDragPhase {begin,move,end,cancel};
constexpr int fxFinalInsertSlot(int boundary,int source,bool sameRack) noexcept {
    return boundary-(sameRack&&boundary>source?1:0);
}
static_assert(fxFinalInsertSlot(2,0,true)==1&&fxFinalInsertSlot(0,2,true)==0&&
              fxFinalInsertSlot(3,1,false)==3&&fxFinalInsertSlot(2,1,true)==1);
// Exact Figma 24px control glyphs and canonical WebView 22px optical cap.
struct RackOpticalArtwork final {
    using D=std::unique_ptr<juce::Drawable>;
    static D read(const char* bytes,int size) {
        const auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(bytes,size));
        return xml?juce::Drawable::createFromSVG(*xml):nullptr;
    }
    D lit=read(NativeMixerArtworkBinary::rack_power_on_svg,NativeMixerArtworkBinary::rack_power_on_svgSize);
    D idle=read(NativeMixerArtworkBinary::rack_power_off_svg,NativeMixerArtworkBinary::rack_power_off_svgSize);
    D deleteGlyph=read(NativeMixerArtworkBinary::rack_remove_svg,NativeMixerArtworkBinary::rack_remove_svgSize);
    D litCap=read(NativeMixerArtworkBinary::rack_face_on_svg,NativeMixerArtworkBinary::rack_face_on_svgSize);
    D idleCap=read(NativeMixerArtworkBinary::rack_face_off_svg,NativeMixerArtworkBinary::rack_face_off_svgSize);
    D deleteCap=read(NativeMixerArtworkBinary::rack_face_remove_svg,NativeMixerArtworkBinary::rack_face_remove_svgSize);
    D deletePress=read(NativeMixerArtworkBinary::rack_face_remove_press_svg,NativeMixerArtworkBinary::rack_face_remove_press_svgSize);
    static const RackOpticalArtwork& get(){static const RackOpticalArtwork value;return value;}
    static void draw(juce::Graphics& g,const D& item,juce::Rectangle<float> bounds,float alpha,float sourceSide){
        jassert(item);
        // Fit the SVG viewBox, not JUCE's tight path bounds: the five-pixel
        // optical padding around the original glyph is part of the design.
        if(item)item->draw(g,alpha,juce::AffineTransform::scale(bounds.getWidth()/sourceSide)
            .translated(bounds.getX(),bounds.getY()));
    }
};
inline void drawRackPower(juce::Graphics& g,juce::Rectangle<int> hit,FxPowerFace face,bool enabled){
    const auto& art=RackOpticalArtwork::get();
    const bool on=face==FxPowerFace::on;
    const auto bounds=hit.toFloat().withSizeKeepingCentre(24.f,24.f);
    const auto alpha=enabled?1.f:.55f;
    // Global/rack bypass is the original neutral OFF art, not a red fault.
    art.draw(g,on?art.litCap:art.idleCap,bounds.reduced(1.f),alpha,100.f);
    art.draw(g,on?art.lit:art.idle,bounds,alpha,24.f);
}
inline void drawRackRemove(juce::Graphics& g,juce::Rectangle<int> hit,bool enabled,bool pressed){
    const auto& art=RackOpticalArtwork::get();
    const auto bounds=hit.toFloat().withSizeKeepingCentre(24.f,24.f);
    const auto alpha=enabled?1.f:.55f;
    art.draw(g,pressed?art.deletePress:art.deleteCap,bounds.reduced(1.f),alpha,100.f);
    art.draw(g,art.deleteGlyph,bounds,alpha,24.f);
}
// Optical focus is presentation-only; the power glyph always follows accepted readback.
inline void drawMixerControlFocus(juce::Graphics& g,juce::Rectangle<float> face){
    if(face.isEmpty())return;
    const auto c=face.getCentre();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0x4267d8ed),c.x,c.y,
        juce::Colour(0x0067d8ed),face.getRight(),c.y,true));
    g.fillRoundedRectangle(face,3.f);
}
class RackPowerKey final:public juce::Button {
public:
    RackPowerKey():juce::Button("FX rack power"){setWantsKeyboardFocus(true);setToggleable(true);}
    void setFace(FxPowerFace next){if(next!=face){face=next;repaint();}}
    void mouseDown(const juce::MouseEvent& e) override {if(!e.mods.isPopupMenu())juce::Button::mouseDown(e);}
    void mouseDrag(const juce::MouseEvent& e) override {if(!e.mods.isPopupMenu())juce::Button::mouseDrag(e);}
private:
    FxPowerFace face=FxPowerFace::unknown;
    void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
        const auto cap=getLocalBounds().toFloat().withSizeKeepingCentre(22.f,22.f);
        if(isEnabled()&&(hover||pressed||hasKeyboardFocus(false)))drawMixerControlFocus(g,cap.expanded(2.f));
        drawRackPower(g,getLocalBounds(),face,isEnabled());
        if(isEnabled()&&(hover||pressed)){
            g.setColour(juce::Colour(pressed?0x24000000:0x13ffffff));
            g.fillEllipse(cap);
        }
    }
};
// The existing count label becomes a real focusable menu target without
// changing the approved row material or allocating a component per insert.
class RackAccessKey final:public juce::Button {
public:
    RackAccessKey():juce::Button("FX Rack access"){setWantsKeyboardFocus(true);}
    void mouseDown(const juce::MouseEvent& e) override {if(!e.mods.isPopupMenu())juce::Button::mouseDown(e);}
    void mouseDrag(const juce::MouseEvent& e) override {if(!e.mods.isPopupMenu())juce::Button::mouseDrag(e);}
private:
    void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
        if(!isEnabled())return;
        if(hover||pressed){g.setColour(juce::Colour(pressed?0x30000000:0x16ffffff));g.fillRect(getLocalBounds());}
        if(hasKeyboardFocus(false))drawMixerControlFocus(g,getLocalBounds().toFloat().reduced(1.f));
    }
};
// A fixed header action stays reachable even when insert rows overflow.
class RackAddKey final:public juce::Button {
public:
    RackAddKey():juce::Button("Add FX"){setWantsKeyboardFocus(true);setTitle("Add FX");}
    void setFull(bool next){
        if(full==next)return;
        full=next;
        setTitle(full?"FX Rack full: choose an FX to remove":"Add FX");
        repaint();
    }
private:
    bool full=false;
    void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
        const auto face=getLocalBounds().toFloat().withSizeKeepingCentre(20.f,20.f);
        if(isEnabled()&&(hover||pressed||hasKeyboardFocus(false)))drawMixerControlFocus(g,face);
        g.setColour(juce::Colour(!isEnabled()?0xff6f8087:full?0xffefc07a:0xffdce9ec));
        const auto c=face.getCentre();
        g.drawLine(c.x-4.f,c.y,c.x+4.f,c.y,1.5f);
        g.drawLine(c.x,c.y-4.f,c.x,c.y+4.f,1.5f);
    }
};
class StripFormatKey final:public juce::TextButton {
public:
    explicit StripFormatKey(const HardwareArtwork& art):juce::TextButton("M"),artwork(art){}
private:
    const HardwareArtwork& artwork;
    void paintButton(juce::Graphics& g,bool hovered,bool down)override{
        const auto r=getLocalBounds();
        artwork.drawInputFormat(g,r,getToggleState());
        if(hovered&&isEnabled()&&!down){
            g.setColour(juce::Colour(0x12f0fbff));g.fillRect(r.withSizeKeepingCentre(23,13));
        }
        if(hasKeyboardFocus(false))drawMixerControlFocus(g,r.toFloat().reduced(1.f));
        static const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(9.f,true);
        g.setFont(font);g.setColour(juce::Colour(getToggleState()?0xfff9fdff:0xff23323a));
        g.drawText(getButtonText(),r,juce::Justification::centred);
    }
};
class StripPhaseKey final:public juce::Button{
public:
    explicit StripPhaseKey(const HardwareArtwork& art):juce::Button("Invert input polarity"),artwork(art){
        setComponentID("strip-input-polarity");setTitle("Invert input polarity");
        setTooltip("Invert the input channel before its FX (Ø)");
        setWantsKeyboardFocus(true);setToggleable(true);setClickingTogglesState(false);
        setEnabled(false);
    }
private:
    const HardwareArtwork& artwork;
    void paintButton(juce::Graphics& g,bool hovered,bool down)override{
        artwork.drawPhase(g,getLocalBounds(),isEnabled(),getToggleState(),hovered,down,hasKeyboardFocus(false));
    }
};
class StripRouteKey final:public juce::Button{
public:
    explicit StripRouteKey(const juce::String& name):juce::Button(name){setWantsKeyboardFocus(true);}
    void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
        if(hover||pressed){g.setColour(juce::Colour(pressed?0x26000000:0x18dffbff));g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.f),2.f);}
        if(hasKeyboardFocus(false))drawMixerControlFocus(g,getLocalBounds().toFloat().reduced(1.f));
    }
};
// Read-only numeric display, not a hardware key. The cached displayed tenth
// prevents repaint/string churn on identical native snapshots.
class MainIntegratedLufsDisplay final:public juce::Component,public juce::TooltipClient {
public:
    MainIntegratedLufsDisplay(){
        setComponentID("strip-main-integrated-lufs");
        setTitle("MAIN integrated LUFS");
        setDescription(loudnessLabel());
    }
    void setReading(std::optional<double> value,std::optional<double> truePeak){
        const auto decimal=[](std::optional<double> x){
            return x?std::optional<int>(juce::roundToInt(*x*10.0)):std::nullopt;
        };
        const auto next=decimal(value),peak=decimal(truePeak);
        if(next==tenths&&peak==peakTenths)return;
        const bool captionChanged=next!=tenths;
        tenths=next;peakTenths=peak;
        if(captionChanged){
            digits=formatted(tenths);
            setDescription(loudnessLabel());
            repaint();
        }
        if(callout.isVisible())callout.setText(getTooltip(),juce::dontSendNotification);
    }
    void mouseEnter(const juce::MouseEvent&)override{
        auto* host=getTopLevelComponent();
        if(!host||host==this)return;
        auto limit=host->getLocalBounds();
        if(const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForPoint(getScreenBounds().getCentre().toFloat()))
            limit=limit.getIntersection(host->getLocalArea(nullptr,display->userBounds.getLargestIntegerWithin()));
        limit=limit.reduced(2);
        const auto anchor=host->getLocalArea(this,getLocalBounds());
        if(!anchor.intersects(limit))return;
        constexpr int height=49;
        // The face has transparent padding; place its pointer next to the LCD.
        constexpr int edgeInset=3;
        const int width=std::min(248,limit.getWidth());
        if(width<168||limit.getHeight()<height)return;
        const int middle=anchor.getCentreX();
        const int x=juce::jlimit(limit.getX(),limit.getRight()-width,middle-width/2);
        const int above=anchor.getY()-height+edgeInset,below=anchor.getBottom()-edgeInset;
        const bool downward=above>=limit.getY();
        const int y=downward?above:below;
        if(y<limit.getY()||y+height>limit.getBottom())return;
        if(callout.getParentComponent()!=host)host->addChildComponent(callout);
        callout.setBounds(x,y,width,height);
        callout.setPointer(middle-x,downward);
        callout.setText(getTooltip(),juce::dontSendNotification);
        callout.setVisible(true);callout.toFront(false);
    }
    void mouseExit(const juce::MouseEvent&)override{callout.setVisible(false);}
    void visibilityChanged()override{if(!isShowing())callout.setVisible(false);}
    juce::String getTooltip()override{
        return "Loudness: "+loudnessLabel()+juce::String::fromUTF8(" \xc2\xb7 ")+formatted(peakTenths)+" dB TP";
    }
    juce::Rectangle<int> lcdBounds()const noexcept{
        const auto row=getLocalBounds();
        const int labelWidth=row.getWidth()>=100?44:row.getWidth()>=84?38:32;
        const int width=std::max(0,row.getWidth()-labelWidth);
        const int height=std::min(row.getWidth()>=84?23:20,row.getHeight());
        return {row.getRight()-width,row.getCentreY()-height/2,width,height};
    }
    void paint(juce::Graphics& g) override{
        const auto lcd=lcdBounds();
        const auto bezel=lcd.toFloat().reduced(.5f);
        g.setColour(juce::Colour(0xff424b4e));g.fillRoundedRectangle(bezel,4.f);
        g.setColour(juce::Colour(0xff0b1113));g.fillRoundedRectangle(bezel.reduced(1.f),3.f);
        const bool roomy=getWidth()>=84;
        static const auto heading=armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true);
        static const auto compactHeading=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true);
        static const auto number=armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true);
        static const auto compactNumber=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true);
        g.setFont(roomy?heading:compactHeading);g.setColour(juce::Colour(0xffe7edef));
        g.drawFittedText("LUFS :",getLocalBounds().withRight(lcd.getX()-3),
                         juce::Justification::centredLeft,1,.82f);
        g.setColour(juce::Colour(tenths?0xffa9e5e0:0xff85989a));g.setFont(roomy?number:compactNumber);
        g.drawFittedText(digits,lcd.reduced(3,1),juce::Justification::centred,1,.78f);
    }
private:
    class LoudnessCallout final:public juce::Label{
    public:
        LoudnessCallout(){
            setComponentID("strip-main-loudness-callout");
            setInterceptsMouseClicks(false,false);setWantsKeyboardFocus(false);setAccessible(false);
            setAlwaysOnTop(true);
        }
        void setPointer(int x,bool pointsDown){
            if(x==pointerX&&pointsDown==down)return;
            pointerX=x;down=pointsDown;rebuildFace();
        }
        void resized()override{juce::Label::resized();rebuildFace();}
        void paint(juce::Graphics& g)override{
            // A few alpha layers approximate the reference shadow without any
            // per-value blur or allocation; the face path changes only on layout.
            for(int i=3;i>0;--i){
                g.setColour(juce::Colour::fromRGBA(0,0,0,juce::uint8(7+(4-i)*4)));
                g.fillRoundedRectangle(body.expanded(float(i)).translated(0.f,2.f),9.f+float(i));
            }
            g.setColour(juce::Colour(0xff1d2523));g.fillPath(face);
            g.setColour(juce::Colour(0xffeb8576));
            g.fillEllipse(body.getX()+10.f,body.getCentreY()-2.25f,4.5f,4.5f);
            static const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f);
            g.setColour(juce::Colour(0xffedf2ee));g.setFont(font);
            g.drawFittedText(getText(),body.getLargestIntegerWithin().withTrimmedLeft(23).withTrimmedRight(8),
                             juce::Justification::centredLeft,1,.65f);
        }
    private:
        void rebuildFace(){
            body={5.f,down?5.f:11.f,float(std::max(0,getWidth()-10)),33.f};
            const auto tip=float(juce::jlimit(17,std::max(17,getWidth()-17),pointerX));
            const float base=down?body.getBottom()-1.f:body.getY()+1.f;
            const float point=down?body.getBottom()+6.f:body.getY()-6.f;
            face.clear();face.addRoundedRectangle(body,8.5f);
            // Keep both closed parts clockwise so their tiny overlap fills seamlessly.
            if(down)face.addTriangle(tip-5.f,base,tip+5.f,base,tip,point);
            else face.addTriangle(tip,point,tip+5.f,base,tip-5.f,base);
        }
        juce::Path face;
        juce::Rectangle<float> body;
        int pointerX=0;
        bool down=true;
    } callout;
    static juce::String formatted(std::optional<int> tenths){
        if(!tenths)return juce::String::fromUTF8("\xe2\x80\x94");
        auto value=juce::String(*tenths/10.0,1);
        if(*tenths<0)value=juce::String::fromUTF8("\xe2\x88\x92")+value.substring(1);
        return value;
    }
    juce::String loudnessLabel()const{return digits+" LUFS";}
    std::optional<int> tenths,peakTenths;
    juce::String digits=formatted({});
};

inline bool isDeletableChannelRole(const juce::String& role){
    return role=="INPUT"||role=="GROUP"||role=="FX_RETURN";
}

class NativeMixerStrip final:public juce::Component,private juce::ScrollBar::Listener {
public:
    void materialChanged(){fader.materialChanged();repaint();}
    using Submit=std::function<void(std::uint64_t,const juce::String&,juce::var,std::uint64_t,bool)>;
    static constexpr int fxRowHeight=30,fxRowGap=2,fxPitch=fxRowHeight+fxRowGap;
    static constexpr int routeCaptionWidth=27;
    NativeMixerStrip(const HardwareArtwork& a,Submit fn,std::function<void(std::uint64_t)> select,NativePanelLook& scrollLook):
        art(a),submit(std::move(fn)),selectChannel(std::move(select)),fader(a),
        mute(a,KeyKind::mute,"Mute"),solo(a,KeyKind::solo,"Solo"),pfl(a,KeyKind::pfl,"PFL"),formatKey(a),phaseKey(a){
        for(auto* c:std::array<juce::Component*,9>{&fader,&mute,&solo,&pfl,&rackPower,&rackAccess,&rackAdd,&formatKey,&phaseKey})addAndMakeVisible(*c);
        addChildComponent(mainLufs);
        for(auto* button:{&sofSend,&sofTap}){
            button->setLookAndFeel(&scrollLook);
            button->getProperties().set("armixDesktopV6",true);
            panelRibbonGlass(*button);
            addChildComponent(*button);
        }
        sofSend.setToggleable(true);sofSend.setClickingTogglesState(false);
        sofSend.setComponentID("mixer.sof.send");
        sofTap.setComponentID("mixer.sof.tap");
        sofSend.onClick=[this]{
            if(sofEdge)submit(channel.id,"SET_SEND_ENABLED",!sofEnabled,sofEdge,true);
            else if(onSofAdd)onSofAdd(channel.id,sofDestination);
        };
        sofTap.onClick=[this]{
            if(sofEdge)submit(channel.id,"WIRE_TAP",sofPre?"POST_FADER":"PRE_FADER",sofEdge,true);
        };
        const auto bindRoute=[this](StripRouteKey& key,const char* id,auto callback){
            key.setComponentID(id);addChildComponent(key);
            key.onClick=[this,callback]{
                const auto id=channel.id;
                auto fn=this->*callback;
                selectChannel(id);if(fn)fn(id);
            };
        };
        bindRoute(routeIn,"strip-route-in",&NativeMixerStrip::onInMenu);
        bindRoute(routeOut,"strip-route-out",&NativeMixerStrip::onOutMenu);
        bindRoute(routeExt,"strip-route-ext",&NativeMixerStrip::onExtMenu);
        formatKey.setComponentID("processing-format");formatKey.setName("Processing width M/ST");formatKey.setTitle("Processing width M/ST");
        formatKey.setTooltip("Toggle mono/stereo processing without changing the physical input.");
        formatKey.setToggleable(true);formatKey.setClickingTogglesState(false);
        phaseKey.onClick=[this]{if(channel.polarityInverted)
            submit(channel.id,"SET_INPUT_POLARITY",!*channel.polarityInverted,0,true);};
        formatKey.onClick=[this]{submit(channel.id,"SET_PROCESSING_FORMAT",channel.stereo?"MONO":"STEREO",0,true);};
        setWantsKeyboardFocus(true);
        rackScroll.setName("FX rack scrollbar");rackScroll.setTitle("FX rack scrollbar");
        rackScroll.setDescription("Scroll FX inserts in this channel");
        rackScroll.getProperties().set("armixRackScroll",true);
        rackScroll.setLookAndFeel(&scrollLook);rackScroll.setAutoHide(false);
        rackScroll.setSingleStepSize(1.0);rackScroll.setWantsKeyboardFocus(true);
        rackScroll.addListener(this);addChildComponent(rackScroll);
        fader.onIntent=[this](FaderIntent i){submit(i.channel,i.edge?"SET_WIRE_GAIN":"SET_FADER",double(i.db),i.edge,i.final);};
        fader.onFocus=[this]{if(onVisualSelect)onVisualSelect(channel.id);};
        visualMouse.notify=[this]{if(onVisualSelect)onVisualSelect(channel.id);};
        visualMouse.context=[this](const juce::MouseEvent& e){
            // The strip itself handles painted regions in mouseDown. Child
            // controls forward a single context gesture, including blank/disabled areas.
            if(e.eventComponent==this)return;
            if(e.eventComponent==&rackAccess||e.eventComponent==&rackScroll||rackScroll.isParentOf(e.eventComponent)){
                if(onFxRack)onFxRack(channel.id,e.getScreenPosition());return;
            }
            const char* action="EDIT_IDENTITY";
            if(e.eventComponent==&fader||fader.isParentOf(e.eventComponent))action="SET_FADER";
            else if(e.eventComponent==&mute)action="SET_MUTE";
            else if(e.eventComponent==&solo)action="SET_SOLO";
            else if(e.eventComponent==&pfl)action="SET_PFL";
            else if(e.eventComponent==&rackPower)action="SET_FX_RACK_BYPASS";
            if(action&&onControlMenu)onControlMenu(channel.id,action,e.getScreenPosition());
        };
        addMouseListener(&visualMouse,true);
        mute.onClick=[this]{submit(channel.id,"SET_MUTE",!channel.mute,0,true);};
        solo.onClick=[this]{submit(channel.id,"SET_SOLO",!channel.solo,0,true);};
        pfl.onClick=[this]{submit(channel.id,"SET_PFL",{},0,true);};
        pfl.setIntentAvailable(false);
        rackPower.setTitle("FX rack power");
        rackPower.setToggleable(true);
        // Accepted face is painted by RackPowerKey, not a generic text button.
        rackPower.onClick = [this] {
            if (channel.rackBypassed) submit(channel.id, "FX_RACK_POWER", !*channel.rackBypassed, 0, true);
        };
        rackAccess.onClick=[this]{
            const auto id=channel.id;auto callback=onFxRack;
            selectChannel(id);if(callback)callback(id,rackAccess.getScreenBounds().getCentre());
        };
        rackAdd.onClick=[this]{
            const auto id=channel.id;
            const bool full=channel.effects.size()>=8;
            const auto anchor=rackAdd.getScreenBounds().getCentre();
            auto manage=onFxRack;
            auto add=onFxAdd;
            if((full&&!rackAccess.isEnabled())||(!full&&!fxAddAvailable))return;
            selectChannel(id);
            if(full){if(manage)manage(id,anchor);}
            else if(add)add(id,true);
        };
        setOpaque(true);
    }
    ~NativeMixerStrip()override{
        sofSend.setLookAndFeel(nullptr);sofTap.setLookAndFeel(nullptr);
        removeMouseListener(&visualMouse);rackScroll.removeListener(this);rackScroll.setLookAndFeel(nullptr);
    }
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    std::uint64_t remoteBoundChannel()const noexcept{return channel.id;}
    bool localGestureOwns(std::uint64_t id,const juce::String& operation,std::uint64_t edge)const noexcept{
        if(channel.id!=id)return false;
        if(operation=="SET_FADER"||operation=="SET_WIRE_GAIN")return fader.localGestureOwns(id,edge);
        if(operation=="SET_INPUT_GAIN")return !edge&&drag==Drag::gain;
        return operation=="SET_PAN"&&!edge&&drag==Drag::pan;
    }
#endif
    void bind(const MixerProjection& p,const ChannelView& c,bool busy,bool selected,std::uint64_t sof,const juce::String& extLabel="Unavailable",bool formatBusy=false,const juce::String& mainOutput=juce::String::fromUTF8("Configure audio output\xE2\x80\xA6"),const juce::String& mainMonitor="None",bool faderInFlight=false,bool sofPatchAllowed=false,bool sofControlsReady=false,bool holdMissingPflFace=false){
        const bool sameChannel=channel.id==c.id;
        const auto* out=p.find(c.out);
        juce::String nextOut=c.role=="MAIN"?mainOutput:out?out->name:juce::String("None");
        const bool nextPan=!busy&&p.allows(c,"SET_PAN");
        const bool nextGain=!busy&&p.allows(c,"SET_INPUT_GAIN")&&c.inputGain.has_value();
        const bool nextWireGain=!busy&&p.allows(c,"SET_WIRE_SUM_GAIN")&&c.wireGain.has_value();
        if(channel.id!=c.id||panEnabled!=nextPan||gainEnabled!=nextGain||wireGainEnabled!=nextWireGain)drag=Drag::none;
        const bool chromeChanged=channel.id!=c.id||channel.displayOrdinal!=c.displayOrdinal||channel.name!=c.name||channel.source!=c.source||
            channel.pan!=c.pan||channel.inputGain!=c.inputGain||channel.wireGain!=c.wireGain||channel.role!=c.role||channel.color!=c.color||channel.icon!=c.icon||
            channel.stereo!=c.stereo||outName!=nextOut||extName!=extLabel||monitorName!=mainMonitor||chosen!=selected;
        const bool rackFaceChanged=channel.effects!=c.effects||channel.rackBypassed!=c.rackBypassed;
        // Show only accepted custom wire connections; ordinary direct MAIN
        // assignments stay in I/O and do not light the source OUT jack.
        const auto connected=[](const EdgeView& e){return e.enabled&&(e.primary||e.sendEnabled);};
        const bool nextWireOut=c.role!="MAIN"&&std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){
            return e.from==c.id&&e.to!=p.main&&connected(e);
        });
        const bool nextWireIn=std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){
            return e.to==c.id&&connected(e)&&c.role!="MAIN";
        });
        const bool nextWireLevel=nextWireGain&&std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){
            return e.to==c.id&&e.enabled&&c.role!="MAIN";
        });
        const bool wireAdmissionChanged=wireLevelEnabled!=nextWireLevel;
        if(wireAdmissionChanged&&drag==Drag::wireLevel)drag=Drag::none;
        wireLevelEnabled=nextWireLevel;
        const bool nextWireOutEditable=c.role!="MAIN"&&p.allows(c,"APPLY_WIRE_TRANSACTION");
        const bool wireFaceChanged=nextWireOut!=wireOutConnected||nextWireIn!=wireInConnected||
            nextWireOutEditable!=wireOutEditable;
        wireOutEditable=nextWireOutEditable;
        wireOutConnected=nextWireOut;wireInConnected=nextWireIn;
        const bool mainChanged=channel.role!=c.role;
        const bool rackChanged=channel.id!=c.id||channel.effects.size()!=c.effects.size();
        if(channel.id!=c.id){fxFirst=0;cancelFxPointer();outHovered=false;}
        // Telemetry is consumed directly by the fader. Do not allocate a
        // second rack/string-array copy for an unchanged meter-only frame.
        if(chromeChanged||rackFaceChanged||channel.mute!=c.mute||channel.solo!=c.solo||channel.polarityInverted!=c.polarityInverted||channel.known!=c.known||channel.db!=c.db)channel=c;
        outName=nextOut;extName=extLabel;monitorName=mainMonitor;chosen=selected;panEnabled=nextPan;gainEnabled=nextGain;wireGainEnabled=nextWireGain;
        const auto acceptedFormat=c.stereo?juce::String("ST"):juce::String("M");
        if(formatKey.getButtonText()!=acceptedFormat)formatKey.setButtonText(acceptedFormat);
        formatKey.setToggleState(c.stereo,juce::dontSendNotification);
        formatKey.setEnabled(!busy&&!formatBusy&&p.allows(c,"SET_PROCESSING_FORMAT"));
        if(chromeChanged){
            routeIn.setTitle(juce::String::fromUTF8("IN · ")+c.name+juce::String::fromUTF8(" · ")+inputLabel());
            routeOut.setTitle(juce::String::fromUTF8("OUT · ")+c.name+juce::String::fromUTF8(" · ")+outName);
            const bool main=c.role=="MAIN";
            routeExt.setComponentID(main?"strip-route-mon":"strip-route-ext");
            routeExt.setButtonText(main?"MON":"EXT");
            routeExt.setTitle(routeExt.getButtonText()+juce::String::fromUTF8(" · ")+c.name+
                              juce::String::fromUTF8(" · ")+(main?monitorName:extName));
        }
        const auto* mix=p.find(sof);
        const auto sendTarget=mix&&c.id!=p.main&&c.id!=sof?sof:0;
        const bool isMixMaster=mix&&c.id==sof;
        const auto* send=p.sendToMix(c.id,sendTarget);
        const auto nextSendMix=sendTarget?mix->name:juce::String{};
        const bool primary=sendTarget&&c.out==sendTarget;
        const auto nextEdge=send?send->id:0;
        const bool nextEnabled=send&&send->sendEnabled,nextPre=send&&send->tap=="PRE_FADER";
        const bool layoutChanged=(sofDestination!=0)!=(sendTarget!=0);
        const bool sofFaceChanged=sofDestination!=sendTarget||sofMaster!=isMixMaster||
            sofEdge!=nextEdge||sofMixName!=nextSendMix||sofPrimary!=primary||sofEnabled!=nextEnabled||sofPre!=nextPre;
        if(sofFaceChanged){
            if(layoutChanged){cancelFxPointer();drag=Drag::none;}
            sofDestination=sendTarget;sofMixName=nextSendMix;sofMaster=isMixMaster;sofEdge=nextEdge;sofPrimary=primary;
            sofEnabled=nextEnabled;sofPre=nextPre;
            sofSend.setButtonText(send?(nextEnabled?"ON":"OFF"):primary?"PRIMARY OUT":sofPatchAllowed?"+ Send":"NO SEND");
            sofSend.setTitle(send?(nextEnabled?"Turn send off":"Turn send on"):
                primary?"Primary output is adjusted in MAIN":"+ Send (starts silent)");
            sofTap.setButtonText(nextPre?"PRE":"POST");
            sofTap.setTitle(nextPre?"PRE fader: switch to POST":"POST fader: switch to PRE");
            fader.setTitle(sendTarget?"Send level to "+sofMixName:juce::String(isMixMaster?"Mix bus master fader":"Channel fader"));
        }
        // The add option can change independently of strip identity or level.
        if(sendTarget&&!send&&!primary){
            const auto label=sofPatchAllowed?"+ Send":"NO SEND";
            if(sofSend.getButtonText()!=label)sofSend.setButtonText(label);
        }
        sofSend.setEnabled(sofControlsReady&&(send?p.allows(c,"SET_SEND_ENABLED"):sofPatchAllowed&&!primary));
        sofSend.setToggleState(nextEnabled,juce::dontSendNotification);
        sofTap.setEnabled(send&&sofControlsReady&&p.allows(c,p.logicalOnly?"SET_SEND_TAP":"APPLY_WIRE_TRANSACTION"));
        if(mainChanged||sofFaceChanged)resized();
        FaderProjection v;v.channel=c.id;v.main=c.role=="MAIN";v.stereo=c.stereo;v.db=c.db;v.readable=c.known;
        v.authorized=p.allows(c,"SET_FADER")&&c.db<=10;v.available=!busy&&v.authorized;
        v.meterLeft=c.peakL;v.meterRight=c.peakR;v.clip=p.admitted&&c.clip;
        v.meterEpoch=p.epoch;v.meterWorkspace=p.workspace;v.roster=p.roster;
        v.logicalOnly=p.logicalOnly;v.inFlight=faderInFlight;
        v.accent=accent();
        if(sendTarget){
            v.accent=juce::Colour(0xfff6be69);v.available=v.authorized=false;v.readable=false;v.edge=0;
            if(send){
                v.edge=send->id;v.db=send->gain>0?float(std::max(-60.,20*std::log10(send->gain))):-60.f;
                v.authorized=p.allows(c,"SET_WIRE_GAIN")&&v.db<=6;v.available=!busy&&v.authorized;v.readable=true;
            }
        }
        fader.setAccepted(v);
        phaseKey.setEnabled(p.allows(c,"SET_INPUT_POLARITY"));
        phaseKey.setToggleState(c.polarityInverted.value_or(false),juce::dontSendNotification);
        pfl.setVisible(!v.main);
        solo.setVisible(!v.main);
        mainLufs.setVisible(v.main);
        if(v.main)mainLufs.setReading(p.mainIntegratedLufs,p.mainTruePeakDbtp);
        mute.setAcceptedFace(c.mute?KeyFace::on:KeyFace::off);solo.setAcceptedFace(c.solo?KeyFace::on:KeyFace::off);
        mute.setIntentAvailable(!busy&&p.allows(c,"SET_MUTE"));solo.setIntentAvailable(!busy&&p.allows(c,"SET_SOLO"));
        pfl.setAcceptedFace(p.pflRequested==c.id?KeyFace::on:KeyFace::off);
        // Do not claim a live cue while its readback is missing. Only keep
        // the neutral resting brightness on the same verified send transition.
        pfl.setIntentAvailable(p.allows(c,"SET_PFL"),holdMissingPflFace&&sameChannel&&c.known);
        pfl.setTitle(p.pflRequested==c.id&&p.pflApplied!=c.id?"PFL selected · waiting for MON audio":"PFL");
        const bool nextAdd=p.allows(c,"LOAD_INSERT")&&c.effects.size()<8;
        const bool nextRemove=p.allows(c,"REMOVE_INSERT")&&!busy;
        const bool access=(p.admitted||p.logicalToken.isNotEmpty())&&c.known&&c.role!="MONITOR"&&(!c.effects.empty()||nextAdd);
        const bool nextSlotPower=!busy&&p.allows(c,"FX_SLOT_POWER");
        const bool availabilityChanged=fxAddAvailable!=nextAdd||fxRemoveAvailable!=nextRemove||
            fxPowerAvailable!=nextSlotPower||rackAccess.isEnabled()!=access||globalBypass!=p.globalFxBypassed;
        fxAddAvailable=nextAdd;fxRemoveAvailable=nextRemove;fxPowerAvailable=nextSlotPower;
        globalBypass=p.globalFxBypassed;rackAccess.setEnabled(access);
        const bool full=c.effects.size()>=8;
        rackAdd.setFull(full);
        rackAdd.setEnabled(nextAdd||(full&&access));
        if(chromeChanged||rackChanged){
            rackAccess.setTitle("FX Rack for "+c.name+juce::String::fromUTF8(" \xC2\xB7 ")+juce::String(c.effects.size())+" of 8 slots");
            if(rackChanged)syncRackScroll();
        }
        rackPower.setEnabled(!busy&&p.allows(c,"FX_RACK_POWER"));
        rackPower.setFace(fxPowerFace(globalBypass,false,c.rackBypassed));
        rackPower.setToggleState(c.rackBypassed == false, juce::dontSendNotification);
        if(chromeChanged||sofFaceChanged)repaint();
        else{
            if(rackFaceChanged||availabilityChanged)repaint(row(Row::effects));
            if(wireFaceChanged||wireAdmissionChanged)repaint(row(Row::wire));
        }
    }
    std::function<void(std::uint64_t)> onOutMenu,onInMenu,onExtMenu,onVisualSelect;
    std::function<void(std::uint64_t,std::uint64_t)> onSofAdd;
    std::function<void(std::uint64_t,juce::Point<int>)> onWireMenu;
    bool isVisuallySelected()const noexcept{return chosen;}
    juce::Rectangle<int> assistantSpotlightBounds(bool fx)const{
        if(fx&&fold.effects&&processingView()==ProcessingView::effects)return row(Row::effects);
        return row(Row::identity);
    }
    void setVisualSelected(bool next){if(chosen!=next){chosen=next;repaint();}}
    void paintOverChildren(juce::Graphics& g)override{
        if(chosen){g.setColour(accent().withAlpha(.9f));g.drawRect(getLocalBounds(),1);}
    }
    std::function<void(std::uint64_t,std::size_t,juce::String,bool,juce::Point<int>)> onFxSlot;
    std::function<void(std::uint64_t,bool fromHeader)> onFxAdd;
    std::function<void(std::uint64_t,juce::Point<int>)> onFxRack;
    std::function<void(std::uint64_t,juce::String,juce::Point<int>)> onControlMenu;
    std::function<bool(std::uint64_t)> onDeleteTrack;
    std::function<void(FxDragPhase,std::uint64_t,std::size_t,const juce::String&,juce::Point<float>)> onFxDrag;
    juce::Rectangle<int> fxSlotBounds(std::size_t slot)const{
        if(!fold.effects||processingView()!=ProcessingView::effects||slot<std::size_t(fxFirst))return {};
        const auto area=fxSlotArea();
        const auto y=int(slot-std::size_t(fxFirst))*fxPitch;
        return y+fxRowHeight<=area.getHeight()?area.withTrimmedTop(y).withHeight(fxRowHeight):juce::Rectangle<int>{};
    }
    // Pointer hit and marker use the same snapped rows as painting, including
    // scrolled racks. Dropping on the rack header appends, as on WebView.
    std::optional<std::pair<int,juce::Rectangle<int>>> fxDropBoundary(juce::Point<int> p)const{
        if(!isVisible()||!fold.effects||processingView()!=ProcessingView::effects||
           !row(Row::effects).contains(p)||rackCapacity()==0)return std::nullopt;
        const auto area=fxSlotArea();
        int pos=int(channel.effects.size());
        int y=area.getY();
        if(p.y>=area.getY()){
            pos=std::min(fxFirst,int(channel.effects.size()));
            for(;pos<int(channel.effects.size());++pos){
                const auto slot=fxSlotBounds(std::size_t(pos));
                if(slot.isEmpty()||p.y<slot.getCentreY())break;
            }
        }
        if(const auto slot=fxSlotBounds(std::size_t(pos));!slot.isEmpty())y=slot.getY();
        else if(pos>0){const auto previous=fxSlotBounds(std::size_t(pos-1));if(!previous.isEmpty())y=previous.getBottom();}
        return std::pair{pos,juce::Rectangle<int>(area.getX(),std::clamp(y-1,area.getY(),area.getBottom()-2),area.getWidth(),2)};
    }
    bool autoScrollFx(juce::Point<int> p){
        const auto area=fxSlotArea();
        if(!rackOverflow()||!area.contains(p))return false;
        const auto next=std::clamp(fxFirst+(p.y<area.getY()+18?-1:p.y>=area.getBottom()-18?1:0),0,rackScrollMax());
        if(next==fxFirst)return false;
        fxFirst=next;syncRackScroll();repaint(row(Row::effects));return true;
    }
    std::function<void(std::uint64_t,WireGesturePhase,juce::Point<float>)> onWireGesture;
    std::uint64_t identity()const noexcept{return channel.id;}
    ChannelIdentityFace identityFace()const{return channelIdentityFace(channel.name,channel.icon,channel.role,channel.color,channel.displayOrdinal);}
    juce::Colour accent()const{return identityFace().accent;}
    void setLayout(Layout l,FoldState s){
        if(layout.heights==l.heights&&fold==s)return;
        layout=l;fold=s;if(!fold.wire)outHovered=false;resized();repaint();
    }
    juce::Rectangle<int> routeMenuBounds(int field)const{return localAreaToGlobal(routeFieldBounds(field));}
    juce::String inputLabel()const{
        if(channel.role=="MAIN")return "SUM BUS";
        if(channel.role=="INPUT")return channel.source.isEmpty()?juce::String("None"):channel.source;
        return "Internal BUS";
    }
    juce::Rectangle<int> row(Row r)const{return {0,int(std::round(layout.top(r))),getWidth(),int(std::round(layout.top(static_cast<Row>(std::size_t(r)+1))))-int(std::round(layout.top(r)))};}
    void resized()override{
        auto r=row(Row::keys).reduced(5,5);
        if(channel.role=="MAIN"){
            // Side-by-side label and LCD; preserve a usable MAIN Mute hitbox.
            const int loudnessWidth=juce::jlimit(76,120,juce::roundToInt(r.getWidth()*.57f));
            auto loudness=r.removeFromRight(std::clamp(r.getWidth()-46,0,loudnessWidth));
            r.removeFromRight(4);
            mute.setBounds(r);
            mainLufs.setBounds(loudness);
            solo.setBounds({});pfl.setBounds({});
        }else{
            mainLufs.setBounds({});
            const auto w=(r.getWidth()-8)/3;
            mute.setBounds(r.removeFromLeft(w));r.removeFromLeft(4);
            solo.setBounds(r.removeFromLeft(w));r.removeFromLeft(4);pfl.setBounds(r);
        }
        routeIn.setVisible(fold.route&&channel.role=="INPUT");
        routeOut.setVisible(fold.route);
        // The third row on MAIN is MON, not an EXT patch. It opens the
        // existing secondary-output controls without changing audio.
        routeExt.setVisible(fold.route);
        routeIn.setBounds(routeFieldBounds(0));routeOut.setBounds(routeFieldBounds(1));routeExt.setBounds(routeFieldBounds(2));
        phaseKey.setVisible(fold.route);
        phaseKey.setBounds(row(Row::route).reduced(4,3).removeFromTop(21).withWidth(20));
        formatKey.setVisible(fold.route&&channel.role=="INPUT");
        formatKey.setBounds(row(Row::route).withTrimmedRight(5).removeFromRight(25).withTrimmedTop(3).withHeight(20));
        fader.setBounds(row(Row::fader).withTrimmedRight(1));
        const auto effects = row(Row::effects);
        rackPower.setVisible(fold.effects && processingView() == ProcessingView::effects && effects.getHeight() >= 30);
        rackPower.setBounds(effects.reduced(7, 4).removeFromTop(24).removeFromRight(24));
        rackAccess.setVisible(fold.effects&&processingView()==ProcessingView::effects&&effects.getHeight()>=30);
        auto actions=effects.reduced(4,3).removeFromTop(27).withTrimmedRight(29);
        rackAccess.setBounds(actions.removeFromRight(30));
        rackAdd.setVisible(rackAccess.isVisible());
        rackAdd.setBounds(actions.removeFromRight(24));
        auto sendPanel=effects.reduced(5,2);
        if(fold.effects)sendPanel.removeFromTop(32);
        sendPanel=sendPanel.removeFromTop(fold.effects?26:19);
        const bool haveSend=sofEdge!=0;
        if(haveSend){
            sofSend.setBounds(sendPanel.removeFromLeft((sendPanel.getWidth()-4)/2));
            sendPanel.removeFromLeft(4);sofTap.setBounds(sendPanel);
        }else sofSend.setBounds(sendPanel);
        sofSend.setVisible(sofDestination!=0);sofTap.setVisible(sofDestination!=0&&haveSend);
        syncRackScroll();
    }
    void paint(juce::Graphics& g)override{
        art.drawConsoleChassis(g,getLocalBounds(),{-getX(),-getY()});g.setFont(juce::FontOptions(11.f));
        // The original WebView has a continuous plate with a small contact
        // seam, not stacked nearly-black slabs around each control row.
        for(auto r:{Row::route,Row::wire,Row::pan,Row::keys}){
            const auto b=row(r).withTrimmedRight(1);
            if(b.isEmpty())continue;
            g.setColour(juce::Colour(0x12ffffff));
            g.drawHorizontalLine(b.getY(),float(b.getX()),float(b.getRight()));
            g.setColour(juce::Colour(0xff101214));
            g.drawHorizontalLine(b.getBottom()-1,float(b.getX()),float(b.getRight()));
        }
        art.drawSwitchSocket(g,row(Row::keys).withTrimmedRight(1),{-getX(),-getY()});
        const auto face=identityFace();
        paintChannelIdentityHeader(g,row(Row::identity).withTrimmedRight(1),face);
        if(sofMaster){
            auto band=row(Row::identity).withTrimmedRight(1);
            g.setColour(juce::Colour(0xfff6be69));g.fillRect(band.removeFromBottom(2));
        }
        g.setFont(juce::FontOptions(11.f));
        auto route=row(Row::route).reduced(4,3);
        if(fold.route){
            route.removeFromTop(21);
            textField(g,route.removeFromTop(26),"IN",inputLabel(),channel.role=="MAIN");
            textField(g,route.removeFromTop(26),"OUT",outName);
            textField(g,route.removeFromTop(26),channel.role=="MAIN"?"MON":"EXT",
                      channel.role=="MAIN"?monitorName:extName);
        }else {if(art.silverSkin())g.setColour(juce::Colour(0xff24343c));g.drawText("I/O",route,juce::Justification::centredLeft);}
        auto fx=row(Row::effects).reduced(4,3);
        auto fxHeader=fx.removeFromTop(fold.effects?27:20);
        art.drawRackPlate(g,fxHeader);
        g.setColour(juce::Colour(0xffdfe3e5));
        static const auto rackHeading=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true);
        static const auto gainHeading=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true);
        g.setFont(processingView()==ProcessingView::gain?gainHeading:rackHeading);
        auto processingTitle=fxHeader.withTrimmedLeft(3);
        if(rackAdd.isVisible())processingTitle.setRight(rackAdd.getX()-2);
        if(processingView()==ProcessingView::gain&&channel.role=="INPUT"){
            const auto badge=processingTitle.removeFromLeft(15).toFloat().withSizeKeepingCentre(10,10);
            g.setColour(juce::Colour(0xff92aeb9));g.drawEllipse(badge,.65f);
            g.setFont(juce::FontOptions(7.f,juce::Font::bold));g.drawText("G",badge,juce::Justification::centred);
            g.setFont(juce::FontOptions(10.f,juce::Font::bold));
        }
        g.setColour(juce::Colour(0xffdfe3e5));
        if(sofDestination){
            g.setColour(juce::Colour(0xfff6be69));
            if(fold.effects)g.drawFittedText("SEND "+juce::String::charToString(0x2192)+" "+sofMixName,processingTitle,juce::Justification::centredLeft,1,.75f);
        }else g.drawFittedText(sofMaster?"BUS MASTER":processingView()==ProcessingView::gain?
            (channel.role=="INPUT"?"INPUT GAIN":"WIRE GAIN"):"FX RACK",
            processingTitle,juce::Justification::centredLeft,1,.8f);
        if(fold.effects&&processingView()==ProcessingView::effects){
            static const auto rackCountFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,false,true);
            g.setFont(rackCountFont);g.setColour(juce::Colour(0xffa9bdc7));
            g.drawText(juce::String(channel.effects.size())+"/8",fxHeader.withTrimmedRight(29).removeFromRight(30),juce::Justification::centredRight);
        }
        g.setFont(juce::FontOptions(11.f));
        if(fold.effects&&fx.getHeight()>0){
            juce::Graphics::ScopedSaveState clipped(g);
            g.reduceClipRegion(fx);
            if(processingView()==ProcessingView::effects){
                art.drawRackWell(g,fx);
                auto slots=fxSlotArea();
                for (std::size_t i=std::size_t(fxFirst);i<channel.effects.size();++i) {
                    if (slots.getHeight() < fxRowHeight) break;
                    const auto& insert=channel.effects[i];
                    auto r = slots.removeFromTop(fxRowHeight);
                    const auto face=fxPowerFace(globalBypass,channel.rackBypassed,insert.bypassed);
                    art.drawRackSlot(g,r,face==FxPowerFace::on);
                    auto label=r;
                    const auto power=label.removeFromLeft(25);
                    const auto remove=label.removeFromRight(25);
                    const bool hover=r==fxHoverRow;
                    if(hover){
                        const auto light=r.toFloat().reduced(1.5f);
                        g.setColour(pressedFx&&pressedFx->slot==i?juce::Colour(0x2012212b):juce::Colour(0x16a4d7de));
                        g.fillRoundedRectangle(light,2.5f);
                    }
                    drawRackPower(g,power,face,fxPowerAvailable&&insert.bypassed.has_value());
                    drawRackRemove(g,remove,fxRemoveAvailable,fxRemoveAvailable&&pressedRemoveFx.isNotEmpty()&&
                        pressedRemoveFx==insert.instance);
                    g.setColour(face==FxPowerFace::on?juce::Colour(0xffe0e8ec):juce::Colour(0xffa2aaae));
                    static const auto insertFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.5f,true);
                    g.setFont(insertFont);
                    g.drawText(insert.name,label.reduced(2,0),juce::Justification::centredLeft,true);
                    slots.removeFromTop(fxRowGap);
                }
                if(channel.effects.size()<8&&slots.getHeight()>=fxRowHeight){
                    auto r=slots.removeFromTop(fxRowHeight);
                    const bool hover=fxAddAvailable&&r==fxHoverRow;
                    art.drawRackAdd(g,r);
                    if(hover){
                        g.setColour(juce::Colour(0x195b9aaf));
                        g.fillRect(r.reduced(2));
                    }
                    g.setColour(juce::Colour(fxAddAvailable?0xff9aaeb6:0xff6f8087));
                    static const auto addFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f);
                    g.setFont(addFont);
                    g.drawText("+ Add FX",r.withTrimmedLeft(27).withTrimmedRight(2),juce::Justification::centredLeft,true);
                }
            }else if(processingView()==ProcessingView::gain){
                art.drawGainWell(g,fx);
                paintGainDial(g);
            }
        }
        paintWireTray(g);
        auto pan=row(Row::pan);auto pb=panBounds();g.setColour(juce::Colour(0xff09161c));g.fillRoundedRectangle(pb.toFloat().withSizeKeepingCentre(float(pb.getWidth()),5),2);
        float value=drag==Drag::pan?draft:channel.pan;const float x=pb.getX()+(value+1)*.5f*pb.getWidth();
        {
            juce::Graphics::ScopedSaveState clipped(g);
            // Keep the original 1:1 pixel scale. Clip only the trailing shadow
            // to the PAN row, never the adjacent MUTE/SOLO/PFL controls.
            g.reduceClipRegion(pan);
            g.setOpacity(1);
            art.drawImage(g,art.panCap(),{x-panCapWidth*.5f,pb.toFloat().getCentreY()-.5f*panCapHeight+panCapOffsetY,panCapWidth,panCapHeight});
        }
        static const auto panLabel=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.5f);
        static const auto panValue=armix::ui::EmbeddedInterLookAndFeel::cssSize(10.5f);
        g.setFont(panLabel);g.setColour(juce::Colour(art.silverSkin()?0xff24343c:0xffc7d4d9));
        g.drawText("PAN",pan.removeFromLeft(29),juce::Justification::centred);
        g.setFont(panValue);g.setColour(juce::Colour(art.silverSkin()?0xff24343c:0xffa6cfda));
        const auto percent=juce::roundToInt(value*100.f);
        g.drawFittedText(percent==0?juce::String("CEN"):(percent<0?"L ":"R ")+juce::String(std::abs(percent)),
            pan.removeFromRight(30).withTrimmedRight(4),juce::Justification::centredRight,1,.8f);
        // Shave only the optical plate, keeping the footer pointer target stable.
        const auto footer=row(Row::footer).withTrimmedRight(1).reduced(0,2);
        paintChannelIdentityFooter(g,footer,face,true,chosen);
        if(groupMember){
            const auto box=row(Row::footer);
            g.setColour(juce::Colour(0x3c78d9ec));g.fillEllipse(float(box.getRight()-16),float(box.getCentreY()-6),12.f,12.f);
            g.setColour(juce::Colour(0xff91e2ef));g.fillEllipse(float(box.getRight()-13),float(box.getCentreY()-3),6.f,6.f);
        }
    }
    juce::Point<float> jack(bool out)const {
        const auto b=row(Row::wire);
        const float x=fold.wire?float(getWidth())*(out?.135f:.46f):float(getWidth()/2+(out?-9:9));
        return {x,float(b.getY()+(fold.wire?18:b.getHeight()/2))};
    }
    bool reservesWirePointer(juce::Point<int> point)const{
        if(!fold.wire||!row(Row::wire).contains(point))return false;
        return wireLevelAt(point)||wireOutAt(point.toFloat());
    }
    std::function<void(std::uint64_t)> onIdentity;
    std::function<void(std::uint64_t,juce::ModifierKeys)> onGroupPick;
    void paintGroupMember(bool value){
        if(groupMember==value)return;
        groupMember=value;repaint(row(Row::footer));
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if(!e.mods.isLeftButtonDown()||!channel.id||e.mouseWasDraggedSinceMouseDown())return;
        const auto point=e.getPosition();
        if(const auto* op=resettableScalarAt(point)){
            drag=Drag::none;armed=false;latched=false;
            submit(channel.id,op,0.0,0,true);
            repaint(row(row(Row::wire).contains(point)?Row::wire:row(Row::pan).contains(point)?Row::pan:Row::effects));
            return;
        }
        if(!e.mods.isCtrlDown()&&!e.mods.isShiftDown()&&!e.mods.isCommandDown()&&onIdentity&&
           (row(Row::identity).contains(point)||row(Row::footer).contains(point)))onIdentity(channel.id);
    }
    void mouseDown(const juce::MouseEvent& e)override{
        if(e.mods.isPopupMenu()&&onVisualSelect)onVisualSelect(channel.id);
        const bool identity=row(Row::identity).contains(e.getPosition())||row(Row::footer).contains(e.getPosition());
        if(e.mods.isLeftButtonDown()&&identity&&onGroupPick){
            const bool extend=e.mods.isCommandDown()||e.mods.isShiftDown();
            if(isShowing())grabKeyboardFocus();
            onGroupPick(channel.id,e.mods);
            if(extend)return; // Picking members never changes the WIRE source.
        }
        if(e.mods.isPopupMenu()&&identity){
            if(onControlMenu)onControlMenu(channel.id,"EDIT_IDENTITY",e.getScreenPosition());return;
        }
        // JUCE can deliver a disabled child hit to its parent. Preserve the
        // context gesture without enabling the underlying left-click command.
        if(e.mods.isPopupMenu()&&e.eventComponent==this){
            const auto at=e.getPosition();
            const auto hits=[at](const juce::Component& c){return c.isVisible()&&c.getBounds().contains(at);};
            const char* op=hits(fader)?"SET_FADER":hits(mute)?"SET_MUTE":hits(solo)?"SET_SOLO":
                hits(pfl)?"SET_PFL":hits(rackPower)?"SET_FX_RACK_BYPASS":nullptr;
            if(op){if(onControlMenu)onControlMenu(channel.id,op,e.getScreenPosition());return;}
        }
        if(e.mods.isPopupMenu()&&row(Row::pan).contains(e.getPosition())){
            if(onControlMenu)onControlMenu(channel.id,"SET_PAN",e.getScreenPosition());return;
        }
        if(e.mods.isPopupMenu()&&fold.wire&&row(Row::wire).contains(e.getPosition())){
            if(onWireMenu)onWireMenu(channel.id,e.getScreenPosition());return;
        }
        if (fold.effects && processingView() == ProcessingView::effects &&
            (e.mods.isLeftButtonDown()||e.mods.isPopupMenu())) {
            auto slots = fxSlotArea();
            const auto point = e.getPosition();
            for (std::size_t i = std::size_t(fxFirst); i < channel.effects.size() && slots.getHeight() >= fxRowHeight; ++i) {
                auto rowHit = slots.removeFromTop(fxRowHeight);
                const auto hit = rowHit.removeFromLeft(25);
                const auto removeHit=rowHit.removeFromRight(25);
                const auto& insert = channel.effects[i];
                if ((hit.contains(point)||rowHit.contains(point)||removeHit.contains(point)) && insert.instance.isNotEmpty()) {
                    const auto id=channel.id;
                    const auto instance=insert.instance;
                    const auto bypassed=insert.bypassed;
                    selectChannel(id);
                    if(!e.mods.isPopupMenu()&&hit.contains(point)){
                        if(fxPowerAvailable&&bypassed)submit(id,"FX_SLOT_POWER",!*bypassed,i,true);
                    }else if(!e.mods.isPopupMenu()&&removeHit.contains(point)){
                        if(fxRemoveAvailable){
                            pressedRemoveFx=instance;repaint(fxSlotBounds(i));
                            submit(id,"REMOVE_INSERT",instance,i,true);
                        }
                    }else if(e.mods.isPopupMenu()){
                        if(onFxSlot)onFxSlot(id,i,instance,true,e.getScreenPosition());
                    }else{
                        if(isShowing())grabKeyboardFocus();
                        pressedFx=PressedFx{id,i,instance,e.position,false};repaint(fxHoverRow);
                    }
                    return;
                }
                slots.removeFromTop(fxRowGap);
            }
            if(e.mods.isPopupMenu()&&row(Row::effects).contains(point)){
                if(onFxRack)onFxRack(channel.id,e.getScreenPosition());return;
            }
            if(fxAddAvailable&&e.mods.isLeftButtonDown()&&slots.getHeight()>=fxRowHeight&&
               slots.removeFromTop(fxRowHeight).contains(point)&&onFxAdd){
                const auto id=channel.id;selectChannel(id);onFxAdd(id,false);return;
            }
        }
        if(e.mods.isPopupMenu()&&e.eventComponent==this){
            if(onControlMenu)onControlMenu(channel.id,"EDIT_IDENTITY",e.getScreenPosition());
            return;
        }
        if(!e.mods.isLeftButtonDown())return;
        // Dragging receiver LVL must not re-arm OUT or hide selected cables.
        if(wireLevelAt(e.getPosition())){
            if(e.getNumberOfClicks()==1){
                drag=Drag::wireLevel;draft=start=float(*channel.wireGain);
                origin=e.position;latched=armed=false;
            }
            return;
        }
        selectChannel(channel.id);
        if(onWireGesture&&wireOutAt(e.position)){
            drag=Drag::wire;onWireGesture(channel.id,WireGesturePhase::begin,bankPoint(e.position));return;
        }
        if(e.getNumberOfClicks()>1&&resettableScalarAt(e.getPosition()))return;
        if(panEnabled&&row(Row::pan).contains(e.getPosition())){
            drag=Drag::pan;draft=channel.pan;
            const auto track=panBounds().toFloat();
            const float pointerDelta=e.position.x-(track.getX()+(channel.pan+1.f)*.5f*track.getWidth());
            // Preserve the grab offset only on the physical cap. Clicking
            // elsewhere on the track seeks to that coordinate like WebView.
            panGrabOffset=std::abs(pointerDelta)<=panCapWidth*.5f?pointerDelta:0.f;
        }
        else if(fold.effects&&processingView()==ProcessingView::gain&&(gainEnabled||wireGainEnabled)&&gainBounds().contains(e.getPosition())){
            drag=Drag::gain;draft=float(gainEnabled?channel.inputGain.value_or(0):channel.wireGain.value_or(0));
        }
        start=draft;origin=e.position;latched=false;armed=false;
    }
    void mouseEnter(const juce::MouseEvent& e) override {mouseMove(e);}
    void mouseMove(const juce::MouseEvent& e) override {
        updateFxHover(e.getPosition());updateOutHover(wireOutAt(e.position));
    }
    void mouseExit(const juce::MouseEvent&) override {
        updateFxHover({-1,-1});updateOutHover(false);
    }
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& wheel)override{
        if(!e.mods.isCtrlDown()&&wireLevelAt(e.getPosition())&&std::isfinite(wheel.deltaY)&&wheel.deltaY!=0.f){
            const auto step=e.mods.isShiftDown()?.1:1.;
            const auto db=std::clamp(std::round((*channel.wireGain+std::copysign(step,wheel.deltaY))*10.)/10.,-60.,6.);
            submit(channel.id,"SET_WIRE_SUM_GAIN",db,0,true);
            return;
        }
        if(rackOverflow()&&row(Row::effects).contains(e.getPosition())&&wheel.deltaY!=0){
            const auto next=std::clamp(fxFirst+(wheel.deltaY<0?1:-1),0,rackScrollMax());
            if(next!=fxFirst){fxFirst=next;rackScroll.setCurrentRangeStart(double(next),juce::dontSendNotification);repaint(row(Row::effects));}
            return;
        }
        juce::Component::mouseWheelMove(e,wheel);
    }
    void mouseDrag(const juce::MouseEvent& e)override{
        if(pressedFx){
            auto& fx=*pressedFx;
            if(!fx.armed&&e.position.getDistanceFrom(fx.origin)>=5.f){
                fx.armed=true;
                if(onFxDrag)onFxDrag(FxDragPhase::begin,fx.id,fx.slot,fx.instance,bankPoint(fx.origin));
            }
            if(fx.armed&&onFxDrag)onFxDrag(FxDragPhase::move,fx.id,fx.slot,fx.instance,bankPoint(e.position));
            return;
        }
        if(drag==Drag::none)return;
        if(drag==Drag::wire){if(onWireGesture)onWireGesture(channel.id,WireGesturePhase::move,bankPoint(e.position));return;}
        if(drag!=Drag::wireLevel&&!armed&&e.position.getDistanceFrom(origin)<6)return;
        if(drag==Drag::wireLevel){
            const auto delta=e.position-origin;
            const auto db=std::round(std::clamp(start+(delta.x-delta.y)/(e.mods.isShiftDown()?14.f:3.f),-60.f,6.f)*10.f)/10.f;
            if(db==draft)return;
            draft=db;
        }else if(drag==Drag::pan)draft=panDraftAt(e,false);
        else {
            const bool input=drag==Drag::gain&&gainEnabled;
            auto val=std::clamp(start+(origin.y-e.position.y)*.25f,input?-24.f:-60.f,input?24.f:6.f);
            if(!e.mods.isAltDown()&&std::abs(val)<=(latched?3.2f:1.6f)){latched=true;val=0;}else latched=false;
            draft=std::round(val*10)/10;
        }
        armed=true;
        repaint(row(scalarRow(drag)));
        submit(channel.id,scalarOp(drag),double(draft),0,false);
    }
    void mouseUp(const juce::MouseEvent& e)override{
        if(pressedRemoveFx.isNotEmpty()){pressedRemoveFx.clear();repaint(fxContentArea());}
        if(pressedFx){
            auto fx=std::exchange(pressedFx,std::nullopt);repaint(fxHoverRow);
            if(fx->armed){
                if(onFxDrag)onFxDrag(FxDragPhase::end,fx->id,fx->slot,fx->instance,bankPoint(e.position));
            }else if(fx->id==channel.id&&fx->slot<channel.effects.size()&&
                     channel.effects[fx->slot].instance==fx->instance&&
                     fxSlotBounds(fx->slot).withTrimmedLeft(25).withTrimmedRight(25).contains(e.getPosition())&&onFxSlot){
                onFxSlot(fx->id,fx->slot,fx->instance,false,{});
            }
            return;
        }
        const auto type=drag;drag=Drag::none;
        if(type==Drag::wire){if(onWireGesture)onWireGesture(channel.id,WireGesturePhase::end,bankPoint(e.position));return;}
        if(type==Drag::none||(!armed&&type!=Drag::pan))return;
        if(type==Drag::pan)draft=panDraftAt(e,true);
        repaint(row(scalarRow(type)));
        submit(channel.id,scalarOp(type),double(draft),0,true);
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::deleteKey&&!key.getModifiers().isAnyModifierKeyDown()&&
           hasKeyboardFocus(false)&&isDeletableChannelRole(channel.role)&&!pressedFx&&drag==Drag::none&&onDeleteTrack)
            return onDeleteTrack(channel.id);
        if(key.getKeyCode()!=juce::KeyPress::escapeKey||!pressedFx)return false;
        cancelFxPointer();return true;
    }
    void focusLost(FocusChangeType)override{cancelFxPointer();
#if defined(ARMIX_ARSONLINK_LAN_DEV)
        if(drag==Drag::pan){drag=Drag::none;repaint(row(Row::pan));}
#endif
    }
    void visibilityChanged()override{if(!isShowing()){
        cancelFxPointer();
        if(drag==Drag::wire&&onWireGesture)onWireGesture(channel.id,WireGesturePhase::cancel,{});
        drag=Drag::none;
    }}
private:
    struct PressedFx { std::uint64_t id;std::size_t slot;juce::String instance;juce::Point<float> origin;bool armed; };
    std::optional<PressedFx> pressedFx;
    juce::Rectangle<int> fxHoverRow;
    juce::String pressedRemoveFx;
    bool wireOutAt(juce::Point<float> point)const{
        return fold.wire&&channel.role!="MAIN"&&jack(true).getDistanceFrom(point)<=12.f;
    }
    void updateOutHover(bool hovered){
        if(outHovered==hovered)return;
        outHovered=hovered;
        repaint(juce::Rectangle<float>(26.f,26.f).withCentre(jack(true)).getSmallestIntegerContainer());
    }
    void updateFxHover(juce::Point<int> point){
        juce::Rectangle<int> next;
        if(fold.effects&&processingView()==ProcessingView::effects&&row(Row::effects).contains(point)){
            auto slots=fxSlotArea();
            const auto count=channel.effects.size()+(channel.effects.size()<8&&fxAddAvailable?1:0);
            for(auto i=std::size_t(fxFirst);i<count&&slots.getHeight()>=fxRowHeight;++i){
                const auto cell=slots.removeFromTop(fxRowHeight);
                if(cell.contains(point)){next=cell;break;}
                slots.removeFromTop(fxRowGap);
            }
        }
        if(next==fxHoverRow)return;
        if(!fxHoverRow.isEmpty())repaint(fxHoverRow);
        fxHoverRow=next;
        if(!fxHoverRow.isEmpty())repaint(fxHoverRow);
    }
    void cancelFxPointer(){
        if(pressedRemoveFx.isNotEmpty()){pressedRemoveFx.clear();repaint(fxContentArea());}
        if(!pressedFx)return;
        pressedFx.reset();
        if(onFxDrag)onFxDrag(FxDragPhase::cancel,0,0,{},{});
    }
    juce::Point<float> bankPoint(juce::Point<float> p)const{return p.translated(float(getX()),float(getY()));}
    enum class Drag{none,pan,gain,wire,wireLevel};Drag drag=Drag::none;
    static Row scalarRow(Drag d){return d==Drag::pan?Row::pan:d==Drag::wireLevel?Row::wire:Row::effects;}
    const char* scalarOp(Drag d)const{return d==Drag::pan?"SET_PAN":d==Drag::gain&&gainEnabled?"SET_INPUT_GAIN":"SET_WIRE_SUM_GAIN";}
    juce::Point<float> wireLevelCentre()const{return {float(getWidth())*.76f,jack(false).y-1.f};}
    bool wireLevelAt(juce::Point<int> point)const{
        return fold.wire&&wireLevelEnabled&&row(Row::wire).contains(point)&&wireLevelCentre().getDistanceFrom(point.toFloat())<=12.f;
    }
    const HardwareArtwork& art;Submit submit;std::function<void(std::uint64_t)> selectChannel;
    struct VisualMouse final:juce::MouseListener{
        std::function<void()> notify;
        std::function<void(const juce::MouseEvent&)> context;
        void mouseDown(const juce::MouseEvent& e)override{
            if(e.mods.isPopupMenu()){if(notify)notify();if(context)context(e);return;}
            if(e.mods.isLeftButtonDown()&&notify)notify();
        }
    } visualMouse;
    NativeFaderPanel fader;HardwareKey mute,solo,pfl;
    MainIntegratedLufsDisplay mainLufs;
    RackPowerKey rackPower;RackAccessKey rackAccess;RackAddKey rackAdd;StripFormatKey formatKey;StripPhaseKey phaseKey;
    StripRouteKey routeIn{"IN"},routeOut{"OUT"},routeExt{"EXT"};
    juce::Rectangle<int> routeFieldBounds(int field)const{
        auto route=row(Row::route).reduced(4,3);
        route.removeFromTop(21+26*field);
        return route.removeFromTop(26).withTrimmedLeft(routeCaptionWidth);
    }
    juce::ScrollBar rackScroll{true};
    int fxFirst=0;
    bool fxPowerAvailable = false, fxAddAvailable = false, fxRemoveAvailable = false;
    std::optional<bool> globalBypass;
    ChannelView channel;juce::String outName,extName,monitorName;Layout layout;FoldState fold;
    juce::TextButton sofSend,sofTap;
    juce::String sofMixName;
    std::uint64_t sofDestination=0,sofEdge=0;
    bool sofMaster=false,sofPrimary=false,sofEnabled=false,sofPre=false;
    bool wireOutConnected=false,wireInConnected=false,wireLevelEnabled=false;
    bool outHovered=false,wireOutEditable=false;
    ProcessingView processingView()const noexcept{
        // WebView switches input strips to GAIN but keeps MAIN FX accessible.
        return sofDestination?ProcessingView::sends:
            channel.role=="MAIN"||sofMaster?ProcessingView::effects:fold.view;
    }
    void paintWireTray(juce::Graphics& g)const{
        const auto rowBounds=row(Row::wire).withTrimmedRight(1);
        const auto tray=rowBounds.withHeight(std::min(36,rowBounds.getHeight())).toFloat();
        if(tray.isEmpty())return;
        if(fold.wire)art.drawWireMount(g,rowBounds,tray.getSmallestIntegerContainer(),{-getX(),-getY()});
        const auto drawLabel=[&g](juce::Point<float> p,const char* text){
            g.setColour(juce::Colour(0xffc0d0d6));g.setFont(juce::FontOptions(8.f));
            g.drawText(text,juce::Rectangle<float>(p.x,p.y-6.f,21.f,12.f),juce::Justification::centredLeft,true);
        };
        const auto out=jack(true),in=jack(false);
        if(!fold.wire){
            // V24 folded WebView icon, 34×16: OUT at x=8, IN at x=26.
            // This summary has no patch hitbox; accepted custom edges
            // light their own direction, never an ordinary MAIN output.
            const auto contact=juce::Rectangle<float>(6.9f,6.9f).withCentre(out);
            g.setColour(wireOutConnected?accent():juce::Colour(0xbf324956));g.fillEllipse(contact);
            g.setColour(wireOutConnected?accent():juce::Colour(0xbf5c7480));g.drawEllipse(contact,.9f);
            const auto receiver=juce::Rectangle<float>(10.8f,10.8f).withCentre(in);
            g.setColour(juce::Colour(wireInConnected?0xff0b222c:0xe60c202b));g.fillEllipse(receiver);
            g.setColour(wireInConnected?accent():juce::Colour(0xe6536b77));g.drawEllipse(receiver,1.5f);
            g.setColour(wireInConnected?accent():juce::Colour(0xd9344e59));
            g.fillEllipse(juce::Rectangle<float>(3.7f,3.7f).withCentre(in));
            return;
        }
        const auto level=wireLevelCentre();
        // Draw the approved idle faces around the SAME jack anchors used
        // by hit-testing and the WIRE layer. Color is accepted readback.
        const auto db=drag==Drag::wireLevel?double(draft):channel.wireGain.value_or(0.);
        // Public mask rotates through -135…+135°; its original notch points
        // +45°, so subtract that intrinsic angle to match the WebView face.
        const auto angle=wireInConnected?juce::degreesToRadians(float(-180.+270.*std::clamp((db+60.)/66.,0.,1.))):0.f;
        art.drawWireFaces(g,out,in,level,wireInConnected?accent():juce::Colour(0xff4b535b),angle);
        if(outHovered&&wireOutEditable){
            // WebView V43/V54: illuminate the existing 12px pin in the
            // channel colour. Diffuse glow, not a second ring or a larger hitbox.
            const auto light=accent();
            juce::ColourGradient glow(light.withAlpha(.5f),out,light.withAlpha(0.f),out.translated(11.f,0.f),true);
            glow.addColour(.55,light.withAlpha(.35f));
            g.setGradientFill(glow);
            g.fillEllipse(juce::Rectangle<float>(22.f,22.f).withCentre(out));
            const auto pin=juce::Rectangle<float>(12.f,12.f).withCentre(out);
            juce::ColourGradient face(light.brighter(.24f),pin.getTopLeft(),light,pin.getBottomLeft(),false);
            g.setGradientFill(face);g.fillEllipse(pin);
        }else if(wireOutConnected){
            g.setColour(accent());
            g.fillEllipse(juce::Rectangle<float>(10.f,10.f).withCentre(out));
        }
        if(wireInConnected){
            g.setColour(accent());
            g.drawEllipse(juce::Rectangle<float>(26.f,26.f).withCentre(in),1.25f);
            g.fillEllipse(juce::Rectangle<float>(8.f,8.f).withCentre(in));

        }
        if(getWidth()>=116){
            drawLabel(out.translated(8,0),"OUT");drawLabel(in.translated(14,0),"IN");
            drawLabel(level.translated(11,0),"LVL");
        }
    }
    bool chosen=false,panEnabled=false,gainEnabled=false,wireGainEnabled=false,armed=false,latched=false;
    juce::Point<float> origin;float start=0,draft=0,panGrabOffset=0;
    bool groupMember=false;
    static constexpr int rackScrollLane=12;
    juce::Rectangle<int> fxContentArea()const{return row(Row::effects).reduced(6,5).withTrimmedTop(27);}
    int rackRowCount()const{return int(channel.effects.size())+(channel.effects.size()<8?1:0);}
    int rackCapacity()const{return std::max(0,(fxContentArea().getHeight()+fxRowGap)/fxPitch);}
    int rackScrollMax()const{return std::max(0,rackRowCount()-std::max(1,rackCapacity()));}
    bool rackOverflow()const{return fold.effects&&processingView()==ProcessingView::effects&&rackCapacity()>0&&rackScrollMax()>0;}
    juce::Rectangle<int> fxSlotArea()const{
        return fxContentArea().withTrimmedRight(rackOverflow()?rackScrollLane+2:0);
    }
    void syncRackScroll(){
        const bool show=rackOverflow();
        fxFirst=std::clamp(fxFirst,0,rackScrollMax());
        if(!show){rackScroll.setVisible(false);return;}
        auto lane=fxContentArea().removeFromRight(rackScrollLane);
        rackScroll.setBounds(lane);
        rackScroll.setRangeLimits(0.0,double(rackRowCount()),juce::dontSendNotification);
        rackScroll.setCurrentRange(double(fxFirst),double(rackCapacity()),juce::dontSendNotification);
        rackScroll.setVisible(true);
    }
    void scrollBarMoved(juce::ScrollBar* source,double position)override{
        if(source!=&rackScroll||!rackOverflow())return;
        // Keep the pointer's fractional drag position in JUCE; paint and hit
        // testing share one snapped row index. No commands reach the engine.
        const auto next=std::clamp(juce::roundToInt(position),0,rackScrollMax());
        if(next!=fxFirst){fxFirst=next;repaint(row(Row::effects));}
    }
    const char* resettableScalarAt(juce::Point<int> point) const {
        if(wireLevelAt(point))return "SET_WIRE_SUM_GAIN";
        if(panEnabled&&row(Row::pan).contains(point))return "SET_PAN";
        if(fold.effects&&processingView()==ProcessingView::gain&&gainBounds().contains(point)){
            if(gainEnabled)return "SET_INPUT_GAIN";
            if(wireGainEnabled)return "SET_WIRE_SUM_GAIN";
        }
        return nullptr;
    }
    float panDraftAt(const juce::MouseEvent& e,bool final) {
        const auto track=panBounds().toFloat();
        return dragPan((e.position.x-panGrabOffset-track.getCentreX())*2.f/std::max(1.f,track.getWidth()),
                       e.mods.isAltDown(),final,latched);
    }
    juce::Rectangle<int> panBounds()const{return row(Row::pan).reduced(32,5);}
    juce::Rectangle<int> gainBounds()const{
        const auto body=row(Row::effects).withTrimmedTop(29);
        const int centre=body.getY()+juce::roundToInt(body.getHeight()*.39f);
        return {getWidth()/2-29,centre-29,58,58};
    }
    juce::Rectangle<int> gainLcd()const{auto b=gainBounds();return {getWidth()/2-42,b.getBottom()+6,84,24};}
    static constexpr int gainShadowInset=19;
    static const juce::Image& gainDialAmbientShadow(){
        // Approved WebView GAIN dial uses two 0/10/15 shadows. Make one
        // small shared raster, not a blur pass per strip or drag repaint.
        static const auto shadow=[]{
            juce::Image mask(juce::Image::ARGB,96,105,true);
            juce::Graphics g(mask);
            juce::Path dial;
            dial.addEllipse(float(gainShadowInset),float(gainShadowInset),58.f,58.f);
            juce::DropShadow(juce::Colour(0xbb000000),15,{0,10}).drawForPath(g,dial);
            juce::DropShadow(juce::Colour(0x88000000),15,{0,10}).drawForPath(g,dial);
            return mask;
        }();
        return shadow;
    }
    void paintGainDial(juce::Graphics& g) const {
        const auto accepted = channel.inputGain ? channel.inputGain : channel.wireGain;
        const auto dial = gainBounds().toFloat();
        const auto centre = dial.getCentre();
        const auto value = drag == Drag::gain ? double(draft) : accepted.value_or(0.0);
        const bool input = channel.inputGain.has_value();
        const auto min = input ? 24.0 : 60.0;
        const auto max = input ? 24.0 : 6.0;
        const auto rotation = float(std::clamp(value / (value < 0 ? min : max), -1.0, 1.0)) * 135.0f;
        const auto radial = [centre](float degrees, float radius) {
            const auto radians = juce::degreesToRadians(degrees);
            return centre.translated(std::sin(radians) * radius, -std::cos(radians) * radius);
        };
        g.drawImageAt(gainDialAmbientShadow(),int(dial.getX())-gainShadowInset,int(dial.getY())-gainShadowInset);
        for (int tick = 0; tick < 30; ++tick) {
            const float angle = -132.0f + float(tick) * 9.0f;
            g.setColour(accepted && angle <= rotation ? juce::Colour(0xff81b8c6) : juce::Colour(0xff2b4148));
            g.drawLine(juce::Line<float>(radial(angle, 24.0f), radial(angle, 28.0f)), 2.6f);
        }
        g.setOpacity(accepted ? 1.0f : 0.55f);
        art.drawImage(g, art.gainKnob(), dial.reduced(6.0f));
        if (accepted) {
            g.setColour(juce::Colour(0xffe2f1f5));
            g.drawLine(juce::Line<float>(radial(rotation, 14.0f), radial(rotation, 20.0f)), 2.5f);
        }
        const auto lcd = gainLcd().toFloat();
        g.setOpacity(1.f);
        g.setColour(juce::Colour(0xff050d12));
        g.fillRoundedRectangle(lcd, 4.0f);
        g.setColour(juce::Colour(0xff020608));
        g.drawRoundedRectangle(lcd.reduced(0.5f), 3.5f, 1.0f);
        g.setColour(juce::Colour(0x204f8795));
        g.drawHorizontalLine(int(lcd.getBottom())-1,lcd.getX()+4.f,lcd.getRight()-4.f);
        g.setFont(juce::FontOptions(13.f,juce::Font::bold));
        g.setColour(accepted ? juce::Colour(0xffa5dae4) : juce::Colour(0xff6d8791));
        g.drawText(accepted ? juce::String(value, 1) + " dB" : "-- dB", gainLcd(), juce::Justification::centred);
    }
    void textField(juce::Graphics& g,juce::Rectangle<int> b,const juce::String& label,const juce::String& value,bool readOnly=false) const{
        static const auto captionFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.5f);
        static const auto valueFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.5f);
        g.setFont(captionFont);g.setColour(juce::Colour(art.silverSkin()?0xff24343c:0xffe0e3e5));
        g.drawFittedText(label,b.removeFromLeft(routeCaptionWidth).withTrimmedRight(1),juce::Justification::centredLeft,1,.85f);
        b=b.reduced(0,readOnly?2:1);g.setColour(juce::Colour(readOnly?0xff1c2529:0xff171a1c));
        g.fillRoundedRectangle(b.toFloat(),2);
        g.setColour(juce::Colour(readOnly?0xff3e494e:0xff494e51));g.drawRoundedRectangle(b.toFloat().reduced(.5f),2,1);
        g.setFont(readOnly?captionFont:valueFont);
        g.setColour(juce::Colour(readOnly?0xffbccad0:0xffe0eff4));
        g.drawText(value,b.reduced(4),juce::Justification::centredLeft,true);
    }
};

// Shared graphite base for interactive and passive cells on the section rail.
inline void drawSectionRailFace(juce::Graphics& g,const HardwareArtwork& art,
                                juce::Rectangle<int> bounds,juce::Colour shade=juce::Colours::transparentBlack,juce::Point<int> grainOrigin={}) {
    if(bounds.isEmpty())return;
    art.drawChassisMaterial(g,bounds,grainOrigin);
    if(!shade.isTransparent()){g.setColour(shade);g.fillRect(bounds);}
    g.setColour(juce::Colour(art.silverSkin()?0x88000000:0xff171819));
    g.drawHorizontalLine(bounds.getBottom()-1,float(bounds.getX()),float(bounds.getRight()));
    g.drawVerticalLine(bounds.getRight()-1,float(bounds.getY()),float(bounds.getBottom()));
}

class SectionRailButton final : public juce::Button {
public:
    SectionRailButton(const HardwareArtwork& artwork, Row section, const juce::String& label)
        : juce::Button(label), art(artwork), row(section) {
        setTitle(label);
        setWantsKeyboardFocus(true);
        setToggleable(true);
    }

    void setExpanded(bool expanded) {
        setToggleState(expanded, juce::dontSendNotification);
    }

    void setGainMode(bool gain) {
        if(row!=Row::effects||gainMode==gain)return;
        gainMode=gain;
        setTitle(gain?"Input gain section":"FX Rack section");
        repaint();
    }

private:
    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override {
        const auto bounds = getLocalBounds();
        if(bounds.isEmpty())return;
        drawSectionRailFace(g,art,bounds,juce::Colours::transparentBlack,{-getX(),-getY()});
        // Active rail keeps the same graphite/chrome base. Neutral optical
        // highlight and contact edge distinguish a pressed/folded hardware
        // section, rather than painting a blue stripe on its body.
        if(getToggleState()&&(row==Row::route||row==Row::effects)){
            const auto r=bounds.toFloat().reduced(1.f);
            juce::ColourGradient light(juce::Colour(0x20ffffff),r.getTopLeft(),
                juce::Colour(0x00ffffff),r.getTopRight(),false);
            light.addColour(.38,juce::Colour(0x14ffffff));
            g.setGradientFill(light);g.fillRoundedRectangle(r,1.5f);
        }
        const auto face=bounds.toFloat().reduced(.5f);
        juce::ColourGradient bevel(juce::Colour(0x27000000),face.getTopLeft(),
                                   juce::Colour(0x38000000),face.getTopRight(),false);
        bevel.addColour(.24,juce::Colour(0x08000000));
        bevel.addColour(.65,juce::Colour(0x00000000));
        g.setGradientFill(bevel);g.fillRoundedRectangle(face,2.5f);
        if(hovered||pressed){
            g.setColour(juce::Colour(pressed?0x22000000:0x0dffffff));g.fillRoundedRectangle(face,2.5f);
        }
        const auto centre=bounds.toFloat().getCentre().translated(-1.f,0.f);
        if(gainMode){
            // Approved WebView mixer-section-controls.css: a bottom-to-top
            // GAIN caption replaces the FX glyph, not the fold button.
            juce::Graphics::ScopedSaveState labelState(g);
            g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi,centre.x,centre.y));
            static const auto font=[]{
                auto f=armix::ui::EmbeddedInterLookAndFeel::font(13.f,true);
                f.setExtraKerningFactor(.16f);
                return f;
            }();
            g.setFont(font);
            g.setColour(juce::Colour(art.silverSkin()?0xff293032:0xffc9cdd0));
            const auto label=juce::Rectangle<float>(float(bounds.getHeight()-2),15.f).withCentre(centre);
            g.drawFittedText("GAIN",label.getSmallestIntegerContainer(),juce::Justification::centred,1,.55f);
        }else art.drawSectionGlyph(g,row==Row::wire?2:row==Row::effects?1:0,centre);
        const float x=22.f,y=7.f;
        const float dir=getToggleState()?1.f:-1.f;
        juce::Path chevron;
        chevron.startNewSubPath(x-2.f,y-dir);
        chevron.lineTo(x,y+dir);
        chevron.lineTo(x+2.f,y-dir);
        g.setColour(juce::Colour(art.silverSkin()?0xbf293032:(getToggleState()?0xbfc9cdd0:0xbfafb8bd)));
        g.strokePath(chevron,juce::PathStrokeType(1.f));
        if (hasKeyboardFocus(false)) {
            drawMixerControlFocus(g,bounds.toFloat().reduced(2.f));
        }
    }

    const HardwareArtwork& art;
    const Row row;
    bool gainMode=false;
};

class NativeMixerBank final:public juce::Component,private juce::Timer {
public:
    NativeMixerBank():motion(solveLayout(798,fold)){
        recoveryIo.setComponentID("mixer.workspace.audioIo");
        recoveryIo.setTitle("Open native Audio I/O setup");
        recoveryIo.setLookAndFeel(&panelLook);
        panelSilicone(recoveryIo);
        recoveryIo.onClick=[this]{if(isShowing()&&strips.empty()&&onOpenAudioIo)onOpenAudioIo();};
        addChildComponent(recoveryIo);
        ribbonViewport.setName("Mixer ribbon horizontal scroll");
        ribbonViewport.setComponentID("mixer-ribbon");
        ribbonViewport.setViewedComponent(&ribbonContent,false);
        ribbonViewport.setScrollBarsShown(false,true,false,true);
        ribbonViewport.setScrollBarThickness(6);
        ribbonViewport.getHorizontalScrollBar().setColour(juce::ScrollBar::thumbColourId,juce::Colour(0xff76868e));
        ribbonViewport.getHorizontalScrollBar().setWantsKeyboardFocus(true);
        addAndMakeVisible(ribbonViewport);
        for(auto* b:mixerCommands()){
            b->setLookAndFeel(&panelLook);panelRibbonGlass(*b);
            b->getProperties().set("armixGlassPill",true);b->getProperties().set("armixDesktopV6",true);ribbonContent.addAndMakeVisible(*b);
        }
        for(auto* b:{&bankSelect,&filter})b->getProperties().set("armixOwnedDisclosureSvg",true);
        filter.setTitle("Filter channel types");filter.onClick=[this]{showFilterMenu();};
        for(auto* b:{&gain,&fx})b->getProperties().set("armixRibbonSegment",true);
        updateProcessingViewFace();
        addAudio.getProperties().set("armixRibbonAdd",true);
        globalPower.setComponentID("mixer.bank.fx.power");
        bindGlobalFxFace(globalPower);
        prev.setTitle("Previous channel bank");next.setTitle("Next channel bank");
        bankSelect.setTitle("Mixer bank");
        prev.onClick=[this]{selectBank(stepBank(page,bankCount(normalCount(),capacity()),-1));};
        next.onClick=[this]{selectBank(stepBank(page,bankCount(normalCount(),capacity()),1));};
        bankSelect.onClick=[this]{showBankMenu();};
        addAudio.setTitle("Add audio track");addAudio.setTooltip("Add an unpatched stereo audio track routed to MAIN");
        addAudio.onClick=[this]{createWorkflowStrip(MixerStripKind::audio);};
        fx.onClick=[this]{if(sof){setSendsOnFaders(0);return;}auto s=fold;s.view=ProcessingView::effects;s.effects=true;setFold(s);};
        gain.onClick=[this]{if(sof){showSofDestinations(&gain);return;}auto s=fold;s.view=ProcessingView::gain;s.effects=true;setFold(s);};
        railRoute.onClick=[this]{auto s=fold;s.route=!s.route;setFold(s);};
        railEffects.onClick=[this]{auto s=fold;s.effects=!s.effects;setFold(s);};
        railWire.onClick=[this]{auto s=fold;s.wire=!s.wire;setFold(s);};
        for (auto* button : {&railRoute, &railEffects, &railWire})
            addAndMakeVisible(*button);
        sofRibbon.setTitle("Sends on faders");
        sofRibbon.onClick=[this]{toggleSendsOnFaders(&sofRibbon);};
        pluginRibbon.setTitle("Open Plugin Manager (F8)");
        pluginRibbon.onClick=[this]{toggleFxManager();};
        midiRibbon.setTitle("Open MIDI Manager");
        midiRibbon.onClick=[this]{if(onMidiTool)onMidiTool();};
        padRibbon.onClick=[this]{if(onSoundPadTool)onSoundPadTool();};
        layer.reservesControl=[this](juce::Point<int> point){
            const auto bankPoint=point+layer.getPosition();
            for(const auto& strip:strips)
                if(strip->getBounds().contains(bankPoint))
                    return strip->reservesWirePointer(bankPoint-strip->getPosition());
            return false;
        };
        layer.onSelect=[this](std::uint64_t id){selectAcceptedWire(id);};
        layer.onMenu=[this](auto edge){showEdgeMenu(edge);};
        layer.onBeginUnplug=[this](auto edge){
            unplug.reset();
            if(!wireReady()||!fold.wire||!layer.visualFor(edge))return false;
            unplug=Unplug{menuContext(),edge,false};
            return true;
        };
        layer.onUnplug=[this](auto edge,auto point,bool released){handleUnplug(edge,point,released);};
        addAndMakeVisible(layer);layer.setAlwaysOnTop(true);
        addChildComponent(wireBusChoice);
        wireBusChoice.onChoice=[this](std::optional<bool> primary){
            const auto proposal=busProposal;
            dismissWireBusChoice();
            if(!primary||!proposal||!wireMatches(proposal->context))return;
            const auto& c=proposal->context;
            connectNavigatorRoute({c.epoch,c.workspace,c.logicalToken},c.revision,c.roster,
                                  proposal->source,proposal->target,*primary);
        };
        wireBusChoice.onMonitor=[this]{
            const auto proposal=busProposal;
            dismissWireBusChoice();
            if(!proposal||!wireMatches(proposal->context))return;
            const auto& c=proposal->context;
            connectNavigatorRoute({c.epoch,c.workspace,c.logicalToken},c.revision,c.roster,
                                  proposal->source,proposal->target,false,true);
        };
        setOpaque(true);
    }
    ~NativeMixerBank()override{recoveryIo.setLookAndFeel(nullptr);for(auto* b:mixerCommands())b->setLookAndFeel(nullptr);dismissFxPicker();fxManager.reset();for(auto& strip:strips){strip->onWireGesture={};strip->onFxDrag={};}stopTimer();}
    juce::Rectangle<int> pinnedMainColumn() const noexcept {
        const BankColumns columns{getWidth(),capacity(),soundPad!=nullptr};
        return getLocalBounds().withLeft(columns.boundary(columns.mainIndex()));
    }
    std::function<void(juce::var)> onIntent;
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    bool remoteLocalOwnsDetail(std::uint64_t id)const{
        const auto matches=[&](const MixerIntentGate& g){
            if(!g.pending)return false;
            const auto& q=*g.pending;
            const bool relevant=MixerIntentGate::structural(q.op)||MixerIntentGate::fxPower(q.op)||
                q.op=="SET_WIRE_GAIN"||q.op=="SET_SEND_ENABLED";
            if(!relevant)return false;
            const auto destination=decimalId(q.value);
            return q.channel==id||q.destination==id||(destination&&*destination==id);
        };
        return matches(gate)||matches(rackGate)||
            (activeFx&&(activeFx->source==id||(activeFx->target&&activeFx->target->channel==id)))||
            (activeWire&&(activeWire->source==id||activeWire->held==id));
    }
    bool remoteLocalOwnsRoster(std::uint64_t id)const{
        return remoteLocalOwnsDetail(id)||(id&&(remoteLocalOwns(id,"SET_INPUT_GAIN",0)||remoteLocalOwns(id,"SET_INPUT_POLARITY",0)));
    }
    bool remoteLocalOwns(std::uint64_t id,const juce::String& operation,std::uint64_t edge)const{
        const auto owns=[&](std::uint64_t member,std::uint64_t memberEdge){
            return std::any_of(strips.begin(),strips.end(),[&](const auto& strip){return strip->localGestureOwns(member,operation,memberEdge);});
        };
        if(owns(id,edge))return true;
        if(const auto kind=linkedScalarOp(operation);kind){
            const auto resolver=[&](std::uint64_t mix){
                return [&,mix](std::uint64_t member)->std::optional<std::uint64_t>{
                    const auto* row=projection.find(member);
                    if(!row||!MixerIntentGate::canGroupMember(projection,member)||!projection.allows(*row,operation))return {};
                    if(*kind!=LinkedScalarOp::sendGain)return std::uint64_t(0);
                    if(const auto* route=projection.sendToMix(member,mix))return route->id;
                    return {};
                };
            };
            if(groupMembers.size()>1&&!(sof&&*kind==LinkedScalarOp::fader)&&!(!sof&&*kind==LinkedScalarOp::sendGain)&&
               armix::remote::linkedGestureOwns(groupMembers,id,edge,strips,
                   [](const auto& strip){return strip->remoteBoundChannel();},resolver(sof),
                   [&](const auto& strip,auto member,auto memberEdge){return strip->localGestureOwns(member,operation,memberEdge);}))return true;
            for(const auto& q:deferredLinked)
                if(q.op==operation&&q.context==scalarContext()&&q.token==projection.logicalToken&&
                   armix::remote::linkedSelectionOwns(q.selected,id,edge,resolver(q.mix)))return true;
            if(gate.pending&&gate.pending->op=="LINKED_SCALAR"&&
               armix::remote::linkedExpectedOwns(gate.pending->value,id,operation,edge))return true;
        }
        if(auto scalar=scalarOp(operation);scalar&&queue.hasFinal(scalarContext(),{id,edge,*scalar}))return true;
        const auto& pending=gate.pending;
        return pending&&pending->channel==id&&pending->edge==edge&&pending->op==operation;
    }
#endif
    std::function<juce::var(bool includeScanFolders)> readFxCatalog;
    using FxShortcutEditor = std::function<std::unique_ptr<juce::Component>(
        std::uint64_t, int, const juce::String&, const juce::String&, const juce::String&)>;
    FxShortcutEditor editFxShortcut;
    std::function<juce::var(const juce::var&)> readNamedPresets;
    void acceptSnapshot(const juce::var& s){
        auto p=MixerProjection::read(s);
        if(!p){busPatch.invalidate();logicalIo.invalidate();physical.invalidate();physicalSnapshot=juce::var{};cancelWireDraft();dismissWireBusChoice();projection={};dismissFxPicker();gate.invalidate();rackGate.invalidate();pflGate.invalidate();fileGate.invalidate();editor.invalidate();globalFxIntent.invalidate();queue.clear();deferredLinked.clear();deferredStrip.reset();groupMembers.clear();groupAnchor=0;freshReceipt=freshDeferredStripReceipt=rackFreshReceipt=false;holdMissingPflFaces=false;selection=sof=selectedEdge=0;layoutDirty=true;rebind();return;}
        freshReceipt=freshDeferredStripReceipt=rackFreshReceipt=false;lastSnapshot=now();
        physicalSnapshot=s;physical.observe(*p,s,lastSnapshot);busPatch.observe(*p,s,lastSnapshot);logicalIo.observe(*p,s,lastSnapshot);
        if(activeWire&&(activeWire->context.epoch!=p->epoch||activeWire->context.workspace!=p->workspace||activeWire->context.roster!=p->roster||activeWire->context.revision!=p->revision||activeWire->context.logicalToken!=p->logicalToken||
           (!p->admitted&&(!p->logicalOnly||p->logicalToken.isEmpty()))))cancelWireDraft();
        if(!p->admitted)queue.clear();
        else queue.retain({p->epoch,p->workspace,p->roster});
        if(fold.wire&&!sameWireAppearance(projection.edges,p->edges))wireProjectionDirty=true;
        if(projection.main!=p->main||projection.channels.size()!=p->channels.size()||projection.roster!=p->roster)layoutDirty=true;
        else for(std::size_t i=0;i<p->channels.size();++i)if(projection.channels[i].id!=p->channels[i].id||projection.channels[i].color!=p->channels[i].color){layoutDirty=true;break;}
        const bool workspaceChanged=projection.epoch!=p->epoch||projection.workspace!=p->workspace||
            projection.logicalToken!=p->logicalToken;
        const auto removedVisual=visualSelection&&!p->find(visualSelection)?visualSelection:
            (!visualSelection&&selection&&!p->find(selection)?selection:0);
        const bool focusRemoved=!workspaceChanged&&removedVisual&&std::any_of(strips.begin(),strips.end(),[&](const auto& strip){
            return strip->identity()==removedVisual&&strip->hasKeyboardFocus(false);
        });
        if(workspaceChanged){groupMembers.clear();groupAnchor=0;}
        else std::erase_if(groupMembers,[&](auto id){return !MixerIntentGate::canGroupMember(*p,id);});
        const auto pending=gate.pending;
        // The next accepted graph may precede its independent PFL receipt.
        // Hold only neutral paint for the same live workspace/roster during
        // an exact pending send edit; loss of authority disables immediately.
        holdMissingPflFaces=pending&&MixerIntentGate::sendFaceEdit(pending->op)&&
            projection.admitted&&p->admitted&&!p->pflSelectable&&
            pending->epoch==p->epoch&&pending->workspace==p->workspace&&
            pending->roster==p->roster&&projection.epoch==p->epoch&&
            projection.workspace==p->workspace&&projection.roster==p->roster;
        const auto removed=pending&&(pending->op=="WIRE_REMOVE"||pending->op=="WIRE_CLEAR_PRIMARY")?layer.visualFor(pending->edge):std::nullopt;
        if(projection.workspace!=p->workspace)sof=0;
        if(workspaceChanged){visualSelection=0;selection=0;page=0;selectedEdge=0;layoutDirty=true;queue.clear();}
        else{
            // Deleting a strip does not make this a new mixer/session. Leave
            // page alone; rebind clamps it only if the last bank disappears.
            if(selection&&!p->find(selection)){selection=0;selectedEdge=0;wireProjectionDirty=true;}
            if(removedVisual){
                visualSelection=channelAfterRemoval(projection,*p,removedVisual,page,capacity(),
                    [this](const auto& row){return includedInBank(row);});
                if(groupMembers.empty()&&visualSelection&&focusRemoved){
                    if(const auto* row=p->find(visualSelection);row&&isDeletableChannelRole(row->role)){
                        groupMembers.push_back(visualSelection);groupAnchor=visualSelection;
                    }
                }
                layoutDirty=true;
            }
            if(groupAnchor&&!p->find(groupAnchor))groupAnchor=0;
        }
        std::optional<MixerIntentGate::FxPickerEditorTarget> pickerEditor;
        gate.observe(*p,now(),&pickerEditor);rackGate.observe(*p,now(),&pickerEditor);pflGate.observe(*p,now());fileGate.observe(*p);editor.observe(*p,now());globalFxIntent.observe(*p,now());
        const bool completed=pending&&!gate.pending&&gate.status=="Accepted";
        projection=std::move(*p);
        if(busProposal&&!wireMatches(busProposal->context))dismissWireBusChoice();
        if(completed&&!pending->groupMembers.empty()&&pending->groupMembers==groupMembers){groupMembers.clear();groupAnchor=0;}
        if(activeFx&&!fxSourceFresh())cancelFxDrag();
        if(selectedEdge&&!std::any_of(projection.edges.begin(),projection.edges.end(),[&](const auto& e){return e.id==selectedEdge&&e.enabled&&e.to!=projection.main;})){selectedEdge=0;wireProjectionDirty=true;}
        if(sof){
            const auto* target=projection.find(sof);
            if(!target||!canTargetSendMix(*target)){sof=0;queue.dropUnfinished();wireProjectionDirty=true;}
        }
        rebind();
        if(focusRemoved&&visualSelection)
            for(const auto& strip:strips)if(strip->identity()==visualSelection&&strip->isShowing()){
                strip->grabKeyboardFocus();break;
            }
        if(completed&&(pending->op=="WIRE_CONNECT"||pending->op=="WIRE_CONNECT_PRE")){
            auto to=decimalId(pending->value);
            if(to)if(const auto* e=projection.sendToMix(pending->channel,*to)){
                if(pending->op=="WIRE_CONNECT_PRE"){
                    selectedEdge=e->id;
                    setSendsOnFaders(*to);repaintStatus();
                }
                layer.beginAcceptedImpact(e->id);
            }
        }else if(completed&&removed)layer.beginAcceptedRetraction(*removed,removed->geometry.in);
        juce::Component::SafePointer<NativeMixerBank> safe(this);
        if(pickerEditor&&isShowing())openFxEditor(pickerEditor->channel,pickerEditor->slot,pickerEditor->instance);
        if(!safe)return;
        drainScalar();
        if(safe)safe->drainLinked();
        if(safe)safe->flushDeferredStrip();
    }
    bool acceptAck(const juce::var& a){
        if(trackDeleteRequest.isNotEmpty()&&a.getProperty("requestId",{}).toString()==trackDeleteRequest){
            trackDeleteRequest.clear();
            if(a.getProperty("ok",{})!=juce::var(true))
                setHostStatus("Delete track: "+a.getProperty("error","not accepted").toString());
            else setHostStatus({});
            return true;
        }
        if(globalFxIntent.acceptAck(a)){syncGlobalFx();return true;}
        if(busPatch.acceptAck(a)){repaint(0,0,getWidth(),commandHeight);return true;}
        if(logicalIo.acceptAck(a)){repaint(0,0,getWidth(),commandHeight);return true;}
        if(physical.acceptAck(a)){repaint(0,0,getWidth(),commandHeight);return true;}
        if(fileGate.acceptAck(a)){
            if(a.getProperty("operation",{})==juce::var("COPY_SINGLE")&&
               a.getProperty("phase",{})==juce::var("COMPLETED"))copiedFxReady=true;
            repaint();repaintStatus();return true;
        }
        if(rackGate.acceptAck(a)){rackFreshReceipt=true;syncFxManagerInsert();repaint(0,0,getWidth(),commandHeight);return true;}
        if(editor.acceptAck(a)){repaintStatus();return true;}
        if(pflGate.acceptAck(a))return true;
        const bool queueableReceipt=gate.pending&&(scalarOp(gate.pending->op).has_value()||
            gate.pending->op=="LINKED_SCALAR"||MixerIntentGate::sendFaceEdit(gate.pending->op));
        if(!gate.acceptAck(a))return false;
        freshReceipt=true;freshDeferredStripReceipt=queueableReceipt;repaintStatus();return true;
    }
    void setAssistantSpotlight(std::uint64_t id,bool fx){
        if(assistantSpotlightId==id&&assistantSpotlightFx==fx)return;
        const auto invalidate=[this](std::uint64_t target,bool effects){
            if(target)for(const auto& strip:strips)if(strip->identity()==target&&strip->isShowing()){
                repaint(getLocalArea(strip.get(),strip->assistantSpotlightBounds(effects)));
                break;
            }
        };
        invalidate(assistantSpotlightId,assistantSpotlightFx);
        assistantSpotlightId=id;assistantSpotlightFx=fx;
        invalidate(assistantSpotlightId,assistantSpotlightFx);
    }
    std::size_t visibleStrips()const noexcept{return strips.size();}
    bool logicalOnly()const noexcept{return projection.logicalOnly;}
    std::array<int,2> readFxStereoMeter(std::uint64_t epoch,std::uint64_t channel,std::size_t slot,const juce::String& token)const{
        if(now()-lastSnapshot>2500)return {};
        return nativeFxStereoMeter(projection,physicalSnapshot,epoch,channel,slot,token);
    }
    std::optional<ProjectIntent> readProjectIntent(ProjectAction action)const{
        if(now()-lastSnapshot>2500||!rackReady()||physical.pending||freshReceipt)return {};
        return ProjectIntent::read(action,projection,physicalSnapshot);
    }
    FoldState foldState() const noexcept { return fold; }
    std::optional<ChannelIdentityFace> acceptedIdentity(std::uint64_t id)const{
        if(const auto* c=projection.find(id))return channelIdentityFace(c->name,c->icon,c->role,c->color,c->displayOrdinal);
        return {};
    }
    const HardwareArtwork& routingArtwork()const noexcept{return art;}
    // Paint-only preference; never change role, gesture fences, projection or engine.
    bool setSilverSkin(bool enabled){
        if(art.silverSkin()==enabled)return false;
        art.setSilverSkin(enabled);
        for(auto& strip:strips)strip->materialChanged();
        repaint();return true;
    }
    // Remote authority is independent of the visible chassis material.
    void setRemoteSessionMode(bool enabled){
        remoteSessionMode=enabled;
        midiRibbon.setEnabled(!enabled);padRibbon.setEnabled(!enabled);
        if(enabled){midiRibbon.setTooltip("Local MIDI only");padRibbon.setTooltip("Local SoundPad only");}
        syncGlobalFx();repaint();
    }
    bool routingReady()const{return projection.admitted&&routingIdle();}
    bool wireReady()const{
        return (projection.admitted||(projection.logicalOnly&&projection.logicalToken.isNotEmpty()))&&routingIdle();
    }
    juce::String physicalRoutingStatus()const{return busPatch.status.isNotEmpty()?busPatch.status:physical.status;}
    bool inputMatrixPending(std::uint64_t id)const{
        return physical.pending&&physical.pending->channel==id&&!physical.pending->ext;
    }
    bool commitMatrixInput(std::uint64_t id,int pin,std::uint64_t epoch,std::uint64_t workspace,
                           std::uint64_t revision,std::uint64_t roster,bool singlePhysicalPin=false){
        if(!routingReady()||projection.epoch!=epoch||projection.workspace!=workspace||
           projection.revision!=revision||projection.roster!=roster||
           physicalSnapshot.getProperty("driverReadbackStale",false)==juce::var(true))return false;
        const auto choices=physicalChoices(projection,physicalSnapshot,id,false);
        const auto* channel=projection.find(id);
        if(choices.empty()||!channel||!verifiedPhysicalPins(physicalSnapshot,false).count(pin))return false;
        const auto source=physicalRow(physicalSnapshot.getProperty("graph",{}).getProperty("channels",{}),id,"id").getProperty("source",{});
        const auto mode=source.getProperty("sourceFormat",{}).toString();
        const auto installed=source.getProperty("requestedSwitchTicket",{}).toString()==
            source.getProperty("appliedSwitchTicket",{}).toString()&&
            source.getProperty("bindingState",{})!=juce::var("NEEDS_REMAP");
        if(!installed)return false;
        const auto key="in:"+juce::String(pin);
        const bool remove=(mode=="MONO"||mode=="STEREO")&&
            (source.getProperty("portId",{}).toString()==key||(mode=="STEREO"&&source.getProperty("portIdRight",{}).toString()==key));
        // A hardware grid cell names ONE physical pin, independent of the
        // strip processing format or previously selected source. Explicit
        // stereo/custom pairs remain available in the normal IN picker.
        const bool stereo=!singlePhysicalPin&&(mode=="STEREO"||((mode.isEmpty()||mode=="NONE")&&channel->stereo));
        const auto matchPin=[&](const auto& c){
            return c.mode==(stereo?"STEREO":"MONO")&&(c.left==pin||c.right==pin);
        };
        const auto it=remove?choices.begin():std::find_if(choices.begin(),choices.end(),matchPin);
        if(it==choices.end())return false;
        const auto& choice=*it;
        auto q=physical.begin(projection,physicalSnapshot,id,false,choice,now());
        if(!q.isObject())return false;
        busPatch.status.clear();repaint(0,0,getWidth(),commandHeight);
        auto callback=onIntent;callback(std::move(q));return true;
    }
    bool matrixInternalSourceEditable(std::uint64_t id)const{
        const auto* row=projection.find(id);
        return row&&projection.logicalOnly&&wireReady()&&projection.allows(*row,"SET_INTERNAL_SOURCE");
    }
    void openMatrixInputChoices(std::uint64_t id,juce::Component& anchor,
                                std::uint64_t epoch,std::uint64_t workspace,
                                std::uint64_t revision,std::uint64_t roster){
        if((!routingReady()&&!matrixInternalSourceEditable(id))||!isShowing()||!anchor.isShowing()||
           projection.epoch!=epoch||projection.workspace!=workspace||
           projection.revision!=revision||projection.roster!=roster)return;
        showPhysicalMenu(id,false,&anchor,-1,true);
    }

    void openPinCrosspoint(std::uint64_t id,bool output,int pin,const juce::String& bus,juce::Component& anchor,
                           std::uint64_t epoch,std::uint64_t workspace,std::uint64_t revision,std::uint64_t roster){
        if(!routingReady()||!isShowing()||!anchor.isShowing()||projection.epoch!=epoch||projection.workspace!=workspace||projection.revision!=revision||projection.roster!=roster)return;
        if(bus.isEmpty()){
            if(!output){
                // A verified input crosspoint is a direct action, never a
                // source picker fallback. A stale cell awaits fresh readback.
                (void)commitMatrixInput(id,pin,epoch,workspace,revision,roster,true);
                return;
            }
            showPhysicalMenu(id,true,&anchor,pin);return;
        }
        if(!output||(bus!="MAIN"&&bus!="MONITOR"))return;
        const bool monitor=bus=="MONITOR";
        const auto previous=busPairReadback(physicalSnapshot,monitor).clone();
        auto choices=busPairs(projection,physicalSnapshot,monitor);
        if(pin>=0)choices.erase(std::remove_if(choices.begin(),choices.end(),[pin](const auto& c){return c.left!=pin&&c.right!=pin;}),choices.end());
        if(choices.empty())return;
        auto menu=makeMixerSvgMenu();menu.addSectionHeader("Remap "+bus+juce::String::fromUTF8(" · audio may pause briefly"));
        for(std::size_t i=0;i<choices.size();++i)menu.addItem(int(i)+1,choices[i].label());
        const auto context=menuContext();
        auto target=juce::Component::SafePointer<juce::Component>(&anchor);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
            [safe=juce::Component::SafePointer<NativeMixerBank>(this),target,context,monitor,previous,choices=std::move(choices)](int n){
                if(!safe||!target||!target->isShowing()||!safe->matches(context)||!safe->routingReady()||n<=0||std::size_t(n)>choices.size())return;
                auto request=safe->busPatch.begin(safe->projection,safe->physicalSnapshot,monitor,choices[std::size_t(n-1)],previous,now());
                if(request.isObject()){safe->physical.status.clear();auto callback=safe->onIntent;callback(request);}
            });
    }
    void pickStripInput(NativeMixerStrip& strip,const juce::var& inventory={}){
        showPhysicalMenu(strip.identity(),false,&strip,-1,false,inventory);
    }
    bool assignNewlyOpenedInput(std::uint64_t id,std::uint64_t workspace,int pin,const juce::String& name){
        if(!routingReady()||projection.workspace!=workspace)return false;
        const auto choices=physicalChoices(projection,physicalSnapshot,id,false);
        const auto pins=verifiedPhysicalPins(physicalSnapshot,false);
        if(pin<0&&!pins.empty()){pin=pins.begin()->first;}
        if(!pins.count(pin)||(name.isNotEmpty()&&pins.at(pin)!=name))return false;
        const auto it=std::find_if(choices.begin(),choices.end(),[pin](const auto& c){return c.mode=="MONO"&&c.left==pin;});
        if(it==choices.end())return false;
        auto request=physical.begin(projection,physicalSnapshot,id,false,*it,now());
        if(!request.isObject())return false;
        busPatch.status.clear();auto callback=onIntent;callback(request);return true;
    }
    bool submitAssistantMediaPatch(std::uint64_t id,const PhysicalChoice& choice){
        if(!routingReady())return false;
        auto request=physical.begin(projection,physicalSnapshot,id,false,choice,now());
        if(!request.isObject())return false;
        busPatch.status.clear();auto callback=onIntent;callback(request);return true;
    }
    bool submitAssistantKaraokeLevel(std::uint64_t id,const char* op,double db){
        const auto* row=projection.find(id);
        if(!routingReady()||!row||!projection.allows(*row,MixerIntentGate::projectedOp(projection,op)))return false;
        dispatch(id,op,juce::var(db),0);
        return true;
    }
    bool pickMainPair(const BusPair& pair,const juce::var& previous){
        if(!routingReady())return false;
        auto request=busPatch.begin(projection,physicalSnapshot,false,pair,previous,now());
        if(!request.isObject())return false;
        physical.status.clear();auto callback=onIntent;callback(request);return true;
    }
    bool submitAssistantMicGain(std::uint64_t id,double before){
        const auto* c=projection.find(id);
        if(!routingReady()||!c||!c->inputGain||*c->inputGain!=before||before>22.||
           !projection.allows(*c,"SET_INPUT_GAIN"))return false;
        dispatch(id,"SET_INPUT_GAIN",juce::var(before+2.),0);
        return true;
    }
    const MixerProjection& routingProjection()const noexcept{return projection;}
    const juce::var& routingSnapshot()const noexcept{return physicalSnapshot;}
    juce::String logicalIoStatus()const{return logicalIo.status;}
    bool logicalAllowed(const LogicalIoDraft& q)const{return routingReady()&&logicalEditAllowed(projection,physicalSnapshot,q);}
    void editLogical(const LogicalIoDraft& q,std::uint64_t epoch,std::uint64_t workspace,std::uint64_t revision,std::uint64_t roster,const juce::String& logicalRevision){
        if(!isShowing()||!logicalAllowed(q)||projection.epoch!=epoch||projection.workspace!=workspace||projection.revision!=revision||projection.roster!=roster||
           logicalRegistry(physicalSnapshot,q.output).getProperty("revision",{})!=logicalRevision)return;
        auto request=logicalIo.begin(projection,physicalSnapshot,q,now());
        if(request.isObject()){auto callback=onIntent;callback(request);}
    }
    void crosspoint(std::uint64_t from,std::uint64_t to,bool primary,std::uint64_t epoch,std::uint64_t workspace,std::uint64_t revision,std::uint64_t roster){
        if(!isShowing()||!routingReady()||projection.epoch!=epoch||projection.workspace!=workspace||projection.revision!=revision||projection.roster!=roster)return;
        const auto* source=projection.find(from);const auto* dest=projection.find(to);
        if(!source||!dest||from==to||!projection.allows(*source,"APPLY_WIRE_TRANSACTION"))return;
        if(primary){
            if(dest->role=="MONITOR")return;
            if(source->out!=to){send(from,"WIRE_ROUTE_ONLY",decimalText(to),0);return;}
            for(const auto& e:projection.edges)if(e.from==from&&e.to==to&&e.primary&&e.enabled){send(from,"WIRE_CLEAR_PRIMARY",{},e.id);return;}
        }else if(dest->role!="MAIN"&&dest->role!="MONITOR"){
            for(const auto& e:projection.edges)if(e.from==from&&e.to==to){
                if(!e.primary&&e.enabled)send(from,"WIRE_REMOVE",{},e.id);
                return;
            }
            send(from,"WIRE_CONNECT",decimalText(to),0);
        }
    }
    std::vector<RoutingMatrixRow> routingRows()const{
        return routingMatrixRows(projection,physicalSnapshot,routingReady());
    }
    std::unordered_map<std::uint64_t,NavigatorLink> navigatorLinks(std::uint64_t from)const{
        std::unordered_map<std::uint64_t,NavigatorLink> links;
        const auto* source=projection.find(from);
        if(!source||!source->known||!projection.allows(*source,"APPLY_WIRE_TRANSACTION"))return links;
        std::unordered_map<std::uint64_t,std::vector<std::uint64_t>> predecessors;
        std::unordered_set<std::uint64_t> linked;
        if(source->out)linked.insert(source->out);
        for(const auto& row:projection.channels)if(row.out)predecessors[row.out].push_back(row.id);
        for(const auto& edge:projection.edges){
            if(edge.from==from)linked.insert(edge.to);
            if(edge.enabled)predecessors[edge.to].push_back(edge.from);
        }
        std::unordered_set<std::uint64_t> feedback{from};
        std::vector<std::uint64_t> visit{from};
        while(!visit.empty()){
            const auto id=visit.back();visit.pop_back();
            if(const auto i=predecessors.find(id);i!=predecessors.end())
                for(const auto prev:i->second)if(feedback.insert(prev).second)visit.push_back(prev);
        }
        for(const auto& row:projection.channels){
            if(!row.known||row.id==from||(row.role!="INPUT"&&row.role!="GROUP"&&row.role!="FX_RETURN"))continue;
            links.emplace(row.id,linked.contains(row.id)?NavigatorLink::linked:feedback.contains(row.id)?NavigatorLink::feedback:
                row.role=="GROUP"?NavigatorLink::choice:NavigatorLink::send);
        }
        return links;
    }
    // Destination-first projection. Walk from the chosen Bus once; a
    // proposed source downstream of that Bus would close a cycle.
    std::unordered_map<std::uint64_t,NavigatorLink> navigatorBusSources(std::uint64_t bus)const{
        std::unordered_map<std::uint64_t,NavigatorLink> links;
        const auto* dest=projection.find(bus);
        if(!dest||!canTargetSendMix(*dest))return links;
        std::unordered_map<std::uint64_t,std::vector<std::uint64_t>> successors;
        std::unordered_set<std::uint64_t> linked;
        for(const auto& row:projection.channels)if(row.out){
            successors[row.id].push_back(row.out);
            if(row.out==bus)linked.insert(row.id);
        }
        for(const auto& edge:projection.edges){
            if(edge.to==bus)linked.insert(edge.from);
            if(edge.enabled)successors[edge.from].push_back(edge.to);
        }
        std::unordered_set<std::uint64_t> feedback{bus};
        std::vector<std::uint64_t> visit{bus};
        while(!visit.empty()){
            const auto id=visit.back();visit.pop_back();
            const auto next=successors.find(id);
            if(next!=successors.end())for(const auto to:next->second)if(feedback.insert(to).second)visit.push_back(to);
        }
        for(const auto& row:projection.channels){
            if(row.id==bus||!row.known||(row.role!="INPUT"&&row.role!="GROUP"&&row.role!="FX_RETURN"))continue;
            links.emplace(row.id,linked.contains(row.id)?NavigatorLink::linked:
                feedback.contains(row.id)?NavigatorLink::feedback:
                projection.allows(row,"APPLY_WIRE_TRANSACTION")?NavigatorLink::choice:NavigatorLink::unavailable);
        }
        return links;
    }
    RoutingNavigatorView navigatorView(bool withRoutes=false,std::uint64_t from=0,std::uint64_t bus=0)const{
        RoutingNavigatorView result;
        result.scope={projection.epoch,projection.workspace,projection.logicalToken};
        if(withRoutes||from||bus){result.revision=projection.revision;result.roster=projection.roster;result.ready=wireReady();}
        result.connectionSource=bus?0:from;result.connectionBus=bus;
        const auto links=bus?navigatorBusSources(bus):navigatorLinks(from);
        if(!projection.admitted&&!projection.logicalOnly)return result;
        std::size_t ordinal=0,visible=0;
        const auto cap=capacity();
        for(const auto& row:projection.channels){
            if(row.id==projection.main)continue;
            ++ordinal;
            const bool included=includedInBank(row);
            const auto bank=included?juce::String("Bank ")+juce::String(int(visible/cap+1)):juce::String("Hidden");
            if(included)++visible;
            if(row.known){
                const auto link=links.find(row.id);
                result.rows.push_back({row.id,row.name,row.role,"CH"+juce::String(int(ordinal)).paddedLeft('0',2),bank,
                    projection.allows(row,"APPLY_WIRE_TRANSACTION"),link==links.end()?NavigatorLink::unavailable:link->second});
            }
        }
        if(withRoutes||bus){
            std::unordered_map<std::uint64_t,const ChannelView*> byId;
            byId.reserve(projection.channels.size());
            for(const auto& row:projection.channels)if(row.known)byId.emplace(row.id,&row);
            result.routes.reserve(projection.edges.size());
            for(const auto& edge:projection.edges){
                const auto from=byId.find(edge.from),to=byId.find(edge.to);
                if(!edge.enabled||(bus&&edge.to!=bus)||from==byId.end()||to==byId.end())continue;
                const auto& owner=*from->second;
                const auto tapOp=MixerIntentGate::projectedOp(projection,"WIRE_TAP");
                result.routes.push_back({edge.id,edge.from,edge.to,owner.name,to->second->name,edge.tap,
                    edge.gain,edge.primary,edge.sendEnabled,!edge.primary&&edge.to!=projection.main&&projection.allows(owner,"SET_WIRE_GAIN"),
                    !edge.primary&&projection.allows(owner,tapOp),!edge.primary&&projection.allows(owner,"SET_SEND_ENABLED")});
            }
        }
        return result;
    }
    bool connectNavigatorRoute(const RoutingNavigatorScope& scope,std::uint64_t revision,std::uint64_t roster,
                               std::uint64_t from,std::uint64_t to,bool primary,bool pre=false){
        if(!wireReady()||revision!=projection.revision||roster!=projection.roster||
           scope!=RoutingNavigatorScope{projection.epoch,projection.workspace,projection.logicalToken})return false;
        const auto links=navigatorLinks(from);
        const auto target=links.find(to);
        if(target==links.end()||(pre&&(primary||target->second!=NavigatorLink::choice))||
           (target->second!=NavigatorLink::choice&&(primary||target->second!=NavigatorLink::send)))return false;
        send(from,primary?"WIRE_ROUTE_ONLY":pre?"WIRE_CONNECT_PRE":"WIRE_CONNECT",decimalText(to),0);
        return true;
    }
    bool editNavigatorRoute(const RoutingNavigatorScope& scope,std::uint64_t revision,std::uint64_t roster,
                            const NavigatorRouteRow& expected,NavigatorRouteEdit edit,double db){
        if(!wireReady()||revision!=projection.revision||roster!=projection.roster||
           scope!=RoutingNavigatorScope{projection.epoch,projection.workspace,projection.logicalToken})return false;
        const auto e=std::find_if(projection.edges.begin(),projection.edges.end(),[&](const auto& x){
            return x.enabled&&!x.primary&&x.id==expected.edge&&x.from==expected.source&&x.to==expected.destination;
        });
        if(e==projection.edges.end()||expected.primary||e->tap!=expected.tap||
           e->sendEnabled!=expected.on||std::abs(e->gain-expected.gain)>1.e-7)return false;
        const auto* owner=projection.find(e->from);if(!owner)return false;
        if(edit==NavigatorRouteEdit::level){
            if(!projection.allows(*owner,"SET_WIRE_GAIN")||e->to==projection.main||
               !std::isfinite(db)||db< -60.||db>6.||std::abs(expected.levelDb()-db)<.01)return false;
            send(e->from,"SET_WIRE_GAIN",db,e->id);
        }else if(edit==NavigatorRouteEdit::power){
            if(!projection.allows(*owner,"SET_SEND_ENABLED"))return false;
            send(e->from,"SET_SEND_ENABLED",!e->sendEnabled,e->id);
        }else{
            if(!projection.allows(*owner,MixerIntentGate::projectedOp(projection,edit==NavigatorRouteEdit::tap?"WIRE_TAP":"WIRE_REMOVE")))return false;
            if(edit==NavigatorRouteEdit::tap)send(e->from,"WIRE_TAP",e->tap=="PRE_FADER"?"POST_FADER":"PRE_FADER",e->id);
            else send(e->from,"WIRE_REMOVE",{},e->id);
        }
        return true;
    }
    bool jumpNavigator(const RoutingNavigatorScope& expected,std::uint64_t id){
        if(expected!=RoutingNavigatorScope{projection.epoch,projection.workspace,projection.logicalToken}||
           (!projection.admitted&&!projection.logicalOnly))return false;
        const auto* room=projection.find(id);
        if(!room||!room->known||id==projection.main)return false;
        const bool reveal=!includedInBank(*room);
        if(reveal){channelFilter=ChannelFilter::all;filter.setButtonText(filterLabels[0]);}
        std::size_t ordinal=0;
        for(const auto& row:projection.channels){
            if(row.id==id)break;
            if(includedInBank(row))++ordinal;
        }
        const auto destination=ordinal/capacity();
        if(destination!=page||reveal){
            // Unlike an OUT click, Jump leaves the source, selected EdgeId,
            // SOF, in-flight scalar intentions and the audio graph intact.
            page=destination;layoutDirty=true;rebind();
        }
        return true;
    }
    void openRoutingCell(std::uint64_t id,int column,juce::Component& anchor){
        if(!routingReady()||!isShowing()||!anchor.isShowing()||!projection.find(id))return;
        if(column==2)showPhysicalMenu(id,false,&anchor);
        else if(column==3)showOutMenu(id,&anchor);
        else if(column==4)showPhysicalMenu(id,true,&anchor);
    }

    // The same control-thread worker as WebView supplies names and receipts.
    // A late list cannot attach to a recycled bank strip or changed I/O graph.
    void receiveApplicationInput(const char* event,const juce::var& payload){
        const auto request=payload.getProperty("requestId",{}).toString();
        if(request.isEmpty()||request!=applicationInputRequest)return;
        applicationInputRequest.clear();
        auto picker=std::exchange(applicationPicker,std::nullopt);
        if(juce::String(event)=="arMixApplicationInputResult"){
            const bool ok=bool(payload.getProperty("ok",false));
            showApplicationInputStatus(ok?"":payload.getProperty("message","Application audio could not be changed.").toString());
            return;
        }
        if(!picker||!applicationPickerCurrent(*picker)){
            showApplicationInputStatus("Routing changed. Open IN and choose again.");return;
        }
        const auto lease=payload.getProperty("lease",{}).toString();
        const auto names=payload.getProperty("labels",{});
        const auto* labels=names.getArray();
        if(lease.isEmpty()||!labels||labels->isEmpty()){
            showApplicationInputStatus("No running application found. Start one and reopen IN.");return;
        }
        showApplicationInputStatus("");
        auto menu=makeStripRouteSvgMenu();
        menu.addSectionHeader("From Application");
        for(int i=0;i<labels->size();++i){
            const auto label=(*labels)[i].toString();
            if(label.isNotEmpty())menu.addItem(i+1,label);
        }
        const int count=labels->size();
        const auto bounds=picker->strip?picker->strip->routeMenuBounds(0):picker->anchor->getScreenBounds();
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(picker->anchor.getComponent())
            .withTargetScreenArea(bounds).withMinimumWidth(bounds.getWidth()),
            [safe=juce::Component::SafePointer<NativeMixerBank>(this),target=*picker,lease,count](int choice){
                if(!safe||choice<1||choice>count)return;
                if(!safe->applicationPickerCurrent(target)){
                    safe->showApplicationInputStatus("Routing changed. Open IN and choose again.");return;
                }
                safe->sendApplicationInput(target,"applicationInputSelect",lease,choice-1);
            });
    }

    void setViewportSize(int width, int height, int scrollbarWidth,
                         std::optional<std::size_t> requestedCapacity={},
                         NativeSoundPadStrip* requestedPad=nullptr,
                         int requestedCommandHeight=workflowRibbonHeight) {
        const auto previousViewportHeight = viewportHeight;
        const auto previousCommandHeight=commandHeight;
        commandHeight=std::max(1,requestedCommandHeight);
        const bool capacityChanged=viewportBankCapacity!=requestedCapacity||soundPad!=requestedPad;
        if(requestedPad!=soundPad){
            if(soundPad){
                soundPad->onSelect={};soundPad->setVisualSelected(false);removeChildComponent(soundPad);
            }
            soundPadSelected=false;
            soundPad=requestedPad;
            if(soundPad){
                soundPad->onSelect=[safe=juce::Component::SafePointer<NativeMixerBank>(this)]{if(safe)safe->selectSoundPad();};
                addChildComponent(*soundPad);
            }
        }
        viewportHeight = height;
        viewportBankCapacity=requestedCapacity;
        const int contentHeight = std::max(height, int(std::ceil(targetLayout().extent())) + chromeHeight());
        const int contentWidth = std::max(0, width - (contentHeight > height ? scrollbarWidth : 0));
        if (contentWidth != getWidth() || contentHeight != getHeight())
            setSize(contentWidth, contentHeight);
        else if (previousViewportHeight != viewportHeight || capacityChanged || previousCommandHeight!=commandHeight)
            resized();
    }
    std::function<void(FoldState)> onFoldChanged;
    static constexpr int workflowRibbonHeight=42;
    static constexpr int statusHeight=mixerStatusBarHeight;
    int stripDeckTop()const noexcept{return commandHeight;}
    std::function<void()> onStatusChanged,onOpenAudioIo;
    std::function<void(NativeMixerStrip&)> onPickMainOutput,onPickMonitorOutput,onPickStripInput;
    std::function<void(std::uint64_t,int,juce::String)> onActivateStripInput;
    std::function<void(std::uint64_t,juce::String)> onPickStripCaptureDevice;
    void useExternalFooter(){externalFooter=true;}
    std::function<void()> onMidiTool,onSoundPadTool;
    void setMidiIndicatorReady(bool ready){
        auto& state=midiRibbon.getProperties();
        if(bool(state.getWithDefault("armixMidiReady",false))==ready)return;
        state.set("armixMidiReady",ready);
        midiRibbon.setTitle(juce::String::fromUTF8(ready?"Open MIDI Manager · input ready":"Open MIDI Manager"));
        midiRibbon.repaint();
    }
    juce::Viewport& mixerRibbonViewport() noexcept{return ribbonViewport;}
    std::function<void()> onMixerRibbonBadgeChanged;
    void layoutHostedMixerRibbon(int width,int trailingInset){
        if(hostedRibbonWidth==width&&mixerRibbonTrailingInset==trailingInset)return;
        hostedRibbonWidth=width;
        mixerRibbonTrailingInset=trailingInset;
        layoutMixerCommands();
    }
    void setMixerRibbonTrailingInset(int pixels){
        const int next=std::max(0,pixels);
        if(next==mixerRibbonTrailingInset)return;
        mixerRibbonTrailingInset=next;
        layoutMixerCommands();
    }
    void setMixerRibbonVisible(bool visible){
        if(mixerRibbonVisible==visible)return;
        mixerRibbonVisible=visible;
        layoutMixerCommands();
        repaint(0,0,getWidth(),commandHeight);
    }
    void closeFxManager(){if(fxManager)fxManager->hide();managerTarget.reset();}
    void toggleFxManager(){
        if(fxManager&&fxManager->ready())closeFxManager();
        else openFxManager();
    }
    std::function<void(bool,bool,bool)> onRoutingState;
    std::function<void(std::size_t,bool)> onGroupSelectionState;
    void pickGroupMember(std::uint64_t id,juce::ModifierKeys mods){
        const bool toggle=mods.isCommandDown();
        const auto eligible=[&](const ChannelView& row){
            return row.known&&includedInBank(row)&&
                   (row.role=="INPUT"||row.role=="GROUP"||row.role=="FX_RETURN");
        };
        const auto* anchor=projection.find(groupAnchor);
        const auto* target=projection.find(id);
        if(mods.isShiftDown()&&anchor&&target&&eligible(*anchor)&&eligible(*target)){
            auto* first=std::min(anchor,target);
            auto* last=std::max(anchor,target);
            if(!toggle)groupMembers.clear();
            for(auto* row=first;row<=last;++row)
                if(eligible(*row)&&(!toggle||std::find(groupMembers.begin(),groupMembers.end(),row->id)==groupMembers.end()))
                    groupMembers.push_back(row->id);
        }else{
            if(!toggle)groupMembers.clear();
            if(target&&eligible(*target)){
                const auto member=std::find(groupMembers.begin(),groupMembers.end(),id);
                if(member==groupMembers.end())groupMembers.push_back(id);
                else groupMembers.erase(member);
                groupAnchor=id;
            }else if(!toggle)groupAnchor=0;
        }
        syncGroupSelection();
    }
    std::optional<GroupSelectionIntent> groupSelection()const{
        if(groupMembers.size()<2||!stripCreationAvailable(MixerStripKind::group,now()))return {};
        GroupSelectionIntent next{projection.epoch,projection.workspace,projection.revision,projection.roster,
            projection.logicalToken,groupMembers,{}};
        for(const auto id:groupMembers){
            if(!MixerIntentGate::canGroupMember(projection,id))return {};
            const auto* row=projection.find(id);
            const auto ordinal=std::count_if(projection.channels.data(),row,[this](const auto& c){return c.id!=projection.main;})+1;
            next.labels.add("CH"+juce::String(int(ordinal)).paddedLeft('0',2)+juce::String::fromUTF8(" · ")+row->name+juce::String::fromUTF8(" · ")+row->role);
        }
        return next;
    }
    bool createSelectedGroup(const GroupSelectionIntent& expected){
        const auto current=groupSelection();
        if(!current||*current!=expected)return false;
        return requestStripCreation(MixerStripKind::group,expected.ids);
    }
    void createWorkflowStrip(MixerStripKind kind){
        requestStripCreation(kind,{});
    }
    void setWorkflowGlobalFxFace(juce::Button& face){
        workflowGlobalFx=&face;
        bindGlobalFxFace(face);
        syncGlobalFx();
    }
    void openFxManager(std::uint64_t pinnedChannel=0){
        if(!isShowing()||!readFxCatalog||!onIntent)return;
        if(!fxManager){
            auto* top=getTopLevelComponent();
            if(!top||!top->getPeer())return;
            int width=1000,height=620;
            if(const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForRect(top->getScreenBounds()))
            {
                width=juce::jlimit(550,1000,display->userArea.getWidth()-24);
                height=juce::jlimit(350,620,display->userArea.getHeight()-24);
            }
            fxManager=std::make_unique<NativeAuxiliaryWindow<NativeFxManager>>(*top,"Plugin Manager",art,width,height);
            fxManager->panel.setRemoteCatalogueMode(remoteSessionMode);
            fxManager->panel.onShortcut=[this]{closeFxManager();};
            fxManager->panel.setLoadHandler([this](juce::String key){loadFxFromManager(std::move(key));});
            fxManager->onHidden=[this]{managerTarget.reset();};
            fxManager->panel.read=[this]{return readFxCatalog?readFxCatalog(true):juce::var{};};
            fxManager->panel.dispatch=[this](juce::var command){if(onIntent&&isShowing())onIntent(std::move(command));};
        }
        dismissFxPicker();
        managerTarget=FxManagerTarget::pin(projection,pinnedChannel?pinnedChannel:selection);
        // Populate the retained panel before making its HWND visible.
        fxManager->panel.accept(readFxCatalog(false));
        if(fxManager->present()){
            syncFxManagerInsert();
            fxManager->panel.focusSearch();
        }else managerTarget.reset();
    }
    void showWireRibbon(bool enable){auto s=fold;s.wire=enable;setFold(s);}
    bool sendsOnFadersActive()const noexcept{return sof!=0;}
    void toggleSendsOnFaders(juce::Component* anchor){
        if(sof){setSendsOnFaders(0);return;}
        if(const auto destination=selectedSendDestination()){setSendsOnFaders(destination);return;}
        showSofDestinations(anchor);
    }
    void showSofDestinations(juce::Component* anchor){
        if(!anchor||!hasSofWorkspace())return;
        auto menu=makeMixerSvgMenu();
        menu.addSectionHeader("Send mix");
        std::vector<std::uint64_t> destinations;
        for(const auto& row:projection.channels)
            if(canTargetSendMix(row)){
                destinations.push_back(row.id);
                menu.addItem(int(destinations.size()),row.name,true,row.id==sof);
            }
        constexpr int addAux=10000;
        if(destinations.empty())menu.addItem(addAux,"+ Add AUX bus",stripCreationAvailable(MixerStripKind::aux,now()));
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor),
            [safe=juce::Component::SafePointer<NativeMixerBank>(this),context=scalarContext(),
             token=projection.logicalToken,destinations=std::move(destinations)](int item){
                if(!safe||item<=0||!safe->hasSofWorkspace()||safe->projection.logicalToken!=token||
                   !(safe->scalarContext()==context))return;
                if(item==addAux){safe->createWorkflowStrip(MixerStripKind::aux);return;}
                if(std::size_t(item)>destinations.size())return;
                const auto id=destinations[std::size_t(item-1)];
                if(const auto* row=safe->projection.find(id);row&&safe->canTargetSendMix(*row))
                    safe->setSendsOnFaders(id);
            });
    }
    void setHostStatus(juce::String status){
        if(status!=hostStatus){hostStatus=std::move(status);repaintStatus();}
    }

    void setFold(FoldState s,bool animate=true){
        if (s == fold) return;
        cancelFxDrag();
        cancelWireDraft();dismissWireBusChoice();
        queue.dropUnfinished();
        layoutDirty = true;
        fold = s;
        updateProcessingViewFace();
        const auto time = now();
        motion.retarget(targetLayout(), time, animate && isShowing());
        applyLayout(motion.at(time));
        if (motion.active(time)) startTimerHz(60);
        else stopTimer();
        if (onFoldChanged) onFoldChanged(fold);
    }
    void resized()override{
        cancelFxDrag();
        cancelWireDraft();dismissWireBusChoice();layoutDirty=true;
        const auto message=workspaceMessageBounds();
        recoveryIo.setBounds(message.getX(),message.getY()+100,std::min(116,message.getWidth()),28);
        layoutMixerCommands();
        motion.retarget(targetLayout(),now(),false);stopTimer();rebind();
    }
    void paint(juce::Graphics& g)override{
        art.drawChassisMaterial(g,getLocalBounds());
        auto bar=getLocalBounds().removeFromTop(commandHeight);
        const bool ownsRibbon=ribbonViewport.getParentComponent()==this;
        if(ownsRibbon)armix::ribbon_glass::drawDesktopRibbon(g,bar);
        const auto& l=paintedLayout;
        for(auto r:{Row::identity,Row::pan,Row::keys,Row::fader,Row::footer}){
            const int y=commandHeight+int(std::round(l.top(r))),h=int(std::round(l.top(static_cast<Row>(std::size_t(r)+1))))-int(std::round(l.top(r)));
            juce::Rectangle<int> cell(0,y,27,h);if(cell.isEmpty())continue;
            drawSectionRailFace(g,art,cell);
            g.setColour(juce::Colour(art.silverSkin()?0xff293032:0xffc7d0d5));
            // Shapes, not locale/encoding-dependent narrow string literals.
            const auto marker=cell.toFloat().withSizeKeepingCentre(6.f,6.f);
            if(r==Row::pan)g.drawEllipse(marker,1.2f);
            else if(r==Row::footer)g.fillRect(marker);
            else {
                g.setFont(juce::FontOptions(10.f,juce::Font::bold));
                g.drawText(r==Row::identity?"CH":r==Row::keys?"MSC":"dB",cell,juce::Justification::centred);
            }
        }
        // No synthetic strips or fictitious meters while the producer has
        // not admitted a workspace. Keep the user oriented, including on
        // an audio-free startup probe or first-run device recovery.
        if(strips.empty()){
            auto message=workspaceMessageBounds();
            auto title=message.removeFromTop(28);
            g.setColour(juce::Colour(art.silverSkin()?0xff22343d:0xffc5d5df));g.setFont(juce::FontOptions(16.f,juce::Font::bold));
            g.drawFittedText("Waiting for mixer workspace",title,juce::Justification::centredLeft,1);
            g.setFont(juce::FontOptions(12.f));g.setColour(juce::Colour(art.silverSkin()?0xff334851:0xffa5b9c3));
            if(onOpenAudioIo){
                g.drawFittedText("Open Audio I/O to check the device.",message.removeFromTop(25),juce::Justification::centredLeft,1);
                g.drawFittedText("To restore a saved mixer, use Open mixer in the menu.",message.removeFromTop(25),juce::Justification::centredLeft,2);
            }
        }
        if(ownsRibbon)drawMixerRibbonBadge(g,bar);
        if(!externalFooter)drawStatusFooter(g,getLocalBounds().removeFromBottom(statusHeight));
    }
    void drawMixerRibbonBadge(juce::Graphics& g,juce::Rectangle<int> bar)const{
        if(!mixerRibbonVisible||bar.getWidth()<1200)return;
        auto badge=bar.removeFromRight(132).withTrimmedRight(38).reduced(4,0);
        g.setFont(juce::FontOptions(11.f));
        g.setColour(juce::Colour(sof?0xffd8b981:0xffa8c3d0));
        auto icon=badge.removeFromLeft(14).withSizeKeepingCentre(12,12);
        for(int i=2;i<=10;i+=4)g.drawVerticalLine(icon.getX()+i,float(icon.getY()+2),float(icon.getBottom()-2));
        const auto* mix=projection.find(sof);
        g.drawFittedText(mix?"SOF: "+mix->name:juce::String("MAIN MIX"),badge.withTrimmedLeft(3),juce::Justification::centredLeft,1,.85f);
    }
    // Reuse the WebView's existing 1Hz host sample. No new timer,
    // engine query or synthetic defaults for unknown readings.
    void setFooterHealth(const juce::var& sample){
        if(!sample.getProperty("footerHealthSequence",{}).isInt())return;
        const auto read=[&](const char* key){return finiteNumber(sample.getProperty(key,{}));};
        const auto frames=[&](const char* key)->std::optional<double>{
            const auto n=read(key);return n&&*n>=0&&*n<=4294967295.&&std::floor(*n)==*n?n:std::nullopt;
        };
        const bool direct=sample.getProperty("connected",{})==juce::var(true)&&
            sample.getProperty("directRouteAuthorized",{})==juce::var(true)&&
            sample.getProperty("adaptiveClockActive",{})==juce::var(false);
        const auto rate=read("rate"),in=frames("driverReportedInputLatencyFrames"),
            out=frames("driverReportedOutputLatencyFrames"),fx=frames("latencySamples");
        const auto period=read("periodUs"),callback=read("callbackDurationUs");
        const auto cpu=read("footerProcessCpuPercent"),ram=frames("footerProcessWorkingSetMiB");
        const auto latency=direct&&rate&&*rate>0&&in&&out&&fx?
            "LAT ~"+juce::String(1000.*(*in+*out+*fx)/ *rate,1)+" ms":juce::String{};
        const auto rt=direct&&period&&*period>0&&callback&&*callback>=0?
            "RT last "+juce::String(juce::roundToInt(std::min(999.,100.* *callback/ *period)))+"%":juce::String{};
        const auto cpuText=cpu&&*cpu>=0&&*cpu<=100?"CPU App "+juce::String(*cpu,1)+"%":juce::String{};
        const auto ramText=ram?"RAM "+juce::String(static_cast<juce::int64>(*ram))+" MiB":juce::String{};
        if(footerLatency!=latency||footerRt!=rt||footerCpu!=cpuText||footerRam!=ramText){
            footerLatency=latency;footerRt=rt;footerCpu=cpuText;footerRam=ramText;repaintStatus();
        }
    }
    void drawStatusFooter(juce::Graphics& g,juce::Rectangle<int> footer,
                          const juce::String& buildIdentity={})const{
        const auto controlStatus=gate.status=="NATIVE_WIRE_FEEDBACK_CYCLE"
            ?juce::String("WIRE would create feedback. Check existing routes and FX sidechain sources.")
            :gate.status;
        juce::StringArray parts;
        const auto append=[&parts](const juce::String& message,const juce::String& prefix={}){
            // These are idle/unmounted command latches, not PCM or FX health.
            if(message.isEmpty()||message=="Unavailable"||message=="Accepted"||
               message=="Ready"||message=="FX editor opened")return;
            parts.addIfNotAlreadyThere(prefix+message);
        };
        if(const auto* mix=projection.find(sof))parts.add("Sends to "+mix->name);
        if(hostStatus.isNotEmpty())parts.add(hostStatus);
        if(projection.admitted){
            append(physical.status);append(controlStatus);
            append(rackGate.status,"FX action: ");append(editor.status);
        }else if(projection.logicalOnly)parts.add(projection.logicalToken.isNotEmpty()?
            "Offline workspace - editable":"Offline workspace - read-only");
        else parts.add("Mixer controls syncing");
        append(fileGate.status);
        const auto detail=parts.joinIntoString("  |  ");
        g.setColour(juce::Colour(0xff292b2c));g.fillRect(footer);
        g.setColour(juce::Colour(0xff111111));g.drawHorizontalLine(footer.getY(),float(footer.getX()),float(footer.getRight()));
        footer=footer.reduced(11,0);
        static const auto statusFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(10.f,false,true);
        g.setFont(statusFont);
        const bool wideHealth=projection.admitted&&footer.getWidth()>=628;
        // The local executable identity has a dedicated right-aligned lane.
        // Keep it outside the scrolling/status text and shrink the detail first.
        if(buildIdentity.isNotEmpty()){
            const int width=juce::GlyphArrangement::getStringWidthInt(statusFont,buildIdentity)+12;
            if(footer.getWidth()>=width+106){
                auto identity=footer.removeFromRight(width);
                g.setColour(juce::Colour(0xffc1d6dc));
                g.drawText(buildIdentity,identity,juce::Justification::centredRight,false);
                footer.removeFromRight(8);
            }
        }
        if(wideHealth&&footer.getWidth()>=460){
            auto health=footer.removeFromRight(268);
            auto text=juce::StringArray{footerCpu.isNotEmpty()?footerCpu:juce::String::fromUTF8("CPU App \xe2\x80\x94"),
                                       footerRt.isNotEmpty()?footerRt:juce::String::fromUTF8("RT \xe2\x80\x94"),
                                       footerRam.isNotEmpty()?footerRam:juce::String::fromUTF8("RAM \xe2\x80\x94")}.joinIntoString("  |  ");
            g.setColour(juce::Colour(0xffa6bbc6));g.drawFittedText(text,health,juce::Justification::centredRight,1,.9f);
            const auto lat=footerLatency.isNotEmpty()?footerLatency:juce::String::fromUTF8("LAT \xe2\x80\x94");
            g.setColour(juce::Colour(0xff9ec8d0));g.drawText(lat,footer.removeFromLeft(92),juce::Justification::centredLeft);
        }else{
            auto guard=footer.removeFromRight(106);
            g.setColour(juce::Colour(projection.admitted?0xff9ec8d0:0xffd8b981));
            g.drawText(projection.admitted?"LIVE MIXER":"WORKSPACE",guard,juce::Justification::centredRight,true);
        }
        g.setColour(juce::Colour(0xff9aa0a2));
        g.drawFittedText(detail,footer.withTrimmedRight(13),juce::Justification::centredLeft,1,.85f);
    }
    void visibilityChanged()override{if(!isShowing()){dismissFxPicker();closeFxManager();cancelWireDraft();dismissWireBusChoice();stopTimer();gate.invalidate();rackGate.invalidate();pflGate.invalidate();fileGate.invalidate();editor.invalidate();globalFxIntent.invalidate();queue.clear();deferredLinked.clear();deferredStrip.reset();freshReceipt=freshDeferredStripReceipt=rackFreshReceipt=false;holdMissingPflFaces=false;}}
private:
    NativePanelLook panelLook;
    juce::TextButton recoveryIo{"Audio I/O"};
    juce::Rectangle<int> workspaceMessageBounds()const{
        return getLocalBounds().withTrimmedTop(commandHeight+44).withTrimmedLeft(28).reduced(20,0);
    }
    bool remoteSessionMode=false;
    HardwareArtwork art;MixerProjection projection;juce::var physicalSnapshot;PhysicalPatchIntent physical;PhysicalBusIntent busPatch;GlobalFxIntent globalFxIntent;LogicalIoIntent logicalIo;MixerIntentGate gate,rackGate,pflGate;FxRackFileIntent fileGate;FxEditorIntent editor;bool copiedFxReady=false;
    juce::Component::SafePointer<juce::CallOutBox> fxPicker;
    std::unique_ptr<NativeAuxiliaryWindow<NativeFxManager>> fxManager;
    void dismissFxPicker(){if(fxPicker)fxPicker->dismiss();fxPicker=nullptr;}ScalarGestureQueue queue;
    int commandHeight=workflowRibbonHeight;
    bool mixerRibbonVisible=true;
    int mixerRibbonTrailingInset=0;
    bool externalFooter=false;
    int chromeHeight()const{return commandHeight+(externalFooter?0:statusHeight);}
    void repaintStatus(){
        if(externalFooter){if(onStatusChanged)onStatusChanged();}
        else repaint(0,getHeight()-statusHeight,getWidth(),statusHeight);
    }
    std::optional<int> viewportHeight;
    std::optional<std::size_t> viewportBankCapacity;
    NativeSoundPadStrip* soundPad=nullptr; // owned by the host
    Layout targetLayout() const noexcept {
        const auto height = viewportHeight.value_or(getHeight());
        return solveLayout(std::max(0, height - chromeHeight()), fold, height+(externalFooter?statusHeight:0) < 800);
    }
    bool freshReceipt=false,freshDeferredStripReceipt=false,rackFreshReceipt=false,layoutDirty=true,wireProjectionDirty=false;
    bool holdMissingPflFaces=false;
    double lastDispatch=-1000,lastSnapshot=-1000;
    Layout paintedLayout;FoldState paintedFold;
    juce::String paintedStatus,hostStatus,footerLatency,footerRt,footerCpu,footerRam,trackDeleteRequest;
    bool paintedEmpty=true;
    std::vector<std::unique_ptr<NativeMixerStrip>> strips;NativeWireLayer layer;
public: // Shared ribbon hardware face for the host workflow lane.
    class ScrollRibbonButton : public juce::TextButton {
    public:
        using juce::TextButton::TextButton;
        void focusGained(FocusChangeType cause) override {
            juce::TextButton::focusGained(cause);
            auto* v=findParentComponentOfClass<juce::Viewport>();
            if(!v||v->getViewedComponent()!=getParentComponent())return;
            const auto visible=v->getViewArea();
            const auto b=getBounds();
            if(b.getX()<visible.getX())v->setViewPosition(b.getX(),0);
            else if(b.getRight()>visible.getRight())v->setViewPosition(b.getRight()-visible.getWidth(),0);
        }
    };
    class RibbonCommand final : public ScrollRibbonButton {
    public:
        enum class Glyph { back,forward,disclosure,sof,plugins,power,midi };
        RibbonCommand(const juce::String& caption,Glyph icon):ScrollRibbonButton(caption),glyph(icon){
            auto& props=getProperties();
            if(glyph==Glyph::back||glyph==Glyph::forward)props.set("armixIconOnly",true);
            if(glyph==Glyph::sof||glyph==Glyph::plugins)props.set("armixRibbonIconLeading",true);
            if(glyph==Glyph::power)props.set("armixRibbonIconTrailing",true);
            if(glyph==Glyph::midi)props.set("armixMidiIndicator",true);
        }
    private:
        const Glyph glyph;
        static std::unique_ptr<juce::Drawable> readIcon(const char* bytes,int size){
            auto xml=juce::parseXML(juce::String::fromUTF8(bytes,size));
            return xml?juce::Drawable::createFromSVG(*xml):nullptr;
        }
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            // Use the same hardware face, but lay out its glyph and text as
            // one cluster. Default TextButton text would paint a second time.
            getLookAndFeel().drawButtonBackground(g,*this,
                findColour(getToggleState()?juce::TextButton::buttonOnColourId:juce::TextButton::buttonColourId),hover,down);
            const auto kind=NativePanelLook::desktopKind(*this);
            const auto travel=float(armix::ribbon_glass::desktopKeyTravel(kind,isEnabled(),down));
            const float centreY=(getHeight()-2.f)*.5f+travel;
            const auto draw=[&](const std::unique_ptr<juce::Drawable>& icon,float x,float size,float opacity=1.f){
                // Keep the authored SVG viewport; fitting tight ink would enlarge the glyph.
                if(icon)icon->drawAt(g,x,centreY-size*.5f,opacity*(isEnabled()?1.f:.42f));
            };
            using namespace NativeMixerArtworkBinary;
            if(glyph==Glyph::back||glyph==Glyph::forward){
                static const auto left=readIcon(bank_prev_svg,bank_prev_svgSize);
                static const auto right=readIcon(bank_next_svg,bank_next_svgSize);
                draw(glyph==Glyph::back?left:right,(getWidth()-18.f)*.5f,18.f);
                return;
            }
            static const auto font=armix::ui::EmbeddedInterLookAndFeel::mixerHeaderCaption();
            const auto& caption=getButtonText();
            if(measuredCaption!=caption){
                measuredCaption=caption;
                // Fractional side bearings get room on both edges.
                measuredWidth=std::ceil(juce::TextLayout::getStringWidth(font,caption))+2.f;
            }
            const auto ink=juce::Colour(!isEnabled()?0xff788893:
                NativePanelLook::accent(*this)?0xffb5edfa:0xffe0edf1);
            const auto captionAt=[&](float x,float width){
                g.setColour(ink);g.setFont(font);
                const auto text=juce::Rectangle<float>(x,centreY-8.f,width,16.f).toNearestInt();
                g.drawFittedText(caption,text,juce::Justification::centred,1,.75f);
            };
            if(glyph==Glyph::disclosure){
                static const auto icon=readIcon(disclosure_svg,disclosure_svgSize);
                const bool figma=kind==armix::ribbon_glass::DesktopKey::figmaDropdown;
                captionAt(float(mixerRibbonCaptionInset),float(std::max(0,getWidth()-36)));
                draw(icon,float(getWidth()-(figma?21:18)),6.f);
                return;
            }
            const float iconWidth=glyph==Glyph::midi?5.f:glyph==Glyph::plugins?16.f:14.f;
            const auto layout=mixerRibbonInlineLayout(float(getWidth()),measuredWidth,iconWidth,5.f,glyph==Glyph::power);
            captionAt(layout.captionX,layout.captionWidth);
            if(glyph==Glyph::sof){
                static const auto icon=readIcon(ribbon_sof_svg,ribbon_sof_svgSize);
                draw(icon,layout.iconX,iconWidth,.9f);
            }else if(glyph==Glyph::plugins){
                static const auto icon=readIcon(ribbon_plugins_svg,ribbon_plugins_svgSize);
                draw(icon,layout.iconX,iconWidth);
            }else if(glyph==Glyph::midi){
                const bool ready=bool(getProperties().getWithDefault("armixMidiReady",false));
                g.setColour(juce::Colour(ready?0xff70c99a:0xff74848c));
                g.fillEllipse(layout.iconX,centreY-iconWidth*.5f,iconWidth,iconWidth);
            }else if(glyph==Glyph::power){
                static const auto icon=readIcon(ribbon_power_svg,ribbon_power_svgSize);
                draw(icon,layout.iconX,iconWidth,getToggleState()?1.f:.72f);
            }
        }
        juce::String measuredCaption;
        float measuredWidth=0.f;
    };
private:
    RibbonCommand prev{"<",RibbonCommand::Glyph::back},bankSelect{"CH",RibbonCommand::Glyph::disclosure},
        next{">",RibbonCommand::Glyph::forward},filter{"All",RibbonCommand::Glyph::disclosure};
    ScrollRibbonButton fx{"FX RACK"},gain{"GAIN"},addAudio{"+ Audio Track"};
    RibbonCommand globalPower{"FX",RibbonCommand::Glyph::power};
    struct RibbonContent final : juce::Component {
        juce::Rectangle<float> segment;
        void paint(juce::Graphics& g) override {
            if(segment.isEmpty())return;
            g.setColour(juce::Colour(0x80000000));
            g.fillRoundedRectangle(segment.translated(0.f,1.f),15.f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1a2933),segment.getTopLeft(),
                juce::Colour(0xff101c24),segment.getBottomLeft(),false));
            g.fillRoundedRectangle(segment,15.f);
            g.setColour(juce::Colour(0x706d8998));
            g.drawRoundedRectangle(segment.reduced(.5f),14.5f,1.f);
        }
    } ribbonContent;
    juce::Viewport ribbonViewport;
    std::optional<int> hostedRibbonWidth;
    std::uint64_t paintedSofBadge=0;
    RibbonCommand sofRibbon{"SOF",RibbonCommand::Glyph::sof},
        pluginRibbon{juce::String::fromUTF8("Plugins \xc2\xb7 F8"),RibbonCommand::Glyph::plugins},
        midiRibbon{"MIDI",RibbonCommand::Glyph::midi};
    ScrollRibbonButton padRibbon{"SoundPad"};
    std::array<juce::TextButton*,12> mixerCommands(){
        return {&prev,&bankSelect,&next,&gain,&fx,&globalPower,&sofRibbon,&filter,&addAudio,&pluginRibbon,&midiRibbon,&padRibbon};
    }
    void updateProcessingViewFace(){
        railEffects.setGainMode(!sof&&fold.view==ProcessingView::gain);
        gain.setButtonText(sof?"BUS":"GAIN");
        fx.setButtonText(sof?"MAIN MIX":"FX RACK");
        panelTab(fx,!sof&&fold.view==ProcessingView::effects);
        panelTab(gain,sof||fold.view==ProcessingView::gain);
        sofRibbon.setToggleState(sof!=0,juce::dontSendNotification);
    }
    void layoutMixerCommands(){
        const auto width=hostedRibbonWidth.value_or(getWidth());
        const auto slots=mixerRibbonSlots(width);
        const bool desktop=mixerRibbonUsesFigmaDesktop(width);
        addAudio.setButtonText(desktop?"+ Audio Track":"+ Audio");
        pluginRibbon.setButtonText(desktop?juce::String::fromUTF8("Plugins \xc2\xb7 F8"):juce::String("Plugins"));
        midiRibbon.setExplicitFocusOrder(desktop?11:12);
        padRibbon.setExplicitFocusOrder(desktop?12:11);
        for(auto* b:{&bankSelect,&filter}){
            if(bool(b->getProperties().getWithDefault("armixRibbonFigmaDropdown",false))!=desktop){
                b->getProperties().set("armixRibbonFigmaDropdown",desktop);
                b->repaint();
            }
        }
        const auto viewportWidth=std::max(0,width-mixerRibbonTrailingInset);
        const auto contentWidth=mixerRibbonContentWidth(viewportWidth,width);
        const bool overflow=contentWidth>viewportWidth;
        ribbonViewport.setBounds(0,0,viewportWidth,workflowRibbonHeight);
        ribbonViewport.setVisible(mixerRibbonVisible);
        ribbonContent.setSize(contentWidth,workflowRibbonHeight-(overflow?6:0));
        const auto buttons=mixerCommands();
        for(std::size_t i=0;i<buttons.size();++i){
            const auto& b=slots[i];
            if(i<10)buttons[i]->setExplicitFocusOrder(static_cast<int>(i)+1);
            buttons[i]->setBounds(b.x,mixerRibbonButtonY(i),b.width,mixerRibbonButtonHeight(i));
            buttons[i]->setVisible(mixerRibbonVisible);
        }
        ribbonContent.segment={float(slots[3].x-3),float(mixerRibbonButtonY(3)-3),
            float(slots[4].x+slots[4].width-slots[3].x+6),float(mixerRibbonControlHeight+6)};
        ribbonContent.repaint();
        if(!overflow)ribbonViewport.setViewPosition(0,0);
    }
    juce::Component::SafePointer<juce::Button> workflowGlobalFx;
    void bindGlobalFxFace(juce::Button& face){
        face.getProperties().set("armixV6Green",true);
        face.setTitle("Global FX A/B");
        face.setTooltip("Bypass or restore all effects without changing individual FX switches");
        face.setToggleable(true);face.setClickingTogglesState(false);
        face.onClick=[safe=juce::Component::SafePointer<NativeMixerBank>(this)]{
            if(safe)safe->requestGlobalFxToggle();
        };
    }
    void requestGlobalFxToggle(){
        const auto t=now();
        if(!onIntent||t-lastSnapshot>2500)return;
        const auto request=globalFxIntent.begin(projection,t);
        if(request.isObject()){syncGlobalFx();auto callback=onIntent;callback(request);}
    }
    void syncGlobalFx(){
        const bool enabled=!remoteSessionMode&&bool(onIntent)&&GlobalFxIntent::supports(projection)&&!globalFxIntent.pending;
        const auto sync=[&](juce::Button& face){
            face.setEnabled(enabled);
            if(!globalFxIntent.pending)
                face.setToggleState(projection.globalFxBypassed==false,juce::dontSendNotification);
        };
        sync(globalPower);
        if(workflowGlobalFx)sync(*workflowGlobalFx);
    }
    enum class ChannelFilter { all=0,audio,bus,fx,solo };
    ChannelFilter channelFilter=ChannelFilter::all;
    static constexpr std::array<const char*,5> filterLabels{"All","Audio","Buses","FX Returns","Solo"};
    bool includedInBank(const ChannelView& row)const{
        return row.role!="MAIN"&&(channelFilter==ChannelFilter::all||
             (channelFilter==ChannelFilter::audio&&row.role!="GROUP"&&row.role!="FX_RETURN")||
             (channelFilter==ChannelFilter::bus&&row.role=="GROUP")||
             (channelFilter==ChannelFilter::fx&&row.role=="FX_RETURN")||
             (channelFilter==ChannelFilter::solo&&row.solo));
    }
    SectionRailButton railRoute{art, Row::route, "Input/output section"};
    SectionRailButton railEffects{art, Row::effects, "FX rack or gain section"};
    SectionRailButton railWire{art, Row::wire, "Wire section"};
    FoldState fold;FoldMotion motion;std::size_t page=0,paintedCapacity=0;std::uint64_t selection=0,sof=0,selectedEdge=0;
    bool routingIdle()const{
        return onIntent&&!busPatch.pending&&!logicalIo.pending&&!physical.pending&&!gate.pending&&!freshReceipt&&
            !rackGate.pending&&!rackFreshReceipt&&!fileGate.pending&&!queue.size()&&now()-lastSnapshot<=2500;
    }
    static double now(){return juce::Time::getMillisecondCounterHiRes();}
    std::size_t capacity()const{return viewportBankCapacity.value_or(comfortBankCapacity(getWidth()));}
    std::size_t normalCount()const{return std::count_if(projection.channels.begin(),projection.channels.end(),[this](const auto& c){return includedInBank(c);});}
    static constexpr std::array<const char*,8> scalarNames{"SET_FADER","SET_PAN","SET_INPUT_GAIN","SET_WIRE_SUM_GAIN","SET_WIRE_GAIN","SET_MUTE","SET_SOLO","SET_INPUT_POLARITY"};
    static std::optional<ScalarOp> scalarOp(const juce::String& name){
        for(std::size_t i=0;i<scalarNames.size();++i)if(name==scalarNames[i])return static_cast<ScalarOp>(i);
        return {};
    }
    ScalarContext scalarContext()const{return {projection.epoch,projection.workspace,projection.roster};}
    bool faderPending(std::uint64_t channel)const{
        const auto* send=projection.sendToMix(channel,sof);
        if(sof&&channel!=sof&&channel!=projection.main&&!send)return false;
        const auto edge=send?send->id:0;
        if(queue.hasFinal(scalarContext(),{channel,edge,edge?ScalarOp::wireGain:ScalarOp::fader}))return true;
        const auto& pending=gate.pending;
        if(pending&&pending->op=="LINKED_SCALAR"){
            const auto* changes=pending->value.getArray();
            if(changes&&std::any_of(changes->begin(),changes->end(),[&](const auto& item){
                return item.getProperty("channel",{})==juce::var(decimalText(channel))&&
                    item.getProperty("edge",{})==juce::var(decimalText(edge))&&
                    item.getProperty("op",{})==juce::var(edge?"SET_WIRE_GAIN":"SET_FADER");
            }))return true;
        }
        return pending&&pending->channel==channel&&pending->edge==edge&&
            pending->op==(edge?"SET_WIRE_GAIN":"SET_FADER");
    }
    void dispatch(std::uint64_t id,const juce::String& op,juce::var value,std::uint64_t edge,bool openEditorAfterInsert=false){
        auto request=gate.begin(projection,id,op,std::move(value),now(),edge,openEditorAfterInsert);
        if(request.isObject()){lastDispatch=now();rebind();auto callback=onIntent;callback(request);}
        else{gate.status="Control not admitted";repaint(0,0,getWidth(),commandHeight);}
    }
    void drainScalar(){
        // A scalar may queue while an FX graph edit is in flight, but must
        // not dispatch against the old graph before its terminal readback.
        if(!onIntent||gate.pending||freshReceipt||rackGate.pending||rackFreshReceipt||fileGate.pending||
           physical.pending||logicalIo.pending||busPatch.pending||!projection.admitted||now()-lastSnapshot>2500)return;
        queue.retain(scalarContext());
        if(auto q=queue.take(now(),lastDispatch)){
            const auto op=q->target.op;
            const auto value=(op==ScalarOp::mute||op==ScalarOp::solo||op==ScalarOp::polarity)?juce::var(q->value!=0):juce::var(q->value);
            dispatch(q->target.channel,scalarNames[std::size_t(op)],value,q->target.edge);
        }
    }
    struct LinkedGesture {ScalarContext context;juce::String token,op;std::uint64_t anchor,edge,mix;juce::var value;std::vector<std::uint64_t> selected;};
    std::deque<LinkedGesture> deferredLinked;
    void drainLinked(){
        while(!deferredLinked.empty()){
            const auto& queued=deferredLinked.front();
            if(queued.token!=projection.logicalToken||
               (projection.logicalOnly?queued.context.workspace!=projection.workspace:queued.context!=scalarContext())){
                deferredLinked.pop_front();continue;
            }
            if(!routingIdle())return;
            auto gesture=std::move(deferredLinked.front());deferredLinked.pop_front();
            juce::Component::SafePointer<NativeMixerBank> safe(this);
            submitLinkedGesture(gesture);
            if(!safe||safe->gate.pending)return;
        }
    }
    // One linked gesture is prepared against one accepted ChannelId snapshot.
    // Unselected and non-compatible strips continue to use the original
    // low-latency scalar queue without any additional work.
    void sendStrip(std::uint64_t id,const juce::String& op,juce::var value,std::uint64_t edge,bool final){
        const auto kind=linkedScalarOp(op);
        if(!kind||groupMembers.size()<2||std::find(groupMembers.begin(),groupMembers.end(),id)==groupMembers.end()||
           (sof&&*kind==LinkedScalarOp::fader)||(!sof&&*kind==LinkedScalarOp::sendGain)){
            send(id,op,std::move(value),edge,final);return;
        }
        if(!final)return; // local pointer preview; one CONTROL operation on release
        if(deferredLinked.size()>=64){
            gate.status="Selected-channel queue full";repaintStatus();return;
        }
        deferredLinked.push_back({scalarContext(),projection.logicalToken,op,id,edge,sof,value,groupMembers});
        drainLinked();
    }
    void submitLinkedGesture(const LinkedGesture& g){
        const auto kind=linkedScalarOp(g.op);
        const auto n=g.value.isBool()?std::optional<double>(bool(g.value)?1.:0.):finiteNumber(g.value);
        if(!kind||!n)return;
        std::vector<LinkedScalarMember> members;members.reserve(g.selected.size());
        const auto include=[&](std::uint64_t channel){
            const auto* row=projection.find(channel);
            if(!row||!MixerIntentGate::canGroupMember(projection,channel)||!projection.allows(*row,g.op))return;
            std::uint64_t targetEdge=0;
            if(*kind==LinkedScalarOp::sendGain){
                const auto* own=projection.sendToMix(channel,g.mix);
                if(!own||(channel==g.anchor&&own->id!=g.edge))return; // existing send, same selected mix
                targetEdge=own->id;
            }
            const auto accepted=linkedScalarValue(projection,*row,*kind,targetEdge);
            if(accepted)members.push_back({channel,targetEdge,*accepted});
        };
        include(g.anchor);
        for(auto channel:g.selected)if(channel!=g.anchor)include(channel);
        if(members.size()<2||members.front().channel!=g.anchor){
            send(g.anchor,g.op,g.value,g.edge,true);return;
        }
        const auto changes=planLinkedScalar(*kind,members,g.anchor,*n);
        if(!changes||changes->empty())return;
        auto request=gate.beginLinked(projection,g.op,*changes,now());
        if(request.isObject()){lastDispatch=now();rebind();auto callback=onIntent;callback(request);}
        else{gate.status="Selected channel control changed";repaintStatus();}
    }
    void send(std::uint64_t id,const juce::String& op,juce::var value,std::uint64_t edge,bool final=true,bool openEditorAfterInsert=false){
        if(!onIntent||now()-lastSnapshot>2500)return;
        if(op=="SET_PROCESSING_FORMAT"&&!rackReady())return;
        if(projection.logicalOnly){
            const auto* c=projection.find(id);
            if(final&&!gate.pending&&!freshReceipt&&c&&projection.allows(*c,MixerIntentGate::projectedOp(projection,op)))
                dispatch(id,op,std::move(value),edge,openEditorAfterInsert);
            return;
        }
        if(!projection.admitted)return;
        if(op=="SET_PFL"){
            const auto* c=projection.find(id);
            if(!c||!projection.allows(*c,op))return;
            const auto& p=pflGate.pending;
            const auto desired=p&&p->epoch==projection.epoch&&p->workspace==projection.workspace&&
                p->revision==projection.revision?(bool(p->value)?p->channel:0):projection.pflRequested;
            pflGate.invalidate();
            auto request=pflGate.begin(projection,id,op,juce::var(desired!=id),now());
            if(request.isObject()){auto callback=onIntent;callback(request);}
            return;
        }
        if(auto kind=scalarOp(op)){
            const auto* c=projection.find(id);
            if(!c||!projection.allows(*c,op))return;
            const auto n=value.isBool()?std::optional<double>(bool(value)?1.:0.):finiteNumber(value);
            if(!n||!queue.push({scalarContext(),{id,edge,*kind},*n,final})){
                gate.status="Control queue full or invalid";repaint(0,0,getWidth(),commandHeight);return;
            }
            drainScalar();return;
        }
        if(physical.pending||logicalIo.pending||busPatch.pending){gate.status="Physical patch pending - topology edit deferred";repaint(0,0,getWidth(),commandHeight);return;}
        if(MixerIntentGate::rackEdit(op)){
            if(gate.pending||freshReceipt||rackGate.pending||rackFreshReceipt||queue.size()||fileGate.pending){
                rackGate.status="Wait for current FX/control";repaint(0,0,getWidth(),commandHeight);return;
            }
            auto request=rackGate.begin(projection,id,op,std::move(value),now(),edge,openEditorAfterInsert);
            if(request.isObject()){syncFxManagerInsert();repaint(0,0,getWidth(),commandHeight);auto callback=onIntent;callback(request);}
            else{rackGate.status="FX control not admitted";repaint(0,0,getWidth(),commandHeight);}
            return;
        }
        if(gate.pending||freshReceipt||queue.size()||rackGate.pending||rackFreshReceipt){
            gate.status="Wait for pending control";repaint(0,0,getWidth(),commandHeight);return;
        }
        dispatch(id,op,std::move(value),edge);
    }
    struct MenuContext {std::uint64_t epoch,revision,roster,workspace;juce::String logicalToken;};
    struct DeferredStrip {MixerStripKind kind;MenuContext context;std::vector<std::uint64_t> members;double deadline;};
    std::optional<DeferredStrip> deferredStrip;
    struct BusProposal {MenuContext context;std::uint64_t source,target;};
    std::optional<BusProposal> busProposal;
    NativeWireBusChoice wireBusChoice{art};
    void dismissWireBusChoice(){busProposal.reset();wireBusChoice.setVisible(false);}
    void proposeWireBus(std::uint64_t source,std::uint64_t target,juce::Point<int> anchor){
        const auto* from=projection.find(source);
        const auto* to=projection.find(target);
        if(!from||!to||to->role!="GROUP"||!wireReady())return;
        busProposal=BusProposal{menuContext(),source,target};
        wireBusChoice.present("ROUTE "+from->name+juce::String::fromUTF8(" → ")+to->name,
            {anchor.x,anchor.y,1,1},getLocalBounds().reduced(8));
        if(!wireBusChoice.isVisible())dismissWireBusChoice();
    }
    struct ActiveWire {
        MenuContext context;
        std::uint64_t source;
        WirePoint start;
        std::unordered_set<std::uint64_t> targets;
        std::uint64_t held=0;
        bool armed=false;
    };
    struct FxDrop {std::uint64_t channel;int slot;juce::Rectangle<int> marker;};
    struct ActiveFx {
        MenuContext context;std::uint64_t source;std::size_t slot;juce::String instance,name;
        juce::Rectangle<int> sourceBounds;juce::Point<float> offset,point;
        bool enabled;double lastScroll;
        std::optional<FxDrop> target;
    };
    std::optional<ActiveFx> activeFx;
    void cancelFxDrag(){if(activeFx){activeFx.reset();repaint();}}
    bool fxSourceFresh()const{
        if(!activeFx||!onIntent||!matchesFxContext(activeFx->context)||!rackReady()||
           physical.pending||now()-lastSnapshot>2500)return false;
        const auto* source=projection.find(activeFx->source);
        return source&&projection.allows(*source,"MOVE_INSERT")&&activeFx->slot<source->effects.size()&&
               source->effects[activeFx->slot].instance==activeFx->instance;
    }
    void resolveFxDrop(){
        activeFx->target.reset();
        for(const auto& strip:strips){
            const auto pos=activeFx->point.roundToInt().translated(-strip->getX(),-strip->getY());
            const auto boundary=strip->fxDropBoundary(pos);
            if(!boundary)continue;
            const auto* channel=projection.find(strip->identity());
            const bool same=strip->identity()==activeFx->source;
            if(!channel||!projection.allows(*channel,"MOVE_INSERT")||(!same&&channel->effects.size()>=8))return;
            const int dest=fxFinalInsertSlot(boundary->first,int(activeFx->slot),same);
            if(same&&dest==int(activeFx->slot))return;
            activeFx->target=FxDrop{channel->id,dest,boundary->second.translated(strip->getX(),strip->getY())};
            return;
        }
    }
    void fxDrag(FxDragPhase phase,std::uint64_t id,std::size_t slot,const juce::String& instance,juce::Point<float> point){
        if(phase==FxDragPhase::cancel){cancelFxDrag();return;}
        if(phase==FxDragPhase::begin){
            cancelFxDrag();
            const auto* source=projection.find(id);
            if(!source||slot>=source->effects.size()||!fold.effects)return;
            for(const auto& strip:strips)if(strip->identity()==id){
                const auto bounds=strip->fxSlotBounds(slot).translated(strip->getX(),strip->getY());
                if(bounds.isEmpty())return;
                const auto& sourceFx=source->effects[slot];
                activeFx=ActiveFx{menuContext(),id,slot,instance,sourceFx.name,bounds,point-bounds.getPosition().toFloat(),point,
                    fxPowerFace(projection.globalFxBypassed,source->rackBypassed,sourceFx.bypassed)==FxPowerFace::on,now(),{}};
                if(!fxSourceFresh()){cancelFxDrag();return;}
                startTimerHz(60);break;
            }
            return;
        }
        if(!activeFx||activeFx->source!=id||activeFx->slot!=slot||!fxSourceFresh()){cancelFxDrag();return;}
        activeFx->point=point;
        resolveFxDrop();repaint();
        if(phase==FxDragPhase::end){
            const auto target=activeFx->target;
            const auto token=activeFx->instance;
            cancelFxDrag();
            if(target)send(id,"MOVE_INSERT",fxMoveValue(token,target->channel,target->slot),slot);
        }
    }
    void paintOverChildren(juce::Graphics& g)override{
        if(assistantSpotlightId)for(const auto& strip:strips)
            if(strip->identity()==assistantSpotlightId&&strip->isShowing()){
                auto area=strip->assistantSpotlightBounds(assistantSpotlightFx);
                if(!area.isEmpty()){
                    area=getLocalArea(strip.get(),area).reduced(2);
                    g.setColour(juce::Colour(0x4866ddec));g.drawRoundedRectangle(area.toFloat(),4.f,3.f);
                    g.setColour(juce::Colour(0xbc89edfa));g.drawRoundedRectangle(area.toFloat(),4.f,1.f);
                }
                break;
            }
        if(!activeFx)return;
        const auto& fx=*activeFx;
        if(fx.target){
            g.setColour(juce::Colour(0xff93d4e5));g.fillRect(fx.target->marker);
        }
        juce::Graphics::ScopedSaveState state(g);
        const auto bounds=fx.sourceBounds.withPosition((fx.point-fx.offset).roundToInt());
        g.setOpacity(fx.target?.92f:.60f);
        art.drawRackSlot(g,bounds,fx.enabled);
        g.setColour(juce::Colour(0xffe0e8ec));g.setFont(juce::FontOptions(12.f));
        g.drawText(fx.name,bounds.reduced(9,0),juce::Justification::centredLeft,true);
    }
    std::uint64_t assistantSpotlightId=0;
    bool assistantSpotlightFx=false;
    std::optional<ActiveWire> activeWire;
    struct Unplug {MenuContext context;std::uint64_t edge;bool moved;};
    std::optional<Unplug> unplug;
    void handleUnplug(std::uint64_t edge,juce::Point<float> point,bool released){
        if(!unplug||unplug->edge!=edge)return;
        if(!fold.wire||!wireMatches(unplug->context)){cancelWireDraft();return;}
        const auto visual=layer.visualFor(edge);
        if(!visual){cancelWireDraft();return;}
        if(!released){
            unplug->moved=true;
            auto path=visual->geometry;
            path.in={point.x,point.y};
            layer.setDraft(path,visual->colour);
            return;
        }
        const bool moved=unplug->moved;
        cancelWireDraft();
        if(!moved){selectAcceptedWire(edge);return;}
        // Detach only in the empty WIRE bay, not when dropping on another
        // socket or accidentally dragging over unrelated mixer controls.
        if(!layer.getLocalBounds().contains(point.roundToInt()))return;
        for(const auto& strip:strips)if(strip->isShowing()){
            const auto socket=strip->jack(false).translated(float(strip->getX()-layer.getX()),float(strip->getY()-layer.getY()));
            if(socket.getDistanceFrom(point)<=18.f)return;
        }
        for(const auto& route:projection.edges)if(route.id==edge&&route.enabled&&
             route.from==visual->source&&route.to==visual->destination){
            send(route.from,route.primary?"WIRE_CLEAR_PRIMARY":"WIRE_REMOVE",{},route.id);
            return;
        }
    }
    void cancelWireDraft(){activeWire.reset();unplug.reset();layer.clearDraft();}
    void wireGesture(std::uint64_t id,WireGesturePhase phase,juce::Point<float> at){
        if(phase==WireGesturePhase::cancel){cancelWireDraft();return;}
        if(phase==WireGesturePhase::begin){
            cancelWireDraft();dismissWireBusChoice();
            const auto* owner=projection.find(id);
            if(!owner||!fold.wire||!wireTopologyCurrent(menuContext())||
               !projection.allows(*owner,"APPLY_WIRE_TRANSACTION"))return;
            // Calculate topology eligibility once at pointer-down. A changed
            // context cancels the draft before a stale candidate can commit.
            ActiveWire gesture{menuContext(),id,{at.x,at.y},{}};
            for(const auto& [destination,link]:navigatorLinks(id))
                if(link==NavigatorLink::send||link==NavigatorLink::choice)
                    gesture.targets.insert(destination);
            if(const auto* main=projection.find(projection.main);
               main&&main->known&&owner->out==0)
                gesture.targets.insert(main->id);
            activeWire=std::move(gesture);
            return;
        }
        if(!activeWire||activeWire->source!=id||!fold.wire||
           !wireTopologyCurrent(activeWire->context)){cancelWireDraft();return;}
        auto& draft=*activeWire;
        const WirePoint pointer{at.x,at.y};
        // Clicks do not change topology; only a 5px armed drag can land.
        if(!draft.armed&&phase==WireGesturePhase::move)draft.armed=wireDragArmed(draft.start,pointer);
        if(!draft.armed){if(phase==WireGesturePhase::end)cancelWireDraft();return;}
        const auto bounds=layer.getBounds().toFloat();
        WireMagnet candidate;
        const NativeMixerStrip* source=nullptr;
        for(const auto& strip:strips){
            if(!strip->isShowing())continue;
            if(strip->identity()==id){source=strip.get();continue;}
            if(!draft.targets.contains(strip->identity()))continue;
            const auto socket=strip->jack(false).translated(float(strip->getX()),float(strip->getY()));
            if(!bounds.contains(socket))continue;
            candidate.offer(strip->identity(),{socket.x,socket.y},pointer,draft.held);
        }
        if(!source||!validPoint(pointer)){cancelWireDraft();return;}
        if(phase==WireGesturePhase::end){
            const auto target=candidate.id;
            const auto* destination=projection.find(target);
            cancelWireDraft();
            // A visual catch must never bypass the exact-graph commit gate.
            // Unrelated pending operations do not erase the preview.
            if(!wireReady())return;
            if(destination&&destination->role=="GROUP")
                proposeWireBus(id,target,{juce::roundToInt(candidate.centre.x),juce::roundToInt(candidate.centre.y)});
            else if(destination)
                send(id,target==projection.main?"WIRE_ROUTE_ONLY":"WIRE_CONNECT",decimalText(target),0);
            return;
        }
        draft.held=candidate.id;
        const auto jack=source->jack(true).translated(float(source->getX()),float(source->getY()-layer.getY()));
        const auto tip=candidate.id?candidate.centre:WirePoint{
            std::clamp(pointer.x,double(bounds.getX()),double(bounds.getRight())),
            std::clamp(pointer.y,double(bounds.getY()),double(bounds.getBottom()))};
        layer.setDraft({{jack.x,jack.y},{tip.x-layer.getX(),tip.y-layer.getY()},
                        double(std::max(18,layer.getHeight()-22))},
                       source->accent(),candidate.id!=0);
    }
    MenuContext menuContext()const{return {projection.epoch,projection.revision,projection.roster,projection.workspace,projection.logicalToken};}
    bool matches(MenuContext c)const{return isShowing()&&projection.admitted&&!busPatch.pending&&!logicalIo.pending&&!physical.pending&&!gate.pending&&c.epoch==projection.epoch&&c.revision==projection.revision&&c.roster==projection.roster&&c.workspace==projection.workspace&&c.logicalToken==projection.logicalToken;}
    bool wireTopologyCurrent(const MenuContext& c)const{
        return isShowing()&&(projection.admitted||(projection.logicalOnly&&projection.logicalToken.isNotEmpty()))&&
            c.epoch==projection.epoch&&c.revision==projection.revision&&c.roster==projection.roster&&
            c.workspace==projection.workspace&&c.logicalToken==projection.logicalToken;
    }
    bool wireMatches(const MenuContext& c)const{return wireReady()&&wireTopologyCurrent(c);}
    bool matchesFxContext(const MenuContext& c)const{
        if(!projection.logicalOnly)return c.logicalToken.isEmpty()&&matches(c);
        return isShowing()&&rackReady()&&!physical.pending&&
            c.logicalToken.isNotEmpty()&&c.logicalToken==projection.logicalToken&&
            c.workspace==projection.workspace&&c.revision==projection.revision&&c.roster==projection.roster;
    }
    void openFxEditor(std::uint64_t id,std::size_t slot,const juce::String& instance){
        if(!onIntent||!FxEditorIntent::hasAuthority(projection)||now()-lastSnapshot>2500||
           (gate.pending&&MixerIntentGate::structural(gate.pending->op))||rackGate.pending||rackFreshReceipt)return;
        auto request=editor.begin(projection,id,slot,instance,now());
        if(request.isObject()){repaint(0,0,getWidth(),commandHeight);auto callback=onIntent;callback(request);}
    }
    // Ribbon availability describes roster capability, not occupancy of
    // a scalar or existing-send serializer. A creation click is deferred
    // until the accepted readback, never submitted against the old revision.
    bool stripCreationAvailable(MixerStripKind kind,double t)const{
        const bool topologyWrite=gate.pending&&!scalarOp(gate.pending->op)&&
            !MixerIntentGate::sendFaceEdit(gate.pending->op);
        return onIntent&&!busPatch.pending&&!logicalIo.pending&&!physical.pending&&!rackGate.pending&&
            !rackFreshReceipt&&!fileGate.pending&&!topologyWrite&&(!freshReceipt||freshDeferredStripReceipt)&&
            MixerIntentGate::canCreateStrip(projection,kind)&&t-lastSnapshot<=2500;
    }
    bool sendStripCreation(MixerStripKind kind,const std::vector<std::uint64_t>& members,double t){
        if(!stripCreationAvailable(kind,t)||!rackReady())return false;
        auto request=gate.beginCreateStrip(projection,kind,t,members);
        if(!request.isObject())return false;
        rebind();auto callback=onIntent;callback(request);return true;
    }
    bool requestStripCreation(MixerStripKind kind,const std::vector<std::uint64_t>& members){
        const auto t=now();
        if(!stripCreationAvailable(kind,t)||deferredStrip)return false;
        if(rackReady())return sendStripCreation(kind,members,t);
        // Like the ordinary graph gate, accept one deliberate creation at a
        // time. Hold a click through the scalar ACK and revalidate its lease.
        deferredStrip=DeferredStrip{kind,menuContext(),members,t+2500.};
        return true;
    }
    void flushDeferredStrip(){
        if(!deferredStrip)return;
        const auto t=now();
        const auto& c=deferredStrip->context;
        if(t>deferredStrip->deadline||c.epoch!=projection.epoch||c.workspace!=projection.workspace||
           c.roster!=projection.roster||c.logicalToken!=projection.logicalToken||
           !MixerIntentGate::canCreateStrip(projection,deferredStrip->kind)){
            deferredStrip.reset();return;
        }
        if(!stripCreationAvailable(deferredStrip->kind,t)||!rackReady())return;
        auto pending=std::move(*deferredStrip);deferredStrip.reset();
        sendStripCreation(pending.kind,pending.members,t);
    }
    bool rackReady()const{return !busPatch.pending&&!logicalIo.pending&&!gate.pending&&!freshReceipt&&!rackGate.pending&&!rackFreshReceipt&&!queue.size()&&!fileGate.pending;}
    std::optional<FxManagerTarget> managerTarget;
    void syncFxManagerInsert(){
        if(!fxManager||!fxManager->ready())return;
        const auto* row=managerTarget?managerTarget->find(projection):nullptr;
        const auto caption=row?row->name+juce::String::fromUTF8(" \xC2\xB7 Insert ")+juce::String(int(managerTarget->slot+1)):
            juce::String::fromUTF8("No available target · choose a channel and reopen");
        const bool append=managerTarget&&managerTarget->canAppend(projection);
        const bool ready=append&&rackReady()&&now()-lastSnapshot<=2500;
        juce::String detail;
        const auto& intent=projection.logicalOnly?gate:rackGate;
        const auto& pending=intent.pending;
        if(row&&pending&&pending->op=="LOAD_INSERT"&&pending->channel==row->id&&pending->edge==managerTarget->slot)
            detail=juce::String::fromUTF8("Loading FX · waiting for mixer readback");
        else if(row&&row->effects.size()>managerTarget->slot)
            detail="Insert contains "+row->effects[managerTarget->slot].name;
        else if(append&&!ready)
            detail="Waiting for mixer readback";
        else if(append)
            detail="Select an FX, then Load FX or Enter";
        if(fxManager->panel.setInsertTarget(caption,ready,detail))fxManager->repaint();
    }
    void loadFxFromManager(juce::String key){
        if(!isShowing()||!fxManager||!fxManager->ready()||!managerTarget||!readFxCatalog||
           !managerTarget->canAppend(projection)||!rackReady()||now()-lastSnapshot>2500){
            syncFxManagerInsert();return;
        }
        const auto catalogue=readFxCatalog(false);
        // Use the same admission as Add FX, with a fresh list on explicit
        // Load only. Library changes never turn an old row into a dispatch.
        const auto available=readFxChoices(catalogue);
        const auto found=std::find_if(available.begin(),available.end(),[&](const auto& effect){return effect.id==key;});
        if(found==available.end()){fxManager->panel.accept(catalogue);return;}
        const auto* row=managerTarget->find(projection);
        if(armix::mixer::isWetReturnCatalog(key.toRawUTF8())&&row->role!="FX_RETURN"){
            fxManager->panel.setInsertTarget(row->name+juce::String::fromUTF8(" \xC2\xB7 Insert ")+juce::String(int(managerTarget->slot+1)),
                true,"This effect requires an FX Return strip");return;
        }
        send(managerTarget->channel,"LOAD_INSERT",std::move(key),managerTarget->slot);
    }
    void showFxAdd(std::uint64_t id,bool fromHeader=false){
        const auto* c=projection.find(id);
        // Opening/searching the catalogue is read-only. Do not drop the
        // pointer down just because a scalar gesture or an ACK is pending.
        if(!c||!isShowing()||!readFxCatalog||!projection.allows(*c,"LOAD_INSERT")||c->effects.size()>=8)return;
        if(fxPicker&&fxPicker->isVisible())return;
        const auto context=menuContext();const auto slot=c->effects.size();
        const auto catalog=readFxCatalog(false); // no drive/network folder probes on this gesture
        juce::Component::SafePointer<NativeMixerBank> safe(this);
        auto currentTarget=[safe,context,id,slot]() -> juce::String {
            if(!safe||!safe->isShowing())return "Mixer is no longer available";
            const auto latest=safe->menuContext();
            const auto* current=safe->projection.find(id);
            if(!current||current->effects.size()!=slot||latest.epoch!=context.epoch||
                latest.roster!=context.roster||latest.workspace!=context.workspace||latest.logicalToken!=context.logicalToken)
                return "Insert changed. Reopen Add FX to choose its new slot.";
            if(!safe->projection.allows(*current,"LOAD_INSERT")||!safe->rackReady()||
                safe->physical.pending||safe->now()-safe->lastSnapshot>2500)
                return "Mixer is updating. Try Add again once ready.";
            return {};
        };
        auto picker=std::make_unique<NativeFxCatalogPicker>(
            c->name+juce::String::fromUTF8(" \xC2\xB7 FX ")+juce::String(slot+1),readFxChoices(catalog),
            catalog.getProperty("scanning",{})==juce::var(true),[safe,currentTarget,id,slot](juce::String key){
                if(safe&&currentTarget().isEmpty()){
                    const bool editor=!safe->remoteSessionMode||!key.startsWith("host-vst3:");
                    safe->send(id,"LOAD_INSERT",std::move(key),slot,true,/*openEditorAfterInsert=*/editor);
                }
            },[safe,id]{if(safe)safe->openFxManager(id);},currentTarget);
        auto* content=picker.get();
        auto clip=getLocalBounds();
        if(auto* viewport=findParentComponentOfClass<juce::Viewport>();
           viewport&&viewport->getViewedComponent()==this)clip=clip.getIntersection(viewport->getViewArea());
        juce::Rectangle<int> anchor;
        for(const auto& strip:strips)if(strip->identity()==id){
            auto addRow=fromHeader?juce::Rectangle<int>{}:strip->fxSlotBounds(slot);
            if(addRow.isEmpty())addRow=strip->row(Row::effects).withHeight(27);
            anchor=getLocalArea(strip.get(),addRow).getIntersection(clip);break;
        }
        if(anchor.isEmpty()||clip.getWidth()<145||clip.getHeight()<145)return;
        const auto fit=fxPickerFitArea(clip,anchor);
        const auto size=fxPickerContentSize(fit);
        content->setSize(size.x,size.y);
        // Same continuous outline as Pad Settings; constrain the viewport
        // on the selected visible side of this slot without shifting its anchor.
        auto& box=juce::CallOutBox::launchAsynchronously(std::move(picker),anchor,this);
        static NativeAnchoredCalloutLook popupLook{true,&HardwareArtwork::drawPopupChassis};
        box.setLookAndFeel(&popupLook);box.setArrowSize(12.f);
        box.updatePosition(anchor,fit);box.setAlwaysOnTop(true);
        fxPicker=&box;box.setDismissalMouseClicksAreAlwaysConsumed(false);
        content->focusSearch();
    }
    void startRackFile(std::uint64_t id,const juce::String& op,std::size_t slot,const juce::String& instance){
        if(!onIntent||!rackReady()||now()-lastSnapshot>2500)return;
        auto request=fileGate.begin(projection,id,op,slot,instance);
        if(request.isObject()){repaint();auto callback=onIntent;callback(request);}
    }
    struct FxMenuAction {juce::String op,instance;std::uint64_t channel;std::size_t slot;juce::var value;};
    juce::PopupMenu buildFxSlotMenu(const ChannelView& c,std::size_t slot,std::vector<FxMenuAction>& actions){
        auto menu=makeContextSvgMenu(true);auto destinations=makeContextSvgMenu(true);
        const auto& insert=c.effects[slot];
        const auto add=[&](juce::PopupMenu& target,const juce::String& label,const juce::String& op,juce::var value,bool enabled){
            actions.push_back({op,insert.instance,c.id,slot,std::move(value)});
            target.addItem(int(actions.size()),label,enabled&&insert.instance.isNotEmpty());
        };
        add(menu,"Open editor","OPEN_EDITOR",{},FxEditorIntent::hasAuthority(projection)&&!editor.pendingFor(c.id,slot)&&!rackGate.pending);
        if(projection.admitted)add(menu,"Performance Check","PERFORMANCE_SLOT",{},true);
        if(insert.bypassed)add(menu,*insert.bypassed?"Enable FX":"Bypass FX","FX_SLOT_POWER",!*insert.bypassed,rackReady()&&projection.allows(c,"FX_SLOT_POWER"));
        if(projection.admitted&&insert.bypassed)add(menu,juce::String::fromUTF8("MIDI Learn…"),"MIDI_SLOT",{},true);
        if(projection.admitted&&editFxShortcut&&insert.bypassed)add(menu,juce::String::fromUTF8("Assign or edit FX shortcut…"),"HOTKEY_SLOT",{},true);
        const bool moving=projection.allows(c,"MOVE_INSERT")&&rackReady();
        add(menu,"Move up","MOVE_INSERT",fxMoveValue(insert.instance,c.id,int(slot)-1),moving&&slot>0);
        add(menu,"Move down","MOVE_INSERT",fxMoveValue(insert.instance,c.id,int(slot)+1),moving&&slot+1<c.effects.size());
        if(moving)for(const auto& target:projection.channels){
            if(target.id==c.id||!projection.allows(target,"MOVE_INSERT")||target.effects.size()>=8)continue;
            add(destinations,target.name,"MOVE_INSERT",fxMoveValue(insert.instance,target.id,int(target.effects.size())),true);
        }
        menu.addSubMenu("Move to rack (end)",destinations,destinations.getNumItems()>0);
        menu.addSeparator();
        add(menu,"Remove FX","REMOVE_INSERT",insert.instance,projection.allows(c,"REMOVE_INSERT")&&rackReady());
        menu.addSeparator();
        add(menu,"Copy FX settings","FILE_COPY_SINGLE",{},
            rackReady()&&FxRackFileIntent::allows(projection,c,"COPY_SINGLE"));
        add(menu,juce::String::fromUTF8("Save FX\xE2\x80\xA6"),"FILE_SAVE_SINGLE",{},rackReady()&&FxRackFileIntent::allows(projection,c,"SAVE_SINGLE"));
        add(menu,juce::String::fromUTF8("Deactivate and save\xE2\x80\xA6"),"FILE_DEACTIVATE",{},rackReady()&&FxRackFileIntent::allows(projection,c,"DEACTIVATE"));
        addRackFileActions(menu,c,actions);
        return menu;
    }
    auto pointerMenu(juce::Point<int> at){
        return juce::PopupMenu::Options().withTargetComponent(getTopLevelComponent()).withTargetScreenArea({at.x,at.y,1,1});
    }
    void openMidiLearn(std::uint64_t channel,const juce::String& operation,const juce::String& insert={}){
        const auto* target=projection.find(channel);
        if(!onIntent||!target||!target->known)return;
        auto request=std::make_unique<juce::DynamicObject>();
        request->setProperty("action","nativeAuxMidi");
        request->setProperty("channelId",decimalText(channel));
        request->setProperty("operation",operation);
        request->setProperty("insertId",insert);
        request->setProperty("offlineWorkspace",projection.logicalOnly);
        request->setProperty("channelLabel",target->name);
        onIntent(juce::var(request.release()));
    }
    void openScopedPerformance(std::uint64_t id,const juce::String& instance={}){
        const auto* target=projection.find(id);
        if(!onIntent||!projection.admitted||!target||!target->known||target->role=="MONITOR")return;
        auto request=std::make_unique<juce::DynamicObject>();
        request->setProperty("action","nativeAuxPerformance");
        request->setProperty("channelId",decimalText(id));
        request->setProperty("instanceId",instance);
        request->setProperty("workspaceGeneration",decimalText(projection.workspace));
        onIntent(juce::var(request.release()));
    }
    std::vector<std::uint64_t> audioDeleteSelection(std::uint64_t id,bool keyboard)const{
        const auto* clicked=projection.find(id);
        if(!clicked||!clicked->known||!isDeletableChannelRole(clicked->role))return {};
        if(std::find(groupMembers.begin(),groupMembers.end(),id)==groupMembers.end())
            return keyboard?std::vector<std::uint64_t>{}:std::vector<std::uint64_t>{id};
        // The existing bulk transaction is for audio inputs. Bus retirement
        // has a separate canonical transaction, so a bus target is explicit.
        if(clicked->role!="INPUT")return {id};
        std::vector<std::uint64_t> targets{id};
        for(const auto member:groupMembers)
            if(const auto* c=projection.find(member);member!=id&&c&&c->known&&c->role=="INPUT")
                targets.push_back(member);
        return targets;
    }
    bool canDeleteAudioTracks(const std::vector<std::uint64_t>& ids) const{
        if(ids.empty()||!wireReady()||trackDeleteRequest.isNotEmpty())return false;
        return std::all_of(ids.begin(),ids.end(),[&](auto id){
            const auto* c=projection.find(id);
            return c&&(projection.allows(*c,"DELETE_CHANNEL")||
                (ids.size()==1&&projection.allows(*c,"REMOVE_BUS")));
        });
    }
    bool deleteAudioTracks(const std::vector<std::uint64_t>& ids,const MenuContext& scope){
        if(ids.empty())return false;
        if(!wireMatches(scope)||!canDeleteAudioTracks(ids)){
            setHostStatus("Tracks were not deleted. Try again when the mixer is ready.");
            return true;
        }
        const auto id=ids.front();
        const bool bus=projection.find(id)->role!="INPUT";
        juce::var batch;
        if(ids.size()>1){
            juce::Array<juce::var> encoded;
            encoded.ensureStorageAllocated(int(ids.size()));
            for(const auto target:ids)encoded.add(decimalText(target));
            batch=juce::var(encoded);
        }
        if(projection.logicalOnly){
            send(id,bus?"REMOVE_BUS":"DELETE_CHANNEL",batch,0);
            return true;
        }
        const auto requestId=juce::String(bus?"bus-delete-":"track-delete-")+juce::Uuid().toDashedString();
        auto q=std::make_unique<juce::DynamicObject>();
        q->setProperty("action",bus?"routingNativeBusDelete":"routingNativeTrackDelete");
        q->setProperty("requestId",requestId);
        q->setProperty("channelId",decimalText(id));
        if(!batch.isVoid())q->setProperty("channelIds",batch);
        q->setProperty("deviceEpoch",decimalText(scope.epoch));
        q->setProperty("graphRevision",decimalText(scope.revision));
        q->setProperty("rosterRevision",decimalText(scope.roster));
        trackDeleteRequest=requestId;
        setHostStatus("Deleting track selection...");
        const juce::Component::SafePointer<NativeMixerBank> safe(this);
        juce::Timer::callAfterDelay(8000,[safe,requestId]{
            if(!safe||safe->trackDeleteRequest!=requestId)return;
            safe->trackDeleteRequest.clear();
            safe->setHostStatus("Deletion not confirmed. Check the mixer before retrying.");
        });
        auto dispatch=onIntent;
        dispatch(juce::var(q.release()));
        return true;
    }
    // All strip contexts share the same channel removal item and captured IDs.
    static constexpr int deleteTrackItem=32767;
    std::vector<std::uint64_t> appendChannelDelete(juce::PopupMenu& menu,std::uint64_t id)const{
        auto targets=audioDeleteSelection(id,false);
        if(!targets.empty()){
            if(menu.getNumItems()>0)menu.addSeparator();
            const auto label=targets.size()==1?juce::String("Delete this Channel"):
                "Delete "+juce::String(int(targets.size()))+" selected Channels";
            menu.addItem(deleteTrackItem,label,canDeleteAudioTracks(targets));
        }
        return targets;
    }
    void showControlMenu(std::uint64_t id,juce::String action,juce::Point<int> at){
        const auto* channel=projection.find(id);
        if(!channel||!channel->known||!isShowing())return;
        selectVisual(id);
        const bool identity=action=="EDIT_IDENTITY";
        const bool hotkey=action=="SET_MUTE"||action=="SET_SOLO"||action=="SET_PFL"||action=="SET_FX_RACK_BYPASS";
        const auto editOp=action=="SET_FX_RACK_BYPASS"?juce::String("FX_RACK_POWER"):action;
        const bool canMap=(channel->role=="INPUT"||channel->role=="GROUP"||channel->role=="FX_RETURN")&&
            (action=="SET_PFL"?(projection.logicalOnly||projection.admitted):projection.allows(*channel,editOp));
        auto menu=makeContextSvgMenu();
        constexpr int performanceItem=3, firstRackFileItem=4, saveTrackItem=20, openTrackItem=21, sofAddSendItem=22;
        if(identity){
            menu.addItem(1,juce::String::fromUTF8("Edit channel…"));
            if(projection.admitted&&channel->role!="MONITOR")menu.addItem(performanceItem,"Performance Check");
            if(projection.admitted&&channel->role!="MONITOR"){
                menu.addSeparator();
                if(FxRackFileIntent::allows(projection,*channel,"SAVE_TRACK"))
                    menu.addItem(saveTrackItem,juce::String::fromUTF8("Save Track Package…"),rackReady());
                if(FxRackFileIntent::allows(projection,*channel,"OPEN_TRACK"))
                    menu.addItem(openTrackItem,juce::String::fromUTF8("Open Track Package…"),rackReady());
                for(std::size_t i=0;i<rackFileOptions.size();++i){
                    const auto& [label,op]=rackFileOptions[i];
                    menu.addItem(firstRackFileItem+static_cast<int>(i),juce::String::fromUTF8(label),
                        rackReady()&&FxRackFileIntent::allows(projection,*channel,op)&&
                        (juce::StringRef(op)!=juce::StringRef("PASTE_SINGLE")||copiedFxReady));
                }
            }
        }
        else if(action=="SET_PFL"){
            menu.addItem(1,juce::String::fromUTF8("MIDI Learn…"),!projection.logicalOnly&&projection.allows(*channel,action));
            menu.addItem(2,juce::String::fromUTF8("Assign hotkey…"),canMap&&bool(editFxShortcut));
        }
        else if(action=="SET_FADER"&&sof){
            if(const auto* mix=projection.find(sof);mix&&id!=sof&&id!=projection.main&&!projection.sendToMix(id,sof))
                menu.addItem(sofAddSendItem,"Add send to "+mix->name+" (starts silent)",canAddSilentSofSend(id,sof));
            else menu.addItem(1,"MIDI Learn unavailable in Sends on Faders",false);
        }
        else{
            menu.addItem(1,juce::String::fromUTF8("MIDI Learn…"));
            if(hotkey)menu.addItem(2,juce::String::fromUTF8("Assign hotkey…"),canMap&&bool(editFxShortcut));
        }
        const auto deleteTargets=appendChannelDelete(menu,id);
        const auto context=menuContext();
        const bool offline=projection.logicalOnly;
        juce::Component::SafePointer<NativeMixerBank> safe(this);
        menu.showMenuAsync(pointerMenu(at),[safe,context,id,action,identity,offline,sofTarget=sof,deleteTargets](int n){
            if(n<=0||!safe||!safe->isShowing()||safe->projection.logicalOnly!=offline||
               safe->projection.workspace!=context.workspace||safe->projection.epoch!=context.epoch||
               safe->projection.roster!=context.roster||safe->projection.logicalToken!=context.logicalToken)return;
            const auto* target=safe->projection.find(id);
            if(!target||!target->known)return;
            if(action=="SET_FADER"&&n==sofAddSendItem){
                if(sofTarget==safe->sof&&safe->wireMatches(context)&&safe->canAddSilentSofSend(id,sofTarget))
                    safe->send(id,"WIRE_CONNECT_SILENT",decimalText(sofTarget),0);
                return;
            }
            if(n==deleteTrackItem){safe->deleteAudioTracks(deleteTargets,context);return;}
            if(identity&&n==performanceItem){safe->openScopedPerformance(id);return;}
            if(identity&&(n==saveTrackItem||n==openTrackItem)){
                if(safe->matchesFxContext(context))safe->startRackFile(id,n==saveTrackItem?"SAVE_TRACK":"OPEN_TRACK",0,{});
                return;
            }
            if(identity&&n>=firstRackFileItem){
                const auto i=static_cast<std::size_t>(n-firstRackFileItem);
                if(i<rackFileOptions.size()&&safe->matchesFxContext(context))
                    safe->startRackFile(id,rackFileOptions[i].second,0,{});
                return;
            }
            if(n==2){
                safe->showFxShortcut(*target,-1,action);return;
            }
            if(!identity){
                if(action=="SET_PFL"&&(safe->projection.logicalOnly||!safe->projection.allows(*target,action)))return;
                if(action!="SET_FADER"||!safe->sof)safe->openMidiLearn(id,action);
                return;
            }
            if(safe->onIntent){
                auto request=std::make_unique<juce::DynamicObject>();
                request->setProperty("action","nativeChannelIdentityOpen");request->setProperty("channelId",decimalText(id));
                safe->onIntent(juce::var(request.release()));
            }
        });
    }
    void showFxActions(juce::PopupMenu menu,std::vector<FxMenuAction> actions,MenuContext context,juce::Point<int> at,std::uint64_t id){
        const auto deleteTargets=appendChannelDelete(menu,id);
        juce::Component::SafePointer<NativeMixerBank> safe(this);
        menu.showMenuAsync(pointerMenu(at),[safe,context,actions=std::move(actions),deleteTargets](int n){
            if(!safe||n<=0)return;
            if(n==deleteTrackItem){safe->deleteAudioTracks(deleteTargets,context);return;}
            if(!safe->matchesFxContext(context)||std::size_t(n)>actions.size())return;
            const auto& action=actions[std::size_t(n-1)];
            const auto* c=safe->projection.find(action.channel);
            if(!c)return;
            if(action.op=="ADD_PICKER"){
                if(c->effects.size()==action.slot)safe->showFxAdd(action.channel);
                return;
            }
            if(action.op.startsWith("FILE_")){
                safe->startRackFile(action.channel,action.op.substring(5),action.slot,action.instance);return;
            }
            if(action.op=="HOTKEY_RACK"){safe->showFxShortcut(*c,-1);return;}
            if(action.op=="MIDI_RACK"){safe->openMidiLearn(c->id,"SET_FX_RACK_BYPASS");return;}
            if(action.slot>=c->effects.size()||c->effects[action.slot].instance!=action.instance)return;
            if(action.op=="PERFORMANCE_SLOT"){safe->openScopedPerformance(c->id,action.instance);return;}
            if(action.op=="HOTKEY_SLOT"){safe->showFxShortcut(*c,static_cast<int>(action.slot));return;}
            if(action.op=="MIDI_SLOT"){safe->openMidiLearn(c->id,"SET_FX_SLOT_BYPASS",action.instance);return;}
            if(action.op=="OPEN_EDITOR")safe->openFxEditor(action.channel,action.slot,action.instance);
            else safe->send(action.channel,action.op,action.value,action.slot);
        });
    }
    void showFxShortcut(const ChannelView& c,int slot,const juce::String& control={}){
        if(!editFxShortcut||fxPicker||!isShowing())return;
        const auto label=control=="SET_MUTE"?juce::String("Mute"):control=="SET_SOLO"?juce::String("Solo"):
            control=="SET_PFL"?juce::String("PFL"):
            slot<0?juce::String("FX rack"):c.effects[std::size_t(slot)].name;
        const auto name=c.name+juce::String::fromUTF8(" \xC2\xB7 ")+label;
        auto panel=editFxShortcut(c.id,slot,slot<0?juce::String{}:c.effects[std::size_t(slot)].instance,name,control);
        if(!panel)return;
        auto anchor=getScreenBounds().withHeight(commandHeight);
        for(const auto& strip:strips)if(strip->identity()==c.id){
            anchor=strip->localAreaToGlobal(strip->row(Row::effects).withHeight(27));break;
        }
        auto* captureCard=dynamic_cast<NativeFxShortcutPanel*>(panel.get());
        auto* owner=getTopLevelComponent();
        auto& box=juce::CallOutBox::launchAsynchronously(std::move(panel),
            owner?owner->getLocalArea(nullptr,anchor):anchor,owner);
        static NativePanelLook popupLook;
        box.setLookAndFeel(&popupLook);box.setArrowSize(0.f);
        fxPicker=&box;box.setDismissalMouseClicksAreAlwaysConsumed(false);
        if(captureCard)captureCard->startCapture();
    }
    void showFxRack(std::uint64_t id,juce::Point<int> at){
        const auto* c=projection.find(id);
        if(!c||!c->known||c->role=="MONITOR")return;
        if(!projection.admitted&&projection.logicalToken.isEmpty()){showControlMenu(id,"EDIT_IDENTITY",at);return;}
        selectVisual(id);
        auto menu=makeContextSvgMenu(true);std::vector<FxMenuAction> actions;
        if(c->effects.size()>=8)menu.addSectionHeader("FX Rack full (8/8). Remove one FX to add another.");
        for(std::size_t slot=0;slot<c->effects.size();++slot){
            auto submenu=buildFxSlotMenu(*c,slot,actions);
            menu.addSubMenu(juce::String(slot+1)+juce::String::fromUTF8(" \xC2\xB7 ")+c->effects[slot].name,submenu,c->effects[slot].instance.isNotEmpty());
        }
        if(projection.admitted&&c->rackBypassed.has_value()){
            actions.push_back({"MIDI_RACK",{},id,0,{}});
            menu.addItem(int(actions.size()),juce::String::fromUTF8("MIDI Learn…"));
        }
        if(projection.admitted&&editFxShortcut&&c->rackBypassed.has_value()){
            actions.push_back({"HOTKEY_RACK",{},id,0,{}});
            menu.addItem(int(actions.size()),juce::String::fromUTF8("Assign or edit rack shortcut…"),true);
        }
        if(c->effects.size()<8){
            actions.push_back({"ADD_PICKER",{},id,c->effects.size(),{}});
            menu.addItem(int(actions.size()),juce::String::fromUTF8("Add FX\xE2\x80\xA6"),rackReady()&&projection.allows(*c,"LOAD_INSERT"));
        }
        addRackFileActions(menu,*c,actions);
        showFxActions(std::move(menu),std::move(actions),menuContext(),at,id);
    }
    inline static constexpr std::array<std::pair<const char*,const char*>,4> rackFileOptions{{
        {"Save FX Rack…","SAVE"},{"Open FX Rack (replace)…","OPEN"},{"Insert Saved FX…","INSERT"},
        {"Paste FX settings (add FX)","PASTE_SINGLE"}
    }};
    void addRackFileActions(juce::PopupMenu& menu,const ChannelView& c,std::vector<FxMenuAction>& actions){
        menu.addSeparator();
        for(const auto& [title,op]:rackFileOptions){
            actions.push_back({juce::String("FILE_")+op,{},c.id,0,{}});
            menu.addItem(int(actions.size()),juce::String::fromUTF8(title),
                rackReady()&&FxRackFileIntent::allows(projection,c,op)&&
                (juce::StringRef(op)!=juce::StringRef("PASTE_SINGLE")||copiedFxReady));
        }
    }
    void showFxSlot(std::uint64_t id,std::size_t slot,juce::String instance,bool popup,juce::Point<int> at){
        const auto* c=projection.find(id);
        if(!c||slot>=c->effects.size()||c->effects[slot].instance!=instance)return;
        if(!popup){openFxEditor(id,slot,instance);return;}
        if(!projection.admitted&&projection.logicalToken.isEmpty()){showControlMenu(id,"EDIT_IDENTITY",at);return;}
        std::vector<FxMenuAction> actions;
        auto menu=buildFxSlotMenu(*c,slot,actions);
        showFxActions(std::move(menu),std::move(actions),menuContext(),at,id);
    }
    void showCustomStereoMenu(std::uint64_t channel,juce::Component::SafePointer<juce::Component> anchor,
                              const MenuContext& context,std::optional<int> left={}){
        if(!anchor||!anchor->isShowing()||!matches(context)||!routingReady()||
           physicalSnapshot.getProperty("driverReadbackStale",false)!=juce::var(false))return;
        const auto* strip=dynamic_cast<NativeMixerStrip*>(anchor.getComponent());
        if(strip&&strip->identity()!=channel)return;
        const auto pins=verifiedPhysicalPins(physicalSnapshot,false);
        if(pins.size()<2||(left&&!pins.contains(*left)))return;
        auto menu=makeMixerSvgMenu();
        menu.addSectionHeader(left?"Select right input to apply stereo pair":"Custom stereo: select left input");
        for(const auto& [n,label]:pins)if(!left||*left!=n)
            menu.addItem(n+1,juce::String(left?"Apply R ":"L ")+juce::String(n+1)+" - "+label);
        auto options=juce::PopupMenu::Options().withTargetComponent(anchor.getComponent());
        if(strip)options=options.withTargetScreenArea(strip->routeMenuBounds(0));
        const auto anchorId=anchor->getComponentID();
        menu.showMenuAsync(options,[safe=juce::Component::SafePointer<NativeMixerBank>(this),anchor,context,channel,left,pins,anchorId](int n){
            if(n<=0||!safe||!anchor||!anchor->isShowing()||anchor->getComponentID()!=anchorId||!safe->matches(context)||!safe->routingReady()||
               pinnedInputChanged(safe->physicalSnapshot,pins))return;
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(anchor.getComponent());strip&&strip->identity()!=channel)return;
            if(!left){safe->showCustomStereoMenu(channel,anchor,context,n-1);return;}
            const auto choice=customStereoInputChoice(safe->projection,safe->physicalSnapshot,channel,*left,n-1);
            if(!choice||physicalChoiceMatches(safe->physicalSnapshot,channel,false,*choice))return;
            auto q=safe->physical.begin(safe->projection,safe->physicalSnapshot,channel,false,*choice,now());
            if(q.isObject()){safe->busPatch.status.clear();auto send=safe->onIntent;send(std::move(q));}
        });
    }
    static bool pinnedInputChanged(const juce::var& s,const std::map<int,juce::String>& opened){
        return s.getProperty("driverReadbackStale",false)!=juce::var(false)||verifiedPhysicalPins(s,false)!=opened;
    }
    struct ApplicationPicker {
        juce::Component::SafePointer<juce::Component> anchor;
        juce::Component::SafePointer<NativeMixerStrip> strip;
        juce::String anchorId;
        MenuContext context;
        std::uint64_t channel{};
    };
    std::optional<ApplicationPicker> applicationPicker;
    juce::String applicationInputRequest;
    bool applicationPickerCurrent(const ApplicationPicker& target)const{
        return target.anchor&&target.anchor->isShowing()&&target.anchor->getComponentID()==target.anchorId&&
            (!target.strip||target.strip->identity()==target.channel)&&projection.find(target.channel)&&
            matches(target.context)&&bool(physicalSnapshot.getProperty("applicationInputAvailable",false));
    }
    void showApplicationInputStatus(juce::String message){
        physical.status=std::move(message);
        repaint(0,0,getWidth(),commandHeight);repaintStatus();
    }
    void sendApplicationInput(const ApplicationPicker& target,const char* action,
                              const juce::String& lease={},int index=-1){
        if(!onIntent||!applicationPickerCurrent(target))return;
        const bool listing=juce::String(action)=="applicationInputList";
        applicationPicker=listing?std::optional<ApplicationPicker>{target}:std::nullopt;
        applicationInputRequest="app-in-svg-"+juce::Uuid().toDashedString();
        auto request=std::make_unique<juce::DynamicObject>();
        request->setProperty("action",action);
        request->setProperty("requestId",applicationInputRequest);
        request->setProperty("channelId",decimalText(target.channel));
        request->setProperty("deviceEpoch",decimalText(target.context.epoch));
        request->setProperty("graphRevision",decimalText(target.context.revision));
        request->setProperty("rosterRevision",decimalText(target.context.roster));
        if(index>=0){request->setProperty("lease",lease);request->setProperty("index",index);}
        showApplicationInputStatus(listing?"Finding running applications...":
            index>=0?"Connecting application audio...":"Stopping application audio...");
        auto dispatch=onIntent;dispatch(juce::var(request.release()));
    }
    void refreshExtOutputDevices(){
        if(!onIntent)return;
        auto request=std::make_unique<juce::DynamicObject>();
        request->setProperty("action","routingExternalWasapiInventory");
        auto dispatch=onIntent;dispatch(juce::var(request.release()));
    }
    void showLogicalExternalMenu(std::uint64_t id,juce::Component* anchor){
        const auto port=logicalExternalPortId(physicalSnapshot,id);
        const auto registry=logicalRegistry(physicalSnapshot,true);
        const auto revision=registry.getProperty("revision",{}).toString();
        LogicalIoDraft clear;
        clear.output=true;clear.confirmed=true;clear.operation="CLEAR";clear.channel=decimalText(id);
        if(port.isEmpty()||!logicalAllowed(clear))return;
        auto menu=makeStripRouteSvgMenu();
        const auto assigned=logicalPort(registry,port).getProperty("name",{}).toString();
        if(assigned.isNotEmpty())menu.addSectionHeader(assigned);
        menu.addItem(1,"Disconnect EXT");
        const auto context=menuContext();
        auto target=juce::Component::SafePointer<juce::Component>(anchor?anchor:this);
        auto options=juce::PopupMenu::Options().withTargetComponent(target.getComponent());
        if(auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent())){
            const auto bounds=strip->routeMenuBounds(2);
            options=options.withTargetScreenArea(bounds).withMinimumWidth(bounds.getWidth());
        }
        const auto targetId=target->getComponentID();
        menu.showMenuAsync(options,
            [safe=juce::Component::SafePointer<NativeMixerBank>(this),target,targetId,context,id,port,revision,clear](int n){
                if(n!=1||!safe||!target||!target->isShowing()||target->getComponentID()!=targetId||
                   !safe->matches(context)||logicalExternalPortId(safe->physicalSnapshot,id)!=port)return;
                if(auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent());strip&&strip->identity()!=id)return;
                safe->editLogical(clear,context.epoch,context.workspace,context.revision,context.roster,revision);
            });
    }
    void showPhysicalMenu(std::uint64_t id,bool ext,juce::Component* anchor=nullptr,int pin=-1,bool includeInternal=false,const juce::var& inputInventory={}){
        if(!onIntent)return;
        if(ext&&hasLogicalOutputReference(physicalSnapshot,id)){
            if(pin<0)showLogicalExternalMenu(id,anchor);
            return;
        }
        auto* stripAnchor=dynamic_cast<NativeMixerStrip*>(anchor);
        const auto* row=projection.find(id);
        if(ext&&pin<0&&stripAnchor&&row&&extRequiresPlaybackSetup(projection)){
            // EXT enumeration cannot establish a primary clock. Offer the real
            // MAIN chooser without inventing or silently replacing any route.
            auto menu=makeStripRouteSvgMenu();
            menu.addSectionHeader("EXT outputs");
            menu.addItem(1,"Choose MAIN output...");
            const auto saved=wasapiExtRoute(physicalSnapshot,id).getProperty("name",{}).toString();
            menu.addItem(2,saved.isNotEmpty()?saved+" (waiting)":"EXT is waiting for audio",false,false);
            const auto bounds=stripAnchor->routeMenuBounds(2);
            const auto scope=menuContext();
            const auto strip=juce::Component::SafePointer<NativeMixerStrip>(stripAnchor);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(bounds).withMinimumWidth(bounds.getWidth()),
                [safe=juce::Component::SafePointer<NativeMixerBank>(this),strip,scope,id](int choice){
                    if(choice!=1||!safe||!strip||!strip->isShowing()||strip->identity()!=id||
                       !safe->wireMatches(scope)||!extRequiresPlaybackSetup(safe->projection)||!safe->onPickMainOutput)return;
                    for(const auto& main:safe->strips)if(main->identity()==safe->projection.main&&main->isShowing()){
                        safe->onPickMainOutput(*main);
                        return;
                    }
                });
            return;
        }
        if(!ext&&anchor&&(stripAnchor||includeInternal)&&matrixInternalSourceEditable(id)){
            auto menu=makeStripRouteSvgMenu();
            menu.addItem(1,"None",true,row->source=="None");
            menu.addItem(2,"Music Player",true,row->source=="Music Player");
            menu.addItem(3,"SoundPad",true,row->source=="SoundPad");
            const auto bounds=stripAnchor?stripAnchor->routeMenuBounds(0):anchor->getScreenBounds();
            const auto context=menuContext();
            const auto target=juce::Component::SafePointer<juce::Component>(anchor);
            const auto targetId=anchor->getComponentID();
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(bounds).withMinimumWidth(bounds.getWidth()),
                [safe=juce::Component::SafePointer<NativeMixerBank>(this),target,targetId,context,id](int choice){
                    if(choice<1||choice>3||!safe||!target||!target->isShowing()||target->getComponentID()!=targetId||
                       !safe->wireMatches(context)||!safe->matrixInternalSourceEditable(id))return;
                    if(auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent());strip&&strip->identity()!=id)return;
                    const auto* row=safe->projection.find(id);
                    constexpr std::array<const char*,3> labels{"None","Music Player","SoundPad"};
                    if(row&&row->source!=labels[std::size_t(choice-1)])
                        safe->send(id,"SET_INTERNAL_SOURCE",juce::String(choice-1),0);
                });
            return;
        }
        auto choices=!ext&&(stripAnchor||includeInternal)&&pin<0?mixerInputChoices(projection,physicalSnapshot,id):physicalChoices(projection,physicalSnapshot,id,ext);
        if(pin>=0)choices.erase(std::remove_if(choices.begin(),choices.end(),[pin](const auto& c){return c.mode!="NONE"&&c.left!=pin&&c.right!=pin;}),choices.end());
        const auto wasapi=ext&&pin<0?wasapiExtChoices(projection,physicalSnapshot,id):std::vector<WasapiExtChoice>{};
        const auto wasapiRoute=ext&&pin<0?wasapiExtRoute(physicalSnapshot,id):juce::var{};
        constexpr int refreshExtDevices=45998,inactiveInputStart=47000,captureStart=48000,auxLimiterItem=45997;
        const auto auxLimiter=ext&&stripAnchor&&row&&row->role=="GROUP"?
            physicalRow(physicalSnapshot.getProperty("graph",{}).getProperty("channels",{}),id,"id")
                .getProperty("controls",{}).getProperty("auxOutputLimiter",{}):juce::var{};
        std::vector<PhysicalChoice> inactiveInputs;
        juce::StringArray captureDevices;
        if(!ext&&stripAnchor&&row&&row->role=="INPUT"&&onActivateStripInput&&physicalPatchAdmitted(projection,physicalSnapshot)){
            const auto d=physicalSnapshot.getProperty("device",{});
            const auto a=inputInventory.getProperty("active",{});
            const auto names=a.getProperty("inputNames",{});
            const auto mask=a.getProperty("enabledInputs",{});
            const auto backend=a.getProperty("backend",{}).toString();
            if(onPickStripCaptureDevice&&backend.startsWith("Windows Audio")&&
               a.getProperty("captureDevice",{}).toString().isEmpty()&&
               a.getProperty("playbackDevice",{}).toString().isNotEmpty()&&
               juce::var(a.getProperty("deviceGeneration",{}).toString())==d.getProperty("epoch",{})){
                const auto types=inputInventory.getProperty("types",{});
                if(const auto* rows=types.getArray())for(const auto& type:*rows){
                    if(type.getProperty("name",{}).toString()!=backend||type.getProperty("separate",{})!=juce::var(true))continue;
                    const auto ins=type.getProperty("inputs",{});
                    if(const auto* devices=ins.getArray())for(const auto& device:*devices)
                        if(device.isString()&&device.toString().isNotEmpty())captureDevices.addIfNotAlreadyThere(device.toString());
                    break;
                }
            }
            if(names.isArray()&&mask.isArray()&&a.getProperty("open",{})==juce::var(true)&&
                a.getProperty("driverReadbackStale",{})==juce::var(false)&&
                juce::var(a.getProperty("deviceGeneration",{}).toString())==d.getProperty("epoch",{})&&
                a.getProperty("captureDevice",{})==d.getProperty("captureDevice",{})&&
                a.getProperty("backend",{})==d.getProperty("backend",{}))
                for(int pin=0;pin<std::min(names.size(),64);++pin){
                    const auto name=names[pin].toString();
                    if(name.isNotEmpty()&&!mask.getArray()->contains(juce::var(pin)))
                        inactiveInputs.push_back({name,"MONO",pin,-1});
                }
        }
        if(choices.empty()&&wasapi.empty()&&!wasapiRoute.isObject()&&!auxLimiter.isBool()){
            if(!stripAnchor||!projection.find(id))return;
            auto menu=makeStripRouteSvgMenu();
            if(ext){menu.addSectionHeader("EXT outputs");menu.addItem(refreshExtDevices,"Refresh playback devices");}
            menu.addItem(1,ext?"No playback device ready":"No input ready",false);
            const auto anchor=stripAnchor->routeMenuBounds(ext?2:0);
            const auto strip=juce::Component::SafePointer<NativeMixerStrip>(stripAnchor);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(anchor).withMinimumWidth(anchor.getWidth()),
                [safe=juce::Component::SafePointer<NativeMixerBank>(this),strip,id](int choice){
                    if(!safe||!strip||!strip->isShowing()||strip->identity()!=id)return;
                    if(choice==refreshExtDevices)safe->refreshExtOutputDevices();
                });
            return;
        }
        auto menu=stripAnchor?makeStripRouteSvgMenu():makeRoutingSvgMenu();
        const auto makeChildMenu=[stripAnchor]{return stripAnchor?makeStripRouteSvgMenu():makeRoutingSvgMenu();};
        if(ext&&!choices.empty()){
            const auto playback=physicalSnapshot.getProperty("device",{}).getProperty("playbackDevice",{}).toString();
            menu.addSectionHeader(playback.isNotEmpty()?playback+juce::String::fromUTF8(" · ASIO"):
                juce::String("Active ASIO output"));
        }else if(!ext&&!stripAnchor)menu.addSectionHeader(juce::String::fromUTF8("IN · Physical input"));
        // Presets are aliases for the exact same admitted physical choices.
        // Pin matrix clicks deliberately remain pin-specific.
        const auto named=pin<0&&readNamedPresets?
            namedRecallChoices(projection,physicalSnapshot,id,ext,readNamedPresets(physicalSnapshot)):std::vector<NamedRecallChoice>{};
        constexpr int wasapiStart=46000,wasapiNone=45999;
        if(wasapiRoute.isObject()&&(choices.empty()||
           !physicalRow(physicalSnapshot.getProperty("externalOutputs",{}),id,"channelId").isObject()))
            menu.addItem(wasapiNone,"None",true,false);
        else if(!choices.empty())
            menu.addItem(1,choices.front().label,true,physicalChoiceMatches(physicalSnapshot,id,ext,choices.front()));
        else if(ext)
            menu.addItem(wasapiNone,"None",false,true);
        if(!named.empty()){
            auto presets=makeChildMenu();
            for(std::size_t i=0;i<named.size();++i){
                const auto& n=named[i];
                presets.addItem(int(choices.size()+i+1),n.name+juce::String::fromUTF8(" · ")+n.physical.label+(ext?" (confirm)":""),
                    true,physicalChoiceMatches(physicalSnapshot,id,ext,n.physical));
            }
            menu.addSubMenu("Named presets",presets);menu.addSeparator();
        }
        auto internal=makeChildMenu(),mono=makeChildMenu(),stereo=makeChildMenu();
        for(std::size_t i=1;i<choices.size();++i){
            const auto& c=choices[i];
            const auto label=c.label;
            auto& target=(stripAnchor||(!ext&&includeInternal))?menu:(c.mode=="PLAYER"||c.mode=="BROWSER")?internal:c.mode=="MONO"?mono:stereo;
            if(!ext&&includeInternal&&!stripAnchor&&(i==1||choices[i-1].mode!=c.mode))
                menu.addSectionHeader(c.mode=="MONO"?"Mono inputs":c.mode=="STEREO"?"Stereo inputs":"Internal sources");
            target.addItem(int(i+1),label,true,physicalChoiceMatches(physicalSnapshot,id,ext,c));
        }
        for(std::size_t i=0;i<inactiveInputs.size();++i){
            const auto& input=inactiveInputs[i];
            menu.addItem(inactiveInputStart+int(i),"IN "+juce::String(input.left+1)+" - "+input.label);
        }
        for(int i=0;i<captureDevices.size();++i)menu.addItem(captureStart+i,captureDevices[i]);
        if(internal.getNumItems()>0)menu.addSubMenu("Internal sources",internal);
        if(mono.getNumItems()>0)menu.addSubMenu("Mono inputs",mono);
        if(stereo.getNumItems()>0)menu.addSubMenu(ext?"Stereo outputs":"Stereo inputs",stereo);
        if(ext&&choices.size()==1&&wasapi.empty())menu.addItem(45001,"No free stereo output pair",false,false);
        const auto selectedExt=wasapiRoute.getProperty("endpointId",{}).toString();
        const auto selectedExtName=wasapiRoute.getProperty("name",{}).toString();
        const auto extState=wasapiRoute.getProperty("state",{}).toString();
        const bool showRetainedExt=selectedExt.isNotEmpty()&&selectedExtName.isNotEmpty()&&
            std::none_of(wasapi.begin(),wasapi.end(),[&](const auto& option){return option.id==selectedExt;});
        if(!wasapi.empty()||showRetainedExt){
            menu.addSectionHeader("WASAPI");
            if(showRetainedExt)
                menu.addItem(45004,selectedExtName+(extState=="active"?" (in use)":
                    extState=="pending"?" (connecting)":" (not connected)"),false,extState=="active");
            for(std::size_t i=0;i<wasapi.size();++i){
                const bool current=selectedExt==wasapi[i].id;
                const auto label=wasapi[i].speaker?wasapi[i].name+" (SUM DLMS)":wasapi[i].name;
                menu.addItem(wasapiStart+int(i),label+(current?
                    (extState=="active"?" (in use)":extState=="pending"?" (connecting)":" (last selected)"):""),
                    !current||extState!="active",current&&extState=="active");
            }
        }
        if(ext&&pin<0){
            menu.addSeparator();
            if(auxLimiter.isBool())menu.addItem(auxLimiterItem,"AUX EXT peak limiter (-2 dBFS)",true,bool(auxLimiter));
            menu.addItem(refreshExtDevices,"Refresh playback devices");
        }
        constexpr int customStereoId=45000,appListId=45002,appStopId=45003;
        if(!ext&&anchor&&(stripAnchor||includeInternal)&&pin<0&&row&&row->role=="INPUT"&&
           bool(physicalSnapshot.getProperty("applicationInputAvailable",false))){
            menu.addItem(appListId,"From Application...");
            const auto graph=physicalSnapshot.getProperty("graph",{});
            const auto source=physicalRow(graph.getProperty("channels",{}),id,"id").getProperty("source",{});
            if(source.getProperty("sourceFormat",{}).toString()=="APPLICATION"||
               decimalId(physicalSnapshot.getProperty("applicationInputWaitingChannel",{}))==id)
                menu.addItem(appStopId,"Stop application audio");
        }
        if(!ext&&pin<0&&verifiedPhysicalPins(physicalSnapshot,false).size()>1)
            menu.addItem(customStereoId,"Custom stereo L/R...");
        const auto context=menuContext();
        auto target=juce::Component::SafePointer<juce::Component>(anchor?anchor:this);
        auto options=juce::PopupMenu::Options().withTargetComponent(target.getComponent());
        if(auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent()))
            options=options.withTargetScreenArea(strip->routeMenuBounds(ext?2:0)).withMinimumWidth(strip->routeMenuBounds(ext?2:0).getWidth());
        const auto targetId=target->getComponentID();
        menu.showMenuAsync(options,
            [safe=juce::Component::SafePointer<NativeMixerBank>(this),target,context,id,ext,targetId,choices=std::move(choices),named,wasapi,inactiveInputs=std::move(inactiveInputs),captureDevices,auxLimiter](int n){
                if(!safe||!target||!target->isShowing()||target->getComponentID()!=targetId||n<=0)return;
                if(auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent());strip&&strip->identity()!=id)return;
                if(!safe->matches(context)||!safe->routingReady()){
                    safe->showApplicationInputStatus("Audio routing changed. Open the picker and choose again.");return;
                }
                if(!ext&&n>=captureStart&&n-captureStart<captureDevices.size()){
                    if(safe->onPickStripCaptureDevice)safe->onPickStripCaptureDevice(id,captureDevices[n-captureStart]);
                    return;
                }
                if(!ext&&n>=inactiveInputStart&&std::size_t(n-inactiveInputStart)<inactiveInputs.size()){
                    const auto& input=inactiveInputs[std::size_t(n-inactiveInputStart)];
                    if(safe->onActivateStripInput)safe->onActivateStripInput(id,input.left,input.label);
                    return;
                }
                if(ext&&hasLogicalOutputReference(safe->physicalSnapshot,id))return;
                if(ext&&n==auxLimiterItem&&auxLimiter.isBool()){
                    const auto current=physicalRow(safe->physicalSnapshot.getProperty("graph",{}).getProperty("channels",{}),id,"id")
                        .getProperty("controls",{}).getProperty("auxOutputLimiter",{});
                    if(current!=auxLimiter||!safe->onIntent)return;
                    auto request=std::make_unique<juce::DynamicObject>();
                    request->setProperty("action","routingAuxOutputLimiter");
                    request->setProperty("channelId",decimalText(id));
                    request->setProperty("deviceEpoch",decimalText(context.epoch));
                    request->setProperty("revision",decimalText(context.revision));
                    request->setProperty("rosterRevision",decimalText(context.roster));
                    request->setProperty("workspaceGeneration",decimalText(context.workspace));
                    request->setProperty("enabled",!bool(auxLimiter));
                    safe->onIntent(juce::var(request.release()));return;
                }
                if(ext&&n==refreshExtDevices){safe->refreshExtOutputDevices();return;}
                if(ext&&(n==wasapiNone||(n>=wasapiStart&&std::size_t(n-wasapiStart)<wasapi.size()))){
                    const auto selectedWasapi=wasapiExtRoute(safe->physicalSnapshot,id);
                    juce::String endpoint;
                    if(n!=wasapiNone){
                        const auto latest=wasapiExtChoices(safe->projection,safe->physicalSnapshot,id);
                        const auto& chosen=wasapi[static_cast<std::size_t>(n-wasapiStart)];
                        if(std::find(latest.begin(),latest.end(),chosen)==latest.end())return;
                        endpoint=chosen.id;
                    }else if(!selectedWasapi.isObject())return;
                    auto request=std::make_unique<juce::DynamicObject>();
                    request->setProperty("action","routingExternalWasapiOutput");
                    request->setProperty("requestId","ext-wasapi-"+juce::Uuid().toDashedString());
                    request->setProperty("channelId",decimalText(id));
                    request->setProperty("deviceEpoch",decimalText(context.epoch));
                    request->setProperty("revision",decimalText(context.revision));
                    request->setProperty("rosterRevision",decimalText(context.roster));
                    request->setProperty("workspaceGeneration",decimalText(context.workspace));
                    request->setProperty("endpointId",endpoint);
                    auto dispatch=safe->onIntent;
                    if(dispatch)dispatch(juce::var(request.release()));
                    return;
                }
                if(!ext&&(n==appListId||n==appStopId)){
                    auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent());
                    safe->sendApplicationInput({target,juce::Component::SafePointer<NativeMixerStrip>(strip),targetId,context,id},
                        n==appListId?"applicationInputList":"applicationInputStop");
                    return;
                }
                if(!ext&&n==customStereoId){safe->showCustomStereoMenu(id,target,context);return;}
                PhysicalChoice choice;
                const auto index=std::size_t(n-1);
                if(index<choices.size())choice=choices[index];
                else{
                    const auto preset=index-choices.size();
                    if(preset>=named.size()||!safe->readNamedPresets)return;
                    const auto current=namedRecallChoices(safe->projection,safe->physicalSnapshot,id,ext,safe->readNamedPresets(safe->physicalSnapshot));
                    if(std::find(current.begin(),current.end(),named[preset])==current.end()){
                        safe->physical.status=juce::String::fromUTF8("Preset changed or unavailable · reopen routing menu");
                        safe->repaint(0,0,safe->getWidth(),safe->commandHeight);return;
                    }
                    choice=named[preset].physical;
                }
                auto request=safe->physical.begin(safe->projection,safe->physicalSnapshot,id,ext,choice,now());
                if(request.isObject()){safe->busPatch.status.clear();safe->repaint(0,0,safe->getWidth(),safe->commandHeight);auto callback=safe->onIntent;callback(request);}
            });
    }
    void showOutMenu(std::uint64_t id,juce::Component* anchor=nullptr){
        auto* source=projection.find(id);
        if(!source)return;
        if(source->role=="MAIN"){
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(anchor);strip&&onPickMainOutput)
                onPickMainOutput(*strip);
            return;
        }
        if(!wireReady()||!projection.allows(*source,"APPLY_WIRE_TRANSACTION"))return;
        auto menu=dynamic_cast<NativeMixerStrip*>(anchor)?makeStripRouteSvgMenu():makeRoutingSvgMenu();std::vector<std::uint64_t> targets;
        std::uint64_t primary=0;
        for(const auto& e:projection.edges)if(e.from==id&&e.to==source->out&&e.primary&&e.enabled){if(primary){primary=0;break;}primary=e.id;}
        menu.addItem(1,"None (source only)",primary!=0,source->out==0);
        for(const auto& c:projection.channels)if(c.id!=id&&(c.role=="MAIN"||c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN")){
            targets.push_back(c.id);menu.addItem(int(targets.size()+1),c.name,true,c.id==source->out);
        }
        const auto context=menuContext();juce::Component::SafePointer<NativeMixerBank> safe(this);
        auto target=juce::Component::SafePointer<juce::Component>(anchor?anchor:this);
        auto options=juce::PopupMenu::Options().withTargetComponent(target.getComponent());
        if(auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent()))
            options=options.withTargetScreenArea(strip->routeMenuBounds(1)).withMinimumWidth(strip->routeMenuBounds(1).getWidth());
        menu.showMenuAsync(options,[safe,target,context,id,primary,targets=std::move(targets)](int n){
            if(!safe||!target||!target->isShowing()||!safe->wireMatches(context))return;
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(target.getComponent());strip&&strip->identity()!=id)return;
            if(n==1&&primary)safe->send(id,"WIRE_CLEAR_PRIMARY",{},primary);
            else if(n>1&&std::size_t(n-2)<targets.size())safe->send(id,"WIRE_ROUTE_ONLY",decimalText(targets[std::size_t(n-2)]),0);
        });
    }
    void showConnectMenu(std::uint64_t id,juce::Point<int> screenPoint){
        if(!wireReady()){showControlMenu(id,"EDIT_IDENTITY",screenPoint);return;}
        const auto links=navigatorLinks(id);
        select(id);dismissWireBusChoice();
        auto menu=makeContextSvgMenu(true);std::vector<std::pair<std::uint64_t,NavigatorLink>> targets;
        for(const auto& c:projection.channels){
            const auto row=links.find(c.id);
            if(row==links.end()||(row->second!=NavigatorLink::send&&row->second!=NavigatorLink::choice))continue;
            targets.emplace_back(c.id,row->second);menu.addItem(int(targets.size()),"Connect to "+c.name);
        }
        const auto deleteTargets=appendChannelDelete(menu,id);
        if(menu.getNumItems()==0)return;
        const auto context=menuContext();juce::Component::SafePointer<NativeMixerBank> safe(this);
        const auto anchor=getLocalPoint(nullptr,screenPoint);
        menu.showMenuAsync(pointerMenu(screenPoint),[safe,context,id,anchor,targets=std::move(targets),deleteTargets](int n){
            if(!safe||n<=0)return;
            if(n==deleteTrackItem){safe->deleteAudioTracks(deleteTargets,context);return;}
            if(!safe->wireMatches(context)||!safe->wireReady()||std::size_t(n)>targets.size())return;
            const auto [target,link]=targets[std::size_t(n-1)];
            if(link==NavigatorLink::choice)safe->proposeWireBus(id,target,anchor);
            else safe->send(id,"WIRE_CONNECT",decimalText(target),0);
        });
    }
    bool hasSofWorkspace()const{
        return (projection.admitted||(projection.logicalOnly&&projection.logicalToken.isNotEmpty()))&&
               projection.ops.contains("SET_WIRE_GAIN");
    }
    static bool isSendsDestination(const ChannelView& row){
        // AUX and FX Return share the canonical FX_RETURN role.
        return row.known&&(row.role=="GROUP"||row.role=="FX_RETURN");
    }
    bool canTargetSendMix(const ChannelView& row)const{
        if(isSendsDestination(row))return true;
        // Keep legal intentional returns to an audio channel; a plain input
        // without an accepted parallel send is not advertised as a mix bus.
        return row.known&&row.role=="INPUT"&&std::any_of(projection.edges.begin(),projection.edges.end(),
            [&row](const auto& edge){return edge.to==row.id&&edge.enabled&&!edge.primary;});
    }
    bool sofAddEligible(std::uint64_t source){
        if(sofEligibilityTarget!=sof||sofEligibilityRevision!=projection.revision||
           sofEligibilityContext!=scalarContext()||sofEligibilityToken!=projection.logicalToken){
            sofEligibilityTarget=sof;sofEligibilityRevision=projection.revision;
            sofEligibilityContext=scalarContext();sofEligibilityToken=projection.logicalToken;
            sofEligibility=navigatorBusSources(sof);
        }
        const auto found=sofEligibility.find(source);
        return found!=sofEligibility.end()&&found->second==NavigatorLink::choice;
    }
    std::unordered_map<std::uint64_t,NavigatorLink> sofEligibility;
    std::uint64_t sofEligibilityTarget=0,sofEligibilityRevision=0;
    ScalarContext sofEligibilityContext{};
    juce::String sofEligibilityToken;
    bool canAddSilentSofSend(std::uint64_t source,std::uint64_t target)const{
        const auto* destination=projection.find(target);
        if(!destination||!canTargetSendMix(*destination)||!hasSofWorkspace()||!wireReady())return false;
        const auto links=navigatorLinks(source);
        const auto link=links.find(target);
        return link!=links.end()&&(link->second==NavigatorLink::send||link->second==NavigatorLink::choice);
    }
    void setSendsOnFaders(std::uint64_t destination){
        if(sof==destination)return;
        if(destination){
            const auto* row=projection.find(destination);
            if(!row||!canTargetSendMix(*row)||!hasSofWorkspace())return;
        }
        cancelFxDrag();dismissFxPicker();cancelWireDraft();dismissWireBusChoice();
        queue.dropUnfinished();
        sof=destination;
        rebind();repaint(0,0,getWidth(),commandHeight);repaintStatus();
    }
    std::uint64_t selectedSendDestination()const{
        if(const auto* row=projection.find(soundPadSelected?0:visualSelection?visualSelection:selection);
           row&&isSendsDestination(*row))return row->id;
        for(const auto& e:projection.edges)
            if(e.id==selectedEdge&&e.enabled&&!e.primary)
                if(const auto* row=projection.find(e.to);row&&canTargetSendMix(*row))return e.to;
        return 0;
    }
    bool selectAcceptedWire(std::uint64_t id){
        for(const auto& e:projection.edges)if(e.id==id&&e.enabled&&e.to!=projection.main){
            if(selectedEdge!=id||selection!=e.from||visualSelection!=e.from||soundPadSelected){
                soundPadSelected=false;if(soundPad)soundPad->setVisualSelected(false);
                queue.dropUnfinished();selection=visualSelection=e.from;selectedEdge=id;
                // Wire inspection never silently changes the active Send Mix.
                layoutDirty=true;rebind();
            }
            return true;
        }
        return false;
    }
    void showEdgeMenu(std::uint64_t id){
        auto it=std::find_if(projection.edges.begin(),projection.edges.end(),[&](const auto& e){return e.id==id&&e.enabled&&e.to!=projection.main;});
        if(it==projection.edges.end())return;
        const auto edge=*it;const auto* owner=projection.find(edge.from);if(!owner)return;
        selectAcceptedWire(id);
        const bool canRemove=wireReady()&&projection.allows(*owner,MixerIntentGate::projectedOp(projection,edge.primary?"WIRE_CLEAR_PRIMARY":"WIRE_REMOVE"));
        auto menu=makeRoutingSvgMenu();
        menu.addItem(1,"Remove WIRE",canRemove);
        if(!edge.primary){
            menu.addItem(2,edge.tap=="PRE_FADER"?"Set POST":"Set PRE",wireReady()&&projection.allows(*owner,MixerIntentGate::projectedOp(projection,"WIRE_TAP")));
            menu.addItem(3,edge.sendEnabled?"Send OFF":"Send ON",wireReady()&&projection.allows(*owner,"SET_SEND_ENABLED"));
        }
        auto context=menuContext();juce::Component::SafePointer<NativeMixerBank> safe(this);
        const auto at=juce::Desktop::getMousePosition();
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({at.x,at.y,1,1}),[safe,context,edge](int n){
            if(!safe||!safe->wireMatches(context))return;
            if(n==1)safe->send(edge.from,edge.primary?"WIRE_CLEAR_PRIMARY":"WIRE_REMOVE",{},edge.id);
            else if(!edge.primary&&n==2)safe->send(edge.from,"WIRE_TAP",edge.tap=="PRE_FADER"?"POST_FADER":"PRE_FADER",edge.id);
            else if(!edge.primary&&n==3)safe->send(edge.from,"SET_SEND_ENABLED",!edge.sendEnabled,edge.id);
        });
    }
    void select(std::uint64_t id){if(selection!=id){cancelWireDraft();dismissWireBusChoice();queue.dropUnfinished();selection=id;selectedEdge=0;layoutDirty=true;rebind();}}
    static juce::String bankLabel(BankRange range){
        if(!range.first)return "CH";
        return "CH "+juce::String(static_cast<int>(range.first)).paddedLeft('0',2)+
            juce::String::charToString(0x2013)+juce::String(static_cast<int>(range.last)).paddedLeft('0',2);
    }
    void selectBank(std::size_t candidate){
        if(candidate>=bankCount(normalCount(),capacity())||candidate==page)return;
        cancelWireDraft();dismissWireBusChoice();queue.dropUnfinished();page=candidate;layoutDirty=true;rebind();
    }
    void showFilterMenu(){
        auto menu=makeMixerSvgMenu();
        for(std::size_t i=0;i<filterLabels.size();++i)
            menu.addItem(int(i+1),filterLabels[i],true,int(channelFilter)==int(i));
        juce::Component::SafePointer<NativeMixerBank> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&filter),
            [safe](int choice){
                if(!safe||!safe->isShowing()||!safe->mixerRibbonVisible||choice<1||
                   choice>int(filterLabels.size())||int(safe->channelFilter)==choice-1)return;
                safe->cancelWireDraft();safe->queue.dropUnfinished();
                const auto next=static_cast<ChannelFilter>(choice-1);
                if(next!=safe->channelFilter){safe->groupMembers.clear();safe->groupAnchor=0;}
                safe->channelFilter=next;
                safe->filter.setButtonText(filterLabels[std::size_t(choice-1)]);
                safe->layoutDirty=true;safe->rebind();
            });
    }
    void showBankMenu(){
        const auto cap=capacity(),count=normalCount(),pages=bankCount(count,cap);
        if(pages<=1)return;
        const auto epoch=projection.epoch,roster=projection.roster,workspace=projection.workspace;
        const auto visibleFilter=channelFilter;
        auto menu=makeMixerSvgMenu();
        for(std::size_t i=0;i<pages;++i)
            menu.addItem(static_cast<int>(i+1),bankLabel(bankRange(i,count,cap)),true,i==page);
        juce::Component::SafePointer<NativeMixerBank> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bankSelect),
            [safe,cap,count,epoch,roster,workspace,visibleFilter](int chosen){
                if(!safe||!safe->isShowing()||!safe->mixerRibbonVisible||chosen<=0||
                   cap!=safe->capacity()||epoch!=safe->projection.epoch||
                   roster!=safe->projection.roster||workspace!=safe->projection.workspace||
                   count!=safe->normalCount()||visibleFilter!=safe->channelFilter)return;
                safe->selectBank(static_cast<std::size_t>(chosen-1));
            });
    }
    std::vector<std::uint64_t> groupMembers;
    std::uint64_t groupAnchor=0;
    void syncGroupSelection(){
        for(auto& strip:strips)
            strip->paintGroupMember(std::find(groupMembers.begin(),groupMembers.end(),strip->identity())!=groupMembers.end());
        if(onGroupSelectionState)onGroupSelectionState(groupMembers.size(),
            groupMembers.size()>=2&&stripCreationAvailable(MixerStripKind::group,now()));
    }
    std::uint64_t visualSelection=0;
    bool soundPadSelected=false;
    void selectSoundPad(){
        if(!soundPad||soundPadSelected)return;
        soundPadSelected=true;
        for(auto& strip:strips)strip->setVisualSelected(false);
        soundPad->setVisualSelected(true);
        if(fold.wire)refreshWireProjection(paintedLayout);
    }
    void selectVisual(std::uint64_t id){
        if(!id||!projection.find(id)||(id==visualSelection&&!soundPadSelected))return;
        soundPadSelected=false;
        if(soundPad)soundPad->setVisualSelected(false);
        visualSelection=id;
        for(auto& strip:strips)strip->setVisualSelected(strip->identity()==id);
        if(fold.wire)refreshWireProjection(paintedLayout);
    }
    void rebind(){
        const auto* mix=projection.find(sof);
        const auto sofLabel=mix?"Send mix: "+mix->name+" (MAIN MIX returns to channel levels)":juce::String("Sends on faders");
        const auto activeLabel=mix?juce::String("SEND"):juce::String("SOF");
        if(sofRibbon.getButtonText()!=activeLabel)sofRibbon.setButtonText(activeLabel);
        const auto busLabel=mix?"Change send bus: "+mix->name:juce::String("Input gain");
        if(gain.getTitle()!=busLabel){gain.setTitle(busLabel);gain.setTooltip(busLabel);}
        if(sofRibbon.getTooltip()!=sofLabel){sofRibbon.setTooltip(sofLabel);sofRibbon.setTitle(sofLabel);}
        if(paintedSofBadge!=sof){
            paintedSofBadge=sof;
            updateProcessingViewFace();
            if(onMixerRibbonBadgeChanged)onMixerRibbonBadgeChanged();
        }
        syncFxManagerInsert();
        if(visualSelection&&!projection.find(visualSelection))visualSelection=0;
        const auto count=normalCount(),cap=capacity();
        if(paintedCapacity&&paintedCapacity!=cap)page=reflowBank(page,paintedCapacity,cap,count);
        paintedCapacity=cap;
        page=std::min(page,bankCount(count,cap)-1);
        std::array<const ChannelView*, 25> visible{};
        std::size_t size = 0, i = 0;
        for (const auto& c : projection.channels)
            if (includedInBank(c)) {
                if (i >= page * cap && i < (page + 1) * cap) visible[size++] = &c;
                ++i;
            }
        if (auto* main = projection.find(projection.main)) visible[size++] = main;
        while (strips.size() > size){cancelFxDrag();strips.pop_back();}
        while(strips.size()<size){
            auto s=std::make_unique<NativeMixerStrip>(art,[this](auto id,const auto& op,auto v,auto edge,bool final){sendStrip(id,op,v,edge,final);},[this](auto id){select(id);},panelLook);
            s->onGroupPick=[this](auto id,juce::ModifierKeys mods){pickGroupMember(id,mods);};
            s->onVisualSelect=[this](auto id){selectVisual(id);};
            s->onIdentity=[this](auto id){
                if(!onIntent||!projection.find(id))return;
                auto request=std::make_unique<juce::DynamicObject>();
                request->setProperty("action","nativeChannelIdentityOpen");
                request->setProperty("channelId",decimalText(id));
                onIntent(juce::var(request.release()));
            };
            s->onWireMenu=[this](auto id,auto screenPoint){showConnectMenu(id,screenPoint);};
            s->onSofAdd=[this](auto id,auto target){
                if(target==sof&&canAddSilentSofSend(id,target)&&!projection.sendToMix(id,target))
                    send(id,"WIRE_CONNECT_SILENT",decimalText(target),0);
            };
            s->onOutMenu=[this,strip=s.get()](auto id){showOutMenu(id,strip);};
            s->onInMenu=[this,strip=s.get()](auto id){
                if(onPickStripInput)onPickStripInput(*strip);
                else showPhysicalMenu(id,false,strip);
            };
            s->onExtMenu=[this,strip=s.get()](auto id){
                if(const auto* channel=projection.find(id);channel&&channel->role=="MAIN"){
                    if(onPickMonitorOutput)onPickMonitorOutput(*strip);
                    return;
                }
                showPhysicalMenu(id,true,strip);
            };
            s->onFxSlot=[this](auto id,auto slot,auto instance,auto popup,auto at){showFxSlot(id,slot,instance,popup,at);};
            s->onControlMenu=[this](auto id,auto action,auto at){showControlMenu(id,action,at);};
            s->onDeleteTrack=[this](auto id){return deleteAudioTracks(audioDeleteSelection(id,true),menuContext());};
            s->onFxDrag=[this](auto phase,auto id,auto slot,const auto& instance,auto point){fxDrag(phase,id,slot,instance,point);};
            s->onFxAdd=[this](auto id,bool fromHeader){showFxAdd(id,fromHeader);};
            s->onFxRack=[this](auto id,auto at){showFxRack(id,at);};
            s->onWireGesture=[this](auto id,auto phase,auto point){wireGesture(id,phase,point);};
            addAndMakeVisible(*s);strips.push_back(std::move(s));
        }
        // Keep the accepted faces stable for unrelated pending commands.
        // send() still serializes topology/format changes and uses exact ACKs.
        const auto& pending=gate.pending;
        const bool geometryBusy=pending&&pending->op!="SET_PROCESSING_FORMAT"&&
            MixerIntentGate::structural(pending->op)&&!MixerIntentGate::sendFaceEdit(pending->op);
        const bool sofReady=sof&&wireReady();
        for(i=0;i<strips.size();++i){
            const auto& row=*visible[i];
            // Cache topology-derived eligibility for this pass; meter-only
            // refresh must not recompute a WIRE navigator for every source.
            const bool canAdd=sof&&row.id!=sof&&row.id!=projection.main&&row.out!=sof&&
                !projection.sendToMix(row.id,sof)&&sofAddEligible(row.id);
            const bool formatPending=pending&&pending->op=="SET_PROCESSING_FORMAT"&&pending->channel==row.id;
            strips[i]->bind(projection,row,geometryBusy,!soundPadSelected&&(visualSelection?visualSelection:selection)==row.id,sof,
                stripExtLabel(projection,physicalSnapshot,row.id),
                formatPending,row.role=="MAIN"?mixerMainOutLabel(projection,physicalSnapshot):juce::String{},
                row.role=="MAIN"?mixerMainMonitorLabel(projection,physicalSnapshot):juce::String{},faderPending(row.id),canAdd,sofReady,holdMissingPflFaces);
        }
        const bool several=bankCount(count,cap)>1;
        prev.setEnabled(several);next.setEnabled(several);
        const auto label=bankLabel(bankRange(page,count,cap));
        if(bankSelect.getButtonText()!=label)bankSelect.setButtonText(label);
        bankSelect.setEnabled(several);
        const auto t=now();
        const bool trackAvailable=stripCreationAvailable(MixerStripKind::audio,t);
        addAudio.setEnabled(trackAvailable);syncGlobalFx();syncGroupSelection();
        const bool hasSof=sof||(hasSofWorkspace()&&
            (MixerIntentGate::canCreateStrip(projection,MixerStripKind::aux)||selectedSendDestination()||
             std::any_of(projection.channels.begin(),projection.channels.end(),isSendsDestination)));
        sofRibbon.setEnabled(hasSof);
        // Admission of an in-flight topology command belongs to the dispatcher,
        // not to the resting faces of the other create buttons.
        if(onRoutingState)onRoutingState(trackAvailable,MixerIntentGate::canCreateStrip(projection,MixerStripKind::aux),hasSof);
        applyLayout(motion.at(now()));
        const auto statusKey=juce::String(projection.admitted?"admitted":projection.logicalOnly?"offline":"unadmitted")+"|"+gate.status+"|"+rackGate.status+"|"+editor.status+"|"+fileGate.status+"|"+physical.status;
        if(paintedStatus!=statusKey){paintedStatus=statusKey;repaint(0,0,getWidth(),commandHeight);repaintStatus();}
        const bool empty=strips.empty();
        const bool offerRecovery=empty&&bool(onOpenAudioIo);
        if(offerRecovery!=recoveryIo.isVisible())recoveryIo.setVisible(offerRecovery);
        if(empty!=paintedEmpty){paintedEmpty=empty;repaint();}
    }
    void applyLayout(Layout l){
        if(!layoutDirty&&paintedLayout.heights==l.heights&&paintedFold==fold){
            if(wireProjectionDirty)refreshWireProjection(l);
            return;
        }
        layoutDirty=false;paintedLayout=l;paintedFold=fold;
        const auto inputs=capacity();
        const BankColumns columns{getWidth(),inputs,soundPad!=nullptr};
        const auto height=int(std::ceil(l.extent()));
        const auto boundsFor=[&](std::size_t index){
            const auto x=columns.boundary(index);
            return juce::Rectangle<int>{x,commandHeight,columns.boundary(index+1)-x,height};
        };
        for(std::size_t i=0;i<strips.size();++i){
            const bool main=projection.main==strips[i]->identity();
            strips[i]->setBounds(boundsFor(main?columns.mainIndex():i));
            strips[i]->setLayout(l,fold);
        }
        if(soundPad)soundPad->placeInBank(boundsFor(inputs),l);
        const auto placeRail = [&](SectionRailButton& button, Row row, bool expanded) {
            const auto top = int(std::round(l.top(row)));
            const auto bottom = int(std::round(l.top(static_cast<Row>(std::size_t(row) + 1))));
            button.setBounds(0, commandHeight + top, 27, bottom - top);
            button.setExpanded(expanded);
        };
        placeRail(railRoute, Row::route, fold.route);
        placeRail(railEffects, Row::effects, fold.effects);
        placeRail(railWire, Row::wire, fold.wire);
        repaint(0,commandHeight,28,getHeight()-commandHeight);
        refreshWireProjection(l);
    }
    void refreshWireProjection(const Layout& l){
        wireProjectionDirty=false;
        const int top=commandHeight+int(std::round(l.top(Row::wire))),h=int(std::round(l.height(Row::wire)));
        layer.setBounds(0,top,getWidth(),std::max(0,h));
        // As in the approved WebView, inspecting a strip reveals accepted
        // cables without arming an OUT jack or changing the routing target.
        const auto inspected=soundPadSelected?0:visualSelection?visualSelection:selection;
        std::vector<WireVisual> paths;
        if(fold.wire&&inspected&&inspected!=projection.main){
            for(const auto& e:projection.edges){
                if(!e.enabled||e.to==projection.main||(e.from!=inspected&&e.to!=inspected))continue;
                NativeMixerStrip *a=nullptr,*b=nullptr;
                for(auto& s:strips){if(s->identity()==e.from)a=s.get();if(s->identity()==e.to)b=s.get();}
                if(!a&&!b)continue;
                const auto p=a?a->jack(true):juce::Point<float>{12,float(l.top(Row::wire)+15)};
                const auto q=b?b->jack(false):juce::Point<float>{float(getWidth()-12),float(l.top(Row::wire)+15)};
                paths.push_back({e.id,e.from,e.to,false,{{double(p.x+(a?a->getX():0)),double(p.y+commandHeight-top)},
                    {double(q.x+(b?b->getX():0)),double(q.y+commandHeight-top)},double(std::max(18,h-22))},(a?a->accent():juce::Colour(0xff50a7bb)).withMultipliedSaturation(e.sendEnabled?1.f:.25f)});
            }
        }
        layer.setProjection(paths,inspected,fold.wire);
        layer.setSelectedEdge(selectedEdge);
    }
    void timerCallback()override{
        const auto t=now();applyLayout(motion.at(t));
        if(activeFx&&!fxSourceFresh())cancelFxDrag();
        if(activeFx&&t-activeFx->lastScroll>=100){
            activeFx->lastScroll=t;
            for(const auto& strip:strips)
                if(strip->autoScrollFx(activeFx->point.roundToInt().translated(-strip->getX(),-strip->getY())))break;
            resolveFxDrop();repaint();
        }
        if((!motion.active(t)&&!activeFx)||!isShowing())stopTimer();
    }
};
}
