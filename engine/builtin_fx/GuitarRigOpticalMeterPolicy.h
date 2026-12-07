// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../src/MixerLedMeterPolicy.h"

namespace armix::builtin_fx::forge82 {
// Registered to the landscape Figma optical PNG, at logical 316 x 29.
inline constexpr int cells=30, width=316, height=29, pitch=10;
inline constexpr float firstX=8.f, apertureY=12.5f, apertureWidth=8.f, apertureHeight=4.f;
static_assert(apertureWidth==2*apertureHeight);
inline float amplitudeDb(float peak) noexcept {
    return std::isfinite(peak)&&peak>0.f
        ? std::clamp(20.f*std::log10(peak),-120.f,0.f) : -120.f;
}
struct MeterLane {
    armix::ui::meter::LaneState state;
    int db=-120;
    // The audio callback already publishes linear peak and a block serial.
    // Observe each new serial once; never refresh stale samples on the UI timer.
    bool observe(float peak,bool fresh,bool live,double now) noexcept {
        const int lit=state.lit,held=state.peak,previousDb=db;
        if(!live){*this=MeterLane{};}
        else{
            state.observe(fresh,fresh?amplitudeDb(peak):-120.f,now,cells);
            db=state.lastFrame>=0.&&now-state.lastFrame<=100.
                ? int(std::lround(state.lastDb)):-120;
        }
        return lit!=state.lit||held!=state.peak||previousDb!=db;
    }
    int markerCell() const noexcept {
        return state.peak>state.lit?std::clamp(state.peak-1,0,cells-1):-1;
    }
};
}
