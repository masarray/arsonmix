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
inline constexpr unsigned quantum=16; // maximum control quantum
inline unsigned controlQuantum(double rate) noexcept {
    return std::clamp(static_cast<unsigned>(rate/3000.),1u,quantum);
}
inline constexpr double pi=3.14159265358979323846;
enum class Shape : std::uint8_t { bell, lowShelf, highShelf, highPass, lowPass, notch };
enum class Detector : std::uint8_t { internal, external };

struct Band {
    bool enabled=false, dynamicsEnabled=false;
    Shape shape=Shape::bell;
    Detector detector=Detector::internal;
    double frequency=1000., gain=0., q=1., range=-6., threshold=-24.;
    double attackMs=12., releaseMs=140.;
    // Distinguish an empty slot from a bypassed, editable band.
    bool present=false;
};
inline bool gainShape(Shape s) noexcept {
    return s==Shape::bell||s==Shape::lowShelf||s==Shape::highShelf;
}
// Immutable coefficients copied from actual AUDIO-owned filter state.
struct ResponseCoefficients {
    double g=.1,k=1.,m0=1.,m1=0.,m2=0.;
};
struct BandReadback {
    Band settings{};
    double dynamicDb=0., wet=0.;
    ResponseCoefficients response{};
    double detectorPower=0.;
};
struct MonitorSettings {
    double amount=1.,outputDb=0.;
    bool delta=false;
    int solo=-1;
};
struct PreparedMonitor {
    MonitorSettings settings{};
    double linearGain=1.;
};
struct Snapshot {
    std::array<BandReadback,bandCount> bands{};
    bool fxEnabled=true, externalAvailable=false;
    double fxWet=1.,sampleRate=0.;
    MonitorSettings monitor{};
    double amount=1.,outputLinear=1.,deltaWet=0.,soloWet=0.;
    ResponseCoefficients soloResponse{};
};
class Core;
class PreparedBand {
    friend class Core;
    Band settings_{};
    double rate_=0.,g_=0.,k_=1.,attack_=0.,release_=0.;
    double detectorPole_=0.,onsetPower_=0.,inverseOnset_=0.,saturationPower_=0.;
    std::size_t index_=bandCount;
public:
    std::size_t index() const noexcept { return index_; }
};

namespace detail {
// Trapezoidal integration of an analog two-integrator SVF. Positive g and k
// are interpolated, not arbitrary denominator coefficients. The output mix
// is independent of the state equations. Double state avoids LF cancellation.
using Mix=ResponseCoefficients;
struct Kernel {
    Mix c{}, target{}, delta{0,0,0,0,0};
    double a1=1./1.11, a2=.1/1.11;
    unsigned remaining=0;
    bool denominatorMoving=false;
    void update() noexcept {
        a1=1./(1.+c.g*(c.g+c.k)); a2=c.g*a1;
    }
    void reset(Mix v) noexcept { c=target=v;remaining=0;denominatorMoving=false;update(); }
    void aim(Mix v,unsigned steps) noexcept {
        if(v.g==target.g&&v.k==target.k&&v.m0==target.m0&&
           v.m1==target.m1&&v.m2==target.m2)return;
        target=v;remaining=steps;
        denominatorMoving=v.g!=c.g||v.k!=c.k;
        const double inv=1./steps;
        delta={(v.g-c.g)*inv,(v.k-c.k)*inv,(v.m0-c.m0)*inv,
               (v.m1-c.m1)*inv,(v.m2-c.m2)*inv};
    }
    void advance() noexcept {
        if(!remaining)return;
        if(--remaining==0)c=target;
        else {c.g+=delta.g;c.k+=delta.k;c.m0+=delta.m0;
              c.m1+=delta.m1;c.m2+=delta.m2;}
        if(denominatorMoving)update();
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
// M5: matched-pole bell magnitude fit, expressed in the SAME TPT SVF
// coordinates. Based on the analog pole mapping and magnitude conditions
// in Vicanek, Matched Second Order Digital Filters (2016), section 4.4.
// Fit positive boost, invert for cut: reciprocal response and positive
// stable denominator parameters even for deep cuts and broad Q.
// No new audio stage or state. Only design at the existing control quantum.
inline Mix bellMix(double g,double k,double a) noexcept {
    const double kb=k/a;
    const Mix conventional{g,kb,1.,kb*(a*a-1.),0.};
    // Preserve existing low-frequency PCM; blend POLES, not transfer
    // function coefficients, then refit the exact gain at the centre.
    constexpr double lo=.198912367379658,hi=.414213562373095;
    if(g<=lo)return conventional;
    const double w=2.*std::atan(g),x=g*g/(1.+g*g);
    const double boost=a<1.?1./a:a;
    const double q=.5*k/boost,G2=boost*boost*boost*boost;
    const double rho=std::exp(-q*w);
    const double matched1=-2.*rho*(q<=1.?std::cos(w*std::sqrt(1.-q*q)):
                                      std::cosh(w*std::sqrt(q*q-1.)));
    const double matched2=rho*rho;
    const double alpha=q*2.*g/(1.+g*g);
    const double blt1=-2.*(1.-g*g)/((1.+g*g)*(1.+alpha));
    const double blt2=(1.-alpha)/(1.+alpha);
    const double u=std::clamp((g-lo)/(hi-lo),0.,1.),blend=u*u*(3.-2.*u);
    const double a1=blt1+blend*(matched1-blt1),a2=blt2+blend*(matched2-blt2);
    double d0=1.+a1+a2,d1=2.*(1.-a2),d2=1.-a1+a2;
    // With x=sin^2(w/2), squared magnitude is a quadratic. Unity at
    // DC, exact peak and zero derivative at centre uniquely fix N:
    // N(x)=G^2 D(x)+(1-G^2) D(0) (1-x/x0)^2.
    double n0=d0;
    const double z=1.-1./x;
    const double hf=G2*d2*d2+(1.-G2)*d0*d0*z*z;
    if(!(hf>0.))return conventional;
    double n2=std::sqrt(hf);
    const double slope=G2*(d1*d1-2.*d0*(d0+d2))
                        -2.*(1.-G2)*d0*d0/x+2.*n0*(n0+n2);
    if(!(slope>0.))return conventional;
    double n1=std::sqrt(slope);
    if(a<1.){std::swap(d0,n0);std::swap(d1,n1);std::swap(d2,n2);}
    if(!(d0>0.&&d1>0.&&d2>0.))return conventional;
    const double cg=std::sqrt(d0/d2),ck=d1/(d2*cg),m0=n2/d2;
    const Mix fitted{cg,ck,m0,n1/(d2*cg)-m0*ck,n0/d0-m0};
    // At exactly zero gain retain the matched pole geometry but make
    // the output bit-transparent; avoid a gain-sign denominator jump.
    if(a==1.)return {cg,ck,1.,0.,0.};
    return fitted;
}
template<class Factor>
inline Mix audioMix(Shape shape,double g,double k,double db,Factor factor) noexcept {
        if(!gainShape(shape)) {
            if(shape==Shape::highPass)return {g,k,1.,-k,-1.};
            if(shape==Shape::lowPass)return {g,k,0.,0.,1.};
            return {g,k,1.,-k,0.};
        }
        const double a=db==0.?1.:factor(db),a2=a*a;
        if(shape==Shape::bell)return bellMix(g,k,a);
        const double root=db==0.?1.:factor(db*.5);
        if(shape==Shape::lowShelf)return {g/root,k,1.,k*(a-1.),a2-1.};
        return {g*root,k,a2,k*(1.-a)*a,1.-a2};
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
        p.settings_=b;p.settings_.present=b.present||b.enabled;p.index_=index;p.rate_=rate;
        // Preserve requested frequency in canonical state. Effective response
        // is clamped below Nyquist (also keeps prewarp well conditioned).
        p.g_=std::tan(pi*std::min(b.frequency,rate*.45)/rate);
        p.k_=1./b.q;
        const auto q=controlQuantum(rate);
        p.attack_=std::exp(-1000.*q/(rate*b.attackMs));
        p.release_=std::exp(-1000.*q/(rate*b.releaseMs));
        // Two cascaded RMS power poles suppress 2*f ripple without an
        // audio delay. LF needs longer averaging; HF remains responsive.
        const double f=std::min(b.frequency,rate*.45);
        // LF-only extension reduces rectification ripple and modulation
        // harmonics. Blend out by 200 Hz; keep existing upper-band timing.
        const double cycles=400.+200.*std::clamp((200.-f)/100.,0.,1.);
        const double rmsMs=std::clamp(cycles/f,2.,40.);
        p.detectorPole_=std::exp(-1000./(rate*rmsMs));
        p.onsetPower_=std::pow(10.,(b.threshold-3.)/10.);
        p.inverseOnset_=1./p.onsetPower_;
        p.saturationPower_=std::pow(10.,(b.threshold+9.)/10.);
        result=p;return true;
    }
    static bool prepareMonitor(const MonitorSettings& v,PreparedMonitor& out) noexcept {
        if(!std::isfinite(v.amount)||v.amount<0.||v.amount>2.||
           !std::isfinite(v.outputDb)||v.outputDb< -18.||v.outputDb>18.||
           v.solo< -1||v.solo>=static_cast<int>(bandCount))return false;
        out={v,std::pow(10.,v.outputDb/20.)};return true;
    }
    bool prepare(double rate) noexcept {
        if(!validRate(rate))return false;
        rate_=rate;active_=externalMask_=0;phase_=0;slots_={};
        quantum_=controlQuantum(rate);
        fx_={1.,1.,0.,0};externalAvailable_=false;
        monitor_={};amount_={1.,1.,0.,0};trim_={1.,1.,0.,0};
        delta_={};solo_={};soloKernel_={};soloL_={};soloR_={};
        fade_=std::max(1u,static_cast<unsigned>(rate*.005));
        paramPole_=std::exp(-1000.*quantum_/(rate*5.));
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
        const bool wasDynamic=s.dynamic;
        s.settings=p.settings_;s.targetG=p.g_;s.targetK=p.k_;
        s.dynamic=s.settings.enabled&&s.settings.dynamicsEnabled&&
                  gainShape(s.settings.shape)&&s.settings.range!=0.;
        s.external=s.settings.detector==Detector::external;
        s.needsUpdate=true;
        if(s.dynamic&&s.external)externalMask_|=bit;
        else externalMask_&=~bit;
        if(detectorChanged||(!wasDynamic&&s.dynamic))clearDetector(s);
        s.attack=p.attack_;s.release=p.release_;
        s.detectorPole=p.detectorPole_;s.onsetPower=p.onsetPower_;
        s.inverseOnset=p.inverseOnset_;s.saturationPower=p.saturationPower_;
        if(dormant&&s.settings.enabled) {
            s.g=s.targetG;s.k=s.targetK;s.base=s.settings.gain;s.dyn=0.;
            s.audio.reset(audioMix(s.settings.shape,s.g,s.k,s.base));
            s.det.reset(detectorMix(s.settings.shape,s.g,s.k));
            s.audioL={};s.audioR={};clearDetector(s);
            active_|=bit;
        }
        s.wet.aim(s.settings.enabled?1.:0.,fade_);
        return true;
    }
    // CONTROL prepares the linear gain, AUDIO applies a bounded transition.
    void applyMonitor(const PreparedMonitor& p) noexcept {
        if(rate_==0.)return;
        monitor_=p.settings;amount_.aim(monitor_.amount,fade_);
        trim_.aim(p.linearGain,fade_);delta_.aim(monitor_.delta?1.:0.,fade_);
        if(monitor_.solo<0)solo_.aim(0.,fade_);
    }
    void setFxEnabled(bool enabled) noexcept {
        if(rate_==0.)return;
        if(enabled&&fx_.value==0.&&fx_.target==0.) {
            soloL_={};soloR_={};solo_={};
            auto mask=active_;
            while(mask){const auto j=std::countr_zero(mask);mask&=mask-1;
                auto& s=slots_[j];s.audioL={};s.audioR={};clearDetector(s);
                s.dyn=0.;s.needsUpdate=true;
                s.audio.reset(audioMix(s.settings.shape,s.g,s.k,s.base));
            }
        }
        fx_.aim(enabled?1.:0.,fade_);
    }
    // Stereo linked detector: independently smoothed channel power, then
    // max(L,R). The detector sees the pre-cascade input or explicit sidechain.
    // Missing external sidechain means silence, never an implicit source swap.
    void processStereo(float* left,float* right,std::size_t frames,
                       const float* sideL=nullptr,const float* sideR=nullptr) noexcept {
        if(!left||!right||left==right||rate_==0.)return;
        const bool hadExternal=externalAvailable_;
        externalAvailable_=sideL&&sideR;
        if(hadExternal!=externalAvailable_){
            auto mask=externalMask_&active_;
            while(mask){const auto j=std::countr_zero(mask);mask&=mask-1;
                clearDetector(slots_[j]);
            }
        }
        const bool useExternal=externalAvailable_&&(externalMask_&active_);
        const bool monitorActive=!monitorNeutral();
        if(!active_&&!monitorActive){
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
            const double extL=useExternal?detail::clean(sideL[i]):0.;
            const double extR=useExternal?detail::clean(sideR[i]):0.;
            double l=dryL,r=dryR;auto mask=active_;
            while(mask) {
                const auto j=std::countr_zero(mask);mask&=mask-1;
                auto& s=slots_[j];
                if(phase_==0&&s.needsUpdate)updateBand(s);
                s.wet.advance();s.audio.advance();
                if(s.dynamic){
                    s.det.advance();
                    const double dl=s.detL.run(s.external?extL:dryL,s.det);
                    const double dr=s.detR.run(s.external?extR:dryR,s.det);
                    const double a=1.-s.detectorPole;
                    s.fastL+=a*(dl*dl-s.fastL);s.fastR+=a*(dr*dr-s.fastR);
                    s.powerL+=a*(s.fastL-s.powerL);s.powerR+=a*(s.fastR-s.powerR);
                }
                const double yl=s.audioL.run(l,s.audio),yr=s.audioR.run(r,s.audio);
                if(s.wet.value==1.){l=yl;r=yr;}
                else {l+=s.wet.value*(yl-l);r+=s.wet.value*(yr-r);}
                if(s.wet.value==0.&&s.wet.target==0.) {
                    active_&=~(std::uint32_t{1}<<j);
                    s.dyn=0.;clearDetector(s);
                }
            }
            // A nonfinite internal state is exceptional. Recover only the
            // affected channel, outside the ordinary filter inner loop.
            if(!std::isfinite(l)||!std::isfinite(r)){
                const bool badL=!std::isfinite(l),badR=!std::isfinite(r);
                auto recover=active_;
                while(recover){const auto j=std::countr_zero(recover);recover&=recover-1;
                    auto& s=slots_[j];
                    if(badL){s.audioL={};s.detL={};s.fastL=s.powerL=0.;}
                    if(badR){s.audioR={};s.detR={};s.fastR=s.powerR=0.;}
                }
                if(badL)l=dryL;
                if(badR)r=dryR;
            }
            if(monitorActive){
                if(phase_==0){
                    const bool valid=monitor_.solo>=0&&slots_[static_cast<std::size_t>(monitor_.solo)].settings.present;
                    if(valid){
                        const auto slot=static_cast<std::size_t>(monitor_.solo);
                        const auto& b=slots_[slot];
                        const bool running=(active_&(std::uint32_t{1}<<slot))!=0;
                        const double g=running?b.g:b.targetG,k=running?b.k:b.targetK;
                        const detail::Mix mix{g,k,0.,k,0.};
                        if(solo_.value==0.&&solo_.target==0.){
                            soloKernel_.reset(mix);soloL_={};soloR_={};
                        }else soloKernel_.aim(mix,quantum_);
                        solo_.aim(1.,fade_);
                    }else solo_.aim(0.,fade_);
                }
                amount_.advance();trim_.advance();delta_.advance();solo_.advance();
                // EQ amount is wet/dry intensity; Delta auditions the correction.
                l=dryL*(1.-delta_.value)+amount_.value*(l-dryL);
                r=dryR*(1.-delta_.value)+amount_.value*(r-dryR);
                if(solo_.value!=0.||solo_.target!=0.){
                    soloKernel_.advance();
                    l+=solo_.value*(soloL_.run(dryL,soloKernel_)-l);
                    r+=solo_.value*(soloR_.run(dryR,soloKernel_)-r);
                }
                l*=trim_.value;r*=trim_.value;
            }
            left[i]=detail::output(fx_.value==1.?l:dryL+fx_.value*(l-dryL));
            right[i]=detail::output(fx_.value==1.?r:dryR+fx_.value*(r-dryR));
            if(++phase_==quantum_)phase_=0;
            if(!active_&&!monitorActive){
                const auto remaining=frames-i-1;
                fx_.advanceBy(remaining);advancePhase(remaining);return;
            }
        }
    }
    Snapshot snapshot() const noexcept {
        Snapshot s{};s.fxEnabled=fx_.target!=0.;s.fxWet=fx_.value;
        s.externalAvailable=externalAvailable_;s.sampleRate=rate_;
        s.monitor=monitor_;s.amount=amount_.value;s.outputLinear=trim_.value;
        s.deltaWet=delta_.value;s.soloWet=solo_.value;s.soloResponse=soloKernel_.c;
        for(std::size_t i=0;i<bandCount;++i) {
            const auto& b=slots_[i];
            s.bands[i]={b.settings,fx_.value!=0.?b.dyn:0.,b.wet.value,
                        b.audio.c,std::max(b.powerL,b.powerR)};
        }
        return s;
    }
private:
    struct Slot {
        Band settings{};
        double targetG=.1,targetK=1.,g=.1,k=1.,base=0.,dyn=0.;
        double attack=0.,release=0.,powerL=0.,powerR=0.,fastL=0.,fastR=0.;
        double detectorPole=0.,onsetPower=0.,inverseOnset=0.,saturationPower=0.;
        bool dynamic=false,external=false,needsUpdate=false;
        detail::WetRamp wet{};
        detail::Kernel audio{},det{};
        detail::History audioL{},audioR{},detL{},detR{};
    };
    static void clearDetector(Slot& s) noexcept {
        s.detL={};s.detR={};s.fastL=s.fastR=s.powerL=s.powerR=0.;
    }
    void advancePhase(std::size_t frames) noexcept {
        phase_=static_cast<unsigned>((phase_+frames%quantum_)%quantum_);
    }
    bool monitorNeutral() const noexcept {
        return monitor_.solo<0&&solo_.value==0.&&solo_.target==0.&&
               amount_.value==1.&&amount_.target==1.&&trim_.value==1.&&trim_.target==1.&&
               delta_.value==0.&&delta_.target==0.;
    }
    void advanceBypassed(std::size_t frames) noexcept {
        amount_.advanceBy(frames);trim_.advanceBy(frames);delta_.advanceBy(frames);solo_.advanceBy(frames);
        auto mask=active_;
        while(mask){const auto j=std::countr_zero(mask);mask&=mask-1;
            auto& s=slots_[j];s.wet.advanceBy(frames);
            if(s.wet.value==0.&&s.wet.target==0.){
                active_&=~(std::uint32_t{1}<<j);s.dyn=0.;clearDetector(s);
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
        return detail::audioMix(shape,g,k,db,[this](double v){return factor(v);});
    }
    static detail::Mix detectorMix(Shape shape,double g,double k) noexcept {
        // Shelf detector is monotonic regardless of audio shelf Q.
        constexpr double butterworth=1.4142135623730951;
        if(shape==Shape::lowShelf)return {g,butterworth,0.,0.,1.};
        if(shape==Shape::highShelf)return {g,butterworth,1.,-butterworth,-1.};
        return {g,k,0.,k,0.};
    }
    void updateBand(Slot& s) noexcept {
        s.g=detail::follow(s.g,s.targetG,paramPole_);
        s.k=detail::follow(s.k,s.targetK,paramPole_);
        s.base=detail::follow(s.base,s.settings.gain,paramPole_);
        if(s.dynamic){
            // Outside the knee, no transcendental calculation is needed.
            // Inside it, retain the exact M1 signed smoothstep in dB.
            if(s.fastL<1.e-28)s.fastL=0.;
            if(s.fastR<1.e-28)s.fastR=0.;
            if(s.powerL<1.e-28)s.powerL=0.;
            if(s.powerR<1.e-28)s.powerR=0.;
            const double power=std::max(s.powerL,s.powerR);
            double desired=0.;
            if(power>=s.saturationPower)desired=s.settings.range;
            else if(power>s.onsetPower){
                const double t=std::clamp((10./12.)*std::log10(power*s.inverseOnset),0.,1.);
                desired=s.settings.range*t*t*(3.-2.*t);
            }
            const double pole=std::abs(desired)>std::abs(s.dyn)?s.attack:s.release;
            s.dyn=detail::follow(s.dyn,desired,pole);
            s.det.aim(detectorMix(s.settings.shape,s.g,s.k),quantum_);
        } else {
            s.dyn=detail::follow(s.dyn,0.,paramPole_);
            clearDetector(s);
        }
        s.audio.aim(audioMix(s.settings.shape,s.g,s.k,s.base+s.dyn),quantum_);
        // Keep the audio filter running; avoid recurring control evaluation
        // after a static band has converged to accepted parameters.
        s.needsUpdate=s.dynamic||s.g!=s.targetG||s.k!=s.targetK||
                      s.base!=s.settings.gain||s.dyn!=0.;
    }
    std::array<Slot,bandCount> slots_{};
    std::array<double,1441> factors_{};
    double rate_=0.,paramPole_=0.;
    unsigned fade_=1,phase_=0,quantum_=quantum;
    std::uint32_t active_=0,externalMask_=0;
    detail::WetRamp fx_{1.,1.,0.,0};
    bool externalAvailable_=false;
    MonitorSettings monitor_{};
    detail::WetRamp amount_{1.,1.,0.,0},trim_{1.,1.,0.,0},delta_{},solo_{};
    detail::Kernel soloKernel_{};
    detail::History soloL_{},soloR_{};
};
} // namespace armix::builtin_fx::dynamic_eq
