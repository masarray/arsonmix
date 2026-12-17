// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::ui {
// Native counterpart of mixer-contextual-buttons.css ::after. Keep the
// CSS polygon, logical hitbox and icon viewport in sync (see parity test).
class FloatingCloseButton final : public juce::Button {
public:
    static constexpr int extent=24;
    static constexpr float iconExtent=22.f;
    static constexpr auto svgPath="M6.4,19L5,17.6L10.6,12L5,6.4L6.4,5L12,10.6L17.6,5L19,6.4L13.4,12L19,17.6L17.6,19L12,13.4L6.4,19Z";

    explicit FloatingCloseButton(const juce::String& accessibleName="Close")
        : Button(accessibleName) {
        setTitle(accessibleName);
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    // Use the same Close action and glyph on the wider machined Alosis header.
    void useMachinedLens() noexcept { machinedLens_=true; }
    void useGeq31Lens() noexcept { geq31Lens_=true; }

    void paintButton(juce::Graphics& g,bool over,bool down) override {
        const auto enabled=isEnabled();
        const bool pressed=enabled&&down,hover=enabled&&over;
        const auto hit=getLocalBounds().toFloat();
        const auto extent=juce::jmin(iconExtent,juce::jmin(hit.getWidth(),hit.getHeight())-2.f);
        if(extent<8.f)return;
        const auto face=machinedLens_?hit.reduced(.6f):hit.withSizeKeepingCentre(extent,extent);
        const auto top=pressed?0xff9d3044u:hover?0xff5c303du:geq31Lens_?0xff506b7bu:machinedLens_?0xff44343du:0xff34313cu;
        const auto bottom=pressed?0xff6b2033u:hover?0xff462631u:geq31Lens_?0xff213a48u:machinedLens_?0xff221820u:0xff292631u;
        const auto border=pressed?0xffffb1bdu:hover?0xffd67d90u:geq31Lens_?0xff899ba4u:machinedLens_?0x8fffaaa7u:0xff686071u;
        juce::Graphics::ScopedSaveState saved(g);
        if(!enabled)g.beginTransparencyLayer(.55f);
        const float radius=geq31Lens_?4.f:machinedLens_?6.f:5.f;
        if(pressed){
            g.setColour(juce::Colour(0xbaff3658u));
            g.drawRoundedRectangle(face.expanded(.55f),radius+.55f,1.5f);
        }
        g.setGradientFill(juce::ColourGradient(juce::Colour(top),0.f,face.getY(),
                         juce::Colour(bottom),0.f,face.getBottom(),false));
        g.fillRoundedRectangle(face,radius);
        g.setColour(juce::Colour(border));
        g.drawRoundedRectangle(face.reduced(.5f),radius-.5f,1.f);
        g.setColour(juce::Colour(hover?0x4fffd1d8u:0x22ffd1d8u));
        g.drawHorizontalLine(juce::roundToInt(face.getY()+2.f),face.getX()+5.f,face.getRight()-5.f);
        // A diffuse local light keeps keyboard focus visible even when a
        // faceplate clips the control, without outlining or moving the X.
        if(enabled&&!pressed&&!hover&&hasKeyboardFocus(false)){
            const auto c=face.getCentre();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xd0a2dce9u),c.x,c.y,
                juce::Colour(0x00a2dce9u),c.x+face.getWidth()*.49f,c.y,true));
            g.fillRoundedRectangle(face.reduced(1.f),3.f);
        }
        g.setColour(juce::Colour(machinedLens_&&!pressed?0xffffaaa7u:0xfff4f8fau));
        const auto glyphExtent=machinedLens_?18.f:extent;
        if(glyphExtent>0.f)
            g.fillPath(icon_,juce::AffineTransform::scale(glyphExtent/24.f)
                       .translated(hit.getCentreX()-glyphExtent*.5f,hit.getCentreY()-glyphExtent*.5f));
        if(!enabled)g.endTransparencyLayer();
    }
private:
    // Parse once per UI instance, never on repaint.
    const juce::Path icon_=juce::Drawable::parseSVGPath(svgPath);
    bool machinedLens_=false;
    bool geq31Lens_=false;
};
} // namespace armix::ui

namespace armix::ui {
// Use a JUCE-owned caption button, not an overlay on an OS close button.
// JUCE still owns window-drag, keyboard shortcuts and Close dispatch.
class FloatingCaptionLookAndFeel : public juce::LookAndFeel_V4 {
public:
    juce::Button* createDocumentWindowButton(int kind) override {
        if(kind==juce::DocumentWindow::closeButton)return new FloatingCloseButton;
        return juce::LookAndFeel_V4::createDocumentWindowButton(kind);
    }
    void positionDocumentWindowButtons(juce::DocumentWindow& window,int x,int y,int w,int h,
        juce::Button* min,juce::Button* max,juce::Button* close,bool onLeft) override {
        // Keep all other caption sizing/positioning under JUCE ownership.
        juce::LookAndFeel_V4::positionDocumentWindowButtons(window,x,y,w,h,min,max,close,onLeft);
        if(close!=nullptr){
            constexpr auto size=FloatingCloseButton::extent;
            close->setBounds(onLeft?x+6:x+w-size-6,y+(h-size)/2,size,size);
            close->setWantsKeyboardFocus(true); // DocumentWindow defaults caption buttons to mouse-only
        }
    }
};
} // namespace armix::ui
