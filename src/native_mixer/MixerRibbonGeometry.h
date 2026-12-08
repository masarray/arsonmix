// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
namespace armix::native_mixer {
// Desktop: Figma 37:3896. Compact: approved Beta.2 desktop WebView at 628px.
// Allow overflow instead of moving Add Audio after unrelated tools. The fixed
// STOP target is reserved separately by the host.
struct MixerRibbonSlot { int x{},width{}; };
inline constexpr int mixerRibbonControlHeight=28,mixerRibbonControlY=3;
constexpr bool mixerRibbonUsesFigmaDesktop(int width) noexcept {return width>=1050;}
constexpr std::array<MixerRibbonSlot,13> mixerRibbonSlots(int width) noexcept {
    if(mixerRibbonUsesFigmaDesktop(width))return {{{13,28},{49,114},{171,28},{210,62},{274,74},{359,62},{429,76},
        {513,96},{617,110},{735,124},{867,66},{941,94},{1043,94}}};
    // Beta.2 puts SoundPad next to Plugins. Keep it inside the
    // compact viewport before the fixed STOP, with MIDI still reachable
    // by scrolling rather than squeezed between those two primary tools.
    return {{{13,28},{46,104},{155,28},{191,49},{242,70},{320,52},{377,57},
        {439,86},{530,75},{610,94},{782,49},{708,67},{839,80}}};
}
constexpr bool mixerRibbonIsViewSegment(std::size_t i) noexcept {return i==3||i==4;}
constexpr int mixerRibbonButtonY(std::size_t i) noexcept {return mixerRibbonIsViewSegment(i)?7:5;}
constexpr int mixerRibbonButtonHeight(std::size_t i) noexcept {return mixerRibbonIsViewSegment(i)?24:mixerRibbonControlHeight;}
constexpr int mixerRibbonContentWidth(int viewportWidth,int geometryWidth=0) noexcept {
    int right=viewportWidth;
    for(const auto& s:mixerRibbonSlots(geometryWidth>0?geometryWidth:viewportWidth))
        if(s.width>0&&s.x+s.width+8>right)right=s.x+s.width+8;
    return right;
}
// Figma 240:9018 compact: original cap at y=2, 32px tall; rail center y=20.5.
// Original WebView/Figma PNG is 18 x 40, with the physical cap
// occupying roughly the upper 27 rows and a soft cast shadow below.
// Align the physical centre to the track, not the full image canvas.
inline constexpr float panCapWidth=18.f,panCapHeight=40.f,panCapBodyCentreY=13.5f;
inline constexpr float panCapOpticalLift=1.f;
inline constexpr float panCapOffsetY=panCapHeight*.5f-panCapBodyCentreY-panCapOpticalLift;
}
