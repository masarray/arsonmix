// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../engine/builtin_fx/ChannelCompressor.h"
#include <array>

namespace armix::builtin_fx::compressor_presets {
enum class Group { vocal,live };
struct Preset { Group group; const char* name; CompressorSettings settings; };
// Fixed starting points, not automatic gain. Keep bus boosts conservative
// and retain the user's threshold and gain controls for source headroom.
inline constexpr std::array<Preset,16> factory{{
    {Group::vocal,"Lead Vocal — Smooth",{-20.0f,3.0f,15.0f,140.0f,6.0f,3.0f,1.0f}},
    {Group::vocal,"Lead Vocal — Forward",{-18.0f,4.0f,8.0f,115.0f,4.0f,3.5f,1.0f}},
    {Group::vocal,"Soft Vocal",{-26.0f,2.5f,18.0f,175.0f,9.0f,3.5f,1.0f}},
    {Group::vocal,"Power Vocal",{-15.0f,4.5f,6.0f,145.0f,5.0f,2.5f,1.0f}},
    {Group::vocal,"Rap — Fast Control",{-19.0f,4.0f,5.0f,85.0f,4.0f,3.5f,1.0f}},
    {Group::vocal,"Backing Vocals",{-22.0f,3.5f,14.0f,180.0f,8.0f,3.0f,1.0f}},
    {Group::vocal,"Choir — Natural",{-21.0f,2.0f,28.0f,240.0f,12.0f,2.0f,1.0f}},
    {Group::vocal,"Parallel Vocal",{-26.0f,5.0f,8.0f,120.0f,6.0f,4.0f,0.55f}},
    {Group::live,"Speech / MC",{-23.0f,3.0f,10.0f,130.0f,8.0f,3.5f,1.0f}},
    {Group::live,"Acoustic Guitar",{-22.0f,2.5f,25.0f,160.0f,9.0f,2.5f,1.0f}},
    {Group::live,"Bass — Even Level",{-23.0f,4.0f,16.0f,190.0f,6.0f,3.0f,1.0f}},
    {Group::live,"Kick — Punch",{-16.0f,4.0f,25.0f,105.0f,4.0f,2.5f,1.0f}},
    {Group::live,"Snare — Punch",{-17.0f,4.0f,22.0f,110.0f,4.0f,3.0f,1.0f}},
    {Group::live,"Drum Bus — Glue",{-16.0f,2.5f,28.0f,130.0f,6.0f,2.0f,0.8f}},
    {Group::live,"Keys — Smooth",{-20.0f,2.5f,20.0f,170.0f,8.0f,2.0f,1.0f}},
    {Group::live,"Main Bus — Gentle",{-12.0f,1.5f,35.0f,230.0f,12.0f,1.0f,1.0f}},
}};
inline constexpr int firstFactoryId=2,firstUserId=100;
}
