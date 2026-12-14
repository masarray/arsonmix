// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
namespace armix::ui::win32 {
// Opaque native handles match JUCE ComponentPeer::getNativeHandle().
// The implementation owns all Windows SDK headers in a separate TU;
// including this interface must never define or undefine SDK macros.
// UI/message-thread only. No ownership of the passed HWNDs.
void preferDarkTitleBar(void* nativeWindow) noexcept;
// Clip a frameless hardware peer to the artwork's logical rounded perimeter.
// Client-to-window mapping uses physical peer geometry, not assumed DPI.
bool clipHardwareWindow(void* nativeWindow,int logicalWidth,int logicalRadius) noexcept;
bool hardwareWindowRegionMatches(void* nativeWindow,int logicalWidth,int logicalRadius) noexcept;
bool attachOwnedPopup(void* nativePopup, void* nativeOwner) noexcept;
// The callback receives normalized client coordinates; false lets the click
// continue to the mixer in the same UI thread. Only interactive children own input.
using PopupHit = bool (*)(void*,double,double) noexcept;
bool installPassivePopupInput(void* nativePopup,void* context,PopupHit hit) noexcept;

bool ensureOwnedPopupVisible(void* nativePopup, void* nativeMixer) noexcept;
// Raise only a visible owned peer, preserving focus, bounds and owner order.
bool raiseOwnedPopup(void* nativePopup, void* nativeMixer) noexcept;
} // namespace armix::ui::win32
#endif
