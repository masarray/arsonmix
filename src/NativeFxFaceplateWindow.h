// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "NativeFxWin32Owner.h"
#include "NativeArtworkSilhouette.h"
#include <utility>
namespace armix::ui {
// Compute once at the real client pixel size (including fractional DPI),
// using the same resampling quality as the editor artwork. The binary HWND
// boundary uses half-alpha coverage; the photographic PNG remains untouched.
inline std::vector<ArtworkRegionRect> hardwareArtworkRegion(const juce::Image& photo,int width,int height) {
 if(!photo.isValid()||!photo.hasAlphaChannel()||width<=0||height<=0)return {};
 const auto scaled=photo.rescaled(width,height,juce::Graphics::highResamplingQuality);
 juce::Image::BitmapData bits(scaled,juce::Image::BitmapData::readOnly);
 std::vector<unsigned char> alpha(std::size_t(width)*std::size_t(height));
 for(int y=0;y<height;++y)for(int x=0;x<width;++x)
  alpha[std::size_t(y)*std::size_t(width)+std::size_t(x)]=bits.getPixelColour(x,y).getAlpha();
 return artwork::silhouetteFromAlpha(std::move(alpha),width,height);
}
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
 void setTransparentFaceplate(juce::Image artwork) {
  transparentFaceplate_=true;
#if defined(_WIN32)
  hardwareArtwork_=std::move(artwork);
  artworkPeer_=nullptr;artworkApplied_=false;
#else
  juce::ignoreUnused(artwork);
#endif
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
 void refreshHardwareFaceplateRegion() {
#if defined(_WIN32)
  if(!nativeHardwareRegion_)return;
  if(auto* peer=getPeer()){
   auto* hwnd=peer->getNativeHandle();
   const auto pixels=win32::hardwareWindowClientPixels(hwnd);
   if(pixels.width<=0||pixels.height<=0)return;
   if(hwnd!=artworkPeer_||pixels!=artworkPixels_){
    artworkRects_=hardwareArtworkRegion(hardwareArtwork_,pixels.width,pixels.height);
    artworkPeer_=hwnd;artworkPixels_=pixels;artworkApplied_=false;
   }
   // Moving and repainting the same client never re-scans the PNG or
   // invalidates the compositor. A failed native apply may retry the cache.
   if(!artworkApplied_&&!artworkRects_.empty())
    artworkApplied_=win32::clipHardwareArtworkWindow(hwnd,pixels,artworkRects_.data(),unsigned(artworkRects_.size()));
  }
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
#if defined(_WIN32)
 juce::Image hardwareArtwork_;
 void* artworkPeer_=nullptr;
 win32::HardwareClientPixels artworkPixels_{};
 std::vector<ArtworkRegionRect> artworkRects_;
 bool artworkApplied_=false;
#endif
 bool transparentFaceplate_=false;
 bool nativeHardwareRegion_=false;
 bool contentOwnsChrome_=false;
};
} // namespace armix::ui
