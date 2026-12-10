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
        if(dockedMixerHandle_&& !applyMixerRegion())resized();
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
    void setEmbeddedWorkspace(juce::Component* view,int ribbon){
        if(embeddedView_.getComponent()==view&&embeddedRibbon_==ribbon)return;
        if(embeddedView_.getComponent()!=view){
            if(auto* old=embeddedView_.getComponent())mixerPlane_.removeChildComponent(old);
            embeddedView_=view;
            if(view)mixerPlane_.addChildComponent(view);
        }
        embeddedRibbon_=ribbon; // zoom updates must not reparent the focused editor
        resized();
    }
    void setAudioEditorWorkspace(juce::Component* view,armix::editor::Geometry geometry,int navigation,
                                 std::function<void(int)> drag){
        const bool changed=editorView_.getComponent()!=view||editorGeometry_.effective!=geometry.effective||
            editorGeometry_.editor!=geometry.editor||editorGeometry_.mixer!=geometry.mixer||
            editorGeometry_.splitter!=geometry.splitter||editorNavigation_!=navigation;
        if(editorView_.getComponent()!=view){
            if(auto* old=editorView_.getComponent()){
                if(old->getParentComponent()==&mixerPlane_)mixerPlane_.removeChildComponent(old);
                if(old->getParentComponent()==&dockPane_)dockPane_.removeChildComponent(old);
            }
            editorView_=view;
        }
        editorGeometry_=geometry;editorNavigation_=navigation;editorSplitter_.drag=std::move(drag);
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
        const int ribbon=editorFull?editorNavigation_:embeddedView_!=nullptr?embeddedRibbon_:ribbonBottom_;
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
        juce::Component* pane=nullptr;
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
                    SetWindowPos(foreground,nullptr,px(origin.x),px(origin.y),
                        px(origin.x+area.getWidth())-px(origin.x),px(origin.y+area.getHeight())-px(origin.y),
                        SWP_NOACTIVATE|SWP_NOZORDER);
                    mixerPlane_.setVisible(true);
                    mixer_.setBounds((embeddedView_!=nullptr||editorFull)?mixerPlane_.getLocalBounds().withHeight(juce::jlimit(0,area.getHeight(),ribbon)):mixerPlane_.getLocalBounds());
                    if(dock.w>0&&dock.h>0){
                        if(!dockPane_.isOnDesktop())dockPane_.addToDesktop(0,parent);
                        auto* dp=dockPane_.getPeer();
                        const auto background=dp?static_cast<HWND>(dp->getNativeHandle()):nullptr;
                        const int x=origin.x+dock.x,y=origin.y+dock.y;
                        // Explicitly insert behind the Mixer peer. The foreground
                        // HWND admits only shell/mixer + registered popup regions.
                        if(background&&background!=parent&&GetParent(background)==parent&&
                           SetWindowPos(background,foreground,px(x),px(y),px(x+dock.w)-px(x),
                                        px(y+dock.h)-px(y),SWP_NOACTIVATE)){
                            dockedMixerHandle_=foreground;dockPixels_={px(x)-px(origin.x),px(y)-px(origin.y),
                                px(x+dock.w)-px(x),px(y+dock.h)-px(y)};
                            windowPixels_={0,0,px(origin.x+area.getWidth())-px(origin.x),
                                px(origin.y+area.getHeight())-px(origin.y)};
                            dockDpi_=dpi;
                            if(applyMixerRegion())pane=&dockPane_;
                        }
                    }
                    if(!pane&&dockedMixerHandle_){
                        SetWindowRgn(dockedMixerHandle_,nullptr,TRUE);
                        dockedMixerHandle_=nullptr;lastOcclusionValid_=false;
                    }
                }
            }
        }
#endif
        if(!mixerPlane_.isOnDesktop()){
            mixerPlane_.setBounds(area);
            mixer_.setBounds((embeddedView_!=nullptr||editorFull)?mixerPlane_.getLocalBounds().withHeight(juce::jlimit(0,area.getHeight(),ribbon)):mixerPlane_.getLocalBounds());
        }
        // Foreground ownership failure must not regress to a dock HWND on top
        // of popup controls. The existing owned floating presentation still works.
        if(!pane&&dock.w>0&&dock.h>0){present.floating=true;present.browser={};present.splitter={};}
        if(!editor)workspace_.place(area,present,pane);
        if(editor){
            const bool docked=editorDock&&pane;
            auto& target=docked?static_cast<juce::Component&>(dockPane_):mixerPlane_;
            if(editor->getParentComponent()!=&target)target.addChildComponent(editor);
            if(docked){
                const auto b=editorGeometry_.editor;
                editor->setBounds(b.x-dock.x,b.y-dock.y,b.w,b.h);
                if(editorSplitter_.getParentComponent()!=&dockPane_)dockPane_.addChildComponent(editorSplitter_);
                const auto s=editorGeometry_.splitter;
                editorSplitter_.setBounds(s.x-dock.x,s.y-dock.y,s.w,s.h);editorSplitter_.origin=s.x;
                editorSplitter_.setVisible(true);editorSplitter_.toFront(false);
            }else{
                editorFullFallback_=editorDock;
                mixer_.setBounds(mixerPlane_.getLocalBounds().withHeight(juce::jlimit(0,area.getHeight(),editorNavigation_)));
                editor->setBounds(mixerPlane_.getLocalBounds().withTrimmedTop(editorNavigation_));
                editorSplitter_.setVisible(false);
            }
            editor->setVisible(true);editor->toFront(false);
        }else editorSplitter_.setVisible(false);
        if(dockPane_.isVisible()!=(pane!=nullptr)){
            dockPane_.setVisible(pane!=nullptr);
            if(!editor)workspace_.syncDockPresentation();
        }
        const auto m=g.mixer;
        if(auto* view=embeddedView_.getComponent()){
            auto body=pane?juce::Rectangle<int>(m.x,m.y,m.w,m.h):area;
            body.removeFromTop(juce::jlimit(0,body.getHeight(),ribbon));
            view->setBounds(body);view->toFront(false);
        }
        const int width=pane?m.w:0,left=pane?m.x:0;
        if(width!=dockWidth_||left!=dockLeft_){
            dockWidth_=width;dockLeft_=left;
            if(onStateChanged)onStateChanged();
        }
    }
    void parentHierarchyChanged()override{resized();}
    void moved()override{resized();}
private:
#if defined(_WIN32)
    bool applyMixerRegion(){
        if(!dockedMixerHandle_||windowPixels_.isEmpty()||dockPixels_.isEmpty())return false;
        std::vector<juce::Rectangle<int>> foreground;
        const bool mixerModal=mixerModalActive_&&embeddedView_==nullptr;
        if(!mixerModal&&embeddedView_==nullptr){
            foreground.reserve(foregroundCss_.size());
            const auto scale=float(dockDpi_*ribbonZoom_);
            for(const auto r:foregroundCss_){
                // Round outward, not nearest: no clipped popup edge at 125/150%.
                const auto part=(r*scale).getSmallestIntegerContainer().getIntersection(dockPixels_);
                if(!part.isEmpty())foreground.push_back(part);
            }
        }
        if(lastOcclusionValid_&&lastMixerHandle_==dockedMixerHandle_&&lastWindowPixels_==windowPixels_&&
           lastDockPixels_==dockPixels_&&lastModal_==mixerModal&&lastForeground_==foreground)return true;
        const auto make=[](juce::Rectangle<int> r){return CreateRectRgn(r.getX(),r.getY(),r.getRight(),r.getBottom());};
        auto region=make(windowPixels_);
        if(!region)return false;
        const auto combine=[&](juce::Rectangle<int> r,int mode){
            const auto part=make(r);if(!part)return false;
            const bool ok=CombineRgn(region,region,part,mode)!=ERROR;
            DeleteObject(part);return ok;
        };
        bool ok=mixerModal||combine(dockPixels_,RGN_DIFF);
        for(const auto rect:foreground)if(ok)ok=combine(rect,RGN_OR);
        if(!ok||!SetWindowRgn(dockedMixerHandle_,region,TRUE)){
            DeleteObject(region); // system takes ownership on success only
            return false;
        }
        lastMixerHandle_=dockedMixerHandle_;lastWindowPixels_=windowPixels_;lastDockPixels_=dockPixels_;
        lastModal_=mixerModal;lastForeground_=std::move(foreground);lastOcclusionValid_=true;
        return true;
    }
    HWND dockedMixerHandle_{},lastMixerHandle_{};
    juce::Rectangle<int> dockPixels_,windowPixels_,lastDockPixels_,lastWindowPixels_;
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
    DockPane dockPane_;
    armix::native_mixer::NativeBrowserWorkspace workspace_;
    juce::Component::SafePointer<juce::Component> embeddedView_;int embeddedRibbon_=76;
    juce::Component::SafePointer<juce::Component> editorView_;
    armix::editor::Geometry editorGeometry_;
    EditorSplitter editorSplitter_;int editorNavigation_=34;bool editorFullFallback_{};
    bool mixerModalActive_=false;
    std::vector<juce::Rectangle<float>> foregroundCss_;
    int ribbonBottom_=76,dockWidth_=0,dockLeft_=0;
    double ribbonZoom_=1.;
};
}
