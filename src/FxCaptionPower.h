// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBuiltInFxBypassOverlay.h"

namespace armix::ui {
enum class FxCaptionPower { unavailable, bypassed, active, inheritedBypass };
enum class FxCaptionPowerFace { graphite, geq31Figma };

// The readback, not the click or temporary command availability, owns the lamp.
constexpr FxCaptionPower captionPowerFromReadback(bool known, BuiltInFxBypass bypass) noexcept {
    if (!known) return FxCaptionPower::unavailable;
    switch (bypass) {
        case BuiltInFxBypass::none: return FxCaptionPower::active;
        case BuiltInFxBypass::insert: return FxCaptionPower::bypassed;
        case BuiltInFxBypass::rack:
        case BuiltInFxBypass::global: return FxCaptionPower::inheritedBypass;
    }
    return FxCaptionPower::unavailable;
}

// Conventional caption key. Its mask/hitbox stays fixed; hover and press
// move light inside the graphite face, not the whole caption or layout.
inline void paintFxCaptionPower(juce::Graphics& g,juce::Rectangle<float> bounds,
    FxCaptionPower state,bool hover,bool down,bool focus,
    FxCaptionPowerFace face=FxCaptionPowerFace::graphite) {
    if(bounds.getWidth()<8.f||bounds.getHeight()<8.f)return;
    const bool active=state==FxCaptionPower::active;
    const bool inherited=state==FxCaptionPower::inheritedBypass;
    const bool interactive=active||state==FxCaptionPower::bypassed;
    hover=hover&&interactive;down=down&&interactive;
    const bool figmaGreen=active&&face==FxCaptionPowerFace::geq31Figma;
    const auto r=bounds.reduced(1.f);
    const float radius=std::min(5.f,r.getHeight()*.24f);
    g.setColour(juce::Colour(0x81060b0f));
    g.fillRoundedRectangle(r.translated(0,.85f),radius);
    const auto head=juce::Colour(down?0xff212b30u:hover?0xff414d53u:figmaGreen?0xff304c43u:0xff343e44u);
    const auto foot=juce::Colour(down?0xff192226u:0xff1b2429u);
    g.setGradientFill(juce::ColourGradient(head,r.getX(),r.getY(),
        foot,r.getX(),r.getBottom(),false));
    g.fillRoundedRectangle(r,radius);
    g.setColour(juce::Colour(focus?0xbbb0d6d7u:0xff637179u));
    g.drawRoundedRectangle(r,radius,focus?1.15f:.75f);
    g.setColour(juce::Colour(down?0x3506080bu:0x23ffffffu));
    g.drawHorizontalLine(int(r.getY()+2.f),r.getX()+4.f,r.getRight()-4.f);
    const float cx=r.getCentreX(),cy=r.getCentreY()+(down?.8f:0.f);
    const float scale=std::min(r.getWidth(),r.getHeight())/22.f;
    const float rr=6.f*scale;
    const auto ink=juce::Colour(figmaGreen?0xff38f568u:active?0xffa0e8c4u:inherited?0xffe9be83u:
        interactive?0xffc0ccd0u:0xff7d8b90u);
    if(active||inherited) {
        g.setGradientFill(juce::ColourGradient(ink.withAlpha(figmaGreen?.28f:active?.18f:.10f),cx,cy,
            ink.withAlpha(0.f),cx+9.f*scale,cy,true));
        g.fillEllipse(cx-9.f*scale,cy-9.f*scale,18.f*scale,18.f*scale);
    }
    juce::Path symbol;
    constexpr float angle=.77f;
    symbol.addCentredArc(cx,cy+.55f*scale,rr,rr,0.f,angle,
        juce::MathConstants<float>::twoPi-angle,true);
    symbol.startNewSubPath(cx,cy-8.f*scale);
    symbol.lineTo(cx,cy-.4f*scale);
    const auto stroke=[](float w){return juce::PathStrokeType(w,
        juce::PathStrokeType::curved,juce::PathStrokeType::rounded);};
    g.setColour(juce::Colour(0xc0091014));
    g.strokePath(symbol,stroke(2.3f*scale),juce::AffineTransform::translation(0,.35f));
    g.setColour(ink);
    g.strokePath(symbol,stroke(1.55f*scale));
}
} // namespace armix::ui
