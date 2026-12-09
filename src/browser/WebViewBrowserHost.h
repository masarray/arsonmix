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
    void setRibbonMetrics(double navigationBottom,double commandsBottom,double zoom){
        // CSS pixels -> JUCE logical pixels. Windows DPI is applied by the
        // peer, not here. Ignore malformed or transient startup metrics.
        if(!(navigationBottom>=16&&navigationBottom<=72&&commandsBottom>navigationBottom&&
             commandsBottom<=160&&zoom>=.5&&zoom<=2.))return;
        const int nav=juce::roundToInt(navigationBottom*zoom);
        const int ribbon=juce::roundToInt(commandsBottom*zoom);
        if(nav==navigationBottom_&&ribbon==ribbonBottom_)return;
        navigationBottom_=nav;ribbonBottom_=ribbon;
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
    }
private:
    juce::Component& mixer_;
    armix::native_mixer::NativeBrowserWorkspace workspace_;
    juce::Rectangle<int> ribbonFill_;
    int navigationBottom_=34,ribbonBottom_=76; // approved 100% ribbon before DOM readback
};
}
