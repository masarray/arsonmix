// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace arsonmix::harmony_v2 {
// Wet-only, audio-owned. React to periodic evidence on a single stable note.
// There is no free-running drift on straight notes and no PCM delay line.
class HarmonyBackingExpression {
public:
    void reset() noexcept {*this={};}
    void observe(float residual,float seconds) noexcept {
        if(!std::isfinite(residual)||!std::isfinite(seconds)||seconds<=0.f||seconds>.04f){reset();return;}
        age_+=seconds;
        peak_=std::max(peak_,std::abs(residual));
        nearCentre_=std::abs(residual)<.055f?std::min(.07f,nearCentre_+seconds):0.f;
        const int side=residual>.115f?1:residual<-.115f?-1:0;
        if(side&&side!=side_){
            if(side_&&age_>=.055f&&age_<=.185f){
                const bool consistent=matches_==0||std::abs(age_-halfPeriod_)<=.032f;
                if(consistent){
                    halfPeriod_=matches_?halfPeriod_+.25f*(age_-halfPeriod_):age_;
                    depth_=matches_?depth_+.30f*(peak_-depth_):peak_;
                    matches_=std::min(4,matches_+1);
                    if(matches_==3&&blend_==0.f)phase_=side>0?.08f:.58f;
                }else{matches_=0;depth_=0.f;}
            }else{matches_=0;depth_=0.f;}
            side_=side;age_=0.f;peak_=std::abs(residual);
        }
        if(age_>.23f||nearCentre_>=.065f){
            matches_=0;depth_=0.f;peak_=std::abs(residual);side_=0;
            age_=0.f;nearCentre_=0.f;
        }
        const bool periodic=matches_>=3;
        blend_=periodic?std::min(1.f,blend_+seconds*8.f):std::max(0.f,blend_-seconds*15.f);
        if(blend_>0.f){
            phase_+=seconds/(2.f*halfPeriod_);
            if(phase_>=1.f)phase_-=1.f;
        }
    }
    float contour(float source,std::size_t role) const noexcept {
        if(role>=3||blend_<=0.f)return source;
        constexpr std::array<float,3> follow{.96f,.82f,.68f};
        constexpr std::array<float,3> offsets{.04f,.23f,.43f};
        constexpr std::array<float,3> accents{.35f,.72f,1.f};
        float x=phase_+offsets[role];if(x>=1.f)x-=1.f;
        // Smooth triangle approximation, no trigonometry in the callback.
        const float v=1.f-4.f*std::abs(x-.25f-(x>.75f?1.f:0.f));
        const float wave=v*(2.f-std::abs(v));
        const float contrast=std::min(.075f,depth_*.15f)*accents[role]*wave;
        return source + blend_*(source*(follow[role]-1.f)+contrast);
    }
private:
    float age_=0.f,nearCentre_=0.f,peak_=0.f,halfPeriod_=.10f,depth_=0.f;
    float blend_=0.f,phase_=0.f;
    int side_=0,matches_=0;
};
}
