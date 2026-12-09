// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBrowserWorkspace.h"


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
        preparationStatus_.setColour(juce::Label::backgroundColourId,juce::Colour(0xff152126));
        preparationStatus_.setColour(juce::Label::textColourId,juce::Colour(0xffd2e8ed));
        preparationStatus_.setJustificationType(juce::Justification::centred);
        preparationStatus_.setInterceptsMouseClicks(false,false);
        addChildComponent(preparationStatus_);
        workspace_.configure(ingress,settings.getChildFile("ArSonBrowser"));
        workspace_.onLayoutChanged=[this]{resized();if(onStateChanged)onStateChanged();};
        workspace_.onAudioRequested=[this]{if(onAudioRequested)onAudioRequested();};
        workspace_.onAudioCancelled=[this]{if(onAudioCancelled)onAudioCancelled();};
    }
    ~WebViewBrowserHost() override{
        stopPreparation();
        workspace_.onLayoutChanged={};workspace_.onAudioRequested={};workspace_.onAudioCancelled={};
        workspace_.stopForShutdown();
        if(presentation_==Presentation::nativeMixer)removeChildComponent(&mixer_);
        else mixerPlane_.removeChildComponent(&mixer_);
    }
    std::function<void()> onStateChanged,onAudioRequested,onAudioCancelled;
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
        // Movement changes only the foreground region, not DOM sizes or CEF state.
        if(dockedMixerHandle_&& !applyMixerRegion())resized();
#endif
    }
    double dockBodyWidth()const noexcept{return dockWidth_/ribbonZoom_;}
    double dockBodyLeft()const noexcept{return dockLeft_/ribbonZoom_;}
    static bool runtimeAvailable(){return completeRuntime(executableDirectory().getChildFile("BrowserRuntime"));}
    static bool featureAvailable(){
#if defined(_WIN32) && defined(ARMIX_BUILD_SOURCE_SHA)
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
        if(!workspace_.wantsStartupVisible()||canUseRuntime())workspace_.restoreStartup();
        else beginPreparation(Intent::restore);
    }
    void openYouTube(){
        startupRestoreRequested_=true; // explicit intent supersedes startup
        if(canUseRuntime()){
            stopPreparation();setPreparationStatus({});workspace_.openYouTube();
        }else beginPreparation(Intent::youtube);
    }
    void toggle(){
        startupRestoreRequested_=true;
        if(canUseRuntime()){
            stopPreparation();setPreparationStatus({});workspace_.toggle();
        }else if(worker_){stopPreparation();setPreparationStatus({});}
        else beginPreparation(Intent::toggle);
    }
    void close(){
        startupRestoreRequested_=true;
        stopPreparation();setPreparationStatus({});workspace_.close();if(onStateChanged)onStateChanged();
    }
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
    void resized()override{
        const auto area=getLocalBounds();
        preparationStatus_.setBounds(area.withSizeKeepingCentre(juce::jmin(area.getWidth(),416),24)
            .withY(juce::jmin(ribbonBottom_+6,area.getHeight())));
        const auto base=workspace_.geometry(area);
        const auto g=belowMixerRibbon(base,ribbonBottom_);
        const auto dock=dockedBody(g);
        if(presentation_==Presentation::nativeMixer){
            mixer_.setBounds(area);
            workspace_.place(area,g);
            const auto m=g.mixer;
            if(onNativeMixerBody)onNativeMixerBody({m.x,m.y,m.w,m.h});
            return;
        }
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
                    mixer_.setBounds(mixerPlane_.getLocalBounds());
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
            mixer_.setBounds(mixerPlane_.getLocalBounds());
        }
        // Foreground ownership failure must not regress to a dock HWND on top
        // of popup controls. The existing owned floating presentation still works.
        if(!pane&&dock.w>0&&dock.h>0){present.floating=true;present.browser={};present.splitter={};}
        workspace_.place(area,present,pane);
        if(dockPane_.isVisible()!=(pane!=nullptr)){
            dockPane_.setVisible(pane!=nullptr);
            workspace_.syncDockPresentation();
        }
        const auto m=g.mixer;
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
        if(!mixerModalActive_){
            foreground.reserve(foregroundCss_.size());
            const auto scale=float(dockDpi_*ribbonZoom_);
            for(const auto r:foregroundCss_){
                // Round outward, not nearest: no clipped popup edge at 125/150%.
                const auto part=(r*scale).getSmallestIntegerContainer().getIntersection(dockPixels_);
                if(!part.isEmpty())foreground.push_back(part);
            }
        }
        if(lastOcclusionValid_&&lastMixerHandle_==dockedMixerHandle_&&lastWindowPixels_==windowPixels_&&
           lastDockPixels_==dockPixels_&&lastModal_==mixerModalActive_&&lastForeground_==foreground)return true;
        const auto make=[](juce::Rectangle<int> r){return CreateRectRgn(r.getX(),r.getY(),r.getRight(),r.getBottom());};
        auto region=make(windowPixels_);
        if(!region)return false;
        const auto combine=[&](juce::Rectangle<int> r,int mode){
            const auto part=make(r);if(!part)return false;
            const bool ok=CombineRgn(region,region,part,mode)!=ERROR;
            DeleteObject(part);return ok;
        };
        bool ok=mixerModalActive_||combine(dockPixels_,RGN_DIFF);
        for(const auto rect:foreground)if(ok)ok=combine(rect,RGN_OR);
        if(!ok||!SetWindowRgn(dockedMixerHandle_,region,TRUE)){
            DeleteObject(region); // system takes ownership on success only
            return false;
        }
        lastMixerHandle_=dockedMixerHandle_;lastWindowPixels_=windowPixels_;lastDockPixels_=dockPixels_;
        lastModal_=mixerModalActive_;lastForeground_=std::move(foreground);lastOcclusionValid_=true;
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
        if(!featureAvailable()){
            if(intent!=Intent::restore&&presentation_==Presentation::nativeMixer)
                setPreparationStatus("Browser runtime not found. Copy the existing BrowserRuntime beside this FIELD executable, then reopen Browser.");
            return;
        }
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
    bool prepared_{},startupRestoreRequested_{};
    juce::Component& mixer_;
    const Presentation presentation_;
    juce::Component mixerPlane_;
    DockPane dockPane_;
    armix::native_mixer::NativeBrowserWorkspace workspace_;
    bool mixerModalActive_=false;
    std::vector<juce::Rectangle<float>> foregroundCss_;
    int ribbonBottom_=76,dockWidth_=0,dockLeft_=0;
    double ribbonZoom_=1.;
};
}
