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
// Critically damped moving-coil movement: exact solution of x''+2*w*x'+w*w*(x-target)=0.
// UI only; stable with variable frame intervals, no callback work or artificial signal.
struct AnalogNeedle {
    static constexpr double omega=14.0;
    double position=0.,velocity=0.,target=0.,lastMs=-1.;
    static constexpr double knobPointerInner=.19,knobPointerOuter=.30;
    bool moving() const noexcept {return position!=target||velocity!=0.;}
    float db() const noexcept {return float(-60.+60.*position);}
    bool advance(double now) noexcept {
        if(!std::isfinite(now))return false;
        if(lastMs<0.||now<lastMs){lastMs=now;return false;}
        const double dt=(now-lastMs)*.001;lastMs=now;
        if(dt<=0.||!moving())return false;
        const double before=position;
        const double error=position-target,c=velocity+omega*error;
        const double e=std::exp(-omega*dt);
        position=target+(error+c*dt)*e;
        velocity=(velocity-omega*c*dt)*e;
        if(position<=0.){position=0.;if(velocity<0.)velocity=0.;}
        if(position>=1.){position=1.;if(velocity>0.)velocity=0.;}
        if(std::abs(position-target)<.0004&&std::abs(velocity)<.005){position=target;velocity=0.;}
        return position!=before;
    }
    bool retarget(float dbValue,double now) noexcept {
        const bool changed=advance(now);
        target=std::isfinite(dbValue)?std::clamp((double(dbValue)+60.)/60.,0.,1.):0.;
        return changed;
    }
};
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
