// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace arverb {
struct AlosisSculpt {
    static constexpr std::size_t bands = 5;
    static constexpr std::size_t count = 3 + bands * 3;
    enum Index : std::size_t { body, air, output, firstBand };
    std::array<float, count> values {{
        0.f, 0.f, 0.f, 70.f,0.f,.707f, 220.f,0.f,1.f, 1000.f,0.f,1.f,
        4300.f,0.f,1.f, 12000.f,0.f,.707f
    }};
    static constexpr std::size_t frequency(std::size_t band) { return firstBand + band * 3; }
    bool valid() const noexcept {
        for (std::size_t i=0;i<values.size();++i) {
            const float v=values[i];
            if (!std::isfinite(v)) return false;
            if (i<3 || (i-3)%3==1) { if (std::abs(v)>12.f) return false; }
            else if ((i-3)%3==0) { if(v<20.f || v>20000.f) return false; }
            else if (v<.25f || v>8.f) return false;
        }
        return true;
    }
};
struct AlosisCoefficients {
    // Transposed direct-form II, normalized to a0 = 1.
    std::array<float,5> v {{1.f,0.f,0.f,0.f,0.f}};
    bool identity() const noexcept { return v == AlosisCoefficients{}.v; }
};
inline AlosisCoefficients alosisFilter(float hz,float db,float q,double sampleRate,int shelf=0) noexcept {
    if (db==0.f) return {};
    const double a=std::pow(10.,db/40.);
    const double w=6.283185307179586*std::min<double>(hz,sampleRate*.45)/sampleRate;
    const double c=std::cos(w),s=std::sin(w),ap=a+1.,am=a-1.;
    const double alpha=s/(2.*q);
    const auto normal=[](double b0,double b1,double b2,double a0,double a1,double a2) {
        return AlosisCoefficients{{float(b0/a0),float(b1/a0),float(b2/a0),float(a1/a0),float(a2/a0)}};
    };
    if (shelf!=0) {
        const double k=std::sqrt(2.*a)*s;
        if (shelf<0) return normal(a*(ap-am*c+k),2*a*(am-ap*c),a*(ap-am*c-k),ap+am*c+k,-2*(am+ap*c),ap+am*c-k);
        return normal(a*(ap+am*c+k),-2*a*(am+ap*c),a*(ap+am*c-k),ap-am*c+k,2*(am-ap*c),ap-am*c-k);
    }
    return normal(1.+alpha*a,-2.*c,1.-alpha*a,1.+alpha/a,-2.*c,1.-alpha/a);
}
inline AlosisCoefficients alosisSection(const AlosisSculpt& p,std::size_t i,double rate) noexcept {
    if (i==0) return alosisFilter(240.f,p.values[0],.707f,rate,-1);
    if (i==1) return alosisFilter(7200.f,p.values[1],.707f,rate,1);
    const auto j=AlosisSculpt::frequency(i-2);
    return alosisFilter(p.values[j],p.values[j+1],p.values[j+2],rate);
}
class AlosisWetSculpt {
    struct Filter {
        AlosisCoefficients live{},target{};
        std::array<float,5> step{};
        std::array<float,2> z1{},z2{};
        unsigned left=0;
        bool active=false;
        void set(AlosisCoefficients c,unsigned n) noexcept {
            if(n && c.v==target.v)return;
            target=c;left=n;
            if(!n){live=c;active=!c.identity();z1={};z2={};return;}
            active=true;
            for(std::size_t i=0;i<step.size();++i)step[i]=(c.v[i]-live.v[i])/float(n);
        }
        void process(float& l,float& r) noexcept {
            if(!active)return;
            const auto ch=[this](float x,unsigned i) {
                const auto& c=live.v;
                const float y=c[0]*x+z1[i];
                z1[i]=c[1]*x-c[3]*y+z2[i];z2[i]=c[2]*x-c[4]*y;
                return y;
            };
            l=ch(l,0);r=ch(r,1);
            if(left && --left==0){
                live=target;active=!live.identity();
                if(!active){z1={};z2={};}
            }else if(left)for(std::size_t i=0;i<step.size();++i)live.v[i]+=step[i];
        }
    };
    std::array<Filter,2+AlosisSculpt::bands> filters_{};
    AlosisSculpt settings_{};
    float gain_=1.f,goal_=1.f,step_=0.f;
    unsigned left_=0;
    bool active_=false;
public:
    void set(const AlosisSculpt& p,double rate,bool immediate) noexcept {
        if(!immediate&&p.values==settings_.values)return;
        const auto n=immediate?0u:std::max(1u,unsigned(rate*.008));
        for(std::size_t i=0;i<filters_.size();++i) {
            const auto first=i<2?i:AlosisSculpt::frequency(i-2);
            const auto last=first+(i<2?1:3);
            if(immediate||!std::equal(p.values.begin()+first,p.values.begin()+last,
                                      settings_.values.begin()+first))
                filters_[i].set(alosisSection(p,i,rate),n);
        }
        const auto g=immediate||settings_.values[AlosisSculpt::output]!=p.values[AlosisSculpt::output]
            ?std::pow(10.f,p.values[AlosisSculpt::output]/20.f):goal_;
        settings_=p;
        if(!n){gain_=goal_=g;left_=0;}else if(g!=goal_){goal_=g;left_=n;step_=(g-gain_)/float(n);}
        active_=n!=0||g!=1.f||std::any_of(filters_.begin(),filters_.end(),[](const auto& f){return f.active;});
    }
    void process(float& l,float& r) noexcept {
        if(!active_)return;
        bool active=false;
        for(auto& f:filters_){f.process(l,r);active|=f.active;}
        if(left_ && --left_==0)gain_=goal_;else if(left_)gain_+=step_;
        l*=gain_;r*=gain_;
        active_=active||left_!=0||gain_!=1.f;
    }
};
}
