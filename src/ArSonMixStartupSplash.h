// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <cmath>
#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>
#include "StartupSplashProgress.h"
#include "MixerLedMeter.h"
#if defined(_WIN32)
#include <windows.h>
#include <dwmapi.h>
#endif

// The approved artwork is independent of any desktop peer or audio engine.
// All images use CPU storage; a single presentation owner paints the scene.
class AuroraArtwork final
{
public:
    static constexpr int splashSize = 320;
    AuroraArtwork()
        : chassis_ (loadSoftwareImage (
              BinaryData::aurorav3chassis_png, static_cast<size_t> (BinaryData::aurorav3chassis_pngSize))),
          thumb_ (loadSoftwareImage (
              BinaryData::aurorafadersilver_png, static_cast<size_t> (BinaryData::aurorafadersilver_pngSize))),
          rimShine_ (makeRimShine())
    {
        meterPainter_.prepare (meterRows, true);
    }
    bool chassisDecoded() const noexcept { return chassis_.isValid(); }
    bool thumbDecoded() const noexcept { return thumb_.isValid(); }
    void draw (juce::Graphics& g, double ms, float size)
    {
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::scale (size / 360.0f));
        g.setOpacity (1.0f);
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
        updateMeters (ms);
        drawLivingMixer (g, ms);
        drawRimShine (g, ms);

    }
private:
    static juce::Image loadSoftwareImage (const void* data, size_t size)
    {
        const auto decoded = juce::ImageFileFormat::loadFrom (data, size);
        return decoded.isValid() ? juce::SoftwareImageType().convert (decoded) : juce::Image{};
    }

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
        g.setOpacity (1.0f);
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
        g.setOpacity (1.0f);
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


    const juce::Image chassis_, thumb_, rimShine_;
    armix::ui::meter::PortraitLedPainter meterPainter_;
    armix::ui::meter::LaneState lanes_[2];
};

#if defined(_WIN32)
// One compact native layered HWND and one owned presentation thread.
// No JUCE Component, message-manager lock, audio callback, browser or I/O.
// The mixer thread only publishes readiness; the worker owns every GDI object.
class ArSonMixStartupSplash final
{
public:
    ArSonMixStartupSplash()
    {
        progress_.markAssetsDecoded (elapsedMs());
        stop_ = ::CreateEventW (nullptr, TRUE, FALSE, nullptr);
        if (stop_ == nullptr) { finished_.store (true); return; }
        try { worker_ = std::thread ([this] { run(); }); }
        catch (...) { finished_.store (true); }
    }

    ~ArSonMixStartupSplash()
    {
        if (stop_ != nullptr) ::SetEvent (stop_);
        if (worker_.joinable()) worker_.join();
        if (stop_ != nullptr) ::CloseHandle (stop_);
    }

    void setStage (int stage) { progress_.advance (stage, elapsedMs()); }
    bool beginDissolve()
    {
        if (finished() || progress_.stage() != 2) return false;
        if (dissolveStartedMs_.load() < 0.0)
            dissolveStartedMs_.store (armix::startup::splashDissolveStartMs (
                firstPaintMs_.load(), elapsedMs()));
        return true;
    }
    bool finished() const noexcept { return finished_.load(); }

    juce::String timingSummary() const
    {
        return "Splash timings (ms): assets=" + juce::String (progress_.assetsDecodedMs(), 2)
            + ", paint=" + juce::String (firstPaintMs_.load(), 2)
            + ", gui_handshake=" + juce::String (progress_.guiHandshakeMs(), 2)
            + ", native_handoff=" + juce::String (progress_.handoffMs(), 2)
            + ", frames=" + juce::String (frames_.load())
            + ", max_frame_gap_ms=" + juce::String (maxFrameGapMs_.load(), 2)
            + ", chassis=" + juce::String (art_.chassisDecoded() ? "decoded" : "fallback")
            + ", fader=" + juce::String (art_.thumbDecoded() ? "decoded" : "fallback");
    }
private:
    static LRESULT CALLBACK wndProc (HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_ERASEBKGND) return 1;
        return ::DefWindowProcW (hwnd, msg, wp, lp);
    }
    double elapsedMs() const noexcept
    {
        return juce::Time::getMillisecondCounterHiRes() - startedMs_;
    }
    void run() noexcept
    {
        // A native thread owns its HWND and queue for the entire lifetime.
        // Keep a bounded 60 Hz schedule, skip missed deadlines, never catch up.
        const auto instance = ::GetModuleHandleW (nullptr);
        constexpr auto name = L"ArSonMixAuroraStartupWindow";
        WNDCLASSW wc {};
        wc.lpfnWndProc = wndProc;
        wc.hInstance = instance;
        wc.lpszClassName = name;
        const auto registered = ::RegisterClassW (&wc);
        if (!registered) { finished_.store (true); return; }
        POINT cursor {};
        ::GetCursorPos (&cursor);
        MONITORINFO monitor {};
        monitor.cbSize = sizeof (monitor);
        const auto mon = ::MonitorFromPoint (cursor, MONITOR_DEFAULTTONEAREST);
        if (!::GetMonitorInfoW (mon, &monitor))
            monitor.rcWork = { 0, 0, ::GetSystemMetrics (SM_CXSCREEN), ::GetSystemMetrics (SM_CYSCREEN) };
        HWND hwnd = ::CreateWindowExW (WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST
                                        | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            name, L"ArSonMix loading", WS_POPUP, monitor.rcWork.left, monitor.rcWork.top,
            AuroraArtwork::splashSize, AuroraArtwork::splashSize, nullptr, nullptr, instance, nullptr);
        HDC screen = nullptr, memory = nullptr;
        HBITMAP dib = nullptr;
        HGDIOBJ previous = nullptr;
        try
        {
            if (hwnd)
            {
                const int size = juce::jlimit (160, 640, ::MulDiv (AuroraArtwork::splashSize,
                    static_cast<int> (::GetDpiForWindow (hwnd)), 96));
                const POINT position { monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - size) / 2,
                                       monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - size) / 2 };
                const SIZE extent { size, size };
                POINT origin { 0, 0 };
                BITMAPINFO bitmap {};
                bitmap.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
                bitmap.bmiHeader.biWidth = size;
                bitmap.bmiHeader.biHeight = -size;
                bitmap.bmiHeader.biPlanes = 1;
                bitmap.bmiHeader.biBitCount = 32;
                bitmap.bmiHeader.biCompression = BI_RGB;
                void* pixels = nullptr;
                screen = ::GetDC (nullptr);
                if (screen) memory = ::CreateCompatibleDC (screen);
                if (memory) dib = ::CreateDIBSection (screen, &bitmap, DIB_RGB_COLORS, &pixels, nullptr, 0);
                if (dib && pixels) previous = ::SelectObject (memory, dib);
                if (previous && previous != HGDI_ERROR)
                {
                    juce::Image frame (juce::Image::ARGB, size, size, true, juce::SoftwareImageType{});
                    bool shown = false;
                    double lastFrame = -1.0;
                    using clock = std::chrono::steady_clock;
                    constexpr auto period = std::chrono::microseconds (16667);
                    auto deadline = clock::now();
                    while (::WaitForSingleObject (stop_, 0) == WAIT_TIMEOUT)
                    {
                        MSG msg {};
                        while (::PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE))
                        {
                            ::TranslateMessage (&msg);
                            ::DispatchMessageW (&msg);
                        }
                        const auto now = elapsedMs();
                        const auto start = dissolveStartedMs_.load();
                        const auto alpha = start < 0.0 ? 1.0f : armix::startup::splashDissolveAlpha (now - start);
                        if (alpha <= 0.0f) break;
                        frame.clear (frame.getBounds());
                        {
                            juce::Graphics g (frame);
                            art_.draw (g, now, static_cast<float> (size));
                        }
                        {
                            juce::Image::BitmapData data (frame, juce::Image::BitmapData::readOnly);
                            for (int y = 0; y < size; ++y)
                                std::memcpy (static_cast<unsigned char*> (pixels) + size_t(y) * size * 4,
                                             data.getLinePointer (y), size_t(size) * 4);
                        }
                        BLENDFUNCTION blend { AC_SRC_OVER, 0, static_cast<BYTE> (juce::roundToInt (alpha * 255.0f)), AC_SRC_ALPHA };
                        if (!::UpdateLayeredWindow (hwnd, screen, &position, &extent, memory,
                                                    &origin, 0, &blend, ULW_ALPHA)) break;
                        if (!shown)
                        {
                            ::ShowWindow (hwnd, SW_SHOWNOACTIVATE);
                            firstPaintMs_.store (elapsedMs());
                            shown = true;
                        }
                        const auto presented = elapsedMs();
                        if (lastFrame >= 0.0)
                            maxFrameGapMs_.store (juce::jmax (maxFrameGapMs_.load(), presented - lastFrame));
                        lastFrame = presented;
                        ++frames_;
                        deadline += period;
                        const auto wall = clock::now();
                        if (deadline < wall) deadline = wall + period;
                        const auto wait = std::chrono::duration_cast<std::chrono::milliseconds> (deadline - wall);
                        // Message-aware, interruptible wait. No busy loop, no queued JUCE work.
                        while (clock::now() < deadline)
                        {
                            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds> (deadline - clock::now()).count();
                            const auto delay = static_cast<DWORD> (juce::jmax<int64_t> (1, remaining));
                            const auto result = ::MsgWaitForMultipleObjectsEx (1, &stop_, delay, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                            if (result == WAIT_OBJECT_0 || result == WAIT_FAILED) break;
                            if (result == WAIT_OBJECT_0 + 1)
                                while (::PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE))
                                { ::TranslateMessage (&msg); ::DispatchMessageW (&msg); }
                        }
                        juce::ignoreUnused (wait);
                    }
                }
            }
        }
        catch (...) {} // Visual failure cannot stop the mixer startup.
        if (hwnd) ::DestroyWindow (hwnd);
        if (previous && previous != HGDI_ERROR) ::SelectObject (memory, previous);
        if (dib) ::DeleteObject (dib);
        if (memory) ::DeleteDC (memory);
        if (screen) ::ReleaseDC (nullptr, screen);
        ::UnregisterClassW (name, instance);
        finished_.store (true);
    }
    const double startedMs_ = juce::Time::getMillisecondCounterHiRes();
    AuroraArtwork art_;
    armix::startup::SplashProgress progress_; // main thread only
    std::atomic<double> firstPaintMs_ {-1.0}, dissolveStartedMs_ {-1.0}, maxFrameGapMs_ {0.0};
    std::atomic<int> frames_ {0};
    std::atomic<bool> finished_ {false};
    HANDLE stop_ = nullptr;
    std::thread worker_;
};
#else
// Portable fallback preserves the compact alpha splash; Windows has the
// dedicated native presenter above. No full-size cover on any platform.
class ArSonMixStartupSplash final : public juce::Component, private juce::Timer
{
public:
    ArSonMixStartupSplash()
    {
        progress_.markAssetsDecoded (elapsedMs());
        setName ("ArSonMix loading");
        setOpaque (false);
        centreWithSize (AuroraArtwork::splashSize, AuroraArtwork::splashSize);
        setInterceptsMouseClicks (false, false);
        addToDesktop (juce::ComponentPeer::windowIgnoresMouseClicks | juce::ComponentPeer::windowIgnoresKeyPresses);
        setAlwaysOnTop (true); setVisible (true); startTimerHz (60);
    }
    ~ArSonMixStartupSplash() override { stopTimer(); }
    void setStage (int stage) { progress_.advance (stage, elapsedMs()); }
    bool beginDissolve()
    {
        if (finished_ || progress_.stage() != 2) return false;
        if (dissolveStartedMs_ < 0.0)
            dissolveStartedMs_ = armix::startup::splashDissolveStartMs (progress_.firstPaintMs(), elapsedMs());
        return true;
    }
    bool finished() const noexcept { return finished_; }
    juce::String timingSummary() const { return "Splash timings (ms): paint=" + juce::String (progress_.firstPaintMs(), 2); }
    void paint (juce::Graphics& g) override
    {
        art_.draw (g, elapsedMs(), static_cast<float> (getWidth()));
        progress_.markFirstPaint (elapsedMs());
    }
private:
    double elapsedMs() const noexcept { return juce::Time::getMillisecondCounterHiRes() - startedMs_; }
    void timerCallback() override
    {
        if (dissolveStartedMs_ >= 0.0)
        {
            const auto alpha = armix::startup::splashDissolveAlpha (elapsedMs() - dissolveStartedMs_);
            if (alpha <= 0.0f) { stopTimer(); setVisible (false); finished_ = true; return; }
            setAlpha (alpha);
        }
        repaint();
    }
    const double startedMs_ = juce::Time::getMillisecondCounterHiRes();
    AuroraArtwork art_;
    armix::startup::SplashProgress progress_;
    double dissolveStartedMs_ = -1.0;
    bool finished_ = false;
};
#endif
