// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace armix::builtin_fx::dynamic_eq {
inline constexpr std::size_t bandCount=24;
inline constexpr unsigned quantum=16;
inline constexpr double pi=3.14159265358979323846;
enum class Shape : std::uint8_t { bell, lowShelf, highShelf, highPass, lowPass, notch };
enum class Detector : std::uint8_t { internal, external };

struct Band {
    bool enabled=false, dynamicsEnabled=false;
    Shape shape=Shape::bell;
    Detector detector=Detector::internal;
    double frequency=1000., gain=0., q=1., range=-6., threshold=-24.;
    double attackMs=12., releaseMs=140.;
};
inline bool gainShape(Shape s) noexcept {
    return s==Shape::bell||s==Shape::lowShelf||s==Shape::highShelf;
}
struct BandReadback {
    Band settings{};
    double dynamicDb=0., wet=0.;
};
struct Snapshot {
    std::array<BandReadback,bandCount> bands{};
    bool fxEnabled=true, externalAvailable=false;
    double fxWet=1.;
};
class Core;
class PreparedBand {
    friend class Core;
    Band settings_{};
    double rate_=0.,g_=0.,k_=1.,attack_=0.,release_=0.;
    std::size_t index_=bandCount;
public:
    std::size_t index() const noexcept { return index_; }
};

namespace detail {
// Trapezoidal integration of an analog two-integrator SVF. Positive g and k
// are interpolated, not arbitrary denominator coefficients. The output mix
// is independent of the state equations. Double state avoids LF cancellation.
struct Mix {
    double g=.1,k=1.,m0=1.,m1=0.,m2=0.;
};
struct Kernel {
    Mix c{}, target{}, delta{0,0,0,0,0};
    double a1=1./1.11, a2=.1/1.11;
    unsigned remaining=0;
    void update() noexcept {
        a1=1./(1.+c.g*(c.g+c.k)); a2=c.g*a1;
    }
    void reset(Mix v) noexcept { c=target=v;remaining=0;update(); }
    void aim(Mix v) noexcept {
        if(v.g==target.g&&v.k==target.k&&v.m0==target.m0&&
           v.m1==target.m1&&v.m2==target.m2)return;
        target=v;remaining=quantum;
        constexpr double inv=1./quantum;
        delta={(v.g-c.g)*inv,(v.k-c.k)*inv,(v.m0-c.m0)*inv,
               (v.m1-c.m1)*inv,(v.m2-c.m2)*inv};
    }
    void advance() noexcept {
        if(!remaining)return;
        if(--remaining==0)c=target;
        else {c.g+=delta.g;c.k+=delta.k;c.m0+=delta.m0;
              c.m1+=delta.m1;c.m2+=delta.m2;}
        update();
    }
};
struct History {
    double s1=0.,s2=0.;
    double run(double x,const Kernel& k) noexcept {
        const double v1=k.a1*s1+k.a2*(x-s2);
        const double v2=s2+k.c.g*v1;
        s1=2.*v1-s1;s2=2.*v2-s2;
        // Protect the filter from subnormal state without adding noise.
        if(std::abs(s1)<1.e-28)s1=0.;
        if(std::abs(s2)<1.e-28)s2=0.;
        return k.c.m0*x+k.c.m1*v1+k.c.m2*v2;
    }
};
struct WetRamp {
    double value=0.,target=0.,step=0.;
    unsigned left=0;
    void aim(double v,unsigned n) noexcept {
        if(v==target)return;
        target=v;left=n;step=(target-value)/n;
    }
    void advanceBy(std::size_t n) noexcept {
        if(!left)return;
        if(n>=left){left=0;value=target;return;}
        left-=static_cast<unsigned>(n);
        value=target-step*left;
    }
    void advance() noexcept {advanceBy(1);}
};
inline double follow(double current,double target,double factor) noexcept {
    const double next=target+factor*(current-target);
    return std::abs(next-target)<1.e-8?target:next;
}
// Numerical containment, not an audio limiter: +/-120 dBFS is far
// beyond valid operational headroom. Prevent adversarial cascades from
// overflowing PCM float or contaminating downstream processors.
inline constexpr double numericalCeiling=1.e6;
inline double clean(float v) noexcept {
    return std::isfinite(v)?std::clamp(static_cast<double>(v),-numericalCeiling,numericalCeiling):0.;
}
inline float output(double v) noexcept {
    return std::isfinite(v)?static_cast<float>(std::clamp(v,-numericalCeiling,numericalCeiling)):0.f;
}
} // namespace detail

// Unpublished prepare / CONTROL-only prepareBand / exclusive AUDIO-only apply,
// processing and snapshot. No shared mutable filter state; no JUCE, UI, FFT,
// allocator, locks, waits, lookahead or audio FIFO. Same source-time PCM in/out.
class Core final {
public:
    static constexpr unsigned addedLatencySamples=0;
    static constexpr std::size_t maxBands=bandCount;
    static bool validRate(double rate) noexcept {
        return std::isfinite(rate)&&rate>=8000.&&rate<=384000.;
    }
    static bool prepareBand(std::size_t index,const Band& b,double rate,
                            PreparedBand& result) noexcept {
        if(index>=bandCount||!validRate(rate)||
           static_cast<unsigned>(b.shape)>static_cast<unsigned>(Shape::notch)||
           static_cast<unsigned>(b.detector)>static_cast<unsigned>(Detector::external))
            return false;
        const auto valid=[](double v,double lo,double hi) {
            return std::isfinite(v)&&v>=lo&&v<=hi;
        };
        if(!valid(b.frequency,10.,24000.)||!valid(b.gain,-18.,18.)||
           !valid(b.q,.2,20.)||!valid(b.range,-18.,18.)||
           !valid(b.threshold,-80.,0.)||!valid(b.attackMs,.1,200.)||
           !valid(b.releaseMs,5.,2000.))return false;
        PreparedBand p;
        p.settings_=b;p.index_=index;p.rate_=rate;
        // Preserve requested frequency in canonical state. Effective response
        // is clamped below Nyquist (also keeps prewarp well conditioned).
        p.g_=std::tan(pi*std::min(b.frequency,rate*.45)/rate);
        p.k_=1./b.q;
        p.attack_=std::exp(-1000.*quantum/(rate*b.attackMs));
        p.release_=std::exp(-1000.*quantum/(rate*b.releaseMs));
        result=p;return true;
    }
    bool prepare(double rate) noexcept {
        if(!validRate(rate))return false;
        rate_=rate;active_=0;phase_=0;slots_={};
        fx_={1.,1.,0.,0};externalAvailable_=false;
        fade_=std::max(1u,static_cast<unsigned>(rate*.005));
        paramPole_=std::exp(-1000.*quantum/(rate*5.));
        envelopePole_=std::exp(-1000./(rate*5.));
        for(std::size_t i=0;i<factors_.size();++i)
            factors_[i]=std::pow(10.,(-36.+.05*static_cast<double>(i))/40.);
        return true;
    }
    double sampleRate() const noexcept { return rate_; }
    bool apply(const PreparedBand& p) noexcept {
        if(rate_==0.||p.rate_!=rate_||p.index_>=bandCount)return false;
        const auto bit=std::uint32_t{1}<<p.index_;
        auto& s=slots_[p.index_];
        const bool dormant=(active_&bit)==0;
        const bool detectorChanged=s.settings.detector!=p.settings_.detector;
        s.settings=p.settings_;s.targetG=p.g_;s.targetK=p.k_;
        if(detectorChanged){s.detL={};s.detR={};s.powerL=s.powerR=0.;}
        s.attack=p.attack_;s.release=p.release_;
        if(dormant&&s.settings.enabled) {
            s.g=s.targetG;s.k=s.targetK;s.base=s.settings.gain;s.dyn=0.;
            s.audio.reset(audioMix(s.settings.shape,s.g,s.k,s.base));
            s.det.reset(detectorMix(s.settings.shape,s.g,s.k));
            s.audioL={};s.audioR={};s.detL={};s.detR={};s.powerL=s.powerR=0.;
            active_|=bit;
        }
        s.wet.aim(s.settings.enabled?1.:0.,fade_);
        return true;
    }
    void setFxEnabled(bool enabled) noexcept {
        if(rate_==0.)return;
        if(enabled&&fx_.value==0.&&fx_.target==0.) {
            for(auto& s:slots_){s.audioL={};s.audioR={};s.detL={};
                s.detR={};s.powerL=s.powerR=s.dyn=0.;}
        }
        fx_.aim(enabled?1.:0.,fade_);
    }
    // Stereo linked detector: independently smoothed channel power, then
    // max(L,R). The detector sees the pre-cascade input or explicit sidechain.
    // Missing external sidechain means silence, never an implicit source swap.
    void processStereo(float* left,float* right,std::size_t frames,
                       const float* sideL=nullptr,const float* sideR=nullptr) noexcept {
        if(!left||!right||left==right||rate_==0.)return;
        externalAvailable_=sideL&&sideR;
        if(!active_){
            fx_.advanceBy(frames);
            advancePhase(frames);
            return;
        }
        if(fx_.value==0.&&fx_.target==0.){
            advanceBypassed(frames);
            return;
        }
        for(std::size_t i=0;i<frames;++i) {
            fx_.advance();
            if(fx_.value==0.&&fx_.target==0.) {
                // The remaining dry samples stay bit-exact. Finish bypass
                // transitions once for the remainder, not once per sample.
                advanceBypassed(frames-i);
                return;
            }
            const double dryL=detail::clean(left[i]),dryR=detail::clean(right[i]);
            const double extL=externalAvailable_?detail::clean(sideL[i]):0.;
            const double extR=externalAvailable_?detail::clean(sideR[i]):0.;
            double l=dryL,r=dryR;auto mask=active_;
            while(mask) {
                const auto j=std::countr_zero(mask);mask&=mask-1;
                auto& s=slots_[j];
                if(phase_==0) updateBand(s);
                s.wet.advance();s.audio.advance();
                const bool dynamic=s.settings.dynamicsEnabled&&s.settings.enabled&&
                    gainShape(s.settings.shape)&&s.settings.range!=0.;
                if(dynamic){
                    s.det.advance();
                    const bool external=s.settings.detector==Detector::external;
                    const double dl=s.detL.run(external?extL:dryL,s.det);
                    const double dr=s.detR.run(external?extR:dryR,s.det);
                    s.powerL=dl*dl+envelopePole_*(s.powerL-dl*dl);
                    s.powerR=dr*dr+envelopePole_*(s.powerR-dr*dr);
                }
                const double yl=s.audioL.run(l,s.audio),yr=s.audioR.run(r,s.audio);
                l+=s.wet.value*(yl-l);r+=s.wet.value*(yr-r);
                if(s.wet.value==0.&&s.wet.target==0.) {
                    active_&=~(std::uint32_t{1}<<j);
                    s.dyn=s.powerL=s.powerR=0.;
                }
            }
            // A nonfinite internal state is exceptional. Recover only the
            // affected channel, outside the ordinary filter inner loop.
            if(!std::isfinite(l)||!std::isfinite(r)){
                const bool badL=!std::isfinite(l),badR=!std::isfinite(r);
                auto recover=active_;
                while(recover){const auto j=std::countr_zero(recover);recover&=recover-1;
                    auto& s=slots_[j];
                    if(badL){s.audioL={};s.detL={};s.powerL=0.;}
                    if(badR){s.audioR={};s.detR={};s.powerR=0.;}
                }
                if(badL)l=dryL;
                if(badR)r=dryR;
            }
            left[i]=detail::output(dryL+fx_.value*(l-dryL));
            right[i]=detail::output(dryR+fx_.value*(r-dryR));
            phase_=(phase_+1)%quantum;
        }
    }
    Snapshot snapshot() const noexcept {
        Snapshot s{};s.fxEnabled=fx_.target!=0.;s.fxWet=fx_.value;
        s.externalAvailable=externalAvailable_;
        for(std::size_t i=0;i<bandCount;++i) {
            const auto& b=slots_[i];
            s.bands[i]={b.settings,fx_.value!=0.?b.dyn:0.,b.wet.value};
        }
        return s;
    }
private:
    struct Slot {
        Band settings{};
        double targetG=.1,targetK=1.,g=.1,k=1.,base=0.,dyn=0.;
        double attack=0.,release=0.,powerL=0.,powerR=0.;
        detail::WetRamp wet{};
        detail::Kernel audio{},det{};
        detail::History audioL{},audioR{},detL{},detR{};
    };
    void advancePhase(std::size_t frames) noexcept {
        phase_=static_cast<unsigned>((phase_+frames%quantum)%quantum);
    }
    void advanceBypassed(std::size_t frames) noexcept {
        auto mask=active_;
        while(mask){const auto j=std::countr_zero(mask);mask&=mask-1;
            auto& s=slots_[j];s.wet.advanceBy(frames);
            if(s.wet.value==0.&&s.wet.target==0.){
                active_&=~(std::uint32_t{1}<<j);s.dyn=s.powerL=s.powerR=0.;
            }
        }
        advancePhase(frames);
    }
    // A=10^(gain/40). Bounded table shared by all bands in the instance.
    double factor(double db) const noexcept {
        const double x=(std::clamp(db,-36.,36.)+36.)*20.;
        const auto i=static_cast<std::size_t>(x);
        if(i>=factors_.size()-1)return factors_.back();
        return factors_[i]+(x-i)*(factors_[i+1]-factors_[i]);
    }
    detail::Mix audioMix(Shape shape,double g,double k,double db) const noexcept {
        if(!gainShape(shape)) {
            if(shape==Shape::highPass)return {g,k,1.,-k,-1.};
            if(shape==Shape::lowPass)return {g,k,0.,0.,1.};
            return {g,k,1.,-k,0.};
        }
        const double a=db==0.?1.:factor(db),a2=a*a;
        if(shape==Shape::bell){const double kb=k/a;return {g,kb,1.,kb*(a2-1.),0.};}
        const double root=db==0.?1.:factor(db*.5);
        if(shape==Shape::lowShelf)return {g/root,k,1.,k*(a-1.),a2-1.};
        return {g*root,k,a2,k*(1.-a)*a,1.-a2};
    }
    static detail::Mix detectorMix(Shape shape,double g,double k) noexcept {
        if(shape==Shape::lowShelf)return {g,k,0.,0.,1.};
        if(shape==Shape::highShelf)return {g,k,1.,-k,-1.};
        return {g,k,0.,k,0.};
    }
    void updateBand(Slot& s) noexcept {
        s.g=detail::follow(s.g,s.targetG,paramPole_);
        s.k=detail::follow(s.k,s.targetK,paramPole_);
        s.base=detail::follow(s.base,s.settings.gain,paramPole_);
        const bool dynamic=s.settings.enabled&&s.settings.dynamicsEnabled&&
            gainShape(s.settings.shape)&&s.settings.range!=0.;
        if(dynamic){
            const double power=std::max(s.powerL,s.powerR);
            // One log per active dynamic band per fixed control quantum,
            // not per sample. Soft saturating 12 dB transition, -3 dB onset.
            const double db=10.*std::log10(std::max(power,1.e-12));
            const double t=std::clamp((db-s.settings.threshold+3.)/12.,0.,1.);
            const double desired=s.settings.range*t*t*(3.-2.*t);
            const double pole=std::abs(desired)>std::abs(s.dyn)?s.attack:s.release;
            s.dyn=detail::follow(s.dyn,desired,pole);
            s.det.aim(detectorMix(s.settings.shape,s.g,s.k));
        } else {
            s.dyn=detail::follow(s.dyn,0.,paramPole_);
            s.powerL=s.powerR=0.;s.detL={};s.detR={};
        }
        s.audio.aim(audioMix(s.settings.shape,s.g,s.k,s.base+s.dyn));
    }
    std::array<Slot,bandCount> slots_{};
    std::array<double,1441> factors_{};
    double rate_=0.,paramPole_=0.,envelopePole_=0.;
    unsigned fade_=1,phase_=0;
    std::uint32_t active_=0;
    detail::WetRamp fx_{1.,1.,0.,0};
    bool externalAvailable_=false;
};
} // namespace armix::builtin_fx::dynamic_eq
