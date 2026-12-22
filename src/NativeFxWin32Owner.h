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
// continue to the mixer in the same UI thread. The rounded body owns drag input.
using PopupHit = bool (*)(void*,double,double) noexcept;
bool installPassivePopupInput(void* nativePopup,void* context,PopupHit hit) noexcept;

using PopupOwnerMove = void (*)(void*,bool);
bool installPopupOwnerMoveObserver(void* nativeOwner,void* context,PopupOwnerMove callback) noexcept;
void removePopupOwnerMoveObserver(void* nativeOwner,void* context) noexcept;
// All coordinates come from the same Win32 desktop space, independent of JUCE
// component-relative coordinates and DPI changes while the popup is moving.
struct PopupDragPoint { int x=0,y=0; };
bool getPopupWindowPosition(void* nativePopup, PopupDragPoint&) noexcept;
bool getPopupCursorPosition(PopupDragPoint&) noexcept;
bool isPopupPrimaryButtonDown() noexcept;
// Start a real system move from a caption drawn in another child HWND.
bool postPopupCaptionMove(void* nativePopup) noexcept;
struct PopupDragAnchor { double x=.5,y=.5; };
bool beginPopupDrag(void* nativePopup,PopupDragPoint cursor,PopupDragAnchor&) noexcept;
bool movePopupDuringDrag(void* nativePopup,PopupDragPoint cursor,PopupDragAnchor) noexcept;
bool ensureOwnedPopupVisible(void* nativePopup, void* nativeMixer) noexcept;
// Raise only a visible owned peer, preserving focus, bounds and owner order.
bool raiseOwnedPopup(void* nativePopup, void* nativeMixer) noexcept;
} // namespace armix::ui::win32
#endif
