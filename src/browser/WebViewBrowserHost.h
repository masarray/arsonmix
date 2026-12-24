// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBrowserWorkspace.h"
#include "../../engine/audio_editor/WorkspacePlacement.h"


namespace armix::browser {
// Presentation adapter only. The one existing WebView retains DOM/PCM
// authority. The shared BrowserWorkspace owns docking and process lifetime.
class WebViewBrowserHost final : public juce::Component,private juce::Timer {
public:
    enum class Presentation { webView, nativeMixer };
    WebViewBrowserHost(juce::Component& mixer,BrowserEngineIngress& ingress,juce::File settings,
                       Presentation presentation=Presentation::webView)
        : mixer_(mixer),presentation_(presentation),
          workspace_(presentation==Presentation::nativeMixer?mixer:*this,settings.getChildFile("browser-workspace.json")){
        if(presentation_==Presentation::nativeMixer)addAndMakeVisible(mixer_);
        else{
            mixerPlane_.setOpaque(true);
            addAndMakeVisible(mixerPlane_);
            mixerPlane_.addAndMakeVisible(mixer_);
        }
        dockPane_.setOpaque(true);
        bodyPane_.setOpaque(true);
        preparationStatus_.setColour(juce::Label::backgroundColourId,juce::Colour(0xff152126));
        preparationStatus_.setColour(juce::Label::textColourId,juce::Colour(0xffd2e8ed));
        preparationStatus_.setJustificationType(juce::Justification::centred);
        preparationStatus_.setInterceptsMouseClicks(false,false);
        addChildComponent(preparationStatus_);
        workspace_.configure(ingress,settings.getChildFile("ArSonBrowser"));
        workspace_.onLayoutChanged=[this]{
            if(worker_&&!workspace_.visible())stopPreparation();
            resized();if(onStateChanged)onStateChanged();
        };
        workspace_.setRuntimeSetupRetry([this]{
            if(canUseRuntime())return false;
            if(!worker_)beginPreparation(pending_);
            return true;
        });
        workspace_.onAudioPrepare=[this]{if(onAudioPrepare)onAudioPrepare();};
        workspace_.onAudioRequested=[this]{if(onAudioRequested)onAudioRequested();};
        workspace_.onAudioCancelled=[this]{if(onAudioCancelled)onAudioCancelled();};
    }
    ~WebViewBrowserHost() override{
        stopPreparation();
        workspace_.onLayoutChanged={};workspace_.onAudioPrepare={};workspace_.onAudioRequested={};workspace_.onAudioCancelled={};
        workspace_.stopForShutdown();
        if(presentation_==Presentation::nativeMixer)removeChildComponent(&mixer_);
        else mixerPlane_.removeChildComponent(&mixer_);
    }
    std::function<void()> onStateChanged,onAudioPrepare,onAudioRequested,onAudioCancelled;
    // Native renderer owns a JUCE sibling dock, not a WebView HWND or JS bridge.
    std::function<void(juce::Rectangle<int>)> onNativeMixerBody;
    void setNativeRibbonBottom(int y){ribbonBottom_=y;resized();}
    juce::String browserMenuLabel()const{return workspace_.toggleLabel();}
    void setMixerForeground(bool modal,const juce::Array<juce::var>* values){
        if(values==nullptr||values->size()>64)return;
        std::vector<juce::Rectangle<float>> next;
        next.reserve(static_cast<size_t>(values->size()));
        for(const auto& value:*values){
            const auto* v=value.getArray();
            if(v==nullptr||v->size()!=4)return;
            float n[4]{};
            for(int i=0;i<4;++i){
                const auto coord=v->getReference(i);
                if(!(coord.isInt()||coord.isInt64()||coord.isDouble()))return;
                n[i]=float(double(coord));
                if(!std::isfinite(n[i])||std::abs(n[i])>32768.f)return;
            }
            if(n[2]>0.f&&n[3]>0.f)next.emplace_back(n[0],n[1],n[2],n[3]);
        }
        if(mixerModalActive_==modal&&foregroundCss_==next)return;
        mixerModalActive_=modal;foregroundCss_=std::move(next);
#if defined(_WIN32)
        // Reuse Audio I/O's transient, presentation-only hide. The mixer,
        // CEF transport and saved Browser placement do not change.
        workspace_.setForegroundOcclusion(browserForegroundOccluded());
        if((dockHandle_||bodyHandle_)&&!applyChildRegions())resized();
#endif
    }
    double dockBodyWidth()const noexcept{return dockWidth_/ribbonZoom_;}
    double dockBodyLeft()const noexcept{return dockLeft_/ribbonZoom_;}
    static bool runtimeAvailable(){return completeRuntime(executableDirectory().getChildFile("BrowserRuntime"));}
    static constexpr bool compiledIn() noexcept {
#if defined(ARMIX_BROWSER_WORKSPACE)
        return true;
#else
        return false;
#endif
    }
    static bool featureAvailable(){
#if !defined(ARMIX_BROWSER_WORKSPACE)
        return false; // Dock shell remains available in non-CEF builds.
#elif defined(_WIN32) && defined(ARMIX_BUILD_SOURCE_SHA)
        // Developer, LAB and FIELD versions are not public download identities.
        const juce::String tag("v" JUCE_APPLICATION_VERSION_STRING);
        const juce::String source(ARMIX_BUILD_SOURCE_SHA);
        static constexpr auto digits="0123456789";
        static constexpr auto hex="0123456789abcdef";
        const auto tokens=juce::StringArray::fromTokens(tag.fromFirstOccurrenceOf("v",false,false),".-",{});
        bool official=(tokens.size()==3||tokens.size()==5)&&!tag.containsAnyOf("+/\\");
        for(int i=0;i<tokens.size()&&official;++i){
            if(i==3)official=tokens[i]=="alpha"||tokens[i]=="beta"||tokens[i]=="rc";
            else official=tokens[i].isNotEmpty()&&tokens[i].containsOnly(digits);
        }
        return runtimeAvailable()||(official&&source.length()==40&&source.containsOnly(hex)&&
            executableDirectory().getChildFile("ArSonMixAutoUpdate.ps1").existsAsFile()&&
            executableDirectory().getChildFile("UpdateVerifier/gh.exe").existsAsFile());
#else
        return runtimeAvailable();
#endif
    }
    void restoreStartup(){
        // The mixer services this from its 12 Hz control tick. Auto-restore
        // must neither poll the filesystem forever nor relaunch failed setup.
        if(startupRestoreRequested_)return;
        startupRestoreRequested_=true;
        if(!compiledIn())return;
        if(!workspace_.wantsStartupVisible()||canUseRuntime())workspace_.restoreStartup();
        else beginPreparation(Intent::restore);
    }
    void openYouTube(){
        startupRestoreRequested_=true; // explicit intent supersedes startup
        if(canUseRuntime()){
            stopPreparation();setPreparationStatus({});
            if(presentation_==Presentation::nativeMixer&&workspace_.hasRetainedPage())workspace_.showCurrentPage();
            else workspace_.openYouTube();
        }else beginPreparation(Intent::youtube);
    }
    void openShortcut(const juce::String& url){
        if(!armix::browser::isHttpAddress(url.toStdString()))return;
        startupRestoreRequested_=true;
        if(canUseRuntime()){
            stopPreparation();setPreparationStatus({});workspace_.openShortcut(url);
        }else{
            pendingShortcut_=url;beginPreparation(Intent::shortcut);
        }
    }
    void hideAndMute(){
        startupRestoreRequested_=true;stopPreparation();setPreparationStatus({});
        workspace_.hideAndMute();
    }
    void toggle(){
        // Resolve current visibility here; neither the label nor a missing
        // runtime file may turn the native ribbon toggle into a media command.
        startupRestoreRequested_=true;
        const bool requestAudio=presentation_!=Presentation::nativeMixer;
        if(workspace_.visible()||canUseRuntime()){
            stopPreparation();setPreparationStatus({});workspace_.toggle(requestAudio);
        }else if(worker_){stopPreparation();setPreparationStatus({});}
        else beginPreparation(Intent::toggle);
    }
    void close(){
        startupRestoreRequested_=true;
        stopPreparation();setPreparationStatus({});workspace_.close();if(onStateChanged)onStateChanged();
    }
    bool audioSessionActive()const noexcept{return workspace_.audioSessionActive();}
    void setMediaFeedback(std::function<void(const juce::String&)> fn){workspace_.setMediaFeedback(std::move(fn));}
    juce::String toggleMediaPlayback(){return workspace_.toggleMediaPlayback();}
    armix::browser::MediaTransportObservation mediaTransportState(){return workspace_.mediaTransportState();}
    std::optional<armix::browser::MediaTransportObservation> startRemoteMediaToggle(std::uint64_t context,std::uint64_t revision){return workspace_.startRemoteMediaToggle(context,revision);}
    bool canClose()const noexcept{return worker_!=nullptr||workspace_.canClose();}
    bool visible()const noexcept{return workspace_.visible();}
    using AdFilter=armix::native_mixer::NativeBrowserWorkspace::AdFilter;
    AdFilter adFilterStatus()noexcept{return workspace_.adFilterStatus();}
    using AdFilterAnswer=armix::native_mixer::NativeBrowserWorkspace::AdFilterAnswer;
    bool mayOfferAdFilter(){return workspace_.mayOfferAdFilter(installedFilterHint());}
    bool requestedAdFilter()const noexcept{return workspace_.requestedAdFilter();}
    AdFilterAnswer respondToAdFilterOffer(bool accepted){return workspace_.respondToAdFilterOffer(accepted,installedFilterHint());}
    void setRibbonMetrics(double navigationBottom,double commandsBottom,double zoom){
        // CSS pixels -> JUCE logical pixels. Windows DPI is applied by the
        // peer, not here. Ignore malformed or transient startup metrics.
        if(!(navigationBottom>=16&&navigationBottom<=72&&commandsBottom>navigationBottom&&
             commandsBottom<=160&&zoom>=.5&&zoom<=2.))return;
        const int ribbon=juce::roundToInt(commandsBottom*zoom);
        if(ribbon==ribbonBottom_&&zoom==ribbonZoom_)return;
        ribbonBottom_=ribbon;ribbonZoom_=zoom;
        resized();
        if(onStateChanged)onStateChanged();
    }
    void setBodyWorkspace(juce::Component* dlms,juce::Component* editor,
                          armix::editor::Geometry geometry,std::function<void(int)> drag,bool focusTuning=false){
        const bool changed=tuningFocus_!=focusTuning||embeddedView_.getComponent()!=dlms||editorView_.getComponent()!=editor||
            editorGeometry_.effective!=geometry.effective||editorGeometry_.editor!=geometry.editor||
            editorGeometry_.mixer!=geometry.mixer||editorGeometry_.splitter!=geometry.splitter;
        const auto detach=[](juce::Component* old,juce::Component* next){
            if(old&&old!=next)if(auto* parent=old->getParentComponent())parent->removeChildComponent(old);
        };
        detach(embeddedView_.getComponent(),dlms);
        detach(editorView_.getComponent(),editor);
        embeddedView_=dlms;editorView_=editor;editorGeometry_=geometry;editorSplitter_.drag=std::move(drag);
        tuningFocus_=focusTuning;
        if(changed)resized();
    }
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    void setRemoteWorkspaceActive(bool active){
        if(remoteWorkspaceActive_==active)return;
        remoteWorkspaceActive_=active;resized();
    }
#endif
    bool audioEditorFullFallback()const noexcept{return editorFullFallback_;}
    void resized()override{
        const auto area=getLocalBounds();
        preparationStatus_.setBounds(area.withSizeKeepingCentre(juce::jmin(area.getWidth(),416),24)
            .withY(juce::jmin(ribbonBottom_+6,area.getHeight())));
        using EP=armix::editor::Placement;
        auto* editor=editorView_.getComponent();
        const bool editorFull=editor&&editorGeometry_.effective==EP::full;
        const bool editorDock=editor&&!editorFull;
        editorFullFallback_=false;
        const auto base=workspace_.geometry(area);
        const int ribbon=juce::jlimit(0,area.getHeight(),ribbonBottom_);
        auto g=belowMixerRibbon(base,ribbon);
        const bool tuning=embeddedView_.getComponent()!=nullptr&&tuningFocus_;
        const bool remote=
#if defined(ARMIX_ARSONLINK_LAN_DEV)
            remoteWorkspaceActive_;
#else
            false;
#endif
        workspace_.setTuningOcclusion(tuning||remote);
        if(tuning||remote){
            // Suppress presentation only. Preserve playback, URL and dock preference.
            g={};g.mixer={0,0,area.getWidth(),area.getHeight()};
            workspace_.suspendDockPresentation();
        }
        if(editor){
            g={};g.mixer={0,0,area.getWidth(),area.getHeight()};
            if(editorDock){
                const auto b=[](armix::editor::Rect r){return Bounds{r.x,r.y,r.w,r.h};};
                g.browser=b(editorGeometry_.editor);g.splitter=b(editorGeometry_.splitter);g.mixer=b(editorGeometry_.mixer);
            }
            workspace_.suspendDockPresentation(); // view-only; preserve browser PCM and preference
        }
        const auto dock=dockedBody(g);
        if(presentation_==Presentation::nativeMixer){
            mixer_.setBounds(area);
            // DLMS takes only the mixer pane. Record keeps its own dock/full
            // policy. Do not stop or reload the Browser when switching bodies.
            auto* const bodyView=editor?editor:embeddedView_.getComponent();
            const auto pane=nativePaneBelowRibbon(g.mixer,ribbon);
            const juce::Rectangle<int> mixerBody{pane.x,pane.y,pane.w,pane.h};
            if(!editor&&!tuning&&!remote)workspace_.place(area,g);
            const auto m=editorFull?armix::browser::Bounds{0,ribbon,area.getWidth(),area.getHeight()-ribbon}:g.mixer;
            if(onNativeMixerBody)onNativeMixerBody({m.x,m.y,m.w,m.h});
            if(bodyView){
                const auto b=editorGeometry_.editor;
                const auto bounds=editorDock?juce::Rectangle<int>(b.x,b.y,b.w,b.h):mixerBody;
                if(bodyView->getParentComponent()!=&mixer_)mixer_.addChildComponent(bodyView);
                bodyView->setBounds(bounds);bodyView->setVisible(true);bodyView->toFront(false);
            }
            if(editorDock){
                const auto split=editorGeometry_.splitter;
                if(editorSplitter_.getParentComponent()!=&mixer_)mixer_.addChildComponent(editorSplitter_);
                editorSplitter_.setBounds(split.x,split.y,split.w,split.h);editorSplitter_.origin=split.x;
                editorSplitter_.setVisible(true);editorSplitter_.toFront(false);
            }else editorSplitter_.setVisible(false);
            return;
        }
        auto* bodyView=editor?editor:embeddedView_.getComponent();
        auto body=area.withTrimmedTop(ribbon);
        juce::Component* pane=nullptr;
        bool bodyPeer=false;
        auto present=g;
#if defined(_WIN32)
        dockHandle_=nullptr;bodyHandle_=nullptr;
        dockPixels_={};bodyPixels_={};
        if(auto* peer=getPeer()){
            const auto parent=static_cast<HWND>(peer->getNativeHandle());
            if(parent){
                if(!mixerPlane_.isOnDesktop())mixerPlane_.addToDesktop(0,parent);
                auto* mp=mixerPlane_.getPeer();
                const auto mixerWindow=mp?static_cast<HWND>(mp->getNativeHandle()):nullptr;
                if(mixerWindow&&mixerWindow!=parent&&GetParent(mixerWindow)==parent){
                    const auto origin=peer->getComponent().getLocalPoint(this,juce::Point<int>{});
                    const auto dpi=peer->getPlatformScaleFactor();
                    const auto px=[dpi](int v){return juce::roundToInt(v*dpi);};
                    // Own the HWND that hosts WebView2. No Chromium child class
                    // discovery, CSS z-index tricks, or per-editor native z-order.
                    const auto position=[&](HWND hwnd,HWND after,juce::Rectangle<int> r,UINT flags){
                        const int x=origin.x+r.getX(),y=origin.y+r.getY();
                        return SetWindowPos(hwnd,after,px(x),px(y),px(x+r.getWidth())-px(x),px(y+r.getHeight())-px(y),
                                            SWP_NOACTIVATE|SWP_NOOWNERZORDER|flags)!=FALSE;
                    };
                    const auto pixels=[&](juce::Rectangle<int> r){
                        const int x=origin.x+r.getX(),y=origin.y+r.getY();
                        return juce::Rectangle<int>{px(x)-px(origin.x),px(y)-px(origin.y),
                           px(x+r.getWidth())-px(x),px(y+r.getHeight())-px(y)};
                    };
                    position(mixerWindow,nullptr,area,SWP_NOZORDER);
                    mixerPlane_.setVisible(true);
                    mixer_.setBounds(mixerPlane_.getLocalBounds());
                    dockDpi_=dpi;
                    if(!editor&&dock.w>0&&dock.h>0){
                        const juce::Rectangle<int> dockBounds(dock.x,dock.y,dock.w,dock.h);
                        if(!dockPane_.isOnDesktop()){
                            dockPane_.setBounds(dockBounds);
                            dockPane_.addToDesktop(0,parent);
                        }
                        auto* dp=dockPane_.getPeer();
                        const auto dockWindow=dp?static_cast<HWND>(dp->getNativeHandle()):nullptr;
                        if(dockWindow&&dockWindow!=parent&&GetParent(dockWindow)==parent&&
                           position(dockWindow,HWND_TOP,dockBounds,0)){
                            dockHandle_=dockWindow;dockPixels_=pixels(dockBounds);pane=&dockPane_;
                        }
                    }
                    if(embeddedView_&&pane)body={g.mixer.x,ribbon,g.mixer.w,std::max(0,area.getHeight()-ribbon)};
                    if(editorDock){
                        const juce::Rectangle<int> edit(dock.x,dock.y,dock.w,dock.h);
                        const auto split=editorGeometry_.splitter;
                        body=edit.getUnion({split.x,split.y,split.w,split.h});
                    }
                    if(bodyView&&!body.isEmpty()){
                        if(!bodyPane_.isOnDesktop()){
                            bodyPane_.setBounds(body);
                            bodyPane_.addToDesktop(0,parent);
                            if(auto* native=bodyPane_.getPeer()){
                                const auto software=native->getAvailableRenderingEngines().indexOf("Software Renderer");
                                if(software>=0)native->setCurrentRenderingEngine(software);
                            }
                        }
                        auto* bp=bodyPane_.getPeer();
                        const auto hwnd=bp?static_cast<HWND>(bp->getNativeHandle()):nullptr;
                        if(hwnd&&hwnd!=parent&&GetParent(hwnd)==parent&&position(hwnd,HWND_TOP,body,0)){
                            bp->handleMovedOrResized(); // synchronize JUCE's logical client before exposure
                            if(bodyView->getParentComponent()!=&bodyPane_)bodyPane_.addChildComponent(bodyView);
                            if(editorDock){
                                const auto b=editorGeometry_.editor;
                                bodyView->setBounds(b.x-body.getX(),b.y-body.getY(),b.w,b.h);
                            }else bodyView->setBounds(bodyPane_.getLocalBounds());
                            bodyView->setVisible(true);
                            bodyPeer=!bodyView->getLocalBounds().isEmpty();
                            if(bodyPeer){bodyHandle_=hwnd;bodyPixels_=pixels(body);}
                        }
                    }
                    if(!applyChildRegions()){
                        lastOcclusionValid_=false;
                        // Keep workspaces and audio usable if region creation fails.
                        // These handles refer only to our sibling children, never WebView2.
                        if(bodyHandle_)SetWindowRgn(bodyHandle_,nullptr,TRUE);
                    }
                }
            }
        }
#endif
        if(editorDock&&!bodyPeer){editorFullFallback_=true;body=area.withTrimmedTop(ribbon);}
        if(!mixerPlane_.isOnDesktop()){
            mixerPlane_.setBounds(area);mixer_.setBounds(area);
        }
        bodyPane_.setVisible(bodyPeer);
        // Keep the Browser's peer, renderer, bounds and audio stable when only the body view changes.
        if(!pane&&dock.w>0&&dock.h>0){present.floating=true;present.browser={};present.splitter={};}
        if(!editor&&!tuning)workspace_.place(area,present,pane);
        if(editorDock&&bodyPeer){
            const auto s=editorGeometry_.splitter;
            if(editorSplitter_.getParentComponent()!=&bodyPane_)bodyPane_.addChildComponent(editorSplitter_);
            editorSplitter_.setBounds(s.x-body.getX(),s.y-body.getY(),s.w,s.h);editorSplitter_.origin=s.x;
            editorSplitter_.setVisible(true);editorSplitter_.toFront(false);
        }else editorSplitter_.setVisible(false);
        if(bodyView&&!bodyPeer){
            // No separate native child (non-Windows/peer not ready): leave the
            // complete web ribbon mounted, and only cover the body.
            if(bodyView->getParentComponent()!=&mixerPlane_)mixerPlane_.addChildComponent(bodyView);
            bodyView->setBounds(body);bodyView->setVisible(true);
        }
        if(dockPane_.isVisible()!=(pane!=nullptr)){
            dockPane_.setVisible(pane!=nullptr);
            if(!editor)workspace_.syncDockPresentation();
        }
        const auto m=g.mixer;
        const bool sideBySide=pane!=nullptr||(editorDock&&bodyPeer);
        const int width=sideBySide?m.w:0,left=sideBySide?m.x:0;
        if(width!=dockWidth_||left!=dockLeft_){
            dockWidth_=width;dockLeft_=left;
            if(onStateChanged)onStateChanged();
        }
    }
    void parentHierarchyChanged()override{resized();}
    void moved()override{resized();}
private:
#if defined(_WIN32)
    bool browserForegroundOccluded()const noexcept{return mixerModalActive_||!foregroundCss_.empty();}
    bool applyChildRegions(){
        std::vector<juce::Rectangle<int>> foreground;
        const bool mixerModal=mixerModalActive_;
        const bool browserOccluded=browserForegroundOccluded();
        if(!mixerModal&&bodyHandle_){
            foreground.reserve(foregroundCss_.size());
            const auto scale=float(dockDpi_*ribbonZoom_);
            for(const auto r:foregroundCss_)foreground.push_back((r*scale).getSmallestIntegerContainer());
        }
        if(lastOcclusionValid_&&lastDockHandle_==dockHandle_&&lastBodyHandle_==bodyHandle_
           &&lastDockPixels_==dockPixels_&&lastBodyPixels_==bodyPixels_
           &&lastModal_==mixerModal&&lastForeground_==foreground&&lastBrowserOccluded_==browserOccluded)return true;

        // The mixer WebView is a full rectangular sibling at all times.
        // Only subtract inline popup shapes from native DLMS/Record. The
        // entire Browser disappears during an inline popup, not just its overlap.
        if((!lastOcclusionValid_||lastDockHandle_!=dockHandle_||lastBrowserOccluded_!=browserOccluded)&&
           !armix::native_mixer::setBrowserPeerOccluded(dockHandle_,browserOccluded))return false;
        const auto clipChild=[&](HWND hwnd,juce::Rectangle<int> bounds){
            if(!hwnd)return true;
            const auto make=[](juce::Rectangle<int> r){return CreateRectRgn(r.getX(),r.getY(),r.getRight(),r.getBottom());};
            if(!mixerModal&&std::none_of(foreground.begin(),foreground.end(),
                  [bounds](auto r){return r.intersects(bounds);}))
                return SetWindowRgn(hwnd,nullptr,TRUE)!=FALSE;
            const auto region=make(mixerModal?juce::Rectangle<int>{}:bounds.withZeroOrigin());
            if(!region)return false;
            bool ok=true;
            for(const auto r:foreground){
                const auto cut=r.getIntersection(bounds).translated(-bounds.getX(),-bounds.getY());
                if(cut.isEmpty())continue;
                const auto part=make(cut);
                if(!part){ok=false;break;}
                ok=CombineRgn(region,region,part,RGN_DIFF)!=ERROR;
                DeleteObject(part);
                if(!ok)break;
            }
            if(ok&&SetWindowRgn(hwnd,region,TRUE))return true;
            DeleteObject(region);
            return false;
        };
        if(!clipChild(bodyHandle_,bodyPixels_))return false;
        lastDockHandle_=dockHandle_;lastBodyHandle_=bodyHandle_;
        lastDockPixels_=dockPixels_;lastBodyPixels_=bodyPixels_;
        lastModal_=mixerModal;lastBrowserOccluded_=browserOccluded;lastForeground_=std::move(foreground);lastOcclusionValid_=true;
        return true;
    }
    HWND dockHandle_{},lastDockHandle_{},bodyHandle_{},lastBodyHandle_{};
    juce::Rectangle<int> dockPixels_,bodyPixels_,lastDockPixels_,lastBodyPixels_;
    double dockDpi_=1.;
    std::vector<juce::Rectangle<int>> lastForeground_;
    bool lastModal_=false,lastBrowserOccluded_=false,lastOcclusionValid_=false;
#endif
    class DockPane final : public juce::Component {
        void paint(juce::Graphics& g)override{g.fillAll(juce::Colour(0xff151c21));}
    };
    class EditorSplitter final:public juce::Component{
    public:
        EditorSplitter(){setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);}
        void paint(juce::Graphics& g)override{g.fillAll(juce::Colour(0xff242c31));g.setColour(juce::Colour(0xff59686c));g.drawVerticalLine(getWidth()/2,8.f,float(std::max(8,getHeight()-8)));}
        void mouseDown(const juce::MouseEvent&)override{start=origin;}
        void mouseDrag(const juce::MouseEvent& e)override{const auto callback=drag;if(callback)callback(start+e.getDistanceFromDragStartX());}
        std::function<void(int)> drag;int origin{},start{};
    };
    enum class Intent {restore,toggle,youtube,shortcut};
    static juce::File executableDirectory(){
        return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    }
    static bool completeRuntime(const juce::File& root){
        return armix::native_mixer::browserRuntimeFilesPresent(root);
    }
    bool canUseRuntime() const {
        return preparedRoot_!=juce::File{}?completeRuntime(preparedRoot_):runtimeAvailable();
    }
    bool installedRuntimeIncomplete()const{
        if(preparedRoot_!=juce::File{})return !completeRuntime(preparedRoot_);
        const auto root=executableDirectory().getChildFile("BrowserRuntime");
        if(completeRuntime(root))return false;
        if(root.exists())return true; // partially missing bundled installation
        // A verified bundled installation with a wholly missing runtime is
        // also a damaged installation. Never silently prepare another copy.
        const auto proof=executableDirectory().getChildFile("BUILD_PROVENANCE.json");
        if(!proof.existsAsFile()||proof.getSize()<1||proof.getSize()>4*1024*1024)return false;
        const auto metadata=juce::JSON::parse(proof.loadFileAsString());
        return metadata.getProperty("browserRuntimeDelivery",{}).toString()=="VERIFIED";
    }
    bool installedFilterHint(){
        if(!filterInstallHint_){
            const auto root=executableDirectory().getChildFile("BrowserRuntime");
            filterInstallHint_=completeRuntime(root)&&root.getChildFile("AD-FILTER-NOTICES.txt").existsAsFile();
        }
        return *filterInstallHint_;
    }
    void setPreparationStatus(const juce::String& message){
        preparationStatus_.setText(message,juce::dontSendNotification);
        preparationStatus_.setVisible(message.isNotEmpty());
        if(message.isNotEmpty())preparationStatus_.toFront(false);
        if(onStateChanged)onStateChanged();
    }
    void beginPreparation(Intent intent){
#if defined(_WIN32) && defined(ARMIX_BUILD_SOURCE_SHA)
        pending_=intent;
        if(installedRuntimeIncomplete()){
            stopPreparation();
            workspace_.showLocalLanding("BrowserRuntime files missing or incomplete. Mixer audio remains available.");
            setPreparationStatus({});
            return; // do not repair a partial installation or bypass security software
        }
        if(!featureAvailable()){
            if(intent!=Intent::restore){
                workspace_.showLocalLanding("BrowserRuntime is missing. Install the companion, then retry.");
                setPreparationStatus({});
            }
            return;
        }
        if(worker_)return;
        const auto shell=juce::File::getSpecialLocation(juce::File::windowsSystemDirectory)
            .getChildFile("WindowsPowerShell/v1.0/powershell.exe");
        const auto script=executableDirectory().getChildFile("ArSonMixAutoUpdate.ps1");
        const juce::StringArray args{shell.getFullPathName(),"-NoLogo","-NoProfile","-NonInteractive",
            "-ExecutionPolicy","Bypass","-WindowStyle","Hidden","-File",script.getFullPathName(),
            "-PrepareBrowserComponent","-BrowserReleaseTag","v" JUCE_APPLICATION_VERSION_STRING,
            "-BrowserSourceCommit",ARMIX_BUILD_SOURCE_SHA};
        auto worker=std::make_unique<juce::ChildProcess>();
        if(!shell.existsAsFile()||!worker->start(args,juce::ChildProcess::wantStdOut)){
            setPreparationStatus("Browser setup could not start. Open Browser to retry.");return;
        }
        worker_=std::move(worker);
        started_=juce::Time::getMillisecondCounter();
        workspace_.showLocalLanding("Preparing Browser");
        setPreparationStatus({});
        startTimer(150);
#else
        juce::ignoreUnused(intent);
#endif
    }
    void stopPreparation(){
        stopTimer();
        if(worker_){if(worker_->isRunning())worker_->kill();worker_.reset();}
    }
    void timerCallback() override{
#if defined(_WIN32) && defined(ARMIX_BUILD_SOURCE_SHA)
        if(!worker_){stopTimer();return;}
        if(worker_->isRunning()){
            if(juce::Time::getMillisecondCounter()-started_<15u*60u*1000u)return;
            stopPreparation();workspace_.showLocalLanding("Browser component setup timed out. Reopen Browser to retry.");return;
        }
        stopTimer();
        // Only a digest crosses the child pipe. Derive the path locally
        // (including non-ASCII Windows profile names), never from worker text.
        const auto digest=worker_->readAllProcessOutput().trim();
        const auto success=worker_->getExitCode()==0;
        worker_.reset();
        const auto user=juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA",{});
        if(success&&user.isNotEmpty()&&juce::File::isAbsolutePath(user)&&
           digest.length()==64&&digest.containsOnly("0123456789abcdef")){
            const auto root=juce::File(user).getChildFile("ArSonMix/BrowserComponents/" ARMIX_BUILD_SOURCE_SHA)
                .getChildFile(digest).getChildFile("BrowserRuntime");
            if(completeRuntime(root)){
                workspace_.setVerifiedRuntimeRoot(root);preparedRoot_=root;
                filterInstallHint_=root.getChildFile("AD-FILTER-NOTICES.txt").existsAsFile();
                setPreparationStatus({});
                if(pending_==Intent::restore)workspace_.restoreStartup();
                else if(pending_==Intent::youtube)workspace_.openYouTube();
                else if(pending_==Intent::shortcut)workspace_.openShortcut(pendingShortcut_);
                else workspace_.showPreparedPage(presentation_!=Presentation::nativeMixer);
                return;
            }
        }
        workspace_.showLocalLanding("Browser setup incomplete. Reopen Browser to retry.");
#endif
    }
    juce::Label preparationStatus_;
    std::unique_ptr<juce::ChildProcess> worker_;
    juce::uint32 started_{};
    Intent pending_=Intent::restore;
    juce::String pendingShortcut_;
    juce::File preparedRoot_;
    bool startupRestoreRequested_{};
    std::optional<bool> filterInstallHint_;
    juce::Component& mixer_;
#if defined(ARMIX_ARSONLINK_LAN_DEV)
    bool remoteWorkspaceActive_=false;
#endif
    const Presentation presentation_;
    juce::Component mixerPlane_;
    DockPane dockPane_,bodyPane_;
    armix::native_mixer::NativeBrowserWorkspace workspace_;
    bool tuningFocus_{};
    juce::Component::SafePointer<juce::Component> embeddedView_;
    juce::Component::SafePointer<juce::Component> editorView_;
    armix::editor::Geometry editorGeometry_;
    EditorSplitter editorSplitter_;bool editorFullFallback_{};
    bool mixerModalActive_=false;
    std::vector<juce::Rectangle<float>> foregroundCss_;
    int ribbonBottom_=76,dockWidth_=0,dockLeft_=0;
    double ribbonZoom_=1.;
};
}
