// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBrowserWorkspace.h"
#include "../ArSonWindowChrome.h"

namespace armix::browser {
// Presentation adapter only. The one existing WebView retains DOM/PCM
// authority. The shared BrowserWorkspace owns docking and process lifetime.
class WebViewBrowserHost final : public juce::Component,private juce::Timer {
public:
    WebViewBrowserHost(juce::Component& mixer,BrowserEngineIngress& ingress,juce::File settings)
        : mixer_(mixer),workspace_(*this,settings.getChildFile("browser-workspace.json")){
        addAndMakeVisible(mixer_);
        addChildComponent(shellTitlebar_);
        shellTitlebar_.onCommand=[this](const char* op){if(onWindowCommand)onWindowCommand(op);};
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
    std::function<void(const char*)> onWindowCommand;
    bool ownsWindowButtons() const noexcept {return shellTitlebar_.isVisible()&&shellTitlebar_.buttonsVisible();}
    void admitShellTitlebar(){
        if(!captionAdmitted_){captionAdmitted_=true;resized();}
        shellTitlebar_.repaint();
    }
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
        const int nav=juce::roundToInt(navigationBottom*zoom);
        const int ribbon=juce::roundToInt(commandsBottom*zoom);
        const int captionWidth=juce::roundToInt(34*zoom);
        if(nav==navigationBottom_&&ribbon==ribbonBottom_&&captionWidth==captionWidth_)return;
        navigationBottom_=nav;ribbonBottom_=ribbon;captionWidth_=captionWidth;
        resized();
    }
    void paint(juce::Graphics& graphics)override{
        // Continue the approved WebView ribbon material over the dock:
        // the native Browser controls belong to the row UNDER this surface.
        if(ribbonFill_.isEmpty())return;
        juce::Graphics::ScopedSaveState state(graphics);
        graphics.reduceClipRegion(ribbonFill_);
        const int top=std::min(navigationBottom_,ribbonFill_.getHeight());
        graphics.setColour(juce::Colour(0xff101519));
        graphics.fillRect(ribbonFill_.withHeight(top));
        if(top>0){
            graphics.setColour(juce::Colour(0x24a7b2ba));
            graphics.fillRect(ribbonFill_.withHeight(1));
        }
        if(top>=2){
            graphics.setColour(juce::Colour(0xff2fa9c8));
            graphics.fillRect(ribbonFill_.withY(top-2).withHeight(1));
        }
        const int bottom=ribbonFill_.getBottom();
        if(bottom<=top)return;
        auto glass=juce::ColourGradient(juce::Colour(0xff101519),0.f,float(top),
            juce::Colour(0xff0c0f11),0.f,float(bottom),false);
        glass.addColour(.75,juce::Colour(0xff090c0e));
        graphics.setGradientFill(glass);
        graphics.fillRect(ribbonFill_.withY(top).withHeight(bottom-top));
        graphics.setColour(juce::Colour(0xff090b0d));
        graphics.fillRect(ribbonFill_.withY(bottom-1).withHeight(1));
    }
    void resized()override{
        const auto area=getLocalBounds();
        preparationStatus_.setBounds(area.withSizeKeepingCentre(juce::jmin(area.getWidth(),416),24)
            .withY(juce::jmin(ribbonBottom_+6,area.getHeight())));
        const auto base=workspace_.geometry(area);
        const auto g=belowMixerRibbon(base,ribbonBottom_);
        const auto m=g.mixer;
        mixer_.setBounds(area.getX()+m.x,area.getY()+m.y,m.w,m.h);
        auto fill=juce::Rectangle<int>{};
        if(g.browser.w>0&&g.browser.y>0){
            const int x=std::min(g.browser.x,g.splitter.x);
            fill={x,0,g.browser.w+g.splitter.w,g.browser.y};
        }
        const auto repaintArea=ribbonFill_.getUnion(fill);
        ribbonFill_=fill;repaint(repaintArea);
        workspace_.place(area,g);
        const auto wasNative=ownsWindowButtons();
        const auto shell=shellTitlebar(base,std::max(0,navigationBottom_-2));
        const auto r=shell.extension;
        shellTitlebar_.setBounds(r.x,r.y,r.w,r.h);
        shellTitlebar_.setVisible(captionAdmitted_&&r.w>0&&r.h>0);
        shellTitlebar_.setLayout(captionAdmitted_&&shell.pinsWindowButtons,captionWidth_);
        if(wasNative!=ownsWindowButtons()&&onStateChanged)onStateChanged();
    }
private:
    // Window commands are owned by ConsoleWindow, not CEF. This transparent
    // component covers only the title strip, never the Browser toolbar.
    class DockCaption final : public juce::Component {
    public:
        DockCaption(){
            min_.setTitle("Minimize ArSonMix");
            max_.setTitle("Maximize or restore ArSonMix");
            close_.setTitle("Close ArSonMix");
            min_.onClick=[this]{send("MINIMISE");};
            max_.onClick=[this]{send("TOGGLE_MAXIMISE");};
            close_.onClick=[this]{send("CLOSE");};
            for(auto* button:{&min_,&max_,&close_}){
                button->useHardwareFocusTone(true);
                addChildComponent(button);
            }
        }
        std::function<void(const char*)> onCommand;
        bool buttonsVisible()const noexcept{return min_.isVisible();}
        void setLayout(bool show,int width){
            width_=width;
            for(auto* button:{&min_,&max_,&close_})button->setVisible(show);
            resized();
        }
        void resized()override{
            auto row=getLocalBounds();
            const auto width=juce::jmin(width_,row.getWidth()/3);
            for(auto* button:{&close_,&max_,&min_})button->setBounds(row.removeFromRight(width));
        }
        void mouseDrag(const juce::MouseEvent& e)override{
            if(!sent_&&e.mods.isLeftButtonDown()&&e.getDistanceFromDragStart()>=5){
                sent_=true;send("BEGIN_MOVE");
            }
        }
        void mouseDown(const juce::MouseEvent&)override{sent_=false;}
        void mouseDoubleClick(const juce::MouseEvent& e)override{
            if(e.mods.isLeftButtonDown())send("TOGGLE_MAXIMISE");
        }
    private:
        void send(const char* op){if(onCommand)onCommand(op);}
        ui::MixerCaptionButton min_{juce::DocumentWindow::minimiseButton};
        ui::MixerCaptionButton max_{juce::DocumentWindow::maximiseButton};
        ui::MixerCaptionButton close_{juce::DocumentWindow::closeButton};
        int width_=34;
        bool sent_{};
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
    armix::native_mixer::NativeBrowserWorkspace workspace_;
    juce::Rectangle<int> ribbonFill_;
    DockCaption shellTitlebar_;
    bool captionAdmitted_{};
    int captionWidth_=34,navigationBottom_=34,ribbonBottom_=76; // approved 100% ribbon before DOM readback
};
}
