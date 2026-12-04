// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cmath>
#include <algorithm>
namespace arsonmix::harmony_v2 {
// Trapezoidal-integrator SVF, Butterworth damping, smoothed prewarped g.
// See A. Simper, Linear Trapezoidal Integrated SVF, Cytomic 2011.
// All storage fixed, no lookahead. Coefficients prepared per accepted edit.
struct AcousticFilter {
    float s1=0.f,s2=0.f;
    static constexpr float k=1.41421356237f;
    static float normalization(float g) noexcept{return 1.f/(1.f+g*(g+k));}
    float process(float x,float g,bool highpass) noexcept {
        return processPrepared(x,g,normalization(g),highpass);
    }
    float processPrepared(float x,float g,float a,bool highpass) noexcept {
        const float v1=a*(s1+g*(x-s2)),v2=s2+g*v1;
        s1=2.f*v1-s1;s2=2.f*v2-s2;
        return highpass?x-k*v1-v2:v2;
    }
    static float coefficient(double rate,float hz) noexcept {
        return float(std::tan(3.141592653589793*double(hz)/rate));
    }
};
// Fixed allpass decorrelator in the SIDE channel only. Mono fold is
// unchanged algebraically, no delayed copy is mixed into the centre.
struct ShiftStereo {
    float a1=0.f,a2=0.f,z1=0.f,z2=0.f,low=0.f,lowAlpha=0.f;
    void prepare(double rate) noexcept {
        *this={};
        const auto coeff=[&](float hz){const float g=AcousticFilter::coefficient(rate,hz);return (g-1.f)/(g+1.f);};
        a1=coeff(700.f);a2=coeff(2300.f);
        lowAlpha=float(-std::expm1(-6.283185307179586*180./rate));
    }
    float side(float mid) noexcept {
        const float y1=a1*mid+z1;z1=mid-a1*y1;
        const float y2=a2*y1+z2;z2=y1-a2*y2;
        low+=lowAlpha*(y2-low);
        return .35f*(y2-low);
    }
};
}
