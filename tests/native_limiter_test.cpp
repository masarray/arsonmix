// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/builtin_fx/LimiterCore.h"
#include <array>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <random>
#include <vector>
using namespace armix::builtin_fx::limiter;
static bool track=false;
static std::size_t allocations=0;
void* operator new(std::size_t n) { if(track) ++allocations; if(auto p=std::malloc(n?n:1))return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
static void check(bool ok,const char* what){if(!ok){std::cerr<<"FAIL "<<what<<'\n';std::exit(1);}}
static Prepared prep(Settings s,double rate){auto p=Prepared::make(s,rate);check(bool(p),"prepare");return *p;}
int main(){
    constexpr unsigned n=4096;
    std::array<float,n> a{},b{},c{},d{};
    std::mt19937 rng(20261130); std::uniform_real_distribution<float> random(-4,4);
    check(!Prepared::make({NAN,-1,180,Style::natural,true},48000),"invalid settings");
    check(!Prepared::make({},0),"invalid rate");
    for(double rate:{44100.,48000.,88200.,96000.,176400.,192000.}){
        for(const auto& preset:presets){
            auto p=prep(preset.settings,rate); Core whole,split;
            check(whole.prepare(p)&&split.prepare(p),"prepare cores");
            for(unsigned i=0;i<n;++i){a[i]=random(rng);b[i]=random(rng);}
            a[0]=std::numeric_limits<float>::max(); b[0]=-a[0];
            a[1]=NAN;b[1]=0.4f; a[2]=0.3f;b[2]=INFINITY;
            c=a;d=b; track=true;auto m=whole.process(a.data(),b.data(),n);track=false;
            check(m.invalidSamples==2,"invalid sample accounting");
            for(unsigned i=0;i<n;){unsigned len=std::min(n-i,1u+static_cast<unsigned>(rng()%127u));split.process(c.data()+i,d.data()+i,len);i+=len;}
            for(unsigned i=0;i<n;++i){check(std::isfinite(a[i])&&std::isfinite(b[i]),"finite output");check(std::abs(a[i])<=p.ceiling()&&std::abs(b[i])<=p.ceiling(),"ceiling");check(std::bit_cast<unsigned>(a[i])==std::bit_cast<unsigned>(c[i])&&std::bit_cast<unsigned>(b[i])==std::bit_cast<unsigned>(d[i]),"partition");}
            check(b[1]!=0&&a[2]!=0,"invalid isolation");
            Settings s=preset.settings;s.ceilingDb=-24;s.gainDb=18;auto step=prep(s,rate);
            check(whole.apply(step),"apply step");a.fill(2);b.fill(-1);
            whole.process(a.data(),b.data(),n);for(unsigned i=0;i<n;++i){check(std::abs(a[i])<=step.ceiling(),"ceiling step");check(std::abs(a[i]+2*b[i])<1e-7,"stereo link");}
        }
        Core unity;auto p=prep({},rate);unity.prepare(p);
        for(unsigned i=0;i<n;++i){a[i]=random(rng)*0.05f;b[i]=random(rng)*0.05f;} a[0]=-0.f;a[1]=std::numeric_limits<float>::denorm_min();c=a;d=b;
        unity.process(a.data(),b.data(),n);for(unsigned i=0;i<n;++i)check(std::bit_cast<unsigned>(a[i])==std::bit_cast<unsigned>(c[i])&&std::bit_cast<unsigned>(b[i])==std::bit_cast<unsigned>(d[i]),"bitwise unity");
        a.fill(0);b.fill(0);a[17]=2;unity.process(a.data(),b.data(),n);for(unsigned i=0;i<n;++i)check((a[i]!=0)==(i==17),"zero latency impulse");
    }
    // A continuous ramp into the ceiling isolates knee onset from release.
    // At a rising peak the gain follows the causal curve immediately. Check
    // both join slopes, stereo link, and strict bound without new latency.
    for(auto style:{Style::natural,Style::punch,Style::smooth}){
        constexpr unsigned nKnee=701;
        std::array<float,nKnee> l{},r{};
        Settings s{0,0,180,style,false};const auto p=prep(s,48000);Core c;c.prepare(p);
        const int join=350;
        for(unsigned i=0;i<nKnee;++i){l[i]=.825f+.0005f*i;r[i]=-.5f*l[i];}
        c.process(l.data(),r.data(),nKnee);
        check(l.front()==.825f&&l.back()==1.f,"unity and hard ceiling outside knee");
        check(l[join]<1.f&&l[join]>.96f,"restrained knee depth at ceiling");
        for(unsigned i=1;i+1<nKnee;++i){
            const double slopeChange=std::abs(double(l[i+1])-2.*l[i]+l[i-1]);
            check(slopeChange<.000004,"no hard corner through limiting onset");
            check(l[i]>=l[i-1]&&l[i]<=1.f&&r[i]==-.5f*l[i],"monotonic bounded linked knee");
        }
    }
    // Optional telemetry is independent per channel and must not alter PCM.
    { Core off,on; auto p=prep({6,-1,180,Style::natural,true},48000);
      check(off.prepare(p)&&on.prepare(p),"stereo meter prepare");
      a.fill(.8f);b.fill(-.2f);c=a;d=b;
      auto m=on.process(a.data(),b.data(),n,true);off.process(c.data(),d.data(),n);
      check(a==c&&b==d,"meter enabled PCM identical");
      check(std::abs(m.inputL-.8)<1e-6&&std::abs(m.inputR-.2)<1e-6,"independent input peaks");
      check(std::abs(m.outputL-4*m.outputR)<1e-6&&m.outputL==m.outputPeak,"independent output peaks");
      check(m.minimumGain<1,"shared limiting gain");
    }
    // A fresh stream preset gives an audible lift at ordinary input levels,
    // but it is deliberately not an AGC or a fixed-LUFS promise.
    for(double rate:{44100.,48000.,96000.,192000.}){
        const auto p=prep(presets.front().settings,rate);
        Core stereo,noMeter;
        check(stereo.prepare(p)&&noMeter.prepare(p),"default stream prepare");
        double powerBefore=0,powerAfter=0;
        for(unsigned i=0;i<n;++i){
            a[i]=float(.25*std::sin(6.283185307179586*997*i/rate));b[i]=.35f*a[i];
            powerBefore+=double(a[i])*a[i];
        }
        c=a;d=b;
        const auto quiet=stereo.process(a.data(),b.data(),n,true);
        noMeter.processUnmetered(c.data(),d.data(),n);
        for(unsigned i=0;i<n;++i)powerAfter+=double(a[i])*a[i];
        const double lift=10.*std::log10(powerAfter/powerBefore);
        check(std::abs(lift-3.)<.001&&quiet.minimumGain==1.,"3 dB lift without limiting moderate input");
        check(a==c&&b==d,"meter branches agree on moderate input");
        Settings changed=presets.front().settings;changed.gainDb=7;
        const auto edit=prep(changed,rate);
        check(stereo.apply(edit)&&noMeter.apply(edit),"drive ramp active");
        for(unsigned i=0;i<n;++i){a[i]=random(rng);b[i]=random(rng);}
        a[3]=NAN;b[7]=INFINITY;c=a;d=b;
        auto hot=stereo.process(a.data(),b.data(),n,true);
        track=true;
        for(unsigned i=0;i<n;){
            const auto block=std::min(n-i,1u+unsigned(rng()%129u));
            noMeter.processUnmetered(c.data()+i,d.data()+i,block);i+=block;
        }
        track=false;
        check(hot.minimumGain<1.&&hot.outputPeak<=p.ceiling()&&hot.invalidSamples==2,"hot peaks bounded with telemetry");
        for(unsigned i=0;i<n;++i)
            check(std::bit_cast<unsigned>(a[i])==std::bit_cast<unsigned>(c[i])&&
                  std::bit_cast<unsigned>(b[i])==std::bit_cast<unsigned>(d[i]),"unmetered PCM bitwise with ramp and invalid input");
    }
    check(allocations==0,"callback allocations");
    // Fixed release: 63.2% of the linear gain deficit after one time constant.
    Core release;Settings s{0,0,100,Style::natural,false};auto p=prep(s,48000);release.prepare(p);
    float l=2,r=1;release.process(&l,&r,1);std::vector<float> x(4800,0.25f),y=x;release.process(x.data(),y.data(),4800);
    check(std::abs(x.back()/0.25-(1-0.5*std::exp(-1.0)))<1e-6,"release time constant");
    for(int i=0;i<1000;++i){Core local;local.prepare(p);local.reset();local.prepare(p);local.process(&l,&r,1);}
    std::cout<<"PASS six rates, six candidate presets, partition, strict ceiling, zero latency, unity, linked stereo, invalid isolation, fixed release, 1000 lifecycle cycles; allocations="<<allocations<<" core_bytes="<<sizeof(Core)<<'\n';
}
