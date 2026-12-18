// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>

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
    // Figma 37:3896: use the command surface gradient, not the
    // near-black titlebar material. Preserve the machined lower seam.
    juce::ColourGradient fill(juce::Colour(0xff1a262e),0,y,juce::Colour(0xff090d0f),0,bottom,false);
    g.setGradientFill(fill);g.fillRect(bounds);
    g.setColour(juce::Colour(0x14e0edff));g.drawHorizontalLine(bounds.getY(),float(bounds.getX()),float(bounds.getRight()));
    g.setColour(juce::Colour(0xff41474b));g.drawHorizontalLine(bounds.getBottom()-1,float(bounds.getX()),float(bounds.getRight()));
}

enum class DesktopKey { command, bank, dropdown, figmaDropdown, segment, power, add };

// Flat Crystal in scripts/clean_ribbon_v6.css: planar face, directional
// one-pixel rim, inner seal and two hard sidewalls. Nothing extends the hitbox
// or creates a blurred layer. Keep text and glyphs on the same press offset.
inline int desktopKeyTravel(DesktopKey kind, bool enabled, bool down) noexcept
{
    return enabled&&down&&kind!=DesktopKey::dropdown&&kind!=DesktopKey::figmaDropdown&&kind!=DesktopKey::segment?1:0;
}
inline void drawDesktopPill(juce::Graphics& g, juce::Rectangle<float> b, DesktopKey kind,
                            bool selected, bool enabled, bool hover, bool down, bool focus)
{
    if(b.getWidth()<12||b.getHeight()<12)return;
    hover&=enabled;down&=enabled;
    if(kind==DesktopKey::figmaDropdown){
        // Figma 37:3911 / 37:3938: machined 5px corners and the same
        // 28px slot as its neighbours. Compact keeps the Beta.2 pill.
        const auto face=b.withTrimmedBottom(2.f).reduced(.5f);
        constexpr float radius=5.f;
        const auto ink=[&](std::uint32_t argb){
            auto c=juce::Colour(argb);
            if(!enabled)return juce::Colour(0xff101519).interpolatedWith(c,.64f);
            if(down)return c.darker(.11f);
            return hover?c.brighter(.09f):c;
        };
        g.setColour(ink(0xff344c5b));g.fillRoundedRectangle(face.translated(0,2.f),radius);
        g.setColour(ink(0xff668492));g.fillRoundedRectangle(face.translated(0,1.f),radius);
        juce::ColourGradient body(ink(0xff30383c),face.getTopLeft(),
                                 ink(0xff151c20),face.getBottomLeft(),false);
        body.addColour(.24,ink(0xff20292e));
        g.setGradientFill(body);g.fillRoundedRectangle(face,radius);
        g.setColour(ink(0xff597787));g.drawRoundedRectangle(face,radius,1.f);
        if(focus&&enabled){
            const auto c=face.getCentre();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0x3a9de6f3),c,
                juce::Colours::transparentBlack,c.translated(face.getHeight(),0),true));
            g.fillRoundedRectangle(face.reduced(1.f),radius-1.f);
        }
        return;
    }
    // Gain and FX Rack share one recessed enclosure. Only the selected
    // segment gets a cap; the unselected label is not a second raised key.
    if(kind==DesktopKey::segment&&!selected){
        if(hover||down||focus){
            const auto area=b.reduced(1.f);
            const auto c=area.getCentre();
            g.setGradientFill(juce::ColourGradient(juce::Colour(focus?0x3d9de6f3:down?0x1b8fb4c4:0x298fb4c4),
                c,juce::Colours::transparentBlack,c.translated(area.getWidth()*.55f,0),true));
            g.fillRoundedRectangle(area,area.getHeight()*.5f);
        }
        return;
    }
    auto plane=juce::Colour(0xff172a34);
    auto side=juce::Colour(0xff7899a9);
    auto rimStart=juce::Colour(0xfff0fbff);
    auto rimEnd=juce::Colour(0xffc6e4ef);
    auto rimMiddle=juce::Colour(0xff3d5867);
    if(kind==DesktopKey::bank){
        plane=juce::Colour(!enabled?0xff1b2e39:down?0xff416776:hover?0xff315363:0xff233e4c);
        rimStart=rimEnd=rimMiddle=juce::Colour(!enabled?0xff405a67:down?0xff9ad8e4:hover?0xff80b6c7:0xff557585);
        side=juce::Colour(0xff668492);
    }else if(kind==DesktopKey::dropdown){
        plane=juce::Colour(0xff192a34);
        rimStart=rimEnd=rimMiddle=juce::Colour(hover?0xff9cc9da:0xff597787);
        side=juce::Colour(0xff668492);
    }else if(kind==DesktopKey::power&&selected){
        plane=juce::Colour(0xff193c2f);
        rimStart=juce::Colour(0xffc0ecd3);rimMiddle=juce::Colour(0xff335e4b);rimEnd=juce::Colour(0xff83bba0);
        side=juce::Colour(0xff69a98b);
    }else if(selected){
        plane=juce::Colour(kind==DesktopKey::segment?0xff284957:0xff153c49);
        rimStart=juce::Colour(0xffc2f6ff);rimMiddle=juce::Colour(0xff307487);rimEnd=juce::Colour(0xff86d8e5);
        side=juce::Colour(0xff65adba);
    }else if(kind==DesktopKey::add){
        plane=juce::Colour(0xff1d3340);
        rimStart=juce::Colour(0xffbedfe9);rimMiddle=juce::Colour(0xff345c6e);rimEnd=juce::Colour(0xff80b3c3);
    }
    if(hover&&!down&&kind!=DesktopKey::bank)plane=plane.interpolatedWith(juce::Colour(0xffb8e2f6),.07f);
    if(down&&kind!=DesktopKey::bank)plane=plane.interpolatedWith(juce::Colour(0xff040d18),.24f);
    const auto dim=[&](juce::Colour c){
        return enabled?c:juce::Colour(0xff101519).interpolatedWith(c,kind==DesktopKey::bank?.8f:.48f);
    };
    const float wall=kind==DesktopKey::segment?1.f:2.f;
    auto shaped=b.reduced(.5f,0.f).withTrimmedBottom(wall);
    if(kind==DesktopKey::bank){
        // Centre a true circle in the cap area, even if a parent gives it a rectangular slot.
        const auto diameter=std::min(shaped.getWidth(),shaped.getHeight());
        shaped=shaped.withSizeKeepingCentre(diameter,diameter);
    }
    shaped.translate(0.f,float(desktopKeyTravel(kind,enabled,down)));
    const float radius=shaped.getHeight()*.5f;
    g.setColour(dim(juce::Colour(0xff344c5b)));
    g.fillRoundedRectangle(shaped.translated(0,down?1.f:wall),radius);
    if(!down){
        g.setColour(dim(side));
        g.fillRoundedRectangle(shaped.translated(0,1.f),radius);
    }
    const auto centre=shaped.getCentre();
    const auto delta=juce::Point<float>{.42262f,.90631f};
    const float span=(shaped.getWidth()*delta.x+shaped.getHeight()*delta.y)*.5f;
    juce::ColourGradient rim(dim(rimStart),centre-delta*span,dim(rimEnd),centre+delta*span,false);
    if(kind==DesktopKey::command||kind==DesktopKey::add){
        rim.addColour(.17,dim(juce::Colour(0xffb2cbd8)));
        rim.addColour(.32,dim(juce::Colour(0xff658695)));
        rim.addColour(.77,dim(juce::Colour(0xff6b8c9d)));
    }
    rim.addColour(.54,dim(rimMiddle));
    g.setGradientFill(rim);
    g.fillRoundedRectangle(shaped,radius);
    const auto face=shaped.reduced(1.f);
    g.setColour(dim(plane));g.fillRoundedRectangle(face,radius-1.f);
    juce::ColourGradient seal(dim(plane.overlaidWith(juce::Colour(down?0xcc07141c:hover?0x70f4fcff:0x60e8f8ff))),
        0,face.getY(),dim(plane),0,face.getBottom(),false);
    seal.addColour(.12,dim(plane));
    g.setGradientFill(seal);g.drawRoundedRectangle(face.reduced(.5f),radius-1.5f,1.f);
    if(focus&&enabled&&!down){
        const auto lightCentre=face.getCentre();
        juce::ColourGradient light(juce::Colour(0x409de6f3),lightCentre,juce::Colours::transparentBlack,
            lightCentre.translated(face.getHeight()*.75f,0),true);
        g.setGradientFill(light);g.fillRoundedRectangle(face.reduced(1.f),radius-2.f);
    }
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
