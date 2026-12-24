// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "NativeFxWin32Owner.h"
namespace armix::ui {
// Opt-in for an opaque, fixed-size native FX whose faceplate already owns
// all chrome. Other FX keep JUCE's original borders and sizing semantics.
// Configure on the message thread before setContentNonOwned/Owned.
class NativeFxFaceplateWindow : public juce::DocumentWindow {
public:
 using juce::DocumentWindow::DocumentWindow;
 void setContentOwnsChrome(bool owns) noexcept {contentOwnsChrome_=owns;}
 juce::BorderSize<int> getBorderThickness() const override {
  return contentOwnsChrome_?juce::BorderSize<int>{}:juce::DocumentWindow::getBorderThickness();
 }
 void setTransparentFaceplate() {
  transparentFaceplate_=true;
  // ResizableWindow::setBackgroundColour forcibly marks the window opaque
  // on backends that report no compositor, even for transparentBlack.
  // Set the actual colour ID, then the explicit component alpha policy.
  setColour(juce::ResizableWindow::backgroundColourId,juce::Colours::transparentBlack);
  setOpaque(false);setDropShadowEnabled(false);
 }
 // A Windows hard-edged photo faceplate needs one compositor, not a
 // per-pixel layered HWND AND an OS region. Build the ordinary opaque peer
 // only after chrome and the final content size have been configured.
 // On other platforms retain the existing transparent alpha path.
 void mountHardwareFaceplatePeer() {
#if defined(_WIN32)
  nativeHardwareRegion_=true;
  setOpaque(true);
#endif
  if(!isOnDesktop())addToDesktop();
  refreshHardwareFaceplateRegion();
 }
 void refreshHardwareFaceplateRegion() noexcept {
#if defined(_WIN32)
  if(nativeHardwareRegion_)if(auto* peer=getPeer())
   (void)win32::clipHardwareWindow(peer->getNativeHandle(),1860,70);
#endif
 }
 void paint(juce::Graphics& g) override {
  if(!transparentFaceplate_)juce::DocumentWindow::paint(g);
  else if(nativeHardwareRegion_)g.fillAll(juce::Colour(0xff03070b));
 }
 void paintOverChildren(juce::Graphics& g) override {
  if(!transparentFaceplate_)juce::DocumentWindow::paintOverChildren(g);
 }
private:
 bool transparentFaceplate_=false;
 bool nativeHardwareRegion_=false;
 bool contentOwnsChrome_=false;
};
} // namespace armix::ui
