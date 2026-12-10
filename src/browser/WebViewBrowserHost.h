// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBrowserWorkspace.h"
#include "../../engine/audio_editor/WorkspacePlacement.h"


namespace armix::browser {
// Presentation adapter only. The one existing WebView retains DOM/PCM
// authority. The shared BrowserWorkspace owns docking and process lifetime.
class WebViewBrowserHost final : public juce::Component,private juce::Timer {
public:
    WebViewBrowserHost(juce::Component& mixer,BrowserEngineIngress& ingress,juce::File settings)
        : mixer_(mixer),workspace_(*this,settings.getChildFile("browser-workspace.json")){
        mixerPlane_.setOpaque(true);
        addAndMakeVisible(mixerPlane_);
        mixerPlane_.addAndMakeVisible(mixer_);
        dockPane_.setOpaque(true);
        bodyPane_.setOpaque(true);
        preparationStatus_.setColour(juce::Label::backgroundColourId,juce::Colour(0xff152126));
        preparationStatus_.setColour(juce::Label::textColourId,juce::Colour(0xffd2e8ed));
        preparationStatus_.setJustificationType(juce::Justification::centred);
        preparationStatus_.setInterceptsMouseClicks(false,false);
        addChildComponent(preparationStatus_);
        workspace_.configure(ingress,settings.getChildFile("ArSonBrowser"));
        workspace_.onLayoutChanged=[this]{resized();if(onStateChanged)onStateChanged();};
        workspace_.onAudioPrepare=[this]{if(onAudioPrepare)onAudioPrepare();};
        workspace_.onAudioRequested=[this]{if(onAudioRequested)onAudioRequested();};
        workspace_.onAudioCancelled=[this]{if(onAudioCancelled)onAudioCancelled();};
    }
    ~WebViewBrowserHost() override{
        stopPreparation();
        workspace_.onLayoutChanged={};workspace_.onAudioPrepare={};workspace_.onAudioRequested={};workspace_.onAudioCancelled={};
        workspace_.stopForShutdown();
        mixerPlane_.removeChildComponent(&mixer_);
    }
    std::function<void()> onStateChanged,onAudioPrepare,onAudioRequested,onAudioCancelled;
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
        // Movement changes only the foreground region, not DOM sizes or CEF state.
        if(dockedMixerHandle_&& !applyShellRegions())resized();
#endif
    }
    double dockBodyWidth()const noexcept{return dockWidth_/ribbonZoom_;}
    double dockBodyLeft()const noexcept{return dockLeft_/ribbonZoom_;}
    static bool runtimeAvailable(){return completeRuntime(executableDirectory().getChildFile("BrowserRuntime"));}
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
        if(canUseRuntime()||!workspace_.wantsStartupVisible())workspace_.restoreStartup();
        else beginPreparation(Intent::restore);
    }
    void openYouTube(){
        if(canUseRuntime())workspace_.openYouTube();
        else beginPreparation(Intent::youtube);
    }
    void toggle(){
        if(canUseRuntime())workspace_.toggle();
        else if(worker_){stopPreparation();setPreparationStatus({});}
        else beginPreparation(Intent::toggle);
    }
    void close(){stopPreparation();setPreparationStatus({});workspace_.close();if(onStateChanged)onStateChanged();}
    bool audioSessionActive()const noexcept{return workspace_.audioSessionActive();}
    bool canClose()const noexcept{return worker_!=nullptr||workspace_.canClose();}
    bool visible()const noexcept{return workspace_.visible();}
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
                          armix::editor::Geometry geometry,std::function<void(int)> drag){
        const bool changed=embeddedView_.getComponent()!=dlms||editorView_.getComponent()!=editor||
            editorGeometry_.effective!=geometry.effective||editorGeometry_.editor!=geometry.editor||
            editorGeometry_.mixer!=geometry.mixer||editorGeometry_.splitter!=geometry.splitter;
        const auto detach=[](juce::Component* old,juce::Component* next){
            if(old&&old!=next)if(auto* parent=old->getParentComponent())parent->removeChildComponent(old);
        };
        detach(embeddedView_.getComponent(),dlms);
        detach(editorView_.getComponent(),editor);
        embeddedView_=dlms;editorView_=editor;editorGeometry_=geometry;editorSplitter_.drag=std::move(drag);
        if(changed)resized();
    }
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
        if(editor){
            g={};g.mixer={0,0,area.getWidth(),area.getHeight()};
            if(editorDock){
                const auto b=[](armix::editor::Rect r){return Bounds{r.x,r.y,r.w,r.h};};
                g.browser=b(editorGeometry_.editor);g.splitter=b(editorGeometry_.splitter);g.mixer=b(editorGeometry_.mixer);
            }
            workspace_.suspendDockPresentation(); // view-only; preserve browser PCM and preference
        }
        const auto dock=dockedBody(g);
        auto* bodyView=editor?editor:embeddedView_.getComponent();
        auto body=area.withTrimmedTop(ribbon);
        juce::Component* pane=nullptr;
        bool bodyPeer=false;
        auto present=g;
#if defined(_WIN32)
        if(auto* peer=getPeer()){
            const auto parent=static_cast<HWND>(peer->getNativeHandle());
            if(parent){
                if(!mixerPlane_.isOnDesktop())mixerPlane_.addToDesktop(0,parent);
                auto* mp=mixerPlane_.getPeer();
                const auto foreground=mp?static_cast<HWND>(mp->getNativeHandle()):nullptr;
                if(foreground&&foreground!=parent&&GetParent(foreground)==parent){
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
                    position(foreground,nullptr,area,SWP_NOZORDER);
                    mixerPlane_.setVisible(true);
                    mixer_.setBounds(mixerPlane_.getLocalBounds());
                    dockDpi_=dpi;windowPixels_=pixels(area);dockPixels_={};bodyPixels_={};
                    if(!editor&&dock.w>0&&dock.h>0){
                        if(!dockPane_.isOnDesktop())dockPane_.addToDesktop(0,parent);
                        auto* dp=dockPane_.getPeer();
                        const auto background=dp?static_cast<HWND>(dp->getNativeHandle()):nullptr;
                        const juce::Rectangle<int> dockBounds(dock.x,dock.y,dock.w,dock.h);
                        if(background&&background!=parent&&GetParent(background)==parent&&
                           position(background,foreground,dockBounds,0)){
                            dockPixels_=pixels(dockBounds);pane=&dockPane_;
                        }
                    }
                    if(embeddedView_&&pane)body={g.mixer.x,ribbon,g.mixer.w,std::max(0,area.getHeight()-ribbon)};
                    if(editorDock){
                        const juce::Rectangle<int> edit(dock.x,dock.y,dock.w,dock.h);
                        const auto split=editorGeometry_.splitter;
                        body=edit.getUnion({split.x,split.y,split.w,split.h});
                    }
                    bodyHandle_=nullptr;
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
                    if(!dockPixels_.isEmpty()||bodyHandle_||dockedMixerHandle_){
                        dockedMixerHandle_=foreground;
                        if(!applyShellRegions()){
                            // A failed region call must not leave the view under an old WebView hole.
                            lastOcclusionValid_=false;
                            SetWindowRgn(foreground,nullptr,TRUE);
                            if(bodyHandle_)SetWindowRgn(bodyHandle_,nullptr,TRUE);
                            pane=nullptr;
                        }
                    }
                    if(!pane&&!bodyPeer)dockedMixerHandle_=nullptr;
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
        if(!editor)workspace_.place(area,present,pane);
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
    bool applyShellRegions(){
        if(!dockedMixerHandle_||windowPixels_.isEmpty())return false;
        std::vector<juce::Rectangle<int>> foreground;
        const bool mixerModal=mixerModalActive_;
        if(!mixerModal){
            foreground.reserve(foregroundCss_.size());
            const auto scale=float(dockDpi_*ribbonZoom_);
            for(const auto r:foregroundCss_)
                foreground.push_back((r*scale).getSmallestIntegerContainer());
        }
        if(lastOcclusionValid_&&lastMixerHandle_==dockedMixerHandle_&&lastBodyHandle_==bodyHandle_
           &&lastWindowPixels_==windowPixels_&&lastDockPixels_==dockPixels_&&lastBodyPixels_==bodyPixels_
           &&lastModal_==mixerModal&&lastForeground_==foreground)return true;

        const auto make=[](juce::Rectangle<int> r){return CreateRectRgn(r.getX(),r.getY(),r.getRight(),r.getBottom());};
        const auto combine=[&](HRGN region,juce::Rectangle<int> r,int mode){
            if(r.isEmpty())return true;
            const auto part=make(r);if(!part)return false;
            const bool ok=CombineRgn(region,region,part,mode)!=ERROR;
            DeleteObject(part);return ok;
        };
        const auto apply=[](HWND hwnd,HRGN region,bool valid){
            if(valid&&SetWindowRgn(hwnd,region,TRUE))return true;
            if(region)DeleteObject(region);
            return false;
        };
        // Keep WebView2 fully rendered where native workspaces sit; only
        // the separately hosted Browser still needs a WebView dock cutout.
        if(mixerModal||dockPixels_.isEmpty()){
            if((!lastOcclusionValid_||!lastDockPixels_.isEmpty()||lastMixerHandle_!=dockedMixerHandle_)
               && !SetWindowRgn(dockedMixerHandle_,nullptr,TRUE))return false;
        }else{
            const auto region=make(windowPixels_);
            bool ok=region&&combine(region,dockPixels_,RGN_DIFF);
            for(const auto r:foreground)if(ok)ok=combine(region,r.getIntersection(dockPixels_),RGN_OR);
            if(!apply(dockedMixerHandle_,region,ok))return false;
        }
        if(bodyHandle_){
            const auto local=bodyPixels_.withZeroOrigin();
            const auto region=make(mixerModal?juce::Rectangle<int>{}:local);
            bool ok=region!=nullptr;
            for(const auto r:foreground)if(ok)ok=combine(region,
                r.getIntersection(bodyPixels_).translated(-bodyPixels_.getX(),-bodyPixels_.getY()),RGN_DIFF);
            if(!apply(bodyHandle_,region,ok))return false;
        }
        lastMixerHandle_=dockedMixerHandle_;lastBodyHandle_=bodyHandle_;
        lastWindowPixels_=windowPixels_;lastDockPixels_=dockPixels_;lastBodyPixels_=bodyPixels_;
        lastModal_=mixerModal;lastForeground_=std::move(foreground);lastOcclusionValid_=true;
        return true;
    }
    HWND dockedMixerHandle_{},lastMixerHandle_{},bodyHandle_{},lastBodyHandle_{};
    juce::Rectangle<int> dockPixels_,bodyPixels_,windowPixels_,lastDockPixels_,lastBodyPixels_,lastWindowPixels_;
    double dockDpi_=1.;
    std::vector<juce::Rectangle<int>> lastForeground_;
    bool lastModal_=false,lastOcclusionValid_=false;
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
    enum class Intent {restore,toggle,youtube};
    static juce::File executableDirectory(){
        return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    }
    static bool completeRuntime(const juce::File& root){
        return root.getChildFile("ArSonBrowser.exe").existsAsFile()&&
               root.getChildFile("ArSonBrowser.dll").existsAsFile()&&root.getChildFile("libcef.dll").existsAsFile();
    }
    bool canUseRuntime() const {return prepared_||runtimeAvailable();}
    void setPreparationStatus(const juce::String& message){
        preparationStatus_.setText(message,juce::dontSendNotification);
        preparationStatus_.setVisible(message.isNotEmpty());
        if(message.isNotEmpty())preparationStatus_.toFront(false);
        if(onStateChanged)onStateChanged();
    }
    void beginPreparation(Intent intent){
#if defined(_WIN32) && defined(ARMIX_BUILD_SOURCE_SHA)
        if(!featureAvailable())return;
        pending_=intent;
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
        setPreparationStatus("Preparing Browser. Mixer audio stays active.");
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
            stopPreparation();setPreparationStatus("Browser setup timed out. Open Browser to retry.");return;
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
                workspace_.setVerifiedRuntimeRoot(root);prepared_=true;
                setPreparationStatus({});
                if(pending_==Intent::restore)workspace_.restoreStartup();
                else if(pending_==Intent::youtube)workspace_.openYouTube();
                else workspace_.toggle();
                return;
            }
        }
        setPreparationStatus("Browser setup incomplete. Open Browser to retry.");
#endif
    }
    juce::Label preparationStatus_;
    std::unique_ptr<juce::ChildProcess> worker_;
    juce::uint32 started_{};
    Intent pending_=Intent::restore;
    bool prepared_{};
    juce::Component& mixer_;
    juce::Component mixerPlane_;
    DockPane dockPane_,bodyPane_;
    armix::native_mixer::NativeBrowserWorkspace workspace_;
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
