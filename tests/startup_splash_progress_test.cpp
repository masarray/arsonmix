// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/StartupSplashProgress.h"
#include <cstdlib>
#include <iostream>

static void check (bool ok)
{
    if (!ok) std::abort();
}

int main()
{
    using armix::startup::SplashProgress;
    for (int current = 0; current <= 2; ++current)
        for (int incoming = -2; incoming <= 5; ++incoming)
        {
            SplashProgress p;
            if (current >= 1) check (p.advance (1, 20.0));
            if (current == 2) check (p.advance (2, 50.0));
            const bool accepted = incoming > current && incoming <= 2;
            check (p.advance (incoming, 80.0) == accepted);
            check (p.stage() == (accepted ? incoming : current));
            check (p.fraction() == static_cast<float> (p.stage() + 1) / 3.0f);
            check (p.guiHandshakeMs() == (current >= 1 ? 20.0 : incoming == 1 ? 80.0 : -1.0));
            check (p.handoffMs() == (current == 2 ? 50.0 : incoming == 2 ? 80.0 : -1.0));
        }

    SplashProgress p;
    check (p.assetsDecodedMs() == -1.0 && p.firstPaintMs() == -1.0);
    p.markAssetsDecoded (2.5);
    p.markAssetsDecoded (7.0);
    p.markFirstPaint (9.0);
    p.markFirstPaint (11.0);
    check (p.assetsDecodedMs() == 2.5 && p.firstPaintMs() == 9.0);
    check (p.advance (1, 100.0));
    check (!p.advance (1, 300.0));
    check (!p.advance (3, 400.0));
    check (p.handoffMs() == -1.0 && p.guiHandshakeMs() == 100.0);
    check (p.advance (2, 500.0));
    check (p.handoffMs() == 500.0);
    using armix::startup::splashDissolveAlpha;
    using armix::startup::splashDissolveMs;
    check (splashDissolveMs == 240.0);
    check (splashDissolveAlpha (-50.0) == 1.0f);
    check (splashDissolveAlpha (0.0) == 1.0f);
    check (splashDissolveAlpha (60.0) == 0.84375f);
    check (splashDissolveAlpha (120.0) == 0.5f);
    check (splashDissolveAlpha (180.0) == 0.15625f);
    check (splashDissolveAlpha (240.0) == 0.0f);
    check (splashDissolveAlpha (1000.0) == 0.0f);
    auto previous = 1.0f;
    for (int ms = 0; ms <= 400; ++ms)
    {
        const auto alpha = splashDissolveAlpha (static_cast<double> (ms));
        check (alpha >= 0.0f && alpha <= previous);
        previous = alpha;
    }
    using armix::startup::splashDissolveStartMs;
    using armix::startup::splashMinimumVisibleMs;
    check (splashMinimumVisibleMs == 1000.0);
    // Fast startup: finish at one second from first paint, fade included.
    check (splashDissolveStartMs (40.0, 120.0) == 800.0);
    check (splashDissolveStartMs (40.0, 800.0) == 800.0);
    // Slow startup: never begin the fade before the real ready event.
    check (splashDissolveStartMs (40.0, 900.0) == 900.0);
    check (splashDissolveStartMs (40.0, 8500.0) == 8500.0);
    // Missing first paint is bounded, not a dependency on another event.
    check (splashDissolveStartMs (-1.0, 120.0) == 880.0);
    for (int ready = 40; ready < 12000; ++ready)
    {
        const auto start = splashDissolveStartMs (40.0, static_cast<double> (ready));
        check (start >= ready);
        check (start + splashDissolveMs >= 1040.0);
        check (start - ready <= splashMinimumVisibleMs - splashDissolveMs);
        check (splashDissolveAlpha (ready - start) == 1.0f);
    }
    std::cout << "PASS: startup checkpoints, bounded one-second visual minimum and monotonic dissolve\n";
}
