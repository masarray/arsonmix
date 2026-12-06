// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DspPrimitives.h"
#include <array>
#include <cstdint>
namespace rappson::dsp {
// Source-local aperiodicity veto. Uses the already available latency
// lookback; no extra delay, new pitch observations or guessed waveform.
// High roughness alone is not evidence: bright periodic vowels pass.
class ArticulationGuard final {
public:
    void prepare(double rate) noexcept {
        stride_=std::max(1u,static_cast<unsigned>(std::lround(rate/8000.)));
        attack_=1.f/static_cast<float>(std::max(1.,std::round(rate*.0006)));
        release_=1.f/static_cast<float>(std::max(1.,std::round(rate*.002)));
        reset();
    }
    void reset() noexcept {gain_=target_=1.f;periodic_=false;}
    template<std::size_t N> void observe(const std::array<float,N>& ring,std::uint64_t now,unsigned delay,float period,bool relevant) noexcept {
        target_=1.f;periodic_=false;
        if(!relevant||!std::isfinite(period)||period<8.f||period>3200.f)return;
        static_assert(N>0&&(N&(N-1))==0);
        constexpr unsigned taps=24;
        const unsigned span=(taps/2)*stride_;
        const unsigned lag=static_cast<unsigned>(period);
        const float frac=period-lag;
        if(delay<span+1||now<static_cast<std::uint64_t>(delay)+span+lag+stride_+2||delay+span+lag+stride_+2>=N)return;
        const auto start=now-delay-span;
        constexpr auto mask=N-1;
        float energy=0,refEnergy=0,error=0,rough=0;
        float previous=ring[(start-stride_)&mask];
        for(unsigned i=0;i<taps;++i){
            const auto at=start+i*stride_;
            const float x=ring[at&mask],a=ring[(at-lag)&mask],b=ring[(at-lag-1)&mask];
            const float y=a+frac*(b-a),d=x-y,h=x-previous;previous=x;
            energy+=x*x;refEnergy+=y*y;error+=d*d;rough+=h*h;
        }
        if(energy<1.e-9f)return;
        const float mismatch=error/(energy+refEnergy+1.e-12f),roughness=rough/energy;
        // Only suppress a transient re-trigger when the local waveform and
        // previous period agree, including their energy. A fresh onset or
        // plosive is not stable just because the tracker still reports F0.
        periodic_=mismatch<.085f&&refEnergy>.65f*energy&&refEnergy<1.55f*energy;
        const auto smooth=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3.f-2.f*x);};
        target_=1.f-smooth((mismatch-.45f)/.40f)*smooth((roughness-.65f)/.65f);
    }
    bool admit()const noexcept{return target_>.15f;}
    bool stablePeriodic()const noexcept{return periodic_;}
    float tick()noexcept{gain_+=std::clamp(target_-gain_,-attack_,release_);return gain_;}
    float target()const noexcept{return target_;}
private:
    unsigned stride_=6;float attack_=1,release_=1,gain_=1,target_=1;bool periodic_=false;
};
}
