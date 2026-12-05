// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace armix::sonku::p102 {
// Owner-audition candidate, not a replacement for the admitted P102.3 blob.
// Shared same-ear post-stage voicing only: preserve the binaural level ratio
// at each frequency in the linear regime; never invoke for dry-only or old SonKu.
class ImmerSIBNaturalBalance final {
    struct C{double b0=1,b1=0,b2=0,a1=0,a2=0;};
    struct S{double z1=0,z2=0;};
    using StereoState=std::array<S,2>;
    static C norm(double b0,double b1,double b2,double a0,double a1,double a2) noexcept{
        return {b0/a0,b1/a0,b2/a0,a1/a0,a2/a0};
    }
    static C bell(double sr,double hz,double q,double db) noexcept{
        const double w=6.283185307179586*hz/sr,A=std::pow(10.,db/40.),a=std::sin(w)/(2*q),co=std::cos(w);
        return norm(1+a*A,-2*co,1-a*A,1+a/A,-2*co,1-a/A);
    }
    static C shelf(double sr,double hz,double db) noexcept{
        const double w=6.283185307179586*hz/sr,A=std::pow(10.,db/40.),co=std::cos(w),k=std::sqrt(2*A)*std::sin(w);
        return norm(A*((A+1)+(A-1)*co+k),-2*A*((A-1)+(A+1)*co),A*((A+1)+(A-1)*co-k),
            (A+1)-(A-1)*co+k,2*((A-1)-(A+1)*co),(A+1)-(A-1)*co-k);
    }
    static double run(const C& c,S& s,double x) noexcept{
        const double y=c.b0*x+s.z1;
        s.z1=c.b1*x-c.a1*y+s.z2;s.z2=c.b2*x-c.a2*y;
        if(std::abs(s.z1)<1.e-25)s.z1=0;
        if(std::abs(s.z2)<1.e-25)s.z2=0;
        return y;
    }
public:
    static constexpr unsigned sectionsPerEar=4;
    bool prepare(double rate) noexcept{
        if(!std::isfinite(rate)||(std::abs(rate-44100.)>.1&&std::abs(rate-48000.)>.1))return false;
        // Only four sections. Keep bass/body, temper presence, retain a
        // modest shelf past the upper-mid band. Do not dynamically chase
        // signal level or alter the original early/late or direct image.
        c_={bell(rate,230.,.90,4.70),bell(rate,1050.,.90,1.65),
            bell(rate,6500.,2.1,-1.65),shelf(rate,3800.,2.6)};
        step_=float(1.-std::exp(-1./(.025*rate)));
        release_=float(1.-std::exp(-1./(.08*rate)));
        reset();return true;
    }
    void reset() noexcept{
        // Room off and bypass may call this every sample. Only clear the
        // finite history once when leaving a sounding EQ epoch.
        if(active_){state_={};mix_=0;safety_=1;active_=false;}
    }
    void process(float& l,float& r,float mix) noexcept{
        const float target=std::clamp(mix,0.f,1.f);
        if(target==0.f&&!active_)return;
        active_=true;
        mix_+=step_*(target-mix_);
        if(std::abs(mix_-target)<1.e-6f)mix_=target;
        double a=l,b=r;
        for(unsigned i=0;i<sectionsPerEar;++i){
            a=run(c_[i],state_[i][0],a);b=run(c_[i],state_[i][1],b);
        }
        l+=mix_*(float(a)-l);r+=mix_*(float(b)-r);
        const float peak=std::max(std::abs(l),std::abs(r));
        safety_=std::min(peak>.98f?.98f/peak:1.f,safety_+release_);
        l*=safety_;r*=safety_;
    }
private:
    std::array<C,sectionsPerEar> c_{};
    std::array<StereoState,sectionsPerEar> state_{};
    float mix_=0,step_=0,release_=0,safety_=1;
    bool active_=false;
};
}
