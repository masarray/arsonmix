// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativeAudioIoPanel.h"
#include "NativeRoutingMatrix.h"
#include "NativeLogicalIoPanel.h"
#include "NativePanelLook.h"
#include "NativeSoundPadStrip.h"
namespace armix::native_mixer {
// Reusable native surface: the primary host and the historical opt-in
// pilot use exactly the same bank, artwork, layout and canonical adapter.
class NativeMixerSurface final:public juce::Component {
public:
    explicit NativeMixerSurface(std::function<void(juce::var)> dispatch={},juce::File preferences={}):
        layoutPreferences(std::move(preferences)){
        bank.onIntent=std::move(dispatch);
        viewport.setScrollBarsShown(true,false);
        viewport.setViewedComponent(&bank,false);
        addAndMakeVisible(viewport);
        addChildComponent(matrix);addChildComponent(logicalPanel);
        if(layoutPreferences.getFullPathName().isNotEmpty()){
            const auto saved=juce::JSON::parse(layoutPreferences);
            const auto route=saved.getProperty("route",{}),effects=saved.getProperty("effects",{}),wire=saved.getProperty("wire",{});
            const auto view=saved.getProperty("view",{}).toString();
            if(route.isBool()&&effects.isBool()&&wire.isBool()&&(view=="fx"||view=="gain"))
                bank.setFold({bool(route),bool(effects),bool(wire),view=="gain"?ProcessingView::gain:ProcessingView::effects},false);
        }
        bank.onFoldChanged=[this](FoldState fold){
            layoutViewport();
            if(layoutPreferences.getFullPathName().isEmpty())return;
            auto saved=std::make_unique<juce::DynamicObject>();
            saved->setProperty("route",fold.route);saved->setProperty("effects",fold.effects);
            saved->setProperty("wire",fold.wire);saved->setProperty("view",fold.view==ProcessingView::gain?"gain":"fx");
            layoutPreferences.replaceWithText(juce::JSON::toString(juce::var(saved.release()),true));
        };
    }
    ~NativeMixerSurface()override{viewport.setViewedComponent(nullptr);}
    void resized()override{viewport.setBounds(getLocalBounds());layoutViewport();matrix.setBounds(getLocalBounds().withSizeKeepingCentre(juce::jmax(0,juce::jmin(960,getWidth()-16)),juce::jmax(0,juce::jmin(460,getHeight()-16))));logicalPanel.setBounds(matrix.getBounds());}
    void snapshot(const juce::var& s){if(isShowing()){bank.acceptSnapshot(s);}}
    void openRouting(){if(isShowing()){logicalPanel.hide();matrix.open();}}
    void openLogical(){if(isShowing()){matrix.hide();logicalPanel.open();}}
    void closeRouting(){matrix.hide();logicalPanel.hide();}
    bool ack(const juce::var& a){return bank.acceptAck(a);}
    void setFxCatalogReader(std::function<juce::var()> reader){bank.readFxCatalog=std::move(reader);}
    void setNamedPresetReader(std::function<juce::var(const juce::var&)> reader){bank.readNamedPresets=std::move(reader);}
    std::optional<ChannelIdentityFace> acceptedIdentity(std::uint64_t id)const{return bank.acceptedIdentity(id);}
    const HardwareArtwork& artwork()const noexcept{return bank.routingArtwork();}
    bool bankShowing()const{return bank.isShowing();}
    std::size_t visibleStrips()const{return bank.visibleStrips();}
    bool logicalOnly()const{return bank.logicalOnly();}
private:
    void layoutViewport(){bank.setViewportSize(viewport.getWidth(),viewport.getHeight(),viewport.getScrollBarThickness());}
    NativeMixerBank bank;
    juce::Viewport viewport;
    NativeRoutingMatrix matrix{bank};
    NativeLogicalIoPanel logicalPanel{bank};
    const juce::File layoutPreferences;
};
// Historical opt-in development window, not used by primary FIELD builds.
class NativeMixerPilotWindow final:public juce::DocumentWindow {
public:
    explicit NativeMixerPilotWindow(std::function<void(juce::var)> dispatch,juce::File preferences={}):
        juce::DocumentWindow("ArSonMix - native mixer qualification",juce::Colour(0xff20282d),closeButton,true),
        surface(std::move(dispatch),std::move(preferences)){
        setUsingNativeTitleBar(true);setResizable(true,false);
        setContentNonOwned(&surface,false);setResizeLimits(680,680,3840,2160);centreWithSize(1440,900);
    }
    ~NativeMixerPilotWindow()override{clearContentComponent();}
    void closeButtonPressed()override{setVisible(false);}
    void snapshot(const juce::var& s){surface.snapshot(s);}
    bool ack(const juce::var& a){return surface.ack(a);}
    void setFxCatalogReader(std::function<juce::var()> reader){surface.setFxCatalogReader(std::move(reader));}
    NativeMixerSurface& nativeSurface(){return surface;}
private:
    NativeMixerSurface surface;
};
// One real top-level ConsoleWindow remains the owner of dialogs, editors,
// audio/session lifecycle and browser compatibility tools. Exactly one
// mixer surface is visible; switching never creates a second engine.
// Native is selected before attaching the top-level peer. Compatibility
// is created lazily by the host only on an explicit operator request.
class NativeMixerHostSurface final:public juce::Component {
public:
    NativeMixerHostSurface(juce::Component& compatibility,std::function<void(juce::var)> dispatch,
                           juce::File preferences={}):
        legacy(compatibility),native(dispatch,std::move(preferences)),dispatchFile(std::move(dispatch)){
        setOpaque(true);
        addChildComponent(legacy);legacy.setVisible(false);addChildComponent(native);
        for(auto* button:{&audioIo,&routing,&logical,&file,&mode,&stop}){
            addChildComponent(*button);button->setLookAndFeel(&panelLook);panelRibbonGlass(*button);
            button->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff334249));
            button->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffe0e9ed));
        }
        stop.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff833438));panelDanger(stop);
        stop.setTitle("PANIC - stop every output");mode.setTitle("Switch mixer and compatibility tools");
        mode.onClick=[this]{if(audioPanel.busy())return;showNative(!nativeSelected);if(onModeChanged)onModeChanged(nativeSelected);};
        addChildComponent(audioPanel);audioPanel.setArtwork(&native.artwork());
        audioIo.onClick=[this]{if(nativeActive()){native.closeRouting();audioPanel.open();}};
        routing.onClick=[this]{if(nativeActive()&&!audioPanel.busy()){audioPanel.setVisible(false);native.openRouting();}};
        logical.onClick=[this]{if(nativeActive()&&!audioPanel.busy()){audioPanel.setVisible(false);native.openLogical();}};
        audioPanel.onInventory=[this]{dispatchAudioIo("nativeAudioIoInventory");};
        audioPanel.onApply=[this](juce::var request){if(dispatchFile)dispatchFile(std::move(request));};
        stop.onClick=[this]{if(onPanic)onPanic();};
        file.setTitle("Session files and native auxiliary tools");
        file.onClick=[this]{
            if(!nativeActive()||!dispatchFile)return;
            juce::PopupMenu menu;
            menu.addItem(1,"Open mixer (.smix)…");
            menu.addItem(2,"Save mixer (.smix)…");
            menu.addSeparator();menu.addSectionHeader("Native auxiliary tools");
            menu.addItem(3,"Performance Monitor");menu.addItem(4,"ArSon SoundPad");menu.addItem(5,"ArSon Player");menu.addItem(6,"MIDI & Control Surfaces");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&file),
                [safe=juce::Component::SafePointer<NativeMixerHostSurface>(this)](int result){
                    if(!safe||!safe->nativeActive()||!safe->dispatchFile||result<1||result>6)return;
                    auto action=std::make_unique<juce::DynamicObject>();
                    if(result<=2)action->setProperty("action",result==1?"nativeMixerFileOpen":"nativeMixerFileSave");
                    else action->setProperty("action",result==3?"nativeAuxPerformance":result==4?"nativeAuxSoundPad":result==5?"nativeAuxPlayer":"nativeAuxMidi");
                    safe->dispatchFile(juce::var(action.release()));
                });
        };
    }
    ~NativeMixerHostSurface()override{for(auto* b:{&audioIo,&routing,&logical,&file,&mode,&stop})b->setLookAndFeel(nullptr);}
    void showNative(bool next){
        if(initialized&&nativeSelected==next)return;
        initialized=true;nativeSelected=next;
        // Hide the HWND-backed browser BEFORE exposing JUCE components.
        // KeepPageLoadedWhenBrowserIsHidden preserves the sole host session.
        legacy.setVisible(!next);native.setVisible(next);
        mode.setButtonText(next?"COMPATIBILITY TOOLS":"RETURN TO NATIVE MIXER");
        mode.setVisible(true);stop.setVisible(true);file.setVisible(next);audioIo.setVisible(next);routing.setVisible(next);logical.setVisible(next);if(!next){audioPanel.setVisible(false);native.closeRouting();hideSoundPad();}
        resized();repaint();
    }
    bool nativeActive()const{return initialized&&nativeSelected&&native.isShowing()&&native.bankShowing()&&!legacy.isShowing();}
    NativeMixerSurface& nativeSurface(){return native;}
    NativeSoundPadStrip& showSoundPad(){
        if(!soundPad){
            soundPad=std::make_unique<NativeSoundPadStrip>(native.artwork());addChildComponent(*soundPad);
        }
        soundPad->setVisible(true);resized();
        return *soundPad;
    }
    bool soundPadShowing()const{return nativeSelected&&soundPad&&soundPad->isShowing();}
    void hideSoundPad(){
        if(!soundPad||!soundPad->isVisible())return;
        soundPad->setVisible(false);soundPad->reset();resized();
    }
    NativeSoundPadStrip* soundPadStrip()const noexcept{return soundPad.get();}
    void openAudioIo(){if(nativeActive()){native.closeRouting();audioPanel.open();}}
    void deviceInventory(const juce::var& v){audioPanel.acceptInventory(v);}
    void deviceInventoryRejected(const juce::String& reason){audioPanel.rejectInventory(reason);}
    void deviceApplyAck(const juce::var& v){audioPanel.acceptAck(v);}
    void namedPresetReceipt(const char* event,const juce::var& v){audioPanel.namedReceipt(event,v);}
    std::function<void(bool)> onModeChanged;
    std::function<void()> onPanic;
    void setOutputState(bool main,bool secondary){
        const auto next=main?(secondary?"MAIN + EXT ACTIVE":"MAIN ACTIVE"):(secondary?"EXT ACTIVE":"OUTPUT DISARMED");
        if(outputState!=next){outputState=next;repaint(0,0,getWidth(),headerHeight());}
    }
    void notice(const juce::String& message,bool error){
        if(message!=noticeText||noticeError!=error){noticeText=message;noticeError=error;repaint(0,0,getWidth(),headerHeight());}
    }
    void resized()override{
        auto area=getLocalBounds();
        if(initialized){
            auto header=area.removeFromTop(headerHeight());
            auto bar=header.removeFromBottom(34).reduced(5,4);
            stop.setBounds(bar.removeFromRight(116));bar.removeFromRight(5);
            mode.setBounds(bar.removeFromRight(184));bar.removeFromRight(5);
            if(nativeSelected){
                file.setBounds(bar.removeFromRight(60));bar.removeFromRight(5);
                audioIo.setBounds(bar.removeFromRight(84));bar.removeFromRight(5);
                logical.setBounds(bar.removeFromRight(82));bar.removeFromRight(5);
                routing.setBounds(bar.removeFromRight(80));
            }
        }
        legacy.setBounds(area);
        if(nativeSelected&&soundPad&&soundPad->isVisible()&&area.getHeight()>0){
            const auto scale=std::min(1.f,float(area.getHeight())/float(NativeSoundPadStrip::height));
            const auto dock=area.removeFromRight(int(std::ceil(float(NativeSoundPadStrip::width)*scale)));
            // JUCE transforms the child bounds including its position; place
            // in parent pixels *after* scaling the fixed logical strip.
            soundPad->placeScaled(scale,dock.getTopLeft());
        }
        native.setBounds(area);
        audioPanel.setBounds(area.withSizeKeepingCentre(juce::jmin(600,area.getWidth()),juce::jmin(410,area.getHeight())));
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff171e22));
        if(!initialized)return;
        const int height=headerHeight();
        auto bar=getLocalBounds().removeFromTop(height);
        armix::ribbon_glass::drawBand(g,bar);
        bar=bar.removeFromTop(34).reduced(9,0);
        if(height==34)bar.removeFromRight(nativeSelected?642:316);
        else {g.setColour(juce::Colour(0xff262f35));g.drawHorizontalLine(33,0,float(getWidth()));}
        g.setFont(juce::FontOptions(12.f,juce::Font::bold));
        g.setColour(juce::Colour(0xffe2e9eb));g.drawText(nativeSelected?"ARSONMIX / NATIVE JUCE":"ARSONMIX / COMPATIBILITY",bar.removeFromLeft(208),juce::Justification::centredLeft,true);
        g.setFont(juce::FontOptions(11.f));
        g.setColour(juce::Colour(outputState=="OUTPUT DISARMED"?0xffd6b77b:0xff95d8ab));
        g.drawText(outputState,bar.removeFromLeft(132),juce::Justification::centredLeft,true);
        g.setColour(juce::Colour(noticeError?0xfff2ae88:0xffacbdc5));
        g.drawText(noticeText,bar,juce::Justification::centredLeft,true);
    }
private:
    int headerHeight()const noexcept{return getWidth()<(nativeSelected?1050:700)?68:34;}
    NativePanelLook panelLook;
    juce::Component& legacy;
    NativeMixerSurface native;
    std::unique_ptr<NativeSoundPadStrip> soundPad;
    std::function<void(juce::var)> dispatchFile;
    void dispatchAudioIo(const char* name){
        if(!dispatchFile||!nativeActive())return;
        auto request=std::make_unique<juce::DynamicObject>();request->setProperty("action",name);
        dispatchFile(juce::var(request.release()));
    }
    NativeAudioIoPanel audioPanel;
    juce::TextButton audioIo{"AUDIO I/O"},routing{"ROUTING"},logical{"LOGICAL I/O"},file{"MENU"},mode{"COMPATIBILITY TOOLS"},stop{"PANIC / STOP"};
    bool initialized=false,nativeSelected=false,noticeError=false;
    juce::String outputState{"OUTPUT DISARMED"},noticeText{"Native FIELD - setup and unmigrated tools available"};
};
}
