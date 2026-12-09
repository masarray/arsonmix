// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

namespace armix::startup
{
// Presentation-only state and monotonic elapsed timings. No JUCE, timers,
// I/O, threads, device readiness claims, or ownership of the startup lifecycle.
// Negative timestamps mean that the corresponding event was not observed.
// One-shot, presentation-only opacity envelope. Smoothstep has zero slope
// at both endpoints; elapsed time rather than frame count bounds the handoff.
inline constexpr double splashDissolveMs = 240.0;
inline constexpr double splashMinimumVisibleMs = 1000.0;

// The minimum includes the exit fade. Actual readiness always wins over
// the cosmetic deadline; no engine or mixer presentation is delayed.
// If paint has not yet been observed, start a bounded visual interval
// from readiness rather than waiting indefinitely for a paint callback.
constexpr double splashDissolveStartMs (double firstPaintMs, double readyMs) noexcept
{
    const auto visibleSince = firstPaintMs >= 0.0 ? firstPaintMs : readyMs;
    const auto earliest = visibleSince + splashMinimumVisibleMs - splashDissolveMs;
    return readyMs > earliest ? readyMs : earliest;
}

constexpr float splashDissolveAlpha (double elapsedMs) noexcept
{
    if (elapsedMs <= 0.0) return 1.0f;
    if (elapsedMs >= splashDissolveMs) return 0.0f;
    const auto t = elapsedMs / splashDissolveMs;
    return static_cast<float> (1.0 - t * t * (3.0 - 2.0 * t));
}

class SplashProgress final
{
public:
    constexpr int stage() const noexcept { return stage_; }
    constexpr float fraction() const noexcept
    {
        return static_cast<float> (stage_ + 1) / 3.0f;
    }

    constexpr bool advance (int stage, double elapsedMs) noexcept
    {
        // Caller owns error dismissal (stage 3); never turn it into success.
        if (stage <= stage_ || stage > 2)
            return false;
        stage_ = stage;
        if (stage == 1)
            guiHandshakeMs_ = elapsedMs;
        else
            handoffMs_ = elapsedMs;
        return true;
    }

    constexpr void markAssetsDecoded (double elapsedMs) noexcept
    {
        if (assetsDecodedMs_ < 0.0)
            assetsDecodedMs_ = elapsedMs;
    }

    constexpr void markFirstPaint (double elapsedMs) noexcept
    {
        if (firstPaintMs_ < 0.0)
            firstPaintMs_ = elapsedMs;
    }

    constexpr double assetsDecodedMs() const noexcept { return assetsDecodedMs_; }
    constexpr double firstPaintMs() const noexcept { return firstPaintMs_; }
    constexpr double guiHandshakeMs() const noexcept { return guiHandshakeMs_; }
    constexpr double handoffMs() const noexcept { return handoffMs_; }

private:
    int stage_ = 0;
    double assetsDecodedMs_ = -1.0;
    double firstPaintMs_ = -1.0;
    double guiHandshakeMs_ = -1.0;
    double handoffMs_ = -1.0;
};
}
