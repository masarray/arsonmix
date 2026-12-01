// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/DynamicNativeSessionPublisher.h"
#include "../engine/core/FxRackCatalogReplacement.h"
#include "../engine/core/MonitorTimingEdit.h"
#include "../engine/builtin_fx/key_control/KeyControlCore.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <array>
#include <cassert>
#include <cstdlib>
#include <new>
#include <bit>
#include <cstdint>
#include <cstdio>
// Keep the intentional test replacement malloc/free pair opaque to GCC's
// inlined mismatched-new-delete diagnostic. No warning flags are disabled.
#if defined(__GNUC__)
#define ARMIX_TEST_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define ARMIX_TEST_NOINLINE __declspec(noinline)
#else
#define ARMIX_TEST_NOINLINE
#endif
static std::size_t allocations=0;
ARMIX_TEST_NOINLINE void* operator new(std::size_t n){++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
ARMIX_TEST_NOINLINE void* operator new[](std::size_t n){return ::operator new(n);}
ARMIX_TEST_NOINLINE void operator delete(void* p) noexcept {std::free(p);}
ARMIX_TEST_NOINLINE void operator delete[](void* p) noexcept {std::free(p);}
ARMIX_TEST_NOINLINE void operator delete(void* p,std::size_t) noexcept {std::free(p);}
ARMIX_TEST_NOINLINE void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
#undef ARMIX_TEST_NOINLINE
using namespace armix::mixer;
struct Effects {
    ChannelId a{},receiver{},isolated{},monitor{};
    int monitorLatency=0;
    armix::dsp::StereoLatencyDelay delayA,delayReceiver,delayIsolated,delayMonitor;
    int latency(ChannelId id) const noexcept{return id==a?7:id==receiver?3:id==isolated?19:id==monitor?monitorLatency:0;}
    void render(ChannelId id,float* l,float* r,int n) noexcept {
        auto* delay=id==a?&delayA:id==receiver?&delayReceiver:id==isolated?&delayIsolated:id==monitor?&delayMonitor:nullptr;
        if(delay)for(int i=0;i<n;++i)delay->process(l[i],r[i]);
    }
};
static void verifyExactHistoryAndSend() {
    auto bits=[](float x){return std::bit_cast<std::uint32_t>(x);};
    std::uint32_t rng=0x9e3779b9u;
    auto next=[&](){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;};
    auto pcm=[&](){return static_cast<float>(static_cast<int>(next()%2049)-1024)/1024.f;};
    std::array<float,257> l{},r{},dl{},dr{},refL{},refR{};
    for(int length:{0,1,7,16,19,64,127,256,1024}){
        armix::dsp::StereoLatencyDelay fast,ref;
        assert(fast.prepare(length)&&ref.prepare(length));
        for(int block=0;block<1000;++block){
            const int n=1+static_cast<int>(next()%257);
            for(int i=0;i<n;++i){l[i]=pcm();r[i]=pcm();}
            const auto before=allocations;
            if(block%5!=0){
                fast.advanceHistory(l.data(),r.data(),n);
                for(int i=0;i<n;++i){float x=l[i],y=r[i];ref.process(x,y);}
            }else for(int i=0;i<n;++i){
                float x=l[i],y=r[i],a=x,b=y;
                fast.process(x,y);ref.process(a,b);
                assert(bits(x)==bits(a)&&bits(y)==bits(b));
            }
            assert(allocations==before);
        }
    }
    armix::dsp::RealtimeSlew64 fast,ref;
    for(int block=0;block<4000;++block){
        const int n=1+static_cast<int>(next()%257);
        if(block%3==0){const float v=static_cast<float>(next()%17)/8.f;
            fast.retarget(v);ref.retarget(v);}
        const float panL=static_cast<float>(next()%9)/8.f;
        const float panR=static_cast<float>(next()%9)/8.f;
        for(int i=0;i<n;++i){
            l[i]=i%13==0?-0.f:pcm();r[i]=i%17==0?1.e-20f:pcm();
            dl[i]=refL[i]=pcm();dr[i]=refR[i]=pcm();
        }
        const auto before=allocations;
        fast.accumulateStereo(l.data(),r.data(),dl.data(),dr.data(),n,panL,panR);
        for(int i=0;i<n;++i){
            const float gain=ref.next();
            const float x=l[i]*gain*panL,y=r[i]*gain*panR;
            refL[i]+=x;refR[i]+=y;
            assert(bits(dl[i])==bits(refL[i])&&bits(dr[i])==bits(refR[i]));
        }
        assert(allocations==before&&fast.remaining==ref.remaining&&fast.current==ref.current);
    }
    std::puts("PASS: 9000 variable history blocks and 4000 exact stereo SEND blocks");
}

 // FIELD regression: apply a post-fader key with 1408 samples of actual
 // source FX latency while output is armed. No PDC retiming, no callback
 // allocation, no previous-block detector, no fake key or audible send.
static void verifyLiveDuckerCausalTiming(){
    using armix::builtin_fx::AutoDuckerCore;
    constexpr int delay=1408;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,3> edits{};
    for(int i=0;i<3;++i){
        auto& e=edits[i];e.kind=ChannelEdit::Kind::add;e.position=i;
        e.role=i==2?ChannelRole::main:ChannelRole::input;
        e.format=ProcessingFormat::stereo;e.text=i==0?"MUSIC":i==1?"CH 9":"MAIN";
        e.connectMainOnCreate=i!=2;
    }
    const auto made=roster.edit(0,edits);assert(made.ok());
    const auto music=made.createdIds[0],voice=made.createdIds[1];
    struct Fx {
        ChannelId music{},voice{};
        armix::dsp::StereoLatencyDelay sourceDelay;
        AutoDuckerCore core;
        bool selected=false,expectKey=false;
        int time=0,firstKey=-1;
        void render(ChannelId id,float* l,float* r,int n) noexcept {
            if(id==voice){
                for(int i=0;i<n;++i)sourceDelay.process(l[i],r[i]);
            }else if(id==music){
                const auto key=AutoDuckerKeyScope::findPostFader(voice.value,n);
                assert(key.valid()==expectKey);
                for(int i=0;i<n;++i){
                    assert(std::abs(l[i]-.25f)<1.e-6f);
                    if(key.valid()){
                        const int sample=time+i-delay;
                        const float expected=sample<0?0.f:(sample%48<24?.5f:-.5f);
                        assert(std::abs(key.left[i]-expected)<1.e-6f);
                        if(firstKey<0&&key.left[i]!=0.f)firstKey=time+i;
                    }
                }
                core.process(l,r,n,key);
            }
        }
    };
    auto fx=std::make_shared<Fx>();fx->music=music;fx->voice=voice;
    assert(fx->sourceDelay.prepare(delay)&&fx->core.prepare(48000));
    DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=64;
    req.sources={{music,0,1,true},{voice,2,3,true}};
    DynamicNativeSessionPublisher pub;
    DynamicNativeSessionPublisher::FxPlan plan;
    plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=41;plan.graphRevision=1;
    plan.latency=+[](void* p,ChannelId id) noexcept{return id==static_cast<Fx*>(p)->voice?1408:0;};
    plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept{static_cast<Fx*>(p)->render(id,l,r,n);};
    plan.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& deps){
        auto& f=*static_cast<Fx*>(p);if(f.selected)deps.push_back({f.voice,f.music});
    };
    assert(pub.commit(roster,req,0,41,41,true,plan).ok());
    assert(pub.latencySamples(41,1)==delay);
    std::array<float,64> m{},v{},l{},r{};m.fill(.25f);
    const float* pins[]{m.data(),m.data(),v.data(),v.data()};
    const auto render=[&](int n){
        for(int i=0;i<n;++i)v[i]=(fx->time+i)%48<24?.5f:-.5f;
        const auto before=allocations;
        assert(pub.render(41,pins,4,l.data(),r.data(),n,false,
            [](ChannelId,float*,float*,int) noexcept{}));
        assert(allocations==before);
        // The original audible PDC is retained; first signal must not
        // emerge early because a control-only dependency was published.
        for(int i=0;i<n;++i)if(fx->time+i<delay)
            assert(l[i]==0.f&&r[i]==0.f);
        fx->time+=n;
    };
    for(int i=0;i<5;++i)render(64);
    fx->selected=true;plan.graphRevision=2;
    assert(pub.commit(roster,req,1,41,41,false,plan,false,true,nullptr,nullptr,true).ok());
    assert(pub.latencySamples(41,2)==delay);
    fx->expectKey=true;
    for(int i=0;i<150;++i)render(i%2?64:37);
    assert(fx->firstKey==delay&&fx->core.gain()<.4f);
    // A cycle is still rejected without changing the accepted revision.
    auto invalid=plan;invalid.graphRevision=3;
    invalid.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& deps){
        auto& f=*static_cast<Fx*>(p);deps.push_back({f.voice,f.music});deps.push_back({f.music,f.voice});
    };
    const auto rejected=pub.commit(roster,req,2,41,41,false,invalid,false,true,nullptr,nullptr,true);
    assert(!rejected.ok()&&rejected.graphError.fault==DynamicGraphFault::cycle);
    assert(pub.acceptedRevision()==2);
    render(64);
    // Clear sources live; retained DSP releases smoothly (not a reset).
    fx->selected=false;plan.graphRevision=3;
    assert(pub.commit(roster,req,2,41,41,false,plan,false,true,nullptr,nullptr,true).ok());
    fx->expectKey=false;
    const float before=fx->core.gain();render(37);
    assert(fx->core.gain()>before&&fx->core.gain()<1.f);
    assert(pub.latencySamples(41,3)==delay);
    std::puts("PASS: live causal post-fader Ducker, 1408-sample source latency, stable PDC and cycle rollback");
}

// Actual KeyControl core, not a synthetic latency-only substitute.
// A dedicated mic-only independent MONITOR must stay at zero added PDC;
// the same mic in MAIN aligns to the music insert's declared latency.
static void verifyKeyControlMonitorPdc(){
    using Core=armix::builtin_fx::key_control::Core;
    constexpr int rate=48000, block=128;
    constexpr double musicFrequency=.031;
    const double shiftedFrequency=musicFrequency*std::exp2(3./12.);
    for(bool independent:{false,true}){
        DynamicChannelRoster roster;
        std::array<ChannelEdit,4> edits{};
        for(int i=0;i<4;++i){
            auto& e=edits[i];e.kind=ChannelEdit::Kind::add;e.position=i;
            e.role=i==2?ChannelRole::main:i==3?ChannelRole::monitor:ChannelRole::input;
            e.format=ProcessingFormat::stereo;e.text=i==0?"MUSIC":i==1?"MIC":i==2?"MAIN":"MON";
        }
        const auto made=roster.edit(0,edits);assert(made.ok());
        const auto music=made.createdIds[0],mic=made.createdIds[1],
            main=made.createdIds[2],mon=made.createdIds[3];
        auto send=[](ChannelId from,ChannelId to){
            ChannelEdit e;e.kind=ChannelEdit::Kind::addSendReference;
            e.id=from;e.target=to;e.value=1.f;return e;
        };
        const std::array links{send(music,main),send(mic,main),send(mic,mon)};
        assert(roster.edit(1,links).ok());
        struct FX {ChannelId music{};Core core;};
        auto fx=std::make_shared<FX>();fx->music=music;assert(fx->core.prepare(rate,block));
        const int delay=fx->core.latency();
        assert(delay>0);
        DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=block;
        req.sources={{music,0,1,true},{mic,2,3,true}};
        req.monitorLatencyPolicy=independent?MonitorLatencyPolicy::independent:MonitorLatencyPolicy::aligned;
        DynamicNativeSessionPublisher pub;
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=71;plan.graphRevision=1;
        plan.latency=+[](void* p,ChannelId id) noexcept {
            auto& f=*static_cast<FX*>(p);return id==f.music?f.core.latency():0;
        };
        plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {
            auto& f=*static_cast<FX*>(p);if(id==f.music)assert(f.core.process(l,r,n));
        };
        assert(pub.commit(roster,req,0,71,71,true,plan).ok());
        const auto summary=pub.latencyPlanSummary(71,1);
        assert(summary.valid&&summary.mainBeforeAlignment==delay);
        assert(summary.monitorOutputSamples==(independent?0:delay));
        std::array<float,block> a{},ar{},b{},br{},l{},r{},ml{},mr{};
        const float* pins[]{a.data(),ar.data(),b.data(),br.data()};
        int time=0;
        for(int stage=0;stage<3;++stage){
            double wetReal=0,wetImag=0,dryReal=0,dryImag=0;
            if(stage==1)assert(fx->core.setKey(3));
            if(stage==2)assert(fx->core.setKey(0));
            for(int j=0;j<rate;j+=block){
                const int n=std::min(block,rate-j);
                for(int i=0;i<n;++i){
                    const int at=time+i;
                    a[i]=stage==0?(at==0?.25f:0.f):float(.1*std::sin(musicFrequency*at));
                    ar[i]=-a[i];
                    b[i]=at==0?.125f:stage==0?0.f:float(.08*std::sin(.017*at));
                    br[i]=b[i]*.5f;
                }
                const auto before=allocations;
                assert(pub.render(71,pins,4,l.data(),r.data(),n,false,
                    [](ChannelId,float*,float*,int) noexcept{},ml.data(),mr.data()));
                assert(allocations==before);
                for(int i=0;i<n;++i){
                    const int at=time+i;
                    if(stage==0){
                        assert(std::abs(l[i]-(at==delay?.375f:0.f))<1.e-6f);
                        assert(std::abs(r[i]-(at==delay?-.1875f:0.f))<1.e-6f);
                    }
                    const int micAt=at-(independent?0:delay);
                    const float expected=micAt==0?.125f:micAt<rate?0.f:float(.08*std::sin(.017*micAt));
                    assert(std::abs(ml[i]-expected)<1.e-6f);
                    assert(std::abs(mr[i]-expected*.5f)<1.e-6f);
                    assert(std::isfinite(l[i])&&std::isfinite(r[i]));
                    if(stage==1&&j+i>=rate/2){
                        // Remove the known aligned mic contribution and test the music
                        // heard at MAIN, after both pitch settling and the graph's PDC.
                        const double phase=2.*std::acos(-1.)*(j+i-rate/2)/(rate/2-1);
                        const double pcm=(l[i]-r[i]-.04*std::sin(.017*(at-delay)))*(.5-.5*std::cos(phase));
                        wetReal+=pcm*std::cos(shiftedFrequency*at);
                        wetImag+=pcm*std::sin(shiftedFrequency*at);
                        dryReal+=pcm*std::cos(musicFrequency*at);
                        dryImag+=pcm*std::sin(musicFrequency*at);
                    }
                }
                time+=n;
            }
            assert(pub.latencySamples(71,1)==delay&&!fx->core.faulted());
            if(stage==1){
                const double wet=wetReal*wetReal+wetImag*wetImag;
                const double dry=dryReal*dryReal+dryImag*dryImag;
                assert(wet>10000&&dry<wet*.0001);
                std::printf("KEYCONTROL_MAIN shifted vs original %.1f dB separation\n",10*std::log10(wet/std::max(dry,1e-24)));
            }
        }
        std::printf("KEYCONTROL_REAL_PCM_PDC_PASS policy=%s music=%d monitor=%d\n",independent?"independent":"aligned",delay,summary.monitorOutputSamples);
    }
}


int main(){
    verifyKeyControlMonitorPdc();
    verifyExactHistoryAndSend();
    verifyLiveDuckerCausalTiming();
    {
        using Edit=MonitorTimingEdit;
        const std::array pins{0,1,4,5,8,9};
        const auto allowed=[&](bool disarmed,bool observed,Edit::Pair main,Edit::Pair monitor,
                               Edit::Pair expectedMain,Edit::Pair expectedMonitor){
            return Edit::allowed(disarmed,observed,true,MonitorLatencyPolicy::aligned,
                MonitorLatencyPolicy::independent,pins,main,monitor,expectedMain,expectedMonitor);
        };
        assert(allowed(true,true,{0,1},{2,3},{0,1},{4,5}));
        assert(!allowed(false,true,{0,1},{2,3},{0,1},{4,5}));
        assert(!allowed(true,false,{0,1},{2,3},{0,1},{4,5}));
        assert(!allowed(true,true,{0,1},{1,3},{0,1},{1,5}));
        assert(!allowed(true,true,{0,1},{2,3},{0,1},{5,4}));
        assert(!allowed(true,true,{0,1},{2,3},{0,1},{8,9}));
        assert(!Edit::allowed(true,true,false,MonitorLatencyPolicy::aligned,MonitorLatencyPolicy::independent,
            pins,{0,1},{2,3},{0,1},{4,5}));
    }
    armix::dsp::StereoLatencyDelay probe;
    assert(probe.prepare(0)&&!probe.active());
    assert(probe.prepare(7)&&probe.active());
    assert(probe.prepare(0)&&!probe.active());
    for(bool pre:{false,true}) for(bool potentialOnly:{false,true})
    for(bool independent:{false,true}) for(int ownMonitorLatency:{0,5}) {
        DynamicChannelRoster roster;
        std::vector<ChannelEdit> edits;
        for(int i=0;i<(potentialOnly?6:5);++i){ChannelEdit e;e.kind=ChannelEdit::Kind::add;
            e.position=i;e.role=i==3?ChannelRole::main:i==4?ChannelRole::monitor:ChannelRole::input;
            e.format=ProcessingFormat::stereo;e.text="node";edits.push_back(e);}
        const auto added=roster.edit(0,edits);assert(added.ok());
        const auto ids=added.createdIds;const auto a=ids[0],b=ids[1],r=ids[2],main=ids[3],monitor=ids[4];
        std::vector<ChannelEdit> sends;
        const auto send=[&](ChannelId from,ChannelId to,bool before=false){ChannelEdit e;
            e.kind=ChannelEdit::Kind::addSendReference;e.id=from;e.target=to;e.value=1;e.preFader=before;sends.push_back(e);};
        send(a,main);send(a,r,pre);send(b,r);send(r,main);send(b,monitor);
        assert(roster.edit(1,sends).ok());
        // Physical receiver input is mixed alongside internally delayed PCM.
        DynamicGraphRequest request;request.physicalInputs=6;request.maxFrames=16;
        request.sources={{a,0,1,true},{b,2,3,true},{r,4,5,true}};
        request.monitorLatencyPolicy=independent?MonitorLatencyPolicy::independent:MonitorLatencyPolicy::aligned;
        auto fx=std::make_shared<Effects>();fx->a=a;fx->receiver=r;
        fx->monitor=monitor;fx->monitorLatency=ownMonitorLatency;
        assert(fx->delayMonitor.prepare(ownMonitorLatency));
        if(potentialOnly) {
            // No WIRE to MAIN/MONITOR and no armed direct output. A source
            // only lane nevertheless participates in today's global PDC.
            fx->isolated=ids[5];
            request.physicalInputs=8;
            request.sources.push_back({ids[5],6,7,true});
            assert(fx->delayIsolated.prepare(19));
        }
        assert(fx->delayA.prepare(7)&&fx->delayReceiver.prepare(3));
        DynamicNativeSessionPublisher publisher;
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=9;plan.graphRevision=1;
        plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {static_cast<Effects*>(p)->render(id,l,r,n);};
        plan.latency=+[](void* p,ChannelId id) noexcept{return static_cast<Effects*>(p)->latency(id);};
        assert(publisher.commit(roster,request,0,9,9,true,plan).ok());
        const int expected=potentialOnly?19:10;
        const int expectedMonitor=independent?ownMonitorLatency:expected;
        assert(publisher.latencySamples(9,1)==expected);
        const auto summary=publisher.latencyPlanSummary(9,1);
        assert(summary.valid&&summary.hasMonitor&&summary.alignedSamples==expected);
        assert(summary.mainBeforeAlignment==10&&summary.monitorBeforeAlignment==ownMonitorLatency);
        assert(summary.monitorPolicy==request.monitorLatencyPolicy);
        assert(summary.monitorOutputSamples==expectedMonitor);
        assert(summary.monitorAlignmentPad()==expectedMonitor-ownMonitorLatency);
        assert(summary.monitorIndependentSaving()==expected-ownMonitorLatency);
        assert(summary.potentialDirectMaxSamples==expected);
        assert(summary.potentialDirectMaxChannel==(potentialOnly?ids[5]:r));
        assert(summary.potentialDirectMaxTies==1);
        assert(summary.directTapRaisesTarget()==potentialOnly);
        assert(!publisher.latencyPlanSummary(8,1).valid);
        assert(!publisher.latencyPlanSummary(9,2).valid);
        std::array<float,16> inA{},inB{},inR{},silent{},l{},right{},ml{},mr{};
        int time=0;
        for(int n:{3,1,7,5,16}){
            inA.fill(0);inB.fill(0);inR.fill(0);
            if(time==0){inA[0]=1;inB[0]=2;inR[0]=4;}
            const float* physical[]{inA.data(),inA.data(),inB.data(),inB.data(),inR.data(),inR.data(),silent.data(),silent.data()};
            const auto before=allocations;
            std::uint64_t rendered=0;std::size_t meterCount=0;
            std::array<float,128> meterL,meterR;meterL.fill(-99.f);meterR.fill(-99.f);
            assert(publisher.render(9,physical,request.physicalInputs,l.data(),right.data(),n,false,
                [](ChannelId,float*,float*,int) noexcept {},ml.data(),mr.data(),meterL,meterR,{},nullptr,0,{},0,&rendered,&meterCount));
            assert(rendered==1&&meterCount==ids.size()&&allocations==before);
            for(std::size_t i=meterCount;i<meterL.size();++i)assert(meterL[i]==-99.f&&meterR[i]==-99.f);
            for(int i=0;i<n;++i){
                assert(std::abs(l[i]-(time+i==expected?8.f:0.f))<1.e-5f);
                assert(std::abs(right[i]-l[i])<1.e-5f);
                assert(std::abs(ml[i]-(time+i==expectedMonitor?2.f:0.f))<1.e-5f);
                assert(std::abs(mr[i]-ml[i])<1.e-5f);
            }
            time+=n;
        }
        // Exercise the actual disconnected PDC tap, not just the primitive.
        // Feed an identifiable timeline while disconnected, then reconnect
        // with the existing 64-sample fade. No stale tail or missing frame.
        std::array<float,16> extL{},extR{};
        float* hardware[]{l.data(),right.data(),ml.data(),mr.data(),extL.data(),extR.data()};
        const auto signal=[](int frame){return static_cast<float>(frame+1)/512.f;};
        for(int block=0;block<12;++block){
            if(block==6)assert(publisher.setExternalOutput(9,1,b,4,5,6));
            inA.fill(0);inR.fill(0);
            for(int i=0;i<16;++i)inB[i]=signal(block*16+i);
            const float* physical[]{inA.data(),inA.data(),inB.data(),inB.data(),inR.data(),inR.data(),silent.data(),silent.data()};
            const auto before=allocations;
            assert(publisher.render(9,physical,request.physicalInputs,l.data(),right.data(),16,false,
                [](ChannelId,float*,float*,int) noexcept {},ml.data(),mr.data(),{},{},{},hardware,6));
            assert(allocations==before);
            for(int i=0;i<16;++i){
                const int elapsed=(block-6)*16+i;
                const float expectedTap=elapsed<0?0.f:signal(block*16+i-expected)*
                    std::min(1.f,static_cast<float>(elapsed+1)/64.f);
                assert(std::abs(extL[i]-expectedTap)<1.e-6f&&std::abs(extR[i]-expectedTap)<1.e-6f);
            }
        }
        assert(publisher.appliedExternalOutput(9,1,b)==std::make_pair(4,5));
        // Failed candidate budget/admission never replaces the live graph.
        request.maxScratchBytes=16*2*sizeof(float)*5;
        plan.graphRevision=2;
        assert(!publisher.commit(roster,request,1,9,9,true,plan).ok());
        assert(publisher.acceptedRevision()==1);
        assert(publisher.latencyPlanSummary(9,1).alignedSamples==expected);
        // Policy switching cannot use armed WIRE or FX-only commit
        // exceptions, even if the caller attests unchanged physical pins.
        request.maxScratchBytes=64U*1024U*1024U;
        request.monitorLatencyPolicy=independent?MonitorLatencyPolicy::aligned:MonitorLatencyPolicy::independent;
        for(bool fxOnly:{false,true}){
            const auto refused=publisher.commit(roster,request,1,9,9,false,plan,!fxOnly,fxOnly);
            assert(refused.fault==DynamicNativeSessionPublisher::Fault::outputArmed);
            assert(publisher.acceptedRevision()==1);
            assert(publisher.latencyPlanSummary(9,1).monitorOutputSamples==expectedMonitor);
        }
        // Invalid enum is rejected and leaves the accepted graph untouched.
        auto invalid=request;invalid.monitorLatencyPolicy=static_cast<MonitorLatencyPolicy>(255);
        assert(!publisher.commit(roster,invalid,1,9,9,true,plan).ok());
        assert(publisher.acceptedRevision()==1);
        assert(publisher.commit(roster,request,1,9,9,true,plan).ok());
        const auto switched=publisher.latencyPlanSummary(9,2);
        assert(switched.valid&&switched.alignedSamples==expected);
        assert(switched.monitorOutputSamples==(independent?expected:ownMonitorLatency));
        assert(!publisher.latencyPlanSummary(9,1).valid);
        // Same-policy independent rebuilds also cannot silently retime.
        if(!independent){
            plan.graphRevision=3;
            const auto refused=publisher.commit(roster,request,2,9,9,false,plan,true);
            assert(refused.fault==DynamicNativeSessionPublisher::Fault::outputArmed);
        }
    }
    // Explicit deactivation: one prepared rack removal, disarm fence,
    // actual impulse at zero samples after removing the only latent FX.
    {
        DynamicChannelRoster roster;
        ChannelEdit input;input.kind=ChannelEdit::Kind::add;input.role=ChannelRole::input;
        input.text="Vocal";input.position=0;input.format=ProcessingFormat::stereo;input.connectMainOnCreate=true;
        ChannelEdit main=input;main.role=ChannelRole::main;main.text="MAIN";main.position=1;main.connectMainOnCreate=false;
        const std::array edits{input,main};
        const auto created=roster.edit(0,edits);assert(created.ok());
        const auto vocal=created.createdIds[0];
        ChannelEdit insert;insert.kind=ChannelEdit::Kind::addInsertReference;insert.id=vocal;insert.text="latent";
        assert(roster.edit(1,std::span<const ChannelEdit>(&insert,1)).ok());
        DynamicGraphRequest req;req.physicalInputs=2;req.maxFrames=16;req.sources={{vocal,0,1,true}};
        auto effects=std::make_shared<Effects>();effects->a=vocal;assert(effects->delayA.prepare(7));
        DynamicNativeSessionPublisher pub;DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=effects;plan.context=effects.get();plan.deviceEpoch=17;plan.graphRevision=1;
        plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {static_cast<Effects*>(p)->render(id,l,r,n);};
        plan.latency=+[](void* p,ChannelId id) noexcept{return static_cast<Effects*>(p)->latency(id);};
        assert(pub.commit(roster,req,0,17,17,true,plan).ok());
        assert(pub.latencySamples(17,1)==7);
        DynamicChannelRoster cleared;
        assert(prepareRackCatalogReplacement(roster,roster.revision(),vocal,{},cleared));
        assert(pub.commit(cleared,req,1,17,17,false).fault==DynamicNativeSessionPublisher::Fault::outputArmed);
        assert(pub.latencySamples(17,1)==7);
        assert(pub.commit(cleared,req,1,17,17,true).ok());
        assert(pub.latencySamples(17,2)==0);
        std::array<float,16> impulse{},left{},right{};impulse[0]=.5f;
        const float* pins[]{impulse.data(),impulse.data()};
        const auto before=allocations;
        assert(pub.render(17,pins,2,left.data(),right.data(),16,false,[](ChannelId,float*,float*,int) noexcept{}));
        assert(allocations==before&&left[0]==.5f&&right[0]==.5f);
        for(int i=1;i<16;++i)assert(left[i]==0.f&&right[i]==0.f);
        std::puts("PASS: disarmed FX deactivation removes 7-sample graph PDC, exact dry impulse");
    }
    // Without an actual independent MONITOR sink the policy is invalid.
    DynamicChannelRoster mainOnly;
    ChannelEdit add;add.kind=ChannelEdit::Kind::add;add.role=ChannelRole::main;
    add.text="MAIN";add.position=0;add.format=ProcessingFormat::stereo;
    assert(mainOnly.edit(0,std::span<const ChannelEdit>(&add,1)).ok());
    DynamicGraphRequest request;request.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    DynamicNativeSessionPublisher publisher;
    const auto refused=publisher.commit(mainOnly,request,0,9,9,true);
    assert(refused.fault==DynamicNativeSessionPublisher::Fault::invalidGraph);
    assert(refused.graphError.fault==DynamicGraphFault::invalidMonitorLatencyPolicy);
    assert(publisher.acceptedRevision()==0);
    std::puts("PASS: 16 monitor policy/latency/topology fixtures and disarmed transition fences");
}
