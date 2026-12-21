// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeBuiltInFxBypassOverlay.h"

namespace armix::ui {
enum class FxCaptionPower { unavailable, bypassed, active, inheritedBypass };
enum class FxCaptionPowerFace { graphite, geq31Figma, limiterGreen, alosisMachined };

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

// The same optical state colours apply to every FX faceplate. Keep the
// old face arguments source-compatible; they are not palette overrides.
inline constexpr juce::uint32 fxCaptionOnGreen=0xff52ff78u;
inline constexpr juce::uint32 fxCaptionOffOrange=builtInFxBypassAmber;
struct SonKuCaptionInk { juce::Colour top,bottom,border,ink; };
inline SonKuCaptionInk sonKuCaptionInk(FxCaptionPower state,bool enabled,bool hover,bool down) {
    const bool active=state==FxCaptionPower::active;
    const bool bypassed=state==FxCaptionPower::bypassed||state==FxCaptionPower::inheritedBypass;
    const bool interactive=enabled&&(active||state==FxCaptionPower::bypassed);
    hover=hover&&interactive;down=down&&interactive;
    const auto ink=juce::Colour(bypassed?fxCaptionOffOrange:active?fxCaptionOnGreen:0xff7d8b90u);
    return {juce::Colour(active?(down?0xff214f36u:hover?0xff32644cu:0xff264936u):
                bypassed?(hover?0xff654028u:0xff503524u):0xff39444bu),
            juce::Colour(active?0xff112c21u:bypassed?0xff392820u:0xff1b2429u),
            active||bypassed?ink.withAlpha(active?.9f:hover?.74f:.58f):juce::Colour(0xff637179u),ink};
}

inline void paintFxCaptionPower(juce::Graphics& g,juce::Rectangle<float> bounds,
    FxCaptionPower state,bool hover,bool down,bool focus,
    FxCaptionPowerFace =FxCaptionPowerFace::graphite) {
    if(bounds.getWidth()<8.f||bounds.getHeight()<8.f)return;
    const bool active=state==FxCaptionPower::active;
    const bool bypassed=state==FxCaptionPower::bypassed||state==FxCaptionPower::inheritedBypass;
    const bool interactive=active||state==FxCaptionPower::bypassed;
    hover=hover&&interactive;down=down&&interactive;
    const auto palette=sonKuCaptionInk(state,true,hover,down);
    const auto r=bounds.reduced(1.f);
    const float radius=std::min(4.f,r.getHeight()*.24f);
    g.setColour(juce::Colour(0x81060b0f));
    g.fillRoundedRectangle(r.translated(0,.85f),radius);
    g.setGradientFill(juce::ColourGradient(palette.top,r.getTopLeft(),palette.bottom,r.getBottomLeft(),false));
    g.fillRoundedRectangle(r,radius);
    g.setColour(focus&&!active&&!bypassed?juce::Colour(0xffafd5d9):palette.border);
    g.drawRoundedRectangle(r,radius,active||focus?1.15f:.75f);
    g.setColour(juce::Colour(down?0x3506080bu:0x23ffffffu));
    g.drawHorizontalLine(int(r.getY()+2.f),r.getX()+4.f,r.getRight()-4.f);
    const float cx=r.getCentreX(),cy=r.getCentreY()+(down?.7f:0.f);
    const float scale=std::min(r.getWidth(),r.getHeight())/22.f;
    const float rr=6.f*scale;
    if(active||bypassed) {
        const auto light=palette.ink;
        g.setGradientFill(juce::ColourGradient(light.withAlpha(active?.36f:.23f),cx,cy,
            light.withAlpha(0.f),cx+10.f*scale,cy,true));
        g.fillEllipse(cx-10.f*scale,cy-10.f*scale,20.f*scale,20.f*scale);
    }
    juce::Path symbol;
    constexpr float angle=.77f;
    symbol.addCentredArc(cx,cy+.55f*scale,rr,rr,0.f,angle,juce::MathConstants<float>::twoPi-angle,true);
    symbol.startNewSubPath(cx,cy-8.f*scale);
    symbol.lineTo(cx,cy-.4f*scale);
    const auto stroke=[](float width){return juce::PathStrokeType(width,
        juce::PathStrokeType::curved,juce::PathStrokeType::rounded);};
    g.setColour(juce::Colour(0xc0091014));
    g.strokePath(symbol,stroke(2.3f*scale),juce::AffineTransform::translation(0,.35f));
    g.setColour(palette.ink);
    g.strokePath(symbol,stroke(1.75f*scale));
}
// Keep existing editor call sites on the same renderer. Disabling a command
// suppresses pointer feedback, not the last accepted ON/OFF indication.
inline void paintSonKuCaptionPower(juce::Graphics& g,juce::Rectangle<float> r,
    FxCaptionPower state,bool enabled,bool hover,bool down,bool focus,
    FxCaptionPowerFace face=FxCaptionPowerFace::graphite) {
    paintFxCaptionPower(g,r,state,enabled&&hover,enabled&&down,focus,face);
}
} // namespace armix::ui
