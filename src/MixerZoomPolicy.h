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
// JUCE window dimensions already account for Windows display scaling. Round
// down to a familiar zoom step so fixed chrome does not eat fader travel.
inline constexpr int autoPercent(int viewportHeight) noexcept {
    if (viewportHeight <= 0) return 100;
    if (viewportHeight >= 880) return 100;
    if (viewportHeight >= 792) return 90;
    if (viewportHeight >= 704) return 80;
    return 70; // keep captions legible; smaller zooms remain operator-selectable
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
    auto it=std::find(levels.begin(),levels.end(),pct);
    if(it==levels.end()) it=std::find(levels.begin(),levels.end(),100);
    if(c==Command::in && it+1!=levels.end()) ++it;
    if(c==Command::out && it!=levels.begin()) --it;
    return *it;
}
}
