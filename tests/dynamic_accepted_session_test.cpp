// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/DynamicAcceptedSession.h"
#include "../engine/core/NativeSourceStatusIndex.h"
#include "auto_ducker_core_cases.h"
#include "../engine/core/RealtimeSlew64.h"
#include <array>
#if defined(NDEBUG)
#undef NDEBUG // Native Release CTest must actually run assertions.
#endif
#include <cassert>
#include <cmath>
#include <limits>
#include <cstdio>
#include <vector>

using namespace armix::mixer;
static bool near(float a,float b,float eps=3e-5f) {
    return std::abs(a-b)<eps;
}
static ChannelEdit add(std::size_t position,ChannelRole role,const char* name,
                       ProcessingFormat format=ProcessingFormat::mono) {
    ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=position;
    e.role=role;e.format=format;e.text=name;return e;
}
static ChannelEdit output(ChannelId from,ChannelId to) {
    ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;
    e.id=from;e.target=to;return e;
}
static ChannelEdit send(ChannelId from,ChannelId to,float gain,bool pre=false) {
    ChannelEdit e;e.kind=ChannelEdit::Kind::addSendReference;
    e.id=from;e.target=to;e.value=gain;e.preFader=pre;return e;
}

// Real PCM SEND ON/OFF: mute one parallel edge without deleting the cable,
// changing its gain/tap, or affecting the source channel's MAIN contribution.
static void verifyPerEdgeSendEnablePcm() {
    constexpr std::uint64_t epoch=9422;
    DynamicAcceptedSession session;
    DynamicGraphRequest req;req.physicalInputs=1;req.maxFrames=64;
    const std::array<ChannelEdit,3> channels{
        add(0,ChannelRole::input,"VOICE"),
        add(1,ChannelRole::fxReturn,"WET",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
    };
    auto a=session.edit(0,0,channels,req,epoch,epoch,true);
    assert(a.ok());
    const auto voice=a.edit.createdIds[0];
    const auto wet=a.edit.createdIds[1];
    const auto main=a.edit.createdIds[2];
    const std::array<ChannelEdit,3> links{
        output(voice,main),output(wet,main),send(voice,wet,.5f,true)
    };
    req.sources={{voice,0,-1,false}};
    a=session.edit(1,1,links,req,epoch,epoch,true);
    assert(a.ok());
    const auto* row=session.acceptedRoster().find(voice);
    assert(row && row->sends.size()==2);
    const auto edge=std::find_if(row->sends.begin(),row->sends.end(),
        [&](const auto& e){return e.destination==wet && !e.primaryOutput;});
    assert(edge!=row->sends.end() && edge->enabled);
    const auto edgeId=edge->edgeId;
    std::array<float,64> input{},l{},r{};input.fill(.5f);
    const float* pins[]{input.data()};
    const auto fx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&](int frames=64){
        return session.render(epoch,pins,1,l.data(),r.data(),frames,false,fx);
    };
    assert(render());
    const float withSend=l[63];
    assert(withSend>.35f);
    ChannelEdit off;off.kind=ChannelEdit::Kind::setSendEnabled;
    off.id=voice;off.sendEdgeId=edgeId;off.enabled=false;
    const std::array<ChannelEdit,1> disable{off};
    a=session.edit(2,2,disable,req,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==3);
    row=session.acceptedRoster().find(voice);
    const auto offEdge=std::find_if(row->sends.begin(),row->sends.end(),
        [&](const auto& e){return e.edgeId==edgeId;});
    assert(offEdge!=row->sends.end() && !offEdge->enabled &&
           offEdge->gain==.5f && offEdge->preFader);
    // Disabled SEND stores its prior gain; no accidental auto-enable.
    assert(session.acceptedRoster().find(voice)->sends.back().gain==.5f);
    assert(render());
    const float withoutSend=l[63];
    assert(withoutSend>.1f && withoutSend<withSend);
    auto on=off;on.enabled=true;
    const std::array<ChannelEdit,1> enable{on};
    a=session.edit(3,3,enable,req,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==4);
    row=session.acceptedRoster().find(voice);
    const auto onEdge=std::find_if(row->sends.begin(),row->sends.end(),
        [&](const auto& e){return e.edgeId==edgeId;});
    assert(onEdge!=row->sends.end() && onEdge->enabled &&
           onEdge->gain==.5f && onEdge->preFader);
    assert(render() && near(l[63],withSend,1e-4f));
    // Toggle the same EdgeId LIVE without a graph revision or WIRE removal.
    assert(!session.setLiveSendEnabled(epoch-1,4,voice,edgeId,false));
    assert(!session.setLiveSendEnabled(epoch,3,voice,edgeId,false));
    assert(session.setLiveSendEnabled(epoch,4,voice,edgeId,false));
    assert(session.acceptedGraphRevision()==4);
    assert(!session.acceptedRoster().find(voice)->sends.back().enabled);
    const auto* accepted=session.acceptedRouting(epoch,4);
    assert(accepted);
    const auto routingEdge=std::find_if(accepted->edges.begin(),accepted->edges.end(),
        [&](const auto& e){return e.edgeId==edgeId;});
    assert(routingEdge!=accepted->edges.end() && !routingEdge->enabled);
    // Disabled SEND stores its prior gain; no accidental auto-enable.
    assert(session.acceptedRoster().find(voice)->sends.back().gain==.5f);
    assert(render(4));
    const float liveOff=l[3];
    assert(liveOff>withoutSend && liveOff<withSend);
    assert(render(60) && near(l[59],withoutSend,1e-4f));
    assert(session.setLiveSendEnabled(epoch,4,voice,edgeId,true));
    assert(session.acceptedRoster().find(voice)->sends.back().enabled);
    assert(render(4) && l[3]>withoutSend && l[3]<withSend);
    assert(render(60) && near(l[59],withSend,1e-4f));
    assert(session.acceptedGraphRevision()==4);
    // PRE_FADER is AFTER FX and BEFORE the source channel fader.
    // With source fader fully closed, wet PRE remains; POST must go silent.
    assert(session.setLiveMix(epoch,4,voice,0.f,0.f));
    assert(render());
    const float truePre=l[63];
    assert(truePre>.01f && truePre<withSend);
    ChannelEdit retap;retap.kind=ChannelEdit::Kind::setSendTap;
    retap.id=voice;retap.sendEdgeId=edgeId;retap.preFader=false;
    const std::array<ChannelEdit,1> post{retap};
    a=session.edit(4,4,post,req,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==5);
    row=session.acceptedRoster().find(voice);
    const auto moved=std::find_if(row->sends.begin(),row->sends.end(),
        [&](const auto& e){return e.edgeId==edgeId;});
    assert(moved!=row->sends.end() && !moved->preFader &&
           moved->enabled && moved->gain==.5f);
    assert(render() && near(l[63],0.f,1e-5f));
    // Reject primary tap edits and keep the accepted revision/audio intact.
    const auto primary=std::find_if(row->sends.begin(),row->sends.end(),
        [&](const auto& e){return e.primaryOutput;});
    assert(primary!=row->sends.end());
    retap.sendEdgeId=primary->edgeId;retap.preFader=true;
    const std::array<ChannelEdit,1> illegal{retap};
    a=session.edit(5,5,illegal,req,epoch,epoch,true);
    assert(!a.ok() && session.acceptedGraphRevision()==5);
    assert(render() && near(l[63],0.f,1e-5f));
    session.unpublish();session.pollRetirement();
}

// Digital input trim must precede nonlinear FX, with callback-continuous
// sample smoothing and a stable ChannelId during live parameter changes.
static void verifyDigitalInputGainBeforeFxPcm() {
    constexpr std::uint64_t epoch=9442;
    DynamicAcceptedSession session;
    DynamicGraphRequest req;req.physicalInputs=1;req.maxFrames=64;
    const std::array<ChannelEdit,2> setup{
        add(0,ChannelRole::input,"MIC"),
        add(1,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
    };
    auto a=session.edit(0,0,setup,req,epoch,epoch,true);
    assert(a.ok());
    const auto mic=a.edit.createdIds[0];
    const auto main=a.edit.createdIds[1];
    const std::array<ChannelEdit,1> link{output(mic,main)};
    req.sources={{mic,0,-1,false}};
    a=session.edit(1,1,link,req,epoch,epoch,true);
    assert(a.ok());
    std::array<float,64> input{},l{},r{};input.fill(.25f);
    const float* pins[]{input.data()};
    const auto square=[&](ChannelId ch,float* left,float* right,int n) noexcept {
        if(ch!=mic)return;
        for(int i=0;i<n;++i){left[i]*=left[i];right[i]*=right[i];}
    };
    const auto render=[&](int frames){
        return session.render(epoch,pins,1,l.data(),r.data(),frames,false,square);
    };
    assert(render(64));
    const float original=l[63];
    assert(near(original,.25f*.25f*.70710678f,1e-4f));
    assert(!session.setLiveInputGain(epoch-1,2,mic,2.f));
    assert(!session.setLiveInputGain(epoch,1,mic,2.f));
    assert(!session.setLiveInputGain(epoch,2,main,2.f));
    assert(!session.setLiveInputGain(epoch,2,mic,17.f));
    assert(session.setLiveInputGain(epoch,2,mic,2.f));
    assert(session.acceptedRoster().find(mic)->inputGainLinear==2.f);
    assert(render(4));
    assert(l[3]>original && l[3]<original*4.f);
    assert(render(60));
    // Gain x2 BEFORE square-law FX gives x4 PCM, not x2 (post-FX bug).
    assert(near(l[59],original*4.f,1e-4f));
    // A subsequent graph edit must preserve the accepted input gain.
    ChannelEdit rename;rename.kind=ChannelEdit::Kind::rename;
    rename.id=mic;rename.text="MIC NEW NAME";
    const std::array<ChannelEdit,1> change{rename};
    a=session.edit(2,2,change,req,epoch,epoch,true);
    assert(a.ok() && session.acceptedRoster().find(mic)->inputGainLinear==2.f);
    assert(render(64));
    assert(near(l[63],original*4.f,1e-4f));
    session.unpublish();session.pollRetirement();
}

// Real input samples, not a GUI flag. Compare at the pre-insert boundary
// and keep a second channel feeding MAIN throughout both 64-sample slews.
static void verifyInputPolarityPcm() {
    constexpr std::uint64_t epoch=9424;
    DynamicAcceptedSession session;
    DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=64;
    const std::array setup{add(0,ChannelRole::input,"A",ProcessingFormat::stereo),
        add(1,ChannelRole::input,"B",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    auto a=session.edit(0,0,setup,req,epoch,epoch,true);assert(a.ok());
    const auto first=a.edit.createdIds[0],other=a.edit.createdIds[1],main=a.edit.createdIds[2];
    req.sources={{first,0,1,true},{other,2,3,true}};
    const std::array links{output(first,main),output(other,main)};
    a=session.edit(1,1,links,req,epoch,epoch,true);assert(a.ok());
    std::array<float,64> inL{},inR{},otherL{},otherR{},outL{},outR{},preL{},preR{};
    inL.fill(.25f);inR.fill(-.125f);otherL.fill(.125f);otherR.fill(.25f);
    const float* pins[]{inL.data(),inR.data(),otherL.data(),otherR.data()};
    const auto capture=[&](ChannelId ch,float* l,float* r,int n) noexcept {
        if(ch==first){std::copy_n(l,n,preL.data());std::copy_n(r,n,preR.data());}
        else if(ch==other)for(int i=0;i<n;++i){assert(l[i]==.125f&&r[i]==.25f);}
    };
    auto render=[&](int n){assert(session.render(epoch,pins,4,outL.data(),outR.data(),n,false,capture));};
    render(64);assert(preL.back()==.25f&&preR.back()==-.125f);
    const auto originalL=outL.back(),originalR=outR.back();
    assert(!session.setLiveInputPolarity(epoch-1,2,first,true));
    assert(!session.setLiveInputPolarity(epoch,1,first,true));
    assert(!session.setLiveInputPolarity(epoch,2,main,true));
    assert(session.setLiveInputPolarity(epoch,2,first,true));
    assert(session.acceptedRoster().find(first)->polarityInverted);
    render(4);assert(preL[3]>0.f&&preL[3]<.25f);
    render(60);assert(preL[59]==-.25f&&preR[59]==.125f);
    assert(near(outL[59],originalL-.5f)&&near(outR[59],originalR+.25f));
    assert(session.setLiveInputGain(epoch,2,first,.5f));
    render(64);assert(preL.back()==-.125f&&preR.back()==.0625f);
    ChannelEdit rename;rename.kind=ChannelEdit::Kind::rename;rename.id=first;rename.text="A new name";
    const std::array edit{rename};
    a=session.edit(2,2,edit,req,epoch,epoch,true);assert(a.ok());
    render(64);assert(preL.back()==-.125f&&preR.back()==.0625f);
    assert(session.setLiveInputPolarity(epoch,3,first,false));
    render(64);assert(preL.back()==.125f&&preR.back()==-.0625f);
    session.unpublish();session.pollRetirement();
}

static void verifyRealtimeSlewAndNativeChannelIdContinuousControls() {
    using armix::dsp::RealtimeSlew64;
    // Sub-64 variable callbacks must not finish a 64-sample gesture in 4
    // frames. Coalescing multiple UI writes before a read keeps latest goal.
    RealtimeSlew64 s;
    s.reset(1.f);
    s.retarget(.2f);
    s.retarget(.5f); // replaces the old unrendered target; no queue buildup
    for(int i=0;i<4;++i)s.next();
    assert(near(s.current,1.f-(.5f*4.f/64.f)));
    for(int i=0;i<16;++i)s.next();
    assert(near(s.current,1.f-(.5f*20.f/64.f)));
    for(int i=0;i<32;++i)s.next();
    assert(near(s.current,1.f-(.5f*52.f/64.f)));
    for(int i=0;i<12;++i)s.next();
    assert(s.remaining==0 && s.current==.5f);
    s.retarget(0.f);
    for(int i=0;i<20;++i)s.next();
    const float applied=s.current;
    s.retarget(.75f); // reverse while in flight; no jump on target update
    assert(s.current==applied);
    assert(s.next()>applied);
    for(int i=1;i<64;++i)s.next();
    assert(s.current==.75f && s.remaining==0);

    // The approved GUI sends ChannelId-keyed realtime moves. Verify actual
    // PCM through GROUP-compatible Main, PRE wet Return and POST Monitor,
    // not a disconnected smoothing helper or browser-only fixture.
    DynamicAcceptedSession session;
    constexpr std::uint64_t epoch=9401;
    DynamicGraphRequest route;
    route.physicalInputs=1;
    route.maxFrames=64;
    std::array<ChannelEdit,4> creates{
        add(0,ChannelRole::input,"VOICE"),
        add(1,ChannelRole::fxReturn,"WET",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(3,ChannelRole::monitor,"CUE",ProcessingFormat::stereo)
    };
    auto a=session.edit(0,0,creates,route,epoch,epoch,true);
    assert(a.ok());
    const auto voice=a.edit.createdIds[0];
    const auto wet=a.edit.createdIds[1];
    const auto main=a.edit.createdIds[2];
    const auto cue=a.edit.createdIds[3];
    std::array<ChannelEdit,4> links{
        output(voice,main),
        output(wet,main),
        send(voice,wet,.5f,true),
        send(voice,cue,.5f,false)
    };
    route.sources={{voice,0,-1,false}};
    a=session.edit(1,1,links,route,epoch,epoch,true);
    assert(a.ok()&&session.acceptedGraphRevision()==2);
    std::array<float,64> input{},outL{},outR{},cueL{},cueR{};
    input.fill(.5f);
    const float* pins[]{input.data()};
    const auto fx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&](int n) {
        return session.render(epoch,pins,1,outL.data(),outR.data(),n,
                              false,fx,cueL.data(),cueR.data());
    };
    assert(render(64));
    const float initialMain=outL[63];
    const float initialCue=cueL[63];
    assert(initialMain>.1f && initialCue>.01f);
    assert(session.setLiveMix(epoch,2,voice,0.f,0.f));
    assert(session.setLiveParallelSend(epoch,2,voice,wet,true,0.f));
    assert(session.setLiveParallelSend(epoch,2,voice,cue,false,0.f));
    // PRE send, POST send and channel fader must all advance across
    // 4+16+32+12 (one complete ramp), not finish on the FIRST 4 samples.
    assert(render(4));
    const float after4=outL[3],cue4=cueL[3];
    assert(after4>0.f && after4<initialMain);
    assert(cue4>0.f && cue4<initialCue);
    assert(render(16));
    const float after20=outL[15],cue20=cueL[15];
    assert(after20>0.f && after20<after4);
    assert(cue20>0.f && cue20<cue4);
    assert(render(32));
    assert(outL[31]<after20 && cueL[31]<cue20);
    assert(render(12));
    assert(near(outL[11],0.f,0.0001f));
    assert(near(outR[11],0.f,0.0001f));
    assert(near(cueL[11],0.f,0.0001f));
    assert(near(cueR[11],0.f,0.0001f));
    assert(session.acceptedGraphRevision()==2);
    // Rapid fader drags are naturally last-target-wins: no event queue,
    // structural graph recompile, callback heap or retained stale controls.
    // 4096 high-rate gestures all collapse into ONE latest atomic target.
    // This is a CPU/heap-bounded CONTROL lookup, not a 4096-event RT FIFO.
    for(int i=0;i<4096;++i)
        assert(session.setLiveMix(epoch,2,voice,(i&1)?.8f:.2f,0.f));
    assert(!session.setLiveMix(epoch,2,ChannelId{999999},1.f,0.f));
    assert(!session.setLiveParallelSend(epoch,2,ChannelId{999999},wet,true,.5f));
    assert(render(4));
    assert(outL[3]>0.f);
    assert(render(60));
    constexpr float center=.7071067811865475f;
    assert(near(outL[59],.5f*.8f*center,0.0001f));
    assert(!session.setLiveMix(epoch,1,voice,1.f,0.f));
    assert(!session.setLiveParallelSend(epoch-1,2,voice,wet,true,1.f));
    assert(session.acceptedGraphRevision()==2);
    session.unpublish();
    session.pollRetirement();
}

// Native WIRE PCM regression: source OUT → Group → MAIN must be an
// exclusive serial route, not two dry feeds. Rejected feedback preserves the
// previous audible graph. Disconnect really removes primary audio.
static void verifyConsoleWirePrimaryOutputPcm() {
    constexpr std::uint64_t epoch=9751;
    constexpr float center=.7071067811865475f;
    DynamicAcceptedSession session;
    DynamicGraphRequest request;
    request.physicalInputs=1;request.maxFrames=64;
    const std::array<ChannelEdit,3> created{
        add(0,ChannelRole::input,"CH11"),
        add(1,ChannelRole::group,"VOICE GROUP",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
    };
    auto result=session.edit(0,0,created,request,epoch,epoch,true);
    assert(result.ok()&&result.edit.createdIds.size()==3);
    const auto ch=result.edit.createdIds[0];
    const auto group=result.edit.createdIds[1];
    const auto main=result.edit.createdIds[2];
    const std::array<ChannelEdit,2> first{
        output(ch,main),output(group,main)
    };
    request.sources={{ch,0,-1,false}};
    result=session.edit(1,1,first,request,epoch,epoch,true);
    assert(result.ok()&&result.graphRevision==2);
    std::array<float,64> audio{},left{},right{};
    audio.fill(.35f);
    const float* inputs[]{audio.data()};
    const auto noFx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&]{
        return session.render(epoch,inputs,1,left.data(),right.data(),64,false,noFx);
    };
    assert(render()&&near(left[63],.35f*center,1e-4f));
    const std::array<ChannelEdit,1> routeGroup{output(ch,group)};
    result=session.edit(session.acceptedRosterRevision(),2,routeGroup,
                        request,epoch,epoch,true);
    assert(result.ok()&&session.acceptedGraphRevision()==3);
    const auto* graph=session.acceptedRouting(epoch,3);
    assert(graph&&graph->find(ch)->primaryOutput==group);
    assert(graph->find(group)->primaryOutput==main);
    assert(render()&&near(left[63],.35f*center,1e-4f));

    // Group -> CH11 while CH11 -> Group is cyclic. A rejected native
    // publication must preserve CH11 -> Group -> MAIN and real PCM.
    const std::array<ChannelEdit,1> feedback{output(group,ch)};
    const auto rejected=session.edit(session.acceptedRosterRevision(),3,
                                     feedback,request,epoch,epoch,true);
    assert(!rejected.ok()&&session.acceptedGraphRevision()==3);
    assert(session.acceptedRouting(epoch,3)->find(group)->primaryOutput==main);
    assert(render()&&near(left[63],.35f*center,1e-4f));
    const std::array<ChannelEdit,1> disconnected{output(ch,ChannelId{})};
    result=session.edit(session.acceptedRosterRevision(),3,disconnected,
                        request,epoch,epoch,true);
    assert(result.ok()&&session.acceptedGraphRevision()==4);
    assert(!session.acceptedRouting(epoch,4)->find(ch)->primaryOutput.value);
    assert(render()&&near(left[63],0.f,1e-5f));
    // Reconnect to the same real Group, with exactly one primary route.
    result=session.edit(session.acceptedRosterRevision(),4,routeGroup,
                        request,epoch,epoch,true);
    assert(result.ok()&&session.acceptedGraphRevision()==5);
    assert(render()&&near(left[63],.35f*center,1e-4f));
    session.unpublish();
    session.pollRetirement();
}


// Native WIRE-first acceptance: exactly ONE immutable PCM graph owner.
// Direct, nested and reconvergent paths process within the SAME sample block;
// exact edgeId detach only affects its source, rejected DAG stays audible.
static void verifyAtomicWireTransactionAndZeroSampleHops() {
    constexpr std::uint64_t epoch=9909;
    constexpr float center=.7071067811865475f;
    DynamicAcceptedSession session;
    DynamicGraphRequest physical;
    physical.physicalInputs=1;physical.maxFrames=64;
    const std::array<ChannelEdit,4> create{
        add(0,ChannelRole::input,"INPUT"),
        add(1,ChannelRole::input,"SUM 1",ProcessingFormat::stereo),
        add(2,ChannelRole::input,"SUM 2",ProcessingFormat::stereo),
        add(3,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
    };
    auto a=session.edit(0,0,create,physical,epoch,epoch,true);
    assert(a.ok() && a.edit.createdIds.size()==4);
    const auto one=a.edit.createdIds[0],two=a.edit.createdIds[1];
    const auto three=a.edit.createdIds[2],main=a.edit.createdIds[3];
    physical.sources={{one,0,-1,false}};
    auto connect=[](ChannelId from,ChannelId to,float gain=1.f) {
        WireChange w;w.kind=WireChange::Kind::connect;w.from=from;
        w.to=to;w.gain=gain;return w;
    };
    auto routeOnly=[](ChannelId from,ChannelId to) {
        WireChange w;w.kind=WireChange::Kind::routeOnly;
        w.from=from;w.to=to;return w;
    };
    auto remove=[](ChannelId from,std::uint64_t id) {
        WireChange w;w.kind=WireChange::Kind::remove;
        w.from=from;w.edgeId=id;return w;
    };
    const std::array<WireChange,3> initial{
        routeOnly(one,main),routeOnly(two,main),routeOnly(three,main)
    };
    a=session.wireTransaction(1,1,initial,physical,epoch,epoch,true);
    assert(a.ok()&&a.graphRevision==2&&a.edit.createdEdgeIds.size()==3);
    const auto* graph=session.acceptedRouting(epoch,2);
    assert(graph&&graph->edges.size()==3);
    const auto findEdge=[&](ChannelId from,ChannelId to,
                            std::uint64_t revision){
        const auto* current=session.acceptedRouting(epoch,revision);
        assert(current);
        const auto it=std::find_if(current->edges.begin(),current->edges.end(),
            [&](const auto& edge){return edge.from==from && edge.to==to;});
        return it==current->edges.end()?std::uint64_t{0}:it->edgeId;
    };
    const auto originalMain=findEdge(one,main,2);
    const auto otherMain=findEdge(three,main,2);
    assert(originalMain!=0 && otherMain!=0 && originalMain!=otherMain);
    std::array<float,64> impulse{},left{},right{};
    impulse[11]=.3f;
    const float* inputs[]{impulse.data()};
    const auto noFx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&]{
        return session.render(epoch,inputs,1,left.data(),right.data(),64,
                              false,noFx);
    };
    assert(render() && near(left[11],.3f*center));
    for(int i=0;i<64;++i)
        if(i!=11)assert(near(left[i],0.f));

    const std::array<WireChange,1> hop1{routeOnly(one,two)};
    a=session.wireTransaction(2,2,hop1,physical,epoch,epoch,false); // live PCM routing while armed
    assert(a.ok() && a.graphRevision==3);
    assert(!findEdge(one,main,3) && findEdge(one,two,3));
    assert(render() && near(left[11],.3f*center));

    const std::array<WireChange,1> hop2{routeOnly(two,three)};
    a=session.wireTransaction(3,3,hop2,physical,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==4);
    const auto chainId=findEdge(one,two,4);
    assert(chainId && !findEdge(two,main,4));
    assert(findEdge(three,main,4)==otherMain);
    assert(render() && near(left[11],.3f*center));
    for(int i=0;i<64;++i)
        if(i!=11)assert(near(left[i],0.f));

    // A second real path doubles PCM only by explicit legal fan-out.
    const std::array<WireChange,1> parallel{connect(one,main)};
    a=session.wireTransaction(4,4,parallel,physical,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==5);
    const auto directId=findEdge(one,main,5);
    assert(directId && directId!=originalMain);
    assert(render() && near(left[11],2.f*.3f*center,1e-4f));
    const std::array<WireChange,1> unplug{remove(one,directId)};
    a=session.wireTransaction(5,5,unplug,physical,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==6);
    assert(!findEdge(one,main,6) && findEdge(three,main,6)==otherMain);
    assert(render() && near(left[11],.3f*center));

    // Wrong edge identity cannot disconnect another source's MAIN.
    const std::array<WireChange,1> wrongEdge{remove(one,otherMain)};
    auto rejected=session.wireTransaction(6,6,wrongEdge,physical,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::editRejected);
    assert(session.acceptedGraphRevision()==6);
    assert(render() && near(left[11],.3f*center));
    const std::array<WireChange,1> duplicate{connect(one,two)};
    rejected=session.wireTransaction(6,6,duplicate,physical,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::editRejected);
    assert(session.acceptedGraphRevision()==6);

    // Mixed existing route cycle: whole native DAG compile must roll back.
    const std::array<WireChange,1> feedback{connect(three,one)};
    rejected=session.wireTransaction(6,6,feedback,physical,epoch,epoch,true);
    if(rejected.fault!=DynamicAcceptedSession::Fault::graphRejected)
        std::fprintf(stderr,"WIRE feedback rejection diagnostic: acceptedFault=%u rosterFault=%u nativeFault=%u graphFault=%u revision=%llu\\n",
            static_cast<unsigned>(rejected.fault),
            static_cast<unsigned>(rejected.edit.fault),
            static_cast<unsigned>(rejected.native.fault),
            static_cast<unsigned>(rejected.native.graphError.fault),
            static_cast<unsigned long long>(rejected.graphRevision));
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.edit.createdEdgeIds.empty()); // no phantom rejected ID
    assert(session.acceptedGraphRevision()==6);
    assert(render() && near(left[11],.3f*center));
    // Preserve output safety: the same WIRE edit with a changed hardware
    // block budget is rejected BEFORE the native PCM graph is published.
    DynamicGraphRequest changedPhysical=physical;
    changedPhysical.maxFrames=128;
    const std::array<WireChange,1> validTopology{connect(two,main)};
    rejected=session.wireTransaction(6,6,validTopology,changedPhysical,
                                     epoch,epoch,false);
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.native.fault==DynamicNativeSessionPublisher::Fault::outputArmed);
    assert(rejected.edit.createdEdgeIds.empty());
    assert(session.acceptedGraphRevision()==6);
    assert(render() && near(left[11],.3f*center));
    rejected=session.wireTransaction(5,5,unplug,physical,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::staleRoster);
    assert(session.acceptedGraphRevision()==6);
    rejected=session.wireTransaction(6,6,unplug,physical,epoch+1,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.native.fault==DynamicNativeSessionPublisher::Fault::staleDevice);
    assert(rejected.edit.createdEdgeIds.empty());
    // A genuinely valid edge must also reject the wrong epoch before
    // publication, irrespective of the edit's own validity.
    const std::array<WireChange,1> validButStale{connect(one,main)};
    rejected=session.wireTransaction(6,6,validButStale,physical,epoch+1,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.native.fault==DynamicNativeSessionPublisher::Fault::staleDevice);
    assert(session.acceptedGraphRevision()==6);
    assert(render() && near(left[11],.3f*center));

    // RETARGET keeps identity and gain, not a new/ghost wire.
    WireChange retarget;
    retarget.kind=WireChange::Kind::retarget;
    retarget.from=one;retarget.to=main;retarget.edgeId=chainId;
    const std::array<WireChange,1> reroute{retarget};
    a=session.wireTransaction(6,6,reroute,physical,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==7);
    assert(findEdge(one,main,7)==chainId && !findEdge(one,two,7));
    assert(render() && near(left[11],.3f*center));

    // MAIN is a valid ROUTE_ONLY destination while the physical output is
    // armed. GROUP -> MAIN is one exclusive path, never double dry PCM.
    a=session.wireTransaction(7,7,hop1,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==8);
    assert(!findEdge(one,main,8) && findEdge(one,two,8));
    assert(render() && near(left[11],.3f*center));
    // Deliberately connect an independent 40%-gain parallel send to MAIN.
    const std::array<WireChange,1> parallelMain{connect(one,main,.4f)};
    a=session.wireTransaction(8,8,parallelMain,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==9);
    const auto parallelEdge=findEdge(one,main,9);
    assert(parallelEdge && findEdge(one,two,9));
    assert(render() && near(left[11],.3f*1.4f*center,1e-4f));
    // ROUTE_ONLY to MAIN promotes that same EdgeId, removes only the
    // previous primary to GROUP, and forces unity post-fader output.
    const std::array<WireChange,1> backToMain{routeOnly(one,main)};
    a=session.wireTransaction(9,9,backToMain,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==10);
    const auto* afterMain=session.acceptedRouting(epoch,10);
    assert(afterMain && afterMain->find(one)->primaryOutput==main);
    assert(!findEdge(one,two,10) && findEdge(one,main,10)==parallelEdge);
    assert(std::count_if(afterMain->edges.begin(),afterMain->edges.end(),
        [&](const auto& edge){return edge.from==one;})==1);
    assert(render() && near(left[11],.3f*center,1e-4f));
    a=session.wireTransaction(10,10,backToMain,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==11);
    assert(findEdge(one,main,11)==parallelEdge);
    assert(render() && near(left[11],.3f*center,1e-4f));
    auto staleMain=session.wireTransaction(10,10,backToMain,
                                           physical,epoch,epoch,false);
    assert(staleMain.fault==DynamicAcceptedSession::Fault::staleRoster);
    assert(session.acceptedGraphRevision()==11);
    assert(render() && near(left[11],.3f*center,1e-4f));

    // GUI SOURCE ONLY: unplug only the actual accepted primary MAIN edge.
    // The capture source and other channels stay in the same installed
    // graph; MAIN is silent until a later explicit WIRE reconnect.
    const std::array<WireChange,1> sourceOnly{remove(one,parallelEdge)};
    a=session.wireTransaction(11,11,sourceOnly,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==12);
    assert(!session.acceptedRouting(epoch,12)->find(one)->primaryOutput.value);
    assert(!findEdge(one,main,12));
    assert(session.acceptedPhysicalRequest().sources.size()==1);
    assert(session.acceptedPhysicalRequest().sources.front().id==one);
    assert(render() && near(left[11],0.f,1e-5f) &&
           near(right[11],0.f,1e-5f));
    // Replug MAIN via the same menu/socket. No external monitor ARM or
    // hardware source patch is required, and exactly one path resumes PCM.
    a=session.wireTransaction(12,12,backToMain,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==13);
    assert(findEdge(one,main,13)!=0);
    assert(session.acceptedRouting(epoch,13)->find(one)->primaryOutput==main);
    assert(render() && near(left[11],.3f*center,1e-4f));

    // Installed PCM regression: a deliberate parallel MAIN send must survive
    // a later exclusive BUS retarget. The GUI used to reject the successful
    // readback merely because it saw any MAIN edge, even a NON-primary send.
    a=session.wireTransaction(13,13,hop1,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==14);
    assert(findEdge(one,two,14) && !findEdge(one,main,14));
    const std::array<WireChange,1> extraMain{connect(one,main,.25f)};
    a=session.wireTransaction(14,14,extraMain,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==15);
    const auto preservedSend=findEdge(one,main,15);
    assert(preservedSend && render() &&
           near(left[11],.3f*1.25f*center,1e-4f));
    const std::array<WireChange,1> switchBus{routeOnly(one,three)};
    a=session.wireTransaction(15,15,switchBus,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==16);
    const auto* preserved=session.acceptedRouting(epoch,16);
    assert(preserved && preserved->find(one)->primaryOutput==three);
    assert(!findEdge(one,two,16) && findEdge(one,main,16)==preservedSend);
    const auto parallelNative=std::find_if(preserved->edges.begin(),
        preserved->edges.end(),[&](const auto& edge) {
            return edge.edgeId==preservedSend;
        });
    assert(parallelNative!=preserved->edges.end() &&
           !parallelNative->primaryOutput);
    assert(render() && near(left[11],.3f*1.25f*center,1e-4f));
    // Detach the independent parallel MAIN send by the same stable EdgeId,
    // keeping the BUS primary and returning to exactly one PCM path.
    const std::array<WireChange,1> removeExtra{remove(one,preservedSend)};
    a=session.wireTransaction(16,16,removeExtra,physical,epoch,epoch,false);
    assert(a.ok() && a.graphRevision==17);
    assert(!findEdge(one,main,17) && findEdge(one,three,17));
    assert(render() && near(left[11],.3f*center,1e-4f));
    session.unpublish();
    session.pollRetirement();
}


// New native channel = exactly one CH->MAIN edge in ONE accepted revision,
// even when MAIN appears later in the same initial transaction. Restoring
// an intentionally disconnected older channel never auto-repairs its route.
static void verifyDefaultNativeMainEdgeAndDisconnectedRestore() {
    constexpr std::uint64_t epoch=9910;
    DynamicAcceptedSession session;
    DynamicGraphRequest physical;
    physical.maxFrames=64;
    auto source=add(0,ChannelRole::input,"NEW WIRE");
    source.connectMainOnCreate=true;
    const auto main=add(1,ChannelRole::main,"MAIN",ProcessingFormat::stereo);
    const std::array<ChannelEdit,2> first{source,main};
    auto a=session.edit(0,0,first,physical,epoch,epoch,true);
    assert(a.ok() && a.edit.createdIds.size()==2);
    const auto ch=a.edit.createdIds[0],master=a.edit.createdIds[1];
    const auto* routing=session.acceptedRouting(epoch,1);
    assert(routing && routing->edges.size()==1);
    const auto id=routing->edges.front().edgeId;
    assert(id && routing->edges.front().from==ch &&
           routing->edges.front().to==master &&
           routing->edges.front().primaryOutput &&
           routing->edges.front().gainLinear==1.f);
    WireChange unplug;unplug.kind=WireChange::Kind::remove;
    unplug.from=ch;unplug.edgeId=id;
    const std::array<WireChange,1> batch{unplug};
    a=session.wireTransaction(1,1,batch,physical,epoch,epoch,true);
    assert(a.ok() && a.graphRevision==2);
    assert(session.acceptedRouting(epoch,2)->edges.empty());
    auto newer=add(1,ChannelRole::input,"NEWER WIRE");
    newer.connectMainOnCreate=true;
    const std::array<ChannelEdit,1> append{newer};
    a=session.edit(2,2,append,physical,epoch,epoch,true);
    assert(a.ok() && a.edit.createdIds.size()==1);
    routing=session.acceptedRouting(epoch,3);
    assert(routing && routing->edges.size()==1);
    assert(routing->edges.front().from==a.edit.createdIds.front());
    assert(routing->edges.front().to==master);
    assert(routing->edges.front().edgeId!=id);
    session.unpublish();session.pollRetirement();
}

static void verifyPrimaryOutKeepsCanonicalEdgeIdentity() {
    constexpr std::uint64_t epoch=9931;
    DynamicAcceptedSession session;
    DynamicGraphRequest physical;
    physical.physicalInputs=1;physical.maxFrames=64;
    const std::array<ChannelEdit,3> first{
        add(0,ChannelRole::input,"SOURCE"),
        add(1,ChannelRole::input,"INTERMEDIATE",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
    };
    auto a=session.edit(0,0,first,physical,epoch,epoch,true);
    assert(a.ok());
    const auto src=a.edit.createdIds[0],via=a.edit.createdIds[1];
    const auto main=a.edit.createdIds[2];
    const std::array<ChannelEdit,2> initial{output(src,main),output(via,main)};
    physical.sources={{src,0,-1,false}};
    a=session.edit(1,1,initial,physical,epoch,epoch,true);
    assert(a.ok());
    const auto* accepted=session.acceptedRouting(epoch,2);
    assert(accepted&&accepted->edges.size()==2);
    const auto edgeId=accepted->edges[0].edgeId;
    const auto viaId=accepted->edges[1].edgeId;
    assert(edgeId!=0&&viaId!=0&&edgeId!=viaId);
    std::array<float,64> impulse{},left{},right{};
    impulse[19]=.25f;
    const float* pins[]{impulse.data()};
    const auto noFx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&] {
        return session.render(epoch,pins,1,left.data(),right.data(),64,false,noFx);
    };
    assert(render() && near(left[19],.25f*.7071067811865475f));
    const std::array<ChannelEdit,1> same{output(src,main)};
    a=session.edit(2,2,same,physical,epoch,epoch,true);
    assert(a.ok());
    assert(session.acceptedRouting(epoch,3)->edges[0].edgeId==edgeId);
    assert(render() && near(left[19],.25f*.7071067811865475f));
    const std::array<ChannelEdit,1> retarget{output(src,via)};
    a=session.edit(3,3,retarget,physical,epoch,epoch,true);
    assert(a.ok());
    accepted=session.acceptedRouting(epoch,4);
    assert(accepted->edges[0].edgeId==edgeId);
    assert(accepted->edges[0].to==via);
    assert(accepted->edges[1].edgeId==viaId);
    assert(render() && near(left[19],.25f*.7071067811865475f));
    session.unpublish();
    session.pollRetirement();
}

// Real PCM golden regression for a HELD operator fader, not a mouse-up-only
// scalar. Between each input move, the installed native DSP renders another
// callback block and must audibly change the waveform. Structural revision
// stays constant; there is no second callback or graph compilation.
static void verifyHeldDragIntermediatePcmOnOriginalChannels() {
    constexpr std::uint64_t epoch=94021;
    constexpr float center=.7071067811865475f;
    DynamicAcceptedSession pcm;
    DynamicGraphRequest physical;
    physical.physicalInputs=4;
    physical.maxFrames=64;
    std::vector<ChannelEdit> initial;
    for(int i=0;i<10;++i)
        initial.push_back(add(static_cast<std::size_t>(i),
                              ChannelRole::input,"HELD ORIGINAL CH"));
    initial.push_back(add(10,ChannelRole::main,"MAIN",
                          ProcessingFormat::stereo));
    const auto accepted=pcm.edit(0,0,initial,physical,epoch,epoch,true);
    assert(accepted.ok() && accepted.edit.createdIds.size()==11);
    const auto& ids=accepted.edit.createdIds;
    const auto main=ids[10];
    const std::array<ChannelId,4> channels{ids[0],ids[1],ids[4],ids[9]};
    const std::array<ChannelEdit,4> links{
        output(channels[0],main),output(channels[1],main),
        output(channels[2],main),output(channels[3],main)};
    for(std::size_t i=0;i<channels.size();++i)
        physical.sources.push_back(
            {channels[i],static_cast<int>(i),-1,false});
    const auto patched=pcm.edit(1,1,links,physical,epoch,epoch,true);
    assert(patched.ok() && pcm.acceptedGraphRevision()==2);
    std::array<float,64> a{},b{},c{},d{},left{},right{};
    a.fill(.1f);b.fill(.2f);c.fill(.3f);d.fill(.4f);
    const float* pins[]{a.data(),b.data(),c.data(),d.data()};
    const std::array<float,4> signal{.1f,.2f,.3f,.4f};
    std::array<float,4> levels{1.f,1.f,1.f,1.f};
    const auto noFx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto renderAndCheck=[&] {
        assert(pcm.render(epoch,pins,4,left.data(),right.data(),64,
                          false,noFx));
        float sum=0.f;
        for(std::size_t i=0;i<levels.size();++i)
            sum+=signal[i]*levels[i];
        assert(near(left[63],sum*center));
        assert(near(right[63],sum*center));
        return left[63];
    };
    assert(near(renderAndCheck(),center));
    // These are successive pointermove gain targets with NO pointerup.
    // Assert actual PCM changes on EACH intermediate value, for every
    // original input strip whose stable ChannelId is independent of GUI order.
    for(std::size_t i=0;i<channels.size();++i) {
        float previous=center;
        for(const float db:{-6.f,-12.f,-24.f}) {
            const float linear=std::pow(10.f,db/20.f);
            assert(pcm.setLiveMix(epoch,2,channels[i],linear,0.f));
            levels[i]=linear;
            const float audible=renderAndCheck();
            assert(audible<previous);
            previous=audible;
            assert(near(pcm.acceptedRoster().find(channels[i])->faderLinear,
                        linear));
            assert(pcm.acceptedGraphRevision()==2);
        }
        // Release is merely the last target: no structural commit and no
        // newly armed audio path is required to restore the baseline.
        assert(pcm.setLiveMix(epoch,2,channels[i],1.f,0.f));
        levels[i]=1.f;
        assert(near(renderAndCheck(),center));
    }
    // A stale epoch/revision cannot mutate an otherwise live fader or PCM.
    assert(!pcm.setLiveMix(epoch-1,2,channels[2],0.f,0.f));
    assert(!pcm.setLiveMix(epoch,1,channels[2],0.f,0.f));
    assert(near(renderAndCheck(),center));
    pcm.unpublish();
    pcm.pollRetirement();
}

// Original CH1-10 do not get a different fader/solo DSP owner from CH11.
// This is an actual accepted native publisher PCM test, not a mock GUI reducer.
static void verifyOriginalAndAddedInputsShareNativePcmControls() {
    constexpr std::uint64_t epoch=94011;
    constexpr float center=.7071067811865475f;
    DynamicAcceptedSession pcm;
    DynamicGraphRequest physical;
    physical.physicalInputs=3;
    physical.maxFrames=64;
    std::vector<ChannelEdit> initial;
    for(int i=0;i<10;++i)
        initial.push_back(add(static_cast<std::size_t>(i),
                              ChannelRole::input,"ORIGINAL CH"));
    initial.push_back(add(10,ChannelRole::main,"MAIN",
                          ProcessingFormat::stereo));
    auto applied=pcm.edit(0,0,initial,physical,epoch,epoch,true);
    assert(applied.ok() && applied.edit.createdIds.size()==11);
    const auto ch1=applied.edit.createdIds[0];
    const auto ch2=applied.edit.createdIds[1];
    const auto main=applied.edit.createdIds[10];
    const std::array<ChannelEdit,2> originals{
        output(ch1,main),output(ch2,main)};
    physical.sources={{ch1,0,-1,false},{ch2,1,-1,false}};
    applied=pcm.edit(1,1,originals,physical,epoch,epoch,true);
    assert(applied.ok() && pcm.acceptedGraphRevision()==2);
    // CH11 is added to the SAME accepted native graph later, not indexed
    // as CH1 and not assigned a second VST/PCM process callback.
    const std::array<ChannelEdit,1> added{
        add(10,ChannelRole::input,"DYNAMIC CH11")};
    applied=pcm.edit(2,2,added,physical,epoch,epoch,true);
    assert(applied.ok() && applied.edit.createdIds.size()==1);
    const auto ch11=applied.edit.createdIds[0];
    assert(ch11!=ch1 && ch11!=ch2);
    physical.sources.push_back({ch11,2,-1,false});
    const std::array<ChannelEdit,1> connect{output(ch11,main)};
    applied=pcm.edit(3,3,connect,physical,epoch,epoch,true);
    assert(applied.ok() && pcm.acceptedGraphRevision()==4);
    std::array<float,64> a{},b{},c{},l{},rr{};
    a.fill(.2f);b.fill(.3f);c.fill(.4f);
    const float* inputs[]{a.data(),b.data(),c.data()};
    const auto noFx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&] {
        return pcm.render(epoch,inputs,3,l.data(),rr.data(),64,false,noFx);
    };
    assert(render() && near(l[63],(.2f+.3f+.4f)*center));
    const float minus12=std::pow(10.f,-12.f/20.f);
    assert(pcm.setLiveMix(epoch,4,ch1,minus12,0.f));
    assert(render() && near(l[63],(.2f*minus12+.3f+.4f)*center));
    assert(pcm.setLiveMix(epoch,4,ch2,1.f,-1.f));
    assert(render() && near(l[63],(.2f*minus12+.4f)*center+.3f));
    assert(near(rr[63],(.2f*minus12+.4f)*center));
    assert(pcm.setLiveMuteSolo(epoch,4,ch1,true,false));
    assert(render() && near(l[63],.3f+.4f*center));
    assert(pcm.setLiveMuteSolo(epoch,4,ch11,false,true));
    assert(render() && near(l[63],.4f*center));
    assert(pcm.setLiveMix(epoch,4,ch11,.5f,1.f));
    assert(render() && near(l[63],0.f) && near(rr[63],.2f));
    // No old device, old graph revision or invented ChannelId can change
    // accepted native PCM, even while a solo/fader edit is in flight.
    assert(!pcm.setLiveMix(epoch-1,4,ch1,1.f,0.f));
    assert(!pcm.setLiveMix(epoch,3,ch2,1.f,0.f));
    assert(!pcm.setLiveMuteSolo(epoch,3,ch11,false,false));
    assert(!pcm.setLiveMuteSolo(epoch,4,ChannelId{987654},true,false));
    assert(render() && near(l[63],0.f) && near(rr[63],.2f));
    assert(pcm.acceptedGraphRevision()==4);
    assert(near(pcm.acceptedRoster().find(ch1)->faderLinear,minus12));
    assert(near(pcm.acceptedRoster().find(ch11)->faderLinear,.5f));
    assert(pcm.acceptedRoster().find(ch1)->mute);
    assert(pcm.acceptedRoster().find(ch11)->solo);
    pcm.unpublish();
    pcm.pollRetirement();
}

// Real sample-block regression for DAW semantics: SOURCE ONLY retains its
// physical input, independent CONNECT to MAIN is a parallel SEND, and the
// subsequent explicit ROUTE_ONLY promotes that exact edge to primary.
static void verifySourceOnlyParallelMainVsExclusivePrimaryPcm() {
    constexpr std::uint64_t ep=99221;
    constexpr float center=.7071067811865475f;
    DynamicAcceptedSession pcm;
    DynamicGraphRequest io;io.physicalInputs=1;io.maxFrames=64;
    const std::array<ChannelEdit,2> create{
        add(0,ChannelRole::input,"VOCAL"),
        add(1,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
    };
    auto state=pcm.edit(0,0,create,io,ep,ep,true);
    assert(state.ok()&&state.edit.createdIds.size()==2);
    const auto vocal=state.edit.createdIds[0],main=state.edit.createdIds[1];
    io.sources={{vocal,0,-1,false}};
    WireChange primary;primary.kind=WireChange::Kind::routeOnly;
    primary.from=vocal;primary.to=main;primary.gain=1.f;
    const std::array<WireChange,1> toMain{primary};
    state=pcm.wireTransaction(1,1,toMain,io,ep,ep,true);
    assert(state.ok()&&pcm.acceptedGraphRevision()==2);
    const auto* first=pcm.acceptedRouting(ep,2);
    assert(first&&first->edges.size()==1);
    const auto primaryEdge=first->edges[0].edgeId;
    std::array<float,64> impulse{},l{},r{};
    impulse[9]=.25f;
    const float* pins[]{impulse.data()};
    const auto render=[&]{
        return pcm.render(ep,pins,1,l.data(),r.data(),64,false,
            +[](ChannelId,float*,float*,int) noexcept {});
    };
    assert(render()&&near(l[9],.25f*center)&&near(r[9],.25f*center));
    WireChange unplug;unplug.kind=WireChange::Kind::remove;
    unplug.from=vocal;unplug.edgeId=primaryEdge;
    const std::array<WireChange,1> remove{unplug};
    state=pcm.wireTransaction(2,2,remove,io,ep,ep,false);
    assert(state.ok()&&pcm.acceptedGraphRevision()==3);
    assert(pcm.acceptedRouting(ep,3)->find(vocal)->primaryOutput.value==0);
    assert(render()&&near(l[9],0.f)&&near(r[9],0.f));
    // No source deletion: physical impulse remains available after unplug.
    WireChange parallel;parallel.kind=WireChange::Kind::connect;
    parallel.from=vocal;parallel.to=main;parallel.gain=.4f;
    const std::array<WireChange,1> sendToMain{parallel};
    state=pcm.wireTransaction(3,3,sendToMain,io,ep,ep,false);
    assert(state.ok()&&pcm.acceptedGraphRevision()==4);
    const auto* withSend=pcm.acceptedRouting(ep,4);
    assert(withSend&&withSend->find(vocal)->primaryOutput.value==0);
    assert(withSend->find(vocal)->parallelSends.size()==1);
    assert(withSend->edges.size()==1&&!withSend->edges[0].primaryOutput);
    const auto parallelEdge=withSend->edges[0].edgeId;
    assert(render()&&near(l[9],.25f*.4f*center)&&
           near(r[9],.25f*.4f*center));
    // Exclusive routing promotes existing EdgeId; no double dry mix.
    state=pcm.wireTransaction(4,4,toMain,io,ep,ep,false);
    assert(state.ok()&&pcm.acceptedGraphRevision()==5);
    const auto* exclusive=pcm.acceptedRouting(ep,5);
    assert(exclusive&&exclusive->edges.size()==1);
    assert(exclusive->edges[0].edgeId==parallelEdge);
    assert(exclusive->edges[0].primaryOutput);
    assert(exclusive->find(vocal)->parallelSends.empty());
    assert(exclusive->find(vocal)->primaryOutput==main);
    assert(render()&&near(l[9],.25f*center)&&near(r[9],.25f*center));
    // A stale EdgeId must never disconnect the promoted primary.
    const std::array<WireChange,1> staleRemove{unplug};
    const auto rejected=pcm.wireTransaction(5,5,staleRemove,io,ep,ep,false);
    assert(rejected.fault==DynamicAcceptedSession::Fault::editRejected);
    assert(pcm.acceptedGraphRevision()==5);
    assert(render()&&near(l[9],.25f*center));
}

// Actual GROUP post-insert PCM must be silenced by its own realtime MUTE,
// with no graph rebuild, physical source reset or lost monitor state.
static void verifyGroupMuteAffectsRealNativePcm() {
    constexpr std::uint64_t ep=99222;
    DynamicAcceptedSession pcm;
    DynamicGraphRequest io;io.physicalInputs=1;io.maxFrames=64;
    const std::array<ChannelEdit,3> created{
        add(0,ChannelRole::input,"VOICE"),
        add(1,ChannelRole::group,"BUS A",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
    };
    auto state=pcm.edit(0,0,created,io,ep,ep,true);
    assert(state.ok()&&state.edit.createdIds.size()==3);
    const auto voice=state.edit.createdIds[0];
    const auto bus=state.edit.createdIds[1];
    const auto main=state.edit.createdIds[2];
    io.sources={{voice,0,-1,false}};
    const std::array<ChannelEdit,2> serial{output(voice,bus),output(bus,main)};
    state=pcm.edit(1,1,serial,io,ep,ep,true);
    assert(state.ok()&&pcm.acceptedGraphRevision()==2);
    std::array<float,64> mono{},l{},r{};
    mono.fill(.25f);
    const float* pins[]{mono.data()};
    const auto render=[&]{
        return pcm.render(ep,pins,1,l.data(),r.data(),64,false,
            +[](ChannelId,float*,float*,int) noexcept {});
    };
    assert(render());
    const float audible=l[63];
    assert(audible>.05f&&near(r[63],audible));
    assert(pcm.setLiveMuteSolo(ep,2,bus,true,false));
    assert(render()&&near(l[63],0.f,1e-4f)&&near(r[63],0.f,1e-4f));
    assert(pcm.acceptedRoster().find(bus)->mute);
    assert(pcm.setLiveMuteSolo(ep,2,bus,false,false));
    assert(render()&&near(l[63],audible,1e-4f)&&near(r[63],audible,1e-4f));
    assert(!pcm.setLiveMuteSolo(ep-1,2,bus,true,false));
    assert(!pcm.setLiveMuteSolo(ep,1,bus,true,false));
    assert(pcm.acceptedGraphRevision()==2);
    assert(render()&&near(l[63],audible,1e-4f));
}

static void verifyNativeDeleteTrackRetainsUnrelatedWires() {
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,4> create{
        add(0,ChannelRole::input,"TRACK A",ProcessingFormat::stereo),
        add(1,ChannelRole::input,"TRACK B",ProcessingFormat::stereo),
        add(2,ChannelRole::input,"TRACK C",ProcessingFormat::stereo),
        add(3,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    const auto made=roster.edit(0,create);
    assert(made.ok()&&made.createdIds.size()==4);
    const auto a=made.createdIds[0],b=made.createdIds[1],
               c=made.createdIds[2],main=made.createdIds[3];
    const std::array<ChannelEdit,3> wires{
        output(a,b),output(b,main),output(c,main)};
    assert(roster.edit(1,wires).ok());
    const auto before=roster.revision();
    assert(roster.removeInputAndDisconnect(before,main).fault==
           ChannelEditFault::invalidValue);
    assert(roster.removeInputAndDisconnect(before+1,b).fault==
           ChannelEditFault::staleRevision);
    assert(roster.size()==4&&roster.revision()==before);
    const auto deleted=roster.removeInputAndDisconnect(before,b);
    assert(deleted.ok()&&roster.size()==3&&!roster.find(b));
    assert(roster.find(a)&&roster.find(c)&&roster.find(main));
    // Source A remains present, but its original output cable to B is
    // removed. C's unrelated MAIN cable remains live with its identity.
    assert(roster.find(a)->sends.empty());
    assert(roster.find(c)->sends.size()==1);
    assert(roster.find(c)->sends.front().destination==main);
    DynamicGraphRequest route;
    route.maxFrames=64;route.physicalInputs=1;
    route.sources={{c,0,-1,false}};
    DynamicPreparedMixerBlock block;
    DynamicGraphError error;
    assert(DynamicPreparedMixerBlock::compile(roster,route,block,error));
    assert(block.channelCount()==3);
    assert(roster.removeInputAndDisconnect(roster.revision(),b).fault==
           ChannelEditFault::missingChannel);
    assert(roster.revision()==before+1);
}

static void verifyNativeAuxAndBusRemovalPreservesUnrelatedPcm() {
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,5> create{
        add(0,ChannelRole::input,"MIC",ProcessingFormat::stereo),
        add(1,ChannelRole::fxReturn,"AUX 1",ProcessingFormat::stereo),
        add(2,ChannelRole::group,"BUS 1",ProcessingFormat::stereo),
        add(3,ChannelRole::input,"UNCHANGED",ProcessingFormat::stereo),
        add(4,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    const auto made=roster.edit(0,create);
    assert(made.ok()&&made.createdIds.size()==5);
    const auto mic=made.createdIds[0],aux=made.createdIds[1],
        bus=made.createdIds[2],untouched=made.createdIds[3],
        main=made.createdIds[4];
    const std::array<ChannelEdit,4> route{
        output(mic,aux),output(aux,bus),output(bus,main),
        output(untouched,main)};
    assert(roster.edit(roster.revision(),route).ok());
    const auto initialRevision=roster.revision();
    assert(roster.removeBusAndRestoreSources(initialRevision,main).fault==
           ChannelEditFault::invalidValue);
    assert(roster.removeBusAndRestoreSources(initialRevision+1,bus).fault==
           ChannelEditFault::staleRevision);
    assert(roster.removeBusAndRestoreSources(initialRevision,bus).ok());
    assert(!roster.find(bus) && roster.find(aux));
    assert(roster.find(aux)->sends.size()==1);
    assert(roster.find(aux)->sends.front().destination==main);
    assert(roster.removeBusAndRestoreSources(roster.revision(),aux).ok());
    assert(!roster.find(aux) && roster.find(mic) && roster.find(untouched));
    assert(roster.find(mic)->sends.size()==1);
    assert(roster.find(mic)->sends.front().destination==main);
    assert(roster.find(untouched)->sends.size()==1);
    assert(roster.find(untouched)->sends.front().destination==main);
    DynamicGraphRequest request;
    request.maxFrames=64;
    request.physicalInputs=2;
    request.sources={{mic,0,-1,false},{untouched,1,-1,false}};
    DynamicPreparedMixerBlock pcm;
    DynamicGraphError error;
    assert(DynamicPreparedMixerBlock::compile(roster,request,pcm,error));
    assert(pcm.channelCount()==3);
}

// DMX: one real accepted graph, one FX callback, independent MAIN and MONITOR
// returns. A deterministic wet-only stand-in isolates the routing algebra;
// this is NOT qualification of a native delay/reverb wet-only adapter.
static void verifyDualMixSharedReturnPcm() {
    constexpr std::uint64_t epoch=9601;
    DynamicAcceptedSession session;
    DynamicGraphRequest route;route.physicalInputs=2;route.maxFrames=64;
    const std::array<ChannelEdit,4> creates{
        add(0,ChannelRole::input,"VOICE",ProcessingFormat::stereo),
        add(1,ChannelRole::fxReturn,"DELAY",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(3,ChannelRole::monitor,"MONITOR",ProcessingFormat::stereo)};
    auto a=session.edit(0,0,creates,route,epoch,epoch,true);
    assert(a.ok());
    const auto voice=a.edit.createdIds[0],wet=a.edit.createdIds[1],
        main=a.edit.createdIds[2],monitor=a.edit.createdIds[3];
    const std::array<ChannelEdit,5> links{
        output(voice,main),output(wet,main),send(voice,monitor,1.f,true),
        send(voice,wet,1.f,true),send(wet,monitor,.125f,true)};
    route.sources={{voice,0,1,true}};
    a=session.edit(1,1,links,route,epoch,epoch,true);
    assert(a.ok());
    const auto* wetRow=session.acceptedRoster().find(wet);
    assert(wetRow&&wetRow->sends.size()==2);
    const auto edge=std::find_if(wetRow->sends.begin(),wetRow->sends.end(),
        [&](const auto& e){return e.destination==monitor&&!e.primaryOutput;});
    assert(edge!=wetRow->sends.end()&&edge->edgeId&&edge->preFader);
    const auto edgeId=edge->edgeId;
    std::array<float,64> inL{},inR{},mainL{},mainR{},monL{},monR{};
    inL.fill(.2f);inR.fill(.1f);
    const float* pins[]{inL.data(),inR.data()};
    int wetCalls=0;
    const auto fx=[&](ChannelId id,float* l,float* r,int n) noexcept {
        if(id==wet){++wetCalls;for(int i=0;i<n;++i){l[i]*=.5f;r[i]*=.5f;}}
    };
    const auto render=[&](int frames=64){
        const int before=wetCalls;
        const bool ok=session.render(epoch,pins,2,mainL.data(),mainR.data(),
            frames,false,fx,monL.data(),monR.data());
        assert(ok&&wetCalls==before+1);
    };
    const auto check=[&](int i,float m,float c){
        assert(near(mainL[i],m)&&near(mainR[i],m*.5f));
        assert(near(monL[i],c)&&near(monR[i],c*.5f));
    };
    render();check(0,.3f,.2125f);check(63,.3f,.2125f);
    // Wet return fader controls MAIN; pre-fader cue edge is independent.
    assert(session.setLiveMix(epoch,2,wet,.5f,0.f));
    render(4);assert(mainL[3]<.3f&&mainL[3]>.25f);
    assert(near(monL[3],.2125f));
    render(60);check(59,.25f,.2125f);
    // Cue send gain modifies MONITOR only, never MAIN or graph identity.
    assert(session.setLiveParallelSend(epoch,2,wet,monitor,true,.5f));
    render(4);assert(monL[3]>.2125f&&monL[3]<.25f);
    assert(near(mainL[3],.25f));
    render(60);check(59,.25f,.25f);
    assert(!session.setLiveParallelSend(epoch-1,2,wet,monitor,true,1.f));
    assert(!session.setLiveParallelSend(epoch,1,wet,monitor,true,1.f));
    const auto* accepted=session.acceptedRouting(epoch,2);
    assert(accepted&&accepted->find(wet)->primaryOutput==main);
    assert(std::any_of(accepted->find(wet)->parallelSends.begin(),
        accepted->find(wet)->parallelSends.end(),
        [&](const auto& e){return e.edgeId==edgeId;}));
    // A terminal MONITOR is not a source. Failure keeps live graph intact.
    const std::array<ChannelEdit,1> invalid{send(monitor,wet,1.f,true)};
    const auto rejected=session.edit(session.acceptedRosterRevision(),2,
        invalid,route,epoch,epoch,true);
    assert(!rejected.ok()&&session.acceptedGraphRevision()==2);
    render();check(63,.25f,.25f);
    session.unpublish();session.pollRetirement();
    std::puts("DMX_SHARED_RETURN_PCM_PASS one render, first sample dry, independent return, slew, stable edge, terminal rejection");
}

// The same starter planner used by the production split transaction, plus
// the explicit unmapped-sink path. No auto-patch of GROUP children or
// authored monitor routes; MAIN and monitor faders are independent.
static void verifyHeadphoneStarterAndDormantSinkPcm() {
    constexpr std::uint64_t epoch=9671;
    DynamicAcceptedSession session;
    DynamicGraphRequest route;route.physicalInputs=2;route.maxFrames=64;
    const std::array<ChannelEdit,4> rows{
        add(0,ChannelRole::input,"VOICE",ProcessingFormat::stereo),
        add(1,ChannelRole::group,"GROUP",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(3,ChannelRole::monitor,"MONITOR",ProcessingFormat::stereo)};
    auto a=session.edit(0,0,rows,route,epoch,epoch,true);
    assert(a.ok());
    const auto voice=a.edit.createdIds[0],group=a.edit.createdIds[1],
        main=a.edit.createdIds[2],monitor=a.edit.createdIds[3];
    route.sources={{voice,0,1,true}};
    const std::array<ChannelEdit,2> links{output(voice,group),output(group,main)};
    assert(session.edit(1,1,links,route,epoch,epoch,true).ok());
    const auto changes=planHeadphoneStarter(session.acceptedRoster(),main,monitor);
    assert(changes.size()==1&&changes[0].from==group&&changes[0].preFader&&
           near(changes[0].gain,.25f));
    assert(session.wireTransaction(2,2,changes,route,epoch,epoch,true).ok());
    assert(planHeadphoneStarter(session.acceptedRoster(),main,monitor).empty());
    const auto* row=session.acceptedRoster().find(group);
    const auto edge=std::find_if(row->sends.begin(),row->sends.end(),
        [&](const auto& e){return e.destination==monitor;});
    assert(edge!=row->sends.end()&&edge->preFader&&!edge->primaryOutput&&edge->edgeId);
    const auto id=edge->edgeId;
    std::array<float,64> inL{},inR{},mainL{},mainR{},monL{},monR{};
    inL.fill(.2f);inR.fill(.1f);
    const float* pins[]{inL.data(),inR.data()};
    const auto fx=[](ChannelId,float*,float*,int) noexcept {};
    assert(session.render(epoch,pins,2,mainL.data(),mainR.data(),64,false,fx,monL.data(),monR.data()));
    assert(near(mainL[63],.2f)&&near(monL[63],.05f));
    assert(session.setLiveMix(epoch,3,group,.5f,0.f));
    assert(session.render(epoch,pins,2,mainL.data(),mainR.data(),64,false,fx,monL.data(),monR.data()));
    assert(near(mainL[63],.1f)&&near(monL[63],.05f));
    // Missing monitor is still rejected unless the installed output plan
    // explicitly authorizes a dormant logical sink. No scratch copy needed.
    assert(!session.render(epoch,pins,2,mainL.data(),mainR.data(),64,false,fx));
    assert(session.render(epoch,pins,2,mainL.data(),mainR.data(),64,false,fx,
        nullptr,nullptr,{},{},{},true));
    assert(near(mainL[63],.1f)&&near(mainR[63],.05f));
    assert(session.setLiveWireGain(epoch,3,group,id,.125f));
    assert(session.render(epoch,pins,2,mainL.data(),mainR.data(),64,false,fx,monL.data(),monR.data()));
    assert(near(mainL[63],.1f)&&near(monL[63],.025f));
    assert(session.acceptedGraphRevision()==3);
    session.unpublish();session.pollRetirement();
    std::puts("HEADPHONE_STARTER_DORMANT_PCM_PASS PRE branch, preserved EdgeId, explicit unbound sink, default fail-closed");
}

static void verifyAutoDuckerKeyScope() {
    constexpr std::uint64_t epoch=8491;
    DynamicAcceptedSession session;
    DynamicGraphRequest req;req.physicalInputs=3;req.maxFrames=64;
    const std::array<ChannelEdit,3> channels{
        add(0,ChannelRole::input,"MUSIC"),add(1,ChannelRole::input,"VOICE"),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    auto a=session.edit(0,0,channels,req,epoch,epoch,true);
    assert(a.ok());
    const auto music=a.edit.createdIds[0],voice=a.edit.createdIds[1],main=a.edit.createdIds[2];
    const std::array<ChannelEdit,2> links{output(music,main),output(voice,main)};
    req.sources={{music,0,-1,false},{voice,1,-1,false}};
    a=session.edit(1,1,links,req,epoch,epoch,true);assert(a.ok());
    std::array<float,64> m{},v{},replacement{},l{},r{};m.fill(.1f);v.fill(.2f);replacement.fill(.3f);
    const float* pins[]{m.data(),v.data(),replacement.data()};
    const float* expected=v.data();int visits=0;
    const auto fx=[&](ChannelId id,float*,float*,int frames) noexcept {
        if(id==music){
            ++visits;
            assert(AutoDuckerKeyScope::find(voice.value,frames).left==expected);
            assert(!AutoDuckerKeyScope::find(music.value,frames).valid());
            assert(!AutoDuckerKeyScope::find(voice.value,frames+1).valid());
            assert(!AutoDuckerKeyScope::find(main.value,frames).valid());
        }
    };
    auto render=[&]{assert(session.render(epoch,pins,3,l.data(),r.data(),64,false,fx));
        assert(!AutoDuckerKeyScope::find(voice.value,64).valid());};
    render();assert(visits==1);
    assert(session.setLiveMuteSolo(epoch,2,voice,true,false));expected=nullptr;render();
    assert(session.setLiveMuteSolo(epoch,2,voice,false,false));expected=v.data();render();
    assert(session.setLivePhysicalSource(epoch,2,voice,2,-1,false));expected=nullptr;render();
    expected=replacement.data();render();
    assert(visits==5);
}

void verifyAutoDuckerPostFaderDependencies(){
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,4> create{
        add(0,ChannelRole::input,"MUSIC"),add(1,ChannelRole::input,"VOICE"),
        add(2,ChannelRole::group,"VOCALS",ProcessingFormat::stereo),
        add(3,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    const auto made=roster.edit(0,create);assert(made.ok());
    const auto music=made.createdIds[0],voice=made.createdIds[1],bus=made.createdIds[2],main=made.createdIds[3];
    const std::array<ChannelEdit,3> links{output(music,main),output(voice,bus),output(bus,main)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=2;req.maxFrames=64;
    req.sources={{music,0,-1,false},{voice,1,-1,false}};
    req.postFaderSidechains={{bus,music},{voice,music}};
    DynamicPreparedMixerBlock block;DynamicGraphError fault;
    assert(DynamicPreparedMixerBlock::compile(roster,req,block,fault));
    std::array<float,64> m{},v{},l{},r{};m.fill(.1f);v.fill(.2f);
    const float* pins[]{m.data(),v.data()};
    int seen=0;
    const auto fx=[&](ChannelId id,float*,float*,int frames) noexcept{
        if(id==music){
            ++seen;
            const auto k=AutoDuckerKeyScope::findPostFader(bus.value,frames);
            const auto k2=AutoDuckerKeyScope::findPostFader(voice.value,frames);
            assert(k.valid()&&k2.valid()&&k.left[0]>0.f&&k2.left[0]>0.f);
            assert(!AutoDuckerKeyScope::findPostFader(main.value,frames).valid());
        }else if(id==bus)assert(!AutoDuckerKeyScope::findPostFader(voice.value,frames).valid());
    };
    assert(block.process(pins,2,l.data(),r.data(),64,fx));assert(seen==1);
    assert(block.prepareLatency([](ChannelId){return 0;},req.maxScratchBytes,fault));
    DynamicPreparedMixerBlock delayed;
    assert(DynamicPreparedMixerBlock::compile(roster,req,delayed,fault));
    assert(!delayed.prepareLatency([&](ChannelId id){return id==voice?64:0;},req.maxScratchBytes,fault));
    assert(fault.fault==DynamicGraphFault::sidechainLatency);
    // A visible SEND may be unplugged while the Auto Ducker still owns
    // an independent voice -> music dependency. The opposite wire is a
    // real feedback cycle only while that dependency remains configured.
    auto reverse=roster;
    const std::array<ChannelEdit,1> reverseWire{send(music,voice,1.f)};
    assert(reverse.edit(reverse.revision(),reverseWire).ok());
    DynamicPreparedMixerBlock reverseBlock;
    assert(!DynamicPreparedMixerBlock::compile(reverse,req,reverseBlock,fault));
    assert(fault.fault==DynamicGraphFault::cycle);
    auto noSidechain=req;
    noSidechain.postFaderSidechains.clear();
    assert(DynamicPreparedMixerBlock::compile(reverse,noSidechain,reverseBlock,fault));
    req.postFaderSidechains.push_back({main,music});
    assert(!DynamicPreparedMixerBlock::compile(roster,req,block,fault));
    assert(fault.fault==DynamicGraphFault::cycle);
    assert(block.process(pins,2,l.data(),r.data(),64,fx));assert(seen==2);
}

static void verifyPrivatePflCapturePcm() {
    constexpr std::uint64_t epoch=9602;
    DynamicAcceptedSession session;
    DynamicGraphRequest route;route.physicalInputs=4;route.maxFrames=64;
    const std::array<ChannelEdit,5> creates{
        add(0,ChannelRole::input,"VOICE",ProcessingFormat::stereo),
        add(1,ChannelRole::input,"SOURCE ONLY",ProcessingFormat::stereo),
        add(2,ChannelRole::group,"BUS",ProcessingFormat::stereo),
        add(3,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(4,ChannelRole::monitor,"MONITOR",ProcessingFormat::stereo)};
    auto a=session.edit(0,0,creates,route,epoch,epoch,true);
    assert(a.ok());
    const auto voice=a.edit.createdIds[0],source=a.edit.createdIds[1],
        bus=a.edit.createdIds[2],main=a.edit.createdIds[3],monitor=a.edit.createdIds[4];
    const std::array<ChannelEdit,3> links{
        output(voice,bus),output(bus,main),send(bus,monitor,.5f,true)};
    route.sources={{voice,0,1,true},{source,2,3,true}};
    a=session.edit(1,1,links,route,epoch,epoch,true);assert(a.ok());
    std::array<float,64> vL{},vR{},sL{},sR{},mL{},mR{},nL{},nR{};
    vL.fill(.2f);vR.fill(.1f);sL.fill(.125f);sR.fill(.0625f);
    const float* pins[]{vL.data(),vR.data(),sL.data(),sR.data()};
    int voiceCalls=0,sourceCalls=0,busCalls=0;
    const auto fx=[&](ChannelId id,float* l,float* r,int frames) noexcept{
        float gain=1.f;
        if(id==voice){++voiceCalls;gain=2.f;}
        if(id==source){++sourceCalls;gain=2.f;}
        if(id==bus){++busCalls;gain=.5f;}
        for(int i=0;i<frames;++i){l[i]*=gain;r[i]*=gain;}
    };
    DynamicPflCapture pfl;
    const auto render=[&](DynamicPflCapture* capture=nullptr,int frames=64,
                          std::uint64_t e=9602,bool muted=false){
        return session.render(e,pins,4,mL.data(),mR.data(),frames,muted,fx,
            nL.data(),nR.data(),{},{},{},false,capture);
    };
    assert(render());
    const auto baseL=mL,baseR=mR,baseNL=nL,baseNR=nR;
    const auto unchanged=[&]{assert(mL==baseL&&mR==baseR&&nL==baseNL&&nR==baseNR);};
    pfl.requested=voice;
    assert(render(&pfl));unchanged();
    assert(pfl.captured()==voice&&pfl.left().size()==64&&near(pfl.left()[63],.4f)&&near(pfl.right()[63],.2f));
    pfl.requested=bus;
    assert(render(&pfl));unchanged();
    assert(pfl.captured()==bus&&near(pfl.left()[63],.2f)&&near(pfl.right()[63],.1f));
    // Source with no output route still has its own real post-FX PCM.
    pfl.requested=source;
    assert(render(&pfl));unchanged();
    assert(pfl.captured()==source&&near(pfl.left()[63],.25f)&&near(pfl.right()[63],.125f));
    assert(voiceCalls==4&&sourceCalls==4&&busCalls==4);
    assert(session.setLiveMix(epoch,2,voice,0.f,0.f));
    pfl.requested=voice;
    assert(render(&pfl,4)&&pfl.left().size()==4&&near(pfl.left()[3],.4f));
    assert(render(&pfl,60)&&pfl.left().size()==60&&near(pfl.left()[59],.4f)&&near(mL[59],0.f));
    assert(session.setLiveMuteSolo(epoch,2,voice,true,false));
    assert(render(&pfl)&&near(pfl.left()[63],.4f)&&near(mL[63],0.f)&&near(nL[63],0.f));
    for(auto rejected:{main,monitor,ChannelId{999999},ChannelId{}}){
        pfl.requested=rejected;assert(render(&pfl));
        assert(!pfl.captured().value&&pfl.left().empty()&&pfl.right().empty());
    }
    pfl.requested=voice;assert(render(&pfl)&&pfl.captured()==voice);
    assert(!render(&pfl,64,epoch+1)&&pfl.left().empty()&&!pfl.captured().value);
    assert(render(&pfl)&&pfl.captured()==voice);
    assert(!render(&pfl,64,epoch,true)&&pfl.left().empty()&&!pfl.captured().value);
    // End-to-end publisher cue: only MONITOR changes, after actual render.
    constexpr std::uint64_t routeKey=0x1234;
    const auto listen=[&](std::uint64_t key=0x1234,bool muted=false){
        return session.render(epoch,pins,4,mL.data(),mR.data(),64,muted,fx,
            nL.data(),nR.data(),{},{},{},false,nullptr,key);
    };
    assert(!session.selectPfl(epoch,2,routeKey,main));
    assert(!session.selectPfl(epoch,2,routeKey,monitor));
    assert(!session.selectPfl(epoch,2,routeKey,ChannelId{999999}));
    assert(!session.selectPfl(epoch+1,2,routeKey,voice));
    assert(session.selectPfl(epoch,2,routeKey,voice));
    assert(session.pflState(epoch,2,routeKey).requested==voice);
    assert(!session.pflState(epoch,2,routeKey).applied.value);
    assert(listen()&&near(nL[63],.1f)&&near(nR[63],.05f)&&near(mL[63],0.f));
    assert(session.pflState(epoch,2,routeKey).applied==voice);
    assert(session.selectPfl(epoch,2,routeKey,source));
    assert(listen()&&near(nL[63],.0625f)&&near(nR[63],.03125f)&&near(mL[63],0.f));
    assert(session.pflState(epoch,2,routeKey).applied==source);
    assert(session.selectPfl(epoch,2,routeKey,ChannelId{}));
    assert(listen()&&near(nL[63],0.f)&&near(nR[63],0.f));
    assert(!session.pflState(epoch,2,routeKey).requested.value);
    assert(session.selectPfl(epoch,2,routeKey,voice));
    assert(listen(routeKey+1)&&near(nL[63],0.f));
    assert(!session.pflState(epoch,2,routeKey).requested.value);
    assert(listen()&&near(nL[63],0.f)); // cannot silently rearm after rebind
    assert(session.selectPfl(epoch,2,routeKey,voice));
    assert(!listen(routeKey,true)&&!session.pflState(epoch,2,routeKey).requested.value);
    assert(listen()&&near(nL[63],0.f)); // cannot silently rearm after mute
    // Logical selection remains responsive without a physical monitor receipt.
    // Only a validated render route can make the selection audible.
    assert(session.selectPfl(epoch,2,0,voice));
    assert(session.pflState(epoch,2,0).requested==voice);
    assert(!session.pflState(epoch,2,0).applied.value);
    assert(listen(0)&&near(nL[63],0.f)&&near(mL[63],0.f));
    assert(session.pflState(epoch,2,0).requested==voice);
    assert(listen()&&near(nL[63],.1f)&&near(mL[63],0.f));
    assert(session.pflState(epoch,2,routeKey).applied==voice);
    assert(session.selectPfl(epoch,2,0,source));
    assert(session.selectPfl(epoch,2,0,voice));
    assert(session.selectPfl(epoch,2,0,source));
    assert(listen()&&near(nL[63],.0625f)&&near(mL[63],0.f));
    assert(session.pflState(epoch,2,routeKey).applied==source);
    assert(listen(0)&&!session.pflState(epoch,2,0).applied.value);
    assert(session.pflState(epoch,2,0).requested==source);
    assert(!listen(routeKey,true));
    assert(session.pflState(epoch,2,0).requested==source);
    assert(listen()&&near(nL[63],.0625f)); // no second click
    assert(session.pflState(epoch,2,routeKey).applied==source);
    assert(session.selectPfl(epoch,2,0,ChannelId{}));
    assert(listen()&&near(nL[63],0.f));
    assert(session.acceptedGraphRevision()==2);
    session.unpublish();session.pollRetirement();
    std::puts("PRIVATE_PFL_CAPTURE_PCM_PASS post FX, pre fader/mute, source-only, bus, unchanged MAIN/MONITOR, stale/muted readback");
}


static void verifyDormantRosterAdditionContinuity() {
    constexpr std::uint64_t epoch=9603;
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,3> create{
        add(0,ChannelRole::input,"VOICE",ProcessingFormat::stereo),
        add(1,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(2,ChannelRole::monitor,"MONITOR",ProcessingFormat::stereo)};
    const auto made=roster.edit(0,create);assert(made.ok());
    const auto voice=made.createdIds[0],main=made.createdIds[1],monitor=made.createdIds[2];
    const std::array<ChannelEdit,2> links{output(voice,main),send(voice,monitor,.25f,true)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=2;req.maxFrames=64;
    req.sources={{voice,0,1,true}};
    req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    DynamicNativeSessionPublisher live,reference;
    for(auto* p:{&live,&reference}){
        assert(p->commit(roster,req,0,epoch,epoch,true).ok());
        assert(p->setExternalOutput(epoch,1,voice,2,3,4));
    }
    struct Buffers {std::array<float,64> l{},r{},nl{},nr{},xl{},xr{};};
    Buffers actual,expected;
    std::array<float,64> inputL{},inputR{};
    inputL.fill(.25f);inputR.fill(.125f);
    const float* pins[]{inputL.data(),inputR.data()};
    const auto fx=+[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&](DynamicNativeSessionPublisher& p,Buffers& b,int frames){
        float* outputs[]{b.l.data(),b.r.data(),b.xl.data(),b.xr.data()};
        assert(p.render(epoch,pins,2,b.l.data(),b.r.data(),frames,false,fx,
            b.nl.data(),b.nr.data(),{},{},{},outputs,4));
    };
    const auto equal=[&](int n){
        for(int i=0;i<n;++i)
            assert(actual.l[i]==expected.l[i]&&actual.r[i]==expected.r[i]&&
                   actual.nl[i]==expected.nl[i]&&actual.nr[i]==expected.nr[i]&&
                   actual.xl[i]==expected.xl[i]&&actual.xr[i]==expected.xr[i]);
    };
    render(live,actual,64);render(reference,expected,64);equal(64);
    assert(actual.l[63]>.1f&&actual.nl[63]>.01f&&actual.xl[63]>.1f);
    assert(roster.rememberLiveMix(voice,.5f,0.f));
    assert(live.setChannelMix(epoch,1,voice,.5f,0.f));
    assert(reference.setChannelMix(epoch,1,voice,.5f,0.f));
    render(live,actual,7);render(reference,expected,7);equal(7);
    auto next=roster;
    auto track=add(1,ChannelRole::input,"EMPTY",ProcessingFormat::stereo);
    track.connectMainOnCreate=true;
    const auto added=next.edit(2,std::span<const ChannelEdit>(&track,1));assert(added.ok());
    const auto empty=added.createdIds[0];
    const auto publish=[&](const DynamicChannelRoster& candidate,const DynamicGraphRequest& request,
                           std::uint64_t revision){
        return live.commit(candidate,request,revision,epoch,epoch,false,
            {},false,false,nullptr,nullptr,false,{},0,{},true);
    };
    auto sourced=req;sourced.sources.push_back({empty,0,1,true});
    assert(!publish(next,sourced,1).ok()&&live.acceptedRevision()==1);
    assert(publish(next,req,1).ok());
    render(live,actual,57);render(reference,expected,57);equal(57);
    assert(live.appliedExternalOutput(epoch,2,voice)==(std::pair<int,int>{2,3}));
    auto bus=add(2,ChannelRole::group,"EMPTY AUX",ProcessingFormat::stereo);
    const auto busAdded=next.edit(3,std::span<const ChannelEdit>(&bus,1));assert(busAdded.ok());
    const auto aux=busAdded.createdIds[0];
    assert(publish(next,req,2).ok());
    render(live,actual,64);render(reference,expected,64);equal(64);
    assert(live.acceptedRevision()==3&&actual.l[63]>.05f&&actual.xl[63]>.05f);
    assert(!publish(next,req,3).ok());
    auto deletion=next;
    auto changed=req;changed.monitorLatencyPolicy=MonitorLatencyPolicy::aligned;
    auto extra=add(3,ChannelRole::input,"MORE");
    assert(next.edit(4,std::span<const ChannelEdit>(&extra,1)).ok());
    assert(!publish(next,changed,3).ok()&&live.acceptedRevision()==3);
    render(live,actual,64);render(reference,expected,64);equal(64);
    const auto erase=[&](const DynamicChannelRoster& candidate,const DynamicGraphRequest& request,
                         std::uint64_t revision,ChannelId id){
        return live.commit(candidate,request,revision,epoch,epoch,false,
            {},false,false,nullptr,nullptr,false,id,0,{},true);
    };
    auto unsafe=deletion;auto noSource=req;noSource.sources.clear();
    assert(unsafe.removeInputAndDisconnect(4,voice).ok());
    assert(!erase(unsafe,noSource,3,voice).ok()&&live.acceptedRevision()==3);
    assert(deletion.removeInputAndDisconnect(4,empty).ok());
    assert(erase(deletion,req,3,empty).ok());
    render(live,actual,64);render(reference,expected,64);equal(64);
    assert(deletion.removeBusAndRestoreSources(5,aux).ok());
    assert(!erase(deletion,req,3,aux).ok()); // stale
    assert(erase(deletion,req,4,aux).ok());
    render(live,actual,64);render(reference,expected,64);equal(64);
    assert(live.appliedExternalOutput(epoch,5,voice)==(std::pair<int,int>{2,3}));
    std::puts("DORMANT_ROSTER_CONTINUITY_PCM_PASS track/AUX add/delete, exact MAIN/MONITOR/EXT, in-flight slew, independent policy, unsafe edit rejected");
}

static void verifySameRevisionPhysicalSwitchReceipt() {
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,3> create{
        add(0,ChannelRole::input,"SWITCH"),add(1,ChannelRole::input,"KEEP"),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    const auto created=roster.edit(0,create);assert(created.ok());
    const auto a=created.createdIds[0],b=created.createdIds[1],main=created.createdIds[2];
    const std::array<ChannelEdit,2> links{output(a,main),output(b,main)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest request;request.physicalInputs=3;request.maxFrames=64;
    request.sources={{a,0,-1,false},{b,2,-1,false}};
    DynamicPreparedMixerBlock block;DynamicGraphError fault;
    assert(DynamicPreparedMixerBlock::compile(roster,request,block,fault));
    std::array<float,64> old{},next{},keep{},l{},r{};
    old.fill(.1f);next.fill(.3f);keep.fill(.2f);
    const float* pins[]{old.data(),next.data(),keep.data()};
    const auto fx=[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&](int n){return block.process(pins,3,l.data(),r.data(),n,fx);};
    assert(render(64));const float baseline=l[63];
    assert(baseline>.1f);
    std::uint64_t first=0,second=0,third=0;
    assert(!block.setPhysicalSource(a,3,-1,false,&first));
    assert(!block.setPhysicalSource(a,0,1,true,&first));
    assert(block.setPhysicalSource(a,1,-1,false,&first)&&first);
    assert(block.appliedPhysicalSourceTicket(a)==0);
    assert(render(16));assert(block.appliedPhysicalSourceTicket(a)==0);
    assert(block.requestedPhysicalSourceTicket(a)==first);
    std::uint64_t retry=0;
    assert(block.setPhysicalSource(a,1,-1,false,&retry)&&retry==first);
    assert(block.appliedPhysicalSourceTicket(a)==0);
    assert(l[0]>baseline&&l[15]>l[0]);
    assert(block.setPhysicalSource(a,0,-1,false,&second)&&second>first);
    assert(render(48));assert(block.appliedPhysicalSourceTicket(a)==0);
    assert(render(64));assert(block.appliedPhysicalSourceTicket(a)==second);
    assert(near(l[63],baseline));
    assert(block.setPhysicalSource(a,1,-1,false,&third)&&third>second);
    assert(block.appliedPhysicalSourceTicket(a)==0);
    assert(render(64));assert(block.appliedPhysicalSourceTicket(a)==third);
    assert(block.requestedPhysicalSourceTicket(a)==third);
    assert(block.setPhysicalSource(a,1,-1,false,&retry)&&retry==third);
    assert(block.appliedPhysicalSourceTicket(a)==third);
    const float installed=l[63];
    assert(render(64));
    for(int i=0;i<64;++i)assert(near(l[i],installed));
    assert(!block.setPhysicalSource(a,3,-1,false,&retry));
    assert(block.requestedPhysicalSourceTicket(a)==third&&block.appliedPhysicalSourceTicket(a)==third);
    assert(l[63]>baseline);
    std::puts("PHYSICAL_SOURCE_IDEMPOTENT_RETRY_PASS");
    std::puts("LIVE_PHYSICAL_SOURCE_RECEIPT_PCM_PASS same graph, 64-sample fade, A-B-A generations");
}

// Stereo retarget across every production sink in one native render.
// Distinct L/R values expose accidental mono/ordinal swaps. Independent
// MONITOR PRE send, physical EXT and programme tap all use the same fade.
static void verifyStereoPhysicalSwitchAcrossSinks() {
    constexpr std::uint64_t epoch=9604;
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,4> create{
        add(0,ChannelRole::input,"VOICE",ProcessingFormat::stereo),
        add(1,ChannelRole::input,"KEEP",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(3,ChannelRole::monitor,"MONITOR",ProcessingFormat::stereo)};
    auto made=roster.edit(0,create);assert(made.ok());
    const auto voice=made.createdIds[0],keep=made.createdIds[1],
        main=made.createdIds[2],monitor=made.createdIds[3];
    const std::array<ChannelEdit,3> links{
        output(voice,main),output(keep,main),send(voice,monitor,.25f,true)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=6;req.maxFrames=64;
    req.sources={{voice,0,1,true},{keep,4,5,true}};
    req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    DynamicNativeSessionPublisher p;
    assert(p.commit(roster,req,0,epoch,epoch,true).ok());
    assert(p.setExternalOutput(epoch,1,voice,2,3,4));
    std::array<std::array<float,64>,6> in{},out{};
    const std::array<float,6> values{.10f,.20f,.40f,.05f,.03f,.07f};
    std::array<const float*,6> pins{};
    for(int i=0;i<6;++i){in[i].fill(values[i]);pins[i]=in[i].data();}
    float* hardware[]{out[0].data(),out[1].data(),out[4].data(),out[5].data()};
    DynamicProgrammeTap tap;tap.requested=voice;
    int voiceCalls=0,keepCalls=0;
    const auto fx=[&](ChannelId id,float*,float*,int) noexcept {
        if(id==voice)++voiceCalls;
        if(id==keep)++keepCalls;
    };
    const auto render=[&](int n){
        assert(p.render(epoch,pins.data(),6,out[0].data(),out[1].data(),n,false,fx,
            out[2].data(),out[3].data(),{},{},{},hardware,4,{},0,nullptr,nullptr,false,nullptr,0,&tap));
        assert(tap.captured()==voice&&tap.left().size()==static_cast<std::size_t>(n));
        for(int i=0;i<n;++i){
            const float l=tap.left()[i],r=tap.right()[i];
            assert(near(out[0][i],l+values[4])&&near(out[1][i],r+values[5]));
            assert(near(out[2][i],l*.25f)&&near(out[3][i],r*.25f));
            assert(near(out[4][i],l)&&near(out[5][i],r));
        }
    };
    // Settle initial EXT ramp before sample-exact comparisons.
    assert(p.render(epoch,pins.data(),6,out[0].data(),out[1].data(),64,false,fx,
        out[2].data(),out[3].data(),{},{},{},hardware,4));
    render(64);
    std::uint64_t first=0,back=0,retry=0;
    assert(p.setPhysicalSource(epoch,1,voice,2,3,true,&first)&&first);
    render(16);
    assert(p.requestedPhysicalSourceTicket(epoch,1,voice)==first);
    assert(p.appliedPhysicalSourceTicket(epoch,1,voice)==0);
    for(int i=0;i<16;++i){
        const float a=static_cast<float>(i+1)/64.f;
        assert(near(tap.left()[i],values[0]+(values[2]-values[0])*a));
        assert(near(tap.right()[i],values[1]+(values[3]-values[1])*a));
    }
    assert(!p.setPhysicalSource(epoch,1,voice,2,2,true,&retry));
    assert(!p.setPhysicalSource(epoch,1,voice,2,6,true,&retry));
    assert(!p.setPhysicalSource(epoch,1,voice,2,-1,false,&retry));
    assert(p.setPhysicalSource(epoch,1,voice,2,3,true,&retry)&&retry==first);
    assert(p.setPhysicalSource(epoch,1,voice,0,1,true,&back)&&back>first);
    render(48);
    assert(near(tap.left().back(),values[2])&&near(tap.right().back(),values[3]));
    assert(p.appliedPhysicalSourceTicket(epoch,1,voice)==0);
    render(64);
    assert(near(tap.left().back(),values[0])&&near(tap.right().back(),values[1]));
    assert(p.appliedPhysicalSourceTicket(epoch,1,voice)==back);
    assert(p.setPhysicalSource(epoch,1,voice,0,1,true,&retry)&&retry==back);
    assert(p.acceptedRevision()==1&&voiceCalls==5&&keepCalls==5);
    std::puts("STEREO_RETARGET_ALL_SINKS_PCM_PASS");
}

// Exercise the native publisher's real retirement receipt across a live
// independent MONITOR and surviving EXT/programme sink. The control
// transaction waits for AUDIO, never the other way round.
static void verifyActiveTrackRetirementAcrossSinks() {
    constexpr std::uint64_t epoch=9605;
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,4> create{
        add(0,ChannelRole::input,"DELETE",ProcessingFormat::stereo),
        add(1,ChannelRole::input,"KEEP",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(3,ChannelRole::monitor,"MONITOR",ProcessingFormat::stereo)};
    auto made=roster.edit(0,create);assert(made.ok());
    const auto gone=made.createdIds[0],keep=made.createdIds[1],
        main=made.createdIds[2],monitor=made.createdIds[3];
    const std::array<ChannelEdit,4> links{
        output(gone,main),output(keep,main),send(gone,monitor,.5f,true),send(keep,monitor,.25f,true)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=64;
    req.sources={{gone,0,1,true},{keep,2,3,true}};
    req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    DynamicNativeSessionPublisher p;
    assert(p.commit(roster,req,0,epoch,epoch,true).ok());
    assert(p.setExternalOutput(epoch,1,keep,2,3,4));
    std::array<std::array<float,64>,4> in{};
    std::array<std::array<float,64>,6> out{};
    const std::array<float,4> values{.20f,.10f,.07f,.13f};
    std::array<const float*,4> pins{};
    for(int i=0;i<4;++i){in[i].fill(values[i]);pins[i]=in[i].data();}
    float* hardware[]{out[0].data(),out[1].data(),out[4].data(),out[5].data()};
    DynamicProgrammeTap tap;tap.requested=keep;
    const auto fx=[](ChannelId,float*,float*,int) noexcept {};
    const auto render=[&]{
        assert(p.render(epoch,pins.data(),4,out[0].data(),out[1].data(),64,false,fx,
            out[2].data(),out[3].data(),{},{},{},hardware,4,{},0,nullptr,nullptr,false,nullptr,0,&tap));
    };
    render();render();
    auto candidate=roster;assert(candidate.removeInputAndDisconnect(roster.revision(),gone).ok());
    auto next=req;next.sources.erase(next.sources.begin());
    // No timing-policy change may use the live exception.
    auto wrong=next;wrong.monitorLatencyPolicy=MonitorLatencyPolicy::aligned;
    assert(!p.commit(candidate,wrong,1,epoch,epoch,false,{},false,false,nullptr,nullptr,
        false,gone,128).ok());
    assert(p.acceptedRevision()==1);
    // Without AUDIO receipt, bounded timeout leaves the original graph.
    auto timeout=p.commit(candidate,next,1,epoch,epoch,false,{},false,false,nullptr,nullptr,
        false,gone,128);
    assert(timeout.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable);
    assert(p.acceptedRevision()==1);
    render();assert(near(out[0][63],.27f));
    using Fault=DynamicNativeSessionPublisher::Fault;
    const auto begin=[&]{return p.commit(candidate,next,1,epoch,epoch,false,{},false,false,nullptr,nullptr,
        false,gone,128,{},false,false,false,RetirementCommitMode::begin);};
    assert(begin().fault==Fault::retirementPending);
    assert(p.pollDeferredRetirement().fault==Fault::retirementPending);
    // A competing candidate whose physical gate declines cannot cancel an
    // unrelated pending channel retirement on the accepted graph.
    int rejectedGates=0;
    const auto reject=[&]{++rejectedGates;return false;};
    const auto rejected=p.commit(roster,req,1,epoch,epoch,true,{},false,false,nullptr,nullptr,
        false,{},0,{},false,false,false,RetirementCommitMode::synchronous,reject);
    assert(rejected.fault==Fault::staleDevice&&rejectedGates==1&&p.acceptedRevision()==1);
    assert(p.pollDeferredRetirement().fault==Fault::retirementPending);
    std::puts("DECLINED_GATE_PRESERVES_PENDING_RETIREMENT_PASS");
    // Complete an actual prior request and leave its receipt in the audio
    // slot. A new request must NOT consume it before another callback.
    render();render();render();
    assert(p.pollDeferredRetirement().ok());
    p.cancelDeferredRetirement();
    assert(begin().fault==Fault::retirementPending);
    assert(p.pollDeferredRetirement().fault==Fault::retirementPending);
    std::puts("CHANNEL_RETIREMENT_STALE_GENERATION_REJECTED_PASS");
    p.cancelDeferredRetirement();render();render();
    assert(near(out[0][63],.27f));
    assert(begin().fault==Fault::retirementPending);
    bool sawFade=false;float previous=values[0];
    do {
        render();
        for(int i=0;i<64;++i){
            assert(tap.captured()==keep&&near(tap.left()[i],values[2])&&near(tap.right()[i],values[3]));
            assert(near(out[4][i],values[2])&&near(out[5][i],values[3]));
            const float contribution=out[0][i]-values[2];
            assert(contribution>=-3e-5f&&contribution<=previous+3e-5f);
            assert(near(out[1][i]-values[3],contribution*.5f));
            assert(near(out[2][i]-values[2]*.25f,contribution*.5f));
            assert(near(out[3][i]-values[3]*.25f,contribution*.25f));
            if(contribution>1e-5f&&contribution<values[0]-1e-5f)sawFade=true;
            previous=contribution;
        }
        assert(p.acceptedRevision()==1);
    }while(p.pollDeferredRetirement().fault==Fault::retirementPending);
    assert(p.pollDeferredRetirement().ok());
    // Simulate a live fader edit on a surviving channel while the retirement
    // was pending; fresh candidate retains the accepted target and ramp.
    assert(p.setChannelMix(epoch,1,keep,.5f,0.f));
    assert(candidate.rememberLiveMix(keep,.5f,0.f));
    const auto result=p.commit(candidate,next,1,epoch,epoch,false,{},false,false,nullptr,nullptr,
        false,gone,128,{},false,false,false,RetirementCommitMode::resume);
    assert(result.ok()&&sawFade&&p.acceptedRevision()==2);
    std::puts("ASYNC_ACTIVE_TRACK_RETIREMENT_PCM_PASS");
    render();
    for(int f=0;f<64;++f){
        const float gain=1.f-.5f*static_cast<float>(f+1)/64.f;
        assert(near(out[0][f],values[2]*gain)&&near(out[1][f],values[3]*gain));
        assert(near(out[4][f],values[2]*gain)&&near(out[5][f],values[3]*gain));
        assert(tap.captured()==keep&&near(tap.left()[f],values[2]*gain));
        assert(near(out[2][f],values[2]*.25f)&&near(out[3][f],values[3]*.25f));
    }
    std::puts("ASYNC_CHANNEL_RETIREMENT_LATEST_CONTROLS_PCM_PASS");
    assert(p.appliedExternalOutput(epoch,2,keep)==(std::pair<int,int>{2,3}));
    tap.requested=gone;render();assert(tap.state()==DynamicProgrammeTap::State::unavailable);
    std::puts("ACTIVE_TRACK_RETIREMENT_ALL_SINKS_PCM_PASS");
}

// Parallel SEND-only BUS/FX return removal uses the same single-render
// retirement proof. Exclusive primary OUT restoration is NOT equivalent.
void verifyLiveParallelBusRetirement() {
    constexpr std::uint64_t epoch=9606;
    for(auto role:{ChannelRole::group,ChannelRole::fxReturn}){
        DynamicChannelRoster roster;
        const std::array<ChannelEdit,4> create{
            add(0,ChannelRole::input,"KEEP",ProcessingFormat::stereo),
            add(1,role,"REMOVE",ProcessingFormat::stereo),
            add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
            add(3,ChannelRole::monitor,"MON",ProcessingFormat::stereo)};
        auto made=roster.edit(0,create);assert(made.ok());
        const auto keep=made.createdIds[0],gone=made.createdIds[1],
            main=made.createdIds[2],mon=made.createdIds[3];
        const std::array<ChannelEdit,5> links{
            output(keep,main),output(gone,main),send(keep,gone,.5f),
            send(keep,mon,.25f,true),send(gone,mon,.25f,true)};
        assert(roster.edit(1,links).ok());
        DynamicGraphRequest req;req.physicalInputs=2;req.maxFrames=64;
        req.sources={{keep,0,1,true}};
        req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
        DynamicNativeSessionPublisher p;
        assert(p.commit(roster,req,0,epoch,epoch,true).ok());
        assert(p.setExternalOutput(epoch,1,keep,2,3,4));
        std::array<float,64> inL{},inR{};inL.fill(.2f);inR.fill(.1f);
        const float* pins[]{inL.data(),inR.data()};
        std::array<std::array<float,64>,6> out{};
        float* hw[]{out[0].data(),out[1].data(),out[4].data(),out[5].data()};
        DynamicProgrammeTap tap;tap.requested=keep;
        int keepCalls=0,returnCalls=0;
        const auto fx=[&](ChannelId id,float* l,float* rr,int n) noexcept {
            if(id==keep)++keepCalls;
            if(id==gone){++returnCalls;for(int f=0;f<n;++f){l[f]*=.5f;rr[f]*=.5f;}}
        };
        const auto render=[&]{
            const int before=keepCalls;
            assert(p.render(epoch,pins,2,out[0].data(),out[1].data(),64,false,fx,
                out[2].data(),out[3].data(),{},{},{},hw,4,{},0,nullptr,nullptr,false,nullptr,0,&tap));
            assert(keepCalls==before+1);
        };
        render();render();assert(returnCalls==2&&near(out[0][63],.25f));
        auto next=roster;assert(next.removeBusAndRestoreSources(roster.revision(),gone).ok());
        using Fault=DynamicNativeSessionPublisher::Fault;
        assert(p.commit(next,req,1,epoch,epoch,false,{},false,false,nullptr,nullptr,false,gone,128,
            {},false,false,false,RetirementCommitMode::begin).fault==Fault::retirementPending);
        float previous=.05f;bool sawFade=false;
        do{
            render();
            for(int f=0;f<64;++f){
                const float wet=out[0][f]-.2f;
                assert(wet>=-3e-5f&&wet<=previous+3e-5f);
                assert(near(out[1][f],.1f+wet*.5f));
                assert(near(out[2][f],.05f+wet*.25f)&&near(out[3][f],.025f+wet*.125f));
                assert(near(out[4][f],.2f)&&near(out[5][f],.1f));
                assert(tap.captured()==keep&&near(tap.left()[f],.2f)&&near(tap.right()[f],.1f));
                if(wet>1e-5f&&wet<.05f-1e-5f)sawFade=true;
                previous=wet;
            }
            assert(p.acceptedRevision()==1);
        }while(p.pollDeferredRetirement().fault==Fault::retirementPending);
        assert(p.pollDeferredRetirement().ok());
        const auto result=p.commit(next,req,1,epoch,epoch,false,{},false,false,nullptr,nullptr,false,gone,128,
            {},false,false,false,RetirementCommitMode::resume);
        assert(result.ok()&&sawFade&&p.acceptedRevision()==2);
        render();const int after=returnCalls;render();assert(returnCalls==after);
        assert(near(out[0][63],.2f)&&near(out[2][63],.05f));
        tap.requested=gone;render();assert(tap.state()==DynamicProgrammeTap::State::unavailable);
        // A primary-routed source would be reconnected to MAIN. Reject
        // before retirement: no callback wait, no faded/altered old graph.
        DynamicChannelRoster exclusive;
        auto ex=exclusive.edit(0,create);assert(ex.ok());
        const auto src=ex.createdIds[0],bus=ex.createdIds[1],dst=ex.createdIds[2];
        const std::array<ChannelEdit,2> primary{output(src,bus),output(bus,dst)};
        assert(exclusive.edit(1,primary).ok());
        auto exReq=req;exReq.sources={{src,0,1,true}};
        DynamicNativeSessionPublisher q;
        assert(q.commit(exclusive,exReq,0,epoch,epoch,true).ok());
        assert(q.render(epoch,pins,2,out[0].data(),out[1].data(),64,false,fx,out[2].data(),out[3].data()));
        const float original=out[0][63];
        auto changed=exclusive;assert(changed.removeBusAndRestoreSources(exclusive.revision(),bus).ok());
        auto rejected=q.commit(changed,exReq,1,epoch,epoch,false,{},false,false,nullptr,nullptr,false,bus,128);
        assert(rejected.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable&&q.acceptedRevision()==1);
        assert(q.render(epoch,pins,2,out[0].data(),out[1].data(),64,false,fx,out[2].data(),out[3].data()));
        assert(near(out[0][63],original));
        // The ordinary fallback is a fresh candidate, not another fade.
        // A declined physical gate preserves the exact old graph; an
        // accepted one atomically installs the restored primary OUT and EXT.
        assert(q.setExternalOutput(epoch,1,src,2,3,4));
        int gates=0;
        const auto fallback=[&](bool admit){
            return q.commit(changed,exReq,1,epoch,epoch,true,{},false,false,nullptr,nullptr,
                false,{},0,{},false,false,false,RetirementCommitMode::synchronous,
                [&]{++gates;return admit;},4);
        };
        assert(!fallback(false).ok()&&gates==1&&q.acceptedRevision()==1);
        assert(q.pollDeferredRetirement().fault!=Fault::retirementPending);
        assert(q.render(epoch,pins,2,out[0].data(),out[1].data(),64,false,fx,
            out[2].data(),out[3].data(),{},{},{},hw,4));
        assert(near(out[0][63],original)&&near(out[4][63],.2f));
        assert(fallback(true).ok()&&gates==2&&q.acceptedRevision()==2);
        assert((q.externalOutput(epoch,2,src)==std::pair<int,int>{2,3}));
        assert(q.render(epoch,pins,2,out[0].data(),out[1].data(),64,false,fx,
            out[2].data(),out[3].data(),{},{},{},hw,4));
        assert(near(out[0][63],.2f)&&near(out[1][63],.1f));
        assert(near(out[4][63],.2f)&&near(out[5][63],.1f));
    }
    std::puts("EXCLUSIVE_BUS_LATE_GATED_FALLBACK_PCM_PASS");
    std::puts("LIVE_PARALLEL_BUS_FX_RETIREMENT_PCM_PASS");
    std::puts("ASYNC_BUS_FX_RETIREMENT_SINGLE_RENDER_PCM_PASS");
}

// Add a parallel SEND while a surviving fader is mid-ramp.
void verifyLiveWireAdditionContinuity(){
    constexpr std::uint64_t epoch=9607;
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,4> create{
        add(0,ChannelRole::input,"KEEP",ProcessingFormat::stereo),
        add(1,ChannelRole::input,"ADD SEND",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(3,ChannelRole::monitor,"MON",ProcessingFormat::stereo)};
    auto made=roster.edit(0,create);assert(made.ok());
    const auto keep=made.createdIds[0],src=made.createdIds[1],
        main=made.createdIds[2],mon=made.createdIds[3];
    const std::array<ChannelEdit,3> links{output(keep,main),output(src,main),send(keep,mon,.25f,true)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=64;
    req.sources={{keep,0,1,true},{src,2,3,true}};
    req.monitorLatencyPolicy=MonitorLatencyPolicy::independent;
    DynamicNativeSessionPublisher p;
    assert(p.commit(roster,req,0,epoch,epoch,true).ok());
    assert(p.setExternalOutput(epoch,1,keep,2,3,4));
    std::array<std::array<float,64>,4> in{};
    in[0].fill(.2f);in[1].fill(.1f);in[2].fill(.08f);in[3].fill(.04f);
    const float* pins[]{in[0].data(),in[1].data(),in[2].data(),in[3].data()};
    std::array<std::array<float,64>,6> out{};
    float* hw[]{out[0].data(),out[1].data(),out[4].data(),out[5].data()};
    DynamicProgrammeTap tap;tap.requested=keep;
    int calls=0;
    const auto fx=[&](ChannelId id,float*,float*,int) noexcept {if(id==keep)++calls;};
    const auto render=[&](int frames){
        const auto before=calls;
        assert(p.render(epoch,pins,4,out[0].data(),out[1].data(),frames,false,fx,
            out[2].data(),out[3].data(),{},{},{},hw,4,{},0,nullptr,nullptr,false,nullptr,0,&tap));
        assert(calls==before+1);
    };
    render(64);render(64);
    assert(near(out[2][63],.05f)&&near(out[4][63],.2f));
    assert(p.setChannelMix(epoch,1,keep,.5f,0.f));
    assert(roster.rememberLiveMix(keep,.5f,0.f));
    render(16);
    auto next=roster;
    WireChange connect;connect.kind=WireChange::Kind::connect;connect.from=src;
    connect.to=mon;connect.gain=.5f;connect.preFader=true;
    const std::array<WireChange,1> changes{connect};
    assert(next.wireTransaction(roster.revision(),changes).ok());
    assert(p.commit(next,req,1,epoch,epoch,false,{},true,false,nullptr,nullptr,false,{},0,{},false,true).ok());
    int samples=0;
    for(int frames:{8,24,32}){
        render(frames);
        for(int f=0;f<frames;++f){
            ++samples;
            const float dry=.2f*(1.f-.5f*std::min(64,16+samples)/64.f);
            const float cue=.05f+.04f*samples/64.f;
            assert(near(out[0][f],dry+.08f)&&near(out[1][f],dry*.5f+.04f));
            assert(near(out[2][f],cue)&&near(out[3][f],cue*.5f));
            assert(near(out[4][f],dry)&&near(out[5][f],dry*.5f));
            assert(tap.captured()==keep&&near(tap.left()[f],dry)&&near(tap.right()[f],dry*.5f));
        }
    }
    assert(p.appliedExternalOutput(epoch,2,keep)==(std::pair<int,int>{2,3}));
    auto removed=next;
    WireChange unplug;unplug.kind=WireChange::Kind::remove;unplug.from=src;
    unplug.edgeId=next.find(src)->sends.back().edgeId;
    const std::array<WireChange,1> removals{unplug};
    assert(removed.wireTransaction(next.revision(),removals).ok());
    auto rejected=p.commit(removed,req,2,epoch,epoch,false,{},true,false,nullptr,nullptr,false,{},0,{},false,true);
    assert(rejected.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable&&p.acceptedRevision()==2);
    render(64);assert(near(out[2][63],.09f)&&near(out[4][63],.1f));
    // A genuine parallel removal uses the live ticket path, in contrast to
    // SOURCE ONLY (an exclusive topology change). Keep every unaffected
    // sink sample-identical across the pending fade and final publication.
    const auto unaffected=out;
    const auto removeLive=[&](RetirementCommitMode phase) {
        return p.commit(removed,req,2,epoch,epoch,false,{},true,false,nullptr,nullptr,
                        false,{},0,{},false,false,true,phase);
    };
    using Fault=DynamicNativeSessionPublisher::Fault;
    assert(removeLive(RetirementCommitMode::begin).fault==Fault::retirementPending);
    assert(p.acceptedRevision()==2 && p.pollDeferredRetirement().fault==Fault::retirementPending);
    const auto checkHealthy=[&](int frames){
        for(int f=0;f<frames;++f){
            for(int sink:{0,1,4,5})assert(out[sink][f]==unaffected[sink][f]);
            assert(tap.captured()==keep&&tap.left()[f]==unaffected[4][f]&&
                   tap.right()[f]==unaffected[5][f]);
        }
    };
    render(64);
    checkHealthy(64);
    for(int f=0;f<64;++f){
        const float cue=.05f+.04f*(63-f)/64.f;
        assert(near(out[2][f],cue)&&near(out[3][f],cue*.5f));
    }
    auto receipt=p.pollDeferredRetirement();
    for(int block=0;block<4&&receipt.fault==Fault::retirementPending;++block){
        render(64);
        checkHealthy(64);
        for(int f=0;f<64;++f)
            assert(near(out[2][f],.05f)&&near(out[3][f],.025f));
        receipt=p.pollDeferredRetirement();
    }
    assert(receipt.ok());
    assert(removeLive(RetirementCommitMode::resume).ok() && p.acceptedRevision()==3);
    render(64);
    checkHealthy(64);
    for(int f=0;f<64;++f)
        assert(near(out[2][f],.05f)&&near(out[3][f],.025f));
    auto exclusive=removed;
    const auto* selected=removed.find(src);
    assert(selected&&selected->sends.size()==1&&selected->sends.front().primaryOutput);
    const std::array<WireChange,1> unplugPrimary{{
        {WireChange::Kind::remove,src,main,selected->sends.front().edgeId}
    }};
    assert(exclusive.wireTransaction(removed.revision(),unplugPrimary).ok());
    const auto denied=p.commit(exclusive,req,3,epoch,epoch,false,{},true,false,nullptr,nullptr,
                              false,{},0,{},false,false,true,RetirementCommitMode::begin);
    assert(denied.fault==Fault::continuityUnavailable && p.acceptedRevision()==3);
    assert(p.pollDeferredRetirement().fault==Fault::retirementCancelled);
    render(64);
    checkHealthy(64);
    for(int f=0;f<64;++f)
        assert(near(out[2][f],.05f)&&near(out[3][f],.025f));
    std::puts("LIVE_WIRE_PRIMARY_OUT_VETO_HEALTHY_SINKS_PCM_PASS");
    std::puts("LIVE_WIRE_PARALLEL_RETIREMENT_HEALTHY_SINKS_PCM_PASS");
    std::puts("LIVE_WIRE_ADDITION_CONTINUITY_PCM_PASS");
}

// Candidate preparation must never close output for a rejected edit.
// Verify the actual publisher, not a mock of its gate ordering.
static void verifyLateTopologyPublicationGate() {
    constexpr std::uint64_t epoch=9650;
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,2> create{
        add(0,ChannelRole::input,"VOICE"),
        add(1,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    auto made=roster.edit(0,create);assert(made.ok());
    const auto voice=made.createdIds[0],main=made.createdIds[1];
    const std::array<ChannelEdit,1> links{output(voice,main)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=1;req.maxFrames=64;
    req.sources={{voice,0,-1,false}};
    DynamicNativeSessionPublisher p;
    assert(p.commit(roster,req,0,epoch,epoch,true).ok());
    int gates=0;
    const auto gate=[&]{++gates;return true;};
    const auto commit=[&](const DynamicGraphRequest& candidate,std::uint64_t rev,
                          std::uint64_t active,bool gated=true,
                          const std::function<bool()>& valid={}){
        return p.commit(roster,candidate,rev,epoch,active,gated,{},false,false,
            nullptr,nullptr,false,{},0,valid,false,false,false,
            RetirementCommitMode::synchronous,gate);
    };
    auto invalid=req;invalid.sources[0].inputL=10;
    assert(!commit(invalid,1,epoch).ok()&&gates==0);
    assert(!commit(req,0,epoch).ok()&&gates==0);
    assert(!commit(req,1,epoch+1).ok()&&gates==0);
    assert(!commit(req,1,epoch,false).ok()&&gates==0);
    assert(!commit(req,1,epoch,true,[]{return false;}).ok()&&gates==0);
    int checks=0;
    assert(!commit(req,1,epoch,true,[&]{return ++checks==1;}).ok()&&gates==0);
    int rejectedGates=0;
    const auto reject=[&]{++rejectedGates;return false;};
    assert(!p.commit(roster,req,1,epoch,epoch,true,{},false,false,nullptr,nullptr,
        false,{},0,{},false,false,false,RetirementCommitMode::synchronous,reject).ok());
    assert(rejectedGates==1&&p.acceptedRevision()==1);
    assert(commit(req,1,epoch).ok()&&gates==1);
    assert(!commit(req,1,epoch).ok()&&gates==1);
    assert(commit(req,2,epoch).ok()&&gates==2);
    std::puts("LATE_TOPOLOGY_PUBLICATION_GATE_PASS");
}

// Same-device graph replacement must publish the installed EXT targets
// atomically, including a dormant strip. Never carry across device epochs.
static void verifySameEpochExternalPublication() {
    constexpr std::uint64_t epoch=9651;
    DynamicChannelRoster roster;
    const std::array<ChannelEdit,3> create{
        add(0,ChannelRole::input,"VOICE",ProcessingFormat::stereo),
        add(1,ChannelRole::input,"DORMANT",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    auto made=roster.edit(0,create);assert(made.ok());
    const auto voice=made.createdIds[0],dormant=made.createdIds[1],main=made.createdIds[2];
    const std::array<ChannelEdit,2> links{output(voice,main),output(dormant,main)};
    assert(roster.edit(1,links).ok());
    DynamicGraphRequest req;req.physicalInputs=2;req.maxFrames=64;
    req.sources={{voice,0,1,true}};
    DynamicNativeSessionPublisher p;
    assert(p.commit(roster,req,0,epoch,epoch,true).ok());
    assert(p.setExternalOutput(epoch,1,voice,2,3,6));
    assert(p.setExternalOutput(epoch,1,dormant,4,5,6));
    const auto carry=[&](std::uint64_t rev,std::uint64_t ep,int count){
        return p.commit(roster,req,rev,ep,ep,true,{},false,false,nullptr,nullptr,false,{},0,{},
            false,false,false,RetirementCommitMode::synchronous,{},count);
    };
    assert(!carry(1,epoch,4).ok()); // invalid second pair rejects entire candidate
    assert((p.externalOutput(epoch,1,voice)==std::pair<int,int>{2,3}));
    assert(!carry(1,epoch+1,6).ok());
    assert(carry(1,epoch,6).ok());
    assert((p.externalOutput(epoch,2,voice)==std::pair<int,int>{2,3}));
    assert((p.externalOutput(epoch,2,dormant)==std::pair<int,int>{4,5}));
    assert((p.appliedExternalOutput(epoch,2,voice)==std::pair<int,int>{-1,-1}));
    std::array<float,64> inL{},inR{},mainL{},mainR{},extL{},extR{},unusedL{},unusedR{};
    inL.fill(.2f);inR.fill(.1f);
    const float* pins[]{inL.data(),inR.data()};
    float* hw[]{mainL.data(),mainR.data(),extL.data(),extR.data(),unusedL.data(),unusedR.data()};
    const auto fx=+[](ChannelId,float*,float*,int) noexcept{};
    assert(p.render(epoch,pins,2,mainL.data(),mainR.data(),64,false,fx,
        nullptr,nullptr,{},{},{},hw,6));
    assert(near(extL[63],.2f)&&near(extR[63],.1f));
    assert((p.appliedExternalOutput(epoch,2,voice)==std::pair<int,int>{2,3}));
    assert(p.setExternalOutput(epoch,2,voice,-1,-1,6));
    assert(carry(2,epoch,6).ok());
    assert((p.externalOutput(epoch,3,voice)==std::pair<int,int>{-1,-1}));
    assert(p.commit(roster,req,3,epoch+1,epoch+1,true).ok());
    assert((p.externalOutput(epoch+1,4,dormant)==std::pair<int,int>{-1,-1}));
    std::puts("SAME_EPOCH_EXTERNAL_PUBLICATION_PCM_PASS");
}

static void nativeSourceReadbackIndexRegression() {
    std::vector<DynamicSourcePatch> sources;
    sources.reserve(305);
    for(std::uint64_t i=0;i<300;++i)
        sources.push_back({{9007199254740993ULL+7*i},0,-1,false});
    sources.push_back({{17},-1,-1,true,DynamicSourceKind::playerDeck,parkedApplicationPcmSourceId});
    sources.push_back({{17},-1,-1,true,DynamicSourceKind::playerDeck,applicationPcmSourceId});
    sources.push_back({{17},4,-1,false}); // retain physical evidence, not the second face
    sources.push_back({{19},-1,-1,true,DynamicSourceKind::playerDeck,parkedApplicationPcmSourceId});
    const NativeSourceStatusIndex index(sources);
    for(const auto& candidate:sources){
        const auto id=candidate.id;
        const auto first=std::find_if(sources.begin(),sources.end(),[&](const auto& source){
            return source.id==id&&!(source.kind==DynamicSourceKind::playerDeck&&source.deckId==parkedApplicationPcmSourceId);
        });
        const bool physical=std::any_of(sources.begin(),sources.end(),[&](const auto& source){
            return source.id==id&&source.kind==DynamicSourceKind::physical;
        });
        assert(index.visible(id)==(first==sources.end()?nullptr:&*first));
        assert(index.hasPhysical(id)==physical);
    }
    assert(!index.visible({19})&&!index.hasPhysical({19}));
    assert(!index.visible({21})&&!index.hasPhysical({21}));
}

int main() {
    nativeSourceReadbackIndexRegression();
    verifySameEpochExternalPublication();
    verifyLateTopologyPublicationGate();
    verifyLiveWireAdditionContinuity();
    verifyLiveParallelBusRetirement();
    verifyActiveTrackRetirementAcrossSinks();
    verifyStereoPhysicalSwitchAcrossSinks();
    verifySameRevisionPhysicalSwitchReceipt();
    verifyDormantRosterAdditionContinuity();
    verifyPrivatePflCapturePcm();
    armix::ducker_test::run(); // same standalone core cases in existing fast CI
    verifyAutoDuckerKeyScope();
    verifyAutoDuckerPostFaderDependencies();
    verifyHeadphoneStarterAndDormantSinkPcm();
    verifyDualMixSharedReturnPcm();
    verifyNativeAuxAndBusRemovalPreservesUnrelatedPcm();
    verifyNativeDeleteTrackRetainsUnrelatedWires();
    verifyGroupMuteAffectsRealNativePcm();
    verifySourceOnlyParallelMainVsExclusivePrimaryPcm();
    verifyHeldDragIntermediatePcmOnOriginalChannels();
    verifyOriginalAndAddedInputsShareNativePcmControls();
    verifyPrimaryOutKeepsCanonicalEdgeIdentity();
    verifyDefaultNativeMainEdgeAndDisconnectedRestore();
    verifyAtomicWireTransactionAndZeroSampleHops();

    // WIRE-first regression: PRE and POST to the SAME destination are
    // NOT two valid edges. Reject before accepting duplicate dry PCM.
    // A failed compile must preserve the previous prepared graph.
    {
        DynamicChannelRoster roster;
        const std::array<ChannelEdit,2> create{
            add(0,ChannelRole::input,"WIRE SRC"),
            add(1,ChannelRole::main,"MAIN",ProcessingFormat::stereo)
        };
        const auto created=roster.edit(0,create);
        assert(created.ok() && created.createdIds.size()==2);
        const auto src=created.createdIds[0], dst=created.createdIds[1];
        const std::array<ChannelEdit,1> first{output(src,dst)};
        assert(roster.edit(1,first).ok());
        DynamicGraphRequest request;
        request.maxFrames=64;
        DynamicPreparedMixerBlock block;
        DynamicGraphError fault;
        assert(DynamicPreparedMixerBlock::compile(roster,request,block,fault));
        assert(block.channelCount()==2);
        const std::array<ChannelEdit,1> duplicate{send(src,dst,.5f,true)};
        assert(roster.edit(2,duplicate).ok()); // legacy draft may still hold it
        assert(!DynamicPreparedMixerBlock::compile(roster,request,block,fault));
        assert(fault.fault==DynamicGraphFault::duplicateSend);
        assert(block.channelCount()==2); // previous prepared PCM untouched
    }

    verifyConsoleWirePrimaryOutputPcm();
    verifyRealtimeSlewAndNativeChannelIdContinuousControls();
    verifyPerEdgeSendEnablePcm();
    verifyDigitalInputGainBeforeFxPcm();
    verifyInputPolarityPcm();
    constexpr std::uint64_t epoch=77;
    constexpr float center=.7071067811865475f;
    DynamicAcceptedSession session;
    DynamicGraphRequest route;route.physicalInputs=2;route.maxFrames=64;
    std::array<ChannelEdit,4> create{
        add(0,ChannelRole::input,"LEAD"),
        add(1,ChannelRole::input,"BACKING"),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo),
        add(3,ChannelRole::monitor,"MONITOR",ProcessingFormat::stereo)};
    auto applied=session.edit(0,0,create,route,epoch,epoch,true);
    assert(applied.ok()&&session.acceptedRosterRevision()==1);
    assert(session.acceptedGraphRevision()==1);
    const auto micA=applied.edit.createdIds[0],micB=applied.edit.createdIds[1];
    const auto main=applied.edit.createdIds[2],monitor=applied.edit.createdIds[3];
    assert(session.acceptedRoster().size()==4);
    std::array<ChannelEdit,4> links{
        output(micA,main),output(micB,main),
        send(micA,monitor,.2f),send(micB,monitor,.25f)};
    route.sources={{micA,0,-1,false},{micB,1,-1,false}};
    applied=session.edit(1,1,links,route,epoch,epoch,true);
    assert(applied.ok()&&applied.graphRevision==2);
    std::array<float,64> a{},b{},l{},r{},ml{},mr{};
    a.fill(.2f);b.fill(.4f);
    const float* inputs[]{a.data(),b.data()};
    ChannelId group{},fx{};
    const auto processFx=[&](ChannelId id,float* left,float* right,int frames) noexcept {
        const float gain=id==group?2.f:id==fx?.5f:1.f;
        for(int i=0;i<frames;++i){left[i]*=gain;right[i]*=gain;}
    };
    const auto render=[&](int n=64) {
        return session.render(epoch,inputs,2,l.data(),r.data(),n,
                              false,processFx,ml.data(),mr.data());
    };
    assert(render());
    assert(near(l[63],(.2f+.4f)*center));
    assert(near(ml[63],(.2f*.2f+.4f*.25f)*center));
    // M5.3 native SOURCE changes physical pins but not VST3, ChannelId,
    // send graph, or output ownership. Stage no callback memory and ramp
    // over 4+16+32+12 real samples with independent MONITOR taps.
    assert(!session.setLivePhysicalSource(epoch-1,2,micA,1,-1,false));
    assert(!session.setLivePhysicalSource(epoch,1,micA,1,-1,false));
    assert(!session.setLivePhysicalSource(epoch,2,micA,2,-1,false));
    assert(!session.setLivePhysicalSource(epoch,2,micA,1,0,true));
    assert(session.setLivePhysicalSource(epoch,2,micA,1,-1,false));
    assert(session.acceptedPhysicalRequest().sources[0].inputL==1);
    assert(render(4));
    assert(l[3]>(.2f+.4f)*center && l[3]<(.4f+.4f)*center);
    assert(render(16)&&render(32)&&render(12));
    assert(near(l[11],(.4f+.4f)*center));
    assert(near(ml[11],(.4f*.2f+.4f*.25f)*center));
    // Shared hardware input is intentionally legal. Both lanes receive the
    // same capture buffer independently, including their independent MON sends.
    const auto& shared=session.acceptedPhysicalRequest().sources;
    assert(shared.size()==2&&shared[0].id==micA&&shared[1].id==micB&&
           shared[0].inputL==1&&shared[1].inputL==1);
    assert(session.setLiveMix(epoch,2,micA,.5f,0.f)&&render());
    assert(near(l[63],(.4f*.5f+.4f)*center));
    assert(session.setLiveMix(epoch,2,micA,1.f,0.f)&&render());
    assert(near(l[63],(.4f+.4f)*center));
    std::puts("SHARED_HARDWARE_INPUT_PCM_PASS stable ChannelIds, independent gains and monitor sends");
    // A last-target-wins reverse retains the same PCM and plugin graph.
    assert(session.setLivePhysicalSource(epoch,2,micA,0,-1,false));
    assert(render());
    assert(near(l[63],(.2f+.4f)*center));
    assert(near(ml[63],(.2f*.2f+.4f*.25f)*center));
    assert(session.acceptedGraphRevision()==2);
    // E1: structural draft pins are preflighted BEFORE accepted SOURCE
    // reconciliation. Out-of-range or same-pin stereo must not be hidden by
    // an earlier valid MONO source, falsely ACKed, or silence existing PCM.
    ChannelEdit renameAttempt;
    renameAttempt.kind=ChannelEdit::Kind::rename;
    renameAttempt.id=micA;
    renameAttempt.text="MUST_NOT_APPEAR_AFTER_REJECTION";
    const std::array<ChannelEdit,1> structuralAttempt{renameAttempt};
    auto invalidSource=route;
    invalidSource.sources[0].inputL=2; // exactly physicalInputs
    auto deniedSource=session.edit(2,2,structuralAttempt,invalidSource,epoch,epoch,true);
    assert(!deniedSource.ok());
    assert(deniedSource.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(deniedSource.native.fault==DynamicNativeSessionPublisher::Fault::invalidGraph);
    assert(deniedSource.native.graphError.fault==DynamicGraphFault::invalidSource);
    assert(deniedSource.edit.createdIds.empty());
    assert(session.acceptedGraphRevision()==2);
    assert(session.acceptedRosterRevision()==2);
    assert(session.acceptedRoster().find(micA)->name=="LEAD");
    assert(session.acceptedPhysicalRequest().sources[0].inputL==0);
    invalidSource=route;
    invalidSource.sources[0].stereo=true;
    invalidSource.sources[0].inputR=0;
    deniedSource=session.edit(2,2,structuralAttempt,invalidSource,epoch,epoch,true);
    assert(!deniedSource.ok() &&
           deniedSource.native.graphError.fault==DynamicGraphFault::invalidSource);
    assert(render()&&near(l[63],(.2f+.4f)*center));
    // A physically valid but different pin is NOT an implicit IN request
    // during RENAME/GROUP/OUT. Previously the old SOURCE was overlaid and
    // an unfulfilled new pin was ACKed as successful (GUI/PCM disagreement).
    auto validButUnacceptedSource=route;
    validButUnacceptedSource.sources[0].inputL=1;
    auto deniedValidSource=session.edit(2,2,structuralAttempt,
        validButUnacceptedSource,epoch,epoch,true);
    assert(!deniedValidSource.ok() &&
           deniedValidSource.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(deniedValidSource.native.graphError.fault==
           DynamicGraphFault::invalidSource);
    assert(deniedValidSource.native.graphError.id==micA);
    assert(session.acceptedGraphRevision()==2 &&
           session.acceptedPhysicalRequest().sources[0].inputL==0);
    assert(session.acceptedRoster().find(micA)->name=="LEAD");
    assert(render()&&near(l[63],(.2f+.4f)*center));
    // One accepted ChannelId graph: realtime MUTE/SOLO and PRE/POST follow
    // the same callback, not a recompilation or an extra FX instance.
    assert(session.setLiveMuteSolo(epoch,2,micA,true,false));
    assert(session.acceptedRoster().find(micA)->mute);
    assert(render(4));
    assert(l[3]>.4f*center && l[3]<.6f*center);
    assert(render(16)&&render(32)&&render(12));
    assert(near(l[11],.4f*center));
    assert(near(ml[11],(.4f*.25f)*center));
    assert(session.setLiveMuteSolo(epoch,2,micA,false,true));
    assert(render());
    assert(near(l[63],.2f*center));
    assert(near(ml[63],(.2f*.2f)*center));
    assert(session.setLiveMuteSolo(epoch,2,main,true,false));
    assert(render());
    assert(near(l[63],0.f)&&near(r[63],0.f));
    assert(near(ml[63],(.2f*.2f)*center)); // independent MONITOR
    assert(session.setLiveMuteSolo(epoch,2,main,false,false));
    assert(session.setLiveMuteSolo(epoch,2,micA,false,false));
    assert(render());
    assert(near(l[63],(.2f+.4f)*center));
    assert(near(ml[63],(.2f*.2f+.4f*.25f)*center));
    assert(!session.setLiveMuteSolo(epoch-1,2,micA,true,false));
    assert(!session.setLiveMuteSolo(epoch,1,micA,true,false));
    assert(!session.setLiveMuteSolo(epoch,2,ChannelId{987654},true,false));
    assert(!session.acceptedRoster().find(micA)->mute&&
           !session.acceptedRoster().find(micA)->solo&&
           session.acceptedGraphRevision()==2);
    // Control update is a real RT atomic, but is ALSO preserved by roster so
    // subsequent BUS compilation cannot silently reset fader/send gain.
    assert(session.setLiveMix(epoch,2,micA,.5f,0.f));
    assert(session.setLiveParallelSend(epoch,2,micA,monitor,false,.3f));
    assert(session.acceptedGraphRevision()==2);
    assert(near(session.acceptedRoster().find(micA)->faderLinear,.5f));
    assert(near(session.acceptedRoster().find(micA)->sends[1].gain,.3f));
    assert(render());
    assert(near(l[63],(.1f+.4f)*center));
    assert(near(ml[63],(.1f*.3f+.4f*.25f)*center));
    assert(!session.setLiveParallelSend(epoch,2,micA,main,false,0.f));
    assert(!session.setLiveMix(epoch,1,micA,1.f,0.f));
    assert(!session.setLiveMix(epoch-1,2,micA,1.f,0.f));
    assert(!session.setLiveMix(epoch,2,micA,
                        std::numeric_limits<float>::quiet_NaN(),0.f));
    assert(!session.setLiveParallelSend(epoch,2,micA,monitor,false,-1.f));
    assert(near(session.acceptedRoster().find(micA)->faderLinear,.5f));

    const std::array<ChannelId,2> vocals{micA,micB};
    // Unsafe creation is rejected even if the editor could build a roster.
    auto rejected=session.createBusForSelected(2,2,vocals,"VOCAL BUS",
        ChannelRole::group,route,epoch,epoch,false);
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.native.fault==DynamicNativeSessionPublisher::Fault::outputArmed);
    assert(rejected.edit.createdIds.empty());
    assert(session.acceptedRoster().size()==4 && session.acceptedGraphRevision()==2);
    assert(render()&&near(l[63],(.1f+.4f)*center));
    // In one native ACK: allocate independent ChannelId + replace every
    // selected primary OUT. Never borrow CH3/CH10 or leave double-dry.
    applied=session.createBusForSelected(2,2,vocals,"VOCAL BUS",
        ChannelRole::group,route,epoch,epoch,true);
    assert(applied.ok()&&applied.edit.createdIds.size()==1);
    group=applied.edit.createdIds.front();
    assert(group.value==5 && session.acceptedRoster().size()==5);
    assert(session.acceptedGraphRevision()==3);
    const auto* view=session.acceptedRouting(epoch,3);
    assert(view&&view->find(group)->primarySources.size()==2);
    assert(view->find(group)->sourceCount()==2);
    assert(view->find(micA)->primaryOutput==group);
    assert(view->find(micB)->primaryOutput==group);
    assert(view->find(micA)->parallelSends.size()==1);
    assert(!session.acceptedRouting(epoch,2));
    assert(render());
    assert(near(l[63],(.1f+.4f)*center*2.f));
    assert(near(ml[63],(.1f*.3f+.4f*.25f)*center));
    assert(near(session.acceptedRoster().find(micA)->faderLinear,.5f));

    // FX Return is separate from subgroup; mic primary OUT stays to group.
    const std::array<ChannelId,1> single{micA};
    applied=session.createBusForSelected(3,3,single,"REVERB",
        ChannelRole::fxReturn,route,epoch,epoch,true,.25f);
    assert(applied.ok()&&applied.edit.createdIds.size()==1);
    fx=applied.edit.createdIds.front();
    assert(fx.value==6 && session.acceptedRoster().size()==6);
    assert(session.acceptedRouting(epoch,4)->find(micA)->primaryOutput==group);
    assert(session.acceptedRouting(epoch,4)->find(fx)->parallelSendSources.size()==1);
    assert(render());
    assert(near(l[63],(.1f+.4f)*center*2.f + .1f*center*.25f*.5f));
    // Live group gain retained across further successful FX BUS recompiles.
    assert(session.setLiveMix(epoch,4,group,.8f,0.f));
    assert(render());
    assert(near(l[63],(.1f+.4f)*center*2.f*.8f+.1f*center*.25f*.5f));

    // Invalid edits NEVER publish phantom channels or reset previous audio.
    const auto size=session.acceptedRoster().size();
    const auto revision=session.acceptedRosterRevision();
    rejected=session.createBusForSelected(revision,4,vocals,"DUPLICATE",
        ChannelRole::group,route,epoch-1,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.native.fault==DynamicNativeSessionPublisher::Fault::staleDevice);
    assert(session.acceptedRoster().size()==size);
    rejected=session.createBusForSelected(revision,4,vocals,"DUPLICATE",
        ChannelRole::group,route,epoch,epoch,true);
    assert(rejected.ok()); // separate nested GROUP is valid, not a feedback loop
    const auto newest=rejected.edit.createdIds.front();
    assert(newest.value==7 && session.acceptedGraphRevision()==5);

    ChannelEdit cycle=send(main,micA,1.f);
    const std::array<ChannelEdit,1> invalid{cycle};
    rejected=session.edit(session.acceptedRosterRevision(),5,invalid,
                          route,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.native.graphError.fault==DynamicGraphFault::mainFeedback);
    assert(session.acceptedGraphRevision()==5);
    assert(session.acceptedRoster().find(main)->sends.empty());
    assert(render());
    const float before=l[63];
    assert(before>0.f);
    // A stale session writer cannot delete or reroute accepted PCM.
    ChannelEdit remove;remove.kind=ChannelEdit::Kind::remove;remove.id=micA;
    const std::array<ChannelEdit,1> removeOne{remove};
    rejected=session.edit(session.acceptedRosterRevision()-1,5,removeOne,
                          route,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::staleRoster);
    rejected=session.edit(session.acceptedRosterRevision(),4,removeOne,
                          route,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::staleGraph);
    rejected=session.edit(session.acceptedRosterRevision(),5,removeOne,
                          route,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::graphRejected);
    assert(rejected.native.graphError.fault==DynamicGraphFault::missingSource);
    assert(session.acceptedRoster().size()==size+1);
    assert(render()&&near(l[63],before));

    // Real OUT NONE must keep independent send to monitor/FX available.
    ChannelEdit none=output(micB,ChannelId{});
    const std::array<ChannelEdit,1> onlyNone{none};
    applied=session.edit(session.acceptedRosterRevision(),5,onlyNone,
                         route,epoch,epoch,true);
    assert(applied.ok()&&session.acceptedGraphRevision()==6);
    const auto* updated=session.acceptedRouting(epoch,6);
    assert(updated && !updated->find(micB)->primaryOutput.value);
    assert(updated->find(micB)->parallelSends.size()==1);
    assert(render());
    assert(near(ml[63],(.1f*.3f+.4f*.25f)*center));
    // Multiple RT updates are still safe after structural revision changes.
    assert(!session.setLiveMix(epoch,5,micB,1.f,0.f));
    assert(session.setLiveMix(epoch,6,micB,.25f,0.f));
    assert(render());
    assert(near(ml[63],(.1f*.3f+.1f*.25f)*center));
    const float persisted=ml[63];
    assert(!session.render(epoch,inputs,2,l.data(),r.data(),64,
                           true,processFx,ml.data(),mr.data()));
    assert(l[63]==0.f && ml[63]==0.f);
    assert(render()&&near(ml[63],persisted));
    // Studio Console Add Bus without selection: distinct non-input ID,
    // empty source count, default OUT -> MAIN, no phantom audible signal.
    applied=session.createBus(session.acceptedRosterRevision(),6,
        "EMPTY MUSIC BUS",ChannelRole::group,route,epoch,epoch,true);
    assert(applied.ok()&&applied.edit.createdIds.size()==1);
    const auto empty=applied.edit.createdIds.front();
    assert(empty.value==8 && session.acceptedRoster().size()==8);
    const auto* emptyView=session.acceptedRouting(epoch,7);
    assert(emptyView && emptyView->find(empty)->sourceCount()==0);
    assert(emptyView->find(empty)->primaryOutput==main);
    assert(render() && near(ml[63],persisted));

    // Studio Remove Bus reconnects the original primary source to MAIN but
    // cannot redirect an OUT NONE channel, or destroy its independent sends.
    rejected=session.removeBus(session.acceptedRosterRevision(),7,
        main,route,epoch,epoch,true);
    assert(rejected.fault==DynamicAcceptedSession::Fault::editRejected);
    assert(session.acceptedGraphRevision()==7);
    applied=session.removeBus(session.acceptedRosterRevision(),7,
        newest,route,epoch,epoch,true);
    assert(applied.ok() && !session.acceptedRoster().find(newest));
    const auto* reconnected=session.acceptedRouting(epoch,8);
    assert(reconnected && reconnected->find(micA)->primaryOutput==main);
    assert(!reconnected->find(micB)->primaryOutput.value);
    assert(reconnected->find(micA)->parallelSends.size()==2);
    assert(render() && near(l[63],.1f*center*(1.f+.25f*.5f)));
    assert(near(ml[63],persisted));
    applied=session.removeBus(session.acceptedRosterRevision(),8,
        empty,route,epoch,epoch,true);
    assert(applied.ok() && session.acceptedRoster().size()==6);
    assert(session.acceptedGraphRevision()==9);
    assert(render() && near(ml[63],persisted));
    session.unpublish();
    session.pollRetirement();
    assert(!session.render(epoch,inputs,2,l.data(),r.data(),64,
                           false,processFx,ml.data(),mr.data()));
    assert(l[63]==0.f && ml[63]==0.f);
}
