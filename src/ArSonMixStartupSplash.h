// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <cmath>
#include <functional>
#include <utility>
#include "StartupSplashProgress.h"
#include "MixerLedMeter.h"

// AURORA: independent message-thread presentation, not a startup owner.
// The circular surface has an alpha exterior on supported desktop peers.
// Retain the previous opaque first-frame guard if the hidden mixer cannot
// reach its authenticated GUI handshake promptly.
class ArSonMixStartupSplash final : public juce::Component,
                                    private juce::Timer
{
public:
    ArSonMixStartupSplash()
        : chassis_ (loadSoftwareImage (
              BinaryData::aurorav3chassis_png, static_cast<size_t> (BinaryData::aurorav3chassis_pngSize))),
          thumb_ (loadSoftwareImage (
              BinaryData::aurorafadersilver_png, static_cast<size_t> (BinaryData::aurorafadersilver_pngSize))),
          rimShine_ (makeRimShine())
    {
        meterPainter_.prepare (meterRows);
        updateMeters (elapsedMs());
        progress_.markAssetsDecoded (elapsedMs());
        setName ("ArSonMix loading");
        transparentPeer_ = juce::Desktop::canUseSemiTransparentWindows();
        opaqueCover_ = !transparentPeer_;
        setOpaque (opaqueCover_);
        centreWithSize (splashSize, splashSize);
        // The splash is presentation-only, including the exit overlap.
        setInterceptsMouseClicks (false, false);
        addToDesktop (juce::ComponentPeer::windowIgnoresMouseClicks
                    | juce::ComponentPeer::windowIgnoresKeyPresses);
        // Keep the small splash independent of the mixer's accelerated peer.
        // Windows layered Direct2D presentation can lose raster layers while
        // still painting the LED rectangles. GDI + software pixel storage
        // uses one consistent CPU-backed alpha path for all artwork.
        if (auto* peer = getPeer())
        {
            const auto software = peer->getAvailableRenderingEngines().indexOf ("Software Renderer");
            if (software >= 0) peer->setCurrentRenderingEngine (software);
        }
        setAlwaysOnTop (true);
        setVisible (true);
        repaint();
        if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
        startTimerHz (60);
    }

    ~ArSonMixStartupSplash() override { stopTimer(); }

    // Cover the actual mixer bounds BEFORE its first visible HWND tick.
    // No zero-alpha mixer and no elapsed-time reveal of an unpainted GUI.
    void beginPeerWarmup (juce::Rectangle<int> mixerBounds)
    {
        if (progress_.stage() >= 2) return;
        opaqueCover_ = true;
        setBounds (mixerBounds);
        toFront (false);
        repaint();
        if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
    }

    void setStage (int stage)
    {
        if (progress_.advance (stage, elapsedMs()))
            repaint();
    }

    // Invoked only after normal GUI_READY and mixer presentation. No
    // wait, blocking, focus acquisition, or engine readiness dependency.
    bool beginDissolve (std::function<void()> onComplete)
    {
        if (dissolveStartedMs_ >= 0.0)
            return true; // duplicate ready events cannot restart the fade
        if (!transparentPeer_ || getPeer() == nullptr || !isVisible()
            || progress_.stage() != 2)
            return false;
        onDissolveComplete_ = std::move (onComplete);
        // Include the fade in the one-second visual minimum.
        dissolveStartedMs_ = armix::startup::splashDissolveStartMs (
            progress_.firstPaintMs(), elapsedMs());
        startTimerHz (60);
        return true;
    }

    juce::String timingSummary() const
    {
        return "Splash timings (ms from construction; -1 = unobserved): assets="
            + juce::String (progress_.assetsDecodedMs(), 2)
            + ", paint=" + juce::String (progress_.firstPaintMs(), 2)
            + ", gui_handshake=" + juce::String (progress_.guiHandshakeMs(), 2)
            + ", native_handoff=" + juce::String (progress_.handoffMs(), 2)
            + ", full_cover=" + juce::String (opaqueCover_ ? "yes" : "no")
            + ", chassis=" + juce::String (chassis_.isValid() ? "decoded" : "fallback")
            + ", fader=" + juce::String (thumb_.isValid() ? "decoded" : "fallback");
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
        const auto scale = juce::jmin (static_cast<float> (splashSize) / 360.0f,
                                      juce::jmin (width, height) / 360.0f);
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::scale (scale).translated (
            (width - 360.0f * scale) * 0.5f, (height - 360.0f * scale) * 0.5f));

        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        if (chassis_.isValid())
            g.drawImageWithin (chassis_, 0, 0, 360, 360, juce::RectanglePlacement::centred);
        else
        {
            g.setColour (juce::Colour (0xff101c24));
            g.fillEllipse (25.0f, 25.0f, 310.0f, 310.0f);
            g.setColour (juce::Colour (0xffe0ecf0));
            g.setFont (juce::FontOptions (25.0f));
            g.drawText ("ArSonMix", 96, 244, 168, 56, juce::Justification::centred);
        }
        const auto now = elapsedMs();
        drawLivingMixer (g, now);
        drawRimShine (g, now);

        if (progress_.firstPaintMs() < 0.0)
            progress_.markFirstPaint (elapsedMs());
    }

private:
    void timerCallback() override
    {
        const auto now = elapsedMs();
        if (dissolveStartedMs_ >= 0.0 && now >= dissolveStartedMs_)
        {
            const auto alpha = armix::startup::splashDissolveAlpha (now - dissolveStartedMs_);
            if (alpha <= 0.0f)
            {
                stopTimer();
                setVisible (false);
                // The owner may destroy this splash here. Move the callback
                // out of the object and do not access members afterwards.
                auto completion = std::move (onDissolveComplete_);
                if (completion) completion();
                return;
            }
            setAlpha (alpha);
        }
        updateMeters (now);
        // Repaint only the compact splash footprint even in full-window fallback.
        repaint (getLocalBounds().withSizeKeepingCentre (
            juce::jmin (splashSize, getWidth()), juce::jmin (splashSize, getHeight())));
    }

    static juce::Image loadSoftwareImage (const void* data, size_t size)
    {
        const auto decoded = juce::ImageFileFormat::loadFrom (data, size);
        return decoded.isValid() ? juce::SoftwareImageType().convert (decoded) : juce::Image{};
    }

    double elapsedMs() const noexcept
    {
        return juce::Time::getMillisecondCounterHiRes() - startedMs_;
    }

    static constexpr int splashSize = 320;
    static constexpr int meterRows = 9;
    static constexpr int rimCacheWidth = 200, rimCacheHeight = 48;
    static constexpr float rimCacheX = 84.0f, rimCacheY = 20.0f;

    // Bake only the narrow specular reflection once. Its transparent
    // endpoints feather into the photographic metal; the chassis never moves.
    static juce::Image makeRimShine()
    {
        // Only the populated top arc, not a transparent 360x360 disk.
        // Design bounds include stroke padding; the rotation pivot remains
        // in the original 360-unit coordinate space.
        juce::Image image (juce::Image::ARGB, rimCacheWidth, rimCacheHeight, true, juce::SoftwareImageType{});
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::translation (-rimCacheX, -rimCacheY));
        juce::Path arc;
        arc.addCentredArc (180.0f, 180.0f, 154.0f, 154.0f,
                           0.0f, -0.61f, 0.67f, true);
        const auto paint = [&] (float opacity, float width)
        {
            juce::ColourGradient gradient (juce::Colour (0xffd3f4ff).withAlpha (0.0f), 92.0f, 54.0f,
                                           juce::Colour (0xffd3f4ff).withAlpha (0.0f), 276.0f, 59.0f, false);
            gradient.addColour (0.40, juce::Colour (0xff91cddf).withAlpha (0.45f * opacity));
            gradient.addColour (0.57, juce::Colour (0xfff0fcff).withAlpha (0.96f * opacity));
            gradient.addColour (0.72, juce::Colour (0xffb6e5f3).withAlpha (0.45f * opacity));
            g.setGradientFill (gradient);
            g.strokePath (arc, juce::PathStrokeType (width,
                juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        paint (0.24f, 3.4f);
        paint (1.0f, 1.2f);
        return image;
    }

    void drawRimShine (juce::Graphics& g, double ms) const
    {
        const auto phase = static_cast<float> (std::fmod (ms, 3200.0) / 3200.0);
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.drawImageTransformed (rimShine_,
            juce::AffineTransform::translation (rimCacheX, rimCacheY).followedBy (
                juce::AffineTransform::rotation (
                    juce::MathConstants<float>::twoPi * phase, 180.0f, 180.0f)));
    }
    static float animationDb (double ms, int lane) noexcept
    {
        // Decorative synthetic envelope; no audio or readiness input.
        const auto t = ms * 0.001;
        const auto offset = lane == 0 ? 0.0 : 0.31;
        const auto pulse = 0.5 + 0.5 * std::sin (t * 18.7 + offset);
        const auto body = 0.5 + 0.5 * std::sin (t * 5.1 + offset);
        const auto transientBase = 0.5 + 0.5 * std::sin (t * 8.3 + offset);
        const auto squared = transientBase * transientBase;
        const auto transient = squared * squared * squared;
        return static_cast<float> (-44.0 + 24.0 * pulse + 11.0 * body + 7.0 * transient);
    }

    void updateMeters (double ms) noexcept
    {
        for (int lane = 0; lane < 2; ++lane)
            lanes_[lane].update (animationDb (ms, lane), ms, meterRows);
    }

    void drawLivingMixer (juce::Graphics& g, double ms) const
    {
        // Cached V51 painter: full-cell peak, 2:1 aperture, canonical decay.
        for (int lane = 0; lane < 2; ++lane)
        {
            juce::Graphics::ScopedSaveState scoped (g);
            g.addTransform (juce::AffineTransform::scale (1.25f).translated (
                112.5f + 18.0f * static_cast<float> (lane), 78.0f));
            g.setColour (juce::Colour (0xff102024));
            for (int i = 0; i < meterRows; ++i)
                g.fillRect (armix::ui::meter::inset, i * armix::ui::meter::pitch + 2,
                            armix::ui::meter::cellWidth, armix::ui::meter::cellHeight);
            meterPainter_.paint (g, 0.0f, 0.0f, lanes_[lane]);
        }
        const auto phase = juce::MathConstants<double>::twoPi * ms / 4800.0;
        const auto y = static_cast<float> (125.0 + 35.0 * std::sin (phase));
        if (thumb_.isValid())
            g.drawImage (thumb_, juce::Rectangle<float> (206.0f, y, 42.0f, 84.0f),
                         juce::RectanglePlacement::centred);
        else
        {
            // Decode failure must never leave a meter-only splash.
            juce::ColourGradient metal (juce::Colour (0xffe0e6ea), 206.0f, y,
                                        juce::Colour (0xff53616a), 248.0f, y, false);
            metal.addColour (0.48, juce::Colour (0xffaeb9c0));
            g.setGradientFill (metal);
            g.fillRoundedRectangle (206.0f, y, 42.0f, 84.0f, 3.0f);
            g.setColour (juce::Colour (0xff20282e));
            g.fillRect (206.0f, y + 41.0f, 42.0f, 2.0f);
        }
    }

    const double startedMs_ = juce::Time::getMillisecondCounterHiRes();
    const juce::Image chassis_, thumb_, rimShine_;
    armix::ui::meter::PortraitLedPainter meterPainter_;
    armix::ui::meter::LaneState lanes_[2];
    armix::startup::SplashProgress progress_;
    double dissolveStartedMs_ = -1.0;
    std::function<void()> onDissolveComplete_;
    bool transparentPeer_ = false;
    bool opaqueCover_ = false;
};
