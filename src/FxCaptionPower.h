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
inline juce::Colour captionColour(unsigned rgb) {return juce::Colour(0xff000000u|rgb);}
struct SonKuCaptionInk {juce::Colour top,bottom,border,ink;};
inline SonKuCaptionInk sonKuCaptionInk(FxCaptionPower state,bool enabled,bool hover,bool down) {
    const auto palette=[](unsigned top,unsigned bottom,unsigned border,unsigned ink){
        return SonKuCaptionInk{captionColour(top),captionColour(bottom),captionColour(border),captionColour(ink)};
    };
    auto p=state==FxCaptionPower::active?palette(0x335c51,0x204539,0x428969,0x76f0b9):
        state==FxCaptionPower::bypassed?palette(0x533b42,0x3a3039,0x83525a,0xe99b9f):
        state==FxCaptionPower::inheritedBypass?palette(0x544737,0x41382d,0x846948,0xf0c483):
        palette(0x3a4751,0x2b3941,0x4b5d66,0x8498a4);
    if(enabled&&(down||hover)){
        // Distinct momentary feedback within the currently accepted state hue.
        // Do not preview the opposite ON/OFF state before acknowledgement.
        p.top=down?p.top.darker(.20f):p.top.brighter(.17f);
        p.bottom=down?p.bottom.darker(.23f):p.bottom.brighter(.17f);
        p.border=p.border.brighter(down?.35f:.20f);
        p.ink=p.ink.interpolatedWith(juce::Colours::white,down?.34f:.18f);
    }
    return p;
}
// 8D-SonKu flagship caption, shared without loading SonKu art or DSP.
inline void paintSonKuCaptionPower(juce::Graphics& g,juce::Rectangle<float> r,
FxCaptionPower state,bool enabled,bool hover,bool down,bool focus) {
    const auto p=sonKuCaptionInk(state,enabled,hover,down);
    const auto face=r.reduced(.8f);
    g.setGradientFill(juce::ColourGradient(p.top,0.f,face.getY(),p.bottom,0.f,face.getBottom(),false));
    g.fillRoundedRectangle(face,4.f);
    g.setColour(p.border);g.drawRoundedRectangle(face,4.f,1.f);
    if(enabled&&down){g.setColour(juce::Colours::black.withAlpha(.20f));g.drawRoundedRectangle(face.reduced(1.1f),3.f,1.f);}
    if(focus){g.setColour(captionColour(0x9cdbe7));g.drawRoundedRectangle(face.reduced(2.f),2.f,.9f);}
    const auto cx=r.getCentreX(),cy=r.getCentreY();
    g.setColour(p.ink);
    // Preserve the approved 20px Power artwork; Close uses shared chrome.
    juce::Path icon;
    icon.addCentredArc(cx,cy+.625f,6.875f,6.875f,0.f,.63f,juce::MathConstants<float>::twoPi-.63f,true);
    icon.startNewSubPath(cx,cy-9.375f);icon.lineTo(cx,cy-1.25f);
    g.strokePath(icon,juce::PathStrokeType(1.7f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
}
} // namespace armix::ui
