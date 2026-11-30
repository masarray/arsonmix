// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Parameters.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
namespace armix::builtin_fx::enhancer {
// Independently authored causal musical residual engine. Audio-thread-owned
// after prepare. No dynamic storage, device, framework or UI dependency.
class Core final {
    struct Biquad {
        float b0=0,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
        void band(double fs,double hz,double q) noexcept {
            const double w=6.283185307179586*hz/fs, a=std::sin(w)/(2*q), d=1+a;
            b0=float(a/d); b1=0; b2=-b0; a1=float(-2*std::cos(w)/d); a2=float((1-a)/d); reset();
        }
        void reset() noexcept {z1=z2=0;}
        float tick(float x) noexcept {
            const float y=b0*x+z1;
            z1=b1*x-a1*y+z2; z2=b2*x-a2*y;
            if(!std::isfinite(y)||!std::isfinite(z1)||!std::isfinite(z2)){reset();return 0;}
            // Prevent denormal tails even outside the mixer FTZ scope.
            if(std::abs(z1)<1e-25f)z1=0;
            if(std::abs(z2)<1e-25f)z2=0;
            return y;
        }
    };
    struct Lane {
        Biquad low, body, presence, air, bassParticle, detailParticle;
        void prepare(double fs) noexcept {
            low.band(fs,86,.72); body.band(fs,360,.70);
            presence.band(fs,1800,.85); air.band(fs,9500,.72);
            bassParticle.band(fs,210,.72); detailParticle.band(fs,4100,.82);
        }
        void reset() noexcept {low.reset();body.reset();presence.reset();air.reset();bassParticle.reset();detailParticle.reset();}
    };
    struct Taps{float lo,body,pres,air;};
    struct Gains {
        float amount=0,bass=0,body=0,detail=0,width=0,trim=1,smart=1;
    };
    std::array<Lane,2> lanes_{};
    Biquad sideBand_{};
    Parameters target_{};
    Gains g_{}, to_{};
    float smooth_=0, peakRelease_=0,powerA_=0,controlA_=0;
    float peak_=0,power_=0,lowPower_=0,highPower_=0,sidePower_=0;
    float drive_=1,invDrive_=1,lowPermission_=1,detailPermission_=1,widthPermission_=1;
    unsigned counter_=0,channels_=0;
    bool ready_=false;
    static float alpha(double fs,double seconds) noexcept {return float(-std::expm1(-1.0/(fs*seconds)));}
    static float finite(float x) noexcept {return std::isfinite(x)?x:0.f;}
    static float bounded(float x) noexcept {return std::clamp(x,-16.f,16.f);}
    static float unit(float x) noexcept {return std::clamp(x,0.f,1.f);}
    static float follow(float a,float b,float k) noexcept {const float v=a+k*(b-a);return std::abs(v)<1e-25f?0.f:v;}
    static Gains gains(Parameters p) noexcept {
        return {p.amount,p.bass,p.body,p.detail,p.width,std::pow(10.f,p.trimDb/20.f),p.smart?1.f:0.f};
    }
    void glide() noexcept {
        g_.amount=follow(g_.amount,to_.amount,smooth_);g_.bass=follow(g_.bass,to_.bass,smooth_);
        g_.body=follow(g_.body,to_.body,smooth_);g_.detail=follow(g_.detail,to_.detail,smooth_);
        g_.width=follow(g_.width,to_.width,smooth_);g_.trim=follow(g_.trim,to_.trim,smooth_);
        g_.smart=follow(g_.smart,to_.smart,smooth_);
        // Exact endpoint after a bounded audible transition.
        auto snap=[](float& a,float b){if(std::abs(a-b)<1e-6f)a=b;};
        snap(g_.amount,to_.amount);snap(g_.bass,to_.bass);snap(g_.body,to_.body);
        snap(g_.detail,to_.detail);snap(g_.width,to_.width);snap(g_.trim,to_.trim);snap(g_.smart,to_.smart);
    }
    static Taps tap(Lane& s,float x) noexcept {
        return {s.low.tick(x),s.body.tick(x),s.presence.tick(x),s.air.tick(x)};
    }
    void context(float l,float r,const Taps& a,const Taps& b) noexcept {
        const float p=std::max(std::abs(l),std::abs(r));
        peak_=std::max(p,peak_*peakRelease_);
        const float e=.5f*(l*l+r*r);
        power_=follow(power_,e,powerA_);
        lowPower_=follow(lowPower_,.5f*(a.lo*a.lo+b.lo*b.lo),powerA_);
        highPower_=follow(highPower_,.5f*(a.air*a.air+b.air*b.air),powerA_);
        const float s=.5f*(l-r);
        sidePower_=follow(sidePower_,s*s,powerA_);
        // Peak immediately restricts nonlinear source, never programme gain.
        const float pg=std::clamp(.55f/(peak_+1e-9f),.04f,1.f);
        if(pg<drive_){drive_=pg;invDrive_=1.f/drive_;}
        if(++counter_==32){
            counter_=0;
            const float rms=std::sqrt(std::max(power_,1e-12f));
            const float goal=std::clamp(std::min(pg,.20f/rms),.04f,1.f);
            drive_=goal<drive_?goal:follow(drive_,goal,controlA_);
            invDrive_=1.f/drive_;
            const float den=power_+1e-9f;
            lowPermission_=follow(lowPermission_,1.f-.48f*unit((lowPower_/den-.42f)*2.f),controlA_);
            detailPermission_=follow(detailPermission_,1.f-.62f*unit((highPower_/den-.20f)*2.5f),controlA_);
            widthPermission_=follow(widthPermission_,1.f-.80f*unit((sidePower_/den-.35f)*1.5f),controlA_);
        }
    }
    float residual(Lane& s,const Taps& t) noexcept {
        const float low=t.lo*drive_, pres=t.pres*drive_;
        // Local polynomial particles; bounded internal drive, not a programme clipper.
        const float u=std::clamp(low,-1.f,1.f),v=std::clamp(pres,-1.f,1.f);
        const float lowTexture=s.bassParticle.tick((.55f*u*u-.20f*u*u*u)*invDrive_);
        const float highTexture=s.detailParticle.tick((.50f*v*v-.18f*v*v*v)*invDrive_);
        const float lp=1.f-g_.smart*(1.f-lowPermission_), hp=1.f-g_.smart*(1.f-detailPermission_);
        return g_.bass*(.40f*t.lo+.55f*lowTexture*lp)
             + g_.body*(.34f*t.body+.10f*t.pres)
             + g_.detail*(.16f*t.pres+.36f*t.air+.80f*highTexture*hp);
    }
    float finish(float dry,float wet) const noexcept {
        if(g_.amount==0&&g_.trim==1)return dry;
        const float y=(dry+g_.amount*wet)*g_.trim;
        return std::isfinite(y)?y:dry;
    }
public:
    static constexpr int latencySamples() noexcept {return 0;}
    bool prepare(double fs,unsigned channels,Parameters p={}) noexcept {
        if(!std::isfinite(fs)||fs<44100||fs>192000||channels<1||channels>2||!p.valid())return false;
        for(auto& lane:lanes_)lane.prepare(fs);
        sideBand_.band(fs,1800,.45);
        smooth_=alpha(fs,.022);peakRelease_=1.f-alpha(fs,.28);
        powerA_=alpha(fs,.055);controlA_=alpha(fs/32.,.16);
        channels_=channels; target_=p;to_=gains(p);ready_=true;reset();return true;
    }
    // Owner-thread only. dB-to-linear belongs to bounded block control, never sample loop.
    bool setTargets(Parameters p) noexcept {
        if(!ready_||!p.valid())return false;
        target_=p;to_=gains(p);return true;
    }
    Parameters targets() const noexcept {return target_;}
    void reset() noexcept {
        for(auto& lane:lanes_)lane.reset();
        sideBand_.reset();g_=to_;
        peak_=power_=lowPower_=highPower_=sidePower_=0;
        drive_=invDrive_=lowPermission_=detailPermission_=widthPermission_=1;counter_=0;
    }
    bool process(float* left,float* right,std::size_t n) noexcept {
        if(!ready_||!left||(channels_==2&&(!right||left==right)))return false;
        for(std::size_t i=0;i<n;++i){
            const float l=finite(left[i]),r=channels_==2?finite(right[i]):l;
            if(!std::isfinite(left[i]))lanes_[0].reset();
            if(channels_==2&&!std::isfinite(right[i]))lanes_[1].reset();
            glide();
            const float dl=bounded(l),dr=bounded(r);
            const Taps a=tap(lanes_[0],dl),b=channels_==2?tap(lanes_[1],dr):a;
            context(dl,dr,a,b);
            const float wl=residual(lanes_[0],a);
            if(channels_==1){left[i]=finish(l,wl);continue;}
            const float wr=residual(lanes_[1],b);
            const float side=sideBand_.tick(.5f*(dl-dr))*g_.width*.42f*(1.f-g_.smart*(1.f-widthPermission_));
            left[i]=finish(l,wl+side);right[i]=finish(r,wr-side);
        }
        return true;
    }
};
}
