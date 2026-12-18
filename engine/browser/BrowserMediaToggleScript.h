// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace armix::browser {
// Current document only; prefer its active media and only resume a uniquely
// identified previously played item. No selectors for private site controls.
inline constexpr char browserMediaToggleScript[]=R"JS((async expectedUrl => {
    if (location.href !== expectedUrl || (location.protocol !== 'https:' && location.protocol !== 'http:')) return 3;
    const media = document.querySelectorAll('video,audio');
    if (media.length > 64) return 3;
    const eligible = Array.from(media).filter(m =>
        m instanceof HTMLMediaElement && m.isConnected && !m.ended && !m.error &&
        !m.muted && m.volume > 0 && (m.currentSrc || m.srcObject));
    const active = eligible.filter(m => !m.paused);
    if (active.length > 1) return 3;
    if (active.length === 1) {
        active[0].pause();
        return active[0].paused ? 2 : 4;
    }
    const paused = eligible.filter(m => m.paused && m.played.length > 0);
    if (paused.length !== 1) return 3;
    try {
        await paused[0].play();
        return paused[0].paused ? 4 : 1;
    } catch {
        return 4;
    }
}))JS";
}
