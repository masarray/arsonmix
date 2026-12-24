// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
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
 void paint(juce::Graphics& g) override {
  if(!transparentFaceplate_)juce::DocumentWindow::paint(g);
 }
 void paintOverChildren(juce::Graphics& g) override {
  if(!transparentFaceplate_)juce::DocumentWindow::paintOverChildren(g);
 }
private:
 bool transparentFaceplate_=false;
 bool contentOwnsChrome_=false;
};
} // namespace armix::ui
