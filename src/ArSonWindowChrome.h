// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#if defined(ARMIX_NATIVE_MIXER_PRIMARY)
#include "NativeRibbonGlass.h"
#endif

namespace armix::ui
{
// Shared native caption control (mixer and opted-in RappSon). No WebView2 command
// round trips for minimise, maximise, close, drag or OS window resizing.
class MixerCaptionButton final : public juce::Button
{
public:
    explicit MixerCaptionButton (int kind, float glyphSize = 12.0f) : Button ("ArSonMiX window control"), kind_ (kind), glyphSize_ (glyphSize)
    {
        // Exact operator-provided SVG path geometry, in its native 24x24 coordinates.
        const auto* iconPath = kind == juce::DocumentWindow::closeButton
            ? closePath_
            : kind == juce::DocumentWindow::minimiseButton
            ? "M6,21V19H18v2H6Z"
            : "M3,21V3H21V21H3Zm2-2H19V5H5V19Zm0,0V5V19Z";
        icon_ = load (iconPath);
        // Prebuild dark-ink SVGs once: bright green/yellow pressed faces
        // otherwise wash out the light icon. No SVG parse or recolour in paint.
        if (kind != juce::DocumentWindow::closeButton)
            pressedIcon_ = load (iconPath, kind == juce::DocumentWindow::minimiseButton
                ? "#103322" : "#37280e");
        if (kind == juce::DocumentWindow::maximiseButton)
        {
            constexpr auto* restorePath = "M8,3H21V16H18V6H8V3ZM3,8H16V21H3V8ZM6,11V18H13V11H6Z";
            restoreIcon_ = load (restorePath);
            pressedRestoreIcon_ = load (restorePath, "#37280e");
        }
        setTooltip (kind == juce::DocumentWindow::closeButton ? "Close" :
                    kind == juce::DocumentWindow::minimiseButton ? "Minimise" : "Maximise / restore");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    // Optional faceplate-specific complete state sprites. Default shared
    // caption palette/geometry remain unchanged for all existing callers.
    void setArtwork(juce::Image idle,juce::Image hover,juce::Image pressed)
    {
        idleArt_=std::move(idle);hoverArt_=std::move(hover);pressedArt_=std::move(pressed);repaint();
    }

    // Main mixer chrome only; other captions keep their accepted states.
    void useNeonPressedFace(bool enable)
    {
        if(neonPressedFace_==enable)return;
        neonPressedFace_=enable;
        if(enable&&kind_==juce::DocumentWindow::closeButton&&!neonCloseInk_)
            neonCloseInk_=load(closePath_,"#51131e");
        repaint();
    }

    // Opt in per editor; keep existing caption focus rendering elsewhere.
    void useHardwareFocusTone(bool enabled) {hardwareFocusTone_=enabled;repaint();}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        if(idleArt_.isValid())
        {
            const auto& im=down&&pressedArt_.isValid()?pressedArt_:over&&hoverArt_.isValid()?hoverArt_:idleArt_;
            juce::Graphics::ScopedSaveState guard(g);g.setOpacity(isEnabled()?1.f:.45f);
            g.drawImage(im,getLocalBounds().toFloat(),juce::RectanglePlacement::stretchToFit);
            if(hasKeyboardFocus(true)){
                const auto b=getLocalBounds().toFloat();
                if(hardwareFocusTone_){
                    if(isEnabled()&&!down){g.setColour(juce::Colour(0x18eee5d4));g.fillRoundedRectangle(b.reduced(5.f,4.f),3.f);}
                }else{g.setColour(juce::Colour(0xff68d9f2));g.drawHorizontalLine(int(b.getBottom()-3),b.getCentreX()-8,b.getCentreX()+8);}
            }
            return;
        }
        // Native window caption: semantic, low-glare hover followed by a
        // clearly lit pressed face. No animations, timers, CSS or WebView2.
        // Keep the existing 34 px click target and original SVG geometry.
#if defined(ARMIX_NATIVE_MIXER_PRIMARY)
        const auto tone = kind_ == juce::DocumentWindow::closeButton ? 0xfff06978u
                        : kind_ == juce::DocumentWindow::minimiseButton ? 0xff64dfa3u : 0xffffcc65u;
        const bool neonDown=neonPressedFace_&&isEnabled()&&down;
        const auto face=getLocalBounds().toFloat().reduced(2.0f,3.0f);
        if(neonDown)
        {
            const auto palette=paletteFor(kind_);
            // Tight edge halo with no live blur, polling or animation.
            const auto lamp=juce::Colour(tone);
            g.setColour(lamp.withAlpha(.18f));g.fillRoundedRectangle(face.expanded(1.75f),5.f);
            g.setColour(lamp.withAlpha(.36f));g.fillRoundedRectangle(face.expanded(.75f),4.f);
            juce::ColourGradient fill(palette.pressedEdge,0.f,face.getY(),
                palette.pressedFace,0.f,face.getBottom(),false);
            fill.addColour(.42,lamp);
            g.setGradientFill(fill);g.fillRoundedRectangle(face,3.5f);
            g.setColour(palette.pressedEdge.withAlpha(.86f));
            g.drawRoundedRectangle(face.reduced(.55f),3.f,1.1f);
        }
        else armix::ribbon_glass::drawKey(g,face,isEnabled(),false,over,down,hasKeyboardFocus(true),juce::Colour(tone));
#else
        if (over || down)
        {
            const auto palette = paletteFor (kind_);
            const auto face = getLocalBounds().toFloat().reduced (2.0f, 3.0f);
            g.setColour (down ? palette.pressedFace : palette.hoverFace);
            g.fillRoundedRectangle (face, 3.0f);
            g.setColour (down ? palette.pressedEdge : palette.hoverEdge);
            g.drawRoundedRectangle (face.reduced (0.5f), 3.0f, 1.0f);
        }
        if (hasKeyboardFocus (true))
        {
            g.setColour (juce::Colour (0xff68d9f2));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f, 2.5f), 3.0f, 1.0f);
        }
#endif
        auto* parent = findParentComponentOfClass<juce::DocumentWindow>();
        const bool restoring = kind_ == juce::DocumentWindow::maximiseButton &&
                               parent != nullptr && parent->isFullScreen();
#if defined(ARMIX_NATIVE_MIXER_PRIMARY)
        auto* image = restoring ? restoreIcon_.get() : icon_.get();
        if(neonDown)
        {
            if(restoring&&pressedRestoreIcon_)image=pressedRestoreIcon_.get();
            else if(kind_==juce::DocumentWindow::closeButton&&neonCloseInk_)image=neonCloseInk_.get();
            else if(pressedIcon_)image=pressedIcon_.get();
        }
#else
        auto* image = restoring
                    ? (down && pressedRestoreIcon_ != nullptr ? pressedRestoreIcon_.get() : restoreIcon_.get())
                    : (down && pressedIcon_ != nullptr ? pressedIcon_.get() : icon_.get());
#endif
        if (image != nullptr)
        {
            const auto b = getLocalBounds().toFloat();
            const auto size=juce::jlimit(1.0f,juce::jmax(1.0f,juce::jmin(b.getWidth(),b.getHeight())-4.0f),glyphSize_);
            image->drawWithin (g, { b.getCentreX() - size*.5f, b.getCentreY() - size*.5f, size, size },
                               juce::RectanglePlacement::centred, isEnabled() ? 1.0f : 0.45f);
        }
    }

private:
    struct CaptionPalette
    {
        juce::Colour hoverFace, hoverEdge, pressedFace, pressedEdge;
    };

    static constexpr auto* closePath_="M6.4,19L5,17.6L10.6,12L5,6.4L6.4,5L12,10.6L17.6,5L19,6.4L13.4,12L19,17.6L17.6,19L12,13.4L6.4,19Z";

    // Each action has one authoritative native palette. A dark hover
    // identifies the action without flashing; a bright press confirms it.
    // Minimise = green, maximise/restore = amber, close = red.
    // Pure value construction: no heap allocation or frame-driven repaint.
    static CaptionPalette paletteFor (int kind) noexcept
    {
        if (kind == juce::DocumentWindow::closeButton)
            return { juce::Colour (0xff5c3039), juce::Colour (0xffab5864),
                     juce::Colour (0xffef3e50), juce::Colour (0xffff8993) };
        if (kind == juce::DocumentWindow::minimiseButton)
            return { juce::Colour (0xff244e3a), juce::Colour (0xff4ead7a),
                     juce::Colour (0xff1fb76b), juce::Colour (0xff8be2b4) };
        // JUCE uses the same button for maximised and restored states;
        // choosing the icon depends on the real DocumentWindow state.
        return { juce::Colour (0xff584929), juce::Colour (0xffbc9544),
                 juce::Colour (0xffe5ae2b), juce::Colour (0xffffdf81) };
    }

    static std::unique_ptr<juce::Drawable> load (const char* path, const char* ink = "#dcecf2")
    {
        juce::String source ("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><path fill=\"");
        source << ink << "\" d=\"" << path << "\"/></svg>";
        if (auto xml = juce::XmlDocument::parse (source))
            return juce::Drawable::createFromSVG (*xml);
        return {};
    }
    bool hardwareFocusTone_=false,neonPressedFace_=false;
    juce::Image idleArt_,hoverArt_,pressedArt_;
    int kind_;
    float glyphSize_;
    std::unique_ptr<juce::Drawable> icon_, restoreIcon_, pressedIcon_, pressedRestoreIcon_, neonCloseInk_;
};

#ifndef ARMIX_CAPTION_BUTTON_ONLY
class MixerCaptionLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    // The larger native hit target is not a thick decorative bevel.
    void drawResizableWindowBorder (juce::Graphics& g, int w, int h,
                                    const juce::BorderSize<int>& border,
                                    juce::ResizableWindow& window) override
    {
        if (border.getTop() < 8)
        {
            juce::LookAndFeel_V4::drawResizableWindowBorder(g, w, h, border, window);
            return;
        }
        g.setColour (juce::Colour (0xff101921));
        g.fillRect (0, 0, w, border.getTop());
        g.fillRect (0, h - border.getBottom(), w, border.getBottom());
        g.fillRect (0, border.getTop(), border.getLeft(), h - border.getTopAndBottom());
        g.fillRect (w - border.getRight(), border.getTop(), border.getRight(), h - border.getTopAndBottom());
        g.setColour (juce::Colour (window.isActiveWindow() ? 0xff526977 : 0xff354957));
        g.drawRect (0, 0, w, h, 1);
    }

    juce::Button* createDocumentWindowButton (int kind) override
    {
        return new MixerCaptionButton (kind);
    }

    void positionDocumentWindowButtons (juce::DocumentWindow&, int x, int y, int w, int h,
                                        juce::Button* minimise, juce::Button* maximise,
                                        juce::Button* close, bool onLeft) override
    {
        constexpr int buttonWidth = 34;
        if (onLeft)
        {
            for (auto* button : { close, minimise, maximise })
                if (button != nullptr) { button->setBounds (x, y, buttonWidth, h); x += buttonWidth; }
        }
        else
        {
            x += w;
            for (auto* button : { close, maximise, minimise })
                if (button != nullptr) { x -= buttonWidth; button->setBounds (x, y, buttonWidth, h); }
        }
    }

    void drawDocumentWindowTitleBar (juce::DocumentWindow& window, juce::Graphics& g,
                                     int w, int h, int titleX, int titleW,
                                     const juce::Image* icon, bool) override
    {
#if defined(ARMIX_NATIVE_MIXER_PRIMARY)
        armix::ribbon_glass::drawBand(g,{0,0,w,h});
#else
        g.fillAll (juce::Colour (0xff112632));
        g.setColour (juce::Colour (0xff365b6b));
        g.drawHorizontalLine (h - 1, 0.0f, static_cast<float> (w));
#endif
        int x = juce::jmax (10, titleX + 9);
        if (icon != nullptr && icon->isValid())
        {
            g.drawImageWithin (*icon, x, (h - 16) / 2, 16, 16,
                               juce::RectanglePlacement::centred, false);
            x += 23;
        }
        const auto brandFont = juce::Font (juce::FontOptions { 13.0f });
        g.setFont (brandFont);
        const auto alpha = window.isActiveWindow() ? 1.0f : 0.72f;
        auto paintPart = [&] (const juce::String& word, juce::Colour colour)
        {
            // Real glyph advances: "ArSonMiX" is one continuous wordmark.
            const auto advance = juce::GlyphArrangement::getStringWidthInt (brandFont, word);
            g.setColour (colour.withMultipliedAlpha (alpha));
            g.drawText (word, x, 0, advance + 2, h, juce::Justification::centredLeft, false);
            x += advance;
        };
        paintPart ("Ar", juce::Colour (0xff48d5f3));
        paintPart ("Son", juce::Colour (0xffeff8fa));
        paintPart ("MiX", juce::Colour (0xffffad59));
        x += 15;
        const auto remaining = juce::jmax (0, titleX + titleW - x - 9);
        if (remaining > 80)
        {
            // The installed executable owns its version. It is stamped from
            // the verified release tag at build time, never a UI placeholder.
            // Show it first so narrowing the window clips the description,
            // not the operator's release identity.
            const auto subtitleFont = juce::Font (juce::FontOptions { 11.0f });
            g.setFont (subtitleFont);
            auto paintSubtitle = [&] (const juce::String& label, juce::Colour colour)
            {
                const auto available = juce::jmax (0, titleX + titleW - x - 9);
                if (available == 0)
                    return;
                const auto width = juce::jmin (available,
                    juce::GlyphArrangement::getStringWidthInt (subtitleFont, label) + 4);
                g.setColour (colour.withMultipliedAlpha (alpha));
                g.drawText (label, x, 0, width, h, juce::Justification::centredLeft, true);
                x += width;
            };
            // Only the application target carries the verified version stamp.
            // Native FX test executables share caption controls but do not
            // have an application release identity; do not invent one.
#if defined(JUCE_APPLICATION_VERSION_STRING)
            paintSubtitle (juce::String ("v") + JUCE_APPLICATION_VERSION_STRING,
                           juce::Colour (0xffe8f6fc));
#endif
            // Explicit Unicode code points prevent mojibake in MSVC builds.
            const auto separator = juce::String ("  ") +
                juce::String::charToString ((juce::juce_wchar) 0x00b7) + "  ";
            paintSubtitle (separator + "Open Source Premium Digital Mixer" + separator
                + juce::String::charToString ((juce::juce_wchar) 0x00a9) + " 2026 SonKuPik",
                juce::Colour (0xffc9e1e9));
        }
    }
};
#endif
} // namespace armix::ui
