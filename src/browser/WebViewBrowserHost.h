// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBrowserWorkspace.h"

namespace armix::browser {
// Presentation adapter only. The one existing WebView retains DOM/PCM
// authority. The shared BrowserWorkspace owns docking and process lifetime.
class WebViewBrowserHost final : public juce::Component {
public:
    WebViewBrowserHost(juce::Component& mixer,BrowserEngineIngress& ingress,juce::File settings)
        : mixer_(mixer),workspace_(*this,settings.getChildFile("browser-workspace.json")){
        addAndMakeVisible(mixer_);
        workspace_.configure(ingress,settings.getChildFile("ArSonBrowser"));
        workspace_.onLayoutChanged=[this]{resized();if(onStateChanged)onStateChanged();};
        workspace_.onAudioRequested=[this]{if(onAudioRequested)onAudioRequested();};
        workspace_.onAudioCancelled=[this]{if(onAudioCancelled)onAudioCancelled();};
    }
    ~WebViewBrowserHost() override{
        workspace_.onLayoutChanged={};workspace_.onAudioRequested={};workspace_.onAudioCancelled={};
        workspace_.stopForShutdown();
        removeChildComponent(&mixer_);
    }
    std::function<void()> onStateChanged,onAudioRequested,onAudioCancelled;
    static bool runtimeAvailable(){
        const auto root=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("BrowserRuntime");
        return root.getChildFile("ArSonBrowser.exe").existsAsFile()&&
            root.getChildFile("ArSonBrowser.dll").existsAsFile()&&
            root.getChildFile("libcef.dll").existsAsFile();
    }
    void restoreStartup(){workspace_.restoreStartup();}
    void openYouTube(){if(runtimeAvailable())workspace_.openYouTube();}
    void toggle(){if(runtimeAvailable())workspace_.toggle();}
    void close(){workspace_.close();if(onStateChanged)onStateChanged();}
    bool audioSessionActive()const noexcept{return workspace_.audioSessionActive();}
    bool canClose()const noexcept{return workspace_.canClose();}
    bool visible()const noexcept{return workspace_.visible();}
    void resized()override{
        const auto area=getLocalBounds();
        const auto g=workspace_.geometry(area);
        const auto m=g.mixer;
        mixer_.setBounds(area.getX()+m.x,area.getY()+m.y,m.w,m.h);
        workspace_.place(area,g);
    }
private:
    juce::Component& mixer_;
    armix::native_mixer::NativeBrowserWorkspace workspace_;
};
}
