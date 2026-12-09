// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <algorithm>
#include <string_view>
#include <charconv>

namespace armix::ui::mixer_zoom {
// Discrete operator levels; no dependency on OS DPI or project state.
inline constexpr std::array levels{50,60,70,80,90,100,110,125,150,175,200};
enum class Command { none, out, reset, in };
inline constexpr Command command(unsigned vk, unsigned mods) noexcept {
    // CTRL=2, SHIFT=4. Only the physical +/= key needs Shift on US layouts.
    if ((mods==2 || mods==6) && vk==0xbb) return Command::in; // VK_OEM_PLUS
    if (mods!=2) return Command::none;
    switch(vk) {
        case 0x6b: return Command::in; // VK_ADD
        case 0xbd: case 0x6d: return Command::out; // VK_OEM_MINUS / VK_SUBTRACT
        case 0x30: case 0x60: return Command::reset; // 0 / VK_NUMPAD0
        default: return Command::none;
    }
}
// These are authored logical units, not physical pixels. Fit the mixer at
// a height that leaves space for the identity footer and fader travel, not
// merely the minimum height at which the controls are technically present.
inline constexpr int webViewDesignHeight = 980;
inline constexpr int svgBodyDesignHeight = 890;
inline constexpr int autoPercent(int viewportHeight, int designHeight=webViewDesignHeight) noexcept {
    if (viewportHeight <= 0 || designHeight <= 0 || viewportHeight >= designHeight) return 100;
    return std::max(50, (viewportHeight * 100 / designHeight / 5) * 5);
}
inline constexpr int effectivePercent(int preferred, int height, int designHeight=webViewDesignHeight) noexcept {
    const auto fit=autoPercent(height,designHeight);
    return fit<100?std::min(preferred,fit):preferred;
}
inline int parse(std::string_view text, int fallback=100) noexcept {
    if (text.empty() || text.size() > 3) return fallback;
    int pct{};
    const auto end=text.data()+text.size();
    const auto r=std::from_chars(text.data(),end,pct);
    if (r.ec!=std::errc{} || r.ptr!=end) return fallback;
    return std::find(levels.begin(),levels.end(),pct)==levels.end()?fallback:pct;
}
inline constexpr int next(int pct, Command c) noexcept {
    if(c==Command::reset) return 100;
    if (pct < levels.front() || pct > levels.back()) pct=100;
    if(c==Command::in) {
        const auto it=std::upper_bound(levels.begin(),levels.end(),pct);
        return it==levels.end()?levels.back():*it;
    }
    if(c==Command::out) {
        const auto it=std::lower_bound(levels.begin(),levels.end(),pct);
        return it==levels.begin()?levels.front():*(it-1);
    }
    return pct;
}
}
