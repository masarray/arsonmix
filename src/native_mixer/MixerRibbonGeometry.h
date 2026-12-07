// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
namespace armix::native_mixer {
// Figma 236:7928. Compact commands retain their hit width; the ribbon
// viewport reveals overflow without changing bank geometry or command order.
struct MixerRibbonSlot { int x{},width{}; };
inline constexpr int mixerRibbonControlHeight=28,mixerRibbonControlY=3;
constexpr std::array<MixerRibbonSlot,13> mixerRibbonSlots(int width) noexcept {
    if(width>=1050)return {{{13,28},{49,114},{171,28},{210,62},{274,74},{359,62},{429,76},
        {513,96},{617,110},{735,124},{867,66},{941,94},{}}};
    return {{{13,28},{46,104},{155,28},{190,48},{240,65},{312,52},{369,55},
        {430,88},{748,110},{523,93},{621,49},{675,65},{}}};
}
constexpr int mixerRibbonContentWidth(int viewportWidth,int geometryWidth=0) noexcept {
    int right=viewportWidth;
    for(const auto& s:mixerRibbonSlots(geometryWidth>0?geometryWidth:viewportWidth))
        if(s.width>0&&s.x+s.width+8>right)right=s.x+s.width+8;
    return right;
}
// Figma 240:9018 compact: original cap at y=2, 32px tall; rail center y=20.5.
inline constexpr float panCapHeight=32.f,panCapOffsetY=-2.5f;
}
