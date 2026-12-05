// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
namespace rappson::dsp {
inline constexpr float pi=3.14159265358979323846f;
inline float coefficient(double rate,double ms) noexcept {return static_cast<float>(1.-std::exp(-1000./(rate*ms)));}
inline float finiteSample(float x) noexcept {return std::isfinite(x)?std::clamp(x,-8.f,8.f):0.f;}
inline float flush(float x) noexcept {return std::abs(x)<1.e-20f?0.f:x;}
inline float blend(float a,float b,float x) noexcept {return a+x*(b-a);}
struct Stereo {float l=0,r=0;};
inline Stereo blend(Stereo a,Stereo b,float x) noexcept{return {blend(a.l,b.l,x),blend(a.r,b.r,x)};}
struct Smooth {
    float value=0,target=0,alpha=1;
    void init(float v,float a) noexcept {value=target=v;alpha=a;}
    float tick() noexcept {value=flush(value+alpha*(target-value));return value;}
};
}
