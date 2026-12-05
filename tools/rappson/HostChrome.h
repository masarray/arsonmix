// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace rappson::hostChrome {
// Explicit opt-in by the owning ArSonMix HWND. No mutation of arbitrary
// DAW windows, no process/window enumeration, no synchronous teardown.
inline constexpr wchar_t property[]=L"ArSonMix.RappSonSmart.EditorChrome.v1";
inline HANDLE token() noexcept {return reinterpret_cast<HANDLE>(static_cast<INT_PTR>(1));}
inline bool sameProcess(HWND window) noexcept {
    DWORD pid=0;return window&&GetWindowThreadProcessId(window,&pid)&&pid==GetCurrentProcessId();
}
inline HWND owner(const juce::Component& component) noexcept {
    auto* peer=component.getPeer();
    auto window=peer?static_cast<HWND>(peer->getNativeHandle()):nullptr;
    for(unsigned depth=0;depth<16&&sameProcess(window);++depth){
        if(GetPropW(window,property)==token())return window;
        window=GetAncestor(window,GA_PARENT);
    }
    return nullptr;
}
inline bool attach(HWND window) noexcept {return sameProcess(window)&&SetPropW(window,property,token())!=0;}
inline void detach(HWND window) noexcept {if(sameProcess(window)&&GetPropW(window,property)==token())RemovePropW(window,property);}
inline void requestClose(const juce::Component& component) noexcept {
    if(auto window=owner(component))PostMessageW(window,WM_CLOSE,0,0);
}
inline void requestMove(const juce::Component& component,juce::Point<int> screen) noexcept {
    if(auto window=owner(component)){
        ReleaseCapture();
        PostMessageW(window,WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(screen.x,screen.y));
    }
}
}
#else
namespace rappson::hostChrome {
inline bool owner(const juce::Component&) noexcept{return false;}
inline void requestClose(const juce::Component&) noexcept{}
inline void requestMove(const juce::Component&,juce::Point<int>) noexcept{}
}
#endif
