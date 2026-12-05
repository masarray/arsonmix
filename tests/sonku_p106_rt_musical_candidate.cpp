// SPDX-License-Identifier: AGPL-3.0-only
// Candidate evidence: identical input, actual full DSP, no mocked convolution.
#include "../engine/builtin_fx/sonku/SonKuP99DefaultOrbitStage.h"
#include "../engine/core/DynamicNativeSessionPublisher.h"
#include "../engine/builtin_fx/key_control/KeyControlCore.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
using namespace armix::sonku;
constexpr double pi=3.14159265358979323846;
using Clock=std::chrono::steady_clock;
static auto make(int rate,bool fast,bool balanced,Settings s){
    auto p=std::make_unique<SonKuSpatialCore>();
    p->optInP99ForSonKuInsert();
    p->optInSonKuP106(fast,balanced);
    assert(p->prepare(rate,SonKuReflectionProfile::SixSurfaceKemarResearch));
    assert(p->setSettings(s));
    return p;
}
static bool bits(float a,float b){
    return std::bit_cast<std::uint32_t>(a)==std::bit_cast<std::uint32_t>(b);
}
static void report(std::vector<double>& x,int rate,int block,const char* variant){
    std::sort(x.begin(),x.end());
    const auto q=[&](double f){return x[static_cast<size_t>(std::ceil(f*x.size()))-1];};
    const double budget=1.e6*block/rate;
    const auto late=std::count_if(x.begin(),x.end(),[&](double n){return n>budget;});
    std::printf("SONKU_P106_CPU rate=%d frames=%d variant=%s p50=%.2f p95=%.2f p99=%.2f max=%.2f budget=%.2f late=%zu blocks=%zu\n",
        rate,block,variant,q(.5),q(.95),q(.99),x.back(),budget,static_cast<size_t>(late),x.size());
}
static void parity(int rate,int block){
    auto s=p99::DefaultOrbitStage::settings();
    auto a=make(rate,false,false,s),b=make(rate,true,false,s);
    std::vector<double> ta,tb;
    double error=0.,energy=0.;float maxError=0.f;
    for(int n=0;n<768;++n){
        // Include activation epochs, spread zero/fusion, direction and scene edits.
        if(n==200||n==250||n==400||n==500||n==600){
            if(n==200)s.spacePreset=0;
            if(n==250)s.spacePreset=3;
            if(n==400)s.stereoSpreadDegrees=0.f;
            if(n==500)s.stereoSpreadDegrees=127.f;
            if(n==600){s.clockwise=false;s.sceneVoicing=2;}
            assert(a->setSettings(s));assert(b->setSettings(s));
        }
        std::array<float,256> l{},r{};
        for(int i=0;i<block;++i){
            const double t=double(n*block+i)/rate;
            l[i]=float(.09*std::sin(2*pi*330*t)+.04*std::sin(2*pi*2050*t));
            r[i]=n<100?l[i]:float(.06*std::sin(2*pi*480*t)-.05*std::sin(2*pi*3700*t));
            if(n>=680)r[i]=-l[i];
            if(n>=730)l[i]=r[i]=0.f;
        }
        auto ll=l,rr=r;
        auto run=[&](auto& p,auto& x,auto& y,auto& timings){
            auto t=Clock::now();p->process(x.data(),y.data(),block);
            auto us=std::chrono::duration<double,std::micro>(Clock::now()-t).count();
            if(n>=32&&n<200)timings.push_back(us);
        };
        // Alternate measurement order to reduce systematic cache/thermal bias.
        if(n%2){run(b,ll,rr,tb);run(a,l,r,ta);}
        else{run(a,l,r,ta);run(b,ll,rr,tb);}
        for(int i=0;i<block;++i){
            assert(std::isfinite(l[i])&&std::isfinite(r[i]));
            const float dl=l[i]-ll[i],dr=r[i]-rr[i];
            maxError=std::max({maxError,std::abs(dl),std::abs(dr)});
            error+=double(dl)*dl+double(dr)*dr;
            energy+=double(l[i])*l[i]+double(r[i])*r[i];
            assert(std::isfinite(ll[i])&&std::isfinite(rr[i]));
        }
    }
    assert(energy>0.);
    assert(maxError<2.e-4f && error/energy<1.e-10);
    std::printf("SONKU_P106_FIR_NUMERIC rate=%d frames=%d max_abs=%.9g relative_error_power=%.9g\n",rate,block,maxError,error/energy);
    report(ta,rate,block,"reference");report(tb,rate,block,"fir_only");
}
static double tone(int rate,int hz,int scene,bool balanced){
    p98::SceneVoicing v;
    v.enableBalancedPresence(balanced);assert(v.prepare(rate));
    double power=0.;
    for(int i=0;i<rate;++i){
        const float x=float(.1*std::sin(2*pi*hz*i/rate));
        auto src=v.source(x,x,scene,true);
        auto y=v.finish(src.left,src.right);
        assert(std::isfinite(y.left)&&bits(y.left,y.right));
        if(i>=rate/2)power+=double(y.left)*y.left;
    }
    return power;
}
static void voicing(int rate){
    for(int scene=1;scene<=3;++scene){
        double a=tone(rate,2050,scene,false),b=tone(rate,2050,scene,true);
        const double delta=10*std::log10(b/a);
        std::printf("SONKU_P106_PRESENCE rate=%d scene=%d delta_db=%.3f\n",rate,scene,delta);
        assert(delta<-.1&&delta>-6.);
        const double body=10*std::log10(tone(rate,330,scene,true)/tone(rate,330,scene,false));
        assert(std::abs(body)<1.);
    }
    // Neutral and other brand profiles must remain exactly unchanged.
    for(int scene:{0,4,5})for(int hz:{86,330,2050,6500})
        assert(tone(rate,hz,scene,true)==tone(rate,hz,scene,false));
}
static void partition(int rate){
    auto s=p99::DefaultOrbitStage::settings();
    auto a=make(rate,true,true,s),b=make(rate,true,true,s);
    std::array<float,256> l{},r{};
    for(int n=0;n<96;++n){
        for(int i=0;i<256;++i){
            l[i]=float(.08*std::sin((n*256+i)*.09));
            r[i]=float(.06*std::cos((n*256+i)*.12));
        }
        auto ll=l,rr=r;
        a->process(l.data(),r.data(),256);
        for(int i=0;i<256;i+=64)b->process(ll.data()+i,rr.data()+i,64);
        for(int i=0;i<256;++i){
            assert(std::isfinite(l[i])&&std::isfinite(r[i]));
            assert(std::abs(l[i])<=.98001f&&std::abs(r[i])<=.98001f);
            assert(bits(l[i],ll[i])&&bits(r[i],rr[i]));
        }
    }
}
// One complete 12-second orbit + one second of tail/room history on
// each sample rate. Compare the actual retargeting DSP across every azimuth.
static void fullOrbit(int rate){
    constexpr int block=64;
    auto s=p99::DefaultOrbitStage::settings();
    auto ref=make(rate,false,false,s),fast=make(rate,true,false,s);
    auto musical=make(rate,true,true,s);
    std::vector<double> a,b,c;
    const int blocks=(13*rate)/block;
    a.reserve(blocks);b.reserve(blocks);c.reserve(blocks);
    double error=0.,energy=0.,musicalEnergy=0.;float maximum=0.f;
    for(int n=0;n<blocks;++n){
        std::array<float,block> l{},r{};
        for(int i=0;i<block;++i){
            const double t=double(n*block+i)/rate;
            const float mid=float(.08*std::sin(2*pi*86*t)+.06*std::sin(2*pi*330*t)+.035*std::sin(2*pi*2050*t));
            const float side=float(.04*std::sin(2*pi*3700*t)+.02*std::sin(2*pi*6500*t));
            l[i]=mid+side;r[i]=mid-side;
        }
        auto ll=l,rr=r,ml=l,mr=r;
        auto run=[&](auto& dsp,auto& x,auto& y,auto& timing){
            const auto start=Clock::now();
            dsp->process(x.data(),y.data(),block);
            const double us=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
            if(n>=32)timing.push_back(us);
        };
        if(n%2){run(fast,ll,rr,b);run(ref,l,r,a);}
        else{run(ref,l,r,a);run(fast,ll,rr,b);}
        run(musical,ml,mr,c);
        for(int i=0;i<block;++i){
            const float dl=l[i]-ll[i],dr=r[i]-rr[i];
            maximum=std::max({maximum,std::abs(dl),std::abs(dr)});
            error+=double(dl)*dl+double(dr)*dr;
            energy+=double(l[i])*l[i]+double(r[i])*r[i];
            assert(std::isfinite(ml[i])&&std::isfinite(mr[i]));
            assert(std::abs(ml[i])<=.98001f&&std::abs(mr[i])<=.98001f);
            musicalEnergy+=double(ml[i])*ml[i]+double(mr[i])*mr[i];
        }
    }
    assert(energy>0.&&musicalEnergy>0.);
    assert(maximum<2.e-4f&&error/energy<1.e-10);
    const double expected=std::fmod(double(blocks*block)*360./(rate*12.),360.);
    assert(std::abs(fast->azimuthDegrees()-expected)<.01);
    assert(std::abs(musical->azimuthDegrees()-expected)<.01);
    std::printf("SONKU_P106_ORBIT rate=%d blocks=%d max_error=%.9g relative_error_power=%.9g musical_rms_ratio=%.6f\n",
        rate,blocks,maximum,error/energy,std::sqrt(musicalEnergy/energy));
    report(a,rate,block,"full_orbit_reference");
    report(b,rate,block,"full_orbit_fir_only");
    report(c,rate,block,"full_orbit_fir_and_voicing");
}
// Exercise the approved P106 core AND real KeyControl in the accepted mixer
// renderer. A separately prepared reference pair proves that neither music
// stream nor the independent mic is delayed, degraded or double-rendered.
// SonKu's spatial time cues remain in the reference; its host-declared PDC
// latency is zero. This is core integration, not native JUCE/ASIO hardware FAT.
static void verifyLiveMixerIsolation(int rate,int block){
    using namespace armix::mixer;
    using Key=armix::builtin_fx::key_control::Core;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,5> edits{};
    for(int i=0;i<5;++i){
        auto& e=edits[i];e.kind=ChannelEdit::Kind::add;e.position=i;
        e.role=i==3?ChannelRole::main:i==4?ChannelRole::monitor:ChannelRole::input;
        e.format=ProcessingFormat::stereo;e.text="Live PCM";
    }
    const auto made=roster.edit(0,edits);assert(made.ok());
    const auto& id=made.createdIds;
    std::array<ChannelEdit,6> links{};
    for(int i=0;i<3;++i)for(int j=0;j<2;++j){
        auto& e=links[i*2+j];e.kind=ChannelEdit::Kind::addSendReference;
        e.id=id[i];e.target=id[3+j];e.value=1.f;
    }
    assert(roster.edit(1,links).ok());
    struct Fx {
        ChannelId spatial{},keyId{};
        std::unique_ptr<SonKuSpatialCore> sonku;
        Key key;
    };
    const auto settings=p99::DefaultOrbitStage::settings();
    auto fx=std::make_shared<Fx>();
    fx->spatial=id[1];fx->keyId=id[2];fx->sonku=make(rate,true,true,settings);
    auto refSonku=make(rate,true,true,settings);
    auto refKey=std::make_unique<Key>();
    assert(fx->key.prepare(rate,block)&&refKey->prepare(rate,block));
    assert(fx->key.setKey(3)&&refKey->setKey(3));
    const int delay=fx->key.latency();
    assert(delay>0&&delay==refKey->latency());
    DynamicGraphRequest req;req.physicalInputs=6;req.maxFrames=block;
    req.sources={{id[0],0,1,true},{id[1],2,3,true},{id[2],4,5,true}};
    req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    DynamicNativeSessionPublisher pub{MainLatencyPolicy::liveFirst};
    DynamicNativeSessionPublisher::FxPlan plan;
    plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=106;plan.graphRevision=1;
    plan.latency=+[](void* context,ChannelId lane) noexcept {
        const auto& f=*static_cast<Fx*>(context);
        return lane==f.keyId?f.key.latency():0;
    };
    plan.render=+[](void* context,ChannelId lane,float* l,float* r,int n) noexcept {
        auto& f=*static_cast<Fx*>(context);
        if(lane==f.spatial)f.sonku->process(l,r,n);
        if(lane==f.keyId)assert(f.key.process(l,r,n));
    };
    assert(pub.commit(roster,req,0,106,106,true,plan).ok());
    const auto summary=pub.latencyPlanSummary(106,1);
    assert(summary.valid&&summary.mainEarliestSamples==0&&summary.monitorEarliestSamples==0);
    assert(summary.alignedSamples==delay&&summary.monitorOutputSamples==delay);
    std::array<float,256> mic{},micR{},a{},ar{},b{},br{},l{},r{},ml{},mr{};
    const float* pins[]{mic.data(),micR.data(),a.data(),ar.data(),b.data(),br.data()};
    std::vector<double> timings;timings.reserve(384);
    double spatialEnergy=0.,keyEnergy=0.;
    for(int n=0;n<384;++n){
        for(int i=0;i<block;++i){
            const int at=n*block+i;
            mic[i]=at%97==0?.125f:0.f;micR[i]=mic[i]*.5f;
            a[i]=float(.06*std::sin(at*.043));ar[i]=float(.05*std::cos(at*.061));
            b[i]=float(.07*std::sin(at*.031));br[i]=-b[i];
        }
        auto al=a,rr=ar,kl=b,kr=br;
        refSonku->process(al.data(),rr.data(),block);
        assert(refKey->process(kl.data(),kr.data(),block));
        const auto start=Clock::now();
        assert(pub.render(106,pins,6,l.data(),r.data(),block,false,
            [](ChannelId,float*,float*,int) noexcept{},ml.data(),mr.data()));
        timings.push_back(std::chrono::duration<double,std::micro>(Clock::now()-start).count());
        for(int i=0;i<block;++i){
            const float expectedL=mic[i]+al[i]+kl[i],expectedR=micR[i]+rr[i]+kr[i];
            assert(std::abs(l[i]-expectedL)<2.e-6f&&std::abs(r[i]-expectedR)<2.e-6f);
            assert(std::abs(ml[i]-expectedL)<2.e-6f&&std::abs(mr[i]-expectedR)<2.e-6f);
            spatialEnergy+=double(al[i])*al[i]+double(rr[i])*rr[i];
            keyEnergy+=double(kl[i])*kl[i]+double(kr[i])*kr[i];
        }
    }
    assert(spatialEnergy>0.01&&keyEnergy>0.01);
    std::printf("LIVE_MIX_SONKU_KEYCONTROL_PCM rate=%d block=%d mic=0 key=%d MAIN_AND_MONITOR_PASS\n",rate,block,delay);
    report(timings,rate,block,"live_mixer_keycontrol_sonku");
}
int main(){
    verifyLiveMixerIsolation(44100,128);
    verifyLiveMixerIsolation(48000,64);
    for(int rate:{44100,48000}){
        voicing(rate);for(int block:{64,128,256})parity(rate,block);
        partition(rate);fullOrbit(rate);
    }
    std::puts("SONKU_P106_CANDIDATE_PASS (DSP only; not ASIO hardware)");
}
