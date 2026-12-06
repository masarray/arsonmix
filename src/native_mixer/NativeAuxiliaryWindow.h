// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"
#include "../NativeOwnedFloatingWindow.h"
#include "../ArSonFloatingCloseButton.h"
namespace armix::native_mixer {
// One reusable modeless owned peer. Closing a view never owns or tears down
// the engine. The caller explicitly ends only its observation subscription.
template<class Panel> class NativeAuxiliaryWindow final:public juce::DocumentWindow{
public:
    NativeAuxiliaryWindow(juce::Component& owner,const juce::String& title,const HardwareArtwork& art,int width,int height):
        juce::DocumentWindow(title,juce::Colour(0xff303539),closeButton,true),mixer(owner),panel(art){
        int titleHeight=32,minimumHeight=height;
        if constexpr(requires {Panel::auxiliaryTitleHeight;})titleHeight=Panel::auxiliaryTitleHeight;
        if constexpr(requires {Panel::opticalWindowWidth;Panel::opticalWindowHeight;Panel::opticalTitleHeight;}){
            width=Panel::opticalWindowWidth;height=Panel::opticalWindowHeight;titleHeight=Panel::opticalTitleHeight;
            if(const auto* display=juce::Desktop::getInstance().getDisplays().getDisplayForRect(owner.getScreenBounds()))
                height=juce::jmin(height,juce::jmax(560,display->userArea.getHeight()-24));
            minimumHeight=560;
        }
        setUsingNativeTitleBar(false);setLookAndFeel(&caption);setTitleBarButtonsRequired(closeButton,false);
        setTitleBarHeight(titleHeight);setResizable(true,false);setContentNonOwned(&panel,false);
        setResizeLimits(width,minimumHeight,width*2,height*2);centreWithSize(width,height);
    }
    ~NativeAuxiliaryWindow()override{clearContentComponent();setLookAndFeel(nullptr);}
    std::function<void()> beforeHide,onHidden;
    Panel panel;
    bool present(){
        if(!armix::ui::attachOwnedFloatingWindow(*this,mixer))return false;
        armix::ui::placeFloatingEditor(*this,mixer,!presented);presented=true;setVisible(true);toFront(true);if(armix::ui::verifyOwnedFloatingPresentation(*this,mixer))return true;hide();return false;
    }
    bool ready()const noexcept{return isVisible();}
    void hide(){if(!isVisible())return;if(beforeHide)beforeHide();setVisible(false);panel.reset();if(onHidden)onHidden();}
    void closeButtonPressed()override{hide();}
protected:
    int getDesktopWindowStyleFlags()const override{return juce::DocumentWindow::getDesktopWindowStyleFlags()&~juce::ComponentPeer::windowAppearsOnTaskbar;}
private:
    armix::ui::FloatingCaptionLookAndFeel caption;
    juce::Component& mixer;bool presented=false;
};
}
