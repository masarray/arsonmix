// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBrowserWorkspace.h"


namespace armix::browser {
// Presentation adapter only. The one existing WebView retains DOM/PCM
// authority. The shared BrowserWorkspace owns docking and process lifetime.
class WebViewBrowserHost final : public juce::Component,private juce::Timer {
public:
    WebViewBrowserHost(juce::Component& mixer,BrowserEngineIngress& ingress,juce::File settings)
        : mixer_(mixer),workspace_(*this,settings.getChildFile("browser-workspace.json")){
        addAndMakeVisible(mixer_);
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
        removeChildComponent(&mixer_);
    }
    std::function<void()> onStateChanged,onAudioRequested,onAudioCancelled;
    void setMixerModalActive(bool active){
        if(mixerModalActive_==active)return;
        mixerModalActive_=active;
        syncDockVisibility();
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
    void resized()override{
        const auto area=getLocalBounds();
        preparationStatus_.setBounds(area.withSizeKeepingCentre(juce::jmin(area.getWidth(),416),24)
            .withY(juce::jmin(ribbonBottom_+6,area.getHeight())));
        const auto base=workspace_.geometry(area);
        const auto g=belowMixerRibbon(base,ribbonBottom_);
        const auto dock=dockedBody(g);
        juce::Component* pane=nullptr;
#if defined(_WIN32)
        if(dock.w>0&&dock.h>0){
            if(auto* peer=getPeer()){
                const auto parent=static_cast<HWND>(peer->getNativeHandle());
                if(parent){
                    // WebView2 owns a child HWND. A light JUCE sibling behind
                    // it cannot receive clicks. Embed ONE opaque child peer
                    // at the body-only dock; never cover or clone the ribbon.
                    if(!dockPane_.isOnDesktop())
                        dockPane_.addToDesktop(0,parent);
                    if(auto* childPeer=dockPane_.getPeer()){
                        const auto child=static_cast<HWND>(childPeer->getNativeHandle());
                        if(child&&GetParent(child)==parent){
                            const auto origin=peer->getComponent().getLocalPoint(this,juce::Point<int>{});
                            const auto scale=peer->getPlatformScaleFactor();
                            const auto px=[scale](int v){return juce::roundToInt(v*scale);};
                            const int x=origin.x+dock.x,y=origin.y+dock.y;
                            // SetWindowPos uses physical parent-client coordinates;
                            // JUCE receives WM_SIZE and resizes the child peer.
                            if(SetWindowPos(child,HWND_TOP,px(x),px(y),
                                px(x+dock.w)-px(x),px(y+dock.h)-px(y),SWP_NOACTIVATE))
                                pane=&dockPane_;
                        }
                    }
                }
            }
        }
#endif
        const auto m=g.mixer;
        // Fallback is contained to a missing child HWND; retain a usable
        // mixer + Browser and retry when the owning peer becomes available.
        mixer_.setBounds(pane?area:juce::Rectangle<int>{m.x,m.y,m.w,m.h});
        workspace_.place(area,g,pane);
        dockAttached_=pane!=nullptr;
        syncDockVisibility();
        const int width=pane?m.w:0,left=pane?m.x:0;
        if(width!=dockWidth_||left!=dockLeft_){
            dockWidth_=width;dockLeft_=left;
            if(onStateChanged)onStateChanged();
        }
    }
    void parentHierarchyChanged()override{resized();}
    void moved()override{resized();}
private:
    void syncDockVisibility(){
        // HWND z-order is above all WebView pixels, including DOM dialogs.
        // Yield only this dock's presentation; keep the workspace, layout,
        // URL, CEF process and mixer audio route untouched.
        const bool show=dockAttached_&&!mixerModalActive_;
        if(dockPane_.isVisible()==show)return;
        dockPane_.setVisible(show);
        workspace_.syncDockPresentation();
    }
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
    DockPane dockPane_;
    armix::native_mixer::NativeBrowserWorkspace workspace_;
    bool dockAttached_=false,mixerModalActive_=false;
    int ribbonBottom_=76,dockWidth_=0,dockLeft_=0;
    double ribbonZoom_=1.;
};
}
