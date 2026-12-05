// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include "HarmonyMode.h"

namespace arsonmix::harmony_v2 {
struct ParameterSpec { const char* id; const char* label; float low,high,step,initial; };
inline constexpr std::array<ParameterSpec,12> parameterSpecs{{
    {"key","Key",0,11,1,2},{"scale","Scale",0,1,1,1},{"voices","Voices",0,3,1,3},
    {"pitch","Pitch",-12,12,.01f,0},{"formant","Formant",-1,1,.001f,0},
    {"drive","Drive",0,1,.001f,0},{"widener","Widener",0,1,.001f,.55f},
    {"hp","High pass",0,2000,0,80},{"lp","Low pass",2100,15000,0,12000},
    {"mix","Mix",0,1,.001f,.38f},{"output","Output Gain",-24,12,.01f,0},
    {"mode","Mode",0,2,1,1}
}};
using ParameterValues=std::array<float,parameterSpecs.size()>;
inline constexpr std::size_t legacyParameterCount=11, modeIndex=11;
inline constexpr ParameterValues defaultValues() noexcept {
    ParameterValues v{};
    for(std::size_t i=0;i<v.size();++i)v[i]=parameterSpecs[i].initial;
    return v;
}
inline bool validValues(const ParameterValues& v) noexcept {
    for(std::size_t i=0;i<v.size();++i) {
        const auto& s=parameterSpecs[i];
        if(!std::isfinite(v[i])||v[i]<s.low||v[i]>s.high||
            (s.step==1.f&&v[i]!=std::round(v[i])))return false;
    }
    return v[7]<v[8];
}
struct FactoryPreset { const char* name; ParameterValues values; };
// Candidate starting points, not singer-qualified acoustic presets.
// Key and scale are retained on factory recall so a sound change never
// silently changes the musician's song key.
inline constexpr std::array<FactoryPreset,7> factoryPresets{{
    {"Studio Stack",defaultValues()},
    {"Soft Double",{2,1,1,0,0,0,.32f,100,11000,.24f,0,1}},
    {"Wide Ensemble",{2,1,3,0,-.15f,.07f,.85f,110,10500,.47f,-1,1}},
    {"Lower Colour",{2,1,3,-2,-.25f,.10f,.45f,90,9000,.36f,-1,1}},
    {"Pitch Shift",{2,1,0,0,0,0,0,0,15000,1,0,2}},
    {"Octave Up",{2,1,0,12,0,0,0,0,15000,1,0,2}},
    {"Octave Down",{2,1,0,-12,0,0,0,0,15000,1,0,2}}
}};
}
