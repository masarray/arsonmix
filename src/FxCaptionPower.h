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

// Conventional caption key. Its mask/hitbox stays fixed; hover and press
// move light inside the graphite face, not the whole caption or layout.
inline void paintFxCaptionPower(juce::Graphics& g,juce::Rectangle<float> bounds,
    FxCaptionPower state,bool hover,bool down,bool focus,
    FxCaptionPowerFace face=FxCaptionPowerFace::graphite) {
    if(bounds.getWidth()<8.f||bounds.getHeight()<8.f)return;
    const bool active=state==FxCaptionPower::active;
    const bool bypassed=state==FxCaptionPower::bypassed||state==FxCaptionPower::inheritedBypass;
    const bool interactive=active||state==FxCaptionPower::bypassed;
    hover=hover&&interactive;down=down&&interactive;
    const bool geqGreen=active&&face==FxCaptionPowerFace::geq31Figma;
    const bool limiterGreen=active&&face==FxCaptionPowerFace::limiterGreen;
    const bool alosis=face==FxCaptionPowerFace::alosisMachined;
    const bool figmaGreen=active&&(face==FxCaptionPowerFace::geq31Figma||limiterGreen||alosis);
    const auto r=bounds.reduced(alosis?.6f:1.f);
    const float radius=std::min(face==FxCaptionPowerFace::geq31Figma?4.f:alosis?6.f:5.f,r.getHeight()*.24f);
    g.setColour(juce::Colour(0x81060b0f));
    g.fillRoundedRectangle(r.translated(0,.85f),radius);
    const auto head=juce::Colour(bypassed?(hover?0xff593b27u:0xff503524u):
        active?(geqGreen?(down?0xff214f36u:hover?0xff32644cu:0xff264936u):alosis?(down?0xff253e36u:hover?0xff33584au:0xff294640u):limiterGreen?(down?0xff245434u:hover?0xff2a6e44u:0xff235539u):
            (down?0xff244f5du:hover?0xff326b7eu:0xff285969u)):0xff343e44u);
    const auto foot=juce::Colour(bypassed?0xff392820u:active?(geqGreen?0xff112c21u:alosis?0xff121f20u:limiterGreen?0xff173b28u:0xff214653u):0xff1b2429u);
    g.setGradientFill(juce::ColourGradient(head,r.getX(),r.getY(),
        foot,r.getX(),r.getBottom(),false));
    g.fillRoundedRectangle(r,radius);
    const auto ink=juce::Colour(bypassed?builtInFxBypassAmber:active?(geqGreen?0xff52ff78u:alosis?0xffa7ffdbu:limiterGreen?0xff91ffadu:0xffadf8ffu):0xff7d8b90u);
    g.setColour((active||bypassed)?ink.withAlpha(active?(alosis?.56f:.92f):hover?.74f:.58f):
        juce::Colour(focus?0xbbb0d6d7u:0xff637179u));
    g.drawRoundedRectangle(r,radius,active||focus?1.15f:.75f);
    g.setColour(juce::Colour(down?0x3506080bu:0x23ffffffu));
    g.drawHorizontalLine(int(r.getY()+2.f),r.getX()+4.f,r.getRight()-4.f);
    const float cx=r.getCentreX(),cy=r.getCentreY()+(down?.8f:0.f);
    const float scale=alosis?1.10f:std::min(r.getWidth(),r.getHeight())/22.f;
    const float rr=6.f*scale;
    if(active) {
        const auto cyan=juce::Colour(figmaGreen?0xff38f568u:0xff23dcffu);
        g.setGradientFill(juce::ColourGradient(cyan.withAlpha(down?.75f:hover?.65f:alosis?.22f:.54f),cx,cy,
            cyan.withAlpha(0.f),cx+11.f*scale,cy,true));
        g.fillEllipse(cx-11.f*scale,cy-11.f*scale,22.f*scale,22.f*scale);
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
    g.strokePath(symbol,stroke((geqGreen?1.75f:1.55f)*scale));
}
// Kept for the flagship palette inspection and existing native test API.
struct SonKuCaptionInk { juce::Colour top,bottom,border,ink; };
inline SonKuCaptionInk sonKuCaptionInk(FxCaptionPower state,bool enabled,bool hover,bool down) {
    hover=enabled&&hover;down=enabled&&down;
    const bool bypassed=state==FxCaptionPower::bypassed||state==FxCaptionPower::inheritedBypass;
    const bool active=state==FxCaptionPower::active;
    const auto ink=juce::Colour(bypassed?builtInFxBypassAmber:active?0xffadf8ffu:0xff7d8b90u);
    return {juce::Colour(bypassed?(hover?0xff593b27u:0xff503524u):
                active?(down?0xff244f5du:hover?0xff326b7eu:0xff285969u):0xff343e44u),
            juce::Colour(bypassed?0xff392820u:active?0xff214653u:0xff1b2429u),
            ink.withAlpha(active?.92f:hover?.74f:.58f),ink};
}

// Keep existing editor call sites on the same renderer. Disabling a command
// suppresses pointer feedback, not the last accepted ON/OFF indication.
inline void paintSonKuCaptionPower(juce::Graphics& g,juce::Rectangle<float> r,
    FxCaptionPower state,bool enabled,bool hover,bool down,bool focus,
    FxCaptionPowerFace face=FxCaptionPowerFace::graphite) {
    paintFxCaptionPower(g,r,state,enabled&&hover,enabled&&down,focus,face);
}
} // namespace armix::ui
