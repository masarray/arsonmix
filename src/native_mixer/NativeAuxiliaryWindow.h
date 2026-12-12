// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"
#include "../NativeOwnedFloatingWindow.h"
#include "../ArSonFloatingCloseButton.h"
#include <utility>
namespace armix::native_mixer {
// One reusable modeless owned peer. Closing a view never owns or tears down
// the engine. The caller explicitly ends only its observation subscription.
template<class Panel> class NativeAuxiliaryWindow final:public juce::DocumentWindow{
public:
    template<class... PanelArgs>
    NativeAuxiliaryWindow(juce::Component& owner,const juce::String& title,int width,int height,PanelArgs&&... args):
        juce::DocumentWindow(title,juce::Colour(0xff303539),closeButton,!prismWindow),
        panel(std::forward<PanelArgs>(args)...),mixer(owner){
        int titleHeight=32,minimumWidth=width,minimumHeight=height;
        if constexpr(requires {Panel::auxiliaryTitleHeight;})titleHeight=Panel::auxiliaryTitleHeight;
        if constexpr(requires {Panel::opticalWindowWidth;Panel::opticalWindowHeight;Panel::opticalTitleHeight;}){
            width=Panel::opticalWindowWidth;height=Panel::opticalWindowHeight;titleHeight=Panel::opticalTitleHeight;
            minimumWidth=width;
            if(const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForRect(owner.getScreenBounds()))
                height=juce::jmin(height,juce::jmax(560,display->userArea.getHeight()-24));
            minimumHeight=560;
        }
        if constexpr(requires {Panel::auxiliaryMinimumWidth;Panel::auxiliaryMinimumHeight;}){
            minimumWidth=Panel::auxiliaryMinimumWidth;minimumHeight=Panel::auxiliaryMinimumHeight;
            if(const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForRect(owner.getScreenBounds())){
                width=juce::jlimit(minimumWidth,width,display->userArea.getWidth()-24);
                height=juce::jlimit(minimumHeight,height,display->userArea.getHeight()-24);
            }
        }
        setUsingNativeTitleBar(false);setLookAndFeel(&caption);setTitleBarButtonsRequired(closeButton,false);
        setTitleBarHeight(titleHeight);setResizable(true,false);setContentNonOwned(&panel,false);
        setResizeLimits(minimumWidth,minimumHeight,width*2,height*2);centreWithSize(width,height);
        if constexpr(prismWindow){
            // Select the JUCE frameless per-pixel layered peer during peer
            // creation, never blanket window alpha (which also dims text).
            usePrismAlpha=juce::Desktop::canUseSemiTransparentWindows();
            if(usePrismAlpha)setBackgroundColour(juce::Colours::transparentBlack);
            panel.setPrismWindowBacked();
            addToDesktop();
        }
        if constexpr(requires {Panel::opticalCompactHeight;}) {
            panel.onCompactChanged=[this,width,height,minimumHeight](bool compact){
                if(compact)expandedHeight=getHeight();
                const int limit=compact?Panel::opticalCompactHeight:minimumHeight;
                // Same owned desktop peer and same panel; no hide/reset, and
                // no independent player or audio subscription for Mini.
                setResizeLimits(width,limit,width*2,compact?limit:height*2);
                setSize(getWidth(),compact?limit:juce::jmax(limit,expandedHeight));
                if(isVisible())armix::ui::placeFloatingEditor(*this,mixer,false);
            };
        }
    }
    NativeAuxiliaryWindow(juce::Component& owner,const juce::String& title,const HardwareArtwork& art,int width,int height):
        NativeAuxiliaryWindow(owner,title,width,height,art){}
    ~NativeAuxiliaryWindow()override{clearContentComponent();setLookAndFeel(nullptr);}
    std::function<void()> beforeHide,onHidden;
    Panel panel;
    bool present(){
        const auto showOwned=[this]{
            if(!armix::ui::attachOwnedFloatingWindow(*this,mixer))return false;
            armix::ui::placeFloatingEditor(*this,mixer,!presented);
            setVisible(true);
            if(isMinimised())setMinimised(false);
            toFront(true);
            if(!armix::ui::verifyOwnedFloatingPresentation(*this,mixer))return false;
            presented=true;return true;
        };
        if(showOwned())return true;
        if constexpr(prismWindow){
            // Some compositors cannot present the per-pixel peer as an
            // owned popup. Retry once using the same glass artwork, same
            // panel and an opaque peer; never lose the Player to alpha.
            if(usePrismAlpha){
                setVisible(false);removeFromDesktop();usePrismAlpha=false;
                setBackgroundColour(juce::Colour(0xff303539));addToDesktop();
                if(showOwned())return true;
            }
        }
        hide();return false;
    }
    bool ready()const noexcept{return isVisible();}
    void hide(){if(!isVisible())return;if(beforeHide)beforeHide();setVisible(false);panel.reset();if(onHidden)onHidden();}
    void closeButtonPressed()override{hide();}
    void paint(juce::Graphics& g)override {
        if constexpr(prismWindow)
            Panel::paintPrismWindowSurface(g,getLocalBounds(),usePrismAlpha);
        juce::DocumentWindow::paint(g);
    }
    void paintOverChildren(juce::Graphics& g) override {
        juce::DocumentWindow::paintOverChildren(g);
        if constexpr(requires { Panel::paintPrismWindowEdge(g,getLocalBounds()); })
            Panel::paintPrismWindowEdge(g,getLocalBounds());
    }
protected:
    void activeWindowStatusChanged()override{
        juce::DocumentWindow::activeWindowStatusChanged();
        if(auto* close=getCloseButton())close->setEnabled(true);
    }
    int getDesktopWindowStyleFlags()const override{return juce::DocumentWindow::getDesktopWindowStyleFlags()&~juce::ComponentPeer::windowAppearsOnTaskbar;}
private:
    static constexpr bool prismWindow=requires(Panel& p,juce::Graphics& g,juce::Rectangle<int> b) {
        p.setPrismWindowBacked();
        Panel::paintPrismWindowSurface(g,b,true);
    };
    bool usePrismAlpha=false;
    class CaptionLook final:public armix::ui::FloatingCaptionLookAndFeel{
        void fillResizableWindowBackground(juce::Graphics& g,int w,int h,const juce::BorderSize<int>& border,
                                           juce::ResizableWindow& window)override{
            if constexpr(!prismWindow)
                armix::ui::FloatingCaptionLookAndFeel::fillResizableWindowBackground(g,w,h,border,window);
        }
        void drawResizableFrame(juce::Graphics& g,int w,int h,const juce::BorderSize<int>& border) override{
            if constexpr(!requires {Panel::paintPrismWindowEdge(g,juce::Rectangle<int>{});})
                armix::ui::FloatingCaptionLookAndFeel::drawResizableFrame(g,w,h,border);
        }
        void drawDocumentWindowTitleBar(juce::DocumentWindow& window,juce::Graphics& g,int w,int h,
            int titleX,int titleW,const juce::Image* icon,bool left)override{
            if constexpr(requires {Panel::paintPrismCaption(g,window.getName(),w,h);}){
                Panel::paintPrismCaption(g,window.getName(),w,h);
            }else if constexpr(requires {Panel::auxiliaryCaptionSubtitle;}){
                juce::ColourGradient face(juce::Colour(0xff404a52),0,0,
                    juce::Colour(0xff151c22),0,float(h),false);
                face.addColour(.27,juce::Colour(0xff303941));
                face.addColour(.68,juce::Colour(0xff20282f));
                g.setGradientFill(face);g.fillRect(0,0,w,h);
                g.setColour(juce::Colour(0x38adc4cf));g.drawHorizontalLine(0,0,float(w));
                g.setColour(juce::Colour(0x98080e12));g.drawHorizontalLine(h-1,0,float(w));
                const int x=juce::jmax(12,titleX),span=juce::jmax(0,juce::jmin(w-44-x,titleW));
                g.setFont(juce::FontOptions(14.f,juce::Font::bold));g.setColour(juce::Colour(0xffe1ebef));
                g.drawFittedText(window.getName(),{x,5,span,20},juce::Justification::centredLeft,1,.8f);
                g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffa5bfcc));
                juce::String subtitle=Panel::auxiliaryCaptionSubtitle;
                if constexpr(requires(const Panel& panel){panel.currentAuxiliarySubtitle();}){
                    if(const auto* panel=dynamic_cast<const Panel*>(window.getContentComponent()))
                        subtitle=panel->currentAuxiliarySubtitle();
                }
                g.drawFittedText(subtitle,{x,24,span,15},juce::Justification::centredLeft,1,.8f);
            }else if constexpr(requires {Panel::utilityCaption;}){
                NativePanelLook::paintUtilityPlate(g,{0,0,w,h});
                g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(14.f,true));
                g.setColour(juce::Colour(0xffe8f1f5));
                g.drawFittedText(window.getName(),{14,0,juce::jmax(0,w-58),h},
                                 juce::Justification::centredLeft,1,.86f);
            }else armix::ui::FloatingCaptionLookAndFeel::drawDocumentWindowTitleBar(window,g,w,h,titleX,titleW,icon,left);
        }
    } caption;
    juce::Component& mixer;bool presented=false;int expandedHeight=0;
};
}
