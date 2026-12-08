// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "NativeMixerArtworkBinary.h"

namespace armix::native_mixer::prism {
// Figma 193:5255: graphite pane (196:5290) is translucent; the
// shoulder/lower caustic (199:5423) is a separate original SVG.
inline void surface(juce::Graphics& g,juce::Rectangle<float> b,bool translucent=false){
    const auto ink=[translucent](juce::uint32 argb){
        const juce::Colour c(argb);
        return translucent?c:c.withAlpha(1.f);
    };
    // CSS gradient angle 120.8544 degrees; project full rectangular
    // extent onto its direction so the Figma stops remain DPI independent.
    constexpr float dx=.858479f,dy=.512850f;
    const float half=.5f*(dx*b.getWidth()+dy*b.getHeight());
    const auto center=b.getCentre(),axis=juce::Point<float>{dx*half,dy*half};
    // Dense smoked crystal: retain optical depth without showing mixer text
    // through the Player face. The original SVG bezel remains independent.
    const auto first=ink(0xed555b60),last=ink(0xf21a1f23);
    juce::ColourGradient face(first,center-axis,last,center+axis,false);
    face.addColour(.099291,first);
    face.addColour(.304960,ink(0xe8353b40));
    face.addColour(.541840,ink(0xec242a2e));
    face.addColour(.808510,last);
    g.setGradientFill(face);
    if(translucent)g.fillRoundedRectangle(b,22.f);
    else g.fillRect(b);
}

inline std::unique_ptr<juce::Drawable> svg(const char* source,int bytes){
    if(auto xml=juce::parseXML(juce::String::fromUTF8(source,bytes)))
        return juce::Drawable::createFromSVG(*xml);
    return {};
}
inline void bezel(juce::Graphics& g,juce::Rectangle<float> bounds){
    if(bounds.getWidth()<48.f||bounds.getHeight()<48.f)return;
    using namespace NativeMixerArtworkBinary;
    static const auto edge=svg(player_prism_bezel_svg,player_prism_bezel_svgSize);
    if(edge)edge->draw(g,1.f,juce::AffineTransform::scale(bounds.getWidth()/452.f,bounds.getHeight()/684.f)
                                  .translated(bounds.getX(),bounds.getY()));
}
inline void brand(juce::Graphics& g,juce::Rectangle<float> lens){
    using namespace NativeMixerArtworkBinary;
    static const auto face=svg(player_prism_brand_svg,player_prism_brand_svgSize);
    static const auto glyph=svg(player_prism_brand_glyph_svg,player_prism_brand_glyph_svgSize);
    if(face)face->drawWithin(g,lens,juce::RectanglePlacement::centred,1.f);
    if(glyph)glyph->drawWithin(g,lens.withSizeKeepingCentre(13.f,13.f),juce::RectanglePlacement::centred,1.f);
}

inline juce::Rectangle<float> disc(juce::Graphics& g,juce::Rectangle<float> b,
                                   bool enabled,bool hover,bool down,bool active){
    if(b.isEmpty())return b;
    const auto pressed=enabled&&down;
    const auto warmed=enabled&&(hover||active||pressed);
    b.translate(0,pressed?1.5f:0.f);b=b.reduced(pressed?1.f:0.f);
    g.setColour(juce::Colour(0x8620323a));g.fillEllipse(b.translated(-.6f,1.7f));
    juce::ColourGradient glass(juce::Colour(warmed?0xff7da39f:0xff70868e),b.getX(),b.getY(),
        juce::Colour(active&&enabled?0xff416f64:0xff42575f),b.getRight(),b.getBottom(),false);
    glass.addColour(.50,juce::Colour(pressed?0xff688e83:0xff4b626a));
    g.setGradientFill(glass);g.fillEllipse(b);
    {
        juce::Graphics::ScopedSaveState guard(g);
        juce::Path clip;clip.addEllipse(b);g.reduceClipRegion(clip);
        // Same curved diagonal facet as the Figma lens; parse once.
        static const auto facet=juce::Drawable::parseSVGPath(
            "M1.55 35.55 C15.9 28.3 32.8 20.25 54.35 14.1 A29 29 0 0 0 1.55 35.55Z");
        const auto transform=juce::AffineTransform::scale(b.getWidth()/60.f,b.getHeight()/60.f)
            .translated(b.getX(),b.getY());
        g.setGradientFill(juce::ColourGradient(juce::Colour(warmed?0x65f0ffff:0x36f0ffff),0,b.getY(),
            juce::Colour(0x15e6fbfc),0,b.getCentreY(),false));
        g.fillPath(facet,transform);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colour(warmed?0xe1dcfff4:0xb8e3eef0),0,b.getY(),
        juce::Colour(enabled?0xaadff6f4:0x49c0d0d3),0,b.getBottom(),false));
    g.drawEllipse(b.reduced(.5f),1.05f);
    return b;
}
}
