// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace arsonmix::harmony_v2 {
// Source-domain voicing guard for additive live backing only. Reuses the
// existing grain ring and lookback; no lead samples, extra buffer or FFT.
// 20 bounded observations per lag at a rate-normalized 1 kHz cadence.
class HarmonyWetSource final {
public:
    void prepare(double rate) noexcept {
        interval_=std::max(1,int(std::lround(rate/1000.)));
        attack_=rate>0.?float(-std::expm1(-1./(rate*.005))):1.f;
        release_=rate>0.?float(-std::expm1(-1./(rate*.002))):1.f;
        reset();
    }
    void reset() noexcept {counter_=0;target_=gain_=0.f;trusted_=admit_=false;}
    // A new source timeline requires fresh local evidence. Preserve the
    // smooth output gain rather than forcing an audible hard gate.
    void invalidate() noexcept {counter_=0;target_=0.f;trusted_=admit_=false;}
    bool trusted() const noexcept{return trusted_;}
    bool admit() const noexcept{return admit_;}
    template<std::size_t N>
    float tick(const std::array<float,N>& ring,std::uint64_t time,std::size_t center,
               std::size_t delay,float period,bool adaptive=false) noexcept {
        static_assert((N&(N-1))==0);
        if(!(period>=8.f&&period<=3200.f)||!std::isfinite(period)){
            target_=0;trusted_=admit_=false;counter_=0;
        }else if(counter_==0){
            // A centered one-period window and its preceding period are
            // completely inside the already captured source timeline.
            // The short forward extent anticipates consonant boundaries
            // only inside the wet lookback; no extra algorithmic delay.
            if(time>=delay+std::uint64_t(std::ceil(2.f*period))+2&&delay>=std::size_t(std::ceil(.5f*period))+2){
                const auto score=[&](float lag) noexcept {
                    float ab=0,energy=0;
                    const int whole=int(lag);const float frac=lag-whole,step=period*.05f;
                    for(int i=0;i<20;++i){
                        const int offset=int((float(i)-9.5f)*step);
                        const auto at=(center+static_cast<std::size_t>(offset))&(N-1);
                        const auto prev=(at-static_cast<std::size_t>(whole))&(N-1);
                        const float a=ring[at],b=ring[prev]+frac*(ring[(prev-1)&(N-1)]-ring[prev]);
                        ab+=a*b;energy+=a*a+b*b;
                    }
                    // Symmetric normalization rejects isolated transients,
                    // silence and amplitude mismatches without sqrt.
                    return energy>1.e-7f?2.f*ab/energy:0.f;
                };
                float q=score(period);
                // High harmonics make a small F0 error look aperiodic.
                // Try the two nearest alternatives only on uncertain input.
                if(q>=.25f&&q<.82f)q=std::max({q,score(period*.97f),score(period*1.03f)});
                // OPTIC only: a changing vocal F0 can differ from the
                // detector snapshot. Bounded local comparisons rescue trust,
                // not the target pitch. Never search an unrelated octave.
                if(adaptive&&q<.82f)
                    q=std::max({q,score(period*.94f),score(period*1.06f),
                                  score(period*.90f),score(period*1.10f)});
                target_=std::clamp((q-.30f)/.45f,0.f,1.f);
                // Hysteresis stops a weak consonant/noise decision from
                // repeatedly opening and closing grain admission.
                admit_=q>=(admit_?.38f:.52f);
                trusted_=q>=(trusted_?.60f:.72f);
            }else{target_=0;admit_=trusted_=false;}
            counter_=interval_;
        }
        if(counter_>0)--counter_;
        gain_+=(target_>gain_?attack_:release_)*(target_-gain_);
        if(std::abs(target_-gain_)<1.e-5f)gain_=target_;
        return gain_;
    }
private:
    int interval_=1,counter_=0;
    float attack_=1,release_=1,target_=0,gain_=0;
    bool trusted_=false,admit_=false;
};
}
