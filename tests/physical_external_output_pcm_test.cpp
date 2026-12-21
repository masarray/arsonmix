// SPDX-License-Identifier: AGPL-3.0-only
#if defined(NDEBUG)
#undef NDEBUG
#endif
// O1: deterministic buffer-level proof. This does not certify physical FAT.
#include "../engine/device/PreparedExtOutputBank.h"
#include "../engine/device/AdaptiveClockBridge.h"
#include "../engine/device/ClockBridgeSizing.h"
#include "../engine/lms/LiveSpeakerOutputStage.h"
#include "../engine/lms/OfflineSpeakerEditor.h"
#include "../engine/core/BusPatchEnvelope.h"
#include "../engine/core/FxMoveRamp.h"
#include "../engine/core/DynamicNativeSessionPublisher.h"
#include "../engine/core/DiscardClockCadence.h"
#include "../engine/core/PrimaryRenderClock.h"
#include "../engine/core/DiscardRenderWorker.h"
#include "../engine/audio_editor/RecordingFileSink.h"
#include "../engine/core/LiveOutputRouteGate.h"
#include "../engine/core/NativeOutputTransition.h"
#include "../engine/device/LogicalOutputRegistry.h"
#include "../engine/device/ApplicationPcmIngress.h"
#include "../src/NativeOutputBusPatch.h"
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <thread>
using namespace armix::mixer;

static bool near(float a,float b,float eps=0.0001f) {
    return std::abs(a-b)<eps;
}
static ChannelEdit add(std::size_t position,ChannelRole role,const char* name) {
    ChannelEdit e;e.kind=ChannelEdit::Kind::add;
    e.position=position;e.role=role;e.format=ProcessingFormat::stereo;
    e.text=name;return e;
}
static ChannelEdit out(ChannelId from,ChannelId to) {
    ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;
    e.id=from;e.target=to;return e;
}
struct Harness {
    static constexpr int frames=64;
    DynamicNativeSessionPublisher publisher;
    DynamicChannelRoster roster;
    DynamicGraphRequest request;
    ChannelId voice{},music{},busA{},busB{},main{},monitor{};
    std::array<std::array<float,frames>,4> input{};
    std::array<std::array<float,frames>,8> output{};
    std::array<const float*,4> inputPointers{};
    std::array<float*,8> outputPointers{};
    int callsA=0,callsB=0;
    armix::dsp::FxMoveChannelRamp* voiceMove=nullptr;
    std::uint64_t epoch=9157,revision=1;

    Harness(bool sourceOnly=false,bool withSources=true,bool withMonitor=false,
            MainLatencyPolicy timing=MainLatencyPolicy::aligned):publisher(timing) {
        const std::array<ChannelEdit,5> create{
            add(0,ChannelRole::input,"VOICE"),
            add(1,ChannelRole::input,"MUSIC"),
            add(2,ChannelRole::group,"BUS A"),
            add(3,ChannelRole::group,"BUS B"),
            add(4,ChannelRole::main,"MAIN")
        };
        auto result=roster.edit(0,create);
        assert(result.ok()&&result.createdIds.size()==5);
        voice=result.createdIds[0];music=result.createdIds[1];
        busA=result.createdIds[2];busB=result.createdIds[3];
        main=result.createdIds[4];
        if(!sourceOnly) {
            const std::array<ChannelEdit,4> links{
                out(voice,busA),out(music,busB),
                out(busA,main),out(busB,main)
            };
            result=roster.edit(1,links);assert(result.ok());
        }
        if(withMonitor) {
            const auto made=roster.edit(roster.revision(),
                std::array{add(5,ChannelRole::monitor,"MONITOR")});
            assert(made.ok());
            monitor=made.createdIds[0];
            ChannelEdit send;send.kind=ChannelEdit::Kind::addSendReference;
            send.id=busB;send.target=monitor;send.value=1.f;
            assert(roster.edit(roster.revision(),std::array{send}).ok());
        }
        request.physicalInputs=4;request.maxFrames=frames;
        if(withSources)request.sources={{voice,0,1,true},{music,2,3,true}};
        for(int s=0;s<frames;++s){
            input[0][s]=.25f;input[1][s]=.10f;
            input[2][s]=.07f;input[3][s]=.04f;
        }
        for(int i=0;i<4;++i)inputPointers[i]=input[i].data();
        for(int i=0;i<8;++i)outputPointers[i]=output[i].data();
        const auto report=publisher.commit(roster,request,0,epoch,epoch,true);
        assert(report.ok()&&report.revision==1);
    }
    bool render(int activePorts=8,DynamicProgrammeTap* programme=nullptr,int quantum=frames,bool missingMonitor=false,
                std::span<const DynamicPlayerPcmBlock> virtualSources={},ChannelPostFaderTap endpointTap={}) {
        auto fx=[this](ChannelId id,float* l,float* r,int n) noexcept {
            // Native insert once per BLOCK, even with MAIN+EXTERNAL fan-out.
            if(id==voice&&voiceMove)voiceMove->apply(l,r,n);
            if(id==busA) {
                ++callsA;
                for(int f=0;f<n;++f){l[f]*=2.f;r[f]*=2.f;}
            }
            if(id==busB) {
                ++callsB;
                for(int f=0;f<n;++f){l[f]*=3.f;r[f]*=3.f;}
            }
        };
        return publisher.render(epoch,inputPointers.data(),4,
            output[0].data(),output[1].data(),quantum,false,fx,
            monitor.value&&!missingMonitor?output[6].data():nullptr,
            monitor.value&&!missingMonitor?output[7].data():nullptr,{},{},virtualSources,
            outputPointers.data(),activePorts,{},0,nullptr,nullptr,missingMonitor,nullptr,0,programme,nullptr,nullptr,endpointTap);
    }
};
static void verifyAuxExtLimiterIsolatedAndZeroLookahead() {
    Harness h(false,true,true), baseline(false,true,true);
    for(auto* route:{&h,&baseline}) {
        assert(route->publisher.setExternalOutput(route->epoch,1,route->busA,2,3,8));
        assert(route->publisher.setExternalOutput(route->epoch,1,route->busB,4,5,8));
    }
    assert(!h.publisher.setAuxOutputLimiter(h.epoch,1,h.main,true));
    assert(!h.publisher.setAuxOutputLimiter(h.epoch,1,h.voice,true));
    assert(!h.publisher.setAuxOutputLimiter(h.epoch-1,1,h.busA,true));
    assert(h.publisher.setAuxOutputLimiter(h.epoch,1,h.busA,true));
    assert(h.roster.rememberLiveAuxOutputLimiter(h.busA,true));
    DynamicProgrammeTap beforeLimit;beforeLimit.requested=h.busA;
    struct Sink {std::array<float,Harness::frames> l{},r{};std::uint64_t id=0;} sink;
    sink.id=h.busA.value;
    const auto consume=[](void* raw,std::uint64_t id,const float* l,const float* r,int frames) noexcept {
        auto& target=*static_cast<Sink*>(raw);
        if(id!=target.id)return;
        std::copy_n(l,frames,target.l.data());std::copy_n(r,frames,target.r.data());
    };
    // The first quiet impulse retains its index and amplitude. The last
    // hot sample is limited immediately, with the stereo ratio preserved.
    bool foundImpulse=false;
    for(auto* route:{&h,&baseline}) {
        route->input[0].fill(0.f);route->input[1].fill(0.f);
        route->input[0][17]=.25f;route->input[1][17]=.125f;
        route->input[0][63]=1.5f;route->input[1][63]=.75f;
    }
    assert(h.render(8,&beforeLimit,Harness::frames,false,{},ChannelPostFaderTap{&sink,consume}));
    assert(baseline.render());
    for(int pin:{0,1,4,5,6,7})assert(h.output[pin]==baseline.output[pin]);
    for(int i=0;i<Harness::frames;++i){
        assert(std::abs(h.output[2][i])<=.794329f&&std::abs(h.output[3][i])<=.794329f);
        assert(sink.l[i]==0.f&&sink.r[i]==0.f); // ASIO owns this AUX, so no duplicate WASAPI send
    }
    Harness worker(false,true,true);
    worker.input=h.input;
    assert(worker.publisher.setAuxOutputLimiter(worker.epoch,1,worker.busA,true));
    assert(worker.render(8,nullptr,Harness::frames,false,{},ChannelPostFaderTap{&sink,consume}));
    for(int i=0;i<Harness::frames;++i){
        assert(std::abs(sink.l[i])<=.794329f&&std::abs(sink.r[i])<=.794329f);
        assert(near(sink.l[i]*.5f,sink.r[i]));
        if(sink.l[i]!=0.f&&!foundImpulse){
            assert(i==17&&near(sink.l[i],.5f));foundImpulse=true;
        }
    }
    assert(foundImpulse&&near(sink.l[63],.7943282f));
    assert(near(h.output[2][63],.7943282f)&&near(h.output[3][63],.3971641f));
    assert(beforeLimit.state()==DynamicProgrammeTap::State::rendered);
    assert(near(beforeLimit.left()[63],3.f)&&near(beforeLimit.right()[63],1.5f));
    assert(h.callsA==1&&h.callsB==1);
    // A fresh publisher (same logical Show, different graph boot) restores
    // the setting from its roster. Old Shows are bypassed by default.
    DynamicNativeSessionPublisher fresh;
    const auto restore=fresh.commit(h.roster,h.request,0,h.epoch,h.epoch,true);
    assert(restore.ok()&&fresh.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    std::array<std::array<float,Harness::frames>,6> freshOut{};
    std::array<float*,6> freshPins{freshOut[0].data(),freshOut[1].data(),freshOut[2].data(),freshOut[3].data(),
        freshOut[4].data(),freshOut[5].data()};
    const auto noFx=[](ChannelId,float*,float*,int) noexcept {};
    assert(fresh.render(h.epoch,h.inputPointers.data(),4,freshPins[0],freshPins[1],Harness::frames,
        false,noFx,freshPins[4],freshPins[5],{},{},{},freshPins.data(),6));
    assert(near(freshOut[2][63],.7943282f)&&near(freshOut[3][63],.3971641f));
    assert(h.publisher.setAuxOutputLimiter(h.epoch,1,h.busA,false));
    assert(h.render()&&baseline.render());
    assert(h.output[0]==baseline.output[0]&&near(h.output[2][63],3.f));
    assert(h.render()&&baseline.render());
    for (int i=0;i<8;++i)assert(h.output[i]==baseline.output[i]);
    std::puts("AUX_EXT_LIMITER_ISOLATION_ZERO_LOOKAHEAD_BYPASS_PASS");
}
static void verifyDisconnectedZeroDelayTapThenWake() {
    Harness h;
    for(int i=0;i<32;++i){
        assert(h.render());assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==-1);
        assert(near(h.output[2][63],0.f)&&near(h.output[3][63],0.f));
        assert(near(h.output[0][63],.71f));
    }
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.render()&&h.callsA==33&&h.callsB==33);
    assert(near(h.output[2][63],.50f)&&near(h.output[3][63],.20f));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,-1,-1,8));
    assert(h.render()&&h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==-1);
    assert(near(h.output[2][63],0.f));
}
static void verifyIndependentBusPcmAndOncePerFx() {
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    assert(h.render());
    assert(h.callsA==1&&h.callsB==1);
    assert(near(h.output[2][63],.50f));
    assert(near(h.output[3][63],.20f));
    assert(near(h.output[4][63],.21f));
    assert(near(h.output[5][63],.12f));
    assert(near(h.output[0][63],.71f));
    assert(near(h.output[1][63],.32f));
    assert(near(h.output[6][63],0.f)&&near(h.output[7][63],0.f));
    const auto assigned=h.publisher.externalOutput(h.epoch,1,h.busA);
    assert(assigned.first==2&&assigned.second==3);
    // Invalid changes reject atomically, keeping accepted PCM unchanged.
    assert(!h.publisher.setExternalOutput(h.epoch-1,1,h.busA,6,7,8));
    assert(!h.publisher.setExternalOutput(h.epoch,2,h.busA,6,7,8));
    assert(!h.publisher.setExternalOutput(h.epoch,1,h.busA,7,8,8));
    assert(!h.publisher.setExternalOutput(h.epoch,1,h.busA,4,4,8));
    assert(!h.publisher.setExternalOutput(h.epoch,1,ChannelId{999},6,7,8));
    assert(h.render());
    assert(h.callsA==2&&h.callsB==2);
    assert(near(h.output[2][63],.50f));
}
static void verifyAtomicExternalTargetBatch(){
    Harness h;
    using T=DynamicNativeSessionPublisher::InitialExternalTarget;
    const std::array<T,2> a{{{h.busA,2,3},{h.busB,2,3}}};
    const std::array<T,2> b{{{h.busA,4,5},{h.busB,4,5}}};
    assert(h.publisher.setExternalOutputs(h.epoch,1,a,8));
    assert(h.render()&&near(h.output[2].back(),.71f)&&near(h.output[4].back(),0.f));
    auto invalid=b;invalid[1].channel=h.main;
    assert(!h.publisher.setExternalOutputs(h.epoch,1,invalid,8));
    invalid=b;invalid[1].channel=h.busA;
    assert(!h.publisher.setExternalOutputs(h.epoch,1,invalid,8));
    assert(!h.publisher.setExternalOutputs(h.epoch-1,1,b,8));
    assert(!h.publisher.setExternalOutputs(h.epoch,2,b,8));
    assert(h.publisher.externalOutput(h.epoch,1,h.busA)==std::make_pair(2,3));
    assert(h.publisher.externalOutput(h.epoch,1,h.busB)==std::make_pair(2,3));
    assert(h.publisher.setExternalOutputs(h.epoch,1,b,8));
    assert(h.render()&&near(h.output[2].back(),0.f)&&near(h.output[4].back(),.71f));
    // A real concurrent single CONTROL writer and AUDIO reader. At the end
    // of each 64-frame block both fades have settled to one complete batch.
    std::thread writer([&]{
        for(int i=0;i<4000;++i)assert(h.publisher.setExternalOutputs(h.epoch,1,(i&1)?b:a,8));
    });
    for(int i=0;i<2000;++i){
        assert(h.render());
        const auto x=h.output[2].back(),y=h.output[4].back();
        assert((near(x,.71f)&&near(y,0.f))||(near(x,0.f)&&near(y,.71f)));
        assert(near(h.output[0].back(),.71f)&&near(h.output[1].back(),.32f));
    }
    writer.join();
    assert(h.render()&&near(h.output[4].back(),.71f));
    const std::array<T,2> none{{{h.busA,-1,-1},{h.busB,-1,-1}}};
    assert(h.publisher.setExternalOutputs(h.epoch,1,none,8));
    assert(h.render()&&near(h.output[4].back(),0.f)&&near(h.output[0].back(),.71f));
    std::puts("COHERENT_EXTERNAL_TARGET_BATCH_PCM_PASS");
}
static void verifyLiveUnassignKeepsOtherTracksSampleExact() {
    for(const auto timing:{MainLatencyPolicy::aligned,MainLatencyPolicy::independentChannels}) {
        Harness h(false,true,true,timing);
        // Shared capture with another strip: removing one subscriber must
        // neither retire the sibling nor regroup its live latency timeline.
        assert(h.publisher.setPhysicalSource(h.epoch,1,h.music,0,1,true));
        assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
        assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
        assert(h.render()&&h.render());
        const auto baseline=h.output;
        const auto* routing=h.publisher.acceptedRouting(h.epoch,1);
        const auto latency=h.publisher.latencySamples(h.epoch,1);
        assert(routing);
        assert(!h.publisher.setPhysicalSource(h.epoch-1,1,h.voice,-1,-1,false));
        assert(!h.publisher.setPhysicalSource(h.epoch,1,h.voice,-1,0,false));
        assert(!h.publisher.setPhysicalSource(h.epoch,1,h.voice,-1,-1,true));
        assert(!h.publisher.setPhysicalSource(h.epoch,1,h.busA,-1,-1,false));
        std::uint64_t detached=0,again=0;
        assert(h.publisher.setPhysicalSource(h.epoch,1,h.voice,-1,-1,false,&detached));
        assert(detached&&h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==0);
        assert(h.render(8,nullptr,32));
        assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==0);
        for(int frame=0;frame<32;++frame){
            assert(near(h.output[2][frame],baseline[2][frame]*(1.f-(frame+1)/64.f)));
            for(int bus:{4,5,6,7})assert(h.output[bus][frame]==baseline[bus][frame]);
        }
        assert(h.render(8,nullptr,32));
        assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==detached);
        assert(h.render());
        for(int frame=0;frame<64;++frame){
            assert(h.output[2][frame]==0.f&&h.output[3][frame]==0.f);
            for(int bus:{4,5,6,7})assert(h.output[bus][frame]==baseline[bus][frame]);
            assert(near(h.output[0][frame],baseline[4][frame]));
        }
        assert(h.publisher.setPhysicalSource(h.epoch,1,h.voice,0,1,true,&again));
        assert(again>detached&&h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==0);
        assert(h.render()&&h.render());
        assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==again);
        assert(h.output==baseline);
        assert(h.publisher.acceptedRouting(h.epoch,1)==routing&&h.publisher.latencySamples(h.epoch,1)==latency);
    }
    std::puts("LIVE_PHYSICAL_UNASSIGN_REASSIGN_PRESERVES_TRACK_MIX_PDC_PASS");
}
static void verifyCoherentPhysicalSourceBatch() {
    Harness h;
    const std::array<DynamicSourcePatch,2> original{{{h.voice,0,1,true},{h.music,2,3,true}}};
    const std::array<DynamicSourcePatch,2> shared{{{h.voice,2,3,true},{h.music,2,3,true}}};
    assert(h.render());
    auto invalid=shared;
    invalid[1].inputR=4;
    assert(!h.publisher.setPhysicalSources(h.epoch,1,invalid));
    invalid=shared;
    invalid[1].id=h.voice;
    assert(!h.publisher.setPhysicalSources(h.epoch,1,invalid));
    assert(!h.publisher.setPhysicalSources(h.epoch-1,1,shared));
    assert(!h.publisher.setPhysicalSources(h.epoch,2,shared));
    assert(h.publisher.requestedPhysicalSourceTicket(h.epoch,1,h.voice)==0);

    auto swapped=shared;
    swapped[1]=original[0];
    swapped[1].id=h.music;
    assert(h.publisher.setPhysicalSources(h.epoch,1,swapped));
    const auto ticket=h.publisher.requestedPhysicalSourceTicket(h.epoch,1,h.voice);
    assert(ticket!=0&&h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==0);
    DynamicProgrammeTap stream;
    stream.requested=h.busA;
    assert(h.render(8,&stream));
    assert(stream.state()==DynamicProgrammeTap::State::rendered);
    for(int i=0;i<Harness::frames;++i){
        const float amount=static_cast<float>(i+1)/Harness::frames;
        assert(near(h.output[0][i],.71f+(.89f-.71f)*amount));
        assert(near(h.output[1][i],.32f+(.38f-.32f)*amount));
        assert(near(stream.left()[i],.50f+(.14f-.50f)*amount));
    }
    assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==ticket);
    assert(h.publisher.setPhysicalSources(h.epoch,1,swapped));
    assert(h.publisher.requestedPhysicalSourceTicket(h.epoch,1,h.voice)==ticket);

    // No half-published pair may reach MAIN or the independent programme tap
    // even when CONTROL overtakes multiple render blocks.
    std::thread writer([&]{
        for(int i=0;i<8000;++i)
            assert(h.publisher.setPhysicalSources(h.epoch,1,(i&1)?swapped:original));
    });
    for(int i=0;i<4000;++i){
        assert(h.render(8,&stream));
        const float main=h.output[0].back();
        assert((near(main,.71f)&&near(stream.left().back(),.50f))||
               (near(main,.89f)&&near(stream.left().back(),.14f)));
    }
    writer.join();
    assert(h.callsA==4002&&h.callsB==4002);
    assert(h.publisher.setPhysicalSources(h.epoch,1,shared));
    assert(h.render(8,&stream)&&near(h.output[0].back(),.35f)&&near(stream.left().back(),.14f));
    std::puts("COHERENT_PHYSICAL_SOURCE_BATCH_MAIN_STREAM_PCM_PASS");
}
static void verifySourceOnlyAndSharedSums() {
    Harness h(true); // neither INPUT is connected to MAIN
    assert(h.publisher.setExternalOutput(h.epoch,1,h.voice,2,3,4));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.music,2,3,4));
    assert(h.render(4));
    assert(near(h.output[0][63],0.f)&&near(h.output[1][63],0.f));
    assert(near(h.output[2][63],.32f));
    assert(near(h.output[3][63],.14f));
    // Disconnect retains SOURCE and MAIN state: output stops after ramp.
    assert(h.publisher.setExternalOutput(h.epoch,1,h.voice,-1,-1,4));
    assert(h.render(4));
    assert(near(h.output[2][63],.07f));
    assert(near(h.output[3][63],.04f));
    assert(h.publisher.externalOutput(h.epoch,1,h.voice).first==-1);
}
static void verifyTwoExtSourcesJoinOneProtectedSpeakerPair() {
    using armix::lms::LiveSpeakerOutputStage;
    using armix::lms::OfflineSpeakerEditor;
    Harness h(true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.voice,2,3,4));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.music,2,3,4));
    assert(h.render(4)&&near(h.output[2].back(),.32f)&&near(h.output[3].back(),.14f));
    LiveSpeakerOutputStage stage;
    auto design=OfflineSpeakerEditor::newStereoFourWay();
    design.ways=1;design.crossoverHz.clear();design.outputs.resize(2);
    for(auto& out:design.outputs){out.section=0;out.limiterEnabled=true;out.ceilingDbfs=-10.;}
    assert(stage.submit(h.epoch,48000.,Harness::frames,4,design,
        {{"OUT-1","ASIO:left",2,false},{"OUT-2","ASIO:right",3,false}},false,2));
    assert(stage.submit(h.epoch,48000.,Harness::frames,4,design,
        {{"OUT-1","ASIO:left",2,false},{"OUT-2","ASIO:right",3,false}},false,3));
    stage.poll(h.epoch);
    LiveSpeakerOutputStage::Occupied busy;
    for(int pin:{0,1,2,3})busy.set(pin);
    std::array<float,Harness::frames> feedL{},feedR{};
    feedL.fill(.1f);feedR.fill(.05f);
    const auto render=[&]{
        assert(h.render(4));
        const auto l=h.output[0],r=h.output[1];
        const auto protectedPins=stage.sharedExternalPins(h.epoch,4,busy);
        assert(protectedPins.count()==2);
        LiveSpeakerOutputStage::Render lease(stage,h.epoch,true);
        const auto written=lease.process(feedL.data(),feedR.data(),h.outputPointers.data(),4,Harness::frames,
            busy&~protectedPins,{},stage.authorizedExternalFeed(h.epoch,4,protectedPins));
        LiveSpeakerOutputStage::suppressUnprocessedExternal(h.outputPointers.data(),4,Harness::frames,protectedPins,written);
        assert(h.output[0]==l&&h.output[1]==r);
    };
    for(int n=0;n<32;++n)render();
    assert(near(h.output[2].back(),std::pow(10.f,-10.f/20.f))&&near(h.output[3].back(),.19f));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.voice,-1,-1,4));
    for(int n=0;n<400;++n)render();
    assert(near(h.output[2].back(),.17f)&&near(h.output[3].back(),.09f));
    std::puts("TWO_ASIO_EXT_SOURCES_AND_DLMS_SHARE_WITH_LIMITER_AND_MAIN_ISOLATION_PASS");
}
static void verifyWasapiSpeakerSumAndWrongTicketSilence(){
    using armix::lms::LiveSpeakerOutputStage;
    using armix::lms::OfflineSpeakerEditor;
    constexpr int frames=Harness::frames;
    const auto h=std::make_unique<Harness>(true);
    const auto mix=std::make_unique<ExternalStereoMix>();
    constexpr unsigned endpoint=2;
    constexpr std::uint64_t stamp=9132,ticket=22;
    ExternalStereoMix::Tickets tickets{};tickets[endpoint]=ticket;
    ExternalStereoMix::EndpointMask protectedSlot;protectedSlot.set(endpoint);
    const std::array routes{ExternalStereoMix::Route{h->voice.value,endpoint},
                            ExternalStereoMix::Route{h->music.value,endpoint}};
    assert(mix->install(h->epoch,routes,tickets,protectedSlot,stamp));
    LiveSpeakerOutputStage stage;
    auto design=OfflineSpeakerEditor::newStereoFourWay();
    design.ways=1;design.crossoverHz.clear();design.outputs.resize(2);
    for(auto& out:design.outputs){out.section=0;out.limiterEnabled=true;out.ceilingDbfs=-10.;}
    assert(stage.submit(h->epoch,48000.,frames,4,design,
        {{"OUT-1","WASAPI:left",4,false,stamp},{"OUT-2","WASAPI:right",5,false,stamp}},true));
    stage.poll(h->epoch);
    std::array<float,frames> mainL{},mainR{},processedL{},processedR{};
    mainL.fill(.1f);mainR.fill(.05f);
    LiveSpeakerOutputStage::Occupied occupied;
    occupied.set(0);occupied.set(1);
    constexpr std::uint64_t monTicket=551;
    std::array<float,frames> distinctMonitor{};distinctMonitor.fill(.5f);
    const auto render=[&](bool pass,bool skipSecond=false,bool wantsMonitor=false,
                          bool custom=false,bool cancel=false){
        ExternalStereoMix::Block block(*mix,h->epoch,frames);
        const auto tap=block.slice(0,frames);assert(tap&&block.speakerStamp());
        assert(h->render(4,nullptr,frames,false,{},tap));
        const auto beforeMain=h->output;
        assert(block.usesProtectedMonitor(monTicket)==wantsMonitor);
        assert(!block.monitor(monTicket,distinctMonitor.data(),distinctMonitor.data()));
        block.addProtectedMonitor(monTicket+1,0,frames,distinctMonitor.data(),distinctMonitor.data());
        if(custom)block.addProtectedMonitor(monTicket,0,frames,distinctMonitor.data(),distinctMonitor.data());
        const auto raw=block.speakerFeed(0,frames);
        assert(raw[0]&&raw[1]&&near(raw[0][frames-1],custom?.82f:.32f));
        LiveSpeakerOutputStage::Render lease(stage,h->epoch,true);
        const auto written=lease.process(mainL.data(),mainR.data(),h->outputPointers.data(),4,frames,occupied,
            {{processedL.data(),processedR.data()}},{},{raw[0],raw[1]},{block.speakerStamp(),block.speakerStamp()});
        const auto pcmL=written.test(4)?processedL.data():nullptr;
        const auto pcmR=written.test(5)?processedR.data():nullptr;
        if(skipSecond)block.installSpeakerSlice(0,frames/2,{{pcmL,pcmR}});
        else block.installSpeakerSlice(0,frames,{{pcmL,pcmR}});
        assert(h->output[0]==beforeMain[0]&&h->output[1]==beforeMain[1]);
        assert(block.protectedMonitorRendered(monTicket)==(wantsMonitor&&pass&&!skipSecond));
        if(cancel)block.cancelMonitor();
        block.finish(true,[&](unsigned ep,std::uint64_t e,std::uint64_t t,const float* l,const float* r,int n)noexcept{
            assert(ep==endpoint&&e==h->epoch&&t==ticket&&n==frames);
            if(skipSecond||cancel){assert(!l&&!r);return;}
            assert(l&&r);
            if(!pass){assert(l[n-1]==0.f&&r[n-1]==0.f);return;}
            const auto ceiling=std::pow(10.f,-10.f/20.f);
            assert(near(l[n-1],ceiling)&&near(r[n-1],custom?ceiling:.19f));
        });
    };
    for(int n=0;n<32;++n){
        // Warm the stage and its limiter without asserting a ramp target.
        if(n<31){
            ExternalStereoMix::Block block(*mix,h->epoch,frames);
            assert(h->render(4,nullptr,frames,false,{},block.slice(0,frames)));
            LiveSpeakerOutputStage::Render lease(stage,h->epoch,true);
            (void)lease.process(mainL.data(),mainR.data(),h->outputPointers.data(),4,frames,occupied,
                {{processedL.data(),processedR.data()}},{},{block.speakerLaneFeed(0,0,frames),block.speakerLaneFeed(1,0,frames)},
                {block.speakerStamp(),block.speakerStamp()});
        }else render(true);
    }
    render(false,true); // partial DSP receipt never leaks unprocessed PCM
    assert(mix->install(h->epoch,routes,tickets,protectedSlot,stamp,endpoint,monTicket));
    render(true,false,true); // default MON duplicates no part of MAIN
    render(true,false,true,true); // distinct source is limited, not appended to the output
    render(true,false,true,true,true); // revoked MON never leaks already-processed PCM
    assert(mix->install(h->epoch,routes,tickets,protectedSlot,stamp+1,endpoint,monTicket));
    render(false,false,true,true); // stale speaker lease cannot emit custom/raw MON either
    stage.clear();
    render(false,false,true);
    std::puts("WASAPI_EXT_DLMS_PROTECTED_SUM_TICKET_AND_MAIN_ISOLATION_PASS");
}
// Two processed left lanes share an endpoint, another left lane uses a
// different clock, and MAIN stays silent without suppressing any EXT feed.
static void verifyMultipleDlmsWasapiDestinations(){
    using Stage=armix::lms::LiveSpeakerOutputStage;
    constexpr int frames=Harness::frames;
    constexpr unsigned a=1,b=3;
    constexpr std::uint64_t stampA=101,stampB=202;
    const auto h=std::make_unique<Harness>(true);
    const auto mix=std::make_unique<ExternalStereoMix>();
    ExternalStereoMix::Tickets tickets{};tickets[a]=11;tickets[b]=22;
    ExternalStereoMix::EndpointMask shared;shared.set(a);shared.set(b);
    ExternalStereoMix::SpeakerLanes lanes{};
    lanes[0]={a,0,stampA};lanes[1]={a,0,stampA};lanes[2]={b,0,stampB};
    const std::array routes{ExternalStereoMix::Route{h->voice.value,a},
                            ExternalStereoMix::Route{h->music.value,b}};
    assert(mix->install(h->epoch,routes,tickets,shared,0,ExternalStereoMix::maxEndpoints,0,lanes));

    Stage stage;
    auto draft=armix::lms::OfflineSpeakerEditor::newStereoFourWay();
    draft.stereo=false;draft.ways=1;draft.crossoverHz.clear();draft.outputs.resize(3);
    for(auto& output:draft.outputs){
        output.section=0;output.sourceSide=0;output.gainDb=0.;
        output.limiterEnabled=true;output.ceilingDbfs=-10.;
    }
    const auto submit=[&](bool muted,bool reverse){
        std::vector<Stage::Route> patches{{"OUT-1","Cable A|L|0",4,false,stampA},
            {"OUT-2","Cable A|L|1",5,muted,stampA},{"OUT-3","Cable B|L|2",6,false,stampB}};
        if(reverse)std::reverse(patches.begin(),patches.end());
        assert(stage.submit(h->epoch,48000.,frames,4,draft,std::move(patches),true));
        stage.poll(h->epoch);
    };
    std::array<float,frames> silent{},voice{},music{};
    voice.fill(.12f);music.fill(.20f);
    std::array<std::array<float,frames>,Stage::extraChannels> scratch{};
    const auto render=[&](float expectedA,float expectedB){
        ExternalStereoMix::Block block(*mix,h->epoch,frames);
        auto tap=block.slice(0,frames);
        tap.consume(tap.context,h->voice.value,voice.data(),silent.data(),frames);
        tap.consume(tap.context,h->music.value,music.data(),silent.data(),frames);
        std::array<float*,Stage::extraChannels> out{};
        std::array<const float*,Stage::extraChannels> input{},processed{};
        Stage::LaneStamps stamps{};
        for(unsigned i=0;i<3;++i){
            stamps[i]=block.laneStamp(i);out[i]=scratch[i].data();
            input[i]=block.speakerLaneFeed(i,0,frames);
        }
        Stage::Occupied physical;
        physical.set(0);physical.set(1);
        Stage::Render lease(stage,h->epoch,true);
        const auto written=lease.process(silent.data(),silent.data(),h->outputPointers.data(),
            4,frames,physical,out,{},input,stamps);
        for(unsigned i=0;i<3;++i)if(written.test(4+i))processed[i]=out[i];
        block.installSpeakerLanes(0,frames,processed);
        unsigned sent=0;
        block.finish(true,[&](unsigned slot,std::uint64_t,std::uint64_t serial,const float* l,const float* r,int n)noexcept{
            assert((slot==a&&serial==11)||(slot==b&&serial==22));
            assert(l&&r&&r[n-1]==0.f);
            if(expectedA>=0.f)assert(near(l[n-1],slot==a?expectedA:expectedB));
            ++sent;
        });
        assert(sent==2);
    };
    for(bool reverse:{false,true}){
        submit(false,reverse);
        for(int n=0;n<32;++n)render(-1.f,0.f);
        render(.24f,.20f);
        submit(true,reverse);
        for(int n=0;n<32;++n)render(-1.f,0.f);
        render(.12f,.20f);
    }
    lanes[2].stamp+=1; // stale speaker plan cannot publish raw PCM to endpoint B
    assert(mix->install(h->epoch,routes,tickets,shared,0,ExternalStereoMix::maxEndpoints,0,lanes));
    render(.12f,0.f);
    std::puts("MULTIPLE_DLMS_WASAPI_SUM_MUTE_ORDER_AND_STALE_ENDPOINT_PASS");
}
// Full eight-pin fixture: each destination receives a distinct accepted
// ChannelId post-FX PCM signal. This is NOT a physical-device FAT.
static void verifyEightPinIsolationAndAppliedReadback() {
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.voice,6,7,8));
    // A CONTROL target is not evidence that the callback has installed PCM.
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==-1);
    assert(h.render(8));
    assert(h.callsA==1 && h.callsB==1);
    assert(near(h.output[0][63],.71f));
    assert(near(h.output[1][63],.32f));
    assert(near(h.output[2][63],.50f));
    assert(near(h.output[3][63],.20f));
    assert(near(h.output[4][63],.21f));
    assert(near(h.output[5][63],.12f));
    assert(near(h.output[6][63],.25f));
    assert(near(h.output[7][63],.10f));
    const auto applied=h.publisher.appliedExternalOutput(h.epoch,1,h.busA);
    assert(applied.first==2 && applied.second==3);
    // Only physically supplied callback destinations may be targeted.
    assert(!h.publisher.setExternalOutput(h.epoch,1,h.busB,6,7,4));
    assert(h.render(8));
    assert(near(h.output[4][63],.21f));
}
static void verifyFourPinMainAndOneBus() {
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,4));
    assert(!h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,4));
    assert(h.render(4));
    assert(h.callsA==1 && h.callsB==1);
    assert(near(h.output[0][63],.71f));
    assert(near(h.output[2][63],.50f));
    assert(near(h.output[3][63],.20f));
}
// A failed/revoked render must silence ALL ASIO callback pins. Previously
// only MAIN/MONITOR were cleared, leaving potentially stale amplifier PCM.
static void verifyFailClosedAllPhysicalOutputBuffers() {
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.render(8));
    const auto fx=[](ChannelId,float*,float*,int) noexcept {};
    for(auto& output:h.output)output.fill(.875f);
    assert(!h.publisher.render(h.epoch,h.inputPointers.data(),4,
        h.output[0].data(),h.output[1].data(),Harness::frames,true,fx,
        nullptr,nullptr,{},{},{},h.outputPointers.data(),8));
    for(const auto& output:h.output)
        for(float sample:output)assert(near(sample,0.f));
    // An epoch mismatch also revokes the physical taps, without leaking
    // the last render or invoking any hosted plug-in.
    for(auto& output:h.output)output.fill(.875f);
    assert(!h.publisher.render(h.epoch+1,h.inputPointers.data(),4,
        h.output[0].data(),h.output[1].data(),Harness::frames,false,fx,
        nullptr,nullptr,{},{},{},h.outputPointers.data(),8));
    for(const auto& output:h.output)
        for(float sample:output)assert(near(sample,0.f));
}
// Invalid ASIO callback alias must not borrow a MAIN or MONITOR pin.
// All physical buffers are cleared on the failed render.
static void verifyAliasedCallbackPinFailsClosed() {
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    h.outputPointers[2]=h.output[0].data(); // same buffer at another ordinal
    for(auto& output:h.output)output.fill(.625f);
    assert(!h.render(8));
    // Verify only the eight buffers actually exported by this callback.
    // output[2] has been deliberately detached and must not be counted.
    for(int c=0;c<8;++c)
        for(int frame=0;frame<Harness::frames;++frame)
            assert(near(h.outputPointers[c][frame],0.f));
}

static void verifyCrossExternalAliasFailsClosedAndRecovers() {
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    assert(h.render(8));
    assert(near(h.output[2][63],.50f)&&near(h.output[4][63],.21f));
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==2);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busB).first==4);
    // These two callback ordinals are distinct physical ASIO pins, but a
    // broken backend supplies one shared float* for their destination.
    // Previously the two BUS PCM paths were SUMMED into the same buffer.
    h.outputPointers[4]=h.output[2].data();
    for(auto& output:h.output)output.fill(.875f);
    assert(!h.render(8));
    // Readback must reflect the actual rejected callback, never keep
    // claiming the last accepted physical OUT A/B was still LIVE.
    assert(h.publisher.externalOutput(h.epoch,1,h.busA).first==2);
    assert(h.publisher.externalOutput(h.epoch,1,h.busB).first==4);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==-1);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busB).first==-1);
    // A native failure must silence even MAIN and untouched external pairs,
    // not leave stale samples driving an amplifier.
    for(int c=0;c<8;++c)
        for(float* sample=h.outputPointers[c];sample!=h.outputPointers[c]+Harness::frames;++sample)
            assert(near(*sample,0.f));
    // Transient callback aliasing must not permanently corrupt routing:
    // original ChannelIds, destinations, and FX continue on the next
    // legitimate, uniquely-backed JUCE block without re-ARM or re-WIRE.
    h.outputPointers[4]=h.output[4].data();
    assert(h.render(8));
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==2);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busB).first==4);
    assert(near(h.output[2][63],.50f)&&near(h.output[3][63],.20f));
    assert(near(h.output[4][63],.21f)&&near(h.output[5][63],.12f));
    assert(near(h.output[0][63],.71f)&&near(h.output[1][63],.32f));
}
static void verifyMissingExternalPinStaysLocal() {
    Harness h(false,true,true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    DynamicProgrammeBlock stream;
    stream.requested=h.busB;
    const auto render=[&] {
        assert(stream.begin(h.epoch,Harness::frames));
        assert(h.render(8,stream.slice()));
        assert(stream.append(0,Harness::frames,h.epoch,1)&&stream.finish(h.epoch));
        for(int f=0;f<Harness::frames;++f) {
            assert(near(h.output[0][f],.71f)&&near(h.output[1][f],.32f));
            assert(near(h.output[6][f],.21f)&&near(h.output[7][f],.12f));
            assert(near(stream.pcm()[0][f],.21f)&&near(stream.pcm()[1][f],.12f));
        }
    };
    render();
    for(int missing:{2,3}) {
        h.outputPointers[missing]=nullptr;
        for(int i=0;i<16;++i) {
            render();
            for(int f=0;f<Harness::frames;++f) {
                assert(near(h.output[5-missing][f],0.f));
                assert(near(h.output[4][f],.21f)&&near(h.output[5][f],.12f));
            }
            assert(h.publisher.externalOutput(h.epoch,1,h.busA).first==2);
            assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==-1);
            assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busB).first==4);
        }
        h.outputPointers[missing]=h.output[missing].data();
        render();
        assert(near(h.output[2][0],.50f/64)&&near(h.output[3][0],.20f/64));
        assert(near(h.output[2].back(),.50f)&&near(h.output[3].back(),.20f));
        assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==2);
    }
    // A verified pin can also disappear from the active ordinal span.
    Harness shorter;
    assert(shorter.publisher.setExternalOutput(shorter.epoch,1,shorter.busA,6,7,8));
    assert(shorter.render(8)&&shorter.render(7));
    assert(shorter.publisher.appliedExternalOutput(shorter.epoch,1,shorter.busA).first==-1);
    assert(near(shorter.output[6].back(),0.f)&&near(shorter.output[0].back(),.71f));
    // Lose the new pair halfway through a patch to a different amplifier.
    Harness moving;
    assert(moving.publisher.setExternalOutput(moving.epoch,1,moving.busA,2,3,8));
    assert(moving.render());
    assert(moving.publisher.setExternalOutput(moving.epoch,1,moving.busA,4,5,8));
    assert(moving.render(8,nullptr,32));
    moving.outputPointers[5]=nullptr;
    assert(moving.render(8,nullptr,32));
    assert(near(moving.output[4][31],0.f)&&near(moving.output[2][31],0.f));
    assert(near(moving.output[0][31],.71f));
    assert(moving.publisher.appliedExternalOutput(moving.epoch,1,moving.busA).first==-1);
    moving.outputPointers[5]=moving.output[5].data();
    assert(moving.render());
    assert(near(moving.output[4][0],.50f/64)&&near(moving.output[5].back(),.20f));
    std::puts("MISSING_EXTERNAL_PAIR_LOCAL_RECOVERY_MAIN_MONITOR_PROGRAMME_PCM_PASS");
}

static void verifyNonFiniteCaptureStaysLocal() {
    Harness h(false,true,true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    DynamicProgrammeTap stream;
    stream.requested=h.busA;
    assert(h.render());
    h.input[0][17]=std::bit_cast<float>(std::uint32_t{0x7fc00000}); // NaN
    h.input[1][31]=std::bit_cast<float>(std::uint32_t{0x7f800000}); // +Inf
    h.input[0][47]=std::bit_cast<float>(std::uint32_t{0xff800000}); // -Inf
    assert(h.render(8,&stream));
    for(int f=0;f<Harness::frames;++f) {
        const auto voiceL=f==17||f==47?0.f:.50f;
        const auto voiceR=f==31?0.f:.20f;
        assert(near(h.output[0][f],voiceL+.21f)&&near(h.output[1][f],voiceR+.12f));
        assert(near(h.output[2][f],voiceL)&&near(h.output[3][f],voiceR));
        assert(near(h.output[4][f],.21f)&&near(h.output[5][f],.12f));
        assert(near(h.output[6][f],.21f)&&near(h.output[7][f],.12f));
        assert(near(stream.left()[f],voiceL)&&near(stream.right()[f],voiceR));
    }
    assert(std::bit_cast<std::uint32_t>(h.input[0][17])==0x7fc00000);
    std::puts("CAPTURE_NAN_INF_SAMPLE_CONTAINMENT_ALL_SINKS_PCM_PASS");
}

static void verifyCurrentEpochRejectedQuantumRevokesPhysicalReadback() {
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.render(8));
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==2);
    const auto fx=[](ChannelId,float*,float*,int) noexcept {};
    // A mismatch in live physical callback count is not an accepted render
    // even though the already-applied ASIO patch is still in CONTROL.
    assert(!h.publisher.render(h.epoch,h.inputPointers.data(),3,
        h.output[0].data(),h.output[1].data(),Harness::frames,false,fx,
        nullptr,nullptr,{},{},{},h.outputPointers.data(),8));
    assert(h.publisher.externalOutput(h.epoch,1,h.busA).first==2);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==-1);
    for(const auto& output:h.output)
        for(float sample:output)assert(near(sample,0.f));
    assert(h.render(8));
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==2);
}
// Main MUTE is not a device/global STOP. The native callback stays active,
// while 64-sample MAIN attenuation leaves distinct ASIO BUS taps unchanged.
static void verifyMainOnlyMuteAndFullGraphTransitions() {
    using Gate=armix::mixer::LiveOutputRouteGate;
    const auto live=Gate::evaluate(true,true,true,true,false,true,false,true);
    assert(live.renderMain && live.hardware);
    // Legacy behavior is unchanged; global ARM/device shutdown still wins.
    assert(!Gate::evaluate(true,true,true,true,false,true,false).renderMain);
    assert(!Gate::evaluate(true,true,true,false,false,true,false,true).renderMain);
    assert(!Gate::evaluate(true,true,true,true,false,false,false,true).renderMain);
    armix::mixer::MainOnlyMuteSlew mute;
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.voice,6,7,8));
    assert(h.render(8));
    for(int f=0;f<Harness::frames;++f) {
        const float g=mute.next(true);
        h.output[0][f]*=g;
        h.output[1][f]*=g;
    }
    assert(near(h.output[0][63],0.f)&&near(h.output[1][63],0.f));
    assert(near(h.output[2][63],.50f)&&near(h.output[4][63],.21f));
    assert(near(h.output[6][63],.25f)&&near(h.output[7][63],.10f));
    for(int f=0;f<Harness::frames;++f)
        assert(near(mute.next(false),static_cast<float>(f+1)/64.f));
    mute.reset(true); // global disarm primes 0, preventing restart bleed
    assert(near(mute.next(true),0.f));
    assert(h.render(8));
    float mainPeakL=0.f,mainPeakR=0.f;
    armix::mixer::NativeOutputTransition::apply(h.outputPointers.data(),8,
        Harness::frames,true,false,h.output[0].data(),
        h.output[1].data(),mainPeakL,mainPeakR);
    assert(mainPeakL>0.f&&mainPeakR>0.f);
    for(const auto& pair:h.output)
        assert(near(pair[63],0.f)); // ALL physical pins fade out
    assert(h.callsA==2&&h.callsB==2); // effects executed ONCE per render
    assert(h.render(8));
    armix::mixer::NativeOutputTransition::apply(h.outputPointers.data(),8,
        Harness::frames,false,true,h.output[0].data(),
        h.output[1].data(),mainPeakL,mainPeakR);
    assert(near(h.output[2][0],0.f)&&near(h.output[2][63],.50f));
    assert(near(h.output[4][63],.21f)&&near(h.output[6][63],.25f));
    assert(h.callsA==3&&h.callsB==3);
}
static void verifyLegacyMoveKeepsOtherSinksLive() {
    Harness h(false,true,true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    DynamicProgrammeTap stream;
    stream.requested=h.busB;
    assert(h.render(8,&stream));
    assert(h.render(8,&stream)); // settle initial EXTERNAL admission fade
    const auto baseline=h.output;
    std::array<float,Harness::frames> streamL{},streamR{};
    assert(stream.left().size()==streamL.size()&&stream.right().size()==streamR.size());
    std::copy(stream.left().begin(),stream.left().end(),streamL.begin());
    std::copy(stream.right().begin(),stream.right().end(),streamR.begin());
    armix::dsp::FxMoveChannelRamp move;
    h.voiceMove=&move;
    for(int stage:{1,2}){
        move.begin(stage,Harness::frames);
        assert(h.render(8,&stream));
        for(int i=0;i<Harness::frames;++i){
            const float gain=armix::dsp::FxMoveRamp::gain(stage,i,Harness::frames);
            assert(near(h.output[2][i],baseline[2][i]*gain));
            assert(near(h.output[3][i],baseline[3][i]*gain));
            assert(near(h.output[0][i],baseline[4][i]+h.output[2][i]));
            assert(near(h.output[1][i],baseline[5][i]+h.output[3][i]));
            for(int c=4;c<8;++c)assert(h.output[c][i]==baseline[c][i]);
            assert(stream.left()[i]==streamL[i]&&stream.right()[i]==streamR[i]);
        }
    }
    assert(h.callsA==4&&h.callsB==4);
    for(int stage:{1,2}){
        std::array<float,64> left{},right{};
        left.fill(1.f);right.fill(.5f);
        move.begin(stage,64);
        move.apply(left.data(),right.data(),17);
        move.apply(left.data()+17,right.data()+17,32);
        move.apply(left.data()+49,right.data()+49,15);
        for(int i=0;i<64;++i){
            const auto gain=armix::dsp::FxMoveRamp::gain(stage,i,64);
            assert(left[i]==gain&&right[i]==.5f*gain);
        }
    }
    float l=1.f,r=1.f;
    move.begin(1,1);move.apply(&l,&r,1);assert(l==0.f&&r==0.f);
    l=r=1.f;move.begin(2,1);move.apply(&l,&r,1);assert(l==1.f&&r==1.f);
    std::puts("FX_MOVE_LOCAL_CHANNEL_PCM_INDEPENDENT_MONITOR_EXTERNAL_STREAM_PASS");
}

static void verifyLiveFaderMuteAnd2PortBounds() {
    Harness h;
    // A 2-output device has no third/fourth callback ordinal. A driver-level
    // MAIN ownership fence is checked by LiveDryRoutingLab, not this DSP.
    assert(!h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,2));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setChannelMix(h.epoch,1,h.busA,.5f,0.f));
    assert(h.render());
    assert(near(h.output[2][63],.25f));
    assert(near(h.output[3][63],.10f));
    assert(h.publisher.setChannelMuteSolo(h.epoch,1,h.busA,true,false));
    assert(h.render());
    assert(near(h.output[2][63],0.f));
    assert(near(h.output[3][63],0.f));
    // Other bus remains unaffected by the mute or physical tap.
    assert(near(h.output[0][63],.21f));
    assert(near(h.output[1][63],.12f));
}
static void verifyAtomicInitialExternalPlan() {
    using P=DynamicNativeSessionPublisher;
    Harness h;
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.render());
    const std::array<int,2> reserved{0,1};
    const std::array<P::InitialExternalTarget,2> targets{{{h.busA,6,7},{h.busB,6,7}}};
    P::InitialExternalPlan plan{8,reserved,targets};
    auto commit=[&](const P::InitialExternalPlan& candidate,bool muted=true){
        return h.publisher.commit(h.roster,h.request,1,h.epoch,h.epoch,muted,
            {},false,false,nullptr,&candidate);
    };
    auto bad=targets;
    bad[1]={h.busB,0,1};
    assert(!commit({8,reserved,bad}).ok());
    bad[1]={h.busB,5,6};
    assert(!commit({8,reserved,bad}).ok());
    bad[1]={h.busA,4,5};
    assert(!commit({8,reserved,bad}).ok());
    bad[1]={h.main,4,5};
    assert(!commit({8,reserved,bad}).ok());
    assert(!commit(plan,false).ok());
    assert(h.publisher.acceptedRevision()==1);
    assert(h.render()&&near(h.output[2][63],.50f));
    const auto accepted=commit(plan);
    assert(accepted.ok()&&accepted.revision==2);
    // Both targets already exist on the first accepted graph readback;
    // callback APPLIED remains separate until the actual render.
    assert(h.publisher.externalOutput(h.epoch,2,h.busA)==std::make_pair(6,7));
    assert(h.publisher.externalOutput(h.epoch,2,h.busB)==std::make_pair(6,7));
    assert(h.publisher.appliedExternalOutput(h.epoch,2,h.busA).first==-1);
    assert(h.render());
    assert(near(h.output[6][63],.71f)&&near(h.output[7][63],.32f));
    assert(near(h.output[2][63],0.f)&&near(h.output[3][63],0.f));
    assert(h.publisher.appliedExternalOutput(h.epoch,2,h.busA)==std::make_pair(6,7));
    assert(h.publisher.appliedExternalOutput(h.epoch,2,h.busB)==std::make_pair(6,7));
}
static void verifyLogicalPairReservations() {
    using Registry=armix::device::LogicalOutputRegistry;
    Registry registry;
    const Registry::Device device{"ASIO","Maono"};
    assert(registry.add(1,"Broadcast"));
    assert(registry.add(2,"Other output"));
    const Registry::Binding binding{device,4,5,"VC L","VC R"};
    assert(registry.restoreIntent(1,binding));
    assert(registry.reservesPair(device,4,5)); // even unused aliases reserve pins
    assert(registry.reservesPair(device,5,6)); // overlaps rejected
    assert(!registry.reservesPair(device,6,7));
    assert(!registry.reservesPair({"ASIO","Other driver"},4,5));
    assert(!registry.reservesPair(device,4,5,1));
    assert(!registry.restoreIntent(2,binding));
    assert(registry.restoreIntent(1,binding)); // idempotent own binding
    assert(registry.unbind(1));
    assert(!registry.reservesPair(device,4,5));
    assert(registry.restoreIntent(2,binding));
}
static void verifyExplicitGlobalTransactionReleasesExternalAndSecondaryPcm() {
    Harness h;
    BusPatchEnvelope envelope;
    using P=DynamicNativeSessionPublisher;
    const std::array<int,2> reserved{0,1};
    const std::array<P::InitialExternalTarget,2> targets{{{h.busA,2,3},{h.busB,4,5}}};
    P::InitialExternalPlan plan{8,reserved,targets};
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,4,5,8));
    assert(h.render());
    assert(envelope.begin());
    std::array<float,Harness::frames> tapL{},tapR{};
    auto cycle=[&](bool hardware){
        assert(h.render());
        tapL=h.output[0];tapR=h.output[1];
        const auto block=envelope.process(h.outputPointers.data(),8,tapL.data(),tapR.data(),
            h.frames,48000.,true,true); // Windows secondary remains armed
        envelope.acknowledge(block);
        if(!hardware)for(auto& destination:h.output)destination.fill(0.f);
    };
    for(int i=0;i<5;++i)cycle(true);
    assert(envelope.ready());
    assert(near(tapL.back(),0.f)&&near(h.output[2].back(),0.f));
    // A rejected graph never replaces the installed PCM authority.
    assert(!h.publisher.commit(h.roster,h.request,0,h.epoch,h.epoch,true).ok());
    cycle(true);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==2);
    assert(near(h.output[2].back(),0.f));
    const auto accepted=h.publisher.commit(h.roster,h.request,1,h.epoch,h.epoch,true,
        {},false,false,nullptr,&plan);
    assert(accepted.ok()&&accepted.revision==2);
    cycle(true);
    assert(h.publisher.appliedExternalOutput(h.epoch,2,h.busA).first==2);
    assert(h.publisher.appliedExternalOutput(h.epoch,2,h.busB).first==4);
    for(const auto& channel:h.output)assert(near(channel.back(),0.f));
    assert(near(tapL.back(),0.f)&&near(tapR.back(),0.f));
    envelope.finish(true);
    // Operator closed the hardware gate during the transition. Releasing the
    // envelope recovers only the secondary stream and cannot re-arm ASIO.
    for(int i=0;i<5;++i)cycle(false);
    for(const auto& channel:h.output)assert(near(channel.back(),0.f));
    assert(near(tapL.back(),.71f)&&near(tapR.back(),.32f));
}

static void verifyAssignBeforeSourceAndRestore() {
    Harness h(true,false);
    using P=DynamicNativeSessionPublisher;
    const auto pair=std::make_pair(2,3);
    // Entire project has no source. Target is accepted without activating
    // any dormant lane, and cannot pretend to have rendered PCM.
    assert(h.publisher.externalOutputDormant(h.epoch,1,h.voice));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.voice,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,4,5,8));
    assert(h.publisher.externalOutput(h.epoch,1,h.voice)==pair);
    assert(!h.publisher.setExternalOutput(h.epoch,1,h.main,2,3,8));
    assert(!h.publisher.setExternalOutput(h.epoch,1,h.voice,7,8,8));
    for(int i=0;i<3;++i)assert(h.render());
    for(const auto& port:h.output)for(float v:port)assert(near(v,0.f));
    assert(h.callsA==0&&h.callsB==0);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.voice).first==-1);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,-1,-1,8));
    assert(h.publisher.externalOutput(h.epoch,1,h.busA).first==-1);
    // Reopening the same verified route with no source preserves assignment.
    const std::array<int,2> reserved{0,1};
    const std::array<P::InitialExternalTarget,1> targets{{{h.voice,2,3}}};
    const P::InitialExternalPlan plan{8,reserved,targets};
    assert(h.publisher.commit(h.roster,h.request,1,h.epoch,h.epoch,true,
        {},false,false,nullptr,&plan).ok());
    assert(h.publisher.externalOutput(h.epoch,2,h.voice)==pair);
    assert(h.publisher.externalOutputDormant(h.epoch,2,h.voice));
    assert(h.render()&&near(h.output[2].back(),0.f));
    // Source added later: same persisted destination, no re-assignment.
    h.request.sources={{h.voice,0,1,true}};
    assert(h.publisher.commit(h.roster,h.request,2,h.epoch,h.epoch,true,
        {},false,false,nullptr,&plan).ok());
    assert(!h.publisher.externalOutputDormant(h.epoch,3,h.voice));
    assert(h.publisher.appliedExternalOutput(h.epoch,3,h.voice).first==-1);
    assert(h.render());
    assert(near(h.output[2].back(),.25f)&&near(h.output[3].back(),.10f));
    assert(near(h.output[0].back(),0.f)&&near(h.output[1].back(),0.f));
    assert(h.publisher.appliedExternalOutput(h.epoch,3,h.voice)==pair);
    // Removing the source again is not a routing deletion.
    h.request.sources.clear();
    assert(h.publisher.commit(h.roster,h.request,3,h.epoch,h.epoch,true,
        {},false,false,nullptr,&plan).ok());
    assert(h.publisher.externalOutput(h.epoch,4,h.voice)==pair);
    assert(h.publisher.externalOutputDormant(h.epoch,4,h.voice));
    assert(h.render());
    for(const auto& port:h.output)for(float v:port)assert(near(v,0.f));
}

static void verifyIndependentProgrammeTap() {
    Harness h;
    DynamicProgrammeTap tap;
    using State=DynamicProgrammeTap::State;
    tap.requested=h.busA;
    assert(h.render(2,&tap));
    assert(tap.state()==State::rendered&&tap.captured()==h.busA);
    assert(tap.left().size()==64&&tap.right().size()==64);
    assert(near(tap.left().back(),.50f)&&near(tap.right().back(),.20f));
    assert(near(h.output[0].back(),.71f)&&near(h.output[1].back(),.32f));
    assert(h.callsA==1&&h.callsB==1); // no second render
    tap.requested=h.busB;
    assert(h.render(2,&tap));
    assert(tap.captured()==h.busB&&near(tap.left().back(),.21f)&&near(tap.right().back(),.12f));
    assert(h.callsA==2&&h.callsB==2);
    assert(h.publisher.setChannelMix(h.epoch,1,h.busB,.5f,0.f));
    assert(h.render(2,&tap)&&tap.state()==State::rendered);
    assert(near(tap.left().back(),.105f)&&near(tap.right().back(),.06f));
    assert(near(h.output[0].back(),.605f)&&near(h.output[1].back(),.26f));
    assert(h.publisher.setChannelMuteSolo(h.epoch,1,h.busB,true,false));
    assert(h.render(2,&tap)&&tap.state()==State::rendered);
    assert(near(tap.left().back(),0.f)&&near(tap.right().back(),0.f));
    assert(near(h.output[0].back(),.50f)&&near(h.output[1].back(),.20f));
    tap.requested=ChannelId{999};
    assert(h.render(2,&tap));
    assert(tap.state()==State::unavailable&&tap.left().empty()&&tap.right().empty());
    tap.requested=h.main; // MAIN stays on the existing terminal sink path
    assert(h.render(2,&tap)&&tap.state()==State::unavailable);
    tap.requested=h.busA;
    assert(h.render(2,&tap)&&tap.state()==State::rendered);
    h.outputPointers[1]=h.outputPointers[0]; // invalid hardware alias
    assert(!h.render(2,&tap));
    assert(tap.state()==State::unavailable&&tap.left().empty()&&tap.right().empty());

    Harness dormant(true,false);
    tap.requested=dormant.busA;
    assert(dormant.render(2,&tap)&&tap.state()==State::dormant);
    assert(tap.captured()==dormant.busA&&tap.left().size()==64);
    for(float v:tap.left())assert(v==0.f);
    for(float v:tap.right())assert(v==0.f);
    assert(dormant.callsA==0&&dormant.callsB==0);
    // A source added after assignment wakes the same stable ChannelId;
    // no reassignment, hardware pair, or private audition is required.
    const std::array<ChannelEdit,1> link{out(dormant.voice,dormant.busA)};
    assert(dormant.roster.edit(1,link).ok());
    dormant.request.sources={{dormant.voice,0,1,true}};
    assert(dormant.publisher.commit(dormant.roster,dormant.request,1,
        dormant.epoch,dormant.epoch,true).ok());
    assert(dormant.render(2,&tap)&&tap.state()==State::rendered);
    assert(tap.captured()==dormant.busA&&near(tap.left().back(),.50f)&&near(tap.right().back(),.20f));
    assert(near(dormant.output[0].back(),0.f)&&near(dormant.output[1].back(),0.f));
    assert(dormant.callsA==1&&dormant.callsB==0);
    // Revoked/stale graph epoch cannot return the previous tap receipt.
    ++dormant.epoch;
    assert(!dormant.render(2,&tap)&&tap.state()==State::unavailable);
    assert(tap.left().empty()&&tap.right().empty());
    std::puts("INDEPENDENT_PROGRAMME_TAP_PCM_PASS");
}
static void verifyWholeCallbackProgramme() {
    Harness h;
    DynamicProgrammeBlock block;
    block.requested=h.busA;
    assert(block.begin(h.epoch,192));
    assert(block.pcm()[0]==nullptr&&block.frames()==0);
    for(int n=0;n<3;++n){
        assert(h.render(2,block.slice()));
        assert(block.append(n*64,64,h.epoch,1));
        for(int i=0;i<64;++i)block.scale(n*64+i,static_cast<float>(n+1)/3.f);
        assert(block.pcm()[0]==nullptr);
    }
    assert(block.finish(h.epoch)&&block.frames()==192&&block.captured()==h.busA);
    assert(h.callsA==3&&h.callsB==3);
    assert(near(block.pcm()[0][0],.50f/3.f));
    assert(near(block.pcm()[0][64],.50f*2.f/3.f));
    assert(near(block.pcm()[0][191],.50f)&&near(block.pcm()[1][191],.20f));
    assert(near(h.output[0].back(),.71f)); // programme ramp does not alter MAIN
    // Any partial, wrong-order, stale epoch, or mixed-revision receipt is
    // discarded as a whole; it cannot expose previous callback storage.
    assert(block.begin(h.epoch,128));
    assert(h.render(2,block.slice())&&block.append(0,64,h.epoch,1));
    assert(!block.finish(h.epoch)&&!block.pcm()[0]);
    assert(block.begin(h.epoch,128));
    assert(h.render(2,block.slice())&&block.append(0,64,h.epoch,1));
    assert(h.render(2,block.slice())&&!block.append(64,64,h.epoch,2));
    assert(!block.finish(h.epoch)&&!block.pcm()[0]);
    assert(block.begin(h.epoch,64));
    assert(h.render(2,block.slice())&&!block.append(1,64,h.epoch,1));
    assert(!block.pcm()[0]);
    assert(block.begin(h.epoch,64));
    assert(h.render(2,block.slice())&&block.append(0,64,h.epoch,1));
    assert(!block.finish(h.epoch+1)&&!block.pcm()[0]);
    assert(!block.begin(h.epoch,DynamicProgrammeBlock::capacity+1));
    // The largest admitted host quantum must not silently truncate at the
    // old 4096-frame private PFL limit.
    std::array<float,DynamicProgrammeBlock::capacity> longL{},longR{};
    longL.fill(.25f);longR.fill(.125f);
    assert(block.begin(h.epoch,DynamicProgrammeBlock::capacity));
    block.slice()->capture(h.busA,longL.data(),longR.data(),DynamicProgrammeBlock::capacity);
    assert(block.append(0,DynamicProgrammeBlock::capacity,h.epoch,1));
    assert(block.finish(h.epoch)&&block.frames()==DynamicProgrammeBlock::capacity);
    assert(near(block.pcm()[0][8191],.25f)&&near(block.pcm()[1][8191],.125f));
    // The existing bus-patch fade must cover the independent programme
    // in the SAME sample domain as the hardware and split MAIN outputs.
    BusPatchEnvelope envelope;
    assert(envelope.begin());
    auto pair=block.pcm();
    auto transition=envelope.process(nullptr,0,nullptr,nullptr,block.frames(),
        48000.,true,true,pair[0],pair[1]);
    envelope.acknowledge(transition);
    assert(envelope.ready()&&pair[0][0]>0.f&&pair[0][8191]==0.f&&pair[1][8191]==0.f);
    // Whole silent interval is valid for an assigned dormant channel.
    Harness dormant(true,false);
    block.requested=dormant.busA;
    assert(block.begin(dormant.epoch,128));
    for(int n=0;n<2;++n){
        assert(dormant.render(2,block.slice()));
        assert(block.append(n*64,64,dormant.epoch,1));
    }
    assert(block.finish(dormant.epoch)&&block.frames()==128);
    for(int n=0;n<128;++n)assert(block.pcm()[0][n]==0.f&&block.pcm()[1][n]==0.f);
    assert(dormant.callsA==0&&dormant.callsB==0);
    std::puts("WHOLE_CALLBACK_PROGRAMME_PCM_PASS");
}
static void verifyMissingMonitorAndReadbackRecovery() {
    Harness h(false,true,true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busA,2,3,8));
    const std::array<DynamicSourcePatch,2> swap{{{h.voice,2,3,true},{h.music,0,1,true}}};
    assert(h.publisher.setPhysicalSources(h.epoch,1,swap));
    assert(h.render());
    const auto ticket=h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice);
    assert(ticket!=0);
    DynamicProgrammeTap tap;tap.requested=h.busA;
    h.outputPointers[7]=nullptr;
    assert(h.render(8,&tap,64,true));
    assert(near(h.output[6].back(),0.f)&&near(h.output[0].back(),.89f));
    assert(near(h.output[2].back(),.14f)&&near(tap.left().back(),.14f));
    h.outputPointers[7]=h.output[7].data();
    assert(h.render());
    assert(near(h.output[6].front(),.75f/64)&&near(h.output[6].back(),.75f));
    h.inputPointers[3]=nullptr;
    assert(h.render(8,&tap));
    assert(h.publisher.requestedPhysicalSourceTicket(h.epoch,1,h.voice)==ticket);
    assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==0);
    assert(near(tap.left().back(),0.f)&&near(h.output[0].back(),.75f));
    h.inputPointers[3]=h.input[3].data();
    assert(h.render(0,&tap,32,true));
    assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==0);
    for(int i=0;i<32;++i){
        assert(near(tap.left()[i],.14f*(i+1)/64));
        assert(near(h.output[0][i],.75f+.14f*(i+1)/64));
    }
    assert(h.render(0,&tap,32,true));
    for(int i=0;i<32;++i)assert(near(tap.left()[i],.14f*(i+33)/64));
    assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==ticket);
    assert(h.publisher.appliedExternalOutput(h.epoch,1,h.busA).first==-1);
    assert(h.render());
    assert(near(h.output[2].front(),.14f/64)&&near(h.output[2].back(),.14f));
    // Rejected PCM must revoke a source receipt without deleting its request.
    h.outputPointers[5]=h.outputPointers[4];
    assert(!h.render());
    assert(h.publisher.requestedPhysicalSourceTicket(h.epoch,1,h.voice)==ticket);
    assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==0);
    h.outputPointers[5]=h.output[5].data();
    assert(h.render());
    assert(h.publisher.appliedPhysicalSourceTicket(h.epoch,1,h.voice)==ticket);
    std::puts("MONITOR_AND_PHYSICAL_READBACK_RECOVERY_PASS");
}

static void verifyMonitorRemapNeverFadesIndependentSinks() {
    Harness h(false,true,true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,2,3,8));
    DynamicProgrammeTap programme;programme.requested=h.busA;
    BusPatchEnvelope monitorOnly;
    int pin=6;
    const auto cycle=[&](bool authorized){
        const auto passthrough=[](ChannelId,float*,float*,int) noexcept {};
        assert(h.publisher.render(h.epoch,h.inputPointers.data(),4,
            h.outputPointers[0],h.outputPointers[1],h.frames,false,passthrough,
            h.outputPointers[pin],h.outputPointers[pin+1],{},{},{},h.outputPointers.data(),8,
            {},0,nullptr,nullptr,false,nullptr,0,&programme));
        auto b=monitorOnly.processPair({h.outputPointers[pin],h.outputPointers[pin+1]},
            h.frames,48000.,true,authorized);
        monitorOnly.acknowledge(b);
    };
    cycle(true);cycle(true); // settle existing external return slew
    const auto baseline=h.output;
    assert(baseline[0].back()!=0.f&&baseline[1].back()!=0.f&&
           baseline[2].back()!=0.f&&baseline[3].back()!=0.f&&baseline[6].back()!=0.f);
    const auto verifyIndependent=[&] {
        for(int c=0;c<4;++c)assert(h.output[c]==baseline[c]);
        for(int i=0;i<h.frames;++i){
            assert(programme.left()[i]==.25f&&programme.right()[i]==.10f);
        }
    };
    // Rejected publication: finish on the OLD pair, no unrelated tails.
    assert(monitorOnly.begin());
    for(int i=0;i<4;++i){cycle(true);verifyIndependent();}
    assert(monitorOnly.ready()&&h.output[6].back()==0.f&&h.output[7].back()==0.f);
    monitorOnly.finish(true);
    for(int i=0;i<4;++i){cycle(true);verifyIndependent();}
    assert(near(h.output[6].back(),baseline[6].back()));
    // Accepted publication: the next callback samples only the new pair.
    assert(monitorOnly.begin());
    for(int i=0;i<4;++i){cycle(true);verifyIndependent();}
    const std::array physical{0,1,2,3,4,5,6,7};
    const std::array reserved{2,3};
    using Patch=armix::io::OutputBusPatch;
    assert(!Patch::plan(physical,{0,1},{6,7},true,{6,7},{2,3},reserved));
    const auto changed=Patch::plan(physical,{0,1},{6,7},true,{6,7},{4,5},reserved);
    assert(changed&&changed->main==Patch::Pair({0,1})&&changed->monitor==Patch::Pair({4,5}));
    pin=changed->monitor[0];monitorOnly.finish(true);
    for(int i=0;i<4;++i){cycle(true);verifyIndependent();}
    assert(near(h.output[4].back(),baseline[6].back())&&near(h.output[5].back(),baseline[7].back()));
    for(int i=0;i<h.frames;++i)assert(h.output[6][i]==0.f&&h.output[7][i]==0.f);
    // No physical MONITOR (STREAM still runs): never wedge the transition.
    assert(monitorOnly.begin());
    for(int i=0;i<4;++i){
        const auto muted=monitorOnly.processPair({},h.frames,48000.,true,false);
        monitorOnly.acknowledge(muted);
    }
    assert(monitorOnly.ready());
    monitorOnly.finish(true);
    monitorOnly.acknowledge(monitorOnly.processPair({},h.frames,48000.,true,false));
    assert(monitorOnly.begin());
    std::puts("MONITOR_REMAP_LOCAL_MAIN_EXTERNAL_AND_STREAM_EXACT_PCM_PASS");
}

static void verifyRackArchiveLocalContinuity() {
    Harness h(false,true,true);
    // BUS A stays independently audible on its external pair only.
    assert(h.roster.edit(h.roster.revision(),std::array{out(h.busA,{})}).ok());
    assert(h.publisher.commit(h.roster,h.request,1,h.epoch,h.epoch,true).ok());
    auto rev=std::uint64_t{2};
    assert(h.publisher.setExternalOutput(h.epoch,rev,h.busA,2,3,8));
    assert(h.publisher.setExternalOutput(h.epoch,rev,h.busB,4,5,8));
    // Warm existing graph and capture an unrelated programme output.
    DynamicProgrammeTap programme;programme.requested=h.busB;
    assert(h.render(8,&programme)&&h.render(8,&programme));
    const auto baseline=h.output;
    assert(baseline[0].back()!=0.f&&baseline[1].back()!=0.f&&
           baseline[2].back()!=0.f&&baseline[3].back()!=0.f&&baseline[6].back()!=0.f);
    const auto makePlan=[&](int latency){
        struct Params {ChannelId rack,busA,busB;int latency,calls;};
        auto owner=std::make_shared<Params>(Params{h.voice,h.busA,h.busB,latency,0});
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=owner;plan.context=owner.get();plan.deviceEpoch=h.epoch;
        plan.graphRevision=rev+1;plan.rackJoin=h.voice;
        plan.latency=+[](void* context,ChannelId id) noexcept {
            auto& p=*static_cast<Params*>(context);return id==p.rack?p.latency:0;
        };
        plan.render=+[](void* context,ChannelId id,float* l,float* r,int n) noexcept {
            auto& p=*static_cast<Params*>(context);
            if(id==p.rack){
                ++p.calls;for(int i=0;i<n;++i){l[i]*=.4f;r[i]*=.7f;}
            }else if(id==p.busA||id==p.busB){
                const float gain=id==p.busA?2.f:3.f;
                for(int i=0;i<n;++i){l[i]*=gain;r[i]*=gain;}
            }
        };
        return std::pair{plan,owner};
    };
    // An incompatible PDC candidate never stages a fade or replaces the lease.
    auto rejected=makePlan(19);
    assert(!h.publisher.commit(h.roster,h.request,rev,h.epoch,h.epoch,false,
        rejected.first,false,true,nullptr,nullptr,true,{},0,{},false,false,false,
        RetirementCommitMode::synchronous,{},8).ok());
    assert(h.render(8,&programme)&&h.output==baseline&&rejected.second->calls==0);
    auto next=makePlan(0);
    assert(h.publisher.commit(h.roster,h.request,rev,h.epoch,h.epoch,false,
        next.first,false,true,nullptr,nullptr,true,{},0,{},false,false,false,
        RetirementCommitMode::synchronous,{},8).ok());
    int offset=0;
    for(int n:{17,31,16}){
        assert(h.render(8,&programme,n));
        for(int i=0;i<n;++i){
            for(int port:{0,1,4,5,6,7})assert(h.output[port][i]==baseline[port][i]);
            assert(programme.left()[i]==baseline[4][i]&&programme.right()[i]==baseline[5][i]);
            const float wet=static_cast<float>(offset+i)/63.f;
            assert(near(h.output[2][i],std::lerp(baseline[2][i],baseline[2][i]*.4f,wet)));
            assert(near(h.output[3][i],std::lerp(baseline[3][i],baseline[3][i]*.7f,wet)));
        }
        offset+=n;
    }
    assert(next.second->calls==3);
    std::puts("RACK_ARCHIVE_LOCAL_MAIN_MONITOR_EXTERNAL_AND_STREAM_EXACT_PCM_PASS");
}

static void verifyMainRemapKeepsTheProgramTap() {
    Harness h(false,true,true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,2,3,8));
    BusPatchEnvelope mainFade;
    int pin=0;
    std::array<std::array<float,Harness::frames>,2> logicalMain{},baselineMain{};
    const auto block=[&](std::uint64_t ticket,int mappedPin,bool authorized) {
        const auto passthrough=[](ChannelId,float*,float*,int) noexcept {};
        auto* l=logicalMain[0].data();auto* r=logicalMain[1].data();
        assert(h.publisher.render(h.epoch,h.inputPointers.data(),4,l,r,h.frames,false,passthrough,
            h.outputPointers[6],h.outputPointers[7],{},{},{},h.outputPointers.data(),8));
        if(authorized){
            h.output[mappedPin]=logicalMain[0];h.output[mappedPin+1]=logicalMain[1];
        }
        const std::array<float*,2> pair=authorized?
            std::array<float*,2>{h.outputPointers[mappedPin],h.outputPointers[mappedPin+1]}:std::array<float*,2>{};
        const auto receipt=mainFade.processCapturedPair(ticket,pair,h.frames,48000.,true,authorized);
        mainFade.acknowledge(receipt);
    };
    block(mainFade.capture(),pin,true);block(mainFade.capture(),pin,true);
    baselineMain=logicalMain;
    const auto baseline=h.output;
    const auto independent=[&]{
        assert(logicalMain==baselineMain);
        for(int c:{2,3,6,7})assert(h.output[c]==baseline[c]);
    };
    assert(mainFade.begin());
    for(int i=0;i<4;++i){block(mainFade.capture(),pin,true);independent();}
    assert(mainFade.ready()&&h.output[0].back()==0.f&&h.output[1].back()==0.f);
    // A callback pinned before the map changes cannot fade in the old pair.
    const auto oldTicket=mainFade.capture();
    const std::array pins{0,1,2,3,4,5,6,7};
    const std::array reserved{2,3};
    using Patch=armix::io::OutputBusPatch;
    assert(!Patch::plan(pins,{0,1},{6,7},false,{0,1},{2,3},reserved));
    const auto remap=Patch::plan(pins,{0,1},{6,7},false,{0,1},{4,5},reserved);
    assert(remap);
    pin=remap->main[0];mainFade.finish(true);
    block(oldTicket,0,true);independent();assert(h.output[0].back()==0.f);
    for(int i=0;i<5;++i){block(mainFade.capture(),pin,true);independent();}
    assert(h.output[4]==baselineMain[0]&&h.output[5]==baselineMain[1]);
    assert(h.output[0].back()==0.f&&h.output[1].back()==0.f);
    // STOP cancels rather than arming either old or new pins.
    assert(mainFade.begin());const auto cancelled=mainFade.capture();
    mainFade.finish(false);
    block(cancelled,pin,false);independent();
    assert(!mainFade.ready()&&h.output[4].back()==0.f&&h.output[5].back()==0.f);
    std::puts("MAIN_REMAP_PINS_ONLY_UNCHANGED_LOGICAL_STREAM_AND_OTHER_OUTPUTS_PASS");
}

static void verifySafePhysicalInputEditPreservesTheOtherPath() {
    Harness h(false,true,true);
    assert(h.publisher.setExternalOutput(h.epoch,1,h.busB,2,3,8));
    assert(h.render()&&h.render());
    const auto baseline=h.output;
    DynamicNativeSessionPublisher::FxPlan plan;
    plan.deviceEpoch=h.epoch;plan.graphRevision=2;
    plan.sourceJoin=h.voice;
    auto requested=h.request;
    requested.sources[0].stereo=false;requested.sources[0].inputR=-1;
    auto guard=[](){return true;};
    // Preserve the existing BUS effects using the actual accepted plan's
    // portable callback before and after. No PDC or schedule changes.
    struct BusOwnership {ChannelId a,b;};
    auto buses=std::make_shared<BusOwnership>(BusOwnership{h.busA,h.busB});
    plan.owner=buses;plan.context=buses.get();
    plan.render=+[](void* ptr,ChannelId id,float* l,float* r,int n) noexcept {
        const auto& b=*static_cast<BusOwnership*>(ptr);
        if(id!=b.a&&id!=b.b)return;
        const auto g=id==b.a?2.f:3.f;
        for(int i=0;i<n;++i){l[i]*=g;r[i]*=g;}
    };
    auto invalid=requested;invalid.sources[1].inputL=0;
    assert(!h.publisher.commit(h.roster,invalid,1,h.epoch,h.epoch,false,
        plan,false,true,nullptr,nullptr,true,{},0,guard,false,false,false,
        RetirementCommitMode::synchronous,{},8).ok());
    assert(h.render()&&h.output==baseline);
    assert(h.publisher.commit(h.roster,requested,1,h.epoch,h.epoch,false,
        plan,false,true,nullptr,nullptr,true,{},0,guard,false,false,false,
        RetirementCommitMode::synchronous,{},8).ok());
    assert(h.render());
    for(int c:{2,3,6,7})assert(h.output[c]==baseline[c]);
    assert(std::abs(h.output[1][0]-baseline[1][0])<.003f&&h.output[1].back()>baseline[1].back());
    std::puts("LIVE_INPUT_WIDTH_REPATCH_STABLE_OTHER_PCM_PASS");
}

static void verifyDormantMusicWakesWhileMicKeepsItsLatencyAndOutput(int busCount) {
    Harness h(true,false,false,MainLatencyPolicy::independentChannels);
    const auto added=h.roster.edit(h.roster.revision(),std::array{
        add(5,ChannelRole::input,"UNRELATED INPUT")});
    assert(added.ok()&&added.createdIds.size()==1);
    const auto unrelated=added.createdIds[0];
    assert(h.roster.edit(h.roster.revision(),std::array{
        out(h.voice,h.main),out(h.music,busCount?h.busA:h.main),
        out(h.busA,busCount==2?h.busB:h.main),out(h.busB,h.main)}).ok());
    h.request.sources={{h.voice,0,1,true}};
    auto owner=std::make_shared<ChannelId>(h.voice);
    const auto plan=[&](std::uint64_t revision){
        DynamicNativeSessionPublisher::FxPlan fx;
        fx.deviceEpoch=h.epoch;fx.graphRevision=revision;
        fx.owner=owner;fx.context=owner.get();
        fx.render=+[](void*,ChannelId,float*,float*,int) noexcept {};
        fx.latency=+[](void* p,ChannelId id) noexcept {
            return id==*static_cast<ChannelId*>(p)?256:0; // existing MIC insert/PDC contract
        };
        return fx;
    };
    const auto installed=h.publisher.commit(h.roster,h.request,1,h.epoch,h.epoch,true,plan(2));
    assert(installed.ok()&&installed.revision==2);
    assert(h.publisher.setExternalOutput(h.epoch,2,h.voice,2,3,8));
    DynamicProgrammeTap stream;
    stream.requested=h.voice;
    for(int i=0;i<12;++i)assert(h.render(8,&stream));
    assert(stream.state()==DynamicProgrammeTap::State::rendered);
    const std::vector<float> streamLeft(stream.left().begin(),stream.left().end());
    const std::vector<float> streamRight(stream.right().begin(),stream.right().end());
    const auto before=h.output;
    assert(before[0].back()>0.f&&before[2].back()>0.f);
    auto repair=h.request;repair.sources.push_back({h.music,2,3,true});
    auto join=plan(3);join.sourceJoin=h.music;
    // Wrong/stale device lease must lose without disturbing the existing MIC.
    const auto apply=[&](const DynamicGraphRequest& request,bool current){
        return h.publisher.commit(h.roster,request,2,h.epoch,h.epoch,false,join,
            false,true,nullptr,nullptr,true,{},0,[&]{return current;},
            false,false,false,RetirementCommitMode::synchronous,{},8);
    };
    auto bad=repair;bad.sources.push_back({unrelated,0,1,true});
    assert(!apply(bad,true).ok()); // only the selected source can join
    assert(!apply(repair,false).ok()); // reject stale hardware lease
    assert(h.render()&&h.output==before);
    const auto changed=apply(repair,true);
    assert(changed.ok()&&changed.revision==3);
    assert(h.render(8,&stream));
    assert(stream.captured()==h.voice&&std::ranges::equal(streamLeft,stream.left())&&
           std::ranges::equal(streamRight,stream.right()));
    assert(h.output[2]==before[2]&&h.output[3]==before[3]);
    assert(h.output[0][0]>=before[0][0]&&h.output[0][0]<h.output[0].back());
    assert(near(h.output[0].back(),before[0].back()+h.input[2].back()));
    assert(near(h.output[1].back(),before[1].back()+h.input[3].back()));
    assert(h.publisher.latencySamples(h.epoch,3)==256);
    std::printf("LIVE_DORMANT_VC12_JOIN_THROUGH_%d_BUSES_MIC_EXTERNAL_AND_PDC_PRESERVED_PASS\n",busCount);
}
// Regression: a live stereo strip already playing Deck A can be repatched
// to an authorized capture pair without muting the rest of the mixer.
static void verifyLiveDeckAndCaptureUseOneSelectedStrip() {
    Harness h(false,false,true,MainLatencyPolicy::independentChannels);
    const auto addFx=[&](ChannelId id) {
        ChannelEdit fx; fx.kind=ChannelEdit::Kind::addInsertReference;
        fx.id=id;fx.text="fixture-retained";return fx;
    };
    assert(h.roster.edit(h.roster.revision(),std::array{addFx(h.voice),addFx(h.music)}).ok());
    auto request=h.request;
    const DynamicSourcePatch deck{h.music,-1,-1,true,DynamicSourceKind::playerDeck,1};
    request.sources={{h.voice,0,1,true},deck};
    struct RackState {ChannelId voice,music;int voiceCalls=0,musicCalls=0;};
    auto bank=std::make_shared<RackState>(RackState{h.voice,h.music});
    const auto plan=[&](std::uint64_t rev,bool sourceEdit) {
        DynamicNativeSessionPublisher::FxPlan fx;
        fx.deviceEpoch=h.epoch;fx.graphRevision=rev;fx.sourceJoin=sourceEdit?h.music:ChannelId{};
        fx.owner=bank;fx.context=bank.get();
        fx.latency=+[](void* p,ChannelId id) noexcept {
            const auto& x=*static_cast<RackState*>(p);
            return id==x.voice?5253:id==x.music?256:0;
        };
        fx.render=+[](void* ptr,ChannelId id,float*,float*,int) noexcept {
            auto& x=*static_cast<RackState*>(ptr);
            if(id==x.voice)++x.voiceCalls;
            if(id==x.music)++x.musicCalls;
        };
        return fx;
    };
    assert(h.publisher.commit(h.roster,request,1,h.epoch,h.epoch,true,plan(2,false)).ok());
    assert(h.publisher.setExternalOutput(h.epoch,2,h.voice,2,3,8));
    std::array<float,Harness::frames> left,right;
    left.fill(.32f);right.fill(-.24f);
    const std::array blocks{DynamicPlayerPcmBlock{1,left.data(),right.data()}};
    DynamicProgrammeTap stream;stream.requested=h.voice;
    const auto render=[&]{return h.render(8,&stream,Harness::frames,false,blocks);};
    assert(render()&&render());
    const auto before=h.output;
    const std::vector<float> streamL(stream.left().begin(),stream.left().end());
    const std::vector<float> streamR(stream.right().begin(),stream.right().end());
    const auto stable=[&]{
        assert(h.output[2]==before[2]&&h.output[3]==before[3]);
        assert(stream.captured()==h.voice&&std::ranges::equal(streamL,stream.left())&&
               std::ranges::equal(streamR,stream.right()));
    };
    const auto apply=[&](std::uint64_t rev,bool valid) {
        return h.publisher.commit(h.roster,request,rev,h.epoch,h.epoch,false,
            plan(rev+1,true),false,true,nullptr,nullptr,true,{},0,[&]{return valid;},
            false,false,false,RetirementCommitMode::synchronous,{},8);
    };
    // Same physical stereo pair as the unrelated strip (e.g. two input
    // pins exposed by ASIO), but no cross-lane PDC in independent mode.
    request.sources[1]={h.music,0,1,true};
    assert(!apply(2,false).ok());
    assert(render()&&h.output==before);
    assert(apply(2,true).ok());
    const int oldVoiceCalls=bank->voiceCalls, oldMusicCalls=bank->musicCalls;
    assert(render());stable();
    assert(bank->voiceCalls==oldVoiceCalls+1&&bank->musicCalls==oldMusicCalls+1);
    for(int c:{0,1,6,7})assert(h.output[c].front()==before[c].front());
    assert(near(h.output[6].back(),h.input[0].back()));
    assert(near(h.output[7].back(),h.input[1].back()));
    assert(h.publisher.latencySamples(h.epoch,3)==5253);

    // Unpatch a running insert strip without losing its FX or another path.
    request.sources.pop_back();
    assert(apply(3,true).ok());
    assert(render());stable();
    assert(near(h.output[6].back(),0.f)&&near(h.output[7].back(),0.f));
    request.sources.push_back(deck);
    // A source transaction must never mutate an unrelated capture.
    request.sources[0].inputL=2;
    assert(!apply(4,true).ok());
    assert(render());stable();
    request.sources[0].inputL=0;
    assert(apply(4,true).ok());
    assert(render());stable();
    assert(near(h.output[6].back(),left.back())&&near(h.output[7].back(),right.back()));
    std::puts("LIVE_DECK_CAPTURE_NONE_ON_SAME_STRIP_WITH_OTHER_PCM_AND_FX_PRESERVED_PASS");
}

static void verifyApplicationPcmJoinsWithoutInterruptingMic() {
    using Ingress=armix::device::ApplicationPcmIngress;
    Harness h(true,false,false,MainLatencyPolicy::independentChannels);
    assert(h.roster.edit(h.roster.revision(),std::array{out(h.voice,h.main),out(h.music,h.main)}).ok());
    h.request.sources={{h.voice,0,1,true}};
    auto owner=std::make_shared<ChannelId>(h.voice);
    auto plan=[&](std::uint64_t revision,bool source){
        DynamicNativeSessionPublisher::FxPlan fx;
        fx.deviceEpoch=h.epoch;fx.graphRevision=revision;
        fx.owner=owner;fx.context=owner.get();
        if(source)fx.sourceJoin=h.music;
        fx.render=+[](void*,ChannelId,float*,float*,int) noexcept {};
        return fx;
    };
    assert(h.publisher.commit(h.roster,h.request,1,h.epoch,h.epoch,true,plan(2,false)).ok());
    assert(h.publisher.setExternalOutput(h.epoch,2,h.voice,2,3,8));
    DynamicProgrammeTap stream;stream.requested=h.voice;
    for(int i=0;i<4;++i)assert(h.render(8,&stream));
    const auto before=h.output;
    assert(before[0].back()>0.f&&before[2].back()>0.f);
    Ingress capture;
    assert(!capture.start());
    assert(capture.prepareDevice(Ingress::rate,Harness::frames)&&capture.start());
    std::array<float,Harness::frames> appL{},appR{};
    std::array<float,Ingress::capacity/2> packetL{},packetR{};
    packetL.fill(.12f);packetR.fill(.08f);
    assert(capture.pull(appL.data(),appR.data(),Harness::frames)); // generation fence
    assert(capture.push(packetL.data(),packetR.data(),packetL.size())==int(packetL.size()));
    auto withApp=h.request;
    withApp.sources.push_back({h.music,-1,-1,true,DynamicSourceKind::playerDeck,
                               armix::device::applicationSourceId});
    const auto handoff=[&](const DynamicGraphRequest& r,std::uint64_t rev) {
        return h.publisher.commit(h.roster,r,rev,h.epoch,h.epoch,false,plan(rev+1,true),
            false,true,nullptr,nullptr,true,{},0,[]{return true;},
            false,false,false,RetirementCommitMode::synchronous,{},8);
    };
    assert(handoff(withApp,2).ok());
    assert(capture.pull(appL.data(),appR.data(),Harness::frames));
    const std::array app{DynamicPlayerPcmBlock{armix::device::applicationSourceId,
                                               appL.data(),appR.data()}};
    assert(h.render(8,&stream,Harness::frames,false,app));
    assert(h.output[2]==before[2]&&h.output[3]==before[3]);
    assert(h.output[0].back()>before[0].back()&&h.output[1].back()>before[1].back());
    capture.stop();
    assert(!capture.pull(appL.data(),appR.data(),Harness::frames));
    assert(!capture.push(packetL.data(),packetR.data(),packetL.size()));
    assert(h.render(8,&stream)&&h.output==before);
    assert(capture.start());
    assert(capture.pull(appL.data(),appR.data(),Harness::frames));
    assert(std::all_of(appL.begin(),appL.end(),[](float v){return v==0.f;}));
    // The stopped app's private parking key preserves schedule and ties.
    // Even a graph caller accidentally submitting a parked PCM view cannot leak.
    auto parked=withApp;
    parked.sources.back().deckId=parkedApplicationPcmSourceId;
    assert(handoff(parked,3).ok());
    const std::array fakeParked{DynamicPlayerPcmBlock{parkedApplicationPcmSourceId,
                                                    packetL.data(),packetR.data()}};
    assert(h.render(8,&stream,Harness::frames,false,fakeParked)&&h.output==before);
    assert(handoff(withApp,4).ok());
    assert(h.render(8,&stream)&&h.output==before);
    auto physical=h.request;physical.sources.push_back({h.music,2,3,true});
    assert(handoff(physical,5).ok());
    assert(h.render(8,&stream)&&h.output[2]==before[2]&&h.output[3]==before[3]);
    capture.deviceStopped();
    assert(!capture.active()&&!capture.start());
    std::puts("LIVE_APPLICATION_CAPTURE_JOINS_WITHOUT_INTERRUPT_MAIN_MIC_EXT_OR_STREAM_PASS");
}
static void verifyNewWorkspaceCommitsSilenceWithoutDisarmingTheCallback() {
    Harness h;
    assert(h.render()&&h.render());
    const auto before=h.output;
    auto blank=h.request;blank.sources.clear();
    assert(h.roster.edit(h.roster.revision(),std::array{out(h.music,h.main)}).ok());
    DynamicNativeSessionPublisher::FxPlan fresh;
    auto owner=std::make_shared<int>(0);
    fresh.owner=owner;fresh.context=owner.get();fresh.deviceEpoch=h.epoch;fresh.graphRevision=2;
    fresh.render=+[](void*,ChannelId,float*,float*,int) noexcept {};
    const std::array mainPins{0,1};
    const DynamicNativeSessionPublisher::InitialExternalPlan sameMain{8,mainPins,{}};
    assert(!h.publisher.commitSilentWorkspace(h.roster,h.request,1,h.epoch,fresh,sameMain,[]{return true;}).ok());
    assert(!h.publisher.commitSilentWorkspace(h.roster,blank,1,h.epoch,fresh,sameMain,[]{return false;}).ok());
    assert(h.render()&&h.output==before); // cancelled New has no effect at all
    assert(h.publisher.commitSilentWorkspace(h.roster,blank,1,h.epoch,fresh,sameMain,[]{return true;}).ok());
    assert(h.render()); // same callback, valid silent mixer
    for(int c:{0,1})for(float sample:h.output[c])assert(sample==0.f);
    // The empty project remains armed and can take the first verified input.
    blank.sources={{h.music,2,3,true}};
    fresh.graphRevision=3;fresh.sourceJoin=h.music;
    assert(h.publisher.commit(h.roster,blank,2,h.epoch,h.epoch,false,fresh,false,true,
        nullptr,nullptr,true,{},0,[]{return true;},false,false,false,
        RetirementCommitMode::synchronous,{},8).ok());
    assert(h.render()&&h.render()&&h.output[0].back()>0.f&&h.output[1].back()>0.f);
    std::puts("SILENT_NEW_WORKSPACE_SAME_CALLBACK_REJECT_ROLLBACK_AND_FIRST_INPUT_PASS");
}

static void verifyExclusiveExternalBackendTakeover(){
    Harness h;
    auto mix=std::make_unique<ExternalStereoMix>();
    constexpr int n=Harness::frames;
    const ExternalStereoMix::Tickets tickets{101};
    assert(mix->install(h.epoch,std::array{ExternalStereoMix::Route{h.voice.value,0}},tickets));
    assert(h.render());
    const auto reference=h.output;
    const auto slice=[&](bool wantsHardware,bool wantsWorker){
        ExternalStereoMix::Block block(*mix,h.epoch,n);
        assert(h.render(8,nullptr,n,false,{},block.slice(0,n)));
        assert(h.output[0]==reference[0]&&h.output[1]==reference[1]);
        assert((h.output[4][n/2]!=0.f)==wantsHardware);
        bool published=false;
        block.finish(true,[&](unsigned output,std::uint64_t,std::uint64_t,const float* l,const float* r,int frames)noexcept {
            assert(output==0&&frames==n&&bool(l)==wantsWorker&&bool(r)==wantsWorker);
            if(l)assert(near(l[0],.25f)&&near(r[0],.10f));
            published=true;
        });
        assert(published);
    };
    slice(false,true); // old WASAPI is sounding while no ASIO proposal is accepted
    assert(!h.publisher.setExternalOutput(h.epoch+1,h.revision,h.voice,4,5,8));
    slice(false,true); // stale ASIO request cannot mute the current worker
    assert(h.publisher.setExternalOutput(h.epoch,h.revision,h.voice,4,5,8));
    slice(true,false); // old WASAPI plan lingers, but cannot double-send
    slice(true,false);
    assert(h.publisher.setExternalOutput(h.epoch,h.revision,h.voice,-1,-1,8));
    slice(true,false); // do not enqueue while ASIO still fades out
    slice(false,true);
    std::puts("EXT_BACKEND_TAKEOVER_NO_DUAL_PCM_MAIN_EXACT_PASS");
}

static void verifyBrowserOnlyExtToNative44100Endpoint(){
    using namespace armix::device;
    Harness h(true,false);
    // Runtime Browser is virtual deck 3. Its OUT is explicitly None;
    // EXT is the only selected destination, with no microphone assigned.
    auto request=h.request;
    request.sources={{h.music,-1,-1,true,DynamicSourceKind::playerDeck,3}};
    assert(h.publisher.commit(h.roster,request,1,h.epoch,h.epoch,true).ok());
    constexpr int frames=Harness::frames, sinkFrames=441;
    const auto sizing=ClockBridgeSizing::choose(48000.,44100.,480,sinkFrames,
        AdaptiveClockBridge::taps,32768,24.);
    AdaptiveClockBridge bridge;
    assert(sizing.valid&&bridge.prepare(48000.,44100.,2,32768,sizing.targetMs));
    auto mix=std::make_unique<ExternalStereoMix>();
    assert(mix->install(h.epoch,std::array{ExternalStereoMix::Route{h.music.value,0}},
        ExternalStereoMix::Tickets{101}));
    std::array<float,frames> l{},r{};
    l.fill(.22f);r.fill(-.11f);
    const std::array browser{DynamicPlayerPcmBlock{3,l.data(),r.data()}};
    std::array<float,sinkFrames> sinkL{},sinkR{};
    float* sink[]={sinkL.data(),sinkR.data()};
    const auto feed=[&]{
        ExternalStereoMix::Block block(*mix,h.epoch,frames);
        assert(h.render(2,nullptr,frames,false,browser,block.slice(0,frames)));
        assert(h.output[0].back()==0.f&&h.output[1].back()==0.f);
        block.finish(true,[&](unsigned output,std::uint64_t epoch,std::uint64_t ticket,
            const float* pl,const float* pr,int count) noexcept {
            assert(output==0&&epoch==h.epoch&&ticket==101&&pl&&pr);
            const float* in[]={pl,pr};
            assert(bridge.push(in,2,count)==count);
        });
    };
    for(int i=0;i<30;++i)feed();
    for(int tick=0;tick<24;++tick){
        // Two 441-frame sink periods per fifteen 64-frame source quanta.
        for(int i=0;i<7+tick%2;++i)feed();
        bridge.pull(sink,2,sinkFrames);
        assert(near(sinkL.back(),.22f,.001f)&&near(sinkR.back(),-.11f,.001f));
    }
    assert(bridge.status().underflowFrames==0&&bridge.status().overflowFrames==0);
    std::puts("BROWSER_SOURCE_ONLY_EXT_48K_TO_44100_MAIN_SILENT_PASS");
}

static void verifyEndpointPostFaderFanout(){
    Harness h;
    auto mix=std::make_unique<ExternalStereoMix>();
    constexpr int n=Harness::frames/2;
    const ExternalStereoMix::Tickets tickets{101,202};
    const std::array routes{ExternalStereoMix::Route{h.busA.value,0},
        ExternalStereoMix::Route{h.busB.value,0},ExternalStereoMix::Route{h.voice.value,1}};
    assert(mix->install(h.epoch,routes,tickets));
    assert(!mix->install(h.epoch,std::array{routes.front(),routes.front()},tickets)); // unchanged
    assert(!mix->install(h.epoch,std::array{ExternalStereoMix::Route{h.music.value,7}},tickets));
    assert(h.render());
    const auto reference=h.output;
    h.callsA=h.callsB=0;
    {
        ExternalStereoMix::Block block(*mix,h.epoch,2*n);
        for(int i=0;i<2;++i){
            assert(h.render(8,nullptr,n,false,{},block.slice(i*n,n)));
            for(int j=0;j<n;++j){assert(h.output[0][j]==reference[0][j]);assert(h.output[1][j]==reference[1][j]);}
        }
        assert(h.callsA==2&&h.callsB==2); // once per quantum despite three routed lanes
        unsigned published=0;
        block.finish(true,[&](unsigned endpoint,std::uint64_t epoch,std::uint64_t ticket,const float* l,const float* r,int count)noexcept{
            assert(epoch==h.epoch&&count==2*n&&endpoint<2&&ticket==tickets[endpoint]);
            assert(l&&r);
            for(int i=0;i<count;++i){
                assert(near(l[i],endpoint==0?.71f:.25f));
                assert(near(r[i],endpoint==0?.32f:.10f));
            }
            ++published;
        });
        assert(published==2); // exactly one frame block per endpoint clock
        block.finish(true,[&](unsigned,std::uint64_t,std::uint64_t,const float*,const float*,int)noexcept{assert(false);});
    }
    {
        ExternalStereoMix::Block block(*mix,h.epoch,n);
        assert(h.render(8,nullptr,n,false,{},block.slice(0,n)));
        unsigned silenced=0;
        block.finish(false,[&](unsigned,std::uint64_t,std::uint64_t,const float* l,const float* r,int)noexcept{
            assert(!l&&!r);++silenced;
        });
        assert(silenced==2); // failed callback can never publish partial PCM
    }
    {
        ExternalStereoMix::Block stale(*mix,h.epoch+1,n);
        assert(!stale.slice(0,n));
        stale.finish(true,[](unsigned,std::uint64_t,std::uint64_t,const float*,const float*,int)noexcept{assert(false);});
    }
    std::puts("EXT_WASAPI_PER_ENDPOINT_GRAPH_SUM_MAIN_UNCHANGED_PASS");
}

namespace {
struct WorkerString:std::string{
    using std::string::string;using std::string::operator=;
    bool isEmpty()const{return empty();}
    bool isNotEmpty()const{return !empty();}
};
// The bank uses only its production endpoint interface; this fixture tests
// lifecycle/accepted state, not Windows COM audio or hardware timing.
struct SimulatedEndpoint final {
    struct Device{unsigned id=0;std::string name{};bool valid()const{return id!=0;}};
    struct Result{std::uint64_t serial=0,epoch=0;WorkerString error;};
    static inline unsigned workersOpened=0,blocks=0;
    static inline bool rejectOpen=false;
    static inline float lastL=0.f,lastR=0.f;
    std::uint64_t serial=0,epoch=0,auth=0;
    std::optional<Result> result;
    void scan(){}
    auto inventory()const{return 1;}
    std::uint64_t connect(Device,const WorkerString&,std::uint64_t ep,double,int,bool keepVerifiedStream=false){
        const bool reuse=keepVerifiedStream&&ready(ep);
        if(!reuse)++workersOpened;
        ++serial;
        if(!reuse&&rejectOpen){result=Result{serial,ep,"device busy"};return serial;}
        epoch=ep;auth=serial;
        result=Result{serial,epoch,{}};
        return serial;
    }
    void clear(){epoch=auth=0;result.reset();}
    void invalidateSource()noexcept{epoch=auth=0;}
    auto takeResult(){return std::exchange(result,std::nullopt);}
    bool ready(std::uint64_t e)const noexcept{return capture(e)!=0;}
    std::uint64_t capture(std::uint64_t e)const noexcept{return e==epoch?auth:0;}
    void publish(std::uint64_t ep,std::uint64_t t,const float* l,const float* r,int) noexcept{
        if(ep==epoch&&t==auth){++blocks;lastL=l?*l:0.f;lastR=r?*r:0.f;}
    }
};
}
static void verifyEndpointWorkerHandoff(){
    SimulatedEndpoint::workersOpened=0;SimulatedEndpoint::blocks=0;
    SimulatedEndpoint::rejectOpen=false;
    using Bank=armix::device::PreparedExtOutputBank<SimulatedEndpoint>;
    auto bank=std::make_unique<Bank>();
    auto a=bank->open({1},"main",9,48000.,128);
    auto reused=bank->open({1},"main",9,48000.,128);
    assert(a&&reused.request==a.request&&reused.slot==a.slot&&SimulatedEndpoint::workersOpened==1);
    const std::array routes{Bank::Mix::Route{10,a.slot}};
    assert(!bank->install(9,routes)); // asynchronous ACK required
    bank->poll();
    assert(bank->state(a)&&!bank->state(a)->opening&&bank->state(a)->error.isEmpty());
    assert(bank->install(9,routes));
    SimulatedEndpoint::rejectOpen=true;
    auto rejected=bank->open({2},"main",9,48000.,128);
    assert(rejected&&rejected.slot!=a.slot);
    bank->poll();
    assert(bank->state(rejected)->error=="device busy");
    assert(!bank->install(9,std::array{Bank::Mix::Route{10,rejected.slot}}));
    {
        auto block=bank->begin(9,1);
        const auto tap=block.slice(0,1);assert(tap);
        float value=.25f;tap.consume(tap.context,10,&value,&value,1);
        bank->finish(block,true);
        assert(SimulatedEndpoint::blocks==1&&SimulatedEndpoint::lastL==.25f);
    }
    {
        auto block=bank->begin(9,1);
        const auto tap=block.slice(0,1);assert(tap);
        float value=.9f;tap.consume(tap.context,10,&value,&value,1);
        bank->invalidateSource(); // device restart while a block is in flight
        bank->finish(block,true);
        assert(SimulatedEndpoint::blocks==1); // old PCM cannot escape
    }
    bank->clear();
    assert(!bank->begin(9,1).slice(0,1));
    SimulatedEndpoint::rejectOpen=false;
    const auto raw=bank->open({1},"main",9,48000.,128);
    bank->poll();
    assert(raw&&bank->install(9,std::array{Bank::Mix::Route{10,raw.slot}}));
    auto inFlight=bank->begin(9,1);
    const auto tap=inFlight.slice(0,1);
    float pcm=.9f;tap.consume(tap.context,10,&pcm,&pcm,1);
    // Reproduce the case a live driver cannot be reopened on promotion.
    const auto opens=SimulatedEndpoint::workersOpened;
    SimulatedEndpoint::rejectOpen=true;
    const auto speaker=bank->open({1},"main",9,48000.,128,true);
    assert(speaker&&speaker.slot==raw.slot&&speaker.request!=raw.request);
    bank->finish(inFlight,true);
    assert(SimulatedEndpoint::blocks==1); // revoked raw producer ticket
    bank->poll();
    const auto contributor=bank->open({1},"main",9,48000.,128);
    assert(contributor&&contributor.request==speaker.request&&contributor.slot==speaker.slot);
    assert(!bank->install(9,std::array{Bank::Mix::Route{10,speaker.slot}})); // no raw fallback
    assert(bank->install(9,std::array{Bank::Mix::Route{10,speaker.slot}},speaker));
    assert(SimulatedEndpoint::workersOpened==opens);
    SimulatedEndpoint::rejectOpen=false;
    std::puts("EXT_WASAPI_ENDPOINT_REUSE_REJECT_ROLLBACK_EPOCH_REVOKE_PASS");
}

static void verifyMultiSpeakerEndpointWorkerReuse(){
    using Bank=armix::device::PreparedExtOutputBank<SimulatedEndpoint>;
    auto bank=std::make_unique<Bank>();
    SimulatedEndpoint::workersOpened=0;
    // EXT first on endpoint A; DLMS first on B. Repeat A for a second band.
    const auto extA=bank->open({1,"A"},"MAIN",9,48000.,128);
    bank->poll();
    const auto speakerB=bank->open({2,"B"},"MAIN",9,48000.,128,true);
    const auto speakerA=bank->open({1,"A"},"MAIN",9,48000.,128,true);
    assert(speakerA.slot==extA.slot&&speakerA.request!=extA.request&&speakerA.slot!=speakerB.slot);
    bank->poll();
    const auto secondBand=bank->open({1,"A"},"MAIN",9,48000.,128,true);
    const auto extB=bank->open({2,"B"},"MAIN",9,48000.,128);
    assert(secondBand.slot==speakerA.slot&&secondBand.request==speakerA.request);
    assert(extB.slot==speakerB.slot&&extB.request==speakerB.request);
    assert(SimulatedEndpoint::workersOpened==2); // physical open once per endpoint, either order
    std::array<std::pair<Bank::Choice,unsigned>,Bank::Mix::maxSpeakerLanes> speakerRoutes{};
    speakerRoutes[0]={speakerA,0};speakerRoutes[1]={secondBand,0};speakerRoutes[2]={speakerB,1};
    const std::array routes{Bank::Mix::Route{10,speakerA.slot},Bank::Mix::Route{11,extB.slot}};
    assert(bank->install(9,routes,{},{},0,speakerRoutes));
    const float left=.1f,right=.2f;
    {
        auto block=bank->begin(9,1);
        assert(block.laneStamp(0)==block.laneStamp(1)&&block.laneStamp(0)!=block.laneStamp(2));
        block.installSpeakerLanes(0,1,{&left,&left,&right});
        bank->finish(block,true);
    }
    // Compare the same endpoint and same stereo programme for both orders.
    // Keep actual sink published PCM in the assertion, not just slot equality.
    for(bool extFirst:{true,false}){
        bank->clear();
        SimulatedEndpoint::workersOpened=0;
        const auto first=bank->open({1,"A"},"MAIN",9,48000.,128,!extFirst);
        bank->poll();
        SimulatedEndpoint::rejectOpen=true;
        const auto second=bank->open({1,"A"},"MAIN",9,48000.,128,extFirst);
        bank->poll();
        assert(first.slot==second.slot&&SimulatedEndpoint::workersOpened==1);
        const auto* state=bank->state(second);
        assert(state&&state->speakerProtected&&!state->opening&&state->error.isEmpty());
        speakerRoutes={};
        speakerRoutes[0]={second,0};
        speakerRoutes[1]={second,1};
        assert(bank->install(9,std::array{Bank::Mix::Route{10,second.slot}},{},second,82,speakerRoutes));
        auto rendered=bank->begin(9,1);
        const float extL=.125f,extR=.25f;
        const auto send=rendered.slice(0,1);
        assert(send);
        send.consume(send.context,10,&extL,&extR,1);
        assert(*rendered.speakerLaneFeed(0,0,1)==extL);
        assert(*rendered.speakerLaneFeed(1,0,1)==extR);
        assert(rendered.usesProtectedMonitor(82)&&!rendered.monitor(82,&extL,&extR));
        rendered.addProtectedMonitor(82,0,1,&extL,&extR);
        assert(*rendered.speakerLaneFeed(0,0,1)==extL+extL&&*rendered.speakerLaneFeed(1,0,1)==extR+extR);
        rendered.installSpeakerLanes(0,1,{&left,&right});
        const auto before=SimulatedEndpoint::blocks;
        bank->finish(rendered,true);
        assert(SimulatedEndpoint::blocks==before+1);
        assert(SimulatedEndpoint::lastL==left&&SimulatedEndpoint::lastR==right);
        SimulatedEndpoint::rejectOpen=false;
    }
    std::puts("DLMS_WASAPI_TWO_ENDPOINTS_BOTH_ASSIGNMENT_ORDERS_WORKER_REUSE_PASS");
}

static void verifyMonitorAndExtShareOneEndpoint(){
    SimulatedEndpoint::workersOpened=0;SimulatedEndpoint::blocks=0;
    SimulatedEndpoint::rejectOpen=false;
    using Bank=armix::device::PreparedExtOutputBank<SimulatedEndpoint>;
    auto bank=std::make_unique<Bank>();
    const auto endpoint=bank->open({1,"Hi-Fi Cable Input"},"MAIN",9,48000.,128);
    bank->poll();
    const auto monitor=bank->plainReady({1,"Hi-Fi Cable Input"},9);
    assert(monitor&&monitor.request==endpoint.request);
    assert(!bank->plainReady({2,"Hi-Fi Cable Input"},9));
    assert(!bank->plainReady({1,"Hi-Fi Cable Output"},9));
    assert(!bank->plainReady({1,"Hi-Fi Cable Input"},10));
    const std::array ext{Bank::Mix::Route{20,endpoint.slot}};
    assert(bank->install(9,ext,{},monitor,31));
    const auto play=[&](float mon, float send, bool hardware, std::uint64_t generation){
        auto block=bank->begin(9,1);
        const auto tap=block.slice(0,1);assert(tap);
        tap.consume(tap.context,20,&send,&send,1);
        assert(block.monitor(generation,&mon,&mon)==(generation==31));
        bank->finish(block,hardware);
    };
    play(.4f,.2f,true,31); assert(SimulatedEndpoint::blocks==1&&std::abs(SimulatedEndpoint::lastL-.6f)<1.e-6f);
    play(.4f,.2f,false,31); assert(SimulatedEndpoint::blocks==2&&SimulatedEndpoint::lastL==.4f);
    play(.4f,.2f,true,32); assert(SimulatedEndpoint::blocks==3&&SimulatedEndpoint::lastL==.2f);
    // Deleting the last EXT route leaves the adopted MON destination live.
    assert(bank->install(9,{}, {},monitor,31));
    play(.4f,.9f,true,31); assert(SimulatedEndpoint::blocks==4&&SimulatedEndpoint::lastL==.4f);
    assert(SimulatedEndpoint::workersOpened==1);
    auto stale=bank->begin(9,1);
    const float sample=.75f;
    assert(stale.monitor(31,&sample,&sample));
    bank->invalidateSource();
    bank->finish(stale,true);
    assert(SimulatedEndpoint::blocks==4);
    const auto speaker=bank->open({1,"Hi-Fi Cable Input"},"MAIN",10,48000.,128,true);
    bank->poll();
    assert(speaker&&!bank->plainReady({1,"Hi-Fi Cable Input"},10));
    assert(!bank->install(10,{},{},speaker,32)); // no unconfigured protected MON
    assert(bank->install(10,{},speaker,speaker,32)); // same single protected writer
    assert(bank->plainReady({1,"Hi-Fi Cable Input"},10,true).request==speaker.request);
    auto protectedBlock=bank->begin(10,1);
    assert(protectedBlock.usesProtectedMonitor(32)&&!protectedBlock.monitor(32,&sample,&sample));
    protectedBlock.addProtectedMonitor(32,0,1,&sample,&sample);
    const auto raw=protectedBlock.speakerFeed(0,1);
    assert(raw[0]&&*raw[0]==sample);
    const float processed=.18f;
    protectedBlock.installSpeakerSlice(0,1,{&processed,&processed});
    bank->finish(protectedBlock,true);
    assert(SimulatedEndpoint::blocks==5&&SimulatedEndpoint::lastL==processed);
    assert(!bank->install(10,{},{},speaker,32)); // removed speaker plan cannot fall back to raw MON
    std::puts("MON_EXT_SINGLE_ENDPOINT_GENERATION_SUM_PASS");
}

static void verifyMonitorAndDlmsWithoutExtInEitherOrder(){
    using Bank=armix::device::PreparedExtOutputBank<SimulatedEndpoint>;
    auto bank=std::make_unique<Bank>();
    constexpr std::uint64_t ep=11,monitorTicket=891;
    for(bool monitorFirst:{true,false}){
        bank->clear();
        SimulatedEndpoint::workersOpened=0;SimulatedEndpoint::blocks=0;
        const auto initial=bank->open({9,"Speaker endpoint"},"MAIN",ep,48000.,128,!monitorFirst);
        bank->poll();
        if(monitorFirst)assert(bank->install(ep,{},{},initial,monitorTicket));
        const auto speaker=bank->open({9,"Speaker endpoint"},"MAIN",ep,48000.,128,true);
        bank->poll();
        assert(speaker&&speaker.slot==initial.slot&&SimulatedEndpoint::workersOpened==1);
        assert(bank->install(ep,{},speaker,speaker,monitorTicket));
        auto block=bank->begin(ep,1);
        const float customL=.39f,customR=.17f,filteredL=.08f,filteredR=.12f;
        assert(!block.monitor(monitorTicket,&customL,&customR)); // no raw path
        block.addProtectedMonitor(monitorTicket,0,1,&customL,&customR);
        const auto feed=block.speakerFeed(0,1);
        assert(feed[0]&&*feed[0]==customL&&feed[1]&&*feed[1]==customR);
        block.installSpeakerSlice(0,1,{&filteredL,&filteredR});
        assert(block.protectedMonitorRendered(monitorTicket));
        bank->finish(block,true);
        assert(SimulatedEndpoint::blocks==1&&
               SimulatedEndpoint::lastL==filteredL&&SimulatedEndpoint::lastR==filteredR);
    }
    std::puts("MON_DLMS_NO_EXT_BOTH_ORDERS_SINGLE_PROTECTED_ENDPOINT_PASS");
}
static void verifyDiscardOnlySameGraphNoPhysicalOutput(){
    Harness h(false,true,true);
    auto request=h.request;
    request.sources={{h.voice,0,1,true},
        {h.music,-1,-1,true,DynamicSourceKind::playerDeck,3}};
    assert(h.publisher.commit(h.roster,request,1,h.epoch,h.epoch,true).ok());
    assert(h.publisher.setExternalOutput(h.epoch,2,h.music,2,3,8));
    std::array<float,Harness::frames> l,r;
    l.fill(.19f);r.fill(-.08f);
    const std::array browser{DynamicPlayerPcmBlock{3,l.data(),r.data()}};
    assert(h.render(8,nullptr,Harness::frames,false,browser));
    const auto actualHardwareBuffers=h.output;
    const auto initialCallsB=h.callsB;
    DynamicNativeSessionPublisher::DiscardScratch scratch;
    auto fx=[&](ChannelId id,float* a,float* b,int n) noexcept {
        if(id!=h.busB)return;
        ++h.callsB;
        for(int i=0;i<n;++i){a[i]*=3.f;b[i]*=3.f;}
    };
    std::array<float,128> peaksL{},peaksR{};
    std::size_t meterCount=0;
    auto discard=[&](std::uint64_t epoch,std::uint64_t revision,int n=Harness::frames){
        meterCount=0;
        return h.publisher.renderDiscardOnly(epoch,revision,n,scratch,browser,fx,true,peaksL,peaksR,&meterCount);
    };
    {
        DynamicNativeSessionPublisher::CallbackRender hardwareOwnsGraph(h.publisher);
        assert(!discard(h.epoch,2));
    }
    assert(!discard(h.epoch+1,2));
    assert(!discard(h.epoch,1));
    assert(!discard(h.epoch,2,Harness::frames+1));
    assert(h.callsB==initialCallsB&&meterCount==0);
    // Drive the real PCM graph with a software-paced clock, not fake
    // hardware callbacks. The production lifecycle is exercised separately.
    armix::rt::PrimaryRenderClock owner;
    owner.hardwareStopped();
    const auto ticket=owner.tryStandby(owner.stoppedProof());
    assert(ticket);
    armix::rt::DiscardClockCadence cadence;
    constexpr unsigned rate=44100,frames=Harness::frames;
    constexpr std::uint64_t start=123456789;
    // A future no-I/O session must submit only good logical blocks to the
    // existing bounded recorder ingress; never run its file sink under lease.
    armix::editor::CaptureIngress<frames,4> recorder;
    assert(recorder.open(1));
    assert(!cadence.start(start,0,frames));
    assert(cadence.start(start,rate,frames));
    for(std::uint64_t block=1;block<=2000;++block){
        const auto next=start+block*frames*1000000000ull/rate;
        assert(cadence.nextDeadline()==next);
        assert(cadence.take(next-1)==0);
        const auto n=cadence.take(next);
        assert(n==frames&&cadence.take(next)==0);
        assert(!armix::rt::PrimaryRenderClock::Lease(owner));
        armix::rt::PrimaryRenderClock::Lease software(owner,ticket);
        assert(software&&discard(h.epoch,2,static_cast<int>(n)));
        if(block==1999||block==2000)
            assert(recorder.push(1,h.epoch,rate,scratch.left.data(),scratch.right.data(),n));
    }
    const auto late=cadence.nextDeadline()+40000000ull;
    assert(cadence.take(late)==frames&&cadence.take(late)==0);
    {
        armix::rt::PrimaryRenderClock::Lease software(owner,ticket);
        assert(software&&discard(h.epoch,2));
        owner.hardwareStarting();
        assert(!armix::rt::PrimaryRenderClock::Lease(owner));
    }
    assert(armix::rt::PrimaryRenderClock::Lease(owner));
    assert(!armix::rt::PrimaryRenderClock::Lease(owner,ticket));
    assert(h.callsB==initialCallsB+2001);
    // Expected output contains only the internal deck: physical VOICE is
    // connected in the same graph but no physical samples are admitted.
    assert(near(scratch.left[Harness::frames-1],.57f)&&
           near(scratch.right[Harness::frames-1],-.24f));
    const auto* routing=h.publisher.acceptedRouting(h.epoch,2);
    assert(routing&&meterCount==routing->channels.size());
    for(std::size_t i=0;i<meterCount;++i){
        if(routing->channels[i].id==h.voice)assert(peaksL[i]==0.f&&peaksR[i]==0.f);
        if(routing->channels[i].id==h.main)assert(near(peaksL[i],.57f)&&near(peaksR[i],.24f));
    }
    assert(h.output==actualHardwareBuffers);
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=std::filesystem::temp_directory_path()/("armix-discard-rec-"+std::to_string(stamp));
    assert(std::filesystem::create_directory(root));
    {
        armix::editor::RecordingFileSink sink;
        assert(sink.begin(root,1));
        recorder.close();
        while(const auto* b=recorder.front()){
            assert(sink.append(*b));
            recorder.consume();
        }
        assert(recorder.closedAndDrained()&&sink.finish()&&sink.sealed().size()==1);
        armix::editor::OwnedWav24Reader wav(sink.sealed()[0].file);
        assert(wav.valid()&&wav.frames()==2*frames&&wav.rate()==rate);
        std::array<float,2*frames> recL{},recR{};
        assert(wav.read(0,static_cast<int>(recL.size()),recL.data(),recR.data()));
        for(std::size_t i=0;i<recL.size();++i)
            assert(near(recL[i],.57f,.000002f)&&near(recR[i],-.24f,.000002f));
        assert(sink.sealed()[0].clipped==0&&sink.sealed()[0].nonFinite==0);
    }
    assert(std::filesystem::remove_all(root)>0);
    std::puts("BROWSER_DISCARD_GRAPH_POST_FX_STEREO_WAV_FIXTURE_PASS");
    assert(h.render(8,nullptr,Harness::frames,false,browser));
    assert(h.callsB==initialCallsB+2002);
    // Exercise the actual timed worker doing graph PCM, including a START
    // during a leased block. A bounded test latch makes the race deterministic.
    using namespace std::chrono_literals;
    armix::rt::DiscardRenderWorker worker;
    const auto hardwareAfterReturn=h.output;
    owner.hardwareStopped();
    const auto timed=owner.tryStandby(owner.stoppedProof());
    std::atomic<bool> inBlock{false},released{false};
    assert(worker.start(owner,timed,48000,Harness::frames,[&](int n) noexcept {
        inBlock.store(true,std::memory_order_release);
        const auto limit=std::chrono::steady_clock::now()+2s;
        while(!released.load(std::memory_order_acquire)&&std::chrono::steady_clock::now()<limit)
            std::this_thread::yield();
        return discard(h.epoch,2,n);
    }));
    const auto limit=std::chrono::steady_clock::now()+2s;
    while(!inBlock.load(std::memory_order_acquire)&&std::chrono::steady_clock::now()<limit)
        std::this_thread::sleep_for(1ms);
    assert(inBlock.load(std::memory_order_acquire));
    owner.hardwareStarting();
    assert(!armix::rt::PrimaryRenderClock::Lease(owner));
    released.store(true,std::memory_order_release);
    worker.stopAndJoin();
    assert(armix::rt::PrimaryRenderClock::Lease(owner));
    assert(!armix::rt::PrimaryRenderClock::Lease(owner,timed));
    assert(h.callsB==initialCallsB+2003);
    assert(h.output==hardwareAfterReturn);
    std::puts("DISCARD_ONLY_VIRTUAL_PCM_SINGLE_RENDER_AND_NO_HARDWARE_WRITES_PASS");
}

static void verifySelectedTracksCommitInOnePublication() {
    Harness h;
    // Add a second target with no device source. MUSIC is not selected.
    const auto added=h.roster.edit(h.roster.revision(),std::array{add(1,ChannelRole::input,"Spare")});
    assert(added.ok()&&added.createdIds.size()==1);
    const auto spare=added.createdIds.front();
    auto installed=h.publisher.commit(h.roster,h.request,1,h.epoch,h.epoch,true);
    assert(installed.ok()&&installed.revision==2);
    assert(h.render());
    const auto oldMix=h.output[0][0];
    const auto oldRoster=h.roster.revision();
    assert(h.roster.removeInputsAndDisconnect(oldRoster,std::array{h.voice,spare}).ok());
    assert(h.roster.revision()==oldRoster+1&&h.roster.find(h.music)&&h.roster.find(h.main));
    std::erase_if(h.request.sources,[&](const auto& source){return source.id==h.voice;});
    auto result=h.publisher.commit(h.roster,h.request,installed.revision,h.epoch,h.epoch,true);
    assert(result.ok()&&result.revision==installed.revision+1);
    assert(h.render());
    assert(h.output[0][0]>0.f&&h.output[0][0]<oldMix);
}

int main() {
    verifySelectedTracksCommitInOnePublication();
    verifyDiscardOnlySameGraphNoPhysicalOutput();
    verifyMonitorAndDlmsWithoutExtInEitherOrder();
    verifyMonitorAndExtShareOneEndpoint();
    verifyAuxExtLimiterIsolatedAndZeroLookahead();
    verifyEndpointWorkerHandoff();
    verifyMultiSpeakerEndpointWorkerReuse();
    verifyEndpointPostFaderFanout();
    verifyBrowserOnlyExtToNative44100Endpoint();
    verifyExclusiveExternalBackendTakeover();
    verifyLiveDeckAndCaptureUseOneSelectedStrip();
    verifyApplicationPcmJoinsWithoutInterruptingMic();
    for(int n=0;n<=2;++n)verifyDormantMusicWakesWhileMicKeepsItsLatencyAndOutput(n);
    verifyNewWorkspaceCommitsSilenceWithoutDisarmingTheCallback();
    verifyMainRemapKeepsTheProgramTap();
    verifySafePhysicalInputEditPreservesTheOtherPath();
    verifyMonitorRemapNeverFadesIndependentSinks();
    verifyRackArchiveLocalContinuity();
    verifyMissingMonitorAndReadbackRecovery();
    verifyWholeCallbackProgramme();
    verifyIndependentProgrammeTap();
    verifyAssignBeforeSourceAndRestore();
    verifyExplicitGlobalTransactionReleasesExternalAndSecondaryPcm();
    verifyLogicalPairReservations();
    verifyAtomicInitialExternalPlan();
    verifyIndependentBusPcmAndOncePerFx();
    verifyAtomicExternalTargetBatch();
    verifyLiveUnassignKeepsOtherTracksSampleExact();
    verifyCoherentPhysicalSourceBatch();
    verifyDisconnectedZeroDelayTapThenWake();
    verifyEightPinIsolationAndAppliedReadback();
    verifyFourPinMainAndOneBus();
    verifyFailClosedAllPhysicalOutputBuffers();
    verifyAliasedCallbackPinFailsClosed();
    verifyCrossExternalAliasFailsClosedAndRecovers();
    verifyMissingExternalPinStaysLocal();
    verifyNonFiniteCaptureStaysLocal();
    verifyCurrentEpochRejectedQuantumRevokesPhysicalReadback();
    verifyMainOnlyMuteAndFullGraphTransitions();
    verifyLegacyMoveKeepsOtherSinksLive();
    verifySourceOnlyAndSharedSums();
    verifyTwoExtSourcesJoinOneProtectedSpeakerPair();
    verifyWasapiSpeakerSumAndWrongTicketSilence();
    verifyMultipleDlmsWasapiDestinations();
    verifyLiveFaderMuteAnd2PortBounds();
    std::puts("O1 physical external OUT: independent PCM, SRC ONLY, gain/mute, shared sum and stale target PASS");
    return 0;
}
