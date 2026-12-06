// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::native_mixer::prism {
// Figma 193:5255 / 198:5380. Solid backing is deliberate on platforms
// where owned desktop peers do not prove per-pixel translucency.
inline void surface(juce::Graphics& g,juce::Rectangle<float> b){
    juce::ColourGradient face(juce::Colour(0xff465058),b.getX(),b.getY(),
        juce::Colour(0xff1b262b),b.getRight(),b.getBottom(),false);
    face.addColour(.28,juce::Colour(0xff343f45));
    face.addColour(.66,juce::Colour(0xff283338));
    g.setGradientFill(face);g.fillRect(b);
}

inline void bezel(juce::Graphics& g,juce::Rectangle<float> bounds){
    if(bounds.getWidth()<48.f||bounds.getHeight()<48.f)return;
    juce::Graphics::ScopedSaveState guard(g);
    const auto b=bounds;
    juce::Path mask;mask.addRoundedRectangle(b,23.f);g.reduceClipRegion(mask);
    // A filled shoulder, not doubled strokes. At the sides the tint is
    // nearly clear, so the glass reads by transmitted light.
    juce::Path shoulder;shoulder.setUsingNonZeroWinding(false);
    shoulder.addRoundedRectangle(b,23.f);
    shoulder.addRoundedRectangle(b.reduced(8.f,9.f),16.f);
    juce::ColourGradient prism(juce::Colour(0x4deff9fb),0,b.getY(),
        juce::Colour(0x40d7ecf0),0,b.getBottom(),false);
    prism.addColour(.04,juce::Colour(0x24d6edf1));
    prism.addColour(.18,juce::Colour(0x0ab4d0d6));
    prism.addColour(.78,juce::Colour(0x0eb4cbd1));
    g.setGradientFill(prism);g.fillPath(shoulder);
    // One broad caustic hugging the convex lower lip. Geometry adapts to
    // width without scaling the radius; no per-frame blur or filter.
    juce::Path caustic;
    const float x=b.getX(),r=b.getRight(),y=b.getBottom(),l=juce::jmin(24.f,b.getWidth()*.25f);
    caustic.startNewSubPath(x,y-40.f);caustic.lineTo(x,y-l);
    caustic.quadraticTo(x,y,x+l,y);caustic.lineTo(r-l,y);
    caustic.quadraticTo(r,y,r,y-l);caustic.lineTo(r,y-40.f);
    caustic.quadraticTo(r-1.f,y-14.f,r-l-5.f,y-14.f);
    caustic.lineTo(x+l+5.f,y-14.f);caustic.quadraticTo(x+1.f,y-14.f,x,y-40.f);caustic.closeSubPath();
    juce::ColourGradient lower(juce::Colour(0x00d8f4f9),0,y-31.f,
        juce::Colour(0x70f3ffff),0,y,false);
    lower.addColour(.47,juce::Colour(0x12cceaf1));
    lower.addColour(.79,juce::Colour(0x3de1f7fb));
    g.setGradientFill(lower);g.fillPath(caustic);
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
