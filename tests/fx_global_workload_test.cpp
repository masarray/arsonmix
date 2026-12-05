// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/FxWorkloadEvidence.h"
#include "../engine/core/PerformanceObservation.h"
#include <chrono>
#include "../engine/core/FxLifecyclePolicy.h"
#include <limits>
#include "../engine/core/FxBypassEnvelope.h"
#include "../engine/core/StereoLatencyDelay.h"
#include <array>
#include <bit>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
using armix::rt::FxWorkloadEvidence;
static void workload(){
    for(double rate:{44100.,48000.,96000.,192000.}){
        FxWorkloadEvidence e;e.prepare(rate);
        assert(e.snapshot().validRate&&e.snapshot().calls==0);
        for(int i=0;i<128;++i){
            const int n=1<<(4+i%5);
            const auto ns=static_cast<std::uint64_t>((1.e9/rate)*n*(i%4==0?1.5:.25));
            e.observe(ns,n);
        }
        const auto s=e.snapshot();
        assert(s.calls==128&&s.overBudget==32);
        assert(s.worstPermille>=1499&&s.worstPermille<=1500);
    }
    FxWorkloadEvidence e;e.prepare(0.);
    e.observe(999999,16);e.observeSilence(true);
    assert(!e.snapshot().validRate&&e.snapshot().calls==0&&e.snapshot().silenceObserved==0);
    FxWorkloadEvidence f;f.prepare(48000.);
    f.observe(1,0);assert(f.snapshot().calls==0);
    f.observe(1000000,16);assert(f.snapshot().overBudget==1&&f.snapshot().worstPermille>=3000);
}
static void windows(){
    using namespace armix::rt;
    FxWorkloadEvidence e;e.prepare(48000.);
    for(unsigned i=0;i<31;++i)e.observe(1000000,48);
    assert(!e.snapshot().lastWindow.valid);
    e.observe(1000000,48);
    auto a=e.snapshot().lastWindow;
    assert(a.valid&&a.meanPermille==1000&&a.peakPermille==1000&&a.overBudget==0);
    // Equal number of short and long observations: frame-weighted mean
    // (16*2 + 512*.25)/(16+512) ~= .303, not 1.125.
    for(unsigned i=0;i<32;++i){
        const int frames=i%2?512:16;
        e.observe(static_cast<std::uint64_t>(1.e9/48000.*frames*(i%2?.25:2.)),frames);
    }
    a=e.snapshot().lastWindow;
    assert(a.valid&&a.meanPermille>=303&&a.meanPermille<=304&&
        a.peakPermille==2000&&a.overBudget==16);
    for(unsigned i=0;i<32;++i)e.observe(1000,48);
    a=e.snapshot().lastWindow;
    assert(a.valid&&a.meanPermille==1&&a.peakPermille==1&&a.overBudget==0);
    assert(e.snapshot().worstPermille==2000); // old peak remains historical
    assert(fxReviewPriority(FxReview::reviewBudget,16,300,2000)>
           fxReviewPriority(FxReview::reviewBudget,0,1,9000));
    assert(fxReviewPriority(FxReview::latencyFault,0,0,0)>
           fxReviewPriority(FxReview::reviewLatentBypass,32,0xfffff,0xffffffff));
    e.prepare(96000.);assert(!e.snapshot().lastWindow.valid);
    for(unsigned i=0;i<32;++i)e.observe(std::numeric_limits<std::uint64_t>::max(),1);
    a=e.snapshot().lastWindow;
    assert(a.valid&&a.meanPermille==0xfffff&&a.peakPermille==0xfffff&&a.overBudget==32);
}
static void history(){
    std::uint32_t rng=1234567;
    auto next=[&](){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;};
    auto bits=[](float x){return std::bit_cast<std::uint32_t>(x);};
    std::array<float,257> l{},r{},oldL{},oldR{},newL{},newR{},directL{},directR{};
    unsigned blocks=0;
    for(int latency:{1,7,19,64,304,1152,4096})
    for(double rate:{44100.,48000.,96000.}){
        armix::dsp::StereoLatencyDelay oldDelay,newDelay,directDelay;
        assert(oldDelay.prepare(latency)&&newDelay.prepare(latency)&&directDelay.prepare(latency));
        armix::dsp::FxBypassEnvelope oldFade,newFade;
        oldFade.prepare(false,rate,latency);newFade.prepare(false,rate,latency);
        bool bypass=false;
        for(int b=0;b<2000;++b){
            const int n=1+static_cast<int>(next()%257);
            if(b%47==0||b%47==1||b%47==3)bypass=!bypass;
            oldFade.request(bypass);newFade.request(bypass);
            const bool fully=oldFade.fullyBypassed(),fading=oldFade.transitioning();
            const bool fault=b%113==0;
            assert(fully==newFade.fullyBypassed()&&fading==newFade.transitioning());
            for(int i=0;i<n;++i){
                l[i]=static_cast<float>(static_cast<int>(next()%2049)-1024)/1024.f;
                r[i]=i%11==0?-0.f:l[i]*-.75f;
                oldL[i]=l[i];oldR[i]=r[i];oldDelay.process(oldL[i],oldR[i]);
            }
            // Third implementation: actual in-place aligned dry shortcut
            // versus the original separate delayed scratch and copy.
            if(fault||fully){
                for(int i=0;i<n;++i){
                    directL[i]=l[i];directR[i]=r[i];
                    directDelay.process(directL[i],directR[i]);
                    assert(bits(directL[i])==bits(oldL[i])&&bits(directR[i])==bits(oldR[i]));
                }
            }else if(fading){
                for(int i=0;i<n;++i){
                    float dl=l[i],dr=r[i];directDelay.process(dl,dr);
                    assert(bits(dl)==bits(oldL[i])&&bits(dr)==bits(oldR[i]));
                }
            }else directDelay.advanceHistory(l.data(),r.data(),n);
            if(!fault&&!fading&&!fully)newDelay.advanceHistory(l.data(),r.data(),n);
            else for(int i=0;i<n;++i){
                newL[i]=l[i];newR[i]=r[i];newDelay.process(newL[i],newR[i]);
                assert(bits(oldL[i])==bits(newL[i])&&bits(oldR[i])==bits(newR[i]));
            }
            if(!fault&&fading)for(int i=0;i<n;++i){
                const auto a=oldFade.next(),c=newFade.next();
                assert(bits(a.wet)==bits(c.wet)&&bits(a.dry)==bits(c.dry));
                assert(bits(l[i]*a.wet+oldL[i]*a.dry)==bits(l[i]*c.wet+newL[i]*c.dry));
            }
            ++blocks;
        }
    }
    assert(blocks==42000);
}
static void lifecycle(){
    using namespace armix::rt;
    unsigned cases=0;
    for(auto cap:{FxIdleCapability::conservative,FxIdleCapability::exactNative,FxIdleCapability::qualifiedTail})
    for(unsigned mask=0;mask<32;++mask){
        const bool continuous=mask&1,requested=mask&2,fully=mask&4,fade=mask&8,fault=mask&16;
        const auto actual=chooseFxRenderAction(cap,continuous,requested,fully,fade,fault);
        if(fault||(fully&&!continuous))assert(actual==FxRenderAction::alignedDry);
        else if(continuous||requested||fully||fade||cap==FxIdleCapability::conservative)
            assert(actual==FxRenderAction::process);
        else assert(actual==(cap==FxIdleCapability::exactNative?
            FxRenderAction::probeExact:FxRenderAction::probeTail));
        ++cases;
    }
    assert(cases==96);
    // A parked hint alone never authorizes skipping active/transitioning
    // processors. A continuous bypass is the only admitted additional case.
    for(unsigned mask=0;mask<32;++mask){
        const bool continuous=mask&1,requested=mask&2,fully=mask&4,fade=mask&8,fault=mask&16;
        const auto actual=chooseFxRenderAction(FxIdleCapability::conservative,continuous,
            requested,fully,fade,fault,true);
        const bool dry=fault||(fully&&!continuous)||(continuous&&requested&&fully&&!fade);
        assert((actual==FxRenderAction::alignedDry)==dry);
    }
    float l[]{0.f,-0.f},r[]{-0.f,0.f};
    assert(exactSilentStereo(l,r,2));
    for(float nonzero:{std::bit_cast<float>(1u),1.e-20f,1.f,
                       std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){
        r[1]=nonzero;assert(!exactSilentStereo(l,r,2));
    }
    assert(!exactSilentStereo(nullptr,r,2));
    assert(reviewFx(false,0,0,0,0,0,0,false,false)==FxReview::noEvidence);
    assert(reviewFx(true,1,0,250,63,63,0,false,false)==FxReview::reviewBudget);
    assert(reviewFx(true,100,0,250,64,64,0,false,false)==FxReview::reviewSilentCost);
    assert(reviewFx(true,100,0,250,64,63,0,false,false)==FxReview::reviewBudget);
    assert(reviewFx(false,0,0,0,0,0,304,true,false)==FxReview::reviewLatentBypass);
    assert(reviewFx(true,100,10,2000,64,64,304,true,true)==FxReview::latencyFault);
    FxWorkloadEvidence e;e.prepare(48000.);
    for(int i=0;i<64;++i){e.observe(1000000,16);e.observeSilence(true);}
    auto s=e.snapshot();assert(s.calls==64&&s.overBudget==64&&s.silenceObserved==64&&s.silentInOut==64);
    for(int i=0;i<15;++i)e.observe(1000000,16);
    assert(e.snapshot().calls==64); // bounded publication even in overload
    e.prepare(96000.);s=e.snapshot();
    assert(s.validRate&&s.calls==0&&s.overBudget==0&&s.worstPermille==0&&s.silenceObserved==0);
}
static void performanceObservation(){
    using P=armix::rt::PerformanceObservation;
    P a,b;assert(!P::active()&&!a.snapshot(0).coherent);
    auto token=P::begin();assert(token&&!P::begin());
    for(int i=0;i<100;++i)a.observe(token,i<95?10000:i<99?30000:250000,100000);
    auto s=a.snapshot(token);assert(s.coherent&&s.calls==100&&s.totalNs==1320000&&s.budgetNs==10000000&&s.over==1);
    assert(s.p95Ns==10000&&s.p99Ns==32000&&s.peakNs==250000);
    assert(!b.snapshot(token).coherent);
    P::stop(token);a.observe(token,1,100);assert(a.snapshot(token).calls==100);
    const auto next=P::begin();assert(next!=token);a.observe(next,7000,10000);
    assert(!a.snapshot(token).coherent&&a.snapshot(next).calls==1);
    P::stop(next);
    const auto boundary=P::begin();
    {P::CallbackScope scope(true,64);assert(P::current()==boundary&&P::busy(boundary));
        P::stop(boundary);assert(!P::begin());a.observe(boundary,2000,10000,64);scope.complete();}
    assert(!P::busy(boundary)&&!P::incomplete(boundary)&&a.snapshot(boundary).frames==64);
    const auto partial=P::begin();{P::CallbackScope scope(true,32);}
    assert(P::incomplete(partial));P::stop(partial);
    constexpr int n=1000000;
    using Clock=std::chrono::steady_clock;
    auto start=Clock::now();
    for(int i=0;i<n;++i)a.observe(P::active(),10000,100000);
    const auto idle=std::chrono::duration<double,std::nano>(Clock::now()-start).count()/n;
    const auto active=P::begin();start=Clock::now();
    for(int i=0;i<n;++i)a.observe(P::active(),10000,100000);
    const auto enabled=std::chrono::duration<double,std::nano>(Clock::now()-start).count()/n;
    assert(a.snapshot(active).calls==n);P::stop(active);
    std::printf("PERFORMANCE_OBSERVATION_PASS idle_ns=%.2f enabled_ns=%.2f storage_bytes=%zu\n",idle,enabled,sizeof(P));
}
static void quarantineDeviceRestart(){
    using armix::rt::prepareUnlessQuarantined;
    std::array<std::atomic<bool>,4> faults{};
    faults[0].store(true);
    std::array<int,4> releases{},prepares{};
    for(int pass=0;pass<3;++pass){
        for(int i=0;i<4;++i){
            const bool ok=prepareUnlessQuarantined(faults[i],[&]{
                ++releases[i];
                if(i==1)throw 1;
                ++prepares[i];
                if(i==2)throw 2;
            });
            assert(ok==(i==3));
        }
    }
    assert(releases[0]==0&&prepares[0]==0);
    assert(releases[1]==1&&prepares[1]==0&&faults[1].load());
    assert(releases[2]==1&&prepares[2]==1&&faults[2].load());
    assert(releases[3]==3&&prepares[3]==3&&!faults[3].load());
}
int main(){performanceObservation();workload();windows();history();lifecycle();quarantineDeviceRestart();
    std::puts("PASS: 42000 latent blocks, 128 lifecycle combinations, silence/overload/reset, device reprepare quarantine, frame-weighted windows and advisory ranking");
}
