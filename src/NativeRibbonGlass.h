// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::ribbon_glass
{
// Native title and command chrome only. Paint the material in local JUCE
// coordinates with no cached image, filter, timer or extra compositing layer.
inline void drawBand (juce::Graphics& g, juce::Rectangle<int> bounds, bool title = false)
{
    if (bounds.isEmpty()) return;
    const float top = float(bounds.getY()), bottom = float(bounds.getBottom());
    const auto left = float(bounds.getX()), right = float(bounds.getRight());
    juce::ColourGradient glass(juce::Colour(title ? 0xff11191e : 0xff0e171c), 0.0f, top,
                                juce::Colour(title ? 0xff0b1216 : 0xff04090c), 0.0f, bottom, false);
    glass.addColour(title ? 0.48 : 0.28, juce::Colour(title ? 0xff070c10 : 0xff0a1115));
    g.setGradientFill(glass);
    g.fillRect(bounds);
    g.setColour(juce::Colour(0x2496b8c5));
    g.drawHorizontalLine(bounds.getY(), left, right);
    g.setColour(juce::Colour(0xff010204));
    g.drawHorizontalLine(bounds.getBottom() - 1, left, right);
}

// Shipped Clean Ribbon V6 material, from compose_operator_ux.py. Keep this
// separate from the experimental glass used by other native panels.
inline void drawDesktopRibbon(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    if(bounds.isEmpty())return;
    const float y=float(bounds.getY()), bottom=float(bounds.getBottom());
    juce::ColourGradient fill(juce::Colour(0xff101519),0,y,juce::Colour(0xff0c0f11),0,bottom,false);
    fill.addColour(.75,juce::Colour(0xff090c0e));
    g.setGradientFill(fill);g.fillRect(bounds);
    g.setColour(juce::Colour(0x14e0edff));g.drawHorizontalLine(bounds.getY(),float(bounds.getX()),float(bounds.getRight()));
    g.setColour(juce::Colour(0xff41474b));g.drawHorizontalLine(bounds.getBottom()-1,float(bounds.getX()),float(bounds.getRight()));
}

inline void drawDesktopPill(juce::Graphics& g,juce::Rectangle<float> b,juce::Colour accent,
                            bool selected,bool enabled,bool hover,bool down)
{
    if(b.isEmpty())return;
    const auto radius=b.getHeight()*.5f;
    const auto upper=juce::Colour(0xff1b2c36).interpolatedWith(accent,enabled?(down?.45f:hover?.25f:selected?.16f:0.f):0.f);
    const auto lower=juce::Colour(0xff14222a).interpolatedWith(accent,enabled&&selected?.12f:0.f);
    g.setGradientFill(juce::ColourGradient(upper,0,b.getY(),lower,0,b.getBottom(),false));
    g.fillRoundedRectangle(b,radius);
    g.setColour(juce::Colour(0xff405661).interpolatedWith(accent,enabled?(hover||down?.55f:selected?.30f:.08f):0.f));
    g.drawRoundedRectangle(b.reduced(.45f),radius-.45f,1.f);
}

inline void drawKey (juce::Graphics& g, juce::Rectangle<float> face,
                     bool enabled, bool selected, bool hover, bool pressed, bool focused,
                     juce::Colour accent = juce::Colour(0xff55d9f3), bool pill = false)
{
    if (face.getWidth() < 8.0f || face.getHeight() < 8.0f) return;
    hover &= enabled; pressed &= enabled; focused &= enabled;
    const bool focusLight = focused && !pressed;
    const float radius = pill ? face.getHeight()*0.5f : 3.0f;
    const auto rim = juce::Colour(0xffc9ecf8);
    const float topInk = !enabled ? 0.018f : pressed ? 0.04f : hover ? 0.09f : selected ? 0.06f : 0.045f;
    const auto base = selected && enabled ? accent : rim;
    if (pill)
    {
        juce::ColourGradient depth(juce::Colour(0x041fecff), 0.0f, face.getY(),
                                   juce::Colour(0x7d010305), 0.0f, face.getBottom(), false);
        depth.addColour(.34,juce::Colour(0x66010305));
        depth.addColour(.78,juce::Colour(0xa3010305));
        g.setGradientFill(depth);g.fillRoundedRectangle(face,radius);
    }
    g.setGradientFill(juce::ColourGradient(base.withAlpha(topInk), 0.0f, face.getY(),
                                           rim.withAlpha(0.0f), 0.0f, face.getBottom(), false));
    g.fillRoundedRectangle(face, radius);
    if (pressed)
    {
        const auto centre = juce::Point<float>(face.getCentreX(), face.getY() + face.getHeight() * 0.48f);
        const auto spread = juce::jmax(face.getHeight() * 0.70f, face.getWidth() * 0.46f);
        juce::ColourGradient internal(accent.withAlpha(0.31f), centre,
                                      accent.withAlpha(0.0f), centre.translated(spread, 0.0f), true);
        internal.addColour(0.45, accent.withAlpha(0.15f));
        g.setGradientFill(internal);
        g.fillRoundedRectangle(face.reduced(0.7f), radius - 0.3f);
    }
    if (focusLight)
    {
        // One feathered optical pool, with no perimeter or borrowed hover light.
        // Scale in local coordinates so small caption keys and wide ribbon
        // commands also retain the same shape and an unchanged hit target.
        const auto pool = face.reduced(1.0f);
        const auto light = accent.interpolatedWith(rim, 0.46f);
        juce::ColourGradient soft(light.withAlpha(0.24f), 0.0f, 0.0f,
                                  light.withAlpha(0.0f), 1.0f, 0.0f, true);
        soft.addColour(0.37, light.withAlpha(0.17f));
        soft.addColour(0.66, light.withAlpha(0.075f));
        juce::Graphics::ScopedSaveState saved(g);
        g.addTransform(juce::AffineTransform::scale(pool.getWidth() * 0.5f,
                                                   pool.getHeight() * 0.5f)
                           .translated(pool.getCentreX(), pool.getCentreY()));
        g.setGradientFill(soft);
        g.fillEllipse(-1.0f, -1.0f, 2.0f, 2.0f);
    }
    else
    {
        // Edge reflection drops into a black seam, not an all-white outline.
        const float highlight = !enabled ? 0.11f : pressed ? 0.56f : hover ? 0.41f : 0.30f;
        juce::ColourGradient rimLight((pressed ? accent.interpolatedWith(rim, 0.28f) : rim).withAlpha(highlight),
                                     0.0f, face.getY(), juce::Colour(0xb5000204), 0.0f, face.getBottom(), false);
        rimLight.addColour(0.42, rim.withAlpha(enabled ? 0.10f : 0.04f));
        g.setGradientFill(rimLight);
        g.drawRoundedRectangle(face.reduced(0.5f), radius, 1.0f);
        const auto glint = juce::Rectangle<float>(face.getX() + 4.0f, face.getY() + 0.7f,
                                                face.getWidth() * 0.30f, 0.8f);
        g.setGradientFill(juce::ColourGradient(rim.withAlpha(enabled ? 0.23f : 0.07f), glint.getTopLeft(),
                                              rim.withAlpha(0.0f), glint.getTopRight(), false));
        g.fillRect(glint);
    }
    if (selected && !pill)
    {
        const auto rail = face.reduced(5.0f, 0.0f).withBottom(face.getBottom() - 2.0f);
        if (rail.getWidth() > 0.0f)
        {
            g.setColour(accent.withAlpha(!enabled ? 0.15f : pressed ? 0.87f : hover ? 0.68f : 0.53f));
            g.fillRect(rail.withTop(rail.getBottom() - 1.0f));
        }
    }
}
} // namespace armix::ribbon_glass
