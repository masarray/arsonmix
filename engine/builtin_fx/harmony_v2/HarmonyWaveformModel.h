// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyMeter.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace arsonmix::harmony_v2 {
// Presentation only: actual stem envelope + detected F0 and DSP voice ratios.
// Phase is continuous in wall-clock seconds, not an audio-frequency oscillator.
class HarmonyWaveformModel {
public:
    struct Lane {float level=0.f,target=0.f,cycles=2.73f,hold=0.f,phase=0.f,silent=0.f;};
    static constexpr std::size_t points=176;
    static constexpr float tau=6.28318530717958647692f;
    static constexpr float gate=.0022f;
    static constexpr std::array<float,4> initialPhase{{-.54f,1.08f,2.48f,-1.57f}};
    static constexpr std::array<float,4> size{{1.f,.94f,.78f,.80f}};
    HarmonyWaveformModel() noexcept {
        for(std::size_t i=0;i<points;++i)
            taper_[i]=std::pow(std::max(0.f,std::sin(tau*.5f*float(i)/float(points-1))),1.55f);
        reset();
    }
    void reset() noexcept {
        lanes_={};
        for(std::size_t i=0;i<lanes_.size();++i)lanes_[i].phase=initialPhase[i];
    }
    void advance(HarmonyMeter::Frame frame,const std::array<float,3>& ratio,float hz,
                 bool fresh,double elapsed) noexcept {
        const float dt=std::isfinite(elapsed)?static_cast<float>(std::clamp(elapsed,0.,.1)):0.f;
        if(!fresh){reset();return;}
        const bool pitched=std::isfinite(hz)&&hz>=65.f&&hz<=900.f;
        for(std::size_t i=0;i<lanes_.size();++i) {
            auto& l=lanes_[i];
            const float peak=HarmonyMeter::level(frame,i);
            const float r=i==0?1.f:ratio[i-1];
            const bool voiced=i==0||(pitched&&std::isfinite(r)&&r>=.5f&&r<=2.f);
            if(peak>=gate&&voiced) {
                l.target=std::min(1.f,std::pow(peak*3.32f,.67f));
                l.hold=.072f;l.silent=0.f;
                // Compress musical F0 into readable display cycles; all voices
                // follow the same melody and their actual relative intervals.
                const float f=pitched?hz*r:146.83f;
                const float cycles=std::clamp(2.73f*std::sqrt(f/146.83f),1.25f,6.5f);
                l.cycles+=(cycles-l.cycles)*-std::expm1(-dt/.083f);
            } else {
                l.silent+=dt;l.hold=std::max(0.f,l.hold-dt);
                if(l.hold<=0.f||!voiced)l.target=0.f;
            }
            const float time=l.target>l.level?.034f:.085f;
            l.level+=(l.target-l.level)*-std::expm1(-dt/time);
            if(l.silent>=.42f||(l.target==0.f&&l.level<.001f)) {
                l.level=l.target=0.f;l.phase=initialPhase[i];continue;
            }
            if(l.level>0.f) {
                // Slow readable horizontal motion; pitch controls density and
                // speed, envelope controls height. No autonomous idle motion.
                const float speed=.32f+.16f*l.cycles;
                l.phase=std::remainder(l.phase+tau*speed*dt,tau);
            }
        }
    }
    const auto& lanes() const noexcept{return lanes_;}
    bool active() const noexcept {
        for(const auto& l:lanes_)if(l.level>=.012f)return true;
        return false;
    }
    float y(std::size_t lane,std::size_t point,float trail=0.f) const noexcept {
        if(lane>=4||point>=points)return 0.f;
        const float t=static_cast<float>(point)/static_cast<float>(points-1);
        const auto& l=lanes_[lane];
        // Smooth spatial phase warp creates an elastic ribbon; trail is an
        // illustrative phase offset, not invented historical PCM samples.
        const float phase=t*l.cycles*tau+l.phase+trail+.34f*std::sin(t*tau-l.phase*.45f);
        const float ribbon=(std::sin(phase)+.15f*std::sin(2.f*phase+.4f))/1.15f;
        return -ribbon*taper_[point]*size[lane]*l.level;
    }
private:
    std::array<Lane,4> lanes_{};
    std::array<float,points> taper_{};
};
}
