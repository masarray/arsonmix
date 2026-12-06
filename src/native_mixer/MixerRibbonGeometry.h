// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
namespace armix::native_mixer {
// Figma 37:3896. The first ten components are always reachable at the
// 600px mixer width. Tools replaces Plugins/MIDI/SoundPad in compact mode.
struct MixerRibbonSlot { int x{},width{}; };
inline constexpr int mixerRibbonControlHeight=28,mixerRibbonControlY=5;
constexpr std::array<MixerRibbonSlot,13> mixerRibbonSlots(int width) noexcept {
    if(width>=1050)return {{{13,28},{49,114},{171,28},{210,62},{274,74},{359,62},{429,76},
        {513,96},{617,110},{735,124},{867,66},{941,94},{}}};
    const std::array<int,10> sizes=width>=735
        ?std::array<int,10>{28,104,28,56,68,54,62,90,104,58}
        :width>=650?std::array<int,10>{28,94,28,52,64,50,54,81,97,50}
                   :std::array<int,10>{28,84,28,49,62,48,52,77,89,48};
    const int start=width>=650?13:9,gap=width>=735?8:width>=650?4:2;
    const int fixed=sizes[0]+sizes[1]+sizes[2]+sizes[3]+sizes[4]+sizes[5]+sizes[6]+sizes[7]+sizes[8]+sizes[9]+9*gap;
    const int available=width-start*2;
    std::array<MixerRibbonSlot,13> out{};
    int offset=start,cumulative=0;
    for(std::size_t i=0;i<sizes.size();++i){
        const auto scaled=[&](int v){return available<fixed?v*(available>0?available:0)/fixed:v;};
        const auto w=scaled(cumulative+sizes[i])-scaled(cumulative);
        out[i==9?12:i]={offset,w};
        cumulative+=sizes[i]+gap;
        offset=start+scaled(cumulative);
    }
    return out;
}
inline constexpr int panCapOffsetY=-2;
}
