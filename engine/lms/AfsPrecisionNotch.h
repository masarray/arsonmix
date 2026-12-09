// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <numbers>
#include <optional>

namespace armix::lms::afs {
// CONTROL/bench preparation only. Bandwidth is absolute -3 dB, not RBJ Q.
struct NotchSpec {
    double hz{}, depthDb{}, bandwidthHz{};
    bool operator==(const NotchSpec&) const = default;
};
struct Coefficients {
    double b0{1}, b1{}, b2{}, a1{}, a2{};
    bool operator==(const Coefficients&) const = default;
};
struct PreparedNotch {
    NotchSpec spec{};
    Coefficients c{};
    bool enabled{};
    bool operator==(const PreparedNotch&) const = default;
};
inline double octaveBandwidth(double hz,double octaves) noexcept {
    return 2.*hz*std::sinh(std::log(2.)*octaves*.5);
}
inline std::optional<PreparedNotch> prepare(NotchSpec s,double rate) noexcept {
    if(!std::isfinite(rate)||rate<8000.||rate>384000.||
       !std::isfinite(s.hz)||!std::isfinite(s.depthDb)||!std::isfinite(s.bandwidthHz)||
       s.hz<20.||s.hz>=rate*.45||s.depthDb<4.||s.depthDb>24.||
       s.bandwidthHz<.1||s.bandwidthHz>=rate*.25)return {};
    constexpr double pi=std::numbers::pi_v<double>;
    const double a=std::pow(10.,-s.depthDb/40.),p=std::pow(10.,-.3);
    const double h=std::sqrt((p/(a*a)-a*a)/(1.-p));
    const double alpha=std::tan(pi*s.bandwidthHz/rate)/h;
    const double c=std::cos(2.*pi*s.hz/rate),a0=1.+alpha/a;
    const Coefficients b{(1.+alpha*a)/a0,-2.*c/a0,(1.-alpha*a)/a0,-2.*c/a0,(1.-alpha/a)/a0};
    // Jury conditions for the normalized real second-order denominator.
    if(!std::isfinite(alpha)||!(1.+b.a1+b.a2>0.)||!(1.-b.a1+b.a2>0.)||!(1.-b.a2>0.))return {};
    return PreparedNotch{s,b,true};
}
inline double responseDb(const PreparedNotch& n,double hz,double rate) noexcept {
    if(!n.enabled)return 0.;
    if(!std::isfinite(hz)||!std::isfinite(rate)||rate<=0.||hz<0.||hz>rate*.5)return 0.;
    const auto z=std::polar(1.,-2.*std::numbers::pi_v<double>*hz/rate),z2=z*z;
    const auto& c=n.c;
    return 20.*std::log10(std::abs((c.b0+c.b1*z+c.b2*z2)/(1.+c.a1*z+c.a2*z2)));
}
// AUDIO-owned, fixed memory, no allocation/lock/FFT. Independent stereo state.
struct FilterState {
    double z1{},z2{};
    double run(double x,const PreparedNotch& n) noexcept {
        if(!n.enabled)return x;
        const auto& c=n.c;
        const double y=c.b0*x+z1;
        z1=c.b1*x-c.a1*y+z2;z2=c.b2*x-c.a2*y;
        return y;
    }
    void flushDenormal() noexcept {
        if(std::abs(z1)<1.e-28)z1=0.;
        if(std::abs(z2)<1.e-28)z2=0.;
    }
};
// Only AUDIO calls these methods. Caller owns publication, rate epoch, and ACK.
// This is a PCM bench primitive; no automatic deployment policy is implied.
class NotchBank final {
public:
    static constexpr std::size_t capacity=24;
    using Bank=std::array<PreparedNotch,capacity>;
private:
    struct Slot {
        PreparedNotch current{},target{};
        std::array<FilterState,2> a{},b{};
        unsigned remaining{};
    };
    std::array<Slot,capacity> slots_{};
    Bank desired_{};
    unsigned fade_=144;
public:
    // Call only at detached/reprepared lifecycle boundary.
    void reset(double rate) noexcept {
        slots_={};desired_={};
        fade_=std::isfinite(rate)?static_cast<unsigned>(std::clamp(rate*.003,24.,1152.)):144u;
    }
    void request(const Bank& prepared) noexcept {desired_=prepared;}
    bool settled() const noexcept {
        for(std::size_t i=0;i<capacity;++i)if(slots_[i].remaining||!(slots_[i].current==desired_[i]))return false;
        return true;
    }
    void process(float* l,float* r,std::size_t frames) noexcept {
        if(!l||!r||!frames)return;
        for(std::size_t i=0;i<capacity;++i){
            auto& s=slots_[i];
            // Coalesce edits while a stable endpoint transition finishes.
            if(!s.remaining&&!(s.current==desired_[i])){
                s.target=desired_[i];s.b={};s.remaining=fade_;
            }
            if(!s.remaining&&!s.current.enabled)continue;
            for(std::size_t j=0;j<frames;++j){
                const double x=l[j],y=r[j];
                if(s.remaining){
                    const double mix=double(fade_-s.remaining+1)/double(fade_);
                    l[j]=static_cast<float>(std::lerp(s.a[0].run(x,s.current),s.b[0].run(x,s.target),mix));
                    r[j]=static_cast<float>(std::lerp(s.a[1].run(y,s.current),s.b[1].run(y,s.target),mix));
                    if(--s.remaining==0){s.current=s.target;s.a=s.b;}
                }else{
                    l[j]=static_cast<float>(s.a[0].run(x,s.current));
                    r[j]=static_cast<float>(s.a[1].run(y,s.current));
                }
            }
            for(auto& c:s.a)c.flushDenormal();
            for(auto& c:s.b)c.flushDenormal();
        }
    }
};
} // namespace armix::lms::afs
