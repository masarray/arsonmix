// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
namespace armix::native_mixer {
// Only empty caption/background receives this event. Child buttons, combo
// boxes, mixer faders and native controls keep their own pointer gestures.
class NativeRemoteHeaderDrag final {
public:
    static bool canStart(const juce::Component& owner,const juce::MouseEvent& e,int headerHeight)noexcept{
        return e.eventComponent==&owner&&e.mods.isLeftButtonDown()&&
            e.y>=0&&e.y<headerHeight&&e.x>=0&&e.x<owner.getWidth();
    }
    void down(juce::Component& owner,const juce::MouseEvent& e,int headerHeight){
        target=nullptr;if(!canStart(owner,e,headerHeight))return;
        auto* window=dynamic_cast<juce::DocumentWindow*>(owner.getTopLevelComponent());
        if(!window||!window->isOnDesktop()||window->isFullScreen())return;
        target=window;dragger.startDraggingComponent(window,e);
    }
    void drag(juce::Component& owner,const juce::MouseEvent& e){
        if(target&&e.eventComponent==&owner&&e.mods.isLeftButtonDown())
            dragger.dragComponent(target.getComponent(),e,nullptr);
    }
    void up(){target=nullptr;}
private:
    juce::Component::SafePointer<juce::DocumentWindow> target;
    juce::ComponentDragger dragger;
};
} // namespace armix::native_mixer
