// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../MixerZoomPolicy.h"
#include "../../engine/device/MixerAssistantNoticePolicy.h"
#include "../../engine/device/AudioContinuityPolicy.h"
#include "../../engine/device/AssistantContextCadence.h"
#include "NativeMixerBank.h"
#include <chrono>
#include "NativeAudioIoPanel.h"
#include "NativeAudioRibbonReadback.h"
#include "NativeRoutingMatrix.h"
#include "NativeAuxiliaryWindow.h"
#include "NativeAboutPanel.h"
#include "NativeLogicalIoPanel.h"
#include "NativePanelLook.h"
#include "NativeProjectPanel.h"
#include "NativeShowPanel.h"
#include "NativeSoundPadStrip.h"
#include "NativeSmartIoToast.h"
#include "AssistantVocalRack.h"
#include "AssistantVocalGuide.h"
#include "AssistantKaraokeRecipe.h"
#include "NativeWorkflowTab.h"
#include "PlayerPrismArtwork.h"
// The isolated raster target has no application version/titlebar.
#if !defined(JUCE_APPLICATION_VERSION_STRING) && !defined(ARMIX_CAPTION_BUTTON_ONLY)
 #define ARMIX_CAPTION_BUTTON_ONLY
 #define ARMIX_UNDEF_CAPTION_BUTTON_ONLY
#endif
#include "../ArSonWindowChrome.h"
#if defined(ARMIX_UNDEF_CAPTION_BUTTON_ONLY)
 #undef ARMIX_UNDEF_CAPTION_BUTTON_ONLY
 #undef ARMIX_CAPTION_BUTTON_ONLY
#endif
namespace armix::native_mixer {
// Reusable native surface: the primary host and the historical opt-in
// pilot use exactly the same bank, artwork, layout and canonical adapter.
class NativeMixerSurface final:public juce::Component {
public:
    explicit NativeMixerSurface(std::function<void(juce::var)> dispatch={},juce::File preferences={}):
        layoutPreferences(std::move(preferences)){
        bank.onIntent=std::move(dispatch);
        bank.useExternalFooter();
        bank.onStatusChanged=[this]{
            if(onHostedFooterChanged)onHostedFooterChanged();
            else repaint(getLocalBounds().removeFromBottom(NativeMixerBank::statusHeight));
        };
        viewport.setScrollBarsShown(true,false);
        viewport.setViewedComponent(&bank,false);
        addAndMakeVisible(viewport);
        if(layoutPreferences.getFullPathName().isNotEmpty()){
            const auto saved=juce::JSON::parse(layoutPreferences);
            const auto route=saved.getProperty("route",{}),effects=saved.getProperty("effects",{}),wire=saved.getProperty("wire",{});
            const auto view=saved.getProperty("view",{}).toString();
            if(route.isBool()&&effects.isBool()&&wire.isBool()&&(view=="fx"||view=="gain"))
                bank.setFold({bool(route),bool(effects),bool(wire),view=="gain"?ProcessingView::gain:ProcessingView::effects},false);
            // Older local layout documents have no skin and retain graphite.
            bank.setSilverSkin(saved.getProperty("skin",{}).toString()=="silver-chrome");
        }
        bank.onFoldChanged=[this](FoldState fold){
            layoutViewport();saveLayoutPreferences(fold);
        };
    }
    ~NativeMixerSurface()override{viewport.setViewedComponent(nullptr);}
    void paint(juce::Graphics& g)override{
        if(!onHostedFooterChanged)
            bank.drawStatusFooter(g,getLocalBounds().removeFromBottom(NativeMixerBank::statusHeight));
    }
    void resized()override{
        viewport.setBounds(onHostedFooterChanged?getLocalBounds():getLocalBounds().withTrimmedBottom(NativeMixerBank::statusHeight));
        layoutViewport();
    }
    void useHostedFit(){
        viewport.setScrollBarsShown(false,false,false,false);
        viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    }
    // Hosted chrome is not part of the height-scaled mixer body. Standalone
    // surfaces retain their own status footer.
    std::function<void()> onHostedFooterChanged;
    // Commit the rectangle and bank budget together. Applying an
    // intermediate width first would reflow channel selection twice.
    void setResponsiveBounds(juce::Rectangle<int> bounds,std::optional<std::size_t> capacity,
                             NativeSoundPadStrip* pad=nullptr,
                             int deckTop=NativeMixerBank::workflowRibbonHeight){
        viewportBankCapacity=capacity;
        viewportDeckTop=deckTop;
        dockedSoundPad=pad;
        if(bounds==getBounds())layoutViewport();else setBounds(bounds);
    }
    std::function<void(const juce::var&)> onSnapshot;
    void snapshot(const juce::var& s){
        if(!isShowing())return;
        bank.acceptSnapshot(s);
        refreshNavigator();
        if(onSnapshot)onSnapshot(s);
    }
    void openRouting(){
        if(!isShowing())return;
        closeNavigator();if(logicalWindow)logicalWindow->hide();
        openRoutingWindow(matrixWindow,"Routing Matrix",960,510);
    }
    void openLogical(){
        if(!isShowing())return;
        closeNavigator();if(matrixWindow)matrixWindow->hide();
        openRoutingWindow(logicalWindow,"Logical I/O",920,460);
    }
    void toggleRoutesNavigator(bool keepOpen=false){
        if(!isShowing())return;
        if(navigator&&navigator->ready()){if(!keepOpen)closeNavigator();return;}
        auto* owner=getTopLevelComponent();
        if(!owner||!owner->getPeer())return;
        if(!navigator){
            navigator=std::make_unique<NativeAuxiliaryWindow<NativeRoutingNavigator>>(*owner,"WIRE Navigator",bank.routingArtwork(),470,326);
            navigator->panel.onClose=[this]{closeNavigator();};
            navigator->panel.onMatrix=[this]{openRouting();};
            navigator->panel.onModeChange=[this]{refreshNavigator();};
            navigator->panel.onConnect=[this](const auto& scope,auto rev,auto roster,auto from,auto to,bool primary){
                if(!isShowing())return false;
                const auto ok=bank.connectNavigatorRoute(scope,rev,roster,from,to,primary);
                refreshNavigator();return ok;
            };
            navigator->panel.onEdit=[this](const auto& scope,auto rev,auto roster,const auto& edge,auto action,auto db){
                if(!isShowing())return false;
                const bool accepted=bank.editNavigatorRoute(scope,rev,roster,edge,action,db);
                refreshNavigator();return accepted;
            };
            navigator->panel.onJump=[this](const auto& scope,auto id){return isShowing()&&bank.jumpNavigator(scope,id);};
        }
        hideRoutingWindows();
        if(navigator->present()){refreshNavigator();navigator->panel.focusSearch();}
    }
    void closeRouting(){closeNavigator();hideRoutingWindows();}
    void setMixerRibbonVisible(bool enabled){bank.setMixerRibbonVisible(enabled);}
    void setRemoteSessionMode(bool enabled){bank.setRemoteSessionMode(enabled);}
    bool setSilverSkin(bool enabled){
        if(!bank.setSilverSkin(enabled))return false;
        saveLayoutPreferences(bank.foldState());repaint();return true;
    }
    bool silverSkin()const noexcept{return bank.routingArtwork().silverSkin();}
    void setOpenAudioIo(std::function<void()> fn){bank.onOpenAudioIo=std::move(fn);}
    void toggleFxManager(){bank.toggleFxManager();}
    void setWorkflowGlobalFxFace(juce::Button& face){bank.setWorkflowGlobalFxFace(face);}
    void showFxManager(){bank.openFxManager();}
    void closeFxManager(){bank.closeFxManager();}
    void setAuxRibbon(std::function<void()> midi,std::function<void()> soundPad){
        bank.onMidiTool=std::move(midi);bank.onSoundPadTool=std::move(soundPad);
    }
    void setMidiIndicatorReady(bool ready){bank.setMidiIndicatorReady(ready);}
    void setHostStatus(juce::String status){bank.setHostStatus(std::move(status));}
    void setFooterHealth(const juce::var& sample){bank.setFooterHealth(sample);}
    void createWorkflowStrip(MixerStripKind kind){bank.createWorkflowStrip(kind);}
    std::optional<GroupSelectionIntent> groupSelection()const{return bank.groupSelection();}
    bool createSelectedGroup(const GroupSelectionIntent& intent){return bank.createSelectedGroup(intent);}
    void setGroupSelectionListener(std::function<void(std::size_t,bool)> fn){bank.onGroupSelectionState=std::move(fn);}
    void setRoutingStateListener(std::function<void(bool,bool,bool)> fn){bank.onRoutingState=std::move(fn);}
    void toggleSof(juce::Component& anchor){bank.toggleSendsOnFaders(&anchor);}
    bool ack(const juce::var& a){return bank.acceptAck(a);}
    void setFxCatalogReader(std::function<juce::var(bool)> reader){bank.readFxCatalog=std::move(reader);}
    void setFxShortcutEditor(NativeMixerBank::FxShortcutEditor editor){bank.editFxShortcut=std::move(editor);}
    void setNamedPresetReader(std::function<juce::var(const juce::var&)> reader){bank.readNamedPresets=std::move(reader);}
    std::optional<ChannelIdentityFace> acceptedIdentity(std::uint64_t id)const{return bank.acceptedIdentity(id);}
    const HardwareArtwork& artwork()const noexcept{return bank.routingArtwork();}
    NativeMixerBank& routingBank()noexcept{return bank;}
    bool bankShowing()const{return bank.isShowing();}
    std::size_t visibleStrips()const{return bank.visibleStrips();}
    bool logicalOnly()const{return bank.logicalOnly();}
    std::array<int,2> readFxStereoMeter(std::uint64_t epoch,std::uint64_t channel,std::size_t slot,const juce::String& token)const{
        return bank.readFxStereoMeter(epoch,channel,slot,token);
    }
    std::optional<ProjectIntent> readProjectIntent(ProjectAction action)const{return bank.readProjectIntent(action);}
private:
    void saveLayoutPreferences(FoldState fold){
        if(layoutPreferences.getFullPathName().isEmpty()||layoutPreferences.getParentDirectory().createDirectory().failed())return;
        auto saved=std::make_unique<juce::DynamicObject>();
        saved->setProperty("route",fold.route);saved->setProperty("effects",fold.effects);
        saved->setProperty("wire",fold.wire);saved->setProperty("view",fold.view==ProcessingView::gain?"gain":"fx");
        saved->setProperty("skin",silverSkin()?"silver-chrome":"dark-graphite");
        juce::TemporaryFile temp(layoutPreferences);
        if(temp.getFile().replaceWithText(juce::JSON::toString(juce::var(saved.release()),true)))
            (void)temp.overwriteTargetFileWithTemporary();
    }
    void layoutViewport(){bank.setViewportSize(viewport.getWidth(),viewport.getHeight(),
        viewport.getScrollBarThickness(),viewportBankCapacity,dockedSoundPad,viewportDeckTop);}
    int viewportDeckTop=NativeMixerBank::workflowRibbonHeight;
    std::optional<std::size_t> viewportBankCapacity;
    NativeSoundPadStrip* dockedSoundPad=nullptr;
    NativeMixerBank bank;
    juce::Viewport viewport;
    std::unique_ptr<NativeAuxiliaryWindow<NativeRoutingMatrix>> matrixWindow;
    std::unique_ptr<NativeAuxiliaryWindow<NativeLogicalIoPanel>> logicalWindow;
    template<class Panel>
    void openRoutingWindow(std::unique_ptr<NativeAuxiliaryWindow<Panel>>& window,
                           const juce::String& title,int width,int height){
        auto* owner=getTopLevelComponent();
        if(!owner||!owner->getPeer())return;
        if(!window){
            window=std::make_unique<NativeAuxiliaryWindow<Panel>>(*owner,title,width,height,bank);
            window->panel.setWindowCaption(true);
            window->panel.reset();
        }
        if(window->present()&&!window->panel.isVisible())window->panel.open();
    }
    void hideRoutingWindows(){
        if(matrixWindow)matrixWindow->hide();
        if(logicalWindow)logicalWindow->hide();
    }
    std::unique_ptr<NativeAuxiliaryWindow<NativeRoutingNavigator>> navigator;
    void refreshNavigator(){if(navigator&&navigator->ready())navigator->panel.accept(bank.navigatorView(navigator->panel.showingRoutes(),navigator->panel.fromChannel(),navigator->panel.toBus()));}
    void closeNavigator(){if(navigator)navigator->hide();}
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
    void setFxCatalogReader(std::function<juce::var(bool)> reader){surface.setFxCatalogReader(std::move(reader));}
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
    using Workflow=NativeWorkflowTab::Workflow;
    enum class AssistantGoal { karaoke=1,music,host };
public:
    // The View/ViewModel shell owns no browser. Wire only the C++ port in
    // native-only development; the shipping compatibility adapter is explicit.
    explicit NativeMixerHostSurface(std::function<void(juce::var)> dispatch,juce::File preferences={}):
        NativeMixerHostSurface(nullptr,std::move(dispatch),std::move(preferences)){}
    NativeMixerHostSurface(juce::Component& compatibility,std::function<void(juce::var)> dispatch,juce::File preferences={}):
        NativeMixerHostSurface(&compatibility,std::move(dispatch),std::move(preferences)){}
private:
    NativeMixerHostSurface(juce::Component* compatibility,std::function<void(juce::var)> dispatch,
                          juce::File preferences):
        legacy(compatibility),native(dispatch,preferences),dispatchFile(std::move(dispatch)),project(native.artwork()),groupConfirm(native.artwork()),showLibrary(native.artwork()){
        if(preferences!=juce::File{})
            smartIoToast.setPositionFile(preferences.getSiblingFile("smart-io-assist-position-v1.txt"));
        setOpaque(true);
        if(legacy){addChildComponent(*legacy);legacy->setVisible(false);}
        addChildComponent(native);
        native.useHostedFit();
        native.onHostedFooterChanged=[this]{if(nativeSelected)repaint(mixerFooterBounds);};
        for(auto* button:std::array<juce::TextButton*,3>{&file,&mode,&resumeAudio}){
            addChildComponent(*button);button->setLookAndFeel(&panelLook);panelRibbonGlass(*button);
        }
        for(auto* tab:workflowTabs()){
            addChildComponent(*tab);
            tab->requestWindowMove=[this]{
                if(!nativeSelected||!onWindow)return false;
                onWindow(WindowCommand::beginMove);
                return true;
            };
        }
        for(auto* shortcut:{&quickPlayer,&quickSoundPad,&quickYouTube}){
            addChildComponent(*shortcut);shortcut->setLookAndFeel(&panelLook);
            panelRibbonGlass(*shortcut);shortcut->getProperties().set("armixIconOnly",true);
        }
        quickSoundPad.setToggleable(true);
        quickSoundPad.onClick=[this]{
            if(!soundPadShowing())showMixerWorkflow(Workflow::mixer);
            dispatchAudioIo("nativeAuxSoundPad");
        };
        quickYouTube.onClick=[this]{openYouTubeChannelShortcut();};
        for(auto* b:captionButtons())addChildComponent(*b);
        minimise.setTitle("Minimise"); maximise.setTitle("Maximise / restore"); close.setTitle("Close");
        minimise.onClick=[this]{if(onWindow)onWindow(WindowCommand::minimise);};
        maximise.onClick=[this]{if(onWindow)onWindow(WindowCommand::maximise);};
        close.onClick=[this]{if(onWindow)onWindow(WindowCommand::close);};
        for(auto* caption:captionButtons())caption->useNeonPressedFace(true);
        addChildComponent(ribbon);
        auto& mixerBank=native.routingBank();
        ribbon.addChildComponent(mixerBank.mixerRibbonViewport());
        mixerBank.onMixerRibbonBadgeChanged=[this]{ribbon.repaint();};
        ribbon.drawMixerBadge=[this](juce::Graphics& g,juce::Rectangle<int> bounds){
            native.routingBank().drawMixerRibbonBadge(g,bounds);
        };
        ribbon.addChildComponent(browserViewport);
        browserViewport.setViewedComponent(&browserCommands,false);
        browserViewport.setScrollBarsShown(false,true,false,true);
        browserViewport.setScrollBarThickness(5);
        for(auto* b:browserButtons()){
            browserCommands.addAndMakeVisible(*b);b->setLookAndFeel(&panelLook);panelRibbonGlass(*b);
            b->getProperties().set("armixGlassPill",true);b->getProperties().set("armixDesktopV6",true);
        }
        browserToggle.onClick=[this]{
            // Browser controls belong to the shell; no mixer/audio readiness dependency.
            if(nativeSelected&&currentWorkflow==Workflow::browser&&onBrowser)
                onBrowser(0);
        };
        browserPlayPause.setComponentID("mixer.ribbon.browser.playPause");
        browserPlayPause.setTitle("Play or pause current browser media");
        browserPlayPause.setTooltip("Play / Pause current Browser media");
        browserCommands.addAndMakeVisible(browserTransportReadout);
        browserTransportReadout.setFont(juce::FontOptions(11.f));
        browserTransportReadout.setColour(juce::Label::textColourId,juce::Colour(0xffc1d6dc));
        browserTransportReadout.setMinimumHorizontalScale(1.f);
        browserTransportReadout.setInterceptsMouseClicks(false,false);
        browserPlayPause.onClick=[this]{
            // Hiding the surface does not close the retained media session.
            if(nativeSelected&&currentWorkflow==Workflow::browser&&onBrowser)onBrowser(4);
        };
        for(std::size_t i=0;i<browserShortcuts.size();++i)
            browserButtons()[i+1]->onClick=[this,i]{
                if(nativeSelected&&currentWorkflow==Workflow::browser&&onBrowserShortcut)
                    onBrowserShortcut(browserShortcuts[i]);
            };
        for(auto* b:ribbonButtons()){
            ribbon.addChildComponent(*b);b->setLookAndFeel(&panelLook);panelRibbonGlass(*b);
        }
        for(auto* key:playerTransportButtons())ribbon.addChildComponent(*key);
        const auto dlmsCommands=dlmsButtons();
        for(std::size_t i=0;i<dlmsCommands.size();++i){
            auto* b=dlmsCommands[i];
            b->getProperties().set("armixGlassPill",true);b->getProperties().set("armixDesktopV6",true);
            b->onClick=[this,i]{if(nativeSelected&&currentWorkflow==Workflow::dlms&&onDlmsSection)onDlmsSection(unsigned(i));};
        }
        ribbon.addChildComponent(routingViewport);
        routingViewport.setViewedComponent(&routingCommands,false);
        routingViewport.setScrollBarsShown(false,true,false,true);
        routingViewport.setScrollBarThickness(5);
        for(auto* button:routingButtons()){
            button->setLookAndFeel(&panelLook);panelRibbonGlass(*button);
            button->getProperties().set("armixGlassPill",true);button->getProperties().set("armixDesktopV6",true);
            routingCommands.addAndMakeVisible(*button);
        }
        native.setRoutingStateListener([this](bool track,bool bus,bool hasSof){
            routeTrack.setEnabled(track);routeAux.setEnabled(bus);routeFx.setEnabled(bus);routeGroup.setEnabled(bus);
            sof.setEnabled(hasSof);
            const bool active=native.routingBank().sendsOnFadersActive();
            sof.setToggleState(active,juce::dontSendNotification);
            if(sof.getButtonText()!=(active?"SEND":"SOF")){
                sof.setButtonText(active?"SEND":"SOF");
                sof.setTitle(active?"Send mix active: return to MAIN":"Sends on faders");
            }
        });
        routeTrack.setEnabled(false);routeAux.setEnabled(false);routeFx.setEnabled(false);routeGroup.setEnabled(false);
        sof.setEnabled(false);
        routeTrack.onClick=[this]{createRouteStrip(MixerStripKind::audio);};
        routeAux.onClick=[this]{createRouteStrip(MixerStripKind::aux);};
        routeFx.onClick=[this]{createRouteStrip(MixerStripKind::fxReturn);};
        routeGroup.onClick=[this]{createRouteStrip(MixerStripKind::group);};
        routeSoundPad.onClick=[this]{dispatchAudioIo("nativeAuxSoundPad");};
        routeAux.setTitle("Add AUX without a MAIN route");
        routeFx.setTitle("Add FX Return");
        routeGroup.setTitle("Add an empty Group BUS");
        groupSelected.setComponentID("routing.group.selected");
        groupSelected.setTitle("Group selected channels; Ctrl or Shift-click a channel name to add or remove");
        groupSelected.setEnabled(false);
        native.setGroupSelectionListener([this](std::size_t count,bool ready){
            const auto label=count?"Group Selected ("+juce::String(count)+")":juce::String::fromUTF8("Group Selected…");
            if(groupSelected.getButtonText()!=label)groupSelected.setButtonText(label);
            groupSelected.setEnabled(ready);
        });
        addChildComponent(groupConfirm);
        groupSelected.onClick=[this]{
            if(nativeActive())if(auto request=native.groupSelection())groupConfirm.open(std::move(*request));
        };
        groupConfirm.onChoice=[this](std::optional<GroupSelectionIntent> accepted){
            if(!nativeActive()||!accepted)return;
            if(!native.createSelectedGroup(*accepted))
                notice("Mixer or selection changed. Review the group members again.",true);
        };
        ribbon.addChildComponent(ioViewport);
        ioViewport.setViewedComponent(&ioCommands,false);
        ioViewport.setScrollBarsShown(false,true,false,true);
        ioViewport.setScrollBarThickness(5);
        ioCommands.addAndMakeVisible(ioReadback);
        for(auto* button:{&audioIo,&headphones}){
            button->setLookAndFeel(&panelLook);panelRibbonGlass(*button);
            button->getProperties().set("armixGlassPill",true);button->getProperties().set("armixDesktopV6",true);
            ioCommands.addAndMakeVisible(*button);
        }
        headphones.onClick=[this]{
            if(nativeActive())audioPanel.pickMonitorOutput(headphones,headphones.getScreenBounds());
        };
        for(auto* button:{&showSave,&showBrowse}){
            button->getProperties().set("armixGlassPill",true);button->getProperties().set("armixDesktopV6",true);
        }
        showSave.onClick=[this]{if(nativeActive())showLibrary.saveFromRibbon();};
        showSave.setTitle("Save Show from the verified mixer while outputs are disarmed");
        showLibrary.setRibbonSaveFace(showSave);
        panelRibbonGlass(resumeAudio);
        resumeAudio.getProperties().set("armixGlassPill",true);
        resumeAudio.getProperties().set("armixDesktopV6",true);
        resumeAudio.setTitle("Resume MAIN audio");
        resumeAudio.setTooltip("Restore sound to the current verified MAIN output");
        // The persistent shortcut and desktop Player tab intentionally share
        // a caption. Give the three actions stable, unambiguous identities.
        quickPlayer.setComponentID("mixer.header.player");
        playerOpen.setComponentID("mixer.ribbon.player.open");
        playerQueue.setComponentID("mixer.ribbon.player.queue");
        playerToggle.setComponentID("mixer.ribbon.player.toggle");
        playerStop.setComponentID("mixer.ribbon.player.stop");
        playerNext.setComponentID("mixer.ribbon.player.next");
        playerPrevious.setComponentID("mixer.ribbon.player.previous");
        quickPlayer.setTitle("Player controls");quickPlayer.setTooltip("Show Player controls");
        quickPlayer.onClick=[this]{if(nativeActive())showMixerWorkflow(Workflow::player);};
        playerOpen.onClick=[this]{dispatchAudioIo("nativeAuxPlayer");};
        playerQueue.onClick=[this]{dispatchAudioIo("nativeAuxPlayerQueue");};
        playerToggle.onClick=[this]{dispatchAudioIo("nativePlayerRibbonToggle");};
        playerStop.onClick=[this]{dispatchAudioIo("nativePlayerRibbonStop");};
        playerNext.onClick=[this]{dispatchAudioIo("nativePlayerRibbonNext");};
        playerPrevious.onClick=[this]{dispatchAudioIo("nativePlayerRibbonPrevious");};
        mode.setTitle("Return to the native mixer");
        mode.onClick=[this]{switchRenderer();};
        addChildComponent(audioPanel);audioPanel.setArtwork(&native.artwork());audioPanel.bindInputs(native.routingBank());
        audioIo.onClick=[this]{openAudioIo();};
        native.setOpenAudioIo([this]{openAudioIo();});
        native.routingBank().onPickMainOutput=[this](auto& strip){if(nativeActive())audioPanel.pickMainOutput(strip);};
        native.routingBank().onPickMonitorOutput=[this](auto& strip){if(nativeActive())audioPanel.pickMonitorOutput(strip);};
        native.routingBank().onPickStripInput=[this](auto& strip){if(nativeActive())audioPanel.pickInput(strip);};
        native.routingBank().onActivateStripInput=[this](auto channel,int pin,auto name){
            if(nativeActive())audioPanel.activateInput(channel,pin,name);
        };
        native.routingBank().onPickStripCaptureDevice=[this](auto channel,auto name){
            if(nativeActive())audioPanel.activateCaptureDevice(channel,name);
        };
        audioPanel.onQuickStatus=[this](auto status){notice(status,false);};
        routing.onClick=[this]{if(nativeActive()){audioPanel.hide();native.openRouting();}};
        logical.onClick=[this]{if(nativeActive()){audioPanel.hide();native.openLogical();}};
        routes.onClick=[this]{if(nativeActive()){audioPanel.hide();native.toggleRoutesNavigator();}};
        sof.onClick=[this]{if(nativeActive())native.toggleSof(sof);};
        for(auto* button:{static_cast<juce::TextButton*>(&workflowFxPower),static_cast<juce::TextButton*>(&plugins),&fxPerformance}){
            button->getProperties().set("armixGlassPill",true);button->getProperties().set("armixDesktopV6",true);
        }
        workflowFxPower.setComponentID("mixer.workflow.fx.power");
        native.setWorkflowGlobalFxFace(workflowFxPower);
        plugins.setTitle("Open Plugin Manager (F8)");
        plugins.setComponentID("mixer.workflow.fx.plugins");
        plugins.onClick=[this]{if(nativeActive())native.toggleFxManager();};
        fxPerformance.onClick=[this]{dispatchAudioIo("nativeAuxPerformance");};

        native.setAuxRibbon([this]{dispatchAudioIo("nativeAuxMidi");},[this]{dispatchAudioIo("nativeAuxSoundPad");});
        showBrowse.onClick=[this]{if(nativeActive())showLibrary.open();};
        addChildComponent(showLibrary);
        showLibrary.dispatch=[this](juce::var request){if(nativeActive()&&dispatchFile)dispatchFile(std::move(request));};
        native.onSnapshot=[this](const juce::var& s){
            showLibrary.observe(s);ioReadback.accept(s);audioPanel.observeDeviceSnapshot(s);
            serviceAssistantMicSetup();
            serviceGuidedVocal();
            scheduleKaraokeStarter();
            // The selected purpose owns mic setup; do not open a second wizard.
        };
        const auto tabs=workflowTabs();
        for(std::size_t i=0;i<tabs.size();++i)tabs[i]->onClick=[this,i]{
            const auto workflow=workflowTabs()[i]->workflow();
            if(workflow==Workflow::audioIo&&nativeActive()){showMixerWorkflow(workflow);openAudioIo();return;}
            if(workflow==Workflow::dlms){openDlms();return;}
            if(workflow==Workflow::record){openRecord();return;}
            showMixerWorkflow(workflow);
        };
        audioPanel.onPresented=[this]{presentAudioIoWindow();if(onAudioIoPresented)onAudioIoPresented();};
        audioPanel.onHidden=[this]{if(audioIoWindow)audioIoWindow->setVisible(false);};
        audioPanel.onInventory=[this]{dispatchAudioIo("nativeAudioIoInventory");};
        audioPanel.onReport=[this]{dispatchAudioIo("copyDiagnosticReport");};
        audioPanel.onPerformance=[this]{dispatchAudioIo("nativeAuxPerformance");};
        audioPanel.onCrackle=[this]{dispatchAudioIo("diagnosticMark");};
        audioPanel.onInspect=[this]{audioPanel.hide();showMixerWorkflow(Workflow::routing);native.toggleRoutesNavigator(true);};
        addChildComponent(smartIoToast);
        smartIoToast.setComponentID("mixer.smartIo.toast");
        smartIoToast.setAlwaysOnTop(true);
        smartIoToast.onUseDevice=[this]{
            if(asioRecoveryPanelAccept){
                auto open=std::exchange(asioRecoveryPanelAccept,{});
                clearAudioIoRecovery();
                open(); // only the explicit button opens the vendor modal
                return;
            }
            if(asioReturnAccept){
                auto accept=std::move(asioReturnAccept);
                asioReturnAccept={};
                const auto id=std::exchange(asioReturnRequest,juce::String{});
                smartIoRecoveryRequest=smartIoRequest=id;
                asioReturnApplying=id;
                const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
                juce::Timer::callAfterDelay(30'000,[safe,id]{
                    if(!safe||safe->asioReturnApplying!=id)return;
                    safe->asioReturnApplying.clear();
                    if(safe->smartIoRequest==id)safe->smartIoRequest.clear();
                    if(safe->smartIoRecoveryRequest==id)safe->smartIoRecoveryRequest.clear();
                    safe->smartIoToast.clearStatus();
                });
                showSmartIoToast(NativeSmartIoToast::Stage::preparing,
                    asioReturnName,smartIoToast.local("Checking saved audio routing","Memeriksa rute audio sebelumnya"));
                accept();
            }else if(smartIoSwitchAwaitingConsent){
                smartIoSwitchAwaitingConsent=false;
                smartIoSwitch=true;smartIoRecoveryInventory=juce::var{};
                smartIoToast.offerStartup("Audio Asistant",false,smartIoToast.local("Looking for audio devices","Mencari perangkat audio"));
                requestAssistantStartupInventory(true);
            }else if(smartIoStartup||smartIoSwitch)requestAssistantStartupInventory(true);
            else useSmartIoRecoveryOutput();
        };
        smartIoToast.onDeviceShortcut=[this]{
            if(!nativeActive()||!dispatchFile||audioPanel.isVisible()||smartIoStartup||
               smartIoRecoveryEpisode||asioReturnAccept||!smartIoRequest.isEmpty())return;
            smartIoSwitch=false;smartIoSwitchAwaitingConsent=true;
            smartIoRecoveryInventory=juce::var{};
            smartIoToast.offerDeviceSwitch();
        };
        smartIoToast.onConnectInput=[this]{chooseAssistantInput();};
        smartIoToast.onGoalShortcut=[this]{showAssistantGoalMenu();};
        smartIoToast.onDeferInput=[this]{
            deferredAssistantInput=offeredAssistantInput;
            offeredAssistantInput.reset();
            smartIoToast.setInputOffer();
        };
        smartIoToast.onPrepareVocal=[this](bool later){
            guideIntroDeferred_=true;
            smartIoToast.setVocalOffer(false);
            if(!later)showAssistantGoalMenu();
        };
        smartIoToast.onGuidedVocalChoice=[this](bool accept){
            if(auto answer=std::exchange(musicQuestionAnswer_,{})){
                smartIoToast.setGuidedVocalQuestion({});
                answer(accept);
            }else chooseGuidedVocal(accept);
        };
        smartIoToast.onQuietMicGain=[this](bool accepted){chooseAssistantMicGain(accepted);};
        smartIoToast.onStarterSoundPad=[this](bool accepted){
            smartIoToast.setStarterSoundPadOffer(false);
            if(!dispatchFile||!nativeActive())return;
            auto q=std::make_unique<juce::DynamicObject>();
            q->setProperty("action","nativeAuxStarterSoundPad");
            q->setProperty("accepted",accepted);
            dispatchFile(juce::var(q.release()));
        };
        smartIoToast.onBrowserAdFilter=[this](bool accepted){
            smartIoToast.setBrowserAdFilterOffer(false);
            if(nativeActive()&&onBrowserAdFilterChoice)onBrowserAdFilterChoice(accepted);
        };
        smartIoToast.onManual=[this]{
            if(asioRecoveryPanelAccept){
                asioRecoveryPanelAccept={};
                smartIoSwitchAwaitingConsent=false;
                smartIoSwitch=true;smartIoRecoveryInventory=juce::var{};
                smartIoToast.offerStartup("Audio Asistant",false,smartIoToast.local("Looking for speakers","Mencari speaker"));
                requestAssistantStartupInventory(true);
                return;
            }
            if(asioReturnAccept){
                clearReturningAsioOffer();
                return;
            }
            if(smartIoSwitchAwaitingConsent||smartIoSwitch){
                smartIoSwitchAwaitingConsent=smartIoSwitch=false;
                smartIoRecoveryInventory=juce::var{};
                smartIoToast.clearStatus();
                return;
            }
            if((!smartIoRecoveryEpisode&&!smartIoStartup)||!smartIoToast.recoveryShowing())return;
            if(smartIoRecoveryEpisode&&recoveryStandbyInventory.getProperty("recommendedRecoveryOutput",{}).toString().isNotEmpty()){
                smartIoToast.clearStatus(); // decline this suggestion; never open Audio I/O
                return;
            }
            const bool first=smartIoStartup&&smartIoRecoveryInventory.getProperty("firstSetup",{})==juce::var(true);
            smartIoStartup=false;
            clearAudioIoRecovery();
            if(first)presentAudioIoRecovery(true);
            else presentAudioIoRecovery(); // full window only for this explicit manual choice
        };
        audioPanel.onApply=[this](juce::var request){
            if(!dispatchFile)return;
            if(request.getProperty("action",{}).toString()=="audioDeviceApply"){
                smartIoRequest=request.getProperty("requestId",{}).toString();
                const auto output=request.getProperty("config",{}).getProperty("playbackDevice",{}).toString();
                if(!smartIoRequest.isEmpty())
                    showSmartIoToast(NativeSmartIoToast::Stage::preparing,output,"Checking the device and routing");
            }
            dispatchFile(std::move(request));
        };
        addChildComponent(project);
        // These dialogs share the JUCE host with Record, DLMS and the
        // optional browser. Keep them above ordinary body siblings even
        // when the dock is relaid out. No desktop/topmost HWND is created.
        for(auto* overlay:std::array<juce::Component*,4>{&audioPanel,&project,&groupConfirm,&showLibrary})
            overlay->setAlwaysOnTop(true);
        project.onChoice=[this](std::optional<ProjectIntent> expected){
            if(!nativeActive())return;
            file.grabKeyboardFocus();
            if(!expected||!dispatchFile)return; // Cancel, Esc and [X] never submit.
            if(native.readProjectIntent(expected->action)!=expected){
                notice("Mixer changed. Review the project operation again.",true);return;
            }
            notice(expected->live?"Archiving current mixer. Preparing New Project.":"Preparing project operation.",false);
            dispatchFile(expected->confirmedRequest());
        };
        resumeAudio.onClick=[this]{if(outputHeld&&onResumeAudio)onResumeAudio();};
        smartIoToast.onResumeOutput=[this]{if(onResumeAudio)onResumeAudio();};
        file.setTitle(juce::String::fromUTF8("ArSonMix — session and tools menu"));
        if(buildVersion().isNotEmpty())file.setTooltip("ArSonMix "+buildVersion()+" | Copy build information");
        file.onClick=[this]{
            if(!initialized||!nativeSelected||!isShowing())return;
            auto menu=makeApplicationSvgMenu();
            if(nativeActive()&&dispatchFile){
                auto projectMenu=makeApplicationSvgMenu(true);
                static constexpr const char* names[]={"New Project · empty mixer","New from I/O defaults","Reset I/O to defaults","Open session archive"};
                for(int i=0;i<4;++i)projectMenu.addItem(9+i,juce::String::fromUTF8(names[i]));
                menu.addSubMenu("Project",projectMenu);
                menu.addItem(1,juce::String::fromUTF8("Open mixer (.smix)…"));
                menu.addItem(2,juce::String::fromUTF8("Save mixer (.smix)…"));
                auto skinMenu=makeApplicationSvgMenu(true);
                skinMenu.addItem(23,"Dark Graphite",true,!native.silverSkin());
                skinMenu.addItem(24,"Silver Chrome",true,native.silverSkin());
                menu.addSubMenu("Mixer Skin",skinMenu);
                menu.addSeparator();menu.addSectionHeader("Native auxiliary tools");
                menu.addItem(3,"Performance Monitor");menu.addItem(4,"ArSon SoundPad");menu.addItem(5,"ArSon Player");menu.addItem(6,"MIDI & Control Surfaces");
                menu.addItem(8,"Plugin Manager");
                menu.addItem(22,"Show Audio Asistant");
                if(onBodyWorkspace){
                    menu.addSeparator();menu.addSectionHeader("Workspaces");
                    menu.addItem(16,"Mixer");menu.addItem(17,"Record");menu.addItem(18,"DLMS");
                }
                if(compactWorkflows){
                    menu.addSeparator();menu.addSectionHeader("Mixer tabs");
                    menu.addItem(19,"Effects",true,currentWorkflow==Workflow::fx);
                    menu.addItem(20,"Routing",true,currentWorkflow==Workflow::routing);
                    menu.addItem(21,"Scenes",true,currentWorkflow==Workflow::scenes);
                }
                if(legacy){menu.addSeparator();menu.addItem(7,"Compatibility Tools");}
                if(onBrowser){
                    menu.addSeparator();
                    menu.addItem(13,browserMenuLabel?browserMenuLabel():juce::String("Open Browser"));
                    menu.addItem(14,"YouTube",bool(onBrowserShortcut));
                    if(browserCanClose&&browserCanClose())menu.addItem(15,"Close Browser (stop audio)");
                }
                menu.addSeparator();
            }
            if(buildVersion().isNotEmpty()){
                menu.addSectionHeader("ArSonMix "+buildVersion());
                menu.addItem(25,"Copy build information");
            }
            menu.addItem(26,"About ArSonMix...");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&file),
                [safe=juce::Component::SafePointer<NativeMixerHostSurface>(this)](int result){
                    if(!safe||!safe->initialized||!safe->nativeSelected||result<1||result>26)return;
                    if(result==26){safe->openAbout();return;}
                    if(result==25){
                        juce::SystemClipboard::copyTextToClipboard(buildInformation());
                        safe->notice("Build information copied.",false);
                        return;
                    }
                    if(!safe->nativeActive()||!safe->dispatchFile)return;
                    if(result>=23){safe->setMixerSilverSkin(result==24);return;}
                    if(result==22){
                        safe->resized(); // recover the live owner and safe placement first
                        safe->smartIoToast.showAssistant(true);
                        if(safe->smartIoStartup&&safe->smartIoRequest.isEmpty())safe->showStartupAudioChoices();
                        return;
                    }
                    if(result>=19){
                        constexpr std::array<Workflow,3> overflow{Workflow::fx,Workflow::routing,Workflow::scenes};
                        safe->showMixerWorkflow(overflow[std::size_t(result-19)]);return;
                    }
                    if(!safe->dispatchFile)return;
                    if(result>=16){
                        if(result==18)safe->openDlms();
                        else if(result==16)safe->showMixerWorkflow(Workflow::mixer);
                        else safe->openRecord();
                        return;
                    }
                    if(result>=13){
                        if(result==14)safe->openYouTubeChannelShortcut();
                        else if(safe->onBrowser)safe->onBrowser(result-13);
                        return;
                    }
                    if(result>=9){
                        const auto action=static_cast<ProjectAction>(result-9);
                        if(auto intent=safe->native.readProjectIntent(action))safe->project.open(std::move(*intent));
                        else safe->notice(action==ProjectAction::empty?"New Project is not ready. Finish current operations and try again.":
                                          action==ProjectAction::archive?"Open the archive from an idle offline mixer.":
                                          action==ProjectAction::defaults?"Save an I/O layout as defaults first, or wait for the current mixer operation to finish.":
                                          "Reset I/O requires an eligible offline mixer and saved defaults.",true);
                        return;
                    }
                    if(result==8){safe->native.showFxManager();return;}
                    if(result==7){safe->switchRenderer();return;}
                    if(result<=2){
                        auto action=std::make_unique<juce::DynamicObject>();
                        action->setProperty("action",result==1?"nativeMixerFileOpen":"nativeMixerFileSave");
                        safe->dispatchFile(juce::var(action.release()));
                        return;
                    }
                    static constexpr const char* tools[]={"nativeAuxPerformance","nativeAuxSoundPad","nativeAuxPlayer","nativeAuxMidi"};
                    safe->dispatchAudioIo(tools[result-3]);
                });
        };
        if(!legacy)showNative(true);
    }
public:
    ~NativeMixerHostSurface()override{
        for(auto* b:std::array<juce::TextButton*,3>{&file,&mode,&resumeAudio})b->setLookAndFeel(nullptr);
        for(auto* shortcut:{&quickPlayer,&quickSoundPad,&quickYouTube})shortcut->setLookAndFeel(nullptr);
        audioIoWindow.reset();aboutWindow.reset();
        for(auto* b:ribbonButtons())b->setLookAndFeel(nullptr);
        for(auto* b:browserButtons())b->setLookAndFeel(nullptr);
        browserViewport.setViewedComponent(nullptr);
        native.setGroupSelectionListener({});
        native.routingBank().onMixerRibbonBadgeChanged={};
        for(auto* b:routingButtons())b->setLookAndFeel(nullptr);
        routingViewport.setViewedComponent(nullptr);
        audioIo.setLookAndFeel(nullptr);headphones.setLookAndFeel(nullptr);
        ioViewport.setViewedComponent(nullptr);
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(nativeActive()&&key.getKeyCode()==juce::KeyPress::F8Key&&!key.getModifiers().isAnyModifierKeyDown()){
            if(dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent()))return false;
            native.toggleFxManager();return true;
        }
        return juce::Component::keyPressed(key);
    }
    enum class WindowCommand {minimise,maximise,close,beginMove};
    std::function<void(WindowCommand)> onWindow;
    void mouseDown(const juce::MouseEvent& e) override{
        if(e.eventComponent==this&&nativeSelected&&e.y<headerHeight&&e.mods.isLeftButtonDown())chromeDragArmed=true;
    }
    void mouseDrag(const juce::MouseEvent& e) override{
        if(chromeDragArmed&&e.getDistanceFromDragStart()>=5){chromeDragArmed=false;if(onWindow)onWindow(WindowCommand::beginMove);}
    }
    void mouseUp(const juce::MouseEvent&) override{chromeDragArmed=false;}
    void mouseDoubleClick(const juce::MouseEvent& e) override{
        if(e.eventComponent==this&&nativeSelected&&e.y<headerHeight&&e.mods.isLeftButtonDown()&&onWindow)onWindow(WindowCommand::maximise);
    }
    void showNative(bool next){
        if((!legacy&&!next)||(initialized&&nativeSelected==next))return;
        initialized=true;nativeSelected=next;
        // Hide the HWND-backed browser BEFORE exposing JUCE components.
        // KeepPageLoadedWhenBrowserIsHidden preserves the sole host session.
        if(legacy)legacy->setVisible(!next);
        native.setVisible(next);
        if(!next)smartIoToast.setOverlayAvailable(false);
        file.setVisible(next);mode.setVisible(!next);quickPlayer.setVisible(next);quickSoundPad.setVisible(next);quickYouTube.setVisible(next);resumeAudio.setVisible(next&&outputHeld);
        for(auto* tab:workflowTabs())tab->setVisible(next);
        for(auto* c:captionButtons())c->setVisible(next);
        if(!next){if(aboutWindow)aboutWindow->hide();project.dismiss();groupConfirm.dismiss();showLibrary.hide();showLibrary.observe({});ioReadback.accept({});audioPanel.hide();native.closeRouting();native.closeFxManager();hideSoundPad();}
        selectWorkflow(next?Workflow::mixer:currentWorkflow);
    }
    bool nativeActive()const{return initialized&&nativeSelected&&native.isShowing()&&native.bankShowing()&&(!legacy||!legacy->isShowing());}
    NativeMixerSurface& nativeSurface(){return native;}
    std::function<void()> onMixerSkinChanged;
    void setMixerSilverSkin(bool silver){
        if(native.setSilverSkin(silver)){repaint();if(onMixerSkinChanged)onMixerSkinChanged();}
    }
     NativeSoundPadStrip& showSoundPad(){
        if(!soundPad){
            soundPad=std::make_unique<NativeSoundPadStrip>(native.artwork());
        }
        soundPad->setVisible(true);quickSoundPad.setToggleState(true,juce::dontSendNotification);resized();
        return *soundPad;
    }
    bool soundPadShowing()const{return nativeSelected&&soundPad&&soundPad->isShowing();}
    void hideSoundPad(){
        if(!soundPad||!soundPad->isVisible())return;
        soundPad->setVisible(false);soundPad->reset();quickSoundPad.setToggleState(false,juce::dontSendNotification);resized();
    }
    NativeSoundPadStrip* soundPadStrip()const noexcept{return soundPad.get();}
    // Viewport ownership only. The window chrome/ribbon and native dialogs
    // keep using the full host rectangle and remain above the Browser sibling.
    enum class BodyWorkspace { mixer, record, dlms };
    std::function<void(BodyWorkspace)> onBodyWorkspace;
    std::function<void(int)> onBrowser;
    std::function<void(const char*)> onBrowserShortcut;
    std::function<bool()> browserVisible;
    void refreshBrowserRibbon(){
        const bool visible=onBrowser&&browserVisible&&browserVisible();
        browserToggle.setToggleState(visible,juce::dontSendNotification);
        const auto caption=onBrowser?(visible?"Hide Browser":"Show Browser"):"Browser unavailable";
        browserToggle.setButtonText(caption);
        browserToggle.setTitle(caption);
        browserToggle.setTooltip(visible?"Hide Browser · keep audio playing":"Show Browser");
        browserToggle.setEnabled(bool(onBrowser));
        for(std::size_t i=0;i<browserShortcuts.size();++i)browserButtons()[i+1]->setEnabled(bool(onBrowserShortcut));
        browserPlayPause.setEnabled(bool(onBrowser));
    }
    void setBrowserTransportFeedback(const juce::String& message){
        browserTransportReadout.setText(message,juce::dontSendNotification);
        browserPlayPause.setTooltip(message.isEmpty()?juce::String("Play / Pause current Browser media"):message);
        browserPlayPause.setTitle(message.isEmpty()?juce::String("Play or pause current browser media"):"Play or pause current browser media. "+message);
    }
    std::function<juce::String()> browserMenuLabel;
    std::function<bool()> browserCanClose;
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    void setRemoteHelpWorkspace(juce::Component* body,juce::Component* toolbar){
        if(remoteHelpBody)removeChildComponent(remoteHelpBody);
        if(remoteHelpToolbar)ribbon.removeChildComponent(remoteHelpToolbar);
        remoteHelpBody=body;remoteHelpToolbar=toolbar;
        if(body)addChildComponent(body);
        if(toolbar)ribbon.addChildComponent(toolbar);
        if(!body&&currentWorkflow==Workflow::remote)showMixerWorkflow(Workflow::mixer);
        resized();
    }
    std::function<void(bool)> onRemoteWorkspaceVisibility;
    std::function<void()> onRemoteWorkspaceOpen,onRemoteWorkspaceClose;
    void openRemoteWorkspace(){if(remoteHelpBody&&nativeActive())showMixerWorkflow(Workflow::remote);}
    void closeRemoteWorkspace(){if(currentWorkflow==Workflow::remote)showMixerWorkflow(Workflow::mixer);}
    bool remoteWorkspaceShowing()const noexcept{return nativeSelected&&currentWorkflow==Workflow::remote&&remoteHelpBody;}
    void setRemoteSessionActive(bool active){
        remoteTab.setActivityIndicator(active);
        remoteTab.setTooltip(active?"Remote session active - open Remote to end":"Remote");
    }
#endif
    void setMixerPreferredZoom(int percent){mixerPreferredZoom=percent;}
    int browserRibbonBottom()const noexcept{return headerHeight+NativeMixerBank::workflowRibbonHeight;}
    void setBrowserMixerBody(juce::Rectangle<int> body){
        if(browserMixerBody==body)return;
        browserMixerBody=body;
        resized();
    }
    void openDlms(){
        if(!nativeActive()||!onBodyWorkspace)return;
        selectWorkflow(Workflow::dlms);onBodyWorkspace(BodyWorkspace::dlms);
    }
    std::function<void(unsigned)> onDlmsSection;
    void openRecord(){
        if(!nativeActive()||!onBodyWorkspace)return;
        selectWorkflow(Workflow::record);
        onBodyWorkspace(BodyWorkspace::record);
    }
    void recordClosed(){if(currentWorkflow==Workflow::record)selectWorkflow(Workflow::mixer);}
    void dlmsClosed(){if(currentWorkflow==Workflow::dlms)selectWorkflow(Workflow::mixer);}
    void openAudioIo(){if(nativeActive()){if(currentWorkflow!=Workflow::dlms)selectWorkflow(Workflow::audioIo);native.closeRouting();audioPanel.open();}}
    void presentAudioIoRecovery(bool firstSetup=false){
        if(!nativeActive()||audioPanel.isVisible())return;
        audioPanel.openForSetup(firstSetup);
    }
    bool offerStartupAudioSetup(){
        if(!assistantHostShowing()||audioPanel.isVisible())return false;
        if(smartIoStartup)return true; // this episode already owns the visible recovery
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        smartIoToast.showAssistant();
        smartIoToast.offerStartup("Audio Asistant",false,"Looking for your audio device");
        // A startup tick can precede the owned assistant's first paint.
        // Do not consume the only offer on a hidden/unavailable overlay.
        if(!smartIoToast.recoveryShowing())return false;
        smartIoStartup=true;
        smartIoRecoveryInventory=juce::var{};
        requestAssistantStartupInventory(false);
        return true;
    }
    bool offerAudioIoRecovery(std::uint64_t episode,bool primaryOpenedUnbound=false,
                              std::function<void()> openAsioPanel={}){
        if(!episode||!assistantHostShowing()||audioPanel.isVisible()||smartIoStartup||
           (smartIoSwitch&&!smartIoRequest.isEmpty())||!dispatchFile)return false;
        if(smartIoRecoveryEpisode==episode)return true;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        if(!smartIoToast.isShowing())return false;
        smartIoSwitch=smartIoSwitchAwaitingConsent=false;
        smartIoRecoveryEpisode=episode;
        smartIoRecoveryInventory=juce::var{};
        recoveryStandbyRequest.clear();
        recoveryStandbySelection.clear();
        recoveryStandbyInventory=juce::var{};
        recoveryStandbyStatus.clear();
        lastRecoveryRescanTopology_.clear();
        // A verified but unbound primary cannot accept a standby sink. Route
        // the next click through primary selection instead of a dead-end list.
        if(primaryOpenedUnbound){
            if(openAsioPanel){
                asioRecoveryPanelAccept=std::move(openAsioPanel);
                smartIoToast.offerAsioRecoveryPanel();
            }else {
                smartIoSwitchAwaitingConsent=true;
                smartIoToast.offerDeviceSwitch();
            }
        }else requestRecoveryStandbyOutputs();
        return true;
    }
    void clearAudioIoRecovery(){
        if(!smartIoRecoveryEpisode)return;
        smartIoRecoveryEpisode=0;
        asioRecoveryPanelAccept={};
        smartIoSwitchAwaitingConsent=false;
        recoveryStandbyRequest.clear();
        recoveryStandbySelection.clear();
        recoveryStandbyInventory=juce::var{};
        recoveryStandbyStatus.clear();
        lastRecoveryRescanTopology_.clear();
        if(!smartIoStartup)smartIoRecoveryInventory=juce::var{};
        if(!smartIoStartup&&smartIoToast.recoveryShowing())smartIoToast.clearStatus();
    }
    bool offerReturningAsio(const juce::String& name,const juce::String& request,std::function<void()> accept){
        if(!assistantHostShowing()||audioPanel.isVisible()||smartIoStartup||
           smartIoSwitch||smartIoSwitchAwaitingConsent||smartIoRequest.isNotEmpty())return false;
        clearAudioIoRecovery();
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        if(!smartIoToast.isShowing())return false;
        smartIoToast.offerAsioReturn(name);
        if(!smartIoToast.recoveryShowing())return false;
        asioReturnRequest=request;
        asioReturnName=name;
        asioReturnAccept=std::move(accept);
        return true;
    }
    void clearReturningAsioOffer(){
        if(!asioReturnAccept)return;
        asioReturnAccept={};
        asioReturnRequest.clear();
        smartIoToast.clearStatus();
    }
    bool narrateAudioDevice(const juce::String& name,bool restored){
        // The floating assistant belongs to the whole native window, not just the
        // visible Mixer bank. Browser and other tabs may own the foreground.
        if(!assistantHostShowing()||audioPanel.isVisible()||
           smartIoStartup||smartIoSwitch||smartIoSwitchAwaitingConsent||
           smartIoRequest.isNotEmpty()||(!restored&&smartIoToast.recoveryShowing()))return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        return showSmartIoToast(NativeSmartIoToast::Stage::outputEvent,name,
            restored?smartIoToast.local("Output is back. Routing restored.",
                                      "Output kembali. Rute pulih."):
                     smartIoToast.local("Your audio device disconnected. I'll check whether it returns.",
                                       "Perangkat audio terlepas. Saya cek apakah bisa tersambung lagi."));
    }
    bool narrateVirtualAsioMain(const juce::String& name){
        if(!assistantHostShowing()||audioPanel.isVisible()||smartIoStartup||smartIoSwitch||
           smartIoSwitchAwaitingConsent||smartIoRequest.isNotEmpty()||
           !smartIoToast.canNarrateAudioWarning())return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,name,
            smartIoToast.local("Audio is routed to a virtual cable, not a speaker. To listen directly, choose your Windows speakers in Audio Device.",
                               "Audio diarahkan ke kabel virtual, bukan speaker. Agar bisa dengar langsung, pilih speaker Windows di Perangkat Audio."));
    }
    bool playerRibbonVisible()const noexcept{return playerToggle.isShowing();}
    void setPlayerRibbonTransport(bool playing,bool hasTracks,bool hasPrevious){
        playerToggle.setButtonText(playing?"Pause":"Play");
        playerToggle.showPause(playing);
        playerToggle.setEnabled(hasTracks);playerStop.setEnabled(hasTracks);
        playerNext.setEnabled(hasTracks);playerPrevious.setEnabled(hasPrevious);
    }
    void setMenuWordmark(juce::Image image){file.setWordmark(std::move(image));}
    std::function<void()> onAudioIoPresented;
    bool audioIoShowing()const noexcept{return audioPanel.isShowing();}
    bool wantsAssistantPlaybackInventory()const {
        return (smartIoStartup||smartIoSwitch)&&smartIoToast.recoveryShowing()&&
            smartIoRequest.isEmpty()&&!audioPanel.isVisible();
    }
    void refreshAssistantRecoveryPlayback(const juce::String& topology){
        if(!smartIoRecoveryEpisode||!smartIoToast.recoveryShowing()||audioPanel.isVisible()||
           !recoveryStandbySelection.isEmpty()||!recoveryStandbyRequest.isEmpty()||
           topology==recoveryStandbyInventory.getProperty("playbackTopology",{}).toString()||
           topology==lastRecoveryRescanTopology_)return;
        lastRecoveryRescanTopology_=topology;
        requestRecoveryStandbyOutputs();
    }
    bool narrateAutomaticStandby(const juce::String& device){
        if(!assistantHostShowing()||!smartIoToast.isShowing()||audioPanel.isVisible()||
           smartIoStartup||smartIoSwitch||!smartIoRequest.isEmpty())return false;
        return showSmartIoToast(NativeSmartIoToast::Stage::outputEvent,device,
            smartIoToast.local("Temporary output connected: ","Output sementara tersambung: ")+device);
    }
    void deviceInventory(const juce::var& v){
        audioPanel.acceptInventory(v);
        if((smartIoStartup||smartIoSwitch)&&smartIoToast.recoveryShowing()&&!audioPanel.isVisible()&&smartIoRequest.isEmpty()){
            const bool freshAssistantScan=v.getProperty("assistantPlaybackScan",{})==juce::var(true);
            const bool openAfterConsent=freshAssistantScan&&std::exchange(assistantPickerOnReceipt,false);
            smartIoRecoveryInventory=v;
            showStartupAudioChoices();
            if(freshAssistantScan&&assistantGoalWaiting()&&!assistantGoalAutoAttempted_){
                assistantGoalAutoAttempted_=true;
                chooseStartupAudioDevice(true);
            }else if(openAfterConsent)chooseStartupAudioDevice();
            return;
        }
        if(smartIoRecoveryEpisode)return; // legacy driver inventory does not own the recovery picker
        const auto proved=firstSetupAsioCandidate(v);
        if(!proved.isEmpty()&&proved!=lastAsioSuggestion&&smartIoRequest.isEmpty()){
            lastAsioSuggestion=proved;
            showSmartIoToast(NativeSmartIoToast::Stage::detected,proved,"Input and output suggested");
        }
    }
    void secondaryOutputInventory(const juce::var& v){
        audioPanel.secondaryInventory(v);
        if(!smartIoRecoveryEpisode||recoveryStandbyRequest.isEmpty()||
           v.getProperty("requestId",{})!=juce::var(recoveryStandbyRequest))return;
        recoveryStandbyRequest.clear();
        recoveryStandbyInventory=v;
        const auto outputs=v.getProperty("outputs",{});
        const auto recommended=v.getProperty("recommendedRecoveryOutput",{}).toString();
        smartIoToast.offerStandbyOutput(recommended,recommended.isNotEmpty()?
            smartIoToast.local("Your device disconnected. Use this one for now?","Perangkat audio lepas. Mau pakai yang ini sementara?"):
            outputs.isArray()&&outputs.size()>0?
            smartIoToast.local("Main output lost. Choose a temporary output.","Output utama terputus. Pilih output sementara."):
            smartIoToast.local("Main output lost. Waiting for a device.","Output utama terputus. Menunggu perangkat."),
            recommended.isNotEmpty());
    }
    void secondaryOutputAck(const juce::var& v){
        audioPanel.secondaryAck(v);
        if(recoveryStandbySelection.isEmpty()||
           v.getProperty("requestId",{})!=juce::var(recoveryStandbySelection))return;
        const auto id=std::exchange(recoveryStandbySelection,juce::String{});
        if(v.getProperty("primaryApply",{})==juce::var(true)){
            smartIoRecoveryRequest=smartIoRequest=id;
            smartIoToast.offerStandbyOutput(v.getProperty("selectedOutput",{}).toString(),
                smartIoToast.local("Connecting MAIN output","Menyambungkan output MAIN"));
            const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
            juce::Timer::callAfterDelay(30'000,[safe,id]{
                if(!safe||safe->smartIoRecoveryRequest!=id)return;
                safe->smartIoRecoveryRequest.clear();
                if(safe->smartIoRequest==id)safe->smartIoRequest.clear();
                if(safe->smartIoRecoveryEpisode&&!safe->audioPanel.isVisible())
                    safe->requestRecoveryStandbyOutputs();
            });
            return; // The canonical deviceApplyAck owns success and failure text.
        }
        if(v.getProperty("ok",{})!=juce::var(true)){
            recoveryStandbyInventory=juce::var{}; // changed endpoint or episode; refresh before any retry
            const auto busy=v.getProperty("drainingOnly",{})==juce::var(true);
            smartIoToast.offerStandbyOutput({},busy?smartIoToast.local(
                "Mixer running. Backup cannot play this setup yet.","Mixer berjalan. Output cadangan belum bisa dipakai untuk setup ini."):
                smartIoToast.local("Output not ready. Choose again shortly.","Output belum siap. Coba pilih lagi sebentar."));
        }else{
            if(auto* opts=recoveryStandbyInventory.getDynamicObject())opts->removeProperty("recommendedRecoveryOutput");
            smartIoToast.offerStandbyOutput({},smartIoToast.local(
                "Opening temporary output","Membuka output sementara"));
        }
    }
    void setRecoveryStandbyState(const juce::String& endpoint,const juce::String& status,bool rendered){
        if(!smartIoRecoveryEpisode||!smartIoToast.recoveryShowing()||
           (status.isEmpty()&&!rendered))return;
        const auto key=status+":"+endpoint+(rendered?"-drain":"");
        if(recoveryStandbyStatus==key)return;
        recoveryStandbyStatus=key;
        if(status.isEmpty()&&rendered&&recoveryStandbyRequest.isEmpty()&&
           recoveryStandbyInventory.getProperty("recommendedRecoveryOutput",{}).toString().isEmpty())
            smartIoToast.offerStandbyOutput({},smartIoToast.local(
                "The mixer is still running, but there's nowhere to play the sound.","Mixer tetap jalan. Suaranya belum bisa keluar."));
        if(status=="Connected")smartIoToast.offerStandbyOutput(endpoint,
            smartIoToast.local("Temporary output connected","Output sementara tersambung"));
        else if(status=="Muted")smartIoToast.offerStandbyOutput(endpoint,
            smartIoToast.local("Temporary output muted","Output sementara dibisukan"));
        else if(status=="Unavailable")smartIoToast.offerStandbyOutput({},
            smartIoToast.local("Could not open output. Choose another.","Output gagal dibuka. Pilih perangkat lain."));
    }
    void showReceipt(const juce::String& event,const juce::var& receipt){showLibrary.receive(event,receipt);}
    void deviceInventoryRejected(const juce::String& reason){
        audioPanel.rejectInventory(reason);
        if((smartIoStartup||smartIoSwitch)&&smartIoToast.recoveryShowing()){
            smartIoRecoveryInventory=juce::var{};
            smartIoToast.offerStartup("Audio Asistant",false,reason);
            return;
        }

    }
    void deviceApplyAck(const juce::var& v){
        const bool correlated=!smartIoRequest.isEmpty()&&v.getProperty("requestId",{}).toString()==smartIoRequest;
        const bool acceptedByPanel=audioPanel.acceptAck(v);
        const bool assistantRequest=correlated&&!smartIoRecoveryRequest.isEmpty()&&smartIoRecoveryRequest==smartIoRequest;
        if(!correlated)return;
        const bool returningAsio=asioReturnApplying==smartIoRequest;
        if(returningAsio)asioReturnApplying.clear();
        smartIoRequest.clear();
        if(assistantRequest)smartIoRecoveryRequest.clear();
        const auto active=v.getProperty("active",{});
        const auto state=v.getProperty("state",{}).toString();
        if((!acceptedByPanel&&!assistantRequest)||v.getProperty("ok",{})!=juce::var(true)||
           (state!="ACCEPTED_LIVE"&&state!="ACCEPTED_MUTED")||
           active.getProperty("driverReadbackStale",{})!=juce::var(false)||
           active.getProperty("open",{})!=juce::var(true)||
           active.getProperty("authorized",{})!=juce::var(true)){
            if(returningAsio&&!audioPanel.isVisible()){
                showSmartIoToast(NativeSmartIoToast::Stage::speech,asioReturnName,
                    smartIoToast.local("Could not confirm ASIO routing.","Rute ASIO belum bisa saya konfirmasi."));
            }else if(assistantRequest&&(smartIoStartup||smartIoSwitch)&&!audioPanel.isVisible()){
                const auto needsMain=state=="NEEDS_REMAP"||state=="DEVICE_READY_MIXER_PENDING";
                if(active.isObject()&&smartIoRecoveryInventory.isObject()){
                    auto updated=smartIoRecoveryInventory.clone();
                    updated.getDynamicObject()->setProperty("active",active);
                    smartIoRecoveryInventory=std::move(updated);
                }
                showStartupAudioChoices(needsMain
                    ?smartIoToast.local("Device connected; MAIN is not routed.","Perangkat tersambung, tetapi MAIN belum tersambung.")
                    :smartIoToast.local("Device not ready. Choose another.","Perangkat belum siap. Pilih yang lain."));
                if(needsMain)dispatchAudioIo("nativeAudioIoInventory");
            }else if(assistantRequest&&smartIoRecoveryEpisode&&!audioPanel.isVisible()){
                smartIoRecoveryInventory=juce::var{};
                smartIoToast.offerRecovery({},v.getProperty("error","Choose a device manually").toString());
            }else smartIoToast.clearStatus();
            return;
        }
        if(assistantRequest){smartIoStartup=smartIoSwitch=false;smartIoRecoveryInventory=juce::var{};clearAudioIoRecovery();}
        const bool live=state=="ACCEPTED_LIVE"&&v.getProperty("mixerBound",{})==juce::var(true)&&
            v.getProperty("outputMuted",{})==juce::var(false);
        if(!live&&v.getProperty("canResumeRestoredOutput",{})==juce::var(true)){
            smartIoToast.setOutputResumeOffer(true);
            smartIoToast.clearStatus();
            return;
        }
        // Apply readback is a snapshot, not a chat event. A connected route
        // can be armed on a subsequent tick; never queue a verdict about silence.
        if(live){
            const auto output=active.getProperty("playbackDevice",{}).toString();
            if(output.isNotEmpty())setSmartIoPlaybackDevice(output,MixerAudioStatus::running);
        }
        smartIoToast.clearStatus();
        if(assistantRequest&&assistantGoalWaiting()){
            const auto goal=std::exchange(assistantGoalWaiting_,{});
            if(live)finishAssistantGoal(*goal);
        }
    }
    using MixerAudioStatus=NativeSmartIoToast::MixerAudioStatus;
    void setSmartIoPlaybackStatus(MixerAudioStatus status){smartIoToast.setPlaybackAudioStatus(status);}
    void setSmartIoPlaybackDevice(const juce::String& name,MixerAudioStatus status=MixerAudioStatus::connected){
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        smartIoToast.setPlaybackDeviceName(name,status);
        if(name.isEmpty()){offeredAssistantInput.reset();smartIoToast.setInputOffer();}
    }
    void showFirstPlaybackDevice(const juce::String& name,bool routed=false){
        setSmartIoPlaybackDevice(name,routed?MixerAudioStatus::running:MixerAudioStatus::connected);
        smartIoToast.clearStatus();
    }
    void showStartupSessionRestored(bool previous,bool held){
        if(!nativeSelected)return;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        smartIoToast.offerRestoredSession(previous?"Backup checkpoint restored · MAIN paused":
            held?"Autosave restored · MAIN paused":"Latest autosaved settings restored");
    }
    void describeOpenedMixer(const juce::var& accepted,bool fxHeld){
        const auto state=MixerProjection::read(accepted);
        if(!state||!nativeSelected)return;
        const auto count=[&](unsigned ordinal){
            const auto row=std::find_if(state->channels.begin(),state->channels.end(),[&](const auto& c){
                return c.known&&(ordinal==0?c.id==state->main:c.role=="INPUT"&&c.displayOrdinal==ordinal);
            });
            return row==state->channels.end()?0:static_cast<int>(row->effects.size());
        };
        const auto vocal=count(1),music=count(2),master=count(0);
        auto copy=smartIoToast.local("I opened your mixer settings.","Setelan mixer sudah saya buka.");
        if(vocal||music||master){
            juce::StringArray parts;
            if(vocal)parts.add("CH 01: "+juce::String(vocal));
            if(music)parts.add("CH 02: "+juce::String(music));
            if(master)parts.add("MAIN: "+juce::String(master));
            copy+=smartIoToast.local(" Effects in "," Efek di ")+parts.joinIntoString(", ")+".";
        }
        if(state->logicalOnly)
            copy+=smartIoToast.local(" Audio isn't connected yet."," Audio belum tersambung.");
        else if(fxHeld)
            copy+=smartIoToast.local(" Some effects couldn't be loaded."," Sebagian efek belum bisa dimuat.");
        showSmartIoToast(NativeSmartIoToast::Stage::speech,
            smartIoToast.local("Mixer settings","Setelan mixer"),copy);
    }
    void offerStarterSoundPad(bool available,bool hasStarterEffects=false){
        // A still-live SoundPad suggestion must not reappear on the next
        // CONTROL tick while the operator is in a mic walkthrough.
        available=available&&!guidedVocal_;
        if(available&&!assistantSoundPadVisible_)assistantPacing_.spoke(assistantNow());
        assistantSoundPadVisible_=available;
        smartIoToast.setStarterSoundPadOffer(available,hasStarterEffects);
    }
    bool assistantContextReady() noexcept {
        return assistantOptionalSlot(!guidedVocal_&&nativeActive()&&!audioPanel.isVisible()&&smartIoToast.canOfferContextHelp());
    }
    void serviceAssistantMicLevel(std::uint64_t now,std::uint64_t scope,std::uint64_t callbacks){
        if(assistantLiveScope!=scope){
            assistantLiveScope=scope;assistantMicKey.reset();assistantMicOffer.reset();
            assistantCadence.clearEvidence();smartIoToast.setQuietMicOffer(false);
        }
        if(!assistantCadence.tick(now))return;
        if(callbacks&&callbacks!=assistantLastMicCallback&&scope)
            assistantLastMicReceipt=now;
        assistantLastMicCallback=callbacks;
        const auto candidate=assistantMicGainCandidate();
        const auto same=assistantMicKey==candidate;
        if(!same)assistantCadence.clearEvidence();
        assistantMicKey=candidate;
        if(assistantMicOffer&&(!candidate||candidate!=assistantMicOffer||now>=assistantMicOfferUntil||
                              assistantLastMicReceipt+2000<now||assistantMicPeak()>-22.f)){
            assistantMicOffer.reset();smartIoToast.setQuietMicOffer(false);
        }
        if(!candidate||!same||!scope||!callbacks||assistantMicOffered){
            assistantCadence.clearEvidence();return;
        }
        if(assistantCadence.observeQuiet(now,callbacks,assistantMicPeak())&&assistantContextReady()&&smartIoToast.showQuietMicOffer()){
            assistantPacing_.spoke(assistantNow());
            assistantMicOffer=candidate;assistantMicOffered=true;assistantMicOfferUntil=now+18000;
        }
    }
    void starterSoundPadSpeech(const char* en,const char* id){
        if(vocalSetupCanSpeak())showSmartIoToast(NativeSmartIoToast::Stage::advice,"SoundPad",
            smartIoToast.local(en,id));
    }
    std::function<bool()> canSubmitVocalSetup;
    bool starterWorkInFlight()const noexcept{
        return assistantMicSetup||(guidedVocal_&&guidedVocal_->goal)||karaokeStarter_;
    }
    bool starterMixerPending(){
        return starterWorkInFlight()||guidedVocal_||assistantGoalWaiting()||
            (!assistantGoalChosen_&&starterMixerNeedsGoal());
    }
    void serviceStarterMixer(bool verifiedMain){
        // The file worker can finish without a graph notification.
        if(guidedVocal_&&guidedVocal_->goal)serviceGuidedVocal();
        if(karaokeStarter_)scheduleKaraokeStarter();
        if(!verifiedMain||!nativeActive()||outputHeld||assistantDriverStalled_||
           audioPanel.isVisible()||assistantMicSetup||guidedVocal_||karaokeStarter_||
           assistantGoalWaiting()||assistantGoalChosen_||starterGoalPresented_||
           !smartIoToast.canOfferContextHelp()||!juce::Process::isForegroundProcess()||
           juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()||
           juce::Component::getNumCurrentlyModalComponents()!=0)return;
        if(!starterMixerNeedsGoal())return;
        const auto& p=native.routingBank().routingProjection();
        // Only an exact, verified ASIO Mic 1 may be routed before the user
        // chooses a use case. Never replace a saved or manually assigned source.
        if(starterMicAttempt_!=std::pair{p.epoch,p.workspace}){
            if(const auto pin=currentAssistantInput(true)){
                starterMicAttempt_=std::pair{p.epoch,p.workspace};
                if(applyAssistantInput(pin,{},true))return;
            }
        }
        // If there is no safe capture pin, setup still moves forward.
        showAssistantGoalMenu();
    }
    std::function<void(bool)> onBrowserAdFilterChoice;
    bool offerBrowserAdFilter(){
        // Filter preference belongs to the app, even when the Mixer bank is not visible.
        if(!assistantOptionalSlot(assistantHostShowing()&&!guidedVocal_&&!starterWorkInFlight()&&
                                  !audioPanel.isVisible()&&smartIoToast.canOfferBrowserAdFilter()))return false;
        if(!smartIoToast.isShowing())return false;
        assistantPacing_.spoke(assistantNow());
        smartIoToast.setBrowserAdFilterOffer(true);
        return true;
    }
    bool browserAdFilterOfferVisible() const noexcept {return smartIoToast.browserAdFilterOfferVisible();}
    bool browserAdFilterOfferDismissed() const noexcept {return smartIoToast.browserAdFilterOfferDismissed();}
    void clearBrowserAdFilterOffer(){smartIoToast.setBrowserAdFilterOffer(false);}
    enum class BrowserAdFeedback { nextOpen, active, unconfirmed };
    bool browserAdFilterSpeech(BrowserAdFeedback result){
        if(!assistantHostShowing()||!juce::Process::isForegroundProcess()||
           guidedVocal_||starterWorkInFlight()||audioPanel.isVisible()||
           !smartIoToast.canOfferBrowserAdFilter())return false;
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Browser",
            result==BrowserAdFeedback::active?
                smartIoToast.local("The Browser ad filter is on. Its activity is shown at the bottom of the Browser.",
                                   "Filter iklan sudah aktif. Lihat aktivitasnya di bagian bawah Browser."):
            result==BrowserAdFeedback::nextOpen?
                smartIoToast.local("All set! I'll turn on the filter when you open the Browser.",
                                   "Siap! Filternya akan aktif saat kamu buka Browser."):
                smartIoToast.local("I couldn't confirm the ad filter. Try again in the Browser menu.",
                                   "Filter iklan belum bisa saya pastikan aktif. Coba lagi lewat menu Browser."));
    }
    bool offerMusicFx(const char* en,const char* id,bool review,std::function<void(bool)> answer){
        if(musicQuestionAnswer_||!assistantContextReady())return false;
        musicQuestionAnswer_=std::move(answer);
        assistantPacing_.spoke(assistantNow());
        smartIoToast.setGuidedVocalQuestion(smartIoToast.local(en,id),review);
        return true;
    }
    bool musicQuestionDismissed()const noexcept{return smartIoToast.isChatBubbleDismissed();}
    bool musicQuestionVisible()const noexcept{
        return bool(musicQuestionAnswer_)&&smartIoToast.assistantQuestionVisible();
    }
    void clearMusicQuestion(){
        if(!musicQuestionAnswer_)return;
        musicQuestionAnswer_={};smartIoToast.setGuidedVocalQuestion({});
    }
    bool musicFxSpeech(const char* en,const char* id){
        if(!assistantHostShowing()||audioPanel.isVisible()||!smartIoToast.canNarratePassive())return false;
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Musik",smartIoToast.local(en,id));
    }
    bool showVendorSafePlayback(bool held){
        if(!nativeSelected)return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Mixer",smartIoToast.local(
            held?"Your saved mixer is safe. I prepared a clean mixer; sound is still muted.":"Your saved mixer is safe. I prepared a clean mixer without the old plug-ins; you can play music.",
            held?"Setelan lama aman. Saya siapkan mixer baru; suara masih dibisukan.":"Setelan lama aman. Saya siapkan mixer baru tanpa plugin lama. Kamu bisa putar musik."));
    }
    bool startupMediaFallbackSpeech(bool savedFx){
        if(!assistantHostShowing()||audioPanel.isVisible()||
           !smartIoToast.canNarratePassive())return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Mixer",smartIoToast.local(
            savedFx?"Music is playing in a temporary mixer. Your original effects and settings remain saved."
                   :"Music is playing on your selected output. Your previous mixer settings are safe; use Audio Device to reconnect them.",
            savedFx?"Musik sudah mengalir lewat mixer sementara. Efek dan setelan aslimu tetap tersimpan."
                   :"Musik sudah mengalir ke output pilihanmu. Setelan mixer sebelumnya tetap aman; buka Perangkat Audio untuk menyambungkannya."));
    }
    bool savedMixerRecoverySpeech(bool damaged,bool temporaryReady){
        if(!assistantHostShowing()||audioPanel.isVisible()||
           !smartIoToast.canNarrateAudioWarning())return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Mixer",smartIoToast.local(
            damaged?"The saved mixer could not be read. I kept the original file; open a saved mixer or backup."
            :temporaryReady?"Some saved settings could not load. Music can play in a temporary mixer; your original file is safe."
            :"Some saved effects or settings could not load. Your file is safe; check Effects, then reopen it.",
            damaged?"Setelan tersimpan belum bisa dibuka. File asli tidak saya ubah; buka mixer tersimpan atau cadangannya."
            :temporaryReady?"Sebagian setelan belum bisa dibuka. Musik bisa diputar lewat mixer sementara; file aslimu aman."
            :"Sebagian efek atau setelan belum bisa dibuka. File aslimu aman; cek Effects lalu buka kembali."));
    }
    bool signalPathRecoverySpeech(armix::device::MixerSignalPathRecoveryPolicy::Stage stage){
        using Stage=armix::device::MixerSignalPathRecoveryPolicy::Stage;
        if(!assistantHostShowing()||audioPanel.isVisible()||
           !smartIoToast.canNarrateAudioWarning()||stage==Stage::none)return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        const auto detail=stage==Stage::mainSinkUnavailable
            ?smartIoToast.local("The MAIN output pair is unavailable. Other active outputs are unchanged; check Audio Device.",
                "Output MAIN belum tersedia. Output lain tidak saya ubah; cek Perangkat Audio.")
            :stage==Stage::outputNotArmed
            ?smartIoToast.local("Sound reaches the mixer, but MAIN is not running yet. I'll keep the selected device ready.",
                "Suara sudah masuk, tapi output belum aktif. Buka Perangkat Audio untuk melanjutkan.")
            :stage==Stage::mainToDriverSilent
            ?smartIoToast.local("Audio reaches MAIN but not the device. Check Audio Device; your mix is unchanged.",
                "Suara sudah sampai ke output mixer, tapi belum keluar ke perangkat. Cek Perangkat Audio; setelanmu tetap aman.")
            :smartIoToast.local("Sound enters a channel but isn't reaching MAIN. Check the channel routing; your other outputs aren't changed.",
                "Suara masuk, tapi belum sampai output. Buka Routing untuk periksa sambungan; jalur lain tidak saya ubah.");
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Mixer",detail);
    }
    bool browserRouteSpeech(const juce::String& channel){
        if(!nativeSelected||channel.isEmpty())return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        if(!smartIoToast.canNarratePassive())return false;
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Browser",
            smartIoToast.local("I routed Browser audio to ","Saya arahkan audio Browser ke ")+channel+".");
    }
    bool mixerHealthSpeech(armix::device::MixerAssistantNoticePolicy::Notice notice){
        using Notice=armix::device::MixerAssistantNoticePolicy::Notice;
        if(!nativeActive()||audioPanel.isVisible()||
           (!smartIoToast.canNarrateAudioWarning()&&!musicQuestionVisible()))return false;
        if(notice==Notice::none)return false;
        return showSmartIoToast(NativeSmartIoToast::Stage::speech,"Mixer",
            notice==Notice::renderLate
                ?smartIoToast.local("Audio processing is repeatedly running late.","Proses audio beberapa kali terlambat.")
                :smartIoToast.local("Output level is close to its limit.","Level output hampir mencapai batas."));
    }
    bool vocalSetupCanSpeak() const {return !smartIoToast.hasPriorityDevicePrompt();}
    void observeGuidedMicSignal(const juce::var& audioState){
        if(!guidedVocal_||guidedVocal_->phase!=GuidePhase::signal||!vocalSetupCanSpeak()||!smartIoToast.isShowing())return;
        const auto* mic=liveGuidedVocalTarget();
        if(!mic||mic->name!="MIC"||mic->icon!="inst:mic"||mic->clip)return;
        const auto& bank=native.routingBank();
        const auto& projection=bank.routingProjection();
        const auto meterRevision=bank.routingSnapshot().getProperty("telemetry",{}).getProperty("channelMeterGraphRevision",{});
        if(meterRevision!=juce::var(decimalText(projection.revision)))return;
        // Raw callback inputs are compact. Map the chosen physical pin to
        // that order using the same-epoch enabled set, never by pin number.
        const auto live=audioState.getProperty("dryRoutingLab",{});
        if(live.getProperty("epoch",{}).toString()!=decimalText(projection.epoch)||
           live.getProperty("revision",{}).toString()!=decimalText(projection.revision)||
           audioState.getProperty("driverReadbackStale",false)!=juce::var(false))return;
        const auto ports=bank.routingSnapshot().getProperty("device",{}).getProperty("enabledInputs",{});
        const auto peaks=audioState.getProperty("captureCallbackPeaks",{});
        const auto counts=audioState.getProperty("captureCallbackSignalBlocks",{});
        if(!ports.isArray()||!peaks.isArray()||!counts.isArray()||
           ports.size()!=peaks.size()||ports.size()!=counts.size())return;
        std::array<bool,64> seen{};
        int compact=0;
        const int pin=guidedVocal_->scope.pin;
        for(const auto& port:*ports.getArray()){
            const int index=int(port);
            if(!port.isInt()||index<0||index>=int(seen.size())||seen[static_cast<std::size_t>(index)])return;
            seen[static_cast<std::size_t>(index)]=true;
            if(index<pin)++compact;
        }
        if(pin<0||pin>=int(seen.size())||!seen[static_cast<std::size_t>(pin)]||
           std::max(mic->peakL,mic->peakR)< -52.f)return;
        const auto sequence=finiteNumber((*counts.getArray())[compact]);
        if(!sequence||*sequence<1.||*sequence>=9007199254740992.)return;
        const auto raw=amplitudeDb((*peaks.getArray())[compact]);
        if(!guidedVocal_->meter.observe(juce::Time::getMillisecondCounter(),
            static_cast<std::uint64_t>(*sequence),raw))return;
        guidedVocal_->phase=GuidePhase::chooseEffect;
        guidedVocal_->started=juce::Time::getMillisecondCounter();
        showSmartIoToast(NativeSmartIoToast::Stage::speech,"MIC / CH 01",smartIoToast.local(
            "Great! That mic signal reached the mixer.","Yey! Suara mic sudah masuk ke mixer."));
    }
    void guidedVocalResult(const juce::String& token,bool success,const juce::String& instance={},const juce::String& preset={}){
        if(!guidedVocal_||guidedVocal_->token!=token)return;
        const auto was=guidedVocal_->phase;
        guidedVocal_->token.clear();
        if(!liveGuidedVocalTarget()){
            stopGuidedVocal("Your routing changed. I kept the remaining settings untouched.",
                            "Jalur audio berubah. Setelan lainnya tetap saya jaga.");
            return;
        }
        if(!success){
            if(guidedVocal_->goal&&was==GuidePhase::installing){
                ++guidedVocal_->unavailable;
                advanceGuidedVocal();
                return;
            }
            stopGuidedVocal("I couldn't confirm that change. Your existing settings are safe.",
                            "Perubahan terakhir belum bisa saya pastikan. Setelan lama tetap utuh.");
            return;
        }
        guidedVocal_->started=juce::Time::getMillisecondCounter();
        if(was==GuidePhase::naming){
            // Explicit Karaoke/Radio choice is permission to prepare the rack.
            // The route has already been verified; silence is not a setup failure.
            if(guidedVocal_->goal){
                guidedVocal_->phase=GuidePhase::chooseEffect;
                showSmartIoToast(NativeSmartIoToast::Stage::vocalPreparing,"MIC / CH 01",smartIoToast.local(
                    "I'll set up the vocal effects now.",
                    "Sekarang saya siapkan efek vokalnya."));
                return;
            }
            guidedVocal_->phase=GuidePhase::signal;
            showSmartIoToast(NativeSmartIoToast::Stage::speech,"MIC / CH 01",smartIoToast.local(
                "Try saying a few words so I can check your mic.","Coba ngomong sebentar, ya. Saya cek mic kamu."));
            return;
        }
        if(was==GuidePhase::installing){
            const auto fx=guidedVocal_->step;
            if(fx==GuidedVocalFx::noise&&!guidedVocal_->goal){
                guidedVocal_->antiInstance=instance;
                guidedVocal_->phase=GuidePhase::chooseNoisePreset;
            }else advanceGuidedVocal();
            if(guidedVocal_->goal){guidedEffectAppliedSpeech(fx);return;}
            auto message=guidedEffectName(fx)+smartIoToast.local(" is on your mic channel."," sudah terpasang di channel mic.");
            if(preset.isNotEmpty())message+=smartIoToast.local(" Preset: "," Preset: ")+preset+".";
            if(fx==GuidedVocalFx::eq)message+=smartIoToast.local(" I left it flat so you can shape your tone.",
                                                               " Kurvanya saya biarkan datar supaya kamu bisa bentuk sendiri.");
            showSmartIoToast(NativeSmartIoToast::Stage::speech,"MIC / CH 01",message);
            return;
        }
        if(was==GuidePhase::settingNoise){
            advanceGuidedVocal();
            showSmartIoToast(NativeSmartIoToast::Stage::speech,"MIC / CH 01",smartIoToast.local(
                "Anti Noiz is set to ","Anti Noiz sudah saya set ke ")+preset+".");
        }
    }
    juce::String assistantCopy(const char* en,const char* id)const{return smartIoToast.local(en,id);}
    void vocalSetupSpeech(NativeSmartIoToast::Stage stage,const juce::String& detail){
        if(stage!=NativeSmartIoToast::Stage::vocalPreparing){
            ++assistantFocusSerial;
            native.routingBank().setAssistantSpotlight(0,false);
        }
        if(vocalSetupCanSpeak())showSmartIoToast(stage,"MIC / CH 01",detail);
    }
    void namedPresetReceipt(const char* event,const juce::var& v){audioPanel.namedReceipt(event,v);}
    std::function<void(bool)> onModeChanged;
    std::function<void()> onResumeAudio;
    void setRestoredOutputResumeAvailable(bool available){smartIoToast.setOutputResumeOffer(available);}
    void setOutputState(bool main,bool secondary,bool driverStalled=false,bool held=false,bool signal=false){
        const bool layoutChanged=held!=outputHeld;
        outputHeld=held;
        assistantMainReady_=main&&!driverStalled;
        assistantSecondaryReady_=secondary;
        assistantDriverStalled_=driverStalled;
        const auto now=juce::Time::getMillisecondCounter();
        if(signal&&!held&&!driverStalled)lastOutputSignal=now;
        if(held||driverStalled)lastOutputSignal=0;
        const bool recentSignal=lastOutputSignal!=0&&(now-lastOutputSignal)<1000;
        const auto next=held?"MAIN paused":driverStalled?"AUDIO DRIVER NOT RESPONDING":
            recentSignal?"Audio output active":main?(secondary?"MAIN + EXT ready":"MAIN ready"):
            (secondary?"EXT ready":"Audio standby");
        if(layoutChanged){resumeAudio.setVisible(nativeSelected&&outputHeld);resized();}
        if(outputState!=next){outputState=next;refreshStatus();}
    }
    void notice(const juce::String& message,bool error){
        if(message!=noticeText||noticeError!=error){noticeText=message;noticeError=error;refreshStatus();}
    }
    void resized()override{
        auto area=getLocalBounds();
        if(initialized){
            auto bar=area.removeFromTop(headerHeight);
            if(nativeSelected){
                const auto caps=captionButtons();
                for(auto it=caps.rbegin();it!=caps.rend();++it)(*it)->setBounds(centredChrome(bar.removeFromRight(getWidth()<=1000?30:34),32));
            }
            if(nativeSelected){
                quickYouTube.setVisible(bool(onBrowserShortcut));
                for(auto* b:{&quickYouTube,&quickSoundPad,&quickPlayer})
                    if(b->isVisible())b->setBounds(centredChrome(bar.removeFromRight(28),24).reduced(2,0));
                // Recovery only: the playing mixer has no click-to-stop control.
                if(resumeAudio.isVisible()){
                    resumeAudio.setBounds(getWidth()-116,headerHeight+7,108,27);
                    resumeAudio.toFront(false);
                }
            }
            if(nativeSelected){
                file.setBounds(centredChrome(bar.removeFromLeft(129),32));
                const auto tabs=workflowTabs();
                const int available=std::max(0,bar.getWidth()-NativeWorkflowTab::overlap);
                const bool remotePresent=
#if defined(ARMIX_ARSONLINK_LAN_DEV)
                    remoteHelpBody!=nullptr;
#else
                    false;
#endif
                compactWorkflows=!showWideWorkflows(std::max(0,available-(remotePresent?80:0)));
                const bool compactRecord=remotePresent||showCompactRecordTab(available);
                const auto lastCompact=currentWorkflow==Workflow::record&&!compactRecord?Workflow::record:Workflow::dlms;
                const int count=compactWorkflows?(compactRecord?5:4)+(remotePresent?1:0):9+(remotePresent?1:0);
                const auto preferred=getWidth()<=760?80:getWidth()<=1200?90:NativeWorkflowTab::designAdvance;
                const int advance=std::min(available/count,preferred);
                for(std::size_t i=0;i<tabs.size();++i){
                    auto* tab=tabs[i];
                    const auto workflow=tab->workflow();
                    const bool visible=workflow==Workflow::remote?remotePresent:
                        (!compactWorkflows||workflow==Workflow::mixer||workflow==Workflow::audioIo||
                         workflow==Workflow::browser||workflow==lastCompact||(compactRecord&&workflow==Workflow::record));
                    tab->setVisible(visible);
                    tab->setBounds(visible?centredChrome(bar.removeFromLeft(advance),NativeWorkflowTab::svgHeight)
                                          :juce::Rectangle<int>{});
                }
                bar.removeFromLeft(NativeWorkflowTab::overlap);
            }else mode.setBounds(bar.removeFromRight(190).reduced(2,4));
            statusBounds=bar.reduced(4,0);
        }
        if(legacy)legacy->setBounds(area);
        const auto mixerArea=browserMixerBody.isEmpty()?area:area.getIntersection(browserMixerBody);
        const bool padOpen=nativeSelected&&soundPad&&soundPad->isVisible()&&mixerArea.getHeight()>0;
        const auto channelCapacity=responsiveBankCapacity(mixerArea.getWidth(),padOpen);
        // The recovery button only reserves space while actually present.
        // The strip bank, MAIN and footer still own the complete area.
        const int ribbonInset=nativeSelected&&resumeAudio.isVisible()
            ? std::clamp(area.getRight()-resumeAudio.getX()+4,0,area.getWidth()) : 0;
        // Docking changes the strip bank only. All workflows, including
        // Mixer, own one full-width host ribbon above the Browser/splitter.
        native.routingBank().layoutHostedMixerRibbon(area.getWidth(),ribbonInset);
        // Zoom the mixer body only. Browser HWND, shell chrome and dialogs
        // stay in host coordinates; JUCE maps pointer events through the transform.
        const auto bodyWithoutFooter=mixerArea.withTrimmedBottom(std::min(mixerArea.getHeight(),mixerStatusBarHeight));
        const auto preferredScale=armix::ui::mixer_zoom::effectivePercent(mixerPreferredZoom,
            mixerArea.getHeight(),armix::ui::mixer_zoom::svgBodyDesignHeight)/100.0f;
        const auto scale=hostedMixerFitScale(preferredScale,bodyWithoutFooter.getHeight(),
                                            NativeMixerBank::workflowRibbonHeight);
        // Keep the surface anchored at the titlebar. Only the strip-deck
        // inset compensates for zoom under the unscaled host ribbon.
        const int deckTop=int(std::ceil(double(NativeMixerBank::workflowRibbonHeight)/double(scale)));
        const auto transform=juce::AffineTransform::scale(scale)
            .translated(mixerArea.getX()*(1-scale),mixerArea.getY()*(1-scale));
        if(native.getTransform()!=transform)native.setTransform(transform);
        const auto newFooter=mixerArea.withTop(bodyWithoutFooter.getBottom());
        if(mixerFooterBounds!=newFooter){
            repaint(mixerFooterBounds.getUnion(newFooter));mixerFooterBounds=newFooter;
        }
        const auto logicalMixerArea=bodyWithoutFooter.withSize(
            int(std::floor(bodyWithoutFooter.getWidth()/scale)),int(std::floor(bodyWithoutFooter.getHeight()/scale)));
        // Keep the compact bank and pinned MAIN selected in shell coordinates;
        // a height-driven body transform must not change its breakpoints.
        native.setResponsiveBounds(logicalMixerArea,channelCapacity,padOpen?soundPad.get():nullptr,deckTop);
        // Browser space first. When undocked, clamp the whole Assistant
        // (including saved drag positions) away from the pinned MAIN column.
        // Use the bank's actual column mapped through the mixer zoom/viewport.
        constexpr int edge=10;
        const auto safeBody=area.withTrimmedTop(NativeMixerBank::workflowRibbonHeight)
            .withTrimmedBottom(mixerStatusBarHeight).reduced(edge);
        auto& bank=native.routingBank();
        const auto mainColumn=getLocalArea(&bank,bank.pinnedMainColumn());
        const auto rightDock=safeBody.withLeft(std::clamp(mixerArea.getRight()+edge,
            safeBody.getX(),safeBody.getRight()));
        const auto leftDock=safeBody.withRight(std::clamp(mixerArea.getX()-edge,
            safeBody.getX(),safeBody.getRight()));
        const auto leftOfMain=mainColumn.isEmpty()?safeBody:
            safeBody.withRight(std::clamp(mainColumn.getX()-edge,safeBody.getX(),safeBody.getRight()));
        const auto preferredPetArea=rightDock.getWidth()>=NativeSmartIoToast::minimumWidth?rightDock:
            leftDock.getWidth()>=NativeSmartIoToast::minimumWidth?leftDock:leftOfMain;
        // A changing/temporarily absent MAIN column must not take the
        // independent assistant away. Prefer its safe dock; only then use
        // the actual mixer body as a transient fallback.
        const auto petArea=preferredPetArea.getWidth()>=NativeSmartIoToast::minimumWidth&&
            preferredPetArea.getHeight()>=NativeSmartIoToast::preferredHeight?preferredPetArea:safeBody;
        const int toastWidth=std::min(NativeSmartIoToast::preferredWidth,petArea.getWidth());
        assistantSafeArea=petArea;
        const bool floating=syncOwnedAssistant();
        if(!floating)smartIoToast.placeIn(petArea,toastWidth);
        smartIoToast.setOverlayAvailable(nativeSelected&&(floating||
            (toastWidth>=NativeSmartIoToast::minimumWidth&&petArea.getHeight()>=NativeSmartIoToast::preferredHeight)));
        const auto ioArea=getLocalBounds().reduced(12);
        if(!audioIoWindow)audioPanel.setBounds(ioArea.withSizeKeepingCentre(juce::jmin(1050,ioArea.getWidth()),juce::jmin(740,ioArea.getHeight())));
        groupConfirm.setBounds(area.withSizeKeepingCentre(juce::jmin(470,area.getWidth()),juce::jmin(244,area.getHeight())));
        project.setBounds(area.withSizeKeepingCentre(juce::jmin(420,area.getWidth()),juce::jmin(176,area.getHeight())));
        showLibrary.setBounds(area.withSizeKeepingCentre(juce::jmin(540,area.getWidth()),juce::jmin(228,area.getHeight())));
        ribbon.setBounds((currentWorkflow==Workflow::mixer?area:area.withTrimmedRight(ribbonInset))
            .withHeight(NativeMixerBank::workflowRibbonHeight));
        if(currentWorkflow==Workflow::browser){
            browserViewport.setBounds(ribbon.getLocalBounds());
            constexpr std::array<int,7> widths{132,mixerRibbonControlHeight,98,96,116,113,82};
            const std::array<juce::TextButton*,7> buttons{&browserToggle,&browserPlayPause,&browserYouTube,
                &browserSpotify,&browserSoundCloud,&browserApple,&browserSuno};
            int x=10;
            for(std::size_t i=0;i<buttons.size();++i){buttons[i]->setBounds(x,mixerRibbonControlY,widths[i],mixerRibbonControlHeight);x+=widths[i]+7;}
            const int readoutWidth=std::clamp(browserViewport.getWidth()-x-3,0,204);
            browserTransportReadout.setBounds(x+3,mixerRibbonControlY,
                readoutWidth>=156?readoutWidth:0,mixerRibbonControlHeight);
            browserCommands.setSize(std::max(x+3,browserViewport.getWidth()),36);
        }
        if(currentWorkflow==Workflow::routing)layoutRoutingRibbon();
        if(currentWorkflow==Workflow::audioIo){
            ioViewport.setBounds(ribbon.getLocalBounds());
            ioReadback.setBounds(0,0,525,34);
            const bool compact=getWidth()<=1000;
            audioIo.setBounds(532,mixerRibbonControlY,compact?81:87,mixerRibbonControlHeight);
            headphones.setBounds(compact?618:627,mixerRibbonControlY,96,mixerRibbonControlHeight);
            ioCommands.setSize(std::max(headphones.getRight()+6,ioViewport.getWidth()),36);
        }
        auto tools=ribbon.getLocalBounds().withTrimmedLeft(13).withTrimmedRight(12)
            .withY(mixerRibbonControlY).withHeight(mixerRibbonControlHeight);
        if(currentWorkflow==Workflow::player){
            for(auto* key:playerTransportButtons()){
                key->setBounds(tools.removeFromLeft(mixerRibbonControlHeight));
                tools.removeFromLeft(6);
            }
            tools.removeFromLeft(8);
        }
        for(auto* button:ribbonButtons())if(currentWorkflow!=Workflow::fx&&currentWorkflow!=Workflow::scenes&&button->isVisible()){
            const auto size=panelLook.getTextButtonFont(*button,mixerRibbonControlHeight);
            const int width=juce::jmax(64,juce::roundToInt(juce::TextLayout::getStringWidth(size,button->getButtonText()))+32);
            button->setBounds(tools.removeFromLeft(width));
            tools.removeFromLeft(8);
        }
        if(currentWorkflow==Workflow::fx){
            // Measured against the actual approved WebView FX workflow.
            const bool narrow=getWidth()<=1000;
            workflowFxPower.setBounds(13,mixerRibbonControlY,52,mixerRibbonControlHeight);
            plugins.setBounds(narrow?70:73,mixerRibbonControlY,narrow?96:102,mixerRibbonControlHeight);
            fxPerformance.setBounds(narrow?171:183,mixerRibbonControlY,100,mixerRibbonControlHeight);
            tools=ribbon.getLocalBounds().withTrimmedLeft(fxPerformance.getRight()+8)
                .withTrimmedRight(12).withY(mixerRibbonControlY).withHeight(mixerRibbonControlHeight);
        }
        if(currentWorkflow==Workflow::scenes){
            showSave.setBounds(13,mixerRibbonControlY,84,mixerRibbonControlHeight);showBrowse.setBounds(104,mixerRibbonControlY,107,mixerRibbonControlHeight);
            tools=ribbon.getLocalBounds().withTrimmedLeft(219).withTrimmedRight(12).withY(mixerRibbonControlY).withHeight(mixerRibbonControlHeight);
        }
        ribbon.statusBounds=currentWorkflow==Workflow::routing||currentWorkflow==Workflow::audioIo||currentWorkflow==Workflow::browser||currentWorkflow==Workflow::remote?juce::Rectangle<int>{}:tools.reduced(9,0);
#if defined(ARMIX_ARSONLINK_LAN_DEV)
        const bool showRemote=remoteWorkspaceShowing();
        if(remoteHelpToolbar){
            remoteHelpToolbar->setBounds(ribbon.getLocalBounds().withTrimmedLeft(10).withTrimmedRight(10));
            remoteHelpToolbar->setVisible(showRemote);
        }
        if(remoteHelpBody){
            remoteHelpBody->setBounds(area.withTrimmedTop(NativeMixerBank::workflowRibbonHeight));
            remoteHelpBody->setVisible(showRemote);
            if(showRemote)remoteHelpBody->toFront(false);
        }
#endif
        if(!audioIoWindow&&audioPanel.isVisible())audioPanel.toFront(false);
        if(project.isVisible())project.toFront(false);
        if(showLibrary.isVisible())showLibrary.toFront(false);
        if(groupConfirm.isVisible())groupConfirm.toFront(false);
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff171e22));
        if(!initialized)return;
        auto title=getLocalBounds().removeFromTop(headerHeight);
        if(nativeSelected){
            g.setColour(juce::Colour(0xff101519));g.fillRect(title);
        }else armix::ribbon_glass::drawBand(g,title,true);
        if(nativeSelected){
            const auto tabs=workflowTabs();
            for(auto it=tabs.rbegin();it!=tabs.rend();++it)if((*it)->isVisible())(*it)->paintFace(g);
            NativeWorkflowTab::paintWebFace(g,file.getBounds().withWidth(151).toFloat(),juce::Colour(0xff654b38),
                juce::Colour(0xff473428),juce::Colour(0xff2e241e),juce::Colour(0xff88705c));
            // Centered tab faces touch this seam; keep the approved rail above their antialias fringe.
            g.setColour(juce::Colour(0xff2fa9c8));
            g.drawHorizontalLine(title.getBottom()-1,0,float(getWidth()));
        }
        if(nativeSelected&&!mixerFooterBounds.isEmpty())
            native.routingBank().drawStatusFooter(g,mixerFooterBounds,buildVersion());
        if(!nativeSelected&&statusBounds.getWidth()>=125){
            g.setFont(juce::FontOptions(10.f,juce::Font::bold));
            g.setColour(juce::Colour((outputState=="AUDIO DRIVER NOT RESPONDING")?0xffd6b77b:0xff95d8ab));
            g.drawText(outputState,statusBounds,juce::Justification::centredRight,true);
        }
    }
private:
    // The CMake-stamped executable is the sole authority; no online lookup,
    // filenames, saved sessions or latest landing-page version.
    static const juce::String& buildVersion(){
#if defined(JUCE_APPLICATION_VERSION_STRING)
        static const juce::String value=juce::String("v")+JUCE_APPLICATION_VERSION_STRING;
#else
        static const juce::String value; // isolated raster fixtures have no product identity
#endif
        return value;
    }
    static juce::String buildSource(){
#if defined(ARMIX_BUILD_SOURCE_SHA)
        return juce::String(ARMIX_BUILD_SOURCE_SHA);
#else
        return {};
#endif
    }
    static juce::String buildInformation(){
        auto info=juce::String("ArSonMix ")+buildVersion();
        if(buildSource().isNotEmpty())info+="\nBuild source: "+buildSource();
        return info;
    }
    void openAbout(){
        if(!aboutWindow){
            aboutWindow=std::make_unique<NativeAuxiliaryWindow<NativeAboutPanel>>(
                *this,"About ArSonMix",NativeAboutPanel::windowWidth,NativeAboutPanel::windowHeight,
                native.artwork(),buildVersion(),buildSource(),buildInformation());
            aboutWindow->setResizable(false,false);
            aboutWindow->panel.onClose=[this]{if(aboutWindow)aboutWindow->hide();};
        }
        if(!aboutWindow->present())notice("About unavailable. Copy build information from the menu.",true);
    }
    int mixerPreferredZoom=100;
    juce::Rectangle<int> browserMixerBody,mixerFooterBounds;
    bool compactWorkflows=false;
    static constexpr int headerHeight=34;
    static juce::Rectangle<int> centredChrome(juce::Rectangle<int> lane,int height){
        return lane.withSizeKeepingCentre(lane.getWidth(),height);
    }
    class WorkflowRibbon final:public juce::Component{
    public:
        juce::Rectangle<int> statusBounds;
        juce::String status;bool warning=false,mixer=false;
        std::function<void(juce::Graphics&,juce::Rectangle<int>)> drawMixerBadge;
        void paint(juce::Graphics& g)override{
            armix::ribbon_glass::drawDesktopRibbon(g,getLocalBounds());
            if(mixer){if(drawMixerBadge)drawMixerBadge(g,getLocalBounds());return;}
            g.setFont(juce::FontOptions(11.f));
            g.setColour(juce::Colour(warning?0xffefb692:0xffafc3cc));
            g.drawFittedText(status,statusBounds,juce::Justification::centredLeft,1,.8f);
        }
    };
    void showMixerWorkflow(Workflow i){
        // The ribbon remains visible over Record/DLMS. Switch its body
        // back before showing mixer controls, without closing floating Record.
        if(nativeActive()&&onBodyWorkspace)onBodyWorkspace(BodyWorkspace::mixer);
        selectWorkflow(i);
    }
    void selectWorkflow(Workflow i){
#if defined(ARMIX_ARSONLINK_LAN_DEV)
        const bool wasRemote=currentWorkflow==Workflow::remote;
#endif
        currentWorkflow=i;
#if defined(ARMIX_ARSONLINK_LAN_DEV)
        const bool isRemote=remoteWorkspaceShowing();
        if(wasRemote!=isRemote){
            if(isRemote){if(onRemoteWorkspaceOpen)onRemoteWorkspaceOpen();}
            else if(onRemoteWorkspaceClose)onRemoteWorkspaceClose();
            if(onRemoteWorkspaceVisibility)onRemoteWorkspaceVisibility(isRemote);
        }
#endif
        const auto tabs=workflowTabs();
        for(std::size_t n=0;n<tabs.size();++n)tabs[n]->setToggleState(tabs[n]->workflow()==i,juce::dontSendNotification);
        const bool show=nativeSelected;
        browserViewport.setVisible(show&&i==Workflow::browser);
        if(i==Workflow::browser)refreshBrowserRibbon();
        else browserViewport.setViewPosition(0,0);
        workflowFxPower.setVisible(show&&i==Workflow::fx);plugins.setVisible(show&&i==Workflow::fx);fxPerformance.setVisible(show&&i==Workflow::fx);
        routingViewport.setVisible(show&&i==Workflow::routing);
        for(auto* b:dlmsButtons())b->setVisible(show&&i==Workflow::dlms);
        if(i!=Workflow::routing)routingViewport.setViewPosition(0,0);
        showSave.setVisible(show&&i==Workflow::scenes);showBrowse.setVisible(show&&i==Workflow::scenes);
        for(auto* key:playerTransportButtons())key->setVisible(show&&i==Workflow::player);
        playerOpen.setVisible(show&&i==Workflow::player);playerQueue.setVisible(show&&i==Workflow::player);
        if(i!=Workflow::scenes)showLibrary.hide();
        ioViewport.setVisible(show&&i==Workflow::audioIo);
        if(i!=Workflow::audioIo)ioViewport.setViewPosition(0,0);
        ribbon.mixer=i==Workflow::mixer;
        native.setMixerRibbonVisible(show&&i==Workflow::mixer);
        ribbon.setVisible(show);
        if(i!=Workflow::routing){groupConfirm.dismiss();native.closeRouting();}
        // An owned Audio I/O view stays open when the operator changes tabs.
        if(i!=Workflow::audioIo&&!audioIoWindow)audioPanel.hide();
        refreshStatus();resized();repaint();
    }
    void refreshStatus(){
        ribbon.status=noticeError&&noticeText.isNotEmpty()?noticeText:
            outputState;
        ribbon.warning=noticeError||outputHeld||outputState=="AUDIO DRIVER NOT RESPONDING";
        const auto status=!noticeError||noticeText.isEmpty()?outputState:outputState+" | "+noticeText;
        file.setTooltip(status);native.setHostStatus(status);
        ribbon.repaint();repaint(0,0,getWidth(),headerHeight);
    }
    void switchRenderer(){
        if(!legacy||audioPanel.busy())return;
        showNative(!nativeSelected);if(onModeChanged)onModeChanged(nativeSelected);
    }
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    std::array<NativeWorkflowTab*,10> workflowTabs(){return {&mixerTab,&browserTab,&ioTab,&fxTab,&routingTab,&scenesTab,&playerTab,&recordTab,&dlmsTab,&remoteTab};}
#else
    std::array<NativeWorkflowTab*,9> workflowTabs(){return {&mixerTab,&browserTab,&ioTab,&fxTab,&routingTab,&scenesTab,&playerTab,&recordTab,&dlmsTab};}
#endif
    std::array<prism::OpticalKey*,4> playerTransportButtons(){return {&playerPrevious,&playerToggle,&playerStop,&playerNext};}
    std::array<juce::TextButton*,11> ribbonButtons(){return {&workflowFxPower,&plugins,&fxPerformance,&showSave,&showBrowse,&playerOpen,&playerQueue,&dlmsCrossover,&dlmsInputPeq,&dlmsAfs,&dlmsRouting};}
    std::array<juce::TextButton*,4> dlmsButtons(){return {&dlmsCrossover,&dlmsInputPeq,&dlmsAfs,&dlmsRouting};}
    std::array<juce::TextButton*,10> routingButtons(){return {&routes,&routing,&sof,&routeTrack,&routeAux,&routeFx,&routeGroup,&groupSelected,&routeSoundPad,&logical};}
    void createRouteStrip(MixerStripKind kind){if(nativeSelected)native.createWorkflowStrip(kind);}
    void layoutRoutingRibbon(){
        routingViewport.setBounds(ribbon.getLocalBounds());
        constexpr std::array<int,10> widths{70,65,58,83,48,76,82,136,67,81};
        const bool narrow=getWidth()<=1000;
        int x=13;
        const auto buttons=routingButtons();
        for(std::size_t i=0;i<buttons.size();++i){
            const auto w=widths[i]+(narrow?0:6);
            buttons[i]->setBounds(x,mixerRibbonControlY,w,mixerRibbonControlHeight);
            x+=w+(narrow?5:8);
        }
        routingCommands.setSize(std::max(x,routingViewport.getWidth()),36);
    }
    std::array<armix::ui::MixerCaptionButton*,3> captionButtons(){return {&minimise,&maximise,&close};}
    NativePanelLook panelLook;
    juce::Component* const legacy;
    NativeMixerSurface native;
    std::unique_ptr<NativeSoundPadStrip> soundPad;
    NativeSmartIoToast smartIoToast;
    juce::Rectangle<int> assistantSafeArea;
    bool assistantHostShowing()const noexcept{return initialized&&nativeSelected&&isShowing();}
    bool syncOwnedAssistant() {
        auto* top=getTopLevelComponent();
        return nativeSelected&&isShowing()&&top&&top!=this&&
            smartIoToast.tryOwnedDesktop(*top,localAreaToGlobal(assistantSafeArea));
    }
    juce::String smartIoRequest,lastAsioSuggestion,smartIoRecoveryRequest;
    juce::String recoveryStandbyRequest,recoveryStandbySelection,recoveryStandbyStatus;
    juce::var recoveryStandbyInventory;
    std::uint64_t smartIoRecoveryEpisode=0;
    juce::var smartIoRecoveryInventory;
    bool smartIoStartup=false,smartIoSwitch=false,smartIoSwitchAwaitingConsent=false;
    bool assistantPickerOnReceipt=false;
    juce::String lastRecoveryRescanTopology_;
    struct MicGainCandidate{
        std::uint64_t scope,epoch,workspace,revision,id;
        double gain;
        bool operator==(const MicGainCandidate&)const=default;
    };
    armix::device::AssistantContextCadence assistantCadence;
    std::optional<MicGainCandidate> assistantMicKey,assistantMicOffer;
    std::uint64_t assistantLiveScope=0,assistantLastMicCallback=0,assistantLastMicReceipt=0,assistantMicOfferUntil=0;
    bool assistantMicOffered=false;
    std::optional<MicGainCandidate> assistantMicGainCandidate(){
        auto& bank=native.routingBank();
        if(!assistantLiveScope||!nativeActive()||audioPanel.isVisible()||!bank.routingReady())return {};
        const auto& p=bank.routingProjection();
        const auto& snapshot=bank.routingSnapshot();
        const auto* c=assistantVocalTarget(p,snapshot);
        if(!c||(!c->name.equalsIgnoreCase("MIC")&&!c->icon.equalsIgnoreCase("mic"))||
           c->stereo||std::abs(c->db)>.05f||std::abs(c->pan)>.01f||
           !c->inputGain||*c->inputGain>22.||c->clip||
           !p.allows(*c,"SET_INPUT_GAIN"))return {};
        // Strip telemetry is post-fader/FX. Use it as a conservative
        // input proxy only for the unprocessed unity, centred mono mic.
        const auto* main=p.find(p.main);
        if(!main||!main->known||main->mute||
           std::any_of(p.channels.begin(),p.channels.end(),[](const auto& row){return row.solo;})||
           std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& edge){return edge.to==c->id&&edge.enabled&&edge.sendEnabled&&edge.gain>0.;}))return {};
        const auto telemetry=snapshot.getProperty("telemetry",{});
        if(telemetry.getProperty("channelMeterGraphRevision",{})!=juce::var(decimalText(p.revision)))return {};
        return MicGainCandidate{assistantLiveScope,p.epoch,p.workspace,p.revision,c->id,*c->inputGain};
    }
    float assistantMicPeak(){
        const auto* c=assistantMicKey?native.routingBank().routingProjection().find(assistantMicKey->id):nullptr;
        return c?std::max(c->peakL,c->peakR):-60.f;
    }
    void chooseAssistantMicGain(bool accepted){
        const auto offer=assistantMicOffer;
        assistantMicOffer.reset();smartIoToast.setQuietMicOffer(false);
        const auto now=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
        if(!accepted||!offer||now>=assistantMicOfferUntil||assistantLastMicReceipt+2000<now||
           assistantMicPeak()>-22.f||offer!=assistantMicGainCandidate())return;
        // Route the opt-in change through the same native request/ACK
        // path as the physical GAIN knob. Do not announce an unverified result.
        if(native.routingBank().submitAssistantMicGain(offer->id,offer->gain))
            highlightAssistant(offer->id,false);
    }
    void refreshAssistantInputOffer(){
        if(guidedVocal_){
            smartIoToast.setInputOffer();smartIoToast.setVocalOffer(false);
            return;
        }
        auto proposal=currentAssistantInput();
        if(proposal==deferredAssistantInput)proposal.reset();
        offeredAssistantInput=std::move(proposal);
        const bool connect=offeredAssistantInput.has_value();
        smartIoToast.setInputOffer(connect?offeredAssistantInput->displayLabel():juce::String{});
        auto& bank=native.routingBank();
        const auto now=juce::Time::getMillisecondCounter();
        if(guideIntroShown_&&now-guideIntroStart_>=25000u)guideIntroDeferred_=true;
        const bool available=!guideIntroDeferred_&&!connect&&!assistantMicSetup&&nativeActive()&&!audioPanel.isVisible()&&bank.routingReady()&&
            assistantVocalTarget(bank.routingProjection(),bank.routingSnapshot(),true)!=nullptr;
        if(available&&!guideIntroShown_&&assistantContextReady()){
            guideIntroShown_=true;guideIntroStart_=now;assistantPacing_.spoke(assistantNow());
        }
        smartIoToast.setVocalOffer(available&&guideIntroShown_);
    }
    std::uint64_t assistantInputTarget(){
        auto& bank=native.routingBank();
        return nativeActive()&&!audioPanel.isVisible()&&bank.routingReady()?
            assistantInputSuggestion(bank.routingProjection(),bank.routingSnapshot()):0;
    }
    struct AssistantInputOffer {
        std::uint64_t id,epoch,workspace;
        int pin;
        juce::String label,capture;
        int rightPin=-1; // only for explicit goals on an existing stereo route
        juce::String displayLabel()const{
            return capture.isEmpty()||label.containsIgnoreCase(capture)?label:capture+" / "+label;
        }
        bool operator==(const AssistantInputOffer&)const=default;
    };
    std::optional<AssistantInputOffer> offeredAssistantInput,deferredAssistantInput;
    std::function<void()> asioReturnAccept,asioRecoveryPanelAccept;
    juce::String asioReturnRequest,asioReturnName,asioReturnApplying;
    std::optional<AssistantInputOffer> assistantMicSetup;
    std::optional<AssistantGoal> assistantMicGoal_,assistantGoalWaiting_;
    juce::uint32 assistantMicStart=0,assistantGoalStarted_=0;
    bool assistantGoalAutoAttempted_=false,assistantMainReady_=false,assistantSecondaryReady_=false,assistantDriverStalled_=false;
    bool assistantGoalWaiting(){
        if(assistantGoalWaiting_&&juce::Time::getMillisecondCounter()-assistantGoalStarted_>30000u)
            assistantGoalWaiting_.reset();
        return assistantGoalWaiting_.has_value();
    }
    bool assistantGoalChosen_=false,starterGoalPresented_=false;
    std::pair<std::uint64_t,std::uint64_t> starterMicAttempt_{};
    bool starterMixerNeedsGoal(){
        auto& bank=native.routingBank();
        const auto& p=bank.routingProjection();
        const auto& state=bank.routingSnapshot();
        if(!p.liveRosterVerified)return !assistantMainReady_;
        const auto* strip=assistantKaraokeStrip(p,1);
        if(!strip||!strip->effects.empty()||!strip->inputGain||
           (strip->name!="CH 1"&&strip->name!="CH 01")||std::abs(strip->inputGain.value())>.01||
           std::abs(strip->pan)>.01f||std::abs(strip->db+12.0412f)>.06f)return false;
        return assistantUnpatchedVocalTarget(p,state)==strip||assistantVocalTarget(p,state,true)==strip;
    }
    void showAssistantGoalMenu(bool micReady=false){
        if(!assistantHostShowing()||audioPanel.isVisible()||guidedVocal_||assistantMicSetup||
           smartIoStartup||smartIoRecoveryEpisode||smartIoSwitch||smartIoSwitchAwaitingConsent||
           asioReturnAccept||!smartIoRequest.isEmpty())return;
        using Choice=NativeSmartIoToast::Choice;
        const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
        if(smartIoToast.showGoalChoices({
            Choice{int(AssistantGoal::karaoke),smartIoToast.local("Karaoke","Karaoke"),false,{}},
            Choice{int(AssistantGoal::music),smartIoToast.local("Listen to music","Setel musik"),false,{}},
            Choice{int(AssistantGoal::host),smartIoToast.local("Radio / hosting","Siaran radio"),false,{}}
        },[safe](int id){
            if(safe&&id>=int(AssistantGoal::karaoke)&&id<=int(AssistantGoal::host))
                safe->startAssistantGoal(static_cast<AssistantGoal>(id));
        },micReady)){
            starterGoalPresented_=true;
            assistantPacing_.spoke(assistantNow());
        }
    }
    void startAssistantGoal(AssistantGoal goal){
        if(!assistantHostShowing()||audioPanel.isVisible()||smartIoToast.hasPriorityDevicePrompt()||
           smartIoStartup||smartIoRecoveryEpisode||smartIoRequest.isNotEmpty())return;
        assistantGoalWaiting_.reset();
        assistantGoalChosen_=true;
        if(outputHeld){
            showSmartIoToast(NativeSmartIoToast::Stage::speech,"Audio Asistant",smartIoToast.local(
                "Sound is paused. Use Resume Audio when you're ready.","Suara lagi dijeda. Klik Lanjutkan audio kalau sudah siap."));
            return;
        }
        if(assistantDriverStalled_){
            showSmartIoToast(NativeSmartIoToast::Stage::speech,"Audio Asistant",smartIoToast.local(
                "The audio device has stopped responding. I won't restart your mix.","Perangkat audio belum merespons. Setelan mixer kamu tetap saya jaga."));
            return;
        }
        if(!assistantMainReady_&&!assistantSecondaryReady_){
            assistantGoalWaiting_=goal;assistantGoalStarted_=juce::Time::getMillisecondCounter();
            assistantGoalAutoAttempted_=false;
            offerStartupAudioSetup(); // existing inventory, identity checks and Apply path
            return;
        }
        finishAssistantGoal(goal);
    }
    // Explicit Karaoke selection starts one bounded setup, not another wizard.
    // Each operation uses the same intent/ACK as the mixer controls; wait
    // for their snapshot before moving to the next stage.
    struct KaraokeStarter {
        std::uint64_t epoch,workspace;
        juce::uint32 started;
        unsigned step=0;
    };
    std::optional<KaraokeStarter> karaokeStarter_;
    bool karaokeStarterPosted_=false;
    void scheduleKaraokeStarter(){
        if(!karaokeStarter_||karaokeStarterPosted_)return;
        karaokeStarterPosted_=true;
        const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
        juce::MessageManager::callAsync([safe]{
            if(!safe)return;
            safe->karaokeStarterPosted_=false;
            safe->serviceKaraokeStarter();
        });
    }
    void serviceKaraokeStarter(){
        if(!karaokeStarter_)return;
        auto& bank=native.routingBank();
        const auto& p=bank.routingProjection();
        const auto& state=bank.routingSnapshot();
        auto& job=*karaokeStarter_;
        if(!nativeActive()||audioPanel.isVisible()||outputHeld||
           job.epoch!=p.epoch||job.workspace!=p.workspace||
           juce::Time::getMillisecondCounter()-job.started>=15000u){
            karaokeStarter_.reset();return;
        }
        // Establish local media routes before binding pitch/ducker keys.
        if((guidedVocal_&&!guidedVocal_->token.isEmpty())||assistantMicSetup||
           !bank.routingReady()||!vocalSetupCanSpeak())return;
        const PhysicalChoice browser{"Browser Audio","BROWSER",-1,-1};
        const PhysicalChoice pads{"SoundPad","PLAYER",-1,-1,"2"};
        // Advance before dispatch: accepting an intent can reenter snapshot
        // delivery. There is never more than one mutation per iteration.
        while(job.step<5){
            switch(job.step++){
                case 0:
                    if(const auto* target=assistantKaraokeMediaTarget(p,state,2,browser);
                       target&&bank.submitAssistantMediaPatch(target->id,browser))return;
                    break;
                case 1:
                    if(const auto* target=assistantKaraokeMediaTarget(p,state,3,pads);
                       target&&bank.submitAssistantMediaPatch(target->id,pads))return;
                    break;
                case 2:
                case 3:{
                    const auto* row=assistantKaraokeStrip(p,2);
                    if(!row||!row->inputGain||!row->effects.empty()||row->name!="CH 2"||
                       std::abs(row->pan)>.01f||std::abs(row->db+12.0412f)>.06f||
                       !physicalChoiceMatches(state,row->id,false,browser))break;
                    if(job.step==3&&std::abs(*row->inputGain)<.01&&
                       bank.submitAssistantKaraokeLevel(row->id,"SET_INPUT_GAIN",-10.))return;
                    if(job.step==4&&std::abs(*row->inputGain+10.)<.01&&
                       bank.submitAssistantKaraokeLevel(row->id,"SET_FADER",0.))return;
                    break;
                }
                case 4:{
                    const auto* mic=assistantVocalTarget(p,state,true);
                    if(!mic||!mic->inputGain||std::abs(*mic->inputGain)>.01||
                       std::abs(mic->pan)>.01f||std::abs(mic->db+12.0412f)>.06f)break;
                    // Only lift the untouched fader on the confirmed mono mic.
                    for(const auto& [pin,label]:verifiedPhysicalPins(state,false))
                        if(armix::device::isPhysicalAsioMicOne(label)&&
                           assistantMicRouteMatches(state,mic->id,pin)&&
                           bank.submitAssistantKaraokeLevel(mic->id,"SET_FADER",0.))return;
                    break;
                }
            }
        }
        karaokeStarter_.reset();
        const auto* browserRow=assistantKaraokeStrip(p,2);
        const auto* padsRow=assistantKaraokeStrip(p,3);
        if(browserRow&&padsRow&&physicalChoiceMatches(state,browserRow->id,false,browser)&&
           physicalChoiceMatches(state,padsRow->id,false,pads)&&
           browserRow->inputGain&&std::abs(*browserRow->inputGain+10.)<.01&&
           std::abs(browserRow->db)<.06)
            showSmartIoToast(NativeSmartIoToast::Stage::speech,"Karaoke",smartIoToast.local(
                "Browser is on CH 2 and SoundPad is on CH 3.",
                "Musik Browser sudah di CH 02, SoundPad di CH 03."));
    }
    void finishAssistantGoal(AssistantGoal goal){
        if(!assistantHostShowing()||audioPanel.isVisible())return;
        if(goal==AssistantGoal::music){
            if(browserVisible&&onBrowser){
                showMixerWorkflow(Workflow::browser);
                if(!browserVisible())onBrowser(0);
            }
            showSmartIoToast(NativeSmartIoToast::Stage::speech,"Audio Asistant",smartIoToast.local(
                "Pick a song. I won't switch on your mic.","Pilih lagu yang mau kamu dengar. Saya nggak menyalakan mic."));
            return;
        }
        if(!nativeActive())showMixerWorkflow(Workflow::mixer);
        if(goal==AssistantGoal::karaoke){
            const auto& p=native.routingBank().routingProjection();
            karaokeStarter_=KaraokeStarter{p.epoch,p.workspace,juce::Time::getMillisecondCounter()};
            scheduleKaraokeStarter();
        }
        if(beginGuidedVocalFromCurrentInput(goal))return;
        const auto& bank=native.routingBank();
        const auto& p=bank.routingProjection();
        if(const auto* strip=assistantUnpatchedVocalTarget(p,bank.routingSnapshot());
           strip&&bank.routingReady()){
            beginGuidedVocal({strip->id,p.epoch,p.workspace,-1,{},{}},goal);
            if(guidedVocal_)return;
        }
        if(const auto input=currentAssistantInput();input&&applyAssistantInput(input,goal))return;
        showSmartIoToast(NativeSmartIoToast::Stage::speech,"Audio Asistant",smartIoToast.local(
            "I left your inputs as they are. I couldn't verify a vocal route on CH 01.",
            "Input saya biarkan seperti semula. Jalur vokal di CH 01 belum bisa saya pastikan."));
    }
    enum class GuidePhase { naming, signal, chooseEffect, installing, chooseNoisePreset, settingNoise };
    struct GuidedVocalSession {
        AssistantInputOffer scope;
        GuidePhase phase=GuidePhase::naming;
        GuidedVocalFx step=GuidedVocalFx::noise;
        GuidedMicSignal meter;
        juce::String token,antiInstance;
        juce::uint32 started=0;
        unsigned unavailable=0;
        std::optional<AssistantGoal> goal;
    };
    std::optional<GuidedVocalSession> guidedVocal_;
    bool guideIntroDeferred_=false,guideIntroShown_=false;
    bool assistantMicRackReady_=false;
    juce::uint32 guideIntroStart_=0;
    const ChannelView* liveGuidedVocalTarget(){
        if(!guidedVocal_||!nativeActive()||audioPanel.isVisible())return nullptr;
        const auto& bank=native.routingBank();
        const auto& p=bank.routingProjection();
        const auto& snap=bank.routingSnapshot();
        const auto& key=guidedVocal_->scope;
        if(!bank.routingReady()||p.epoch!=key.epoch||p.workspace!=key.workspace)return nullptr;
        const bool unpatched=key.pin==-1&&guidedVocal_->goal.has_value();
        const bool sameRoute=key.rightPin>=0
            ?assistantRoutedVocalPins(snap,key.id)==std::pair{key.pin,key.rightPin}
            :assistantMicRouteMatches(snap,key.id,key.pin);
        const auto* c=unpatched?assistantUnpatchedVocalTarget(p,snap):
            sameRoute?assistantVocalTarget(p,snap,true):nullptr;
        if(!c||c->id!=key.id||
           std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.to==c->id&&e.enabled&&e.gain>0.;}))return nullptr;
        return c;
    }
    static const char* guidedEffectName(GuidedVocalFx fx)noexcept {
        switch(fx){
            case GuidedVocalFx::noise:return "Anti Noiz";
            case GuidedVocalFx::compressor:return "Compressor";
            case GuidedVocalFx::eq:return "Parametric EQ";
            case GuidedVocalFx::pitch:return "AntiVals";
            case GuidedVocalFx::reverb:return "Alosis";
            case GuidedVocalFx::delay:return "Vocal Delay";
            case GuidedVocalFx::reverbSis:return "Reverb-Sis";
            case GuidedVocalFx::deEzzer:case GuidedVocalFx::mainDeEzzer:return "de-Ezzer";
            case GuidedVocalFx::browserDucker:return "Auto Ducker";
            case GuidedVocalFx::browser8D:return "8D-SonKu";
            case GuidedVocalFx::mainDynamicEq:return "Dynamic EQ";
            case GuidedVocalFx::enhancer:return "Enhancer V2";
            case GuidedVocalFx::limiter:return "Limiter";
            case GuidedVocalFx::done:return "";
        }
        return "";
    }
    juce::String guidedEffectQuestion(GuidedVocalFx fx) const{
        switch(fx){
            case GuidedVocalFx::noise:return smartIoToast.local("Add Anti Noiz to tame background noise?","Mau pasang Anti Noiz untuk mengurangi suara latar?");
            case GuidedVocalFx::compressor:return smartIoToast.local("Add a compressor to even out your voice?","Mau pasang kompresor supaya volume vokal lebih rata?");
            case GuidedVocalFx::eq:return smartIoToast.local("Add EQ to shape your vocal tone?","Mau saya rapikan warna suaranya supaya vokal lebih jelas?");
            case GuidedVocalFx::reverb:return smartIoToast.local("Try Alosis with its default preset?","Mau saya beri sedikit suasana ruang supaya vokal nggak terdengar kering?");
            case GuidedVocalFx::delay:return smartIoToast.local("Add Vocal Delay for an echo at the ends of phrases?","Mau saya tambahkan gema tipis di akhir frasa?");
            case GuidedVocalFx::deEzzer:return smartIoToast.local("Add de-Ezzer to soften sharp S sounds?","Mau saya lembutkan suara S yang tajam?");
            case GuidedVocalFx::pitch:case GuidedVocalFx::reverbSis:case GuidedVocalFx::browserDucker:
            case GuidedVocalFx::browser8D:case GuidedVocalFx::mainDynamicEq:case GuidedVocalFx::mainDeEzzer:
            case GuidedVocalFx::enhancer:return {};
            case GuidedVocalFx::limiter:return smartIoToast.local("Add a limiter to tame sudden peaks?","Mau saya pasang Limiter untuk menahan puncak suara?");
            case GuidedVocalFx::done:return {};
        }
        return {};
    }
    // Receipt narration is presentation only, never an audio/operation gate.
    void guidedEffectAppliedSpeech(GuidedVocalFx fx){
        const char* en="";const char* id="";
        switch(fx){
            case GuidedVocalFx::noise:en="I've set Anti Noiz to reduce background noise.";id="Anti Noiz sudah saya setel untuk mengurangi suara bising.";break;
            case GuidedVocalFx::compressor:en="Compressor is set for a fuller, steadier voice.";id="Kompresor sudah saya setel agar suara mic lebih tebal dan stabil.";break;
            case GuidedVocalFx::pitch:en="AntiVals is ready to help keep your pitch natural.";id="AntiVals siap membantu menjaga nada tetap natural.";break;
            case GuidedVocalFx::reverb:en="I've added a rich vocal space with Alosis.";id="Reverb Alosis sudah saya setel supaya vokal terasa lebih hidup.";break;
            case GuidedVocalFx::delay:en="Vocal Delay is ready for musical echoes.";id="Vocal Delay sudah saya setel agar nyanyian lebih memukau.";break;
            case GuidedVocalFx::reverbSis:en="I've set the second reverb to soften vocal space.";id="Reverb-Sis sudah saya setel untuk melengkapi ruang vokal.";break;
            case GuidedVocalFx::deEzzer:en="I've set de-Ezzer to soften sharp S sounds.";id="de-Ezzer sudah saya setel untuk melembutkan suara S yang tajam.";break;
            case GuidedVocalFx::browserDucker:en="The music can now duck gently when you sing.";id="Auto Ducker siap menurunkan musik dengan lembut saat mic berbunyi.";break;
            case GuidedVocalFx::browser8D:en="8D-SonKu is ready on your music channel.";id="8D-SonKu sudah saya setel agar musik terasa lebih luas.";break;
            case GuidedVocalFx::mainDynamicEq:en="Dynamic EQ is ready to keep the mix balanced.";id="Dynamic EQ sudah saya setel agar warna suara lebih seimbang.";break;
            case GuidedVocalFx::mainDeEzzer:en="I've softened sharp sound on the MAIN mix.";id="de-Ezzer MAIN sudah saya setel agar suara tidak terlalu tajam.";break;
            case GuidedVocalFx::enhancer:en="Enhancer V2 is set for a rich, premium sound.";id="Enhancer V2 sudah saya setel agar suara terasa mewah dan premium.";break;
            case GuidedVocalFx::limiter:en="Limiter is set to catch sudden peaks.";id="Limiter sudah saya setel untuk menahan puncak suara berlebih.";break;
            default:return;
        }
        const auto* endpoint=guidedFxTarget(fx)==GuidedFxTarget::main?"MAIN":
                             guidedFxTarget(fx)==GuidedFxTarget::browser?"Musik":"MIC / CH 01";
        showSmartIoToast(NativeSmartIoToast::Stage::setupReceipt,endpoint,smartIoToast.local(en,id));
    }
    static bool assistantGoalUsesEffect(AssistantGoal goal,const AssistantInputOffer& scope,GuidedVocalFx fx)noexcept{
        const auto source=scope.pin<0?GuidedVocalSource::unpatched:
            scope.rightPin>=0?GuidedVocalSource::stereo:GuidedVocalSource::mono;
        return guidedGoalVocalEffect(goal==AssistantGoal::karaoke,source,fx);
    }
    void advanceGuidedVocal(){
        if(!guidedVocal_)return;
        guidedVocal_->step=static_cast<GuidedVocalFx>(static_cast<unsigned>(guidedVocal_->step)+1);
        guidedVocal_->phase=GuidePhase::chooseEffect;
        guidedVocal_->started=juce::Time::getMillisecondCounter();
    }
    void stopGuidedVocal(const char* en,const char* id){
        const bool stereo=guidedVocal_&&guidedVocal_->scope.rightPin>=0;
        const bool goal=guidedVocal_&&guidedVocal_->goal.has_value();
        guidedVocal_.reset();
        smartIoToast.setGuidedVocalQuestion({});
        if(en&&id&&vocalSetupCanSpeak())
            showSmartIoToast(goal?NativeSmartIoToast::Stage::setupReceipt:NativeSmartIoToast::Stage::speech,
                              goal?"Mixer":stereo?"CH 01":"MIC / CH 01",smartIoToast.local(en,id));
    }
    bool beginGuidedVocalFromCurrentInput(std::optional<AssistantGoal> goal={}){
        const auto& bank=native.routingBank();
        const auto& p=bank.routingProjection();
        const auto& snap=bank.routingSnapshot();
        const auto* row=assistantVocalTarget(p,snap,true);
        if(!row||!bank.routingReady()||audioPanel.isVisible())return false;
        if(goal)
            if(const auto pins=assistantRoutedVocalPins(snap,row->id);pins&&pins->second>=0){
                beginGuidedVocal({row->id,p.epoch,p.workspace,pins->first,{},{},pins->second},goal);
                return guidedVocal_.has_value();
            }
        for(const auto& [pin,name]:verifiedPhysicalPins(snap,false))
            if(assistantMicRouteMatches(snap,row->id,pin)){
                beginGuidedVocal({row->id,p.epoch,p.workspace,pin,name,{}},goal);
                return guidedVocal_.has_value();
            }
        if(!goal)showSmartIoToast(NativeSmartIoToast::Stage::speech,"CH 01",smartIoToast.local(
            "This guide needs one mic input on channel 01.","Panduan ini perlu satu input mic di channel 01."));
        return false;
    }
    void beginGuidedVocal(const AssistantInputOffer& scope,std::optional<AssistantGoal> goal={}){
        if(guidedVocal_||!dispatchFile||!vocalSetupCanSpeak())return;
        guideIntroDeferred_=true;
        guidedVocal_.emplace();
        guidedVocal_->scope=scope;
        guidedVocal_->goal=goal;
        if(goal&&scope.rightPin>=0)
            guidedVocal_->step=GuidedVocalFx::compressor;
        smartIoToast.setVocalOffer(false);
        smartIoToast.setQuietMicOffer(false);
        smartIoToast.setStarterSoundPadOffer(false);
        guidedVocal_->started=juce::Time::getMillisecondCounter();
        if(goal&&scope.rightPin>=0){
            // Keep the existing stereo route and identity; it may be a mic or line.
            guidedVocal_->phase=GuidePhase::chooseEffect;
            showSmartIoToast(NativeSmartIoToast::Stage::vocalPreparing,"CH 01",smartIoToast.local(
                "CH 01 already has a stereo input. I'll keep it and check its effects.",
                "CH 01 sudah pakai input stereo. Saya pertahankan jalurnya dan cek efeknya."));
            return;
        }
        if(!goal||!canSubmitVocalSetup||canSubmitVocalSetup())
            submitGuidedVocal("name",GuidePhase::naming);
    }
    void submitGuidedVocal(const char* operation,GuidePhase pending){
        const auto* row=liveGuidedVocalTarget();
        if(!row||!dispatchFile){stopGuidedVocal(nullptr,nullptr);return;}
        auto& guide=*guidedVocal_;
        const auto& p=native.routingBank().routingProjection();
        const auto& snap=native.routingBank().routingSnapshot();
        const auto* target=guide.goal&&pending==GuidePhase::installing?
            assistantRecipeTarget(p,snap,*row,guide.step):row;
        if(!target)return;
        const auto token="voice-guide-"+juce::Uuid().toDashedString();
        guide.token=token;guide.phase=pending;guide.started=juce::Time::getMillisecondCounter();
        auto rq=std::make_unique<juce::DynamicObject>();
        rq->setProperty("action","nativeAuxGuidedVocal");rq->setProperty("operation",operation);
        rq->setProperty("requestId",token);rq->setProperty("step",static_cast<int>(guide.step));
        if(guide.goal)rq->setProperty("mode",*guide.goal==AssistantGoal::karaoke?"karaoke":"host");
        rq->setProperty("instanceId",guide.antiInstance);rq->setProperty("pin",guide.scope.pin);
        rq->setProperty("rightPin",guide.scope.rightPin);
        rq->setProperty("channelId",decimalText(row->id));rq->setProperty("targetChannelId",decimalText(target->id));
        rq->setProperty("deviceEpoch",decimalText(p.epoch));
        rq->setProperty("graphRevision",decimalText(p.revision));rq->setProperty("rosterRevision",decimalText(p.roster));
        rq->setProperty("workspaceGeneration",decimalText(p.workspace));
        const juce::var args(rq.release());
        const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
        juce::MessageManager::callAsync([safe,token,args]{
            if(safe&&safe->guidedVocal_&&safe->guidedVocal_->token==token&&safe->dispatchFile)
                safe->dispatchFile(args);
        });
    }
    void chooseGuidedVocal(bool yes){
        smartIoToast.setGuidedVocalQuestion({});
        if(!guidedVocal_||!vocalSetupCanSpeak())return;
        auto& guide=*guidedVocal_;
        if(guide.phase==GuidePhase::chooseNoisePreset){
            if(yes)submitGuidedVocal("noise-preset",GuidePhase::settingNoise);
            else advanceGuidedVocal();
        }else if(guide.phase==GuidePhase::chooseEffect&&guide.step!=GuidedVocalFx::done){
            if(yes){
                highlightAssistant(guide.scope.id,true);
                submitGuidedVocal("insert",GuidePhase::installing);
            }else advanceGuidedVocal();
        }
    }
    void serviceGuidedVocal(){
        if(!guidedVocal_)return;
        if(smartIoToast.isAssistantDismissed()){stopGuidedVocal(nullptr,nullptr);return;}
        const auto gap=juce::Time::getMillisecondCounter()-guidedVocal_->started;
        const auto phase=guidedVocal_->phase;
        const auto limit=phase==GuidePhase::signal?30000u:
            (phase==GuidePhase::chooseEffect||phase==GuidePhase::chooseNoisePreset)?60000u:8000u;
        const auto& p=native.routingBank().routingProjection();
        if(p.epoch!=guidedVocal_->scope.epoch||p.workspace!=guidedVocal_->scope.workspace||gap>=limit){
            if(phase==GuidePhase::signal)
                stopGuidedVocal("I haven't heard your mic. Check its mute switch and try again.",
                                "Suara mic belum masuk. Cek tombol mute di mic, lalu coba lagi, ya.");
            else if(guidedVocal_->goal&&p.epoch==guidedVocal_->scope.epoch&&p.workspace==guidedVocal_->scope.workspace)
                stopGuidedVocal("I couldn't finish the vocal setup. Existing effects are safe.",
                                "Efek vokalnya belum selesai saya siapkan. FX yang sudah ada tetap aman.");
            else stopGuidedVocal(nullptr,nullptr);
            return;
        }
        if(guidedVocal_->goal&&canSubmitVocalSetup&&!canSubmitVocalSetup())return;
        if(phase==GuidePhase::naming&&guidedVocal_->goal&&guidedVocal_->token.isEmpty()){
            submitGuidedVocal("name",GuidePhase::naming);
            return;
        }
        if(phase!=GuidePhase::chooseEffect&&phase!=GuidePhase::chooseNoisePreset)return;
        const auto* row=liveGuidedVocalTarget();
        if(!row)return;
        const auto goal=guidedVocal_->goal;
        if(!goal&&!smartIoToast.guidedVocalCanAsk())return;
        if(goal&&!vocalSetupCanSpeak())return;
        // Explicit goals use verified graph readback, never a bubble timer.
        if(phase==GuidePhase::chooseNoisePreset){
            smartIoToast.setGuidedVocalQuestion(smartIoToast.local("Want me to tune Anti Noiz for your mic?",
                                                                 "Mau saya setel pengurang bisingnya khusus untuk suara kamu?"));
            return;
        }
        // Wait for local media assignment, never for a bubble to expire.
        if(goal==AssistantGoal::karaoke&&karaokeStarter_)return;
        const auto& snap=native.routingBank().routingSnapshot();
        // Existing FX are retained in order. Missing/full targets don't
        // stop steps on other healthy channels.
        while(guidedVocal_->step!=GuidedVocalFx::done){
            const auto step=guidedVocal_->step;
            if(goal?!assistantGoalUsesEffect(*goal,guidedVocal_->scope,step):!guidedManualVocalEffect(step)){
                advanceGuidedVocal();continue;
            }
            const auto* target=goal?assistantRecipeTarget(p,snap,*row,step):row;
            if(!target){++guidedVocal_->unavailable;advanceGuidedVocal();continue;}
            const auto existing=std::find_if(target->effects.begin(),target->effects.end(),[&](const auto& effect){
                return isGuidedVocalEffect(step,effect.catalog.toStdString(),goal.has_value());
            });
            if(existing!=target->effects.end()){
                if(goal&&existing->bypassed.value_or(true))++guidedVocal_->unavailable;
                advanceGuidedVocal();continue;
            }
            if(goal&&target->effects.size()>=8){++guidedVocal_->unavailable;advanceGuidedVocal();continue;}
            break;
        }
        if(guidedVocal_->step==GuidedVocalFx::done){
            if(goal&&guidedVocal_->scope.pin==-1){
                const auto input=currentAssistantInput(true);
                if(input){
                    // Close the FX phase first. Dispatch outside snapshot
                    // delivery and revalidate the exact pin/epoch/workspace.
                    stopGuidedVocal(nullptr,nullptr);
                    const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
                    juce::MessageManager::callAsync([safe,input,goal]{
                        if(!safe||safe->guidedVocal_||safe->assistantMicSetup)return;
                        if(!safe->applyAssistantInput(input,goal,true)&&safe->vocalSetupCanSpeak())
                            safe->stopGuidedVocal("Vocal effects are ready. The mic route could not be confirmed.",
                                                  "Efek vokalnya siap. Sambungan mic belum bisa saya pastikan.");
                    });
                    return;
                }
                return stopGuidedVocal("I prepared the available effects. The mic is not connected yet.",
                                       "Efek yang tersedia sudah saya siapkan. Mic belum tersambung.");
            }
            if(goal&&guidedVocal_->scope.rightPin>=0)
                return stopGuidedVocal("I prepared the available effects and kept your stereo input.",
                                       "Efek yang tersedia sudah saya siapkan. Input stereo tetap seperti semula.");
            if(goal==AssistantGoal::host)
                return stopGuidedVocal("I checked the available vocal effects. Try your mic before going live.",
                                       "Efek vokal yang tersedia sudah saya siapkan. Coba mic sebelum siaran.");
            if(goal==AssistantGoal::karaoke){
                if(guidedVocal_->unavailable)
                    return stopGuidedVocal("The mix is prepared, but some effects could not be added. Existing settings are safe.",
                                           "Mixer sudah saya siapkan. Beberapa efek belum bisa dipasang; setelan lama tetap aman.");
                return stopGuidedVocal("Vocal, music and MAIN effects are set. Try singing a line.",
                                       "Efek vokal, musik, dan MAIN sudah saya siapkan. Coba nyanyi satu baris, ya.");
            }
            stopGuidedVocal("That's the vocal walkthrough. Try a line and listen to the difference.",
                            "Panduan vokalnya selesai. Coba nyanyi satu baris dan dengarkan bedanya.");
            return;
        }
        if(!goal&&row->effects.size()>=8){
            stopGuidedVocal("Your mic rack is full. I kept your effects.",
                            "Rack efek mic sudah penuh. Efek lama tetap utuh.");
            return;
        }
        if(goal){
            submitGuidedVocal("insert",GuidePhase::installing);
            return;
        }
        smartIoToast.setGuidedVocalQuestion(guidedEffectQuestion(guidedVocal_->step));
    }
    std::uint64_t assistantFocusSerial=0;
    void highlightAssistant(std::uint64_t id,bool fx){
        native.routingBank().setAssistantSpotlight(id,fx);
        const auto serial=++assistantFocusSerial;
        const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
        juce::Timer::callAfterDelay(6000,[safe,serial]{
            if(safe&&safe->assistantFocusSerial==serial)
                safe->native.routingBank().setAssistantSpotlight(0,false);
        });
    }
    void serviceAssistantMicSetup(){
        if(!assistantMicSetup)return;
        auto& bank=native.routingBank();
        const auto& p=bank.routingProjection();
        const auto& setup=*assistantMicSetup;
        if(p.epoch!=setup.epoch||p.workspace!=setup.workspace||
           juce::Time::getMillisecondCounter()-assistantMicStart>6000u){
            assistantMicSetup.reset();
            assistantMicGoal_.reset();
            assistantMicRackReady_=false;
            vocalSetupSpeech(NativeSmartIoToast::Stage::advice,smartIoToast.local(
                "I could not confirm this mic setup. I left the FX rack unchanged.",
                "Setup mic belum bisa saya pastikan. Rack FX tidak saya ubah."));
            return;
        }
        if(!nativeActive()||audioPanel.isVisible()||!bank.routingReady()||!vocalSetupCanSpeak())return;
        const auto& snapshot=bank.routingSnapshot();
        const auto* target=assistantVocalTarget(p,snapshot,assistantMicRackReady_);
        if(!target||target->id!=setup.id||!assistantMicRouteMatches(snapshot,setup.id,setup.pin))return;
        const auto approved=setup;
        assistantMicSetup.reset(); // once, before any async or reentrant readback
        const auto goal=std::exchange(assistantMicGoal_,{});
        if(std::exchange(assistantMicRackReady_,false)){
            if(!goal){showAssistantGoalMenu(true);return;}
            if(*goal==AssistantGoal::karaoke){
                // A deferred route may finish the same recipe: existing
                // inserts are retained and delay is now safe to admit.
                beginGuidedVocal(approved,goal);
                return;
            }
            vocalSetupSpeech(NativeSmartIoToast::Stage::vocalReady,smartIoToast.local(
                "Mic input is routed to CH 1. Try speaking to check the signal.",
                "Input mic sudah saya arahkan ke CH 01. Coba ngomong sebentar, ya."));
            return;
        }
        beginGuidedVocal(approved,goal);
    }
    void requestAssistantVocal(bool broadcast,const std::optional<AssistantInputOffer>& approved={}){
        auto& bank=native.routingBank();
        if(!bank.routingReady()||!dispatchFile||!nativeActive()||!vocalSetupCanSpeak())return;
        const auto& p=bank.routingProjection();
        const auto& snapshot=bank.routingSnapshot();
        const auto* target=assistantVocalTarget(p,snapshot);
        if(!target)return;
        if(approved&&(audioPanel.isVisible()||target->id!=approved->id||p.epoch!=approved->epoch||
            p.workspace!=approved->workspace||!assistantMicRouteMatches(snapshot,approved->id,approved->pin)))return;
        highlightAssistant(target->id,true);
        auto request=std::make_unique<juce::DynamicObject>();
        request->setProperty("action","nativeAuxPrepareVocal");
        request->setProperty("profile",broadcast?"broadcast":"singing");
        request->setProperty("channelId",decimalText(target->id));
        request->setProperty("deviceEpoch",decimalText(p.epoch));
        request->setProperty("graphRevision",decimalText(p.revision));
        request->setProperty("rosterRevision",decimalText(p.roster));
        request->setProperty("workspaceGeneration",decimalText(p.workspace));
        dispatchFile(juce::var(request.release()));
    }
    std::optional<AssistantInputOffer> currentAssistantInput(bool automaticVocal=false){
        auto& bank=native.routingBank();
        const auto id=assistantInputTarget();
        if(!id)return {};
        const auto& current=bank.routingProjection();
        const auto pins=verifiedPhysicalPins(bank.routingSnapshot(),false);
        if(pins.empty())return {};
        // Manual selection may offer a generic pin. Autonomous selection
        // requires positive microphone identification on the current ASIO device.
        const auto selected=automaticVocal?assistantAutomaticVocalPin(current,bank.routingSnapshot()):
            std::optional<std::pair<int,juce::String>>{*pins.begin()};
        if(!selected)return {};
        const auto& [pin,label]=*selected;
        return AssistantInputOffer{id,current.epoch,current.workspace,pin,label,
            bank.routingSnapshot().getProperty("device",{}).getProperty("captureDevice",{}).toString()};
    }
    void chooseAssistantInput(){
        if(!applyAssistantInput(offeredAssistantInput,{}))refreshAssistantInputOffer();
    }
    bool applyAssistantInput(std::optional<AssistantInputOffer> approved,std::optional<AssistantGoal> goal,bool rackReady=false){
        if(!approved||assistantMicSetup||!smartIoToast.isShowing()||!vocalSetupCanSpeak()||
           approved!=currentAssistantInput(rackReady))return false;
        // Latch the handled offer before dispatch: readback may arrive on
        // this stack. Never reroute silently to a different device or strip.
        deferredAssistantInput=approved;
        offeredAssistantInput.reset();
        smartIoToast.setInputOffer();
        auto& bank=native.routingBank();
        assistantMicSetup=approved;
        assistantMicGoal_=goal;
        assistantMicRackReady_=rackReady;
        assistantMicStart=juce::Time::getMillisecondCounter();
        highlightAssistant(approved->id,false);
        showSmartIoToast(NativeSmartIoToast::Stage::inputPreparing,"CH 1",smartIoToast.local(
            "I am connecting your mic to CH 1.","Saya sambungkan input mic ke CH 1."));
        if(!bank.assignNewlyOpenedInput(approved->id,approved->workspace,approved->pin,approved->label)){
            assistantMicSetup.reset();
            assistantMicGoal_.reset();
            assistantMicRackReady_=false;
            deferredAssistantInput.reset();
            vocalSetupSpeech(NativeSmartIoToast::Stage::advice,smartIoToast.local(
                "I could not connect the input. Your routing is unchanged.","Input belum tersambung. Rute sebelumnya tetap utuh."));
            return false;
        }
        return true;
    }
    void showStartupAudioChoices(const juce::String& detail={}){
        const auto choices=assistantStartupChoices(smartIoRecoveryInventory);
        const bool hasPlayback=assistantPlaybackVerified(smartIoRecoveryInventory);
        const auto purpose=smartIoSwitch||hasPlayback?NativeSmartIoToast::StartupPurpose::device:
            NativeSmartIoToast::StartupPurpose::output;
        const auto recommended=smartIoSwitch?std::nullopt:assistantRecommendedDevice(smartIoRecoveryInventory,choices);
        smartIoToast.offerStartup(recommended?recommended->endpoints.playback:juce::String("Audio Asistant"),
            !choices.empty(),detail.isNotEmpty()?detail:choices.empty()
                ?smartIoToast.local("No compatible device found","Tidak ada perangkat yang cocok")
                :smartIoSwitch?smartIoToast.local("Choose a different device","Pilih perangkat lain")
                :hasPlayback?smartIoToast.local("Output is already connected. Want to set up a mic?",
                                               "Output sudah tersambung. Mau siapkan mic?")
                :smartIoToast.local("No sound yet. Click to choose your output.","Belum ada suara. Klik untuk pilih output."),
            recommended.has_value(),purpose);
        if(smartIoSwitch)smartIoToast.setDeviceSwitchCancel();
    }
    void requestAssistantStartupInventory(bool reopenPicker){
        assistantPickerOnReceipt=reopenPicker;
        dispatchAudioIo("nativeAssistantPlaybackInventory");
    }
    void chooseStartupAudioDevice(bool automatic=false){
        if(!dispatchFile||(!smartIoStartup&&!smartIoSwitch)||!smartIoRequest.isEmpty()||
           !smartIoToast.recoveryShowing()||audioPanel.isVisible())return;
        const auto choices=assistantStartupChoices(smartIoRecoveryInventory);
        const auto generation=smartIoRecoveryInventory.getProperty("active",{}).getProperty("deviceGeneration",{});
        if(choices.empty())return;
        const auto topology=smartIoRecoveryInventory.getProperty("playbackTopology",{});
        using Choice=NativeSmartIoToast::Choice;
        std::vector<Choice> rows;
        // Keep one row per backend/playback identity. Choosing a grouped row
        // opens its modes in the same bubble, without applying a route.
        const auto recommended=smartIoSwitch?std::nullopt:assistantRecommendedDevice(smartIoRecoveryInventory,choices);
        if(automatic&&(!recommended||!smartIoStartup||!assistantGoalWaiting()||
           assistantPlaybackVerified(smartIoRecoveryInventory)||
           (*assistantGoalWaiting_==AssistantGoal::music&&recommended->endpoints.capture.isNotEmpty())))return;
        std::vector<bool> listed(choices.size());
        if(recommended){
            const auto i=static_cast<std::size_t>(std::find(choices.begin(),choices.end(),recommended->endpoints)-choices.begin());
            if(i<choices.size()){
                rows.push_back({int(i+1),smartIoToast.local("Recommended: ","Disarankan: ")+
                    recommended->endpoints.playback+(recommended->endpoints.backend=="ASIO"?" (ASIO)":" (WASAPI)"),true,{}});
                listed[i]=true;
            }
        }
        const auto mode=[this](const NativeDeviceEndpoints& route){
            if(route.capture.isEmpty())return smartIoToast.local("Output only","Output saja");
            if(route.capture==route.playback)return smartIoToast.local("Input + output","Input + output");
            return smartIoToast.local("Mic: ","Mic: ")+route.capture;
        };
        for(std::size_t i=0;i<choices.size();++i){
            if(listed[i])continue;
            const auto& option=choices[i];
            const auto backend=option.backend=="Windows Audio"?juce::String("WASAPI"):option.backend;
            const auto label=option.playback+" ("+backend+")";
            std::vector<Choice> modes;
            for(std::size_t j=i;j<choices.size();++j){
                const auto& alternate=choices[j];
                if(listed[j]||alternate.backend!=option.backend||alternate.playback!=option.playback)continue;
                listed[j]=true;
                modes.push_back({int(j+1),mode(alternate),false,{}});
            }
            if(modes.size()>1)rows.push_back({0,label,false,std::move(modes)});
            else rows.push_back({int(i+1),option.capture==option.playback?label:label+" · "+mode(option),false,{}});
        }
        const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
        auto apply=[safe,choices,generation,topology,recommended](int n){
            if(!safe||n<=0||std::size_t(n)>choices.size()||(!safe->smartIoStartup&&!safe->smartIoSwitch)||
               !safe->smartIoToast.recoveryShowing()||!safe->smartIoRequest.isEmpty()||safe->audioPanel.isVisible())return;
            const auto& inventory=safe->smartIoRecoveryInventory;
            const auto current=assistantStartupChoices(inventory);
            const auto& choice=choices[std::size_t(n-1)];
            if(generation!=inventory.getProperty("active",{}).getProperty("deviceGeneration",{})||
               topology!=inventory.getProperty("playbackTopology",{})||
               std::find(current.begin(),current.end(),choice)==current.end()){
                safe->requestAssistantStartupInventory(true);
                return;
            }
            const auto id="native-io-"+juce::Uuid().toDashedString();
            auto request=nativeDeviceRequest(inventory,choice.backend,choice.capture,choice.playback,0.,0,id,safe->smartIoStartup);
            if(!request.isObject()){safe->showStartupAudioChoices(safe->smartIoToast.local("Device list changed. Choose again.","Daftar perangkat berubah. Pilih lagi."));return;}
            if(topology.isString())request.getDynamicObject()->setProperty("expectedPlaybackTopology",topology);
            if(recommended&&choice==recommended->endpoints){
                if(assistantRecommendedDevice(inventory,current)!=recommended){
                    safe->showStartupAudioChoices(safe->smartIoToast.local("Recommendation changed. Choose again.","Saran berubah. Pilih lagi."));
                    return;
                }
                if(recommended->endpointId.isNotEmpty())
                    request.getProperty("config",{}).getDynamicObject()->setProperty("suggestedRenderId",recommended->endpointId);
            }
            safe->smartIoRecoveryRequest=safe->smartIoRequest=id;
            safe->showSmartIoToast(NativeSmartIoToast::Stage::preparing,choice.playback,
                choice.capture.isEmpty()?safe->smartIoToast.local("Preparing output","Menyiapkan output")
                    :safe->smartIoToast.local("Preparing input: ","Menyiapkan input: ")+choice.capture);
            juce::Timer::callAfterDelay(30'000,[safe,id]{
                if(!safe||safe->smartIoRecoveryRequest!=id)return;
                safe->smartIoRecoveryRequest.clear();
                if(safe->smartIoRequest==id)safe->smartIoRequest.clear();
                if((safe->smartIoStartup||safe->smartIoSwitch)&&!safe->audioPanel.isVisible())
                    safe->showStartupAudioChoices(safe->smartIoToast.local("No device response yet","Perangkat belum merespons"));
            });
            safe->dispatchFile(std::move(request));
        };
        if(automatic){
            const auto found=std::find(choices.begin(),choices.end(),recommended->endpoints);
            if(found!=choices.end())apply(int(found-choices.begin())+1);
            return;
        }
        smartIoToast.showChoices(smartIoToast.local("Choose your audio device","Pilih perangkat audio"),std::move(rows),std::move(apply));
    }
    void requestRecoveryStandbyOutputs(){
        if(!dispatchFile||!smartIoRecoveryEpisode||recoveryStandbyRequest.isNotEmpty())return;
        recoveryStandbyRequest="recover-out-"+juce::Uuid().toDashedString();
        auto q=std::make_unique<juce::DynamicObject>();
        q->setProperty("action","secondaryOutputInventory");
        q->setProperty("requestId",recoveryStandbyRequest);
        smartIoToast.offerStandbyOutput({},smartIoToast.local("Looking for playback devices","Mencari perangkat output"));
        const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
        const auto request=recoveryStandbyRequest;
        juce::Timer::callAfterDelay(5000,[safe,request]{
            if(!safe||safe->recoveryStandbyRequest!=request)return;
            safe->recoveryStandbyRequest.clear();
            safe->smartIoToast.offerStandbyOutput({},safe->smartIoToast.local(
                "Output list unavailable. Retry.","Daftar output belum tersedia. Coba lagi."));
        });
        dispatchFile(juce::var(q.release()));
    }
    void useSmartIoRecoveryOutput(){
        if(!dispatchFile||!assistantHostShowing()||!smartIoRecoveryEpisode||!smartIoToast.recoveryShowing()||
           audioPanel.isVisible()||!smartIoRequest.isEmpty()||recoveryStandbyRequest.isNotEmpty()||recoveryStandbySelection.isNotEmpty())return;
        const auto outputs=recoveryStandbyInventory.getProperty("outputs",{});
        const auto token=recoveryStandbyInventory.getProperty("requestId",{}).toString();
        const auto scope=recoveryStandbyInventory.getProperty("recoveryScope",{}).toString();
        if(!outputs.isArray()||outputs.size()==0||token.isEmpty()||scope.isEmpty()){
            requestRecoveryStandbyOutputs();return;
        }
        const auto episode=smartIoRecoveryEpisode;
        const auto safe=juce::Component::SafePointer<NativeMixerHostSurface>(this);
        const auto select=[safe,episode,outputs,token,scope](int n){
                if(!safe||n<1||n>outputs.size()||safe->smartIoRecoveryEpisode!=episode||
                   !safe->smartIoToast.recoveryShowing()||safe->audioPanel.isVisible()||
                   !safe->recoveryStandbySelection.isEmpty())return;
                safe->recoveryStandbySelection="recover-pick-"+juce::Uuid().toDashedString();
                auto q=std::make_unique<juce::DynamicObject>();
                q->setProperty("action","standbyRecoverySelect");
                q->setProperty("requestId",safe->recoveryStandbySelection);
                q->setProperty("inventoryId",token);
                q->setProperty("expectedScope",scope);
                q->setProperty("value",outputs[n-1]);
                safe->dispatchFile(juce::var(q.release()));
            };
        const auto recommended=recoveryStandbyInventory.getProperty("recommendedRecoveryOutput",{}).toString();
        if(recommended.isNotEmpty()){
            for(int i=0;i<outputs.size();++i)
                if(outputs[i].toString()==recommended){select(i+1);return;}
        }
        std::vector<NativeSmartIoToast::Choice> rows;
        for(int i=0;i<outputs.size();++i)rows.push_back({i+1,outputs[i].toString(),false,{}});
        smartIoToast.showChoices(smartIoToast.local("Choose a temporary output","Pilih output sementara"),
            std::move(rows),select);
    }
    armix::device::AssistantConversationPacing assistantPacing_;
    std::function<void(bool)> musicQuestionAnswer_;
    bool assistantSoundPadVisible_=false;
    static std::uint64_t assistantNow() noexcept {
        return static_cast<std::uint64_t>(juce::Time::getMillisecondCounterHiRes());
    }
    bool assistantOptionalSlot(bool ready) noexcept {
        return assistantPacing_.eligible(assistantNow(),ready&&juce::Process::isForegroundProcess()&&
            !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()&&
            juce::Component::getNumCurrentlyModalComponents()==0);
    }
    bool showSmartIoToast(NativeSmartIoToast::Stage stage,const juce::String& endpoint,const juce::String& detail){
        if(!nativeSelected)return false;
        if(syncOwnedAssistant())smartIoToast.setOverlayAvailable(true);
        // A newer useful event replaces optional chatter rather than
        // replaying the old pitch after a device warning or action receipt.
        smartIoToast.setBrowserAdFilterOffer(false);
        clearMusicQuestion();
        const bool accepted=smartIoToast.present(stage,endpoint,detail);
        if(accepted&&smartIoToast.isShowing())assistantPacing_.spoke(assistantNow());
        return accepted;
    }
    std::function<void(juce::var)> dispatchFile;
    void dispatchAudioIo(const char* name){
        if(!dispatchFile||!nativeActive())return;
        auto request=std::make_unique<juce::DynamicObject>();request->setProperty("action",name);
        dispatchFile(juce::var(request.release()));
    }
    class AudioIoWindow final:public juce::DocumentWindow{
    public:
        explicit AudioIoWindow(NativeAudioIoPanel& p):
            juce::DocumentWindow("Audio I/O Setup",juce::Colour(0xff292c2f),closeButton,true),panel(p){
            setUsingNativeTitleBar(false);setLookAndFeel(&caption);
            setTitleBarButtonsRequired(closeButton,false);setTitleBarHeight(32);
            setResizable(true,false);setResizeLimits(520,360,1100,820);
            setContentNonOwned(&panel,false);
        }
        ~AudioIoWindow()override{clearContentComponent();setLookAndFeel(nullptr);}
        void closeButtonPressed()override{panel.hide();}
    private:
        void activeWindowStatusChanged()override{
            juce::DocumentWindow::activeWindowStatusChanged();
            if(auto* close=getCloseButton())close->setEnabled(true);
        }
        int getDesktopWindowStyleFlags()const override{
            return juce::DocumentWindow::getDesktopWindowStyleFlags()&~juce::ComponentPeer::windowAppearsOnTaskbar;
        }
        armix::ui::FloatingCaptionLookAndFeel caption;
        NativeAudioIoPanel& panel;
    };
    void presentAudioIoWindow(){
        auto* owner=getTopLevelComponent();
        if(owner==this||!owner->getPeer()){audioPanel.toFront(false);return;}
        const bool first=!audioIoWindow;
        if(first){
            audioIoWindow=std::make_unique<AudioIoWindow>(audioPanel);
            audioPanel.setWindowCaption(true);
            const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForRect(owner->getScreenBounds());
            const auto work=display?display->userArea:owner->getScreenBounds();
            audioIoWindow->setSize(juce::jlimit(520,1050,work.getWidth()-36),
                                   juce::jlimit(360,650,work.getHeight()-44));
        }
        auto& window=*audioIoWindow;
        if(armix::ui::attachOwnedFloatingWindow(window,*owner)){
            armix::ui::placeFloatingEditor(window,*owner,first);
            window.setVisible(true);window.toFront(true);
            if(armix::ui::verifyOwnedFloatingPresentation(window,*owner))return;
        }
        // Recovery on peers that cannot host an owned window, e.g. the
        // off-screen visual fixture; never leave the setup unreachable.
        audioIoWindow.reset();
        audioPanel.setWindowCaption(false);addAndMakeVisible(audioPanel);
        resized();audioPanel.toFront(false);
    }
    NativeAudioIoPanel audioPanel;
    std::unique_ptr<AudioIoWindow> audioIoWindow;
    std::unique_ptr<NativeAuxiliaryWindow<NativeAboutPanel>> aboutWindow;
    NativeProjectPanel project;
    NativeGroupConfirmation groupConfirm;
    NativeShowPanel showLibrary;
    NativeWorkflowTab mixerTab{"Mixer",Workflow::mixer},ioTab{"Audio I/O",Workflow::audioIo},
        fxTab{"Effects",Workflow::fx},routingTab{"Routing",Workflow::routing},scenesTab{"Scenes",Workflow::scenes},
        playerTab{"Player",Workflow::player},browserTab{"Browser",Workflow::browser},recordTab{"Record",Workflow::record},dlmsTab{"DLMS",Workflow::dlms};
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    NativeWorkflowTab remoteTab{"Remote",Workflow::remote};
#endif
    juce::TextButton playerOpen{"Open Player"},playerQueue{"Queue"};
    prism::OpticalKey playerPrevious{"Previous",NativeMixerArtworkBinary::player_optical_prev_svg,NativeMixerArtworkBinary::player_optical_prev_svgSize,15},
        playerToggle{"Play",NativeMixerArtworkBinary::player_optical_play_svg,NativeMixerArtworkBinary::player_optical_play_svgSize,19},
        playerStop{"Stop",NativeMixerArtworkBinary::player_optical_stop_svg,NativeMixerArtworkBinary::player_optical_stop_svgSize,12},
        playerNext{"Next",NativeMixerArtworkBinary::player_optical_next_svg,NativeMixerArtworkBinary::player_optical_next_svgSize,15};
    armix::ui::MixerCaptionButton minimise{juce::DocumentWindow::minimiseButton},maximise{juce::DocumentWindow::maximiseButton},close{juce::DocumentWindow::closeButton};
    WorkflowRibbon ribbon;
    juce::Component browserCommands;
    juce::Viewport browserViewport;
    class BrowserVisibilityButton final:public NativeMixerBank::ScrollRibbonButton{
    public:
        BrowserVisibilityButton():ScrollRibbonButton("Show Browser"){setToggleable(true);}
    private:
        void paintButton(juce::Graphics& g,bool over,bool down) override{
            juce::TextButton::paintButton(g,over,down);
            if(!isEnabled()||!getToggleState())return;
            auto lens=getLocalBounds().toFloat().withTrimmedBottom(2.f).reduced(2.f);
            if(down)lens.translate(0.f,1.f);
            // Small two-pass inset glow; no blur, animation or extra repaint loop.
            g.setColour(juce::Colour(0x2365dcff));
            g.drawRoundedRectangle(lens,lens.getHeight()*.5f,2.6f);
            g.setColour(juce::Colour(0x8465dcff));
            g.drawRoundedRectangle(lens,lens.getHeight()*.5f,.8f);
        }
    } browserToggle;
    class BrowserServiceButton final:public NativeMixerBank::ScrollRibbonButton{
    public:
        BrowserServiceButton(const char* label,const char* markup):ScrollRibbonButton(label){
            prepareLabel();
            if(auto xml=juce::parseXML(juce::String::fromUTF8(markup)))
                icon=juce::Drawable::createFromSVG(*xml);
        }
        BrowserServiceButton(const char* label,juce::Image pixels):ScrollRibbonButton(label){
            prepareLabel();
            if(pixels.isValid()){
                auto drawable=std::make_unique<juce::DrawableImage>();
                drawable->setImage(pixels);icon=std::move(drawable);
            }
        }
    private:
        // The glass face is shared with the ribbon. Draw the brand mark and caption
        // as one centered group, not an icon pinned to the left of centered text.
        void prepareLabel(){
            getProperties().set("armixOwnsButtonCaption",true);
            labelWidth=int(std::ceil(juce::TextLayout::getStringWidth(labelFont,getButtonText())))+2;
        }
        void paintButton(juce::Graphics& g,bool over,bool down) override{
            juce::TextButton::paintButton(g,over,down);
            constexpr int iconSize=16,gap=8;
            const bool hasMark=icon!=nullptr;
            const auto width=juce::jmin(labelWidth+(hasMark?iconSize+gap:0),getWidth());
            const auto travel=armix::ribbon_glass::desktopKeyTravel(NativePanelLook::desktopKind(*this),isEnabled(),down);
            const auto group=getLocalBounds().withSizeKeepingCentre(width,getHeight()).translated(0,travel);
            auto caption=group;
            if(hasMark&&group.getWidth()>iconSize+gap){
                const auto mark=caption.removeFromLeft(iconSize).withSizeKeepingCentre(iconSize,iconSize);
                caption.removeFromLeft(gap);
                icon->drawWithin(g,mark.toFloat(),juce::RectanglePlacement::centred,isEnabled()?1.f:.42f);
            }
            g.setFont(labelFont);
            g.setColour(juce::Colour(isEnabled()?0xffe0edf1:0xff788893));
            g.drawFittedText(getButtonText(),caption,juce::Justification::centred,1,.8f);
        }
        const juce::Font labelFont{armix::ui::EmbeddedInterLookAndFeel::mixerHeaderCaption()};
        int labelWidth{};
        std::unique_ptr<juce::Drawable> icon;
    };
    BrowserServiceButton browserYouTube{"YouTube",R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><rect x="1" y="4" width="22" height="16" rx="5" fill="#ff454c"/><path d="M10 8l7 4-7 4z" fill="white"/></svg>)svg"},
        browserSpotify{"Spotify",R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><circle cx="12" cy="12" r="11" fill="#45e886"/><path d="M6 9c4-1 8-.5 12 2M6.7 12.4c3.2-.8 7-.3 10.2 1.6M7.7 15.4c2.7-.6 5.4-.2 8.1 1.2" fill="none" stroke="#11261e" stroke-width="1.55" stroke-linecap="round"/></svg>)svg"},
        browserSoundCloud{"SoundCloud",R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M10 17V9a4.6 4.6 0 0 1 8.5 1.8 3.2 3.2 0 1 1 1 6.2z" fill="#ff7d48"/><path d="M1.7 13v2m2-3.4v4.7m2-5.1v5.6m2-7.1v7.3" fill="none" stroke="#ff7d48" stroke-width="1.5" stroke-linecap="round"/></svg>)svg"},
        browserApple{"Apple Music",R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><rect x="1.5" y="1.5" width="21" height="21" rx="5" fill="#fa4768"/><path d="M10 16.5v-8l7-1.7v8.4M10 16.6c0 1-1.2 1.8-2.4 1.8S6 17.9 6 17s1-1.6 2.3-1.6c.9 0 1.7.5 1.7 1.2zm7-1.4c0 1-1.2 1.8-2.4 1.8s-1.6-.5-1.6-1.4 1-1.6 2.3-1.6c.9 0 1.7.5 1.7 1.2z" fill="white" stroke="white" stroke-width="1.2" stroke-linejoin="round"/></svg>)svg"};
    static juce::Image officialSunoShortcutIcon(){
        // First-party website favicon: https://cdn-o.suno.com/favicon.ico
        // Original 32x32 pixels, losslessly embedded; attribution only.
        static constexpr auto png=
            "iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAG/0lEQVR42qWXbYxUVxnHf885986dWZZlobQmtVEShabBJs"
            "QX0mCjkihEsRr8oDV+acSXRKNftIHYkJKgppCUmOIXDX5SElKVJW7RamKxL/GDSQk1pYAQs4RCIV3YXfZldubecx4/POfu"
            "zEBNiU5ycmfu3Hv+/+f/vB7hDj86xihVYxuqm4mygdl8DdP5KNcL6PhpOtkEQU6x6E8wE4/LsYnpO9lX3hX42eJ+fLUTlU"
            "eJ0iIILHqYz2CmAXMZtDPoOlCBtoeOb1PKEYJ/SsbO/ut/IqDjDFFmewl8DyEHDCSIgc/lMFUYmfq+CksEK4HSl0QO0l2+"
            "W8ZfXbhjAjperKUTxhBdT0yPROmBTTeMwM3cQKOAV1Cg42zbtrf7XQddd5qu3y7PnTn/rgT0D/mHqeKfibIaUQPQRKDrYT"
            "ZZP5Pb766zF1sBnEKZXFEKdJIS8zmUbpJFv1WeO3PyvxLQ8WItZfV3lNVIAq0/VSJwMze/zzagchDTLqJG4tbn2x4WMnun"
            "4yep3KZ+JdyAz7thbAlc06bazxCzMlPIIxTBrlmERjRQp7aawe4Nl9Cq7HceV+N1TB/5yNBtBCizvYiuX9JE+vQR7anhE4"
            "FmsPte7bmuM/mr5DLFiDmgiLZaAZphPdn83gEX6NFiHVSvQ4r2+lODKubPOgNKlyI9XecyezaKAdXgmfZIdbwF6EJm2YE8"
            "KL89d84UcNUuIF9izi2y9y+nRkSwa9cbyHxuZKYaBlYmRcpELI92tXjJUXaauGOMEv0VhNZAaCoWYPRFdHQw73vWdx3M5r"
            "bqe7WbimBuAvvPaU/FRQ9R2oShezPUbwNaFnQM5rSkaK6crdIx8FxIOR9cLyNKZ36PSSGXYqibwEuX3pUW0t6WIWwekNwp"
            "4EE8dCvb2PLYwNveNquSMqX0wLquX2arBz5Dm0NIdwG6sQavC9hmh8qGfvyw7knKLZcot1yk+uQJ1D2IjnyUcscldGoUZh"
            "potpZy5wV02fupvvo05cHXiB/bCirEz3yZ6js/gUVP+Px3KZ95herJo5Q/f5nwlR8m8ATm44YM0TXma9DWvcS1j5O98DBy"
            "/Q3isk/DlYg2WuAbcKOARZDpa8jl8zDZhtCAqUniI9/AvfhXFAcuA8mIX/wW2Y8eQy68jq65n+rpI7i/HEWuXkxKsyZDGU"
            "UFRJFyBhavUW38De7qK8j515BLZ9FV7zOG1wvomJvk1ReRtztQOdyfDoPL0Lvv66VuGZF//A2uXrZ7V6+YkcMjSF1jsjjq"
            "LLgESg+zHbKjH8e/sA/enCdsepzwuT2W52Btd9GjfjXxs4+hjXtMzirix35N/NIOKJq9ZLp2+R063ZL8kEUcXT9N18NMji"
            "68l/iBHyBvnMX97hBy5iRajCKT04CiH3oILUbQh7ZAXiALHbMubaqjK4lf+JpZ5xXd+Al07QPgQT/4AKgiszdMfgFypjMm"
            "iwm67i4WPbLo4b7lhK8fRpst5N/n8L/cj7x1DXf4F4Rv7oKRFcjUJP7QfpifQ27eQNrzIIp//lmqbz+BzN0Ar7iXjhK+v5"
            "fQaCKzU7jDB5C33+wRQCdEn3jPIeayHczlVibb3lwSnKUjGWjDElsCUIFUvU3qmuG0V8TqhtSI9n/dput+UadpM/4q4+Ky"
            "E3T9jqU4CAKagGMLEFTNryJtcG0jsdQt1YqNS9e6TDdSl+xv0UGg6it2cCJjbuQ4VadNkBYIaAGxCdoEHUK1YWSowFVAe3"
            "CcqEt27LNesQKWpb5Rk/OpoUQxaxaGjzs5dmqaIEfQHOJyiMNouBsN95jlcVnC6oArU7TVYxq9yhbTJBRSxQypSi763mRU"
            "V0qbHY/IsVPT1j0020dslWgTwkqgAB2COGLf43D63QJN9V8TYOxToK5yQXotuJua10JqVpY1JYGnlgYSef6f59DVBzWOoH"
            "ElhLt6oNoEbYE2Uyx4W/WsWBPqn+7qQTWIzQDdW1qzykH5o43rvYmoKbsJq04TVyTQIlncsBWHIKxC46qUGUUik5RAezxE"
            "BwtP3Xzsz9P41u7bRjIZH1+QMLIdGpNoAZrbikUi0QIdTuqMpFddb2QbqHYyOE/WaqGTiG7vPyO4gRH5pWfOS8y3gp/sMw"
            "c0Wax5+q5AqM0zMOmrs16Tp/oGWNFJGrL11rOBu+2g8PJPTwqyCeLpQatSQZJgMBJs1SHgMLAspsk51YAiQKanyd0mOTp4"
            "JnhHAqbEj8/LaLFR4QBo2fvHW3zUOSip0jXi4Hg+XMFQBc1Q0owHWDGyUX5/+6nozg6nD+9Zh1S7FH0UiS38FcgnEHcdfI"
            "BGgIb2CBihNs1whFz3yf4r5/6v0/ESkU/tGQ2x3Ob9W5vJL2zATa0hL0dpBlhWTZPHCZaXp4h6Aorj8rM7O57/B41Ei8DB"
            "Ap31AAAAAElFTkSuQmCC";
        juce::MemoryOutputStream bytes;
        if(!juce::Base64::convertFromBase64(bytes,png))return {};
        return juce::ImageFileFormat::loadFrom(bytes.getData(),bytes.getDataSize());
    }
    BrowserServiceButton browserSuno{"Suno",officialSunoShortcutIcon()};
    static constexpr std::array<const char*,5> browserShortcuts{
        "https://www.youtube.com/@sonkupik","https://open.spotify.com/","https://soundcloud.com/","https://music.apple.com/","https://suno.com/"};
    void openYouTubeChannelShortcut(){
        if(!onBrowserShortcut)return;
        // Reveal the dock and explicitly navigate even if another YouTube
        // page is retained. Browser toggle and browser restore stay as-is.
        showMixerWorkflow(Workflow::mixer);
        onBrowserShortcut(browserShortcuts.front());
    }
    juce::Label browserTransportReadout;
    prism::OpticalKey browserPlayPause{"Play / Pause",NativeMixerArtworkBinary::player_optical_play_svg,
        NativeMixerArtworkBinary::player_optical_play_svgSize,19,true};
    std::array<juce::TextButton*,7> browserButtons(){
        return {&browserToggle,&browserYouTube,&browserSpotify,&browserSoundCloud,&browserApple,&browserSuno,&browserPlayPause};
    }
    class MenuCap final:public juce::TextButton{
    public: MenuCap():juce::TextButton("ArSonMix"){}
        void setWordmark(juce::Image source){
            // Measure visible ink once; imported PNG padding need not be symmetric.
            if(source.isValid()&&source.hasAlphaChannel()){
                int left=source.getWidth(),top=source.getHeight(),right=0,bottom=0;
                {
                    const juce::Image::BitmapData pixels(source,juce::Image::BitmapData::readOnly);
                    for(int y=0;y<pixels.height;++y)for(int x=0;x<pixels.width;++x)
                        if(pixels.getPixelColour(x,y).getAlpha()>=28){
                            left=std::min(left,x);top=std::min(top,y);
                            right=std::max(right,x+1);bottom=std::max(bottom,y+1);
                        }
                }
                if(right>left&&bottom>top){
                    const juce::Rectangle<int> ink{left,top,right-left,bottom-top};
                    source=source.getClippedImage(ink.expanded(1).getIntersection(source.getBounds()));
                }
            }
            wordmark=std::move(source);repaint();
        }
    private:
        juce::Image wordmark;
        void paintButton(juce::Graphics& g,bool over,bool)override{
            auto face=getLocalBounds();
            const auto centre=face.getCentreY();
            g.setColour(juce::Colour(over?0xfffff0db:0xffe0edf3));
            for(int dy:{-4,0,4})g.drawHorizontalLine(centre+dy,15.f,25.f);
            if(wordmark.isValid()){
                // Center alpha-trimmed artwork on the Inter tab row.
                const auto ink=face.withTrimmedLeft(35).withWidth(78).withSizeKeepingCentre(78,26);
                g.setColour(juce::Colours::white);
                g.drawImageWithin(wordmark,ink.getX(),ink.getY(),ink.getWidth(),ink.getHeight(),
                                  juce::RectanglePlacement::centred|juce::RectanglePlacement::onlyReduceInSize);
            }else{
                g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
                g.drawText(getButtonText(),face.withTrimmedLeft(36),juce::Justification::centredLeft);
            }
        }
    } file;
    class Shortcut final:public juce::TextButton{
    public:
        enum class Glyph{player,pads,youtube};
        Shortcut(const char* name,Glyph shape):juce::TextButton(name),glyph(shape){
            setTitle(name);setTooltip(name);setWantsKeyboardFocus(true);
        }
    private:
        Glyph glyph;
        void paintButton(juce::Graphics& g,bool over,bool down)override{
            const auto face=getLocalBounds().toFloat();
            const auto c=face.getCentre();
            const bool on=getToggleState();
            const auto magenta=juce::Colour(0xfff299dd);
            const auto cyan=juce::Colour(0xff55d9f3);
            const auto accent=juce::Colour(glyph==Glyph::youtube?0xffff6169:glyph==Glyph::pads?0xfff299dd:0xff55d9f3);
            const bool lit=down&&isEnabled();
            armix::ribbon_glass::drawKey(g,face.reduced(.5f),isEnabled(),on,over,down,
                hasKeyboardFocus(false),lit?accent:glyph==Glyph::pads?magenta:cyan,true);
            const float x=c.x,y=c.y+(down?1.f:0.f);
            if(lit){
                const juce::Point<float> centre{x,y};
                g.setGradientFill(juce::ColourGradient(accent.withAlpha(.60f),centre,
                    accent.withAlpha(0.f),centre.translated(12.f,0.f),true));
                g.fillRoundedRectangle(face.reduced(1.5f),4.f);
            }
            g.setColour(lit?accent.interpolatedWith(juce::Colours::white,.60f):
                on?magenta:juce::Colour(glyph==Glyph::youtube?0xffff9e9f:0xffd8e8ec));
            if(glyph==Glyph::pads){
                for(float i:{-7.f,1.f})for(float j:{-7.f,1.f})
                    g.drawRoundedRectangle(x+i,y+j,6.f,6.f,1.4f,1.2f);
            }else{
                juce::Path play;
                play.addTriangle(x-2.5f,y-4.f,x+4.f,y,x-2.5f,y+4.f);
                g.fillPath(play);
                if(glyph==Glyph::youtube)g.drawRoundedRectangle(x-8.f,y-6.f,16.f,12.f,3.f,1.3f);
                else g.drawEllipse(x-8.f,y-8.f,16.f,16.f,1.2f);
            }
        }
    };
    juce::TextButton mode{"RETURN TO NATIVE MIXER"},resumeAudio{"Resume audio"};
    bool outputHeld=false;
    juce::uint32 lastOutputSignal=0;
    Shortcut quickPlayer{"Player",Shortcut::Glyph::player},quickSoundPad{"SoundPad",Shortcut::Glyph::pads},
             quickYouTube{"YouTube",Shortcut::Glyph::youtube};
    using RibbonCommand=NativeMixerBank::RibbonCommand;
    RibbonCommand workflowFxPower{"FX",RibbonCommand::Glyph::power},
        plugins{juce::String::fromUTF8("Plugins \xc2\xb7 F8"),RibbonCommand::Glyph::plugins};
    juce::TextButton fxPerformance{"Performance"},showSave{"Save Show"},showBrowse{"Browse Shows"};
    juce::TextButton dlmsCrossover{"Crossover"},dlmsInputPeq{"Input PEQ"},dlmsAfs{"AFS"},dlmsRouting{"Routing"};
    NativeAudioRibbonReadback ioReadback;
    juce::Component ioCommands;
    juce::Viewport ioViewport;
    NativeMixerBank::ScrollRibbonButton audioIo{"Audio I/O"},headphones{"Headphones"};
    juce::Component routingCommands;
    juce::Viewport routingViewport;
    using RoutingButton=NativeMixerBank::ScrollRibbonButton;
    RoutingButton routes{"Routes"},routing{"Matrix"},logical{"Logical I/O"},routeTrack{"+ Audio Track"},
        routeAux{"+ AUX"},routeFx{"+ FX Return"},routeGroup{"+ Group BUS"},
        groupSelected{juce::String::fromUTF8("Group Selected…")},routeSoundPad{"SoundPad"};
    RibbonCommand sof{"SOF",RibbonCommand::Glyph::sof};
    juce::Rectangle<int> statusBounds;
    Workflow currentWorkflow=Workflow::mixer;
    bool chromeDragArmed=false;
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    juce::Component* remoteHelpToolbar=nullptr; // coordinator retains lifetime
    juce::Component* remoteHelpBody=nullptr;
#endif
    bool initialized=false,nativeSelected=false,noticeError=false;
    juce::String outputState{"Checking audio routing"},noticeText{};
};
}
