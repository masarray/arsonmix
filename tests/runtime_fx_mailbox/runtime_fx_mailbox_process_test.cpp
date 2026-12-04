// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "RuntimeFxMailbox.h"
#include "DynamicNativeSessionPublisher.h"
#include "FxLifecyclePolicy.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <new>
#include <thread>
#include <string>
#include <limits>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
using Box=armix::vst::RuntimeFxMailbox<512>;
using Host=armix::vst::RuntimeFxHost<512>;
using namespace std::chrono_literals;

struct Shared final { Box box;std::atomic<std::uint32_t> release{0}; };
static void work(Shared& shared,const std::string& mode) {
    for(;;) {
        if(shared.box.tryProcess([&](float* l,float* r,std::uint32_t n,std::uint64_t token)->std::uint64_t{
            if(mode=="hang")for(;;)std::this_thread::sleep_for(1s);
            if(mode=="late")while(!shared.release.load(std::memory_order_acquire))
                std::this_thread::sleep_for(100us);
            const auto start=token?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
            for(std::uint32_t i=0;i<n;++i){l[i]*=2;r[i]*=3;}
            return token?static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count()):0;
        })) {
            if(mode=="late")for(;;)std::this_thread::sleep_for(1s);
        }else std::this_thread::sleep_for(100us);
    }
}

struct Child final {
    Shared* shared=nullptr;
    Box* box=nullptr;
#if defined(_WIN32)
    HANDLE mapping=nullptr,process=nullptr;
    Child(const char* mode) {
        static unsigned id=0;
        const auto name=std::string("Local\\ArSonMixMailboxTest-")+std::to_string(GetCurrentProcessId())+"-"+std::to_string(++id);
        mapping=CreateFileMappingA(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Shared),name.c_str());
        assert(mapping&&GetLastError()!=ERROR_ALREADY_EXISTS);
        auto* view=MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared));
        assert(view);shared=new(view) Shared;box=&shared->box;
        char exe[32768]{};const auto n=GetModuleFileNameA(nullptr,exe,sizeof(exe));
        assert(n>0&&n<sizeof(exe));
        auto cmd=std::string("\"")+exe+"\" --worker "+name+" "+mode;
        STARTUPINFOA si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
        assert(CreateProcessA(exe,cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi));
        process=pi.hProcess;CloseHandle(pi.hThread);
    }
    void killWorker(){assert(TerminateProcess(process,77));assert(WaitForSingleObject(process,5000)==WAIT_OBJECT_0);CloseHandle(process);process=nullptr;}
    ~Child(){if(process)killWorker();shared->~Shared();UnmapViewOfFile(shared);CloseHandle(mapping);}
#else
    pid_t pid=-1;
    Child(const char* mode) {
        auto* view=mmap(nullptr,sizeof(Shared),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
        assert(view!=MAP_FAILED);shared=new(view) Shared;box=&shared->box;
        pid=fork();assert(pid>=0);if(pid==0){work(*shared,mode);_exit(0);}
    }
    void killWorker(){assert(kill(pid,SIGKILL)==0);int status=0;assert(waitpid(pid,&status,0)==pid&&WIFSIGNALED(status));pid=-1;}
    ~Child(){if(pid>0)killWorker();shared->~Shared();assert(munmap(shared,sizeof(Shared))==0);}
#endif
};
static void await(Box& box,Box::State state) {
    const auto until=std::chrono::steady_clock::now()+5s;
    for(;;){
        for(auto& s:box.slots)if(s.state.load(std::memory_order_acquire)==state)return;
        assert(std::chrono::steady_clock::now()<until);
        std::this_thread::sleep_for(1ms);
    }
}
static void exact(const std::array<float,64>& v,float expected){for(float x:v)assert(x==expected);}
static void workerReceiptEpoch(){
    Box box;Host host(box,64,Host::Fallback::alignedDry);
    std::array<float,64> l{},r{};l.fill(.25f);r.fill(-.25f);
    const auto process=[](float* a,float* b,std::uint32_t n,std::uint64_t token)->std::uint64_t{
        for(std::uint32_t i=0;i<n;++i){a[i]*=2;b[i]*=2;}return token?12345:0;
    };
    assert(host.render(l.data(),r.data(),64,11).workerToken==0);
    assert(box.tryProcess(process));
    l.fill(.25f);r.fill(-.25f);auto wet=host.render(l.data(),r.data(),64,11);
    assert(wet.workerToken==11&&wet.workerNs==12345);exact(l,.5f);exact(r,-.5f);
    assert(box.tryProcess(process));
    l.fill(.25f);r.fill(-.25f);wet=host.render(l.data(),r.data(),64,12);
    assert(wet.result==Host::Result::wet&&wet.workerToken==0);
    assert(box.tryProcess(process));box.workerRevoked.store(1,std::memory_order_release);
    l.fill(.25f);r.fill(-.25f);auto fallback=host.render(l.data(),r.data(),64,12);
    assert(fallback.result==Host::Result::fallback&&fallback.workerToken==0);
    std::cout<<"WORKER_RECEIPT_EPOCH_PASS\n";
}

// Integrated graph + real child process. Deliberately control worker receipts
// outside the measured callback; this is a fault/PCM oracle, NOT device FAT.
static void integratedLiveMixer() {
    using namespace armix::mixer;
    using Clock=std::chrono::steady_clock;
    constexpr int blocks=1040,restartBlock=1024;
    constexpr std::uint64_t epoch=1978;
    for(const int q:{32,64,128,256,512}){
        Child hung("hang");
        std::unique_ptr<Child> replacement; // outlives graph/host
        struct Fx {
            Host host;
            ChannelId id;
            int calls=0;
            Host::Receipt receipt{Host::Result::priming,false};
            Fx(Box& box,int frames,ChannelId channel)
                :host(box,static_cast<std::uint32_t>(frames),Host::Fallback::alignedDry),id(channel){}
        };
        DynamicChannelRoster roster;
        std::array<ChannelEdit,4> create{};
        for(int i=0;i<4;++i){
            auto& e=create[i];e.kind=ChannelEdit::Kind::add;e.position=i;
            e.role=i<2?ChannelRole::input:i==2?ChannelRole::main:ChannelRole::monitor;
            e.format=ProcessingFormat::stereo;e.text=i==0?"Dry":i==1?"Worker":"Sink";
            e.connectMainOnCreate=false;
        }
        const auto made=roster.edit(0,create);assert(made.ok());
        const auto dry=made.createdIds[0],vendor=made.createdIds[1],main=made.createdIds[2],monitor=made.createdIds[3];
        const auto send=[](ChannelId from,ChannelId to){
            ChannelEdit e;e.kind=ChannelEdit::Kind::addSendReference;e.id=from;e.target=to;e.value=1.f;return e;
        };
        assert(roster.edit(1,std::array{send(dry,main),send(vendor,main),send(dry,monitor)}).ok());
        auto fx=std::make_shared<Fx>(*hung.box,q,vendor);
        DynamicNativeSessionPublisher pub{MainLatencyPolicy::independentChannels};
        DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=q;
        req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
        req.sources={{dry,0,1,true},{vendor,2,3,true}};
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=fx;plan.context=fx.get();plan.deviceEpoch=epoch;plan.graphRevision=1;
        plan.latency=+[](void* p,ChannelId id) noexcept {
            auto& f=*static_cast<Fx*>(p);return id==f.id?static_cast<int>(f.host.latencySamples()):0;
        };
        plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {
            auto& f=*static_cast<Fx*>(p);
            if(id==f.id){++f.calls;f.receipt=f.host.render(l,r,static_cast<std::uint32_t>(n));}
        };
        assert(pub.commit(roster,req,0,epoch,epoch,true,plan).ok());
        const auto summary=pub.latencyPlanSummary(epoch,1);
        assert(summary.valid&&summary.mainEarliestSamples==0&&summary.alignedSamples==q);
        assert(pub.setExternalOutput(epoch,1,vendor,2,3,8));
        assert(pub.setExternalOutput(epoch,1,dry,4,5,8));
        std::array<std::array<float,512>,4> in{};
        std::array<std::array<float,512>,8> out{};
        std::array<float,512> previousL{},previousR{};
        std::array<double,blocks> timings{};
        std::array<const float*,4> pins{};
        std::array<float*,8> outputs{};
        DynamicProgrammeBlock stream;stream.requested=dry;
        unsigned misses=0,wet=0,fallback=0,priming=0,restarts=0;
        int captureFade=0,monitorFade=0,externalFade=64,dryExternalFade=64;
        // No worker start, wait, kill, clock or graph preparation inside FX dispatch.
        const auto equal=[](float a,float b){assert(std::abs(a-b)<1.e-6f);};
        for(int block=0;block<blocks;++block){
            if(block==restartBlock){
                replacement=std::make_unique<Child>("gain");
                assert(fx->host.replaceFaultedMailbox(*replacement->box));
                hung.killWorker();++restarts;
            }
            const bool missing=block==2;
            for(int i=0;i<4;++i)pins[i]=in[i].data();
            for(int i=0;i<8;++i){outputs[i]=out[i].data();out[i].fill(-99.f);}
            if(missing){pins[3]=nullptr;outputs[3]=nullptr;outputs[7]=nullptr;
                captureFade=64;monitorFade=64;externalFade=64;}
            // Independent dry impulse at sample zero of EVERY callback:
            // it must never be delayed by the worker or by another sink.
            for(int i=0;i<q;++i){
                in[0][i]=i==0?.125f:.0625f;in[1][i]=i==0?-.125f:-.0625f;
                in[2][i]=.25f+static_cast<float>(block%4)/32.f;
                in[3][i]=-.125f;
            }
            if(block==5)in[2][q/2]=std::bit_cast<float>(0x7fc00000u);
            assert(stream.begin(epoch,q));
            std::uint64_t revision=0;
            const auto start=Clock::now();
            const bool ok=pub.render(epoch,pins.data(),4,outputs[0],outputs[1],q,false,
                [](ChannelId,float*,float*,int) noexcept{},
                missing?nullptr:outputs[6],missing?nullptr:outputs[7],{},{},{},
                outputs.data(),8,{},0,&revision,nullptr,missing,nullptr,0,stream.slice());
            const auto elapsed=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
            timings[block]=elapsed;if(elapsed>q*1000000./48000.)++misses;
            assert(ok&&revision==1&&fx->calls==block+1);
            assert(stream.append(0,q,epoch,revision)&&stream.finish(epoch));
            const auto wanted=block==0?Host::Result::priming:
                block>restartBlock?Host::Result::wet:Host::Result::fallback;
            assert(fx->receipt.result==wanted);
            if(wanted==Host::Result::wet)++wet;
            else if(wanted==Host::Result::fallback)++fallback;
            else ++priming;
            for(int i=0;i<q;++i){
                const float dl=in[0][i],dr=in[1][i];
                const float vl=previousL[i]*(wanted==Host::Result::wet?2.f:1.f);
                const float vr=previousR[i]*(wanted==Host::Result::wet?3.f:1.f);
                equal(out[0][i],dl+vl);equal(out[1][i],dr+vr);
                equal(stream.pcm()[0][i],dl);equal(stream.pcm()[1][i],dr);
                const float dryGain=dryExternalFade?static_cast<float>(65-dryExternalFade--)/64:1.f;
                equal(out[4][i],dl*dryGain);equal(out[5][i],dr*dryGain);
                if(missing){equal(out[2][i],0.f);equal(out[6][i],0.f);}
                else{
                    const float eg=externalFade?static_cast<float>(65-externalFade--)/64:1.f;
                    const float mg=monitorFade?static_cast<float>(65-monitorFade--)/64:1.f;
                    equal(out[2][i],vl*eg);equal(out[3][i],vr*eg);
                    equal(out[6][i],dl*mg);equal(out[7][i],dr*mg);
                }
                const float cg=missing?0.f:captureFade?static_cast<float>(65-captureFade--)/64:1.f;
                previousL[i]=(missing||(block==5&&i==q/2)?0.f:in[2][i])*cg;
                previousR[i]=missing?0.f:in[3][i]*cg;
            }
            if(missing)assert(pub.appliedExternalOutput(epoch,1,vendor).first==-1);
            if(!dryExternalFade)assert(pub.appliedExternalOutput(epoch,1,dry).first==4);
            if(block==0)await(*hung.box,Box::processing);
            if(block==1)assert(fx->host.fault()==Host::Fault::missedDeadline);
            if(block>=restartBlock)await(*replacement->box,Box::ready);
        }
        assert(priming==1&&restarts==1&&wet==blocks-restartBlock-1&&
               fallback==restartBlock&&fx->host.fault()==Host::Fault::none);
        std::sort(timings.begin(),timings.end());
        std::cout<<"INTEGRATED_LIVE_MIXER_PASS q="<<q<<" callbacks="<<blocks
                 <<" dry_samples=0 worker_samples="<<q<<" pcm_mismatches=0"
                 <<" priming="<<priming<<" fallback="<<fallback<<" wet="<<wet
                 <<" worker_replacements="<<restarts<<" p99_us="<<timings[(blocks*99+99)/100-1]
                 <<" max_us="<<timings.back()<<" synthetic_budget_overruns="<<misses<<"\n";
    }
}

int main(int argc,char** argv){
    workerReceiptEpoch();
    {
        armix::vst::RuntimeFxRecoveryBudget budget;
        for(unsigned i=0;i<budget.maxAttempts;++i)assert(budget.tryLaunch());
        assert(budget.exhausted());
        for(int i=0;i<1000;++i)assert(!budget.tryLaunch());
        budget.verifiedWet();assert(!budget.exhausted()&&budget.tryLaunch());
        // Flapping worker: even a valid wet receipt per generation cannot
        // erase the independent rolling launch limit. No wall-clock sleeps.
        using Budget=armix::vst::RuntimeFxRecoveryBudget;
        const Budget::Clock::time_point start{};
        Budget flapping;
        for(unsigned i=0;i<Budget::maxLaunchesPerWindow;++i){
            assert(flapping.tryLaunch(start+std::chrono::seconds(2*i)));
            flapping.verifiedWet();
        }
        auto migrated=flapping; // same logical insert after internal PDC migration
        assert(!migrated.tryLaunch(start+std::chrono::seconds(24)));
        assert(migrated.exhausted());
        migrated.verifiedWet();
        assert(!migrated.tryLaunch(start+std::chrono::hours(1)));
        Budget spaced=flapping;
        assert(spaced.tryLaunch(start+Budget::launchWindow));
        spaced.verifiedWet();
        assert(spaced.tryLaunch(start+Budget::launchWindow+std::chrono::seconds(2)));
        spaced.verifiedWet();
        assert(!spaced.tryLaunch(start+Budget::launchWindow+std::chrono::seconds(3)));
        assert(spaced.exhausted());
        Budget manualReplacement;
        assert(manualReplacement.tryLaunch(start));
        float l[]{0.f,0.25f},r[]{-0.f,std::numeric_limits<float>::denorm_min()};
        assert(armix::rt::finiteStereo(l,r,2));
        l[1]=std::bit_cast<float>(0x7fc00000u);
        assert(!armix::rt::finiteStereo(l,r,2));
        l[1]=0.f;r[0]=std::bit_cast<float>(0x7f800000u);
        assert(!armix::rt::finiteStereo(l,r,2));
        r[0]=std::bit_cast<float>(0xff800000u);
        assert(!armix::rt::finiteStereo(l,r,2));
    }
#if defined(_WIN32)
    if(argc==4&&std::string(argv[1])=="--worker") {
        auto mapping=OpenFileMappingA(FILE_MAP_ALL_ACCESS,FALSE,argv[2]);assert(mapping);
        auto* shared=static_cast<Shared*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));assert(shared);
        work(*shared,argv[3]);return 0;
    }
#else
    (void)argc;(void)argv;
#endif
    integratedLiveMixer();
    std::array<float,64> l{},r{};
    {
        // Two queued blocks are processed in source order. One missed
        // output deadline does not revoke a healthy stateful worker.
        Box box;Host host(box,64,Host::Fallback::alignedDry,0,Host::LatePolicy::preserveTimeline);
        const auto render=[&](float v){l.fill(v);r.fill(-v);return host.render(l.data(),r.data(),64);};
        assert(render(.125f).submitted);
        auto missed=render(.25f);assert(missed.result==Host::Result::fallback&&missed.submitted);
        exact(l,.125f);assert(host.fault()==Host::Fault::none);
        int order=0;
        const auto process=[&](float* a,float* b,std::uint32_t n){
            assert(a[0]==(order++==0?.125f:.25f));
            for(std::uint32_t i=0;i<n;++i){a[i]*=2;b[i]*=2;}
        };
        assert(box.tryProcess(process)&&box.tryProcess(process)&&order==2);
        assert(render(.375f).result==Host::Result::wet);exact(l,.5f);exact(r,-.5f);
        // A full backlog cannot preserve every future input. Revoke only
        // this timeline, never steal worker slots or return stale PCM.
        assert(render(.5f).submitted);exact(l,.375f);
        assert(!render(.625f).submitted);exact(l,.5f);
        assert(host.fault()==Host::Fault::missedDeadline);
        // The exact worker returns, parks before any further vendor entry,
        // and the same mailbox resumes. Dry history continues throughout.
        assert(!box.tryProcess(process));
        const auto oldTicket=box.resync.load();
        assert(box.resyncPhase()==Box::parked);
        auto resync=render(.75f);assert(resync.submitted&&host.fault()==Host::Fault::none);
        exact(l,.625f);assert(box.resyncPhase()==Box::synchronized);
        assert(box.tryProcess([](float* a,float* b,std::uint32_t n){for(std::uint32_t i=0;i<n;++i){a[i]*=2;b[i]*=2;}}));
        assert(render(.125f).result==Host::Result::wet);exact(l,1.5f);
        assert(render(.25f).submitted);assert(!render(.375f).submitted);
        assert(box.resyncPhase()==Box::parkRequested);
        const auto nextTicket=box.resync.load();
        assert(!box.failParkRequest(Box::withPhase(oldTicket,Box::parkRequested)));
        assert(box.resync.load()==nextTicket); // ABA watchdog cannot revoke a new gap
        assert(!box.tryProcess(process));assert(box.resyncPhase()==Box::parked);
        assert(render(.5f).submitted&&host.fault()==Host::Fault::none);exact(l,.375f);
        std::cout<<"TRANSIENT_LATE_RECEIPT_ORDERED_RECOVERY_AND_LOCAL_BACKLOG_PASS\n";
    }
    {
        // A vendor notification in the DSP call must never publish READY.
        // The following queued callback must not enter vendor code either.
        Box box;Host host(box,64,Host::Fallback::alignedDry);
        l.fill(.125f);r.fill(-.125f);
        assert(host.render(l.data(),r.data(),64).submitted);
        bool entered=false;
        assert(box.tryProcess([&](float* a,float* b,std::uint32_t n){
            entered=true;
            for(std::uint32_t i=0;i<n;++i){a[i]*=2.f;b[i]*=2.f;}
            box.latencyChanged.store(1,std::memory_order_release);
        }));
        assert(entered);
        assert(box.slots[0].state.load(std::memory_order_acquire)==Box::failed);
        l.fill(.25f);r.fill(-.25f);
        const auto result=host.render(l.data(),r.data(),64);
        assert(result.result==Host::Result::fallback&&!result.submitted);
        assert(host.fault()==Host::Fault::latencyChanged);
        exact(l,.125f);exact(r,-.125f);
        // Independently reproduce work queued just before revocation.
        Box queued;Host second(queued,64,Host::Fallback::silence);
        assert(second.render(l.data(),r.data(),64).submitted);
        queued.latencyChanged.store(1,std::memory_order_release);
        entered=false;
        assert(queued.tryProcess([&](float*,float*,std::uint32_t){entered=true;}));
        assert(!entered&&queued.slots[0].state.load(std::memory_order_acquire)==Box::failed);
        std::cout<<"VENDOR_LATENCY_REVOKED_GENERATION_NEVER_PUBLISHES_READY_PASS\n";
    }
    {
        Box box,fresh;Host host(box,64,Host::Fallback::alignedDry);
        l.fill(.125f);r.fill(-.125f);assert(host.render(l.data(),r.data(),64).submitted);
        assert(box.tryProcess([](float* a,float* b,std::uint32_t n){
            for(std::uint32_t i=0;i<n;++i){a[i]*=2;b[i]*=2;}
        }));
        box.latencyChanged.store(1,std::memory_order_release);
        l.fill(.25f);r.fill(-.25f);
        const auto result=host.render(l.data(),r.data(),64);
        assert(result.result==Host::Result::fallback&&!result.submitted);
        assert(host.fault()==Host::Fault::latencyChanged&&host.latencySamples()==64);
        exact(l,.125f);exact(r,-.125f); // stale ready wet receipt is revoked
        fresh.latencyChanged.store(1,std::memory_order_release);
        assert(!host.replaceFaultedMailbox(fresh));
        std::cout<<"VENDOR_LATENCY_REVOKES_WET_WITH_OLD_PDC_PASS\n";
    }
    {
        // A supervisor revocation while AUDIO is paused must reject
        // old READY, and a fresh mapping can be adopted on the FIRST
        // returning callback without resetting chronological dry history.
        Box old,fresh,dead;Host host(old,64,Host::Fallback::alignedDry);
        auto doublePcm=[](float* a,float* b,std::uint32_t n){
            for(std::uint32_t i=0;i<n;++i){a[i]*=2.f;b[i]*=2.f;}
        };
        l.fill(.125f);r.fill(-.125f);
        assert(host.render(l.data(),r.data(),64).submitted);
        assert(old.tryProcess(doublePcm));
        old.workerRevoked.store(1,std::memory_order_release);
        dead.workerRevoked.store(1,std::memory_order_release);
        assert(host.fault()==Host::Fault::none); // AUDIO has not observed it yet
        assert(!host.replaceFaultedMailbox(dead));
        assert(host.fault()==Host::Fault::workerFailure);
        assert(host.replaceFaultedMailbox(fresh));
        l.fill(.25f);r.fill(-.25f);
        assert(host.render(l.data(),r.data(),64).submitted);
        exact(l,.125f);exact(r,-.125f); // not old READY gain=.25
        assert(fresh.tryProcess(doublePcm));
        l.fill(.375f);r.fill(-.375f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::wet);
        exact(l,.5f);exact(r,-.5f);
        // A worker revoked during DSP cannot publish a successful receipt.
        assert(fresh.tryProcess([&](float*,float*,std::uint32_t){
            fresh.workerRevoked.store(1,std::memory_order_release);
        }));
        l.fill(.5f);r.fill(-.5f);
        const auto result=host.render(l.data(),r.data(),64);
        assert(result.result==Host::Result::fallback&&!result.submitted);
        assert(host.fault()==Host::Fault::workerFailure);
        exact(l,.375f);exact(r,-.375f);
        std::cout<<"SUPERVISOR_REVOKES_READY_AND_PREWARMS_WITHOUT_AUDIO_PASS\n";
    }
    {
        // Different callback partitions must produce sample-identical PCM
        // with one constant prepared PDC, including vendor latency and
        // aligned dry during a held worker and a subsequent replacement.
        using Adapter=armix::vst::RuntimeFxQuantumAdapter<64>;
        constexpr std::uint32_t q=64,delay=96,total=2*q+delay;
        Box box,fresh;
        Host host(box,q,Host::Fallback::alignedDry,delay);
        Adapter adapter(q);
        assert(Adapter::preparedLatency(q,delay)==total);
        assert(Adapter::preparedLatency(q,Host::maxTotalLatency)==0);
        armix::dsp::StereoLatencyDelay vendor,replacement;
        assert(vendor.prepare(delay)&&replacement.prepare(delay));
        std::uint32_t absolute=0,completed=0;
        bool failWorker=false,replaced=false;
        const std::array<std::uint32_t,9> periods{1,63,7,31,64,3,5,17,43};
        for(unsigned callback=0;callback<220;++callback){
            const auto frames=periods[callback%periods.size()];
            for(unsigned i=0;i<frames;++i){l[i]=static_cast<float>(absolute+i+1);r[i]=-l[i];}
            assert(adapter.render(l.data(),r.data(),frames,[&](float* a,float* b) noexcept {
                ++completed;
                const auto receipt=host.render(a,b,q);
                // Fixture consumes outside vendor IPC; deliberately retain
                // one outstanding block to force the real host fallback.
                if(completed==9)failWorker=true;
                if(completed==15){
                    assert(host.fault()==Host::Fault::missedDeadline);
                    assert(host.replaceFaultedMailbox(fresh,delay));
                    replaced=true;failWorker=false;
                    // First new submission is at the following boundary.
                    return;
                }
                if(!failWorker&&receipt.submitted){
                    auto& target=replaced?fresh:box;
                    auto& line=replaced?replacement:vendor;
                    assert(target.tryProcess([&](float* x,float* y,std::uint32_t n){
                        for(unsigned i=0;i<n;++i)line.process(x[i],y[i]);
                    }));
                }
            }));
            for(unsigned i=0;i<frames;++i){
                const auto expected=absolute+i<total?0.f:static_cast<float>(absolute+i-total+1);
                assert(l[i]==expected&&r[i]==-expected);
            }
            absolute+=frames;
        }
        assert(replaced&&host.fault()==Host::Fault::none);
        assert(adapter.render(l.data(),r.data(),0,[](float*,float*) noexcept {assert(false);}));
        Adapter smaller(16);
        assert(!smaller.render(l.data(),r.data(),17,[](float*,float*) noexcept {assert(false);}));
        std::cout<<"VARIABLE_CALLBACK_CONSTANT_PDC_AND_RECOVERY_PASS\n";
    }
    {
        // Production serial policy starts from the same silence-policy
        // proxy as a wet-only return, then prepares its dry path on CONTROL.
        // An unsupported callback must not replay old dry vendor history.
        Box box;
        Host host(box,64,Host::Fallback::silence,96);
        host.prepareAlignedDry();
        for(int b=0;b<5;++b){
            l.fill(.5f);r.fill(-.5f);
            (void)host.render(l.data(),r.data(),64);
        }
        exact(l,.5f);exact(r,-.5f);
        assert(host.interruptTimeline());
        for(std::uint32_t b=0;b<4;++b){
            l.fill(.25f);r.fill(-.25f);
            const auto receipt=host.render(l.data(),r.data(),64);
            assert(!receipt.submitted);
            for(std::uint32_t i=0;i<64;++i){
                const auto expected=b*64+i<160?0.f:.25f;
                assert(l[i]==expected&&r[i]==-expected);
            }
        }
        assert(host.fault()==Host::Fault::interruptedQuantum);
        std::cout<<"SERIAL_ALIGNED_DRY_REFILLS_WITHOUT_STALE_PCM_PASS\n";
    }
    {
        Child child("gain");Host host(*child.box,64,Host::Fallback::alignedDry);
        assert(host.latencySamples()==64);l.fill(.125f);r.fill(-.125f);
        assert(host.render(l.data(),r.data(),64,41).result==Host::Result::priming);exact(l,0);exact(r,0);
        await(*child.box,Box::ready);l.fill(.25f);r.fill(-.25f);
        const auto measured=host.render(l.data(),r.data(),64,41);
        assert(measured.result==Host::Result::wet&&measured.workerToken==41);exact(l,.25f);exact(r,-.375f);
        std::cout<<"WORKER_REAL_PROCESS_RECEIPT_PASS ns="<<measured.workerNs<<"\n";
        await(*child.box,Box::ready);l.fill(.5f);r.fill(-.5f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::wet);exact(l,.5f);exact(r,-.75f);
        child.killWorker();
        // First block may already be ready at death; all later blocks must
        // remain aligned, never replay stale output and never wait on a PID.
        l.fill(.75f);r.fill(-.75f);(void)host.render(l.data(),r.data(),64);
        l.fill(.875f);r.fill(-.875f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);exact(l,.75f);exact(r,-.75f);
    }
    {
        Child child("hang");Host host(*child.box,64,Host::Fallback::alignedDry);
        l.fill(.25f);r.fill(-.25f);host.render(l.data(),r.data(),64);await(*child.box,Box::processing);
        const auto start=std::chrono::steady_clock::now();float prev=.25f;
        for(int i=0;i<10000;++i){float next=(i&1)?.125f:.5f;l.fill(next);r.fill(-next);
            const auto receipt=host.render(l.data(),r.data(),64);
            assert(receipt.result==Host::Result::fallback&&!receipt.submitted);exact(l,prev);exact(r,-prev);prev=next;}
        assert(host.fault()==Host::Fault::missedDeadline);
        // A permanent vendor hang cannot stall the live graph. External test
        // timeout is the actual fail-safe; this bound catches gross regressions.
        assert(std::chrono::steady_clock::now()-start<5s);
        await(*child.box,Box::processing);child.killWorker();
        l.fill(.75f);r.fill(-.75f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);exact(l,prev);exact(r,-prev);
    }
    {
        Child child("late");Host host(*child.box,64,Host::Fallback::alignedDry);
        l.fill(.125f);r.fill(-.125f);host.render(l.data(),r.data(),64);await(*child.box,Box::processing);
        l.fill(.25f);r.fill(-.25f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);exact(l,.125f);exact(r,-.125f);
        l.fill(.5f);r.fill(-.5f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);exact(l,.25f);exact(r,-.25f);
        child.shared->release.store(1,std::memory_order_release);await(*child.box,Box::ready);
        l.fill(.75f);r.fill(-.75f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);exact(l,.5f);exact(r,-.5f);
        assert(host.fault()==Host::Fault::missedDeadline);
        // Fresh worker, same dry timeline. The late old receipt stays revoked.
        Child fresh("gain");
        assert(!host.replaceFaultedMailbox(*child.box));
        assert(host.replaceFaultedMailbox(*fresh.box));
        l.fill(.125f);r.fill(-.125f);
        const auto recovery=host.render(l.data(),r.data(),64);
        assert(recovery.result==Host::Result::fallback&&recovery.submitted);
        exact(l,.75f);exact(r,-.75f);
        await(*fresh.box,Box::ready);
        l.fill(.25f);r.fill(-.25f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::wet);
        exact(l,.25f);exact(r,-.375f);
        assert(host.fault()==Host::Fault::none);
    }
    {
        Box box;Host host(box,64,Host::Fallback::silence);
        l.fill(.25f);r.fill(-.25f);host.render(l.data(),r.data(),64);
        assert(box.tryProcess([](float*,float*,std::uint32_t){throw 1;}));
        l.fill(.5f);r.fill(-.5f);assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);exact(l,0);exact(r,0);
        assert(host.fault()==Host::Fault::workerFailure);
        // Wrong block quantum latches reprepare. No old receipt or old state
        // may be reused, even when the original period comes back.
        assert(host.render(l.data(),r.data(),32).result==Host::Result::reprepareRequired);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::reprepareRequired);
    }
    {
        Box box;Host host(box,64,Host::Fallback::alignedDry);
        l.fill(.125f);r.fill(-.125f);host.render(l.data(),r.data(),64);
        assert(box.tryProcess([](float* l,float*,std::uint32_t){l[0]=std::numeric_limits<float>::quiet_NaN();}));
        l.fill(.25f);r.fill(-.25f);
        const auto result=host.render(l.data(),r.data(),64);
        assert(result.result==Host::Result::fallback&&!result.submitted);
        assert(host.fault()==Host::Fault::invalidPcm);exact(l,.125f);exact(r,-.125f);
    }
    {
        // Non-block-multiple vendor latency. The parent dry delay remains
        // sample-exact through permanent failure and replacement warmup.
        constexpr std::uint32_t quantum=64,vendorLatency=96,total=160;
        Box first,fresh;
        Host host(first,quantum,Host::Fallback::alignedDry,vendorLatency);
        assert(host.latencySamples()==total);
        armix::dsp::StereoLatencyDelay vendor, replacement;
        assert(vendor.prepare(vendorLatency)&&replacement.prepare(vendorLatency));
        std::uint32_t offset=0;
        const auto render=[&]{
            for(std::uint32_t i=0;i<quantum;++i){l[i]=static_cast<float>(offset+i+1);r[i]=-l[i];}
            const auto receipt=host.render(l.data(),r.data(),quantum);
            for(std::uint32_t i=0;i<quantum;++i){
                const auto expected=offset+i<total?0.f:static_cast<float>(offset+i-total+1);
                assert(l[i]==expected&&r[i]==-expected);
            }
            offset+=quantum;return receipt;
        };
        const auto process=[&](Box& box,armix::dsp::StereoLatencyDelay& delay){
            assert(box.tryProcess([&](float* left,float* right,std::uint32_t n){
                for(std::uint32_t i=0;i<n;++i)delay.process(left[i],right[i]);
            }));
        };
        assert(render().result==Host::Result::priming);process(first,vendor);
        assert(render().result==Host::Result::fallback);process(first,vendor);
        assert(render().result==Host::Result::fallback);process(first,vendor);
        assert(render().result==Host::Result::wet);process(first,vendor);
        assert(render().result==Host::Result::wet); // submitted block never returns
        assert(render().result==Host::Result::fallback);
        assert(host.fault()==Host::Fault::missedDeadline);
        assert(!host.replaceFaultedMailbox(fresh,vendorLatency+1));
        assert(host.replaceFaultedMailbox(fresh,vendorLatency));
        assert(render().result==Host::Result::fallback);process(fresh,replacement);
        assert(render().result==Host::Result::fallback);process(fresh,replacement);
        assert(render().result==Host::Result::fallback);process(fresh,replacement);
        assert(render().result==Host::Result::wet);
        assert(host.fault()==Host::Fault::none);
        assert(Host::preparedLatency(quantum,Host::maxTotalLatency)==0);
        assert(Host::preparedLatency(0,vendorLatency)==0);
    }
    {
        // Silence-policy hosts must never retain unused 4*MaxFrames floats.
        // Use changing, nonuniform stereo input to prove submission precedes
        // copying the previous wet receipt into the caller's PCM.
        static_assert(sizeof(armix::vst::RuntimeFxHost<8192>)<1024);
        Box box,fresh;Host host(box,64,Host::Fallback::silence);
        for(int block=0;block<1024;++block){
            for(int i=0;i<64;++i){l[i]=static_cast<float>(block*64+i+1);r[i]=-l[i]-.5f;}
            const auto receipt=host.render(l.data(),r.data(),64);
            assert(receipt.submitted&&receipt.result==(block==0?Host::Result::priming:Host::Result::wet));
            for(int i=0;i<64;++i){
                const float expected=static_cast<float>((block-1)*64+i+1);
                assert(l[i]==(block==0?0.f:2.f*expected));
                assert(r[i]==(block==0?0.f:3.f*(-expected-.5f)));
            }
            assert(box.tryProcess([&](float* a,float* b,std::uint32_t n){
                for(std::uint32_t i=0;i<n;++i){
                    assert(a[i]==static_cast<float>(block*64+i+1));
                    assert(b[i]==-a[i]-.5f);
                    a[i]*=2.f;b[i]*=3.f;
                }
            }));
        }
        l.fill(.125f);r.fill(-.125f);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::wet);
        assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);
        exact(l,0);exact(r,0);
        assert(host.replaceFaultedMailbox(fresh));
        l.fill(.25f);r.fill(-.25f);
        assert(host.render(l.data(),r.data(),64).submitted);
        exact(l,0);exact(r,0);
        assert(fresh.tryProcess([](float* a,float* b,std::uint32_t n){
            for(std::uint32_t i=0;i<n;++i){a[i]*=2.f;b[i]*=3.f;}
        }));
        assert(host.render(l.data(),r.data(),64).result==Host::Result::wet);
        exact(l,.5f);exact(r,-.75f);
        std::cout<<"SILENCE_POLICY_DIRECT_PCM_NO_DRY_HISTORY_PASS\n";
    }
    std::cout<<"RUNTIME_FX_MAILBOX_REAL_PROCESS_HANG_CRASH_RESTART_PASS\n";
}
