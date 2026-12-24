// SPDX-License-Identifier: AGPL-3.0-only
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "../src/native_mixer/NativeSmartIoToast.h"
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
namespace armix::native_mixer {
struct NativeSmartIoToastRenderProbe {
    static void pulse(NativeSmartIoToast& t) {
#if JUCE_WINDOWS
        t.lastOwnedPopupCheck=juce::Time::getMillisecondCounter()-1000u;
#endif
        t.timerCallback();
    }
    static void placementEvidence(NativeSmartIoToast& t) {
#if JUCE_WINDOWS
        std::cout<<"native placement: owner="<<t.desktopOwnerBounds.toString()<<" safeLocal="<<t.desktopSafeInOwner.toString()
            <<" moving="<<t.desktopOwnerMoving<<" pinned="<<bool(t.desktopPosition)
            <<" JUCE="<<t.getBounds().toString()<<" peer="<<(t.getPeer()?t.getPeer()->getBounds().toString():juce::String{})<<"\n";
#endif
    }
    static bool robotRenders(NativeSmartIoToast& t) {
        const auto image=t.createComponentSnapshot(t.getLocalBounds(),true,1.f);
        const auto area=t.robotRepaintBounds().getIntersection(image.getBounds());
        int opaque=0;
        for(int y=area.getY();y<area.getBottom();++y)
            for(int x=area.getX();x<area.getRight();++x)
                if(image.getPixelAt(x,y).getAlpha()>180)++opaque;
        return opaque>25;
    }
};
}
static void check(bool condition,const char* what) {
    if(!condition){std::cerr<<"FAIL: "<<what<<"\n";std::exit(1);}
}
int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::DocumentWindow mixer("Mixer owner",juce::Colour(0xff15191e),0);
    mixer.centreWithSize(780,560);mixer.setVisible(true);
    NativeSmartIoToast toast;
    mixer.addChildComponent(toast);
    const auto safe=mixer.getLocalBounds().withTrimmedRight(140).reduced(16);
    toast.placeIn(safe,NativeSmartIoToast::preferredWidth);
    toast.setOverlayAvailable(true);
    check(toast.isShowing(),"first native assistant appears before any audio receipt");
#if JUCE_WINDOWS
    const auto pump=[] { juce::MessageManager::getInstance()->runDispatchLoopUntil(120); };
    pump();
    check(toast.tryOwnedDesktop(mixer,mixer.localAreaToGlobal(safe)),"actual owned desktop mounted");
    pump();
    auto* const peer=toast.getPeer();
    check(peer&&toast.isOnDesktop(),"native desktop peer created");
    auto hwnd=static_cast<HWND>(peer->getNativeHandle());
    auto owner=static_cast<HWND>(mixer.getPeer()->getNativeHandle());
    check(::IsWindowVisible(hwnd)&&::GetWindow(hwnd,GW_OWNER)==owner&&
          !(::GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST),
          "assistant visible only as a mixer-owned non-topmost window");
    check(mixer.localAreaToGlobal(safe).contains(toast.getScreenBounds()),
          "unplaced assistant anchors on mixer rather than desktop corner");
    check(NativeSmartIoToastRenderProbe::robotRenders(toast),"robot has actual painted pixels");
    toast.setPlaybackDeviceName("Verified output",NativeSmartIoToast::MixerAudioStatus::working);
    toast.closeChatBubble();
    check(toast.isChatBubbleDismissed()&&::IsWindowVisible(hwnd)&&
          NativeSmartIoToastRenderProbe::robotRenders(toast),"closing chat keeps native robot");
    toast.setOverlayAvailable(false);
    toast.setOverlayAvailable(true);
    pump();
    check(toast.isChatBubbleDismissed()&&::IsWindowVisible(hwnd)&&toast.getPeer()==peer,
          "transient presentation hide/show preserves chat state and peer");
    ::ShowWindow(hwnd,SW_HIDE);
    pump();
    check(!::IsWindowVisible(hwnd),"native hidden state reproduced");
    std::cout<<"Hidden peer flags: JUCE visible="<<toast.isVisible()<<" showing="<<toast.isShowing()<<" owner visible="<<::IsWindowVisible(owner)<<" owner iconic="<<::IsIconic(owner)<<"\\n";
    NativeSmartIoToastRenderProbe::pulse(toast);
    pump();
    std::cout<<"Recovered peer flags: JUCE visible="<<toast.isVisible()<<" showing="<<toast.isShowing()<<" HWND visible="<<::IsWindowVisible(hwnd)<<"\\n";
    check(::IsWindowVisible(hwnd)&&toast.getPeer()==peer,
          "bounded animator restores OS-hidden peer without a new window");
    ::ShowWindow(owner,SW_MINIMIZE);pump();
    NativeSmartIoToastRenderProbe::pulse(toast);
    check(::IsIconic(owner)&&!::IsWindowVisible(hwnd),"assistant stays out of sight while its mixer is minimized");
    ::ShowWindow(owner,SW_RESTORE);pump();
    NativeSmartIoToastRenderProbe::pulse(toast);pump();
    check(::IsWindowVisible(hwnd)&&toast.getPeer()==peer,"restored mixer makes assistant visible again");
    mixer.setTopLeftPosition(mixer.getX()+20,mixer.getY()+10);pump();
    const auto resync=[&](){
        if(!toast.tryOwnedDesktop(mixer,mixer.localAreaToGlobal(safe)))
            toast.placeIn(safe,NativeSmartIoToast::preferredWidth);
        toast.setOverlayAvailable(true);pump();
    };
    resync();resync();
    std::cout<<"Moved owner safe="<<mixer.localAreaToGlobal(safe).toString()<<" robot="<<toast.getScreenBounds().toString()<<"\n";
    NativeSmartIoToastRenderProbe::placementEvidence(toast);
    check(toast.isShowing()&&mixer.localAreaToGlobal(safe).contains(toast.getScreenBounds()),
          "automatic positioning or bounded embedded recovery keeps robot on mixer");
    // Exercise the explicit manual rescue on a fresh owned participant,
    // regardless of whether the earlier platform move needed fallback.
    juce::DocumentWindow manualMixer("Second mixer owner",juce::Colour(0xff15191e),0);
    manualMixer.centreWithSize(780,560);manualMixer.setVisible(true);
    NativeSmartIoToast manual;
    manualMixer.addChildComponent(manual);manual.placeIn(safe,NativeSmartIoToast::preferredWidth);
    manual.setOverlayAvailable(true);
    check(manual.tryOwnedDesktop(manualMixer,manualMixer.localAreaToGlobal(safe)),"manual rescue fixture gets native peer");
    pump();manual.closeChatBubble();manual.showAssistant(true);pump();
    check(!manual.isOnDesktop()&&manual.getParentComponent()==&manualMixer&&manual.isShowing()&&
          !manual.isChatBubbleDismissed()&&NativeSmartIoToastRenderProbe::robotRenders(manual),
          "manual Show rescues existing robot into mixer");
    manual.setOverlayAvailable(false);manualMixer.setVisible(false);
    toast.showAssistant(true);pump();
    check(!toast.isOnDesktop()&&toast.getParentComponent()==&mixer&&toast.isShowing()&&
          !toast.isChatBubbleDismissed()&&NativeSmartIoToastRenderProbe::robotRenders(toast),
          "explicit Show recovers the same assistant in the mixer even if layered HWND pixels are lost");
    std::cout<<"NATIVE_ASSISTANT_OWNED_VISIBILITY_PASS\n";
#else
    check(NativeSmartIoToastRenderProbe::robotRenders(toast),"robot has actual painted pixels");
    toast.closeChatBubble();
    toast.setOverlayAvailable(false);toast.setOverlayAvailable(true);
    check(toast.isChatBubbleDismissed()&&toast.isShowing(),"embedded fallback preserves chat state");
#endif
    toast.setOverlayAvailable(false);
    mixer.setVisible(false);
}
