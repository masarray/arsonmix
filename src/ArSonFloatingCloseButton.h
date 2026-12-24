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

    using FacePainter=void(*)(juce::Graphics&,juce::Rectangle<float>,bool,bool,bool,bool);
    explicit FloatingCloseButton(const juce::String& accessibleName="Close",FacePainter painter=nullptr)
        : Button(accessibleName),facePainter_(painter) {
        setTitle(accessibleName);
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    // Legacy faceplate calls remain source-compatible; Close is now one face.
    void useMachinedLens() noexcept {}
    void useGeq31Lens() noexcept {}

    void paintButton(juce::Graphics& g,bool over,bool down) override {
        const auto enabled=isEnabled();
        if(facePainter_){facePainter_(g,getLocalBounds().toFloat(),enabled,over,down,hasKeyboardFocus(false));return;}
        const bool pressed=enabled&&down,hover=enabled&&over;
        const auto hit=getLocalBounds().toFloat();
        const auto extent=juce::jmin(iconExtent,juce::jmin(hit.getWidth(),hit.getHeight())-2.f);
        if(extent<8.f)return;
        const auto face=hit.withSizeKeepingCentre(extent,extent);
        // Palette matched to the approved WebView shared contextual buttons.
        const auto top=pressed?0xffef3e50u:hover?0xff633840u:0xff3e5866u;
        const auto bottom=pressed?0xffc52d40u:hover?0xff48292fu:0xff293e4bu;
        const auto border=pressed?0xffee8b93u:hover?0xffb27078u:0xff788d98u;
        juce::Graphics::ScopedSaveState saved(g);
        if(!enabled)g.beginTransparencyLayer(.55f);
        constexpr float radius=4.f;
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
        g.setColour(juce::Colour(0xfff4f8fau));
        const auto glyphExtent=extent;
        if(glyphExtent>0.f)
            g.fillPath(icon_,juce::AffineTransform::scale(glyphExtent/24.f)
                       .translated(hit.getCentreX()-glyphExtent*.5f,hit.getCentreY()-glyphExtent*.5f));
        if(!enabled)g.endTransparencyLayer();
    }
private:
    // Parse once per UI instance, never on repaint.
    const FacePainter facePainter_;
    const juce::Path icon_=juce::Drawable::parseSVGPath(svgPath);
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
