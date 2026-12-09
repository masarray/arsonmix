// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <cmath>
#include <functional>
#include <utility>
#include "StartupSplashProgress.h"

// AURORA: independent message-thread presentation, not a startup owner.
// The circular surface has an alpha exterior on supported desktop peers.
// Retain the previous opaque first-frame guard if the hidden mixer cannot
// reach its authenticated GUI handshake promptly.
class ArSonMixStartupSplash final : public juce::Component,
                                    private juce::Timer
{
public:
    ArSonMixStartupSplash()
        : brand_ (juce::ImageFileFormat::loadFrom (
              BinaryData::arsonmix256_png,
              static_cast<size_t> (BinaryData::arsonmix256_pngSize)))
    {
        progress_.markAssetsDecoded (elapsedMs());
        setName ("ArSonMix loading");
        transparentPeer_ = juce::Desktop::canUseSemiTransparentWindows();
        opaqueCover_ = !transparentPeer_;
        setOpaque (opaqueCover_);
        centreWithSize (360, 360);
        addToDesktop (0);
        setAlwaysOnTop (true);
        setVisible (true);
        startTimerHz (30);
    }

    ~ArSonMixStartupSplash() override { stopTimer(); }

    // Called once on the message thread before the existing warm-peer tick.
    void beginPeerWarmup (juce::Rectangle<int> mixerBounds,
                          std::function<void(bool)> setMixerMasked)
    {
        mixerBounds_ = mixerBounds;
        maskMixer_ = std::move (setMixerMasked);
        if (transparentPeer_)
        {
            setBounds (mixerBounds.withSizeKeepingCentre (360, 360));
            warmupStartedMs_ = elapsedMs();
            maskMixer_ (true);
        }
        else
            activateOpaqueFallback();
        toFront (true);
    }

    void setStage (int stage)
    {
        if (progress_.advance (stage, elapsedMs()))
            repaint();
    }

    juce::String timingSummary() const
    {
        return "Splash timings (ms from construction; -1 = unobserved): assets="
            + juce::String (progress_.assetsDecodedMs(), 2)
            + ", paint=" + juce::String (progress_.firstPaintMs(), 2)
            + ", gui_handshake=" + juce::String (progress_.guiHandshakeMs(), 2)
            + ", native_handoff=" + juce::String (progress_.handoffMs(), 2)
            + ", opaque_fallback=" + juce::String (opaqueCover_ ? "yes" : "no");
    }

    void paint (juce::Graphics& g) override
    {
        // Clear all alpha pixels of the layered peer on every paint.
        g.fillAll (opaqueCover_ ? juce::Colour (0xff0b1823)
                                : juce::Colours::transparentBlack);
        if (getWidth() <= 0 || getHeight() <= 0)
            return;
        const auto width = static_cast<float> (getWidth());
        const auto height = static_cast<float> (getHeight());
        const auto scale = juce::jmin (1.0f, juce::jmin (width, height) / 360.0f);
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::scale (scale).translated (
            (width - 360.0f * scale) * 0.5f, (height - 360.0f * scale) * 0.5f));

        drawChassis (g);
        drawAuroraRing (g, elapsedMs());

        if (brand_.isValid())
        {
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImageWithin (brand_, 112, 61, 136, 136,
                               juce::RectanglePlacement::centred);
        }

        g.setColour (juce::Colour (0xffeaf3f7));
        g.setFont (juce::FontOptions (28.0f));
        g.drawText ("ArSonMix", 60, 203, 240, 36, juce::Justification::centred);
        g.setColour (juce::Colour (0xff91abb7));
        g.setFont (juce::FontOptions (10.0f));
        g.drawText ("LIVE DIGITAL MIXER", 60, 243, 240, 16,
                    juce::Justification::centred);

        const auto stage = progress_.stage();
        const juce::String status = stage == 0 ? "Loading mixer interface..."
                                 : stage == 1 ? "Preparing audio device..."
                                              : "Opening mixer...";
        g.setColour (juce::Colour (0xffc7e7e8));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (status, 60, 270, 240, 18, juce::Justification::centred);

        if (progress_.firstPaintMs() < 0.0)
            progress_.markFirstPaint (elapsedMs());
    }

private:
    void timerCallback() override
    {
        // A fully transparent peer can defer first presentation on some
        // WebView2/graphics combinations. Never let the visual hold startup.
        if (!opaqueCover_ && warmupStartedMs_ >= 0.0
            && progress_.stage() == 0
            && elapsedMs() - warmupStartedMs_ >= 2500.0)
            activateOpaqueFallback();

        // Repaint only the centered 360 px area even in full-window fallback.
        repaint (getLocalBounds().withSizeKeepingCentre (
            juce::jmin (360, getWidth()), juce::jmin (360, getHeight())));
    }

    void activateOpaqueFallback()
    {
        opaqueCover_ = true;
        if (!mixerBounds_.isEmpty())
            setBounds (mixerBounds_);
        repaint();
        // Cover first, then reveal the mixer. Do not pump the message loop.
        if (auto* peer = getPeer())
            peer->performAnyPendingRepaintsNow();
        if (maskMixer_)
            maskMixer_ (false);
    }

    double elapsedMs() const noexcept
    {
        return juce::Time::getMillisecondCounterHiRes() - startedMs_;
    }

    static void drawChassis (juce::Graphics& g)
    {
        g.setColour (juce::Colour (0x1f000000));
        g.fillEllipse (17.0f, 17.0f, 326.0f, 326.0f);
        g.setColour (juce::Colour (0x38000000));
        g.fillEllipse (21.0f, 21.0f, 318.0f, 318.0f);
        const juce::Rectangle<float> disk (25.0f, 25.0f, 310.0f, 310.0f);
        juce::ColourGradient body (juce::Colour (0xff24333c), 130.0f, 85.0f,
                                   juce::Colour (0xff080e14), 286.0f, 310.0f, true);
        body.addColour (0.48, juce::Colour (0xff101c24));
        g.setGradientFill (body);
        g.fillEllipse (disk);
        juce::ColourGradient rim (juce::Colour (0xff7795a1), 25.0f, 25.0f,
                                  juce::Colour (0xff344e5d), 335.0f, 335.0f, false);
        rim.addColour (0.25, juce::Colour (0xff1a333e));
        rim.addColour (0.67, juce::Colour (0xff071118));
        g.setGradientFill (rim);
        g.drawEllipse (disk, 1.5f);
        const juce::Rectangle<float> track (35.0f, 35.0f, 290.0f, 290.0f);
        g.setColour (juce::Colour (0xff061016));
        g.drawEllipse (track, 11.0f);
        g.setColour (juce::Colour (0xff29434d));
        g.drawEllipse (track, 1.0f);
        g.setColour (juce::Colour (0x29688893));
        g.drawEllipse (48.0f, 48.0f, 264.0f, 264.0f, 0.8f);
    }

    static void drawAuroraRing (juce::Graphics& g, double ms)
    {
        // Elapsed-time driven, no simulated percentages or frame-count state.
        constexpr auto twoPi = juce::MathConstants<float>::twoPi;
        const auto phase = static_cast<float> (std::fmod (ms, 2400.0) / 2400.0);
        const auto start = phase * twoPi;
        const auto sweep = twoPi * (0.72f + 0.11f * std::sin (phase * twoPi));
        juce::Path arc;
        arc.addCentredArc (180.0f, 180.0f, 145.0f, 145.0f,
                           0.0f, start, start + sweep, true);
        g.setColour (juce::Colour (0x1821b7c5));
        g.strokePath (arc, juce::PathStrokeType (16.0f,
            juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const auto end = start + sweep;
        const auto sx = 180.0f + 145.0f * std::sin (start);
        const auto sy = 180.0f - 145.0f * std::cos (start);
        const auto ex = 180.0f + 145.0f * std::sin (end);
        const auto ey = 180.0f - 145.0f * std::cos (end);
        juce::ColourGradient light (juce::Colour (0xff146775), sx, sy,
                                    juce::Colour (0xffd9fff5), ex, ey, false);
        light.addColour (0.48, juce::Colour (0xff20b3bd));
        light.addColour (0.8, juce::Colour (0xff59ded0));
        g.setGradientFill (light);
        g.strokePath (arc, juce::PathStrokeType (7.0f,
            juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (juce::Colour (0xffe2fffa));
        g.fillEllipse (ex - 2.5f, ey - 2.5f, 5.0f, 5.0f);
    }

    const double startedMs_ = juce::Time::getMillisecondCounterHiRes();
    const juce::Image brand_;
    armix::startup::SplashProgress progress_;
    juce::Rectangle<int> mixerBounds_;
    std::function<void(bool)> maskMixer_;
    double warmupStartedMs_ = -1.0;
    bool transparentPeer_ = false;
    bool opaqueCover_ = false;
};
