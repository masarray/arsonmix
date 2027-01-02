// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/DynamicNativeSessionPublisher.h"
#include "../engine/core/SmartMediaChannelPolicy.h"
#include "../engine/core/FxRackCatalogReplacement.h"
#include "../engine/core/MonitorTimingEdit.h"
#include "../engine/builtin_fx/key_control/KeyControlCore.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <array>
#include <cassert>
#include <chrono>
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
static thread_local std::size_t allocations=0;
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

// Real nonzero PDC history must survive a live added SEND; the first
// callback after adoption may neither allocate nor clear unaffected delay rings.
static void verifyWireAdditionWithPdc(){
    constexpr std::uint64_t ep=43;
    DynamicChannelRoster roster;
    auto add=[](int pos,ChannelRole role,const char* name){
        ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=pos;e.role=role;
        e.format=ProcessingFormat::stereo;e.text=name;return e;
    };
    const std::array creates{add(0,ChannelRole::input,"DRY"),
        add(1,ChannelRole::input,"LATENT"),add(2,ChannelRole::main,"MAIN"),
        add(3,ChannelRole::monitor,"MON")};
    const auto made=roster.edit(0,creates);assert(made.ok());
    const auto dry=made.createdIds[0],latent=made.createdIds[1],
        main=made.createdIds[2],mon=made.createdIds[3];
    auto route=[](ChannelId from,ChannelId to,bool primary,float gain){
        ChannelEdit e;e.kind=primary?ChannelEdit::Kind::setPrimaryOutput:ChannelEdit::Kind::addSendReference;
        e.id=from;e.target=to;e.value=gain;e.preFader=!primary;return e;
    };
    const std::array links{route(dry,main,true,1.f),route(latent,main,true,1.f),route(latent,mon,false,.25f)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=64;
    req.sources={{dry,0,1,true},{latent,2,3,true}};
    req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    auto effects=std::make_shared<Effects>();effects->a=latent;assert(effects->delayA.prepare(7));
    DynamicNativeSessionPublisher::FxPlan plan;
    plan.owner=effects;plan.context=effects.get();plan.deviceEpoch=ep;plan.graphRevision=1;
    plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {static_cast<Effects*>(p)->render(id,l,r,n);};
    plan.latency=+[](void* p,ChannelId id) noexcept{return static_cast<Effects*>(p)->latency(id);};
    DynamicNativeSessionPublisher pub;
    assert(pub.commit(roster,req,0,ep,ep,true,plan).ok());
    assert(pub.latencySamples(ep,1)==7);
    assert(pub.setExternalOutput(ep,1,dry,2,3,4));
    std::array<std::array<float,64>,4> in{};
    std::array<std::array<float,64>,6> out{};
    const float* pins[]{in[0].data(),in[1].data(),in[2].data(),in[3].data()};
    float* hw[]{out[0].data(),out[1].data(),out[4].data(),out[5].data()};
    DynamicProgrammeTap tap;tap.requested=dry;
    int time=0;
    const auto sample=[](int n){return .1f+static_cast<float>((n%31+31)%31)*.002f;};
    const auto render=[&](int frames,DynamicNativeSessionPublisher::CallbackRender* callback=nullptr,
                          std::uint64_t expectedRevision=0){
        for(int f=0;f<frames;++f){
            in[0][f]=sample(time+f);in[1][f]=in[0][f]*.5f;
            in[2][f]=.08f;in[3][f]=.04f;
        }
        const auto before=allocations;
        std::uint64_t revision=0;
        assert(pub.render(ep,pins,4,out[0].data(),out[1].data(),frames,false,
            [](ChannelId,float*,float*,int) noexcept{},out[2].data(),out[3].data(),
            {},{},{},hw,4,{},0,&revision,nullptr,false,nullptr,0,&tap,callback));
        assert(allocations==before);
        if(expectedRevision)assert(revision==expectedRevision);
        time+=frames;
    };
    render(64);render(64);
    auto next=roster;
    WireChange connect;connect.from=dry;connect.to=mon;connect.gain=.5f;connect.preFader=true;
    const std::array changes{connect};
    assert(next.wireTransaction(roster.revision(),changes).ok());
    const auto close=[](float a,float b){return std::abs(a-b)<3e-5f;};
    // Deterministically interleave CONTROL publication between AUDIO slices.
    // The old lease must survive even an explicit retirement poll; all sinks
    // retain old revision PCM until the next outer callback adopts revision 2.
    {
        const auto before=allocations;
        DynamicNativeSessionPublisher::CallbackRender callback(pub);
        assert(allocations==before);
        render(5,&callback,1);
        plan.graphRevision=2;
        assert(pub.commit(next,req,1,ep,ep,false,plan,true,false,nullptr,nullptr,
            false,{},0,{},false,true).ok());
        pub.pollRetirement();assert(pub.pendingRetirements()>0);
        render(17,&callback,1);
        for(int f=0;f<17;++f){
            const auto at=time-17+f;const float delayed=sample(at-7);
            assert(close(out[0][f],delayed+.08f)&&close(out[1][f],delayed*.5f+.04f));
            assert(close(out[4][f],delayed)&&close(out[5][f],delayed*.5f));
            assert(close(out[2][f],.02f)&&close(out[3][f],.01f));
            assert(tap.captured()==dry&&close(tap.left()[f],sample(at))&&close(tap.right()[f],sample(at)*.5f));
        }
    }
    pub.pollRetirement();assert(pub.pendingRetirements()==0);
    assert(pub.latencySamples(ep,2)==7);
    const int start=time;
    std::puts("LIVE_CALLBACK_SLICES_PINNED_REVISION_PCM_PASS");
    for(int frames:{3,5,17,39,16}){
        render(frames,nullptr,2);
        for(int f=0;f<frames;++f){
            const int at=time-frames+f;
            const float delayed=sample(at-7);
            const float gain=.5f*static_cast<float>(std::clamp(at-start-7+1,0,64))/64.f;
            assert(close(out[0][f],delayed+.08f)&&close(out[1][f],delayed*.5f+.04f));
            assert(close(out[4][f],delayed)&&close(out[5][f],delayed*.5f));
            assert(close(out[2][f],.02f+delayed*gain)&&close(out[3][f],.01f+delayed*gain*.5f));
            assert(tap.captured()==dry&&close(tap.left()[f],sample(at))&&close(tap.right()[f],sample(at)*.5f));
        }
    }
    std::puts("LIVE_WIRE_NONZERO_PDC_HISTORY_NO_ALLOC_PASS");
    auto removed=next;
    WireChange unplug;unplug.kind=WireChange::Kind::remove;unplug.from=dry;
    unplug.edgeId=next.find(dry)->sends.back().edgeId;
    const std::array removals{unplug};
    assert(removed.wireTransaction(next.revision(),removals).ok());
    plan.graphRevision=3;
    // Legacy synchronous entry rejects immediately, leaving the SEND intact.
    const auto timedOut=pub.commit(removed,req,2,ep,ep,false,plan,true,false,nullptr,nullptr,
        false,{},0,{},false,false,true);
    assert(timedOut.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable&&pub.acceptedRevision()==2);
    render(64);
    assert(close(out[2][63],.02f+sample(time-1-7)*.5f));
    // Primary OUT removal is not a parallel SEND retirement.
    auto invalid=next;
    auto primary=unplug;primary.edgeId=next.find(dry)->sends.front().edgeId;
    assert(invalid.wireTransaction(next.revision(),std::array{primary}).ok());
    assert(pub.commit(invalid,req,2,ep,ep,false,plan,true,false,nullptr,nullptr,
        false,{},0,{},false,false,true).fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable);
    using Fault=DynamicNativeSessionPublisher::Fault;
    bool valid=true;
    const auto begin=[&]{return pub.commit(removed,req,2,ep,ep,false,plan,true,false,nullptr,nullptr,
        false,{},0,[&]{return valid;},false,false,true,RetirementCommitMode::begin);};
    assert(begin().fault==Fault::retirementPending&&pub.acceptedRevision()==2);
    assert(pub.pollDeferredRetirement().fault==Fault::retirementPending);
    // A caller with no deferred continuation cannot cancel someone else's
    // valid fade or make CONTROL wait for audio.
    assert(pub.commit(removed,req,2,ep,ep,false,plan,true,false,nullptr,nullptr,
        false,{},0,{},false,false,true).fault==Fault::continuityUnavailable);
    assert(pub.pollDeferredRetirement().fault==Fault::retirementPending);
    // Pending removal owns only the retiring EdgeId, not the control plane.
    const auto survivingEdge=next.find(latent)->sends.back().edgeId;
    assert(!pub.setWireGain(ep,2,dry,unplug.edgeId,.75f));
    assert(!pub.setWireEnabled(ep,2,dry,unplug.edgeId,false));
    assert(pub.setChannelMix(ep,2,latent,.5f,0.f));
    assert(pub.setWireGain(ep,2,latent,survivingEdge,.125f));
    assert(pub.setWireEnabled(ep,2,latent,survivingEdge,false));
    assert(pub.pollDeferredRetirement().fault==Fault::retirementPending);
    // An invalid competing candidate must not cancel the accepted fade.
    assert(pub.commit(removed,req,1,ep,ep,false,{},true,false,nullptr,nullptr,
        false,{},0,{},false,false,true).fault==Fault::staleRevision);
    assert(pub.pollDeferredRetirement().fault==Fault::retirementPending);
    valid=false;
    assert(pub.pollDeferredRetirement().fault==Fault::retirementCancelled&&pub.acceptedRevision()==2);
    valid=true;
    assert(pub.commit(removed,req,2,ep,ep,false,plan,true,false,nullptr,nullptr,
        false,{},0,{},false,false,true,RetirementCommitMode::resume).fault==Fault::retirementCancelled);
    // Cancellation restores the retiring SEND but does not roll back other controls.
    render(64);render(17);
    assert(close(out[0][16],sample(time-1-7)+.04f));
    assert(close(out[2][16],sample(time-1-7)*.5f));
    assert(pub.setWireEnabled(ep,2,latent,survivingEdge,true));
    render(64);render(17);
    assert(close(out[2][16],.01f+sample(time-1-7)*.5f));
    // The cancelled edge is writable again; rejected changes did not persist.
    assert(pub.setWireGain(ep,2,dry,unplug.edgeId,.5f));
    assert(pub.setWireEnabled(ep,2,dry,unplug.edgeId,true));
    assert(pub.setChannelMix(ep,2,latent,1.f,0.f));
    assert(pub.setWireGain(ep,2,latent,survivingEdge,.25f));
    render(64);render(17);
    assert(close(out[2][16],.02f+sample(time-1-7)*.5f));
    std::puts("LIVE_WIRE_RETIREMENT_INDEPENDENT_CONTROLS_CANCEL_PCM_PASS");
    assert(begin().fault==Fault::retirementPending&&pub.acceptedRevision()==2);
    // Test only: no callback for the deadline. The production service never sleeps.
    std::this_thread::sleep_for(std::chrono::milliseconds(260));
    assert(pub.pollDeferredRetirement().fault==Fault::retirementTimeout&&pub.acceptedRevision()==2);
    render(64);assert(close(out[2][63],.02f+sample(time-1-7)*.5f));
    assert(begin().fault==Fault::retirementPending&&pub.acceptedRevision()==2);
    float previous=.5f;bool sawFade=false;
    do{
        const int frames=17;
        for(int f=0;f<frames;++f){
            in[0][f]=sample(time+f);in[1][f]=in[0][f]*.5f;
            in[2][f]=.08f;in[3][f]=.04f;
        }
        const auto before=allocations;
        assert(pub.render(ep,pins,4,out[0].data(),out[1].data(),frames,false,
            [](ChannelId,float*,float*,int) noexcept{},out[2].data(),out[3].data(),
            {},{},{},hw,4,{},0,nullptr,nullptr,false,nullptr,0,&tap));
        assert(allocations==before);
        for(int f=0;f<frames;++f){
            const float delayed=sample(time+f-7);
            const float gain=(out[2][f]-.02f)/delayed;
            assert(gain>=-3e-5f&&gain<=previous+3e-5f);
            if(gain>1e-5f&&gain<.5f-1e-5f)sawFade=true;
            previous=gain;
            assert(close(out[0][f],delayed+.08f)&&close(out[1][f],delayed*.5f+.04f));
            assert(close(out[4][f],delayed)&&close(out[5][f],delayed*.5f));
            assert(close(out[3][f],out[2][f]*.5f));
            assert(tap.captured()==dry&&close(tap.left()[f],sample(time+f)));
        }
        time+=frames;
        assert(pub.acceptedRevision()==2);
    }while(pub.pollDeferredRetirement().fault==Fault::retirementPending);
    assert(pub.pollDeferredRetirement().ok()&&sawFade);
    // A new scalar edit during the pending interval is carried by a fresh
    // accepted roster, not the candidate compiled before the fade.
    assert(pub.setChannelMix(ep,2,latent,.5f,0.f));
    assert(removed.rememberLiveMix(latent,.5f,0.f));
    const auto retired=pub.commit(removed,req,2,ep,ep,false,plan,true,false,nullptr,nullptr,
        false,{},0,[&]{return valid;},false,false,true,RetirementCommitMode::resume);
    assert(retired.ok()&&pub.acceptedRevision()==3);
    assert(pub.pollDeferredRetirement().fault==Fault::retirementCancelled);
    render(64,nullptr,3);render(17,nullptr,3);
    assert(close(out[2][16],.02f)&&pub.latencySamples(ep,3)==7);
    assert(close(out[0][16],sample(time-1-7)+.04f));
    std::puts("LIVE_WIRE_ASYNC_RETIREMENT_LATEST_CONTROLS_PCM_PASS");
    std::puts("LIVE_WIRE_RETIREMENT_NONZERO_PDC_PCM_PASS");
}

static void verifyLiveRuntimeLatencyRetime(){
    // Every partition uses the same transition timeline, with no RT heap
    // work. Cover expansion, contraction, and zero-delay endpoints.
    for(const auto& lengths: {std::pair{7,23},std::pair{23,7},std::pair{0,23},std::pair{23,0}}){
        const auto [from,to]=lengths;
        armix::dsp::StereoRetimeDelay old,next;
        assert(old.prepare(from)&&next.prepare(to));
        auto x=[](int n){return .1f+static_cast<float>((n%37+37)%37)*.003f;};
        for(int i=-64;i<0;++i){float l=x(i),r=-l;old.process(l,r);}
        const auto before=allocations;next.adoptHistory(old,to);
        for(int i=0;i<to+64+31;++i){
            float l=x(i),r=-l;next.process(l,r);
            const float alpha=static_cast<float>(std::clamp(i-to+1,0,64))/64.f;
            const float expected=x(i-from)*(1.f-alpha)+x(i-to)*alpha;
            assert(std::abs(l-expected)<1.e-6f&&std::abs(r+expected)<1.e-6f);
        }
        assert(!next.transitioning()&&allocations==before);
    }
    constexpr std::uint64_t ep=71;
    DynamicChannelRoster roster;
    auto add=[](int pos,ChannelRole role,const char* name){
        ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=pos;e.role=role;
        e.format=ProcessingFormat::stereo;e.text=name;return e;
    };
    const std::array creates{add(0,ChannelRole::input,"HEALTHY"),add(1,ChannelRole::input,"RECOVERY"),
        add(2,ChannelRole::main,"MAIN"),add(3,ChannelRole::monitor,"MON")};
    const auto made=roster.edit(0,creates);assert(made.ok());
    const auto dry=made.createdIds[0],latent=made.createdIds[1],main=made.createdIds[2],mon=made.createdIds[3];
    auto route=[](ChannelId from,ChannelId to,bool primary){
        ChannelEdit e;e.kind=primary?ChannelEdit::Kind::setPrimaryOutput:ChannelEdit::Kind::addSendReference;
        e.id=from;e.target=to;e.value=1.f;e.preFader=!primary;return e;
    };
    const std::array links{route(dry,main,true),route(latent,main,true),route(dry,mon,false)};
    assert(roster.edit(1,links).ok());
    struct Fx {
        ChannelId id{};int latency=0;
        armix::dsp::StereoLatencyDelay delay;
        int hold=0;
        void render(ChannelId target,float* l,float* r,int n) noexcept{
            if(target!=id)return;
            for(int i=0;i<n;++i){delay.process(l[i],r[i]);if(hold>0){--hold;l[i]=r[i]=0.f;}}
        }
    };
    auto makeFx=[&](int latency){auto fx=std::make_shared<Fx>();fx->id=latent;fx->latency=latency;
        assert(fx->delay.prepare(latency));return fx;};
    auto planFor=[&](std::shared_ptr<Fx> fx,std::uint64_t rev){
        DynamicNativeSessionPublisher::FxPlan p;
        p.owner=fx;p.context=fx.get();p.deviceEpoch=ep;p.graphRevision=rev;
        p.render=+[](void* q,ChannelId id,float* l,float* r,int n) noexcept{static_cast<Fx*>(q)->render(id,l,r,n);};
        p.latency=+[](void* q,ChannelId id) noexcept{const auto& f=*static_cast<Fx*>(q);return id==f.id?f.latency:0;};
        return p;
    };
    DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=64;
    req.sources={{dry,0,1,true},{latent,2,3,true}};
    req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    DynamicNativeSessionPublisher pub;
    auto first=makeFx(7),second=makeFx(23);
    assert(pub.commit(roster,req,0,ep,ep,true,planFor(first,1)).ok());
    assert(pub.setExternalOutput(ep,1,dry,2,3,4));
    std::array<std::array<float,64>,4> in{};
    std::array<std::array<float,64>,6> out{};
    const float* pins[]{in[0].data(),in[1].data(),in[2].data(),in[3].data()};
    float* hw[]{out[0].data(),out[1].data(),out[4].data(),out[5].data()};
    auto render=[&](int n){
        const auto before=allocations;
        assert(pub.render(ep,pins,4,out[0].data(),out[1].data(),n,false,
            [](ChannelId,float*,float*,int) noexcept{},out[2].data(),out[3].data(),{},{},{},hw,4));
        assert(allocations==before);
    };
    in[0].fill(.25f);in[1].fill(.125f);render(64);render(64);
    auto p=planFor(second,2);
    assert(!pub.commit(roster,req,1,ep,ep,false,p,false,true,nullptr,nullptr,true).ok());
    assert(pub.acceptedRevision()==1);
    assert(pub.canRetimeLatency(ep,1));
    assert(pub.commit(roster,req,1,ep,ep,false,p,false,true,nullptr,nullptr,true,
        {},0,{},false,false,false,RetirementCommitMode::synchronous,{},4,
        [&](int frames){second->hold=frames;}).ok());
    assert(second->hold==23+64+23);
    assert(pub.latencyPlanSummary(ep,2).retiming);
    assert(!pub.canRetimeLatency(ep,2));
    // Even an otherwise verified non-continuous FX publication must not
    // replace the armed transition and discard its migrating histories.
    const auto interrupted=pub.commit(roster,req,2,ep,ep,false,planFor(second,3),false,true);
    assert(interrupted.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable);
    assert(pub.acceptedRevision()==2&&pub.latencyPlanSummary(ep,2).retiming);
    for(int n:{3,17,39,31,20,64}){
        render(n);
        for(int i=0;i<n;++i){
            assert(std::abs(out[0][i]-.25f)<1.e-6f&&std::abs(out[1][i]-.125f)<1.e-6f);
            assert(std::abs(out[2][i]-.25f)<1.e-6f&&std::abs(out[3][i]-.125f)<1.e-6f);
            assert(std::abs(out[4][i]-.25f)<1.e-6f&&std::abs(out[5][i]-.125f)<1.e-6f);
        }
    }
    assert(pub.canRetimeLatency(ep,2)&&!pub.latencyPlanSummary(ep,2).retiming&&pub.latencySamples(ep,2)==23);
    for(auto& channel:in)channel.fill(0.f);
    render(64);render(64);
    in[0][0]=in[2][0]=.125f;in[1][0]=in[3][0]=-.125f;
    render(64);
    for(int i=0;i<64;++i){
        assert(std::abs(out[0][i]-(i==23?.25f:0.f))<1.e-6f);
        assert(std::abs(out[1][i]-(i==23?-.25f:0.f))<1.e-6f);
        assert(std::abs(out[4][i]-(i==23?.125f:0.f))<1.e-6f);
        assert(std::abs(out[2][i]-(i==0?.125f:0.f))<1.e-6f);
    }
    std::puts("LIVE_ABOVE_FLOOR_PDC_RETIME_HEALTHY_MAIN_MON_EXT_NO_ALLOC_PASS");
    // The existing explicit alignment contract must NOT silently shrink
    // a shared PDC floor. A live path-local mode below has no such floor.
    auto alignedShorter=makeFx(7);
    assert(!pub.commit(roster,req,2,ep,ep,false,planFor(alignedShorter,3),
        false,true,nullptr,nullptr,true,{},0,{},false,false,false,
        RetirementCommitMode::synchronous,{},4,
        [&](int frames){alignedShorter->hold=frames;}).ok());
    assert(pub.acceptedRevision()==2&&pub.latencySamples(ep,2)==23);

    DynamicNativeSessionPublisher independent(MainLatencyPolicy::independentChannels);
    assert(independent.commit(roster,req,0,ep,ep,true,planFor(makeFx(23),1)).ok());
    assert(independent.latencyPlanSummary(ep,1).pathLocal);
    assert(independent.setExternalOutput(ep,1,dry,2,3,4));
    DynamicProgrammeTap stream;stream.requested=dry;
    const auto renderLocal=[&](int n) {
        const auto before=allocations;
        assert(independent.render(ep,pins,4,out[0].data(),out[1].data(),n,false,
            [](ChannelId,float*,float*,int) noexcept{},out[2].data(),out[3].data(),{},{},{},hw,4,
            {},0,nullptr,nullptr,false,nullptr,0,&stream));
        assert(allocations==before);
    };
    const auto verifyDry=[&](int n) {
        assert(stream.captured()==dry);
        for(int i=0;i<n;++i){
            for(int c:{0,2,4})assert(out[c][i]==in[0][i]);
            for(int c:{1,3,5})assert(out[c][i]==in[1][i]);
            assert(stream.left()[i]==in[0][i]&&stream.right()[i]==in[1][i]);
        }
    };
    for(auto& channel:in)channel.fill(0.f);
    renderLocal(64);renderLocal(64);
    std::uint64_t revision=1;
    for(const int wanted:{7,47,0}) {
        auto replacement=makeFx(wanted);
        int hold=-1;
        assert(independent.commit(roster,req,revision,ep,ep,false,planFor(replacement,revision+1),
            false,true,nullptr,nullptr,true,{},0,{},false,false,false,
            RetirementCommitMode::synchronous,{},4,[&](int frames){hold=frames;}).ok());
        ++revision;
        assert(hold==0); // no graph-wide retime or hold
        assert(independent.latencySamples(ep,revision)==wanted);
        for(int n:{3,17,32,12,64}){
            for(int i=0;i<n;++i){
                in[0][i]=.125f+static_cast<float>(i)*.00390625f;
                in[1][i]=-.0625f-static_cast<float>(i)*.001953125f;
            }
            renderLocal(n);verifyDry(n);
        }
        for(auto& channel:in)channel.fill(0.f);
        in[0][0]=.25f;in[1][0]=-.125f;in[2][0]=.125f;in[3][0]=-.0625f;
        renderLocal(64);
        for(int i=0;i<64;++i){
            // Unrelated channel arrives at sample ZERO even through MAIN,
            // alongside the explicitly later/earlier recovered wet lane.
            assert(out[0][i]==(i==0?.25f:0.f)+(i==wanted?.125f:0.f));
            assert(out[1][i]==(i==0?-.125f:0.f)+(i==wanted?-.0625f:0.f));
            assert(out[2][i]==in[0][i]&&out[3][i]==in[1][i]);
            assert(out[4][i]==in[0][i]&&out[5][i]==in[1][i]);
            assert(stream.left()[i]==in[0][i]&&stream.right()[i]==in[1][i]);
        }
        for(auto& channel:in)channel.fill(0.f);
        renderLocal(64);
    }
    std::puts("R2_LIVE_LATENCY_SHRINK_AND_GROW_ZERO_SAMPLES_OTHER_CHANNEL_PCM_PASS");

    // An explicitly aligned MONITOR must not take over the MAIN or
    // direct/STREAM timing domain, even with the same two source channels.
    auto monitorOnlyRoster=roster;
    assert(monitorOnlyRoster.edit(roster.revision(),std::array{route(latent,mon,false)}).ok());
    req.monitorLatencyPolicy=MonitorLatencyPolicy::monitorOnly;
    DynamicNativeSessionPublisher monitorOnly(MainLatencyPolicy::independentChannels);
    assert(monitorOnly.commit(monitorOnlyRoster,req,0,ep,ep,true,planFor(makeFx(23),1)).ok());
    assert(monitorOnly.setExternalOutput(ep,1,dry,2,3,4));
    const auto summary=monitorOnly.latencyPlanSummary(ep,1);
    assert(summary.monitorPolicy==MonitorLatencyPolicy::monitorOnly&&summary.mainIndependent&&
           !summary.monitorIndependent&&!summary.pathLocal&&summary.mainEarliestSamples==0&&
           summary.monitorEarliestSamples==23);
    const auto renderMonitorOnly=[&]{
        const auto before=allocations;
        assert(monitorOnly.render(ep,pins,4,out[0].data(),out[1].data(),64,false,
            [](ChannelId,float*,float*,int) noexcept{},out[2].data(),out[3].data(),{},{},{},hw,4,
            {},0,nullptr,nullptr,false,nullptr,0,&stream));
        assert(allocations==before);
    };
    for(auto& channel:in)channel.fill(0.f);
    renderMonitorOnly();renderMonitorOnly();
    in[0][0]=.25f;in[1][0]=-.125f;in[2][0]=.125f;in[3][0]=-.0625f;
    renderMonitorOnly();
    for(int i=0;i<64;++i){
        assert(out[0][i]==(i==0?.25f:i==23?.125f:0.f));
        assert(out[1][i]==(i==0?-.125f:i==23?-.0625f:0.f));
        assert(out[2][i]==(i==23?.375f:0.f)&&out[3][i]==(i==23?-.1875f:0.f));
        assert(out[4][i]==in[0][i]&&out[5][i]==in[1][i]);
        assert(stream.left()[i]==in[0][i]&&stream.right()[i]==in[1][i]);
    }
    // A pre-mixed BUS has two arrivals on ONE edge; padding that edge
    // cannot make those samples coincide. Reject such an invalid plan.
    auto mixed=roster;
    const auto madeBus=mixed.edit(mixed.revision(),std::array{add(4,ChannelRole::group,"mixed")});
    assert(madeBus.ok());
    const auto bus=madeBus.createdIds.front();
    const std::array preMix{route(dry,bus,false),route(latent,bus,false),route(bus,mon,false)};
    assert(mixed.edit(mixed.revision(),preMix).ok());
    const auto rejected=monitorOnly.commit(mixed,req,1,ep,ep,true,planFor(makeFx(23),2));
    assert(!rejected.ok()&&rejected.graphError.fault==DynamicGraphFault::invalidMonitorLatencyPolicy&&
           monitorOnly.acceptedRevision()==1);
    std::puts("R2_MONITOR_ONLY_ALIGNMENT_LEAVES_MAIN_EXTERNAL_AND_PROGRAMME_AT_ZERO_SAMPLES_PASS");
}

// Actual KeyControl core, not a synthetic latency-only substitute.
// Compare the original aligned summing and the production LIVE-FIRST
// policy with the same real processor and physical capture timelines.
static void verifyKeyControlMonitorPdc(){
    using Core=armix::builtin_fx::key_control::Core;
    constexpr int rate=48000, block=64;
    constexpr double musicFrequency=.031;
    const double shiftedFrequency=musicFrequency*std::exp2(3./12.);
    struct Case {bool monitor,independent,liveFirst;int micFxLatency=0;
                 bool independentChannels=false,alignLiveMonitor=false;};
    for(const auto [monitor,independent,liveFirst,micFxLatency,independentChannels,alignLiveMonitor] :
        {Case{true,false,false},Case{true,true,false},Case{true,false,true},
         Case{true,true,true},Case{false,false,false},Case{false,false,true},
         Case{false,false,false,1408},Case{false,false,true,1408},
         Case{true,false,false,0,true},Case{true,false,false,0,true,true},
         Case{true,false,false,1408,true}}){
        DynamicChannelRoster roster;
        std::array<ChannelEdit,4> edits{};
        for(int i=0;i<4;++i){
            auto& e=edits[i];e.kind=ChannelEdit::Kind::add;e.position=i;
            e.role=i==2?ChannelRole::main:i==3?ChannelRole::monitor:ChannelRole::input;
            e.format=ProcessingFormat::stereo;e.text=i==0?"MUSIC":i==1?"MIC":i==2?"MAIN":"MON";
        }
        const auto made=roster.edit(0,std::span(edits).first(monitor?4:3));assert(made.ok());
        const auto music=made.createdIds[0],mic=made.createdIds[1],
            main=made.createdIds[2],mon=monitor?made.createdIds[3]:ChannelId{};
        auto send=[](ChannelId from,ChannelId to){
            ChannelEdit e;e.kind=ChannelEdit::Kind::addSendReference;
            e.id=from;e.target=to;e.value=1.f;return e;
        };
        const std::array links{send(music,main),send(mic,main),send(mic,mon)};
        assert(roster.edit(1,std::span(links).first(monitor?3:2)).ok());
        struct FX {
            ChannelId music{},mic{};
            Core core;
            armix::dsp::StereoLatencyDelay micDelay;
        };
        auto fx=std::make_shared<FX>();fx->music=music;fx->mic=mic;
        assert(fx->core.prepare(rate,block)&&fx->micDelay.prepare(micFxLatency));
        const int delay=fx->core.latency();
        assert(delay>0);
        DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=block;
        req.sources={{music,0,1,true},{mic,2,3,true}};
        req.monitorLatencyPolicy=independent?MonitorLatencyPolicy::independent:MonitorLatencyPolicy::aligned;
        req.alignLiveMonitor=alignLiveMonitor;
        DynamicNativeSessionPublisher pub{independentChannels?MainLatencyPolicy::independentChannels:
            liveFirst?MainLatencyPolicy::liveFirst:MainLatencyPolicy::aligned};
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=71;plan.graphRevision=1;
        plan.latency=+[](void* p,ChannelId id) noexcept {
            auto& f=*static_cast<FX*>(p);
            return id==f.music?f.core.latency():id==f.mic?static_cast<int>(f.micDelay.samples()):0;
        };
        plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {
            auto& f=*static_cast<FX*>(p);
            if(id==f.music)assert(f.core.process(l,r,n));
            if(id==f.mic&&f.micDelay.active())
                for(int i=0;i<n;++i)f.micDelay.process(l[i],r[i]);
        };
        assert(pub.commit(roster,req,0,71,71,true,plan).ok());
        const auto summary=pub.latencyPlanSummary(71,1);
        const bool local=independentChannels&&!alignLiveMonitor;
        const int mainMicLatency=(local||(liveFirst&&(!monitor||independent)))?micFxLatency:delay;
        const int monitorLatency=!monitor?0:(independent||local)?micFxLatency:delay;
        assert(summary.valid&&summary.mainBeforeAlignment==delay);
        assert(summary.mainIndependent==(local||(liveFirst&&(!monitor||independent))));
        assert(summary.monitorIndependent==(monitor&&(local||(liveFirst&&independent))));
        assert(summary.monitorPolicy==((independent||local)?MonitorLatencyPolicy::independent:
            MonitorLatencyPolicy::aligned));
        assert(summary.mainEarliestSamples==mainMicLatency);
        assert(summary.monitorOutputSamples==monitorLatency);
        const auto micPaths=pub.latencyPaths(71,1,mic);
        const auto micMain=std::find_if(micPaths.begin(),micPaths.end(),[main](const auto& path){
            return path.destination==main&&!path.direct;
        });
        assert(micMain!=micPaths.end()&&micMain->earliest.fx==micFxLatency&&
               micMain->earliest.total()==mainMicLatency);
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
                        const float mainMic=at==mainMicLatency?.125f:0.f;
                        assert(std::abs(l[i]-(at==delay?.25f:0.f)-mainMic)<1.e-6f);
                        assert(std::abs(r[i]-(at==delay?-.25f:0.f)-mainMic*.5f)<1.e-6f);
                    }
                    if(monitor){
                        const int micAt=at-monitorLatency;
                        const float expected=micAt==0?.125f:micAt<rate?0.f:float(.08*std::sin(.017*micAt));
                        assert(std::abs(ml[i]-expected)<1.e-6f);
                        assert(std::abs(mr[i]-expected*.5f)<1.e-6f);
                    }
                    assert(std::isfinite(l[i])&&std::isfinite(r[i]));
                    if(stage==1&&j+i>=rate/2){
                        // Remove the known aligned mic contribution and test the music
                        // heard at MAIN, after both pitch settling and the graph's PDC.
                        const double phase=2.*std::acos(-1.)*(j+i-rate/2)/(rate/2-1);
                        const double pcm=(l[i]-r[i]-.04*std::sin(.017*(at-mainMicLatency)))*(.5-.5*std::cos(phase));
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
        std::printf("KEYCONTROL_REAL_PCM_PDC_PASS policy=%s monitor=%s micFX=%d MAIN_mic=%d MAIN_music=%d\n",
            independentChannels?"independent-channels":liveFirst?"live-first":"aligned",
            !monitor?"absent":(independent||local)?"independent":"aligned",
            micFxLatency,mainMicLatency,delay);
    }
}

static void verifyLiveFirstMainPhase() {
    constexpr int programmeLatency=256,parallelLatency=9;
    struct Fx {
        ChannelId parallel{},programme{};
        armix::dsp::StereoLatencyDelay wet,music;
    };
    for(const int frames : {32,64,128})
    for(const bool dryOnly : {false,true})
    for(const bool sharedPin : {false,true})
    for(const bool monitor : {false,true}){
        DynamicChannelRoster roster;
        std::array<ChannelEdit,5> edits{};
        for(int i=0;i<(monitor?5:4);++i){
            auto& e=edits[i];e.kind=ChannelEdit::Kind::add;e.position=i;e.text="PCM";
            e.role=i==4?ChannelRole::monitor:i==3?ChannelRole::main:i==2?ChannelRole::group:ChannelRole::input;
            e.format=ProcessingFormat::stereo;
        }
        const auto created=roster.edit(0,std::span(edits).first(monitor?5:4));assert(created.ok());
        const auto& id=created.createdIds;
        const auto send=[](ChannelId from,ChannelId to){
            ChannelEdit e;e.kind=ChannelEdit::Kind::addSendReference;
            e.id=from;e.target=to;e.value=1.f;return e;
        };
        const std::array links{send(id[0],id[3]),send(id[0],id[2]),send(id[2],id[3]),send(id[1],id[3])};
        assert(roster.edit(1,links).ok());
        if(monitor){
            const std::array monitorLinks{send(id[0],id[4]),send(id[2],id[4]),send(id[1],id[4])};
            assert(roster.edit(2,monitorLinks).ok());
        }
        auto fx=std::make_shared<Fx>();
        fx->parallel=id[2];fx->programme=id[1];
        assert(fx->wet.prepare(dryOnly?0:parallelLatency)&&fx->music.prepare(dryOnly?0:programmeLatency));
        DynamicGraphRequest request;
        request.physicalInputs=6;request.maxFrames=frames;
        request.sources={{id[0],0,1,true},{id[1],sharedPin?0:2,sharedPin?1:3,true}};
        if(monitor)request.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
        DynamicNativeSessionPublisher pub{MainLatencyPolicy::liveFirst};
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=80;plan.graphRevision=1;
        plan.latency=+[](void* context,ChannelId lane) noexcept {
            auto& f=*static_cast<Fx*>(context);
            return static_cast<int>(lane==f.parallel?f.wet.samples():lane==f.programme?f.music.samples():0);
        };
        plan.render=+[](void* context,ChannelId lane,float* l,float* r,int n) noexcept {
            auto& f=*static_cast<Fx*>(context);
            auto* delay=lane==f.parallel?&f.wet:lane==f.programme?&f.music:nullptr;
            if(delay)for(int i=0;i<n;++i)delay->process(l[i],r[i]);
        };
        assert(pub.commit(roster,request,0,80,80,true,plan).ok());
        const auto summary=pub.latencyPlanSummary(80,1);
        const int musicAt=dryOnly?0:programmeLatency;
        const int liveAt=dryOnly?0:sharedPin?programmeLatency:parallelLatency;
        assert(summary.valid&&summary.mainEarliestSamples==liveAt&&summary.alignedSamples==musicAt);
        if(monitor)assert(summary.monitorEarliestSamples==liveAt&&summary.monitorOutputSamples==musicAt);
        std::array<float,128> live{},music{},l{},r{},ml{},mr{};
        const float* pins[]{live.data(),live.data(),music.data(),music.data(),live.data(),live.data()};
        for(int t=0;t<=programmeLatency;t+=frames){
            live[0]=t==0?.125f:0.f;music[0]=t==0?.25f:0.f;
            const auto before=allocations;
            assert(pub.render(80,pins,6,l.data(),r.data(),frames,false,
                [](ChannelId,float*,float*,int) noexcept{},monitor?ml.data():nullptr,monitor?mr.data():nullptr));
            assert(allocations==before);
            for(int i=0;i<frames;++i){
                const float expected=(t+i==liveAt?.25f:0.f)+
                    (t+i==musicAt?(sharedPin?.125f:.25f):0.f);
                assert(l[i]==expected&&r[i]==expected);
                if(monitor)assert(ml[i]==expected&&mr[i]==expected);
            }
        }
        if(!dryOnly&&!sharedPin){
            assert(!pub.canSwitchPhysicalSource(80,1,id[0],2,3,true));
            assert(!pub.canSwitchPhysicalSource(80,1,id[1],0,1,true));
            assert(pub.setPhysicalSource(80,1,id[0],4,5,true));
            assert(!pub.canSwitchPhysicalSource(80,1,id[1],4,5,true));
        }
        if(!dryOnly&&sharedPin)
            assert(!pub.canSwitchPhysicalSource(80,1,id[0],4,5,true));
    }
    std::puts("LIVE_FIRST_DRY_0_PARALLEL_9_MUSIC_256_SHARED_CAPTURE_256_ZERO_HEAP_PASS");
    std::puts("LIVE_FIRST_INDEPENDENT_MONITOR_PCM_SHARED_SOURCE_AND_REMAP_PASS");
}

static void verifyIndependentDirectOutputPdc() {
    constexpr int sampleRate=48000,frames=128,blocks=512,impulseFrame=8192;
    constexpr int processorDelay=5760;
    struct Fx {
        ChannelId delayed{};
        armix::dsp::StereoLatencyDelay delay;
    };
    struct Patch {bool armed,latencyOnMain,armDelayedChannel;};
    for(const bool independentTaps : {false,true})
    for(const auto [armed,latencyOnMain,armDelayedChannel] :
        {Patch{false,false,false},Patch{true,false,false},Patch{true,false,true},Patch{true,true,true}}) {
        auto fx=std::make_shared<Fx>();
        DynamicChannelRoster roster;
        ChannelEdit source;source.kind=ChannelEdit::Kind::add;
        source.role=ChannelRole::input;source.format=ProcessingFormat::stereo;
        source.text="Dry MAIN";source.position=0;source.connectMainOnCreate=true;
        ChannelEdit direct=source;direct.position=1;direct.text="Direct only";
        direct.connectMainOnCreate=false;
        ChannelEdit main=direct;main.position=2;main.role=ChannelRole::main;main.text="MAIN";
        const std::array edits{source,direct,main};
        const auto created=roster.edit(0,edits);assert(created.ok());
        const auto dry=created.createdIds[0];
        const auto directOnly=created.createdIds[1];
        fx->delayed=latencyOnMain?created.createdIds[2]:directOnly;
        assert(fx->delay.prepare(processorDelay));
        DynamicGraphRequest request;request.physicalInputs=4;request.maxFrames=frames;
        request.sources={{dry,0,1,true},{directOnly,2,3,true}};
        DynamicNativeSessionPublisher publisher{independentTaps?
            MainLatencyPolicy::independentChannels:MainLatencyPolicy::aligned};
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=42;plan.graphRevision=1;
        plan.render=+[](void* context,ChannelId id,float* l,float* r,int n) noexcept {
            auto& effect=*static_cast<Fx*>(context);
            if(id==effect.delayed)for(int i=0;i<n;++i)effect.delay.process(l[i],r[i]);
        };
        plan.latency=+[](void* context,ChannelId id) noexcept {
            return id==static_cast<Fx*>(context)->delayed?processorDelay:0;
        };
        assert(publisher.commit(roster,request,0,42,42,true,plan).ok());
        if(armed) {
            assert(publisher.setExternalOutput(42,1,dry,2,3,4));
            if(armDelayedChannel)assert(publisher.setExternalOutput(42,1,directOnly,2,3,4));
        }
        std::array<float,frames> input{},left{},right{},directLeft{},directRight{};
        const float* physical[]{input.data(),input.data(),input.data(),input.data()};
        float* outputs[]{left.data(),right.data(),directLeft.data(),directRight.data()};
        constexpr double deadlineUs=frames*1.e6/sampleRate;
        double totalUs=0.,worstUs=0.;
        int overBudget=0,mainImpulse=-1,directImpulse=-1,delayedImpulse=-1;
        for(int block=0;block<blocks;++block) {
            input[0]=block*frames==impulseFrame?.25f:0.f;
            const auto allocationsBefore=allocations;
            const auto start=std::chrono::steady_clock::now();
            const bool rendered=publisher.render(42,physical,4,left.data(),right.data(),frames,false,
                [](ChannelId,float*,float*,int) noexcept {},nullptr,nullptr,{},{},{},outputs,4);
            const double elapsed=std::chrono::duration<double,std::micro>(
                std::chrono::steady_clock::now()-start).count();
            assert(rendered&&allocations==allocationsBefore);
            totalUs+=elapsed;worstUs=std::max(worstUs,elapsed);
            overBudget+=elapsed>deadlineUs;
            for(int i=0;i<frames;++i) {
                assert(left[i]==right[i]&&directLeft[i]==directRight[i]);
                if(left[i]!=0.f) {
                    assert(left[i]==.25f&&mainImpulse<0);
                    mainImpulse=block*frames+i-impulseFrame;
                }
                if(directLeft[i]!=0.f) {
                    const int position=block*frames+i-impulseFrame;
                    if(independentTaps&&!latencyOnMain){
                        assert(directLeft[i]==.25f);
                        if(position==0){assert(directImpulse<0);directImpulse=position;}
                        else{assert(position==processorDelay&&delayedImpulse<0);delayedImpulse=position;}
                    }else{
                        assert(directLeft[i]==(armDelayedChannel?.5f:.25f)&&directImpulse<0);
                        directImpulse=position;
                    }
                }
            }
        }
        std::printf("PCM_48K_128 taps=%s FX=%s patch=%s MAIN=%d direct=%d delayed=%d mean_us=%.2f max_us=%.2f over_budget=%d/%d\n",
            independentTaps?"independent":"aligned",latencyOnMain?"MAIN":"direct",
            armed?(armDelayedChannel?"shared":"dry-only"):"unarmed",
            mainImpulse,directImpulse,delayedImpulse,totalUs/blocks,worstUs,overBudget,blocks);
        std::fflush(stdout);
        assert(mainImpulse==(latencyOnMain?processorDelay:0)&&publisher.latencySamples(42,1)==mainImpulse);
        assert(directImpulse==(armed?(latencyOnMain||independentTaps?0:processorDelay):-1));
        assert(delayedImpulse==(armed&&armDelayedChannel&&independentTaps&&!latencyOnMain?processorDelay:-1));
        if(armed&&independentTaps){
            const auto paths=publisher.latencyPaths(42,1,dry,true);
            const auto tap=std::find_if(paths.begin(),paths.end(),[](const auto& path){return path.direct;});
            assert(tap!=paths.end()&&tap->earliest.total()==0&&tap->latest.pdc==0);
        }
    }
}

// Independent MAIN groups with two unrelated non-block-multiple delays.
// A common downstream insert is necessarily paid by every source. The
// explicitly ALIGNED BUS case preserves sample coincidence by design.
static void verifyMultiSourceLiveFirstDownstream() {
    constexpr int musicA=73,musicB=257,busFx=11,mainFx=13;
    struct Fx {
        std::array<ChannelId,4> ids{};
        std::array<armix::dsp::StereoLatencyDelay,4> delays;
    };
    for(const int frames : {32,64,128,256,512})
    for(const auto policy : {MainLatencyPolicy::aligned,MainLatencyPolicy::liveFirst,MainLatencyPolicy::independentChannels})
    for(const bool downstreamFx : {false,true}) {
        DynamicChannelRoster roster;
        std::array<ChannelEdit,5> edits{};
        for(int i=0;i<5;++i){
            auto& e=edits[i];e.kind=ChannelEdit::Kind::add;e.position=i;
            e.role=i==4?ChannelRole::main:i==3?ChannelRole::group:ChannelRole::input;
            e.format=ProcessingFormat::stereo;e.text="Independent PCM";
        }
        const auto made=roster.edit(0,edits);assert(made.ok());
        const auto& id=made.createdIds;
        const bool alignedBus=policy==MainLatencyPolicy::aligned;
        const bool sharedBus=policy!=MainLatencyPolicy::liveFirst;
        const auto send=[](ChannelId from,ChannelId to){
            ChannelEdit e;e.kind=ChannelEdit::Kind::addSendReference;
            e.id=from;e.target=to;e.value=1.f;return e;
        };
        const std::array links{send(id[0],id[3]),
            send(id[1],sharedBus?id[3]:id[4]),
            send(id[2],sharedBus?id[3]:id[4]),send(id[3],id[4])};
        assert(roster.edit(1,links).ok());
        auto fx=std::make_shared<Fx>();
        fx->ids={id[1],id[2],id[3],id[4]};
        assert(fx->delays[0].prepare(musicA)&&fx->delays[1].prepare(musicB)&&
            fx->delays[2].prepare(downstreamFx?busFx:0)&&
            fx->delays[3].prepare(downstreamFx?mainFx:0));
        DynamicGraphRequest req;req.physicalInputs=6;req.maxFrames=frames;
        req.sources={{id[0],0,1,true},{id[1],2,3,true},{id[2],4,5,true}};
        DynamicNativeSessionPublisher pub{policy};
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=81;plan.graphRevision=1;
        plan.latency=+[](void* context,ChannelId lane) noexcept {
            const auto& f=*static_cast<Fx*>(context);
            for(std::size_t i=0;i<f.ids.size();++i)
                if(f.ids[i]==lane)return static_cast<int>(f.delays[i].samples());
            return 0;
        };
        plan.render=+[](void* context,ChannelId lane,float* l,float* r,int n) noexcept {
            auto& f=*static_cast<Fx*>(context);
            for(std::size_t i=0;i<f.ids.size();++i)
                if(f.ids[i]==lane&&f.delays[i].active())
                    for(int j=0;j<n;++j)f.delays[i].process(l[j],r[j]);
        };
        assert(pub.commit(roster,req,0,81,81,true,plan).ok());
        const int bus=downstreamFx?busFx:0,main=downstreamFx?mainFx:0;
        const int micAt=(alignedBus?musicB:0)+bus+main;
        const int aAt=alignedBus?micAt:musicA+main+(sharedBus?bus:0);
        const int bAt=alignedBus?micAt:musicB+main+(sharedBus?bus:0);
        const auto summary=pub.latencyPlanSummary(81,1);
        assert(summary.valid&&summary.mainEarliestSamples==micAt&&
            summary.alignedSamples==bAt);
        for(const auto source:{id[0],id[1],id[2]}){
            const auto paths=pub.latencyPaths(81,1,source,true);
            const auto it=std::find_if(paths.begin(),paths.end(),[&](const auto& p){return p.destination==id[4]&&!p.direct;});
            assert(it!=paths.end());
            for(const auto* witness:{&it->earliest,&it->latest}){
                int fxSum=0,pdcSum=0,mainRack=-1,busRack=-1;
                using Kind=DynamicPreparedMixerBlock::LatencyStep::Kind;
                for(const auto& step:witness->steps){
                    fxSum+=step.fx;pdcSum+=step.pdc;
                    if(step.kind==Kind::rack&&step.channel==id[4])mainRack=step.fx;
                    if(step.kind==Kind::rack&&step.channel==id[3])busRack=step.fx;
                    if(step.kind==Kind::wire)assert(step.edge!=0);
                }
                assert(fxSum==witness->fx&&pdcSum==witness->pdc&&mainRack==main);
                assert(busRack==((source==id[0]||sharedBus)?bus:-1));
                assert(witness->total()==(source==id[0]?micAt:source==id[1]?aAt:bAt));
            }
        }
        std::array<float,512> mic{},a{},b{},l{},r{};
        const float* pins[]{mic.data(),mic.data(),a.data(),a.data(),b.data(),b.data()};
        for(int t=0;t<=bAt;t+=frames){
            mic[0]=t==0?.125f:0.f;
            a[0]=t==0?.25f:0.f;
            b[0]=t==0?.5f:0.f;
            const auto before=allocations;
            assert(pub.render(81,pins,6,l.data(),r.data(),frames,false,
                [](ChannelId,float*,float*,int) noexcept{}));
            assert(allocations==before);
            for(int i=0;i<frames;++i){
                const float expected=(t+i==micAt?.125f:0.f)+
                    (t+i==aAt?.25f:0.f)+(t+i==bAt?.5f:0.f);
                assert(l[i]==expected&&r[i]==expected);
            }
        }
        std::printf("MULTI_SOURCE_PCM frames=%d policy=%s downstream=%d MIC=%d A=%d B=%d\n",
            frames,alignedBus?"aligned-bus":sharedBus?"independent-channels":"live-first",downstreamFx?1:0,micAt,aAt,bAt);
    }
}

static void verifyLatencyCheckObservation(){
    using Observation=GraphLatencyObservation;
    for(const int delay:{0,1,63,256,1408,5708}){
        DynamicChannelRoster roster;
        ChannelEdit source;source.kind=ChannelEdit::Kind::add;
        source.role=ChannelRole::input;source.format=ProcessingFormat::stereo;
        source.text="Source";source.connectMainOnCreate=true;
        ChannelEdit main=source;main.position=1;main.role=ChannelRole::main;
        main.text="MAIN";main.connectMainOnCreate=false;
        const std::array edits{source,main};
        const auto created=roster.edit(0,edits);assert(created.ok());
        const auto input=created.createdIds[0],sink=created.createdIds[1];
        struct FX {ChannelId source{};armix::dsp::StereoLatencyDelay delay;};
        auto fx=std::make_shared<FX>();fx->source=input;assert(fx->delay.prepare(delay));
        DynamicGraphRequest request;request.physicalInputs=2;request.maxFrames=64;
        request.sources={{input,0,1,true}};
        DynamicNativeSessionPublisher publisher{MainLatencyPolicy::liveFirst};
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=42;plan.graphRevision=1;
        plan.latency=+[](void* context,ChannelId channel) noexcept {
            const auto& state=*static_cast<FX*>(context);
            return channel==state.source?static_cast<int>(state.delay.samples()):0;
        };
        plan.render=+[](void* context,ChannelId channel,float* l,float* r,int n) noexcept {
            auto& state=*static_cast<FX*>(context);
            if(channel==state.source)
                for(int i=0;i<n;++i)state.delay.process(l[i],r[i]);
        };
        assert(publisher.commit(roster,request,0,42,42,true,plan).ok());
        const auto paths=publisher.latencyPaths(42,1,input);
        assert(paths.size()==1&&paths[0].destination==sink&&paths[0].earliest.fx==delay&&
               paths[0].earliest.pdc==0&&paths[0].latest.total()==delay);
        assert(publisher.latencyPaths(42,2,input).empty());
        auto& observation=publisher.latencyObservation();
        assert(observation.start(42,1,input,false,48000,delay));
        assert(!observation.start(42,1,input,false,48000,delay));
        std::array<float,64> in{},outL{},outR{};
        const float* physical[]{in.data(),in.data()};
        std::uint32_t random=0x5b8f3d11;
        int callbacks=0;
        while(observation.state()==Observation::State::armed){
            for(auto& sample:in){
                random^=random<<13;random^=random>>17;random^=random<<5;
                sample=(static_cast<int>(random%2048)-1024)/8192.f;
            }
            const auto before=allocations;
            assert(publisher.render(42,physical,2,outL.data(),outR.data(),64,false,
                [](ChannelId,float*,float*,int) noexcept{}));
            assert(allocations==before&&++callbacks<2048);
        }
        assert(observation.state()==Observation::State::complete);
        auto pcm=observation.take();
        const auto measured=Observation::analyse(pcm);
        assert(std::string_view(measured.quality)=="Valid"&&measured.accepted==5&&
               measured.median==delay&&measured.minimum==delay&&measured.maximum==delay);
        if(delay==0){
            for(auto& n:pcm.pcm[2])n=-n;
            for(auto& n:pcm.pcm[3])n=-n;
            assert(std::string_view(Observation::analyse(pcm).quality)=="Valid");
            for(auto& n:pcm.pcm[2])n=0;
            for(auto& n:pcm.pcm[3])n=0;
            assert(Observation::analyse(pcm).accepted==0);
            pcm.pcm[2][0]=1.f;
            assert(std::string_view(Observation::analyse(pcm).quality)=="Clipped or invalid PCM");
            // Simulated raw ADC return, one common sample timeline.
            assert(observation.start(42,1,input,false,48000,304,1));
            const float* missing[]{in.data(),nullptr};
            assert(!observation.begin(42,1,64,missing,2,true));
            assert(observation.state()==Observation::State::cancelled);
            (void)observation.take();
            assert(observation.start(42,1,input,false,48000,304,1));
            std::array<float,64> reference{},adc{};
            const float* pins[]{reference.data(),adc.data()};
            for(std::size_t at=0;observation.state()==Observation::State::armed;at+=64){
                for(std::size_t i=0;i<64;++i){
                    reference[i]=at+i<pcm.pcm[0].size()?pcm.pcm[0][at+i]:0.f;
                    adc[i]=at+i>=304&&at+i-304<pcm.pcm[0].size()?pcm.pcm[0][at+i-304]:0.f;
                }
                assert(observation.begin(42,1,64,pins,2,true));
                observation.reference(input,reference.data(),reference.data());
                observation.finish(true,nullptr,nullptr,nullptr,nullptr);
            }
            const auto wired=Observation::analyse(observation.take());
            assert(std::string_view(wired.quality)=="Valid"&&wired.median==304&&wired.accepted==5);
        }
        assert(observation.start(42,1,input,false,48000,delay));
        observation.cancel();
        assert(observation.state()==Observation::State::cancelled);
        (void)observation.take();
        assert(observation.start(42,2,input,false,48000,delay));
        assert(publisher.render(42,physical,2,outL.data(),outR.data(),64,false,
            [](ChannelId,float*,float*,int) noexcept{}));
        assert(observation.state()==Observation::State::cancelled);
        (void)observation.take();
    }
    std::puts("LATENCY_CHECK_REAL_PCM_0_1_63_256_1408_5708_NO_ALLOC_CANCEL_PASS");
}


static void verifyArmedRackMovesPreserveIndependentSinks(){
    constexpr std::uint64_t ep=941;
    DynamicChannelRoster roster;
    const auto add=[](std::size_t position,ChannelRole role){
        ChannelEdit row;row.kind=ChannelEdit::Kind::add;row.position=position;
        row.role=role;row.format=ProcessingFormat::stereo;row.text="rack lane";return row;
    };
    auto created=roster.edit(0,std::array{add(0,ChannelRole::input),add(1,ChannelRole::input),
        add(2,ChannelRole::input),add(3,ChannelRole::main),add(4,ChannelRole::monitor)});
    assert(created.ok());
    const auto ids=created.createdIds;
    const auto a=ids[0],b=ids[1],dry=ids[2],main=ids[3],mon=ids[4];
    const auto wire=[](ChannelId from,ChannelId to,bool primary=true){
        ChannelEdit verb;verb.kind=primary?ChannelEdit::Kind::setPrimaryOutput:ChannelEdit::Kind::addSendReference;
        verb.id=from;verb.target=to;verb.value=1.f;return verb;
    };
    assert(roster.edit(1,std::array{wire(a,main),wire(b,main),wire(dry,main),wire(dry,mon,false)}).ok());
    ChannelEdit insert;insert.kind=ChannelEdit::Kind::addInsertReference;insert.id=a;insert.text="Multiply";
    auto addOffset=insert;addOffset.text="Offset";
    assert(roster.edit(2,std::array{insert,addOffset}).ok());
    DynamicGraphRequest request;request.physicalInputs=6;request.maxFrames=64;
    request.sources={{a,0,1,true},{b,2,3,true},{dry,4,5,true}};
    request.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    struct Plan { ChannelId mul{},add{}; bool reverse=false; int samples=0; };
    const auto plan=[&](std::uint64_t revision,ChannelId mul,ChannelId add,
                        bool reverse=false,int samples=0){
        auto owner=std::make_shared<Plan>(Plan{mul,add,reverse,samples});
        DynamicNativeSessionPublisher::FxPlan fx;
        fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=revision;
        fx.latency=+[](void* p,ChannelId id) noexcept {auto& f=*static_cast<Plan*>(p);return id==f.mul?f.samples:0;};
        fx.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {
            auto& f=*static_cast<Plan*>(p);
            const bool m=id==f.mul,d=id==f.add;
            for(int i=0;i<n;++i){
                if(d&&f.reverse){l[i]+=.2f;r[i]+=.2f;}
                if(m){l[i]*=.5f;r[i]*=.5f;}
                if(d&&!f.reverse){l[i]+=.2f;r[i]+=.2f;}
            }
        };
        return fx;
    };
    DynamicNativeSessionPublisher publisher{MainLatencyPolicy::independentChannels};
    assert(publisher.commit(roster,request,0,ep,ep,true,plan(1,a,a)).ok());
    assert(publisher.setExternalOutput(ep,1,dry,2,3,4));
    std::array<std::array<float,64>,6> ins{},out{};
    const float* pins[]{ins[0].data(),ins[1].data(),ins[2].data(),ins[3].data(),ins[4].data(),ins[5].data()};
    float* hw[]{out[0].data(),out[1].data(),out[4].data(),out[5].data()};
    for(auto& p:ins)p.fill(.1f);
    const auto render=[&]{
        const auto count=allocations;
        assert(publisher.render(ep,pins,6,out[0].data(),out[1].data(),64,false,
            [](ChannelId,float*,float*,int) noexcept{},out[2].data(),out[3].data(),{},{},{},hw,4));
        assert(allocations==count);
    };
    render();render();
    const auto witness=out;
    assert(witness[2][63]>0.f&&witness[4][63]>0.f);
    const auto checkHealthy=[&]{for(auto i:{2,3,4,5})assert(out[i]==witness[i]);};
    ChannelEdit move;move.kind=ChannelEdit::Kind::moveInsertReference;move.id=a;move.target=a;move.position=0;move.insertPosition=1;
    assert(roster.edit(3,std::array{move}).ok());
    auto reordered=plan(2,a,a,true);reordered.rackJoin=a;
    assert(publisher.commit(roster,request,1,ep,ep,false,reordered,false,true,nullptr,nullptr,true,
        {},0,{},false,false,false,RetirementCommitMode::synchronous,{},4).ok());
    render();checkHealthy();render();checkHealthy();
    assert(std::abs(out[0][63]-witness[0][63])>.01f);
    move.target=b;move.position=1;move.insertPosition=0;
    auto target=roster;assert(target.edit(4,std::array{move}).ok());
    auto incompatible=plan(3,b,a,false,1);incompatible.rackJoin=a;incompatible.rackMoveDestination=b;
    const auto rejected=publisher.commit(target,request,2,ep,ep,false,incompatible,false,true,nullptr,nullptr,true,
        {},0,{},false,false,false,RetirementCommitMode::synchronous,{},4);
    assert(!rejected.ok()&&publisher.acceptedRevision()==2);
    render();checkHealthy();
    auto transferred=plan(3,b,a);transferred.rackJoin=a;transferred.rackMoveDestination=b;
    assert(publisher.commit(target,request,2,ep,ep,false,transferred,false,true,nullptr,nullptr,true,
        {},0,{},false,false,false,RetirementCommitMode::synchronous,{},4).ok());
    render();checkHealthy();render();checkHealthy();
    assert(publisher.acceptedRevision()==3&&
           target.find(a)->insertCatalogIds==std::vector<std::string>{"Offset"}&&
           target.find(b)->insertCatalogIds==std::vector<std::string>{"Multiply"});
    std::puts("PASS armed FX reorder and transfer: live rack join, isolated MON+EXT sample equality and safe incompatible latency rejection");
}
// A browser source is not a physical pin or the player/soundpad. Change
// one existing stereo lane at a callback boundary, retain the microphone,
// and prove the old lane's last sample -> new source join. Do not weaken
// multi-lane or PDC continuity checks.
static void verifyBrowserLiveSourceJoin() {
    DynamicChannelRoster roster;
    const auto add=[](std::size_t pos,ChannelRole role,const char* name,ProcessingFormat format){
        ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=pos;e.role=role;e.text=name;e.format=format;return e;
    };
    const std::array channels{
        add(0,ChannelRole::input,"MIC",ProcessingFormat::mono),
        add(1,ChannelRole::input,"BROWSER",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    const auto added=roster.edit(0,channels);
    assert(added.ok()&&added.createdIds.size()==3);
    const auto mic=added.createdIds[0],target=added.createdIds[1],main=added.createdIds[2];
    const auto wire=[&](ChannelId id){ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;e.id=id;e.target=main;return e;};
    const std::array wires{wire(mic),wire(target)};
    assert(roster.edit(1,wires).ok());
    DynamicGraphRequest physical;physical.maxFrames=64;physical.physicalInputs=3;
    physical.sources={{mic,0,-1,false},{target,1,2,true}};
    auto browser=physical;
    browser.sources[1]={target,-1,-1,true,DynamicSourceKind::playerDeck,3};
    DynamicPreparedMixerBlock old,next;
    DynamicGraphError err;
    auto prepare=[&](const DynamicGraphRequest& req,DynamicPreparedMixerBlock& graph,int latency=0){
        return DynamicPreparedMixerBlock::compile(roster,req,graph,err)&&
            graph.prepareLatency([&](ChannelId id)noexcept{return id==target?latency:0;},req.maxScratchBytes,err);
    };
    assert(prepare(physical,old)&&prepare(browser,next));
    std::array<float,64> microphone{},physicalL{},physicalR{},browserL{},browserR{},outL{},outR{};
    microphone.fill(.2f);physicalL.fill(.3f);physicalR.fill(.1f);
    browserL.fill(.4f);browserR.fill(-.2f);
    const float* pins[]={microphone.data(),physicalL.data(),physicalR.data()};
    const std::array<DynamicPlayerPcmBlock,1> decks{{{3,browserL.data(),browserR.data()}}};
    const auto fx=[](ChannelId,float*,float*,int)noexcept{};
    const auto near=[](float a,float b){return std::abs(a-b)<1e-5f;};
    const float micSide=.2f*std::sqrt(.5f);
    assert(old.process(pins,3,outL.data(),outR.data(),64,fx));
    assert(near(outL[63],micSide+.3f)&&near(outR[63],micSide+.1f));
    DynamicPreparedMixerBlock::ContinuityPlan join;
    assert(next.prepareContinuity(old,{},join,false,false,false,false,target));
    assert(join.sourceJoin==target);
    const auto before=allocations;
    next.adoptContinuity(old,join);
    assert(next.process(pins,3,outL.data(),outR.data(),64,fx,nullptr,nullptr,{},{},decks));
    assert(allocations==before);
    assert(near(outL[0],micSide+.3f)&&near(outR[0],micSide+.1f));
    assert(near(outL[63],micSide+.4f)&&near(outR[63],micSide-.2f));
    // Browser process loss: no old samples, no mute of unrelated MIC.
    assert(next.process(pins,3,outL.data(),outR.data(),64,fx));
    assert(allocations==before);
    for(int f=0;f<64;++f)
        assert(near(outL[f],micSide)&&near(outR[f],micSide));
    // Resume Browser and prove the physical input keeps its sample index
    // across running, starved and resumed media, within the same graph.
    microphone.fill(0.f);
    microphone[63]=.5f;
    for(bool playing:{true,false,true}) {
        const auto source=playing?std::span<const DynamicPlayerPcmBlock>(decks):
            std::span<const DynamicPlayerPcmBlock>{};
        assert(next.process(pins,3,outL.data(),outR.data(),64,fx,nullptr,nullptr,{},{},source));
        assert(allocations==before);
        for(int f=0;f<64;++f) {
            const float dry=f==63?.5f*std::sqrt(.5f):0.f;
            assert(near(outL[f],dry+(playing?.4f:0.f)));
            assert(near(outR[f],dry+(playing?-.2f:0.f)));
        }
    }
    microphone.fill(.2f);
    std::puts("LIVE_DRY_SAMPLE_INDEX_INDEPENDENT_OF_BROWSER_RESUME_PASS");
    // A change to the same source lane with different PDC still needs
    // the existing gated transaction; never declare arbitrary joins safe.
    DynamicPreparedMixerBlock retimed;
    assert(prepare(physical,retimed,8));
    DynamicPreparedMixerBlock::ContinuityPlan denied;
    assert(!retimed.prepareContinuity(next,{},denied,false,false,false,false,target));
    DynamicPreparedMixerBlock restored;
    assert(prepare(physical,restored));
    DynamicPreparedMixerBlock::ContinuityPlan back;
    assert(restored.prepareContinuity(next,{},back,false,false,false,false,target));
    restored.adoptContinuity(next,back);
    assert(restored.process(pins,3,outL.data(),outR.data(),64,fx));
    assert(near(outL[63],micSide+.3f)&&near(outR[63],micSide+.1f));
}
// Compare real dry WIRE graphs with different depths; the impulse at the
// last index also detects an accidental one-quantum delay.
static void verifyUnityWireDepthZeroAddedSamples(){
    for(int hops:{0,2,8}){
        DynamicChannelRoster roster;
        std::vector<ChannelEdit> create;
        for(int i=0;i<hops+2;++i){
            auto& e=create.emplace_back();
            e.kind=ChannelEdit::Kind::add;e.position=i;
            e.role=i==hops+1?ChannelRole::main:ChannelRole::input;
            e.format=ProcessingFormat::stereo;e.text="node";
        }
        auto added=roster.edit(0,create);assert(added.ok());
        std::vector<ChannelEdit> wire;
        for(int i=0;i<hops+1;++i){
            auto& e=wire.emplace_back();
            e.kind=ChannelEdit::Kind::setPrimaryOutput;
            e.id=added.createdIds[i];e.target=added.createdIds[i+1];
        }
        assert(roster.edit(1,wire).ok());
        DynamicPreparedMixerBlock graph;DynamicGraphError error;
        DynamicGraphRequest request;request.physicalInputs=2;request.maxFrames=128;
        request.sources={{added.createdIds.front(),0,1,true}};
        assert(DynamicPreparedMixerBlock::compile(roster,request,graph,error));
        assert(graph.prepareLatency([](ChannelId)noexcept{return 0;},request.maxScratchBytes,error,
                                    SidechainTimingPolicy::requireCoincidence,MainLatencyPolicy::independentChannels));
        std::array<float,128> l{},r{},outL{},outR{};
        const float* pins[]={l.data(),r.data()};
        const auto fx=[](ChannelId,float*,float*,int)noexcept{};
        for(int n:{1,32,64,127,3,128}){
            l.fill(0.f);r.fill(0.f);
            l[n-1]=.25f;r[n-1]=-.125f;
            const auto before=allocations;
            assert(graph.process(pins,2,outL.data(),outR.data(),n,fx));
            assert(allocations==before);
            for(int i=0;i<n;++i)assert(l[i]==outL[i]&&r[i]==outR[i]);
        }
    }
    std::puts("DRY_WIRE_ZERO_ADDED_SAMPLES_0_2_8_HOPS_PASS");
}

// Field Beta.19: selected output-only WASAPI, no inputs assigned, CH01
// retains 640 samples of vocal FX latency, MAIN is already running.
// Test real prepared graph continuity and exact stereo media contribution,
// not a fake source label or simulated audio meter.
static void verifyMediaDemandOnRestoredMixer() {
    DynamicChannelRoster roster;
    std::array<ChannelEdit,4> rows{};
    for(std::size_t i=0;i<rows.size();++i){
        rows[i].kind=ChannelEdit::Kind::add;rows[i].position=i;
        rows[i].role=i==0?ChannelRole::main:ChannelRole::input;
        rows[i].format=ProcessingFormat::stereo;rows[i].text=i==1?"MIC":"Track";
        rows[i].connectMainOnCreate=i!=0;
    }
    const auto made=roster.edit(0,rows);assert(made.ok());
    const auto main=made.createdIds[0],mic=made.createdIds[1],ch2=made.createdIds[2],ch3=made.createdIds[3];
    ChannelEdit insert;insert.kind=ChannelEdit::Kind::addInsertReference;insert.id=mic;insert.text="Vocal latency";
    assert(roster.edit(roster.revision(),std::span<const ChannelEdit>(&insert,1)).ok());
    DynamicGraphRequest req;req.maxFrames=480;
    DynamicPreparedMixerBlock original,withBrowser,withPlayer,staged,withPad;
    DynamicGraphError err;
    auto prepare=[&](DynamicPreparedMixerBlock& graph){
        return DynamicPreparedMixerBlock::compile(roster,req,graph,err)&&
            graph.prepareLatency([&](ChannelId id){return id==mic?640:0;},req.maxScratchBytes,err,
                SidechainTimingPolicy::causalLive,MainLatencyPolicy::independentChannels);
    };
    assert(prepare(original));
    auto plan=[&](unsigned deck){return planSmartMediaChannel(roster,req.sources,deck,[](ChannelId){return false;});};
    assert(plan(3).channel==ch2);
    req.sources.push_back({ch2,-1,-1,true,DynamicSourceKind::playerDeck,3});
    assert(prepare(withBrowser));
    DynamicPreparedMixerBlock::ContinuityPlan attach;
    assert(withBrowser.prepareContinuity(original,{},attach,false,false,false,false,ch2));
    withBrowser.adoptContinuity(original,attach);
    std::array<float,480> bl{},br{},pl{},pr{},sl{},sr{},l{},r{};
    bl.fill(.12f);br.fill(-.07f);pl.fill(.08f);pr.fill(.03f);sl.fill(.04f);sr.fill(.09f);
    const std::array<DynamicPlayerPcmBlock,3> decks{{{3,bl.data(),br.data()},{1,pl.data(),pr.data()},{2,sl.data(),sr.data()}}};
    const auto fx=[](ChannelId,float*,float*,int)noexcept{};
    auto check=[&](DynamicPreparedMixerBlock& graph,std::size_t count,float left,float right){
        const auto before=allocations;
        for(int i=0;i<3;++i)assert(graph.process(nullptr,0,l.data(),r.data(),480,fx,nullptr,nullptr,{},{},
            std::span<const DynamicPlayerPcmBlock>(decks.data(),count)));
        assert(allocations==before);
        assert(std::abs(l.back()-left)<1e-5f&&std::abs(r.back()-right)<1e-5f);
    };
    check(withBrowser,1,.12f,-.07f);
    assert(plan(3).action==SmartMediaChannelPlan::Action::existing&&plan(3).channel==ch2);
    assert(plan(1).channel==ch3);
    req.sources.push_back({ch3,-1,-1,true,DynamicSourceKind::playerDeck,1});
    assert(prepare(withPlayer));
    DynamicPreparedMixerBlock::ContinuityPlan second;
    assert(withPlayer.prepareContinuity(withBrowser,{},second,false,false,false,false,ch3));
    withPlayer.adoptContinuity(withBrowser,second);
    check(withPlayer,2,.20f,-.04f);
    assert(plan(2).action==SmartMediaChannelPlan::Action::create);
    ChannelEdit add;add.kind=ChannelEdit::Kind::add;add.position=roster.channels().size();
    add.role=ChannelRole::input;add.format=ProcessingFormat::stereo;add.text="Sound FX";add.connectMainOnCreate=true;
    const auto extra=roster.edit(roster.revision(),std::span<const ChannelEdit>(&add,1));assert(extra.ok());
    const auto pad=extra.createdIds.front();
    assert(prepare(staged));
    DynamicPreparedMixerBlock::ContinuityPlan grow;
    assert(staged.prepareContinuity(withPlayer,{},grow,true));
    staged.adoptContinuity(withPlayer,grow);
    check(staged,2,.20f,-.04f);
    assert(plan(2).channel==pad);
    req.sources.push_back({pad,-1,-1,true,DynamicSourceKind::playerDeck,2});
    assert(prepare(withPad));
    DynamicPreparedMixerBlock::ContinuityPlan third;
    assert(withPad.prepareContinuity(staged,{},third,false,false,false,false,pad));
    withPad.adoptContinuity(staged,third);
    check(withPad,3,.24f,.05f);
    assert(roster.find(main)&&roster.find(mic)->insertCatalogIds.size()==1);
    assert(smartMediaRouteRetryable("MEDIA_ROUTE_NOT_READY")&&
           smartMediaRouteRetryable("NATIVE_SOURCE_LIVE_CONTINUITY_UNAVAILABLE")&&
           !smartMediaRouteRetryable("Music file is missing"));
    std::puts("OUTPUT_ONLY_RESTORED_BROWSER_PLAYER_SOUNDPAD_DORMANT_JOIN_PASS");
}
int main(){
    verifyUnityWireDepthZeroAddedSamples();
    verifyBrowserLiveSourceJoin();
    verifyMediaDemandOnRestoredMixer();
    verifyArmedRackMovesPreserveIndependentSinks();
    verifyLatencyCheckObservation();
    verifyMultiSourceLiveFirstDownstream();
    verifyLiveFirstMainPhase();
    verifyIndependentDirectOutputPdc();
    verifyKeyControlMonitorPdc();
    verifyLiveRuntimeLatencyRetime();
    verifyWireAdditionWithPdc();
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
            // No WIRE to MAIN/MONITOR and no armed direct output. This lane
            // still participates in the shared direct-tap timeline.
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
        const int expected=10;
        const int expectedDirect=potentialOnly?19:10;
        const int expectedMonitor=independent?ownMonitorLatency:expected;
        assert(publisher.latencySamples(9,1)==expected);
        const auto summary=publisher.latencyPlanSummary(9,1);
        assert(summary.valid&&summary.hasMonitor&&summary.alignedSamples==expected);
        assert(summary.mainBeforeAlignment==10&&summary.monitorBeforeAlignment==ownMonitorLatency);
        assert(summary.monitorPolicy==request.monitorLatencyPolicy);
        assert(summary.monitorOutputSamples==expectedMonitor);
        assert(summary.monitorAlignmentPad()==expectedMonitor-ownMonitorLatency);
        assert(summary.monitorIndependentSaving()==expected-ownMonitorLatency);
        assert(summary.potentialDirectMaxSamples==expectedDirect);
        assert(summary.potentialDirectMaxChannel==(potentialOnly?ids[5]:r));
        assert(summary.potentialDirectMaxTies==1);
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
                const float expectedTap=elapsed<0?0.f:signal(block*16+i-expectedDirect)*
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
