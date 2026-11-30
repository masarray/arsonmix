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
    check(allocations==0,"callback allocations");
    // Fixed release: 63.2% of the linear gain deficit after one time constant.
    Core release;Settings s{0,0,100,Style::natural,false};auto p=prep(s,48000);release.prepare(p);
    float l=2,r=1;release.process(&l,&r,1);std::vector<float> x(4800,0.25f),y=x;release.process(x.data(),y.data(),4800);
    check(std::abs(x.back()/0.25-(1-0.5*std::exp(-1.0)))<1e-6,"release time constant");
    for(int i=0;i<1000;++i){Core local;local.prepare(p);local.reset();local.prepare(p);local.process(&l,&r,1);}
    std::cout<<"PASS six rates, six candidate presets, partition, strict ceiling, zero latency, unity, linked stereo, invalid isolation, fixed release, 1000 lifecycle cycles; allocations="<<allocations<<" core_bytes="<<sizeof(Core)<<'\n';
}
