// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyMeter.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace arsonmix::harmony_v2 {
// Message-thread-only port of the owner-approved smooth waveform timing.
// Stem amplitude comes from actual PCM peak envelopes; ratio comes from
// the live DSP voicing plan, not an independently invented oscillator.
class HarmonyWaveformModel {
public:
    struct Lane {float level=0.f,target=0.f,cycles=2.73f,hold=0.f;};
    static constexpr std::size_t points=176;
    static constexpr std::array<float,4> phase{{-.54f,1.08f,2.48f,-1.57f}};
    static constexpr std::array<float,4> size{{1.f,.94f,.78f,.80f}};
    HarmonyWaveformModel() noexcept {
        constexpr float pi=3.14159265358979323846f;
        for(std::size_t i=0;i<points;++i)
            taper_[i]=std::pow(std::max(0.f,std::sin(pi*float(i)/float(points-1))),1.55f);
    }
    void reset() noexcept { lanes_={}; }
    void advance(HarmonyMeter::Frame frame,const std::array<float,3>& ratio,
                 bool fresh,double elapsed) noexcept {
        const float dt=std::isfinite(elapsed)?static_cast<float>(std::clamp(elapsed,0.,.1)):0.f;
        for(std::size_t i=0;i<lanes_.size();++i) {
            auto& l=lanes_[i];
            const float peak=fresh?HarmonyMeter::level(frame,i):0.f;
            // Peak -> display-envelope approximation; never label this RMS.
            const float r=i==0?1.f:ratio[i-1];
            const bool voiced=i==0||(std::isfinite(r)&&r>=.5f&&r<=2.f);
            if(peak>=.0022f&&voiced) {
                l.target=std::min(1.f,std::pow(peak*3.32f,.67f));
                l.hold=.072f;
                const float cycles=std::clamp(2.73f*r,1.45f,5.4f);
                l.cycles+=(cycles-l.cycles)*-std::expm1(-dt/.083f);
            } else {
                l.hold=std::max(0.f,l.hold-dt);
                if(!fresh||l.hold<=0.f)l.target=0.f;
            }
            const float tau=l.target>l.level?.034f:.145f;
            l.level+=(l.target-l.level)*-std::expm1(-dt/tau);
            if(l.target==0.f&&l.level<.0001f)l.level=0.f;
        }
    }
    const auto& lanes() const noexcept{return lanes_;}
    float y(std::size_t lane,std::size_t point) const noexcept {
        constexpr float pi=3.14159265358979323846f;
        if(lane>=4||point>=points)return 0.f;
        const float t=static_cast<float>(point)/static_cast<float>(points-1);
        const float taper=taper_[point];
        return -std::sin(t*lanes_[lane].cycles*2.f*pi+phase[lane])*
            taper*size[lane]*lanes_[lane].level;
    }
private:
    std::array<Lane,4> lanes_{};
    std::array<float,points> taper_{};
};
}
