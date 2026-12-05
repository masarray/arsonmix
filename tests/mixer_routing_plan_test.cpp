// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/MixerRoutingPlan.h"
#include "../engine/core/DynamicChannelRoster.h"
#include "../engine/core/DynamicPreparedMixerBlock.h"
#include "../engine/core/LegacyLiveGraphMigration.h"
#include "../engine/core/DynamicNativeSessionPublisher.h"
#include <array>
#if defined(NDEBUG)
#undef NDEBUG // Never skip P1A assertions in Release native CTest.
#endif
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>
#include <atomic>
#include <chrono>

using namespace armix::mixer;
static bool close(float a,float b,float tol=1.e-5f){return std::abs(a-b)<tol;}




// M3B: ChannelId graph is published through the SAME RT gate used by the
// incumbent native graph. Real PCM is rendered via ONE leased snapshot;
// no second callback, CH10 borrowed bus, or fake browser audio.
static void verifyDynamicNativeSessionPublication() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster roster;
    std::vector<ChannelEdit> create;
    for(int i=0;i<14;++i){
        ChannelEdit row;row.kind=Kind::add;row.position=create.size();
        row.role=i==12?ChannelRole::main:i==13?ChannelRole::monitor:ChannelRole::input;
        row.format=i>=12?ProcessingFormat::stereo:ProcessingFormat::mono;
        row.text=i==12?"MAIN":i==13?"MONITOR":"AUDIO "+std::to_string(i+1);
        create.push_back(row);
    }
    const auto a=roster.edit(0,create);
    assert(a.ok() && a.createdIds.size()==14);
    const auto lead=a.createdIds[0],backing=a.createdIds[1];
    const auto mainId=a.createdIds[12],mon=a.createdIds[13];
    std::array<ChannelEdit,3> edges{};
    for(int i=0;i<2;++i){
        edges[i].kind=Kind::setPrimaryOutput;
        edges[i].id=a.createdIds[i];edges[i].target=mainId;
    }
    edges[2].kind=Kind::addSendReference;
    edges[2].id=backing;edges[2].target=mon;edges[2].value=.2f;
    assert(roster.edit(roster.revision(),edges).ok());
    const std::array<ChannelId,2> vocals{lead,backing};
    const auto vocal=roster.createBusForSelected(
       roster.revision(),vocals,"NEW VOCAL BUS",ChannelRole::group);
    assert(vocal.ok()&&roster.size()==15);
    const auto group=vocal.createdIds.front();
    const std::array<ChannelId,1> fxSource{lead};
    const auto fx=roster.createBusForSelected(
       roster.revision(),fxSource,"NEW REVERB",ChannelRole::fxReturn,.25f);
    assert(fx.ok()&&roster.size()==16);
    DynamicGraphRequest request;request.physicalInputs=2;request.maxFrames=32;
    request.sources={{lead,0,-1,false},{backing,1,-1,false}};
    DynamicNativeSessionPublisher host;
    auto ack=host.commit(roster,request,0,21,21,true);
    assert(ack.ok()&&ack.revision==1&&host.acceptedRevision()==1);
    const auto* projected=host.acceptedRouting(21,1);
    assert(projected && projected->rosterRevision==roster.revision());
    assert(projected->find(group)->primarySources.size()==2);
    assert(projected->find(group)->sourceCount()==2);
    assert(projected->find(fx.createdIds.front())->parallelSendSources.size()==1);
    assert(projected->find(lead)->primaryOutput==group);
    assert(projected->find(lead)->parallelSends.size()==1);
    assert(projected->find(lead)->parallelSends[0].destination==fx.createdIds.front());
    assert(!host.acceptedRouting(22,1) && !host.acceptedRouting(21,0));
    assert(!host.commit(roster,request,1,21,21,false).ok());
    assert(host.acceptedRevision()==1);
    std::array<float,32> micA{},micB{},mainL{},mainR{},monL{},monR{};
    micA.fill(.2f);micB.fill(.4f);
    const float* physical[]={micA.data(),micB.data()};
    constexpr float center=.7071067811865475f;
    const float oldExpected=(2.f*(.2f+.4f)+.25f*.2f)*center;
    int fxCalls=0;
    const auto effect=[&](ChannelId id,float* l,float* r,int count) noexcept {
        ++fxCalls;
        if(id==group)for(int i=0;i<count;++i){l[i]*=2.f;r[i]*=2.f;}
    };
    assert(host.render(21,physical,2,mainL.data(),mainR.data(),32,
                       false,effect,monL.data(),monR.data()));
    assert(close(mainL[0],oldExpected)&&close(mainR[0],oldExpected));
    assert(close(monL[0],.4f*center*.2f)&&close(monR[0],.4f*center*.2f));
    assert(fxCalls==6); // two inputs + Group + FX return + Main + Monitor
    // Independent incoming WIRE sum: neither fader nor individual edge changes.
    assert(!host.setChannelWireSumGain(22,1,group,.5f));
    assert(!host.setChannelWireSumGain(21,0,group,.5f));
    assert(host.setChannelWireSumGain(21,1,group,.5f));
    for(int i=0;i<2;++i)assert(host.render(21,physical,2,mainL.data(),mainR.data(),32,
                       false,effect,monL.data(),monR.data()));
    const float sumExpected=(2.f*(.2f+.4f)*.5f+.25f*.2f)*center;
    assert(close(mainL[31],sumExpected)&&close(mainR[31],sumExpected));
    assert(close(monL[31],.4f*center*.2f));
    assert(host.setChannelWireSumGain(21,1,group,1.f));
    for(int i=0;i<2;++i)assert(host.render(21,physical,2,mainL.data(),mainR.data(),32,
                       false,effect,monL.data(),monR.data()));
    assert(close(mainL[31],oldExpected));
    // Output MUTE is a hard PCM gate: no native DSP callback, no auto-arm.
    const int processed=fxCalls;
    assert(!host.render(21,physical,2,mainL.data(),mainR.data(),32,
                        true,effect,monL.data(),monR.data()));
    assert(mainL[0]==0.f&&monL[0]==0.f&&fxCalls==processed);
    // Wrong epoch/port count are silence, preserving the accepted snapshot.
    assert(!host.render(22,physical,2,mainL.data(),mainR.data(),32,
                        false,effect,monL.data(),monR.data()));
    assert(!host.render(21,physical,1,mainL.data(),mainR.data(),32,
                        false,effect,monL.data(),monR.data()));
    assert(!host.render(21,physical,2,mainL.data(),mainR.data(),32,
                        false,effect)); // MONITOR is a required separate sink
    assert(mainL[0]==0.f&&host.acceptedRevision()==1);
    // Wrong device epoch, stale revision, armed output and BAD CYCLE are
    // rejected WITHOUT removing the old accepted graph.
    assert(host.commit(roster,request,1,20,21,true).fault==
           DynamicNativeSessionPublisher::Fault::staleDevice);
    assert(host.commit(roster,request,0,21,21,true).fault==
           DynamicNativeSessionPublisher::Fault::staleRevision);
    ChannelEdit cycle;cycle.kind=Kind::addSendReference;
    cycle.id=mainId;cycle.target=lead;cycle.value=1.f;
    assert(roster.edit(roster.revision(),std::span<const ChannelEdit>(&cycle,1)).ok());
    const auto failed=host.commit(roster,request,1,21,21,true);
    assert(failed.fault==DynamicNativeSessionPublisher::Fault::invalidGraph);
    assert(failed.graphError.fault==DynamicGraphFault::mainFeedback);
    assert(host.acceptedRevision()==1);
    assert(host.render(21,physical,2,mainL.data(),mainR.data(),32,
                       false,effect,monL.data(),monR.data()));
    assert(close(mainL[0],oldExpected));
    // Recovery from a bad control draft requires rebuilding a safe candidate,
    // not mutating a graph already leased by the real audio callback.
    DynamicChannelRoster clean;
    auto created=clean.edit(0,create);
    assert(created.ok());
    assert(clean.edit(clean.revision(),edges).ok());
    auto groupAgain=clean.createBusForSelected(
        clean.revision(),vocals,"VOCAL BUS",ChannelRole::group);
    assert(groupAgain.ok()&&groupAgain.createdIds.front()==group);
    assert(clean.createBusForSelected(
        clean.revision(),fxSource,"REVERB",ChannelRole::fxReturn,.25f).ok());
    ChannelEdit none;none.kind=Kind::setPrimaryOutput;
    none.id=backing;none.target={}; // monitor SEND remains active
    assert(clean.edit(clean.revision(),std::span<const ChannelEdit>(&none,1)).ok());
    ack=host.commit(clean,request,1,21,21,true);
    assert(ack.ok()&&ack.revision==2);
    assert(!host.acceptedRouting(21,1));
    const auto* revised=host.acceptedRouting(21,2);
    assert(revised && !revised->find(backing)->primaryOutput.value);
    assert(revised->find(backing)->parallelSends.size()==1);
    assert(revised->find(group)->sourceCount()==1);
    assert(host.render(21,physical,2,mainL.data(),mainR.data(),32,
                       false,effect,monL.data(),monR.data()));
    assert(close(mainL[0],(2.f*.2f+.25f*.2f)*center));
    assert(close(monL[0],.4f*center*.2f));
    host.unpublish();host.pollRetirement();
    assert(!host.render(21,physical,2,mainL.data(),mainR.data(),32,
                        false,effect,monL.data(),monR.data()));
    assert(mainL[0]==0.f&&monL[0]==0.f);
}

static void verifyStudioConsoleBusBatchPcm() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster bank;
    std::array<ChannelEdit,3> create{};
    for(int i=0;i<3;++i){
        create[i].kind=Kind::add;create[i].position=static_cast<std::size_t>(i);
        create[i].role=i==2?ChannelRole::main:ChannelRole::input;
        create[i].format=i==2?ProcessingFormat::stereo:ProcessingFormat::mono;
        create[i].text=i==0?"Lead Vocal":i==1?"Backing Vocal":"MAIN";
    }
    auto made=bank.edit(0,create);
    assert(made.ok()&&bank.size()==3);
    const auto a=made.createdIds[0],b=made.createdIds[1];
    const auto mainId=made.createdIds[2];
    std::array<ChannelEdit,2> outs{};
    for(int i=0;i<2;++i){
        outs[i].kind=Kind::setPrimaryOutput;
        outs[i].id=made.createdIds[static_cast<std::size_t>(i)];
        outs[i].target=mainId;
    }
    assert(bank.edit(bank.revision(),outs).ok());
    const std::array<ChannelId,2> vocalIds{a,b};
    auto groupResult=bank.createBusForSelected(bank.revision(),vocalIds,
                                               "VOCAL BUS",ChannelRole::group);
    assert(groupResult.ok()&&groupResult.createdIds.size()==1);
    const auto vocalBus=groupResult.createdIds[0];
    assert(bank.size()==4&&bank.find(vocalBus)->role==ChannelRole::group);
    for(const auto id:vocalIds){
        const auto& sends=bank.find(id)->sends;
        assert(sends.size()==1&&sends.front().primaryOutput);
        assert(sends.front().destination==vocalBus);
    }
    assert(bank.find(vocalBus)->sends.front().destination==mainId);
    // FX return is a NEW logical lane, not a borrowed physical input strip.
    // It adds a parallel send while preserving selected source primary OUT.
    const std::array<ChannelId,1> fxSource{a};
    auto fxResult=bank.createBusForSelected(bank.revision(),fxSource,
                                            "FX REVERB",ChannelRole::fxReturn,.25f);
    assert(fxResult.ok()&&bank.size()==5);
    const auto fxBus=fxResult.createdIds.front();
    assert(bank.find(fxBus)->role==ChannelRole::fxReturn);
    assert(bank.find(a)->sends.size()==2);
    assert(bank.find(a)->sends[0].destination==vocalBus);
    assert(bank.find(a)->sends[0].primaryOutput);
    assert(bank.find(a)->sends[1].destination==fxBus);
    assert(!bank.find(a)->sends[1].primaryOutput);
    // Selecting OUT:NONE removes just the primary destination. SEND
    // remains audible, so CONSOLE should present a SEND ONLY label.
    ChannelEdit output;output.kind=Kind::setPrimaryOutput;
    output.id=a;output.target={};
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&output,1)).ok());
    assert(bank.find(a)->sends.size()==1);
    assert(bank.find(a)->sends[0].destination==fxBus);
    output.target=vocalBus;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&output,1)).ok());
    // One prepared PCM graph, source -> GROUP (2x insert) -> MAIN,
    // plus parallel Lead Vocal -> FX bus (.25) -> MAIN.
    DynamicGraphRequest req;
    req.physicalInputs=2;req.maxFrames=32;
    req.sources={{a,0,-1,false},{b,1,-1,false}};
    DynamicPreparedMixerBlock render;
    DynamicGraphError error;
    assert(DynamicPreparedMixerBlock::compile(bank,req,render,error));
    assert(render.channelCount()==5&&render.activeChannels()==5);
    std::array<float,32> micA{},micB{},l{},r{};
    micA.fill(.2f);micB.fill(.4f);
    const float* inputs[]{micA.data(),micB.data()};
    int fxCalls=0;
    const auto fx=[&](ChannelId id,float* left,float* right,int frames) noexcept {
        ++fxCalls;
        if(id==vocalBus)
            for(int i=0;i<frames;++i){left[i]*=2.f;right[i]*=2.f;}
    };
    assert(render.process(inputs,2,l.data(),r.data(),32,fx));
    constexpr float center=.7071067811865475f;
    const float expected=(2.f*(.2f+.4f)+.25f*.2f)*center;
    assert(close(l[0],expected)&&close(r[0],expected));
    assert(fxCalls==5);
    // Duplicate selected IDs, nonexistent IDs and stale revisions fail
    // with zero alteration to the accepted roster and existing PCM graph.
    const auto revision=bank.revision();
    const std::array<ChannelId,2> duplicate{a,a};
    auto rejected=bank.createBusForSelected(revision,duplicate,
                                            "INVALID",ChannelRole::group);
    assert(rejected.fault==ChannelEditFault::invalidAction);
    rejected=bank.createBusForSelected(revision-1,vocalIds,
                                      "STALE",ChannelRole::group);
    assert(rejected.fault==ChannelEditFault::staleRevision);
    const std::array<ChannelId,1> missing{ChannelId{999999}};
    rejected=bank.createBusForSelected(revision,missing,
                                      "MISSING",ChannelRole::group);
    assert(rejected.fault==ChannelEditFault::missingChannel);
    assert(bank.size()==5&&bank.revision()==revision);
    assert(render.process(inputs,2,l.data(),r.data(),32,fx));
    assert(close(l[0],expected));
    // OUT NONE without any SEND removes source from actual PCM graph.
    ChannelEdit clearOutput;clearOutput.kind=Kind::setPrimaryOutput;
    clearOutput.id=b;clearOutput.target={};
    assert(bank.edit(revision,std::span<const ChannelEdit>(&clearOutput,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,req,render,error));
    assert(render.process(inputs,2,l.data(),r.data(),32,fx));
    assert(close(l[0],(2.f*.2f+.25f*.2f)*center));
}

static void verifyDynamicChannelRoster() {
    DynamicChannelRoster bank;
    std::vector<ChannelEdit> addOps;
    for(std::size_t i=0;i<128;++i){
        ChannelEdit a;a.kind=ChannelEdit::Kind::add;a.position=i;addOps.push_back(a);
    }
    // Add must honor stereo format at creation; invalid formats roll back.
    addOps[3].format=ProcessingFormat::stereo;
    auto result=bank.edit(0,addOps);
    assert(result.ok()&&bank.size()==128&&result.createdIds.size()==128);
    const auto first=result.createdIds.front(),last=result.createdIds.back();
    assert(bank.find(result.createdIds[3])->format==ProcessingFormat::stereo);
    assert(bank.find(result.createdIds[2])->format==ProcessingFormat::mono);
    auto badAdd=ChannelEdit{};badAdd.kind=ChannelEdit::Kind::add;
    badAdd.position=bank.size();badAdd.format=static_cast<ProcessingFormat>(255);
    auto invalidFormat=bank.edit(1,std::span<const ChannelEdit>(&badAdd,1));
    assert(invalidFormat.fault==ChannelEditFault::invalidValue);
    assert(bank.revision()==1&&bank.size()==128);
    auto format=ChannelEdit{};format.kind=ChannelEdit::Kind::setFormat;
    format.id=last;format.format=ProcessingFormat::stereo;
    auto fx=ChannelEdit{};fx.kind=ChannelEdit::Kind::addInsertReference;
    fx.id=last;fx.text="vst3:example";
    const std::vector<ChannelEdit> cfg{format,fx};
    result=bank.edit(1,cfg);
    assert(result.ok()&&bank.find(last)->format==ProcessingFormat::stereo);
    assert(bank.find(last)->insertCatalogIds.size()==1);
    assert(bank.find(first)->insertCatalogIds.empty());
    auto move=ChannelEdit{};move.kind=ChannelEdit::Kind::move;
    move.id=last;move.position=0;
    result=bank.edit(2,std::span<const ChannelEdit>(&move,1));
    assert(result.ok()&&bank.channels().front().id==last);
    auto dup=ChannelEdit{};dup.kind=ChannelEdit::Kind::duplicate;
    dup.id=last;dup.position=1;
    result=bank.edit(3,std::span<const ChannelEdit>(&dup,1));
    assert(result.ok()&&result.createdIds.size()==1);
    const auto copyId=result.createdIds.front();
    assert(copyId!=last&&bank.find(copyId)->insertCatalogIds==bank.find(last)->insertCatalogIds);
    assert(bank.find(copyId)->sends.empty());
    auto send=ChannelEdit{};send.kind=ChannelEdit::Kind::addSendReference;
    send.id=last;send.target=copyId;send.value=.5f;
    result=bank.edit(4,std::span<const ChannelEdit>(&send,1));
    assert(result.ok()&&bank.find(last)->sends[0].destination==copyId);
    auto erase=ChannelEdit{};erase.kind=ChannelEdit::Kind::remove;erase.id=copyId;
    result=bank.edit(5,std::span<const ChannelEdit>(&erase,1));
    assert(result.fault==ChannelEditFault::linkedDestination&&bank.revision()==5);
    auto rename=ChannelEdit{};rename.kind=ChannelEdit::Kind::rename;
    rename.id=last;rename.text="Lead Vocal";
    auto invalid=ChannelEdit{};invalid.kind=ChannelEdit::Kind::setPan;
    invalid.id=first;invalid.value=std::numeric_limits<float>::quiet_NaN();
    const std::vector<ChannelEdit> reject{rename,invalid};
    result=bank.edit(5,reject);
    assert(result.fault==ChannelEditFault::invalidValue&&bank.revision()==5);
    assert(bank.find(last)->name!="Lead Vocal");
    result=bank.edit(4,std::span<const ChannelEdit>(&rename,1));
    assert(result.fault==ChannelEditFault::staleRevision);
    DynamicChannelRoster small({sizeof(ChannelStripDefinition)*2+100,8,32});
    const std::vector<ChannelEdit> over{addOps[0],addOps[1],addOps[2]};
    result=small.edit(0,over);
    assert(result.fault==ChannelEditFault::budgetExceeded&&small.size()==0);
    assert(small.revision()==0);
    result=small.edit(0,std::span<const ChannelEdit>(&addOps[0],1));
    assert(result.ok()&&small.channels().front().id.value==1);
    DynamicChannelRoster large;
    std::vector<ChannelEdit> bulk;bulk.reserve(1024);
    for(std::size_t i=0;i<1024;++i){
        ChannelEdit a;a.kind=ChannelEdit::Kind::add;a.position=i;bulk.push_back(a);
    }
    result=large.edit(0,bulk);
    assert(result.ok()&&large.size()==1024);
    assert(large.channels().back().id.value==1024);
    assert(large.channels().back().insertCatalogIds.empty());
}


static void verifyDynamicPreparedPcm() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster bank;
    std::vector<ChannelEdit> creates;
    for(int i=0;i<128;++i){
        ChannelEdit op;op.kind=Kind::add;op.position=creates.size();
        op.role=i==127?ChannelRole::main:ChannelRole::input;
        op.format=i==127?ProcessingFormat::stereo:ProcessingFormat::mono;
        creates.push_back(op);
    }
    auto result=bank.edit(0,creates);
    assert(result.ok()&&bank.size()==128);
    const auto ids=result.createdIds;
    std::vector<ChannelEdit> sends;
    for(int i=0;i<127;++i){
        ChannelEdit op;op.kind=Kind::addSendReference;op.id=ids[i];
        op.target=ids[127];op.value=1.f;
        if(i==0)op.preFader=true; // PRE source must ignore its own fader
        sends.push_back(op);
    }
    assert(bank.edit(bank.revision(),sends).ok());
    DynamicGraphRequest request;
    request.physicalInputs=2;
    request.maxFrames=32;
    request.sources={{ids[0],0,-1,false},{ids[10],1,-1,false},
                     {ids[31],0,-1,false},{ids[63],1,-1,false},
                     {ids[126],0,-1,false}};
    DynamicPreparedMixerBlock renderer;
    DynamicGraphError error;
    assert(DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(renderer.channelCount()==128);
    assert(renderer.activeChannels()==6); // five patched lanes + MAIN, not 128 silent FX callbacks
    std::array<float,32> a{},b{},l{},r{};
    a.fill(.2f);b.fill(.4f);
    const float* physical[]{a.data(),b.data()};
    int fxCalls=0;
    const auto fx=[&](ChannelId id,float* left,float* right,int frames) noexcept {
        ++fxCalls;
        const float multiplier=id==ids[31]?2.f:1.f;
        for(int i=0;i<frames;++i){left[i]*=multiplier;right[i]*=multiplier;}
    };
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(fxCalls==6); // identical FX seam on all audible CH1/11/32/64/127 + MAIN
    constexpr float center=.7071067811865475f;
    // Mono INPUT -> mono fader (-3dB); ST master -> all contributions sum.
    assert(close(l[0],(.2f+.4f+.2f*2.f+.4f+.2f)*center));
    assert(close(r[0],l[0]));
    // Duplicate IDs remain independent; moving a channel changes UI order
    // only, the send destination is the stable MAIN id.
    ChannelEdit move;move.kind=Kind::move;move.id=ids[63];move.position=0;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&move,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(close(l[0],(.2f+.4f+.2f*2.f+.4f+.2f)*center));
    // Muting CH32 does not affect CH1, CH11, CH64 or CH127.
    ChannelEdit muted;muted.kind=Kind::setFader;muted.id=ids[31];muted.value=0.f;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&muted,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(close(l[0],(.2f+.4f+.4f+.2f)*center));
    // CH1 uses PRE-send: its fader zero must NOT silence MAIN.
    ChannelEdit zeroFader;zeroFader.kind=Kind::setFader;
    zeroFader.id=ids[0];zeroFader.value=0.f;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&zeroFader,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(close(l[0],(.2f+.4f+.4f+.2f)*center));
    // MUTE does suppress PRE; unchanged independent send destinations.
    ChannelEdit mute;mute.kind=Kind::setMute;mute.id=ids[0];mute.enabled=true;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&mute,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(close(l[0],(.4f+.4f+.2f)*center));
    mute.enabled=false;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&mute,1)).ok());
    ChannelEdit solo;solo.kind=Kind::setSolo;solo.id=ids[10];solo.enabled=true;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&solo,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(renderer.activeChannels()==6); // 5 sources retain VST tails; SOLO gates PCM
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(close(l[0],.4f*center));
    solo.enabled=false;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&solo,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(close(l[0],(.2f+.4f+.4f+.2f)*center));
    // All 128 have the exact same audio FX/route API, but nonpatched
    // descriptors must not allocate a plugin or provide fake input.
    auto wrong=request;
    wrong.sources.push_back({ids[10],0,-1,false});
    const auto previous=renderer.channelCount();
    assert(!DynamicPreparedMixerBlock::compile(bank,wrong,renderer,error));
    assert(error.fault==DynamicGraphFault::invalidSource);
    assert(renderer.channelCount()==previous);
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    assert(close(l[0],(.2f+.4f+.4f+.2f)*center));
    // Cycle must be caught by the compiler, previous audio remains valid.
    auto cycle=ChannelEdit{};cycle.kind=Kind::addSendReference;
    cycle.id=ids[127];cycle.target=ids[10];cycle.value=1.f;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&cycle,1)).ok());
    assert(!DynamicPreparedMixerBlock::compile(bank,request,renderer,error));
    assert(error.fault==DynamicGraphFault::mainFeedback);
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    // Duplicate (same source, destination, tap) must reject atomically:
    // previous active render block must remain safe and unchanged.
    DynamicChannelRoster two;
    ChannelEdit aIn;aIn.kind=Kind::add;aIn.position=0;
    ChannelEdit aMaster;aMaster.kind=Kind::add;aMaster.position=1;
    aMaster.role=ChannelRole::main;aMaster.format=ProcessingFormat::stereo;
    std::vector<ChannelEdit> twinCreates{aIn,aMaster};
    auto twinIds=two.edit(0,twinCreates);
    assert(twinIds.ok()&&twinIds.createdIds.size()==2);
    ChannelEdit link;link.kind=Kind::addSendReference;
    link.id=twinIds.createdIds[0];link.target=twinIds.createdIds[1];
    link.value=1.f;
    std::array<ChannelEdit,2> twinLinks{link,link};
    assert(two.edit(1,twinLinks).ok());
    DynamicGraphRequest twinReq;
    twinReq.maxFrames=32;twinReq.physicalInputs=1;
    twinReq.sources={{twinIds.createdIds[0],0,-1,false}};
    assert(!DynamicPreparedMixerBlock::compile(two,twinReq,renderer,error));
    assert(error.fault==DynamicGraphFault::duplicateSend);
    assert(renderer.channelCount()==128);
    assert(renderer.process(physical,2,l.data(),r.data(),32,fx));
    // 1024 disconnected channels cost only MAIN scratch, NOT 1024 FX
    // allocations. No fixed ten/twelve-channel implementation limit.
    DynamicChannelRoster big;
    std::vector<ChannelEdit> large;
    for(int i=0;i<1024;++i){
        ChannelEdit op;op.kind=Kind::add;op.position=large.size();
        op.role=i==1023?ChannelRole::main:ChannelRole::input;
        op.format=ProcessingFormat::stereo;
        large.push_back(op);
    }
    assert(big.edit(0,large).ok());
    DynamicGraphRequest zero;
    zero.maxFrames=256;zero.maxScratchBytes=4096;
    assert(DynamicPreparedMixerBlock::compile(big,zero,renderer,error));
    assert(renderer.channelCount()==1024 && renderer.activeChannels()==1);
    assert(renderer.scratchBytes()==2048);
    assert(renderer.process(nullptr,0,l.data(),r.data(),32,fx));
    assert(l[0]==0.f&&r[0]==0.f);
    // Full active graph cannot ignore operator memory admission limit.
    zero.maxScratchBytes=32;
    assert(!DynamicPreparedMixerBlock::compile(big,zero,renderer,error));
    assert(error.fault==DynamicGraphFault::scratchBudget);
    assert(renderer.channelCount()==1024&&renderer.scratchBytes()==2048);
}


static void verifyDynamicDualBusPcm() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster bank;
    // 64 input channels, one MAIN and one independent MONITOR sink.
    // Each ordinary channel uses the SAME stable ChannelId + FX seam.
    std::vector<ChannelEdit> creates;
    for(int i=0;i<66;++i) {
        ChannelEdit e;e.kind=Kind::add;e.position=creates.size();
        e.role=i==64?ChannelRole::main:i==65?ChannelRole::monitor:ChannelRole::input;
        e.format=i>=64?ProcessingFormat::stereo:ProcessingFormat::mono;
        creates.push_back(e);
    }
    const auto added=bank.edit(0,creates);
    assert(added.ok()&&bank.size()==66);
    const auto ids=added.createdIds;
    const auto link=[&](int from,int to,float gain,bool pre=false){
        ChannelEdit e;e.kind=Kind::addSendReference;e.id=ids[from];e.target=ids[to];
        e.value=gain;e.preFader=pre;return e;
    };
    const std::vector<ChannelEdit> connections {
        link(0,64,1.f),link(0,65,.5f),
        link(31,65,1.f), // CH32 is MONITOR-only; do not leak into MAIN.
        link(63,64,1.f)  // CH64 is MAIN-only.
    };
    assert(bank.edit(bank.revision(),connections).ok());
    DynamicGraphRequest req;
    req.physicalInputs=3;req.maxFrames=64;
    req.sources={{ids[0],0,-1,false},{ids[31],1,-1,false},{ids[63],2,-1,false}};
    DynamicPreparedMixerBlock live;
    DynamicGraphError error;
    assert(DynamicPreparedMixerBlock::compile(bank,req,live,error));
    assert(live.channelCount()==66 && live.activeChannels()==5);
    std::array<float,64> a{},b{},d{},mainL{},mainR{},monL{},monR{};
    a.fill(.2f);b.fill(.4f);d.fill(.6f);
    const float* inputs[]{a.data(),b.data(),d.data()};
    int fxCalls=0;
    const auto fx=[&](ChannelId,float*,float*,int) noexcept {++fxCalls;};
    assert(live.process(inputs,3,mainL.data(),mainR.data(),64,fx,
                        monL.data(),monR.data()));
    constexpr float center=.7071067811865475f;
    assert(fxCalls==5); // exactly three channels + two sinks, NO duplicate FX.
    assert(close(mainL[0],(.2f+.6f)*center));
    assert(close(mainR[0],mainL[0]));
    assert(close(monL[0],(.2f*.5f+.4f)*center));
    assert(close(monR[0],monL[0]));
    // Monitor-only session is independent of MAIN mute, including PRE send.
    ChannelEdit muteMain;muteMain.kind=Kind::setMute;muteMain.id=ids[64];
    muteMain.enabled=true;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&muteMain,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,req,live,error));
    assert(live.activeChannels()==5); // MAIN mute retains tails; MONITOR stays independent
    assert(live.process(inputs,3,mainL.data(),mainR.data(),64,fx,
                        monL.data(),monR.data()));
    assert(mainL[0]==0.f && mainR[0]==0.f);
    assert(close(monL[0],(.2f*.5f+.4f)*center));
    // Reordering CH32 must never change the output bus/channel references.
    ChannelEdit move;move.kind=Kind::move;move.id=ids[31];move.position=0;
    assert(bank.edit(bank.revision(),std::span<const ChannelEdit>(&move,1)).ok());
    assert(DynamicPreparedMixerBlock::compile(bank,req,live,error));
    assert(live.process(inputs,3,mainL.data(),mainR.data(),64,fx,
                        monL.data(),monR.data()));
    assert(close(monL[0],(.2f*.5f+.4f)*center));
    // Bounded stereo output aliases must fail CLOSED before writing PCM.
    assert(!live.process(inputs,3,mainL.data(),mainR.data(),64,fx,
                         monL.data(),monL.data()));
    assert(!live.process(inputs,3,mainL.data(),mainR.data(),64,fx));
    // A second MONITOR must reject transactionally: previous live block remains.
    ChannelEdit dupMonitor;dupMonitor.kind=Kind::add;
    dupMonitor.position=bank.size();dupMonitor.role=ChannelRole::monitor;
    const auto newMon=bank.edit(bank.revision(),std::span<const ChannelEdit>(&dupMonitor,1));
    assert(newMon.ok());
    assert(!DynamicPreparedMixerBlock::compile(bank,req,live,error));
    assert(error.fault==DynamicGraphFault::multipleMonitors);
    assert(live.channelCount()==66);
    assert(live.process(inputs,3,mainL.data(),mainR.data(),64,fx,
                        monL.data(),monR.data()));
    assert(close(monL[0],(.2f*.5f+.4f)*center));
    // The MONITOR sink cannot create a feedback path into any ordinary bus.
    DynamicChannelRoster feedback;
    std::vector<ChannelEdit> fCreate(3);
    for(int i=0;i<3;++i) {
        fCreate[i].kind=Kind::add;fCreate[i].position=i;
        fCreate[i].role=i==0?ChannelRole::input:i==1?ChannelRole::main:ChannelRole::monitor;
        fCreate[i].format=i==0?ProcessingFormat::mono:ProcessingFormat::stereo;
    }
    const auto fIds=feedback.edit(0,fCreate);
    assert(fIds.ok());
    ChannelEdit bad;bad.kind=Kind::addSendReference;bad.id=fIds.createdIds[2];
    bad.target=fIds.createdIds[0];bad.value=1.f;
    assert(feedback.edit(1,std::span<const ChannelEdit>(&bad,1)).ok());
    DynamicGraphRequest fReq;fReq.physicalInputs=1;fReq.maxFrames=64;
    fReq.sources={{fIds.createdIds[0],0,-1,false}};
    assert(!DynamicPreparedMixerBlock::compile(feedback,fReq,live,error));
    assert(error.fault==DynamicGraphFault::monitorFeedback);
    assert(live.channelCount()==66);
}


static void verifyLegacyToDynamicProductionPcmParity() {
    // This is a real legacy PreparedMixerBlock vs new ChannelId kernel A/B.
    // Sparse device ports, CH->BUS, channel AUX POST send, independent
    // physical MONITOR mix, master pan+post-FX mono and FX slot identity.
    constexpr std::array<int,4> ports{3,0,4,7};
    ChannelRoutingConfig channels;
    channels.stripsAndMaster.strips[0]={
        SourceMode::mono,3,-1,.5f,-.3f,false,false};
    channels.stripsAndMaster.strips[1]={
        SourceMode::stereo,4,7,.75f,.2f,false,false};
    channels.formats[2]=ChannelFormat::stereo; // internal BUS receiver
    channels.stripsAndMaster.master={1.1f,.1f,false,true};
    SendRequest sends;
    sends.toMaster[0]=false;
    sends.count=1;
    sends.sends[0]={0,2,SendTap::postFader,.3f,-.3f,true};
    AuxBusRequest aux;
    aux.buses[0]={true,true,false,.8f};
    aux.count=1;
    aux.sends[0]={1,0,SendTap::postFader,.25f,.1f,true};
    std::array<float,stripCount+auxBusCount> monitorGains{};
    monitorGains[0]=.25f;
    monitorGains[stripCount]=.3f;
    LegacyMigratedGraph migrated;
    LegacyMigrationError migrationError;
    assert(LegacyGraphMigration::compile(
        channels,ports,sends,aux,true,monitorGains,64,
        2u*1024u*1024u,migrated,migrationError));
    assert(migrated.roster.size()==stripCount+auxBusCount+2);
    assert(migrated.ids.legacyFxIndex(migrated.ids.inputs[0])==0);
    assert(migrated.ids.legacyFxIndex(migrated.ids.aux[0])==stripCount);
    assert(migrated.ids.legacyFxIndex(migrated.ids.main)==-1);
    assert(migrated.ids.legacyFxIndex(migrated.ids.monitor)==-2);
    // M3: legacy implicit MAIN paths are now marked PRIMARY, not ordinary
    // parallel SENDs. Otherwise a migrated Studio subgroup would double
    // its dry output (old direct MAIN plus new BUS -> MAIN).
    const auto& direct=migrated.roster.find(migrated.ids.inputs[1])->sends;
    assert(std::any_of(direct.begin(),direct.end(),[&](const auto& edge){
        return edge.destination==migrated.ids.main && edge.primaryOutput;
    }));
    const auto& auxDirect=migrated.roster.find(migrated.ids.aux[0])->sends;
    assert(std::any_of(auxDirect.begin(),auxDirect.end(),[&](const auto& edge){
        return edge.destination==migrated.ids.main && edge.primaryOutput;
    }));
    DynamicChannelRoster audition=migrated.roster; // only control-side clone
    const std::array<ChannelId,1> toBus{migrated.ids.inputs[1]};
    const auto newBus=audition.createBusForSelected(
        audition.revision(),toBus,"MIGRATED VOCAL BUS",ChannelRole::group);
    assert(newBus.ok() && audition.size()==migrated.roster.size()+1);
    const auto& redirected=audition.find(migrated.ids.inputs[1])->sends;
    assert(std::none_of(redirected.begin(),redirected.end(),[&](const auto& edge){
        return edge.primaryOutput && edge.destination==migrated.ids.main;
    }));
    assert(std::any_of(redirected.begin(),redirected.end(),[&](const auto& edge){
        return edge.primaryOutput && edge.destination==newBus.createdIds.front();
    }));
    PreparedRenderGraph oldGraph;
    RenderError error;
    assert(PreparedRenderGraph::compile(channels,ports,sends,oldGraph,error,aux));
    PreparedMixerBlock oldBlock(oldGraph,64);
    std::array<float,64> mono{},unrelated{},stereoL{},stereoR{};
    for(int i=0;i<64;++i){
        mono[i]=.2f+.001f*i;
        unrelated[i]=.8f;
        stereoL[i]=.15f+.002f*i;stereoR[i]=.35f-.001f*i;
    }
    const float* device[]{mono.data(),unrelated.data(),stereoL.data(),stereoR.data()};
    std::array<float,64> oldL{},oldR{},oldML{},oldMR{},nowL{},nowR{},nowML{},nowMR{};
    int oldFxCount=0,newFxCount=0;
    const auto effect=[&](int slot,float* l,float* r,int frames) noexcept {
        if(slot==0)for(int i=0;i<frames;++i){l[i]*=1.2f;r[i]*=1.2f;}
        if(slot==stripCount)for(int i=0;i<frames;++i){l[i]*=.9f;r[i]*=.9f;}
        if(slot==-1)for(int i=0;i<frames;++i){l[i]*=.8f;r[i]*=.8f;}
    };
    auto oldFx=[&](int slot,float* l,float* r,int frames) noexcept {
        ++oldFxCount;effect(slot,l,r,frames);
    };
    auto newFx=[&](ChannelId id,float* l,float* r,int frames) noexcept {
        ++newFxCount;
        effect(migrated.ids.legacyFxIndex(id),l,r,frames);
    };
    assert(oldBlock.process(device,4,oldL.data(),oldR.data(),64,oldFx,
                            nullptr,nullptr,&monitorGains,oldML.data(),oldMR.data()));
    assert(migrated.pcm.process(device,4,nowL.data(),nowR.data(),64,newFx,
                                nowML.data(),nowMR.data()));
    assert(oldFxCount>0&&newFxCount>0);
    for(int i=0;i<64;++i){
        assert(close(oldL[i],nowL[i],3.e-5f));
        assert(close(oldR[i],nowR[i],3.e-5f));
        assert(close(oldML[i],nowML[i],3.e-5f));
        assert(close(oldMR[i],nowMR[i],3.e-5f));
    }
    // The PCM renderer remains VALID when control-plane rejects a bad
    // physical patch; no implicit device port or accepted graph mutation.
    const auto before=migrated.pcm.scratchBytes();
    channels.stripsAndMaster.strips[1].inputB=123;
    assert(!LegacyGraphMigration::compile(
        channels,ports,sends,aux,true,monitorGains,64,
        2u*1024u*1024u,migrated,migrationError));
    assert(migrationError.fault==LegacyMigrationFault::invalidLegacyPlan);
    assert(before==migrated.pcm.scratchBytes());
    assert(migrated.pcm.process(device,4,nowL.data(),nowR.data(),64,newFx,
                                nowML.data(),nowMR.data()));
    for(int i=0;i<64;++i)assert(close(oldL[i],nowL[i],3.e-5f));
    channels.stripsAndMaster.strips[1].inputB=7;
    assert(!LegacyGraphMigration::compile(
        channels,ports,sends,aux,true,monitorGains,64,16,
        migrated,migrationError));
    assert(migrationError.fault==LegacyMigrationFault::invalidDynamicGraph);
    assert(migrationError.dynamic.fault==DynamicGraphFault::scratchBudget);
    // Negative acceptance: malformed MON send is rejected before any PCM.
    monitorGains[0]=std::numeric_limits<float>::quiet_NaN();
    assert(!LegacyGraphMigration::compile(
        channels,ports,sends,aux,true,monitorGains,64,
        2u*1024u*1024u,migrated,migrationError));
    assert(migrationError.fault==LegacyMigrationFault::invalidMonitorGains);
    assert(migrated.pcm.channelCount()==stripCount+auxBusCount+2);
}



static void verifyRealtimeFaderRampAcrossShortCallbacks() {
    using namespace armix::mixer;
    const std::array<int,2> pins{0,1};
    ChannelRoutingConfig routing;
    routing.stripsAndMaster.strips[0]=
        {SourceMode::mono,0,-1,1.f,0.f,false,false};
    SendRequest sends;
    sends.toMaster[0]=true;
    PreparedRenderGraph graph;
    RenderError error;
    assert(PreparedRenderGraph::compile(routing,pins,sends,graph,error));
    PreparedMixerBlock block(graph,64);
    RealtimeStripControls controls;
    assert(controls.set(0,1.f,0.f,true,false,false));
    std::array<float,64> mic{},unused{},left{},right{};
    mic.fill(.8f);
    const float* sources[]={mic.data(),unused.data()};
    const auto noFx=[](int,float*,float*,int) noexcept {};
    const auto render=[&](int frames) {
        left.fill(0.f);right.fill(0.f);
        return block.process(sources,2,left.data(),right.data(),frames,
                             noFx,nullptr,&controls);
    };
    assert(render(4));
    const float baseline=left[0];
    assert(baseline>.01f && close(right[3],baseline));
    assert(controls.set(0,0.f,0.f,true,false,false));
    assert(render(4));
    assert(close(left[3],baseline*60.f/64.f,3.e-5f));
    assert(render(16));
    assert(close(left[15],baseline*44.f/64.f,3.e-5f));
    assert(render(32));
    assert(close(left[31],baseline*12.f/64.f,3.e-5f));
    assert(render(12));
    assert(close(left[11],0.f,3.e-5f));
    // Mid-show fader reversal must not jump to the last requested target.
    assert(controls.set(0,1.f,0.f,true,false,false));
    assert(render(4));
    assert(close(left[3],baseline*4.f/64.f,3.e-5f));
    assert(render(60));
    assert(close(left[59],baseline,3.e-5f));
}

static void verifyRealtimeAuxPostGainWithoutGraphRebuild() {
    using namespace armix::mixer;
    const std::array<int,2> pins{0,1};
    ChannelRoutingConfig routing;
    routing.stripsAndMaster.strips[0]=
        {SourceMode::mono,0,-1,1.f,0.f,false,false};
    SendRequest sends;
    sends.toMaster[0]=false; // isolated AUX-only channel.
    AuxBusRequest aux;
    aux.buses[0]={true,true,false,1.f};
    aux.count=1;
    aux.sends[0]={0,0,SendTap::postFader,.25f,0.f,true};
    PreparedRenderGraph graph;
    RenderError error;
    assert(PreparedRenderGraph::compile(routing,pins,sends,graph,error,aux));
    PreparedMixerBlock block(graph,64);
    RealtimeStripControls controls;
    assert(controls.set(0,1.f,0.f,true,false,false));
    std::array<float,64> input{},spare{},l{},r{};
    input.fill(.8f);spare.fill(0.f);
    const float* sources[]={input.data(),spare.data()};
    const auto noFx=[](int,float*,float*,int) noexcept {};
    assert(block.process(sources,2,l.data(),r.data(),64,noFx,nullptr,&controls));
    constexpr float center=.7071067811865475f;
    const float expected=.8f*center*.25f;
    assert(close(l[0],expected)&&close(r[63],expected));
    assert(close(block.auxSendGain(0,0,SendTap::postFader),.25f));
    const auto originalPlan=block.plan().aux.edges[0].initialGain;
    assert(block.setAuxSendGain(0,0,SendTap::postFader,.5f));
    assert(block.process(sources,2,l.data(),r.data(),64,noFx,nullptr,&controls));
    assert(l[0]>expected && l[0]<expected*2.f);
    assert(close(l[63],expected*2.f));
    assert(block.process(sources,2,l.data(),r.data(),64,noFx,nullptr,&controls));
    assert(close(l[0],expected*2.f) && close(r[63],expected*2.f));
    assert(block.setAuxSendGain(0,0,SendTap::postFader,0.f));
    assert(block.process(sources,2,l.data(),r.data(),64,noFx,nullptr,&controls));
    assert(l[0]>0.f && close(l[63],0.f));
    assert(block.process(sources,2,l.data(),r.data(),64,noFx,nullptr,&controls));
    assert(close(l[0],0.f)&&close(r[63],0.f));
    // Parameter edits cannot invent PRE edges, AUX2 or foreign channels.
    assert(!block.setAuxSendGain(0,0,SendTap::preFader,1.f));
    assert(!block.setAuxSendGain(0,1,SendTap::postFader,1.f));
    assert(!block.setAuxSendGain(1,0,SendTap::postFader,1.f));
    assert(!block.setAuxSendGain(0,0,SendTap::postFader,2.f));
    assert(!block.setAuxSendGain(0,0,SendTap::postFader,
                                std::numeric_limits<float>::quiet_NaN()));
    assert(close(block.plan().aux.edges[0].initialGain,originalPlan));
    // Muted source remains silent even when send target is nonzero.
    assert(block.setAuxSendGain(0,0,SendTap::postFader,1.f));
    assert(controls.set(0,1.f,0.f,true,true,false));
    assert(block.process(sources,2,l.data(),r.data(),64,noFx,nullptr,&controls));
    assert(close(l[63],0.f));
}


static void verifyRealtimeAuxMasterPcmBothOutputs() {
    using namespace armix::mixer;
    constexpr std::array<int,2> pins{0,1};
    ChannelRoutingConfig routing;
    routing.stripsAndMaster.strips[0]=
        {SourceMode::mono,0,-1,1.f,0.f,false,false};
    SendRequest sends;
    sends.toMaster[0]=false;
    AuxBusRequest aux;
    aux.buses[0]={true,true,false,1.f};
    aux.count=1;
    aux.sends[0]={0,0,SendTap::postFader,.25f,0.f,true};
    PreparedRenderGraph graph;
    RenderError error;
    assert(PreparedRenderGraph::compile(routing,pins,sends,graph,error,aux));
    PreparedMixerBlock block(graph,64);
    RealtimeStripControls controls;
    assert(controls.set(0,1.f,0.f,true,false,false));
    std::array<float,64> mic{},silence{},left{},right{},monitorL{},monitorR{};
    mic.fill(.8f);
    const float* inputs[]={mic.data(),silence.data()};
    std::array<float,stripCount+auxBusCount> monitor{};
    monitor[stripCount]=.5f;
    const auto noFx=[](int,float*,float*,int) noexcept {};
    const auto render=[&]{
        return block.process(inputs,2,left.data(),right.data(),64,noFx,
                             nullptr,&controls,&monitor,monitorL.data(),monitorR.data());
    };
    const float initial=.8f*.7071067811865475f*.25f;
    assert(render());
    assert(close(left[0],initial) && close(right[63],initial));
    assert(close(monitorL[63],initial*.5f));
    assert(close(block.auxBusGain(0),1.f));
    assert(block.setAuxBusGain(0,2.f));
    assert(render());
    assert(left[0]>initial && left[0]<initial*2.f);
    assert(close(left[63],initial*2.f) &&
           close(monitorR[63],initial));
    assert(render());
    assert(close(left[0],initial*2.f));
    assert(block.setAuxBusGain(0,0.f));
    assert(render());
    assert(left[0]>0.f && close(left[63],0.f));
    assert(close(monitorR[63],0.f));
    assert(render());
    assert(close(left[0],0.f));
    assert(!block.setAuxBusGain(-1,1.f));
    assert(!block.setAuxBusGain(1,1.f)); // nonexistent AUX2
    assert(!block.setAuxBusGain(0,-.01f));
    assert(!block.setAuxBusGain(0,4.1f));
    assert(!block.setAuxBusGain(0,std::numeric_limits<float>::quiet_NaN()));
    assert(close(block.auxBusGain(0),0.f));
    assert(close(block.plan().aux.buses[0].gain,1.f)); // topology immutable
    // Explicit AUX automation remains live even without a separate strip
    // controls object. It MUST NOT silently fall back to stale compiled gain
    // because older physical/native paths do not always pass that object.
    assert(block.process(inputs,2,left.data(),right.data(),64,noFx));
    assert(close(left[0],0.f));
    // A newly prepared graph starts at its own immutable initial gain:
    // structural transaction/Show recall does not leak old AUX state.
    PreparedMixerBlock freshlyPrepared(graph,64);
    assert(freshlyPrepared.process(inputs,2,left.data(),right.data(),64,noFx));
    assert(close(left[0],initial));
}

// M3C: actual dynamic PCM through GROUP and parallel FX, but continuous
// ChannelId fader/pan/send do not rebuild the graph or mute the device.
static void verifyDynamicChannelIdLiveControls() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,4> create{};
    for(int i=0;i<4;++i){
        create[i].kind=Kind::add;create[i].position=static_cast<std::size_t>(i);
        create[i].role=i==0?ChannelRole::input:i==1?ChannelRole::group:
                       i==2?ChannelRole::fxReturn:ChannelRole::main;
        create[i].format=i==0?ProcessingFormat::mono:ProcessingFormat::stereo;
        create[i].text=std::to_string(i);
    }
    const auto rows=roster.edit(0,create);assert(rows.ok());
    const auto mic=rows.createdIds[0],group=rows.createdIds[1];
    const auto fx=rows.createdIds[2],main=rows.createdIds[3];
    std::array<ChannelEdit,4> links{};
    links[0].kind=Kind::setPrimaryOutput;links[0].id=mic;links[0].target=group;
    links[1].kind=Kind::setPrimaryOutput;links[1].id=group;links[1].target=main;
    links[2].kind=Kind::setPrimaryOutput;links[2].id=fx;links[2].target=main;
    links[3].kind=Kind::addSendReference;links[3].id=mic;
    links[3].target=fx;links[3].value=.25f;links[3].preFader=false;
    assert(roster.edit(roster.revision(),links).ok());
    DynamicGraphRequest req;req.physicalInputs=1;req.maxFrames=64;
    req.sources={{mic,0,-1,false}};
    DynamicNativeSessionPublisher host;
    auto ack=host.commit(roster,req,0,123,123,true);
    assert(ack.ok()&&ack.revision==1);
    std::array<float,64> input{},left{},right{};
    input.fill(.8f);
    const float* physical[]={input.data()};
    const auto fxNone=[](ChannelId,float*,float*,int) noexcept {};
    auto render=[&](){
        return host.render(123,physical,1,left.data(),right.data(),64,
                           false,fxNone);
    };
    constexpr float center=.7071067811865475f;
    assert(render()&&close(left[0],.8f*center*1.25f));
    assert(host.setChannelMix(123,1,mic,.5f,0.f));
    assert(host.acceptedRevision()==1); // no structural graph swap
    assert(render());
    assert(left[0]>.8f*center*.5f*1.25f);
    assert(close(left[63],.8f*center*.5f*1.25f));
    assert(host.setParallelSendGain(123,1,mic,fx,false,.5f));
    assert(render()&&close(left[63],.8f*center*.5f*1.5f));
    assert(host.setChannelMix(123,1,group,.5f,0.f));
    assert(render()&&close(left[63],.8f*center*.5f*(.5f+.5f)));
    // Exclusive output can NEVER be mistaken for a parallel SEND.
    assert(!host.setParallelSendGain(123,1,group,main,false,0.f));
    assert(!host.setParallelSendGain(123,1,mic,main,false,1.f));
    assert(!host.setParallelSendGain(123,1,mic,fx,true,1.f));
    assert(!host.setParallelSendGain(122,1,mic,fx,false,1.f));
    assert(!host.setChannelMix(123,0,mic,1.f,0.f));
    assert(!host.setChannelMix(122,1,mic,1.f,0.f));
    assert(!host.setChannelMix(123,1,ChannelId{999},1.f,0.f));
    assert(!host.setChannelMix(123,1,mic,
           std::numeric_limits<float>::quiet_NaN(),0.f));
    assert(!host.setParallelSendGain(123,1,mic,fx,false,-1.f));
    assert(render()&&close(right[63],.8f*center*.5f));
    assert(host.setParallelSendGain(123,1,mic,fx,false,0.f));
    assert(render()&&close(left[63],.8f*center*.25f));
    // Full suppression of primary output still leaves independent FX send.
    assert(host.setChannelMix(123,1,group,0.f,0.f));
    assert(host.setParallelSendGain(123,1,mic,fx,false,.5f));
    assert(render()&&close(left[63],.8f*center*.5f*.5f));
    // M3E: a stereo fader/PAN update is one coherent atomic coefficient pair,
    // not independent L/R stores that the callback can observe half-applied.
    // With exclusive GROUP muted, the MIC FX send alone provides both paths.
    assert(host.setParallelSendGain(123,1,mic,fx,false,1.f));
    assert(host.setChannelMix(123,1,mic,.8f,-1.f));
    assert(render());
    assert(close(left[63],.8f*.8f));  // hard left, all FX return
    assert(close(right[63],0.f));
    assert(host.setChannelMix(123,1,mic,.8f,1.f));
    assert(render());
    assert(close(left[63],0.f));
    assert(close(right[63],.8f*.8f)); // hard right, same graph
    assert(host.setChannelMix(123,1,mic,.8f,0.f));
    assert(render());
    assert(close(left[63],.8f*.8f*center));
    assert(close(right[63],.8f*.8f*center));
    const auto retained=host.acceptedRevision();
    assert(retained==1);
    // The native physical MUTE gate applies even if a live target is nonzero.
    assert(!host.render(123,physical,1,left.data(),right.data(),64,
                        true,fxNone));
    assert(left[63]==0.f&&right[63]==0.f);
}

// M3D / hardware buffer contract: the source callback pointers are allowed
// to alias physical MAIN and MONITOR output storage. The renderer must read
// every physical input before clearing/writing any output, and must keep
// one native render pass with the original accepted route + VST adapter.
static void verifyDynamicInPlacePhysicalIOBuffers() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,4> create{};
    for(int i=0;i<4;++i) {
        auto& e=create[i];
        e.kind=Kind::add;e.position=static_cast<std::size_t>(i);
        e.role=i<2?ChannelRole::input:
               i==2?ChannelRole::main:ChannelRole::monitor;
        e.format=i<2?ProcessingFormat::mono:ProcessingFormat::stereo;
        e.text=i==0?"MIC A":i==1?"MIC B":
               i==2?"MAIN":"MONITOR";
    }
    const auto added=roster.edit(0,create);
    assert(added.ok()&&added.createdIds.size()==4);
    const auto micA=added.createdIds[0],micB=added.createdIds[1];
    const auto mainId=added.createdIds[2],monId=added.createdIds[3];
    std::array<ChannelEdit,3> edges{};
    edges[0].kind=Kind::setPrimaryOutput;
    edges[0].id=micA;edges[0].target=mainId;
    edges[1].kind=Kind::setPrimaryOutput;
    edges[1].id=micB;edges[1].target=mainId;
    edges[2].kind=Kind::addSendReference;
    edges[2].id=micB;edges[2].target=monId;
    edges[2].value=.35f;
    assert(roster.edit(roster.revision(),edges).ok());
    DynamicGraphRequest request;
    request.physicalInputs=4;
    request.maxFrames=32;
    request.sources={{micA,0,-1,false},{micB,1,-1,false}};
    DynamicNativeSessionPublisher host;
    assert(host.commit(roster,request,0,91,91,true).ok());
    const auto noFx=[](ChannelId,float*,float*,int) noexcept {};
    std::array<float,32> a{},b{},unusedL{},unusedR{};
    for(int i=0;i<32;++i) {
        a[i]=.13f+static_cast<float>(i)*.002f;
        b[i]=.31f-static_cast<float>(i)*.003f;
        unusedL[i]=.8f;unusedR[i]=-.3f;
    }
    std::array<float,32> expectedL{},expectedR{},expectedMonL{},expectedMonR{};
    const float* normalInputs[]={a.data(),b.data(),unusedL.data(),unusedR.data()};
    assert(host.render(91,normalInputs,4,expectedL.data(),expectedR.data(),
                       32,false,noFx,expectedMonL.data(),expectedMonR.data()));
    // Four separate physical input callback buffers are ALSO the four
    // writable output buffers (MAIN L/R, MONITOR L/R). No preliminary
    // output clear may destroy an unconsumed input sample.
    auto inPlaceA=a,inPlaceB=b,inPlaceML=unusedL,inPlaceMR=unusedR;
    const float* sharedInputs[]={inPlaceA.data(),inPlaceB.data(),
                                 inPlaceML.data(),inPlaceMR.data()};
    assert(host.render(91,sharedInputs,4,inPlaceA.data(),inPlaceB.data(),
                       32,false,noFx,inPlaceML.data(),inPlaceMR.data()));
    for(int i=0;i<32;++i) {
        assert(close(inPlaceA[i],expectedL[i],1.e-6f));
        assert(close(inPlaceB[i],expectedR[i],1.e-6f));
        assert(close(inPlaceML[i],expectedMonL[i],1.e-6f));
        assert(close(inPlaceMR[i],expectedMonR[i],1.e-6f));
    }
    assert(expectedL[0]>.2f&&expectedMonL[0]>.05f);
    // A rejected epoch still fails completely silent, even for aliased
    // input/output storage, without releasing the accepted native graph.
    assert(!host.render(90,sharedInputs,4,inPlaceA.data(),inPlaceB.data(),
                        32,false,noFx,inPlaceML.data(),inPlaceMR.data()));
    for(int i=0;i<32;++i)
        assert(inPlaceA[i]==0.f&&inPlaceB[i]==0.f&&
               inPlaceML[i]==0.f&&inPlaceMR[i]==0.f);
    assert(host.acceptedRevision()==1);
}

// The native graph must apply DIGITAL INPUT GAIN before the real FX callback,
// not after FX, and never alias the channel fader or rebuild WIRE topology.
static void verifyNativeInputGainBeforeFx() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,2> create{};
    create[0].kind=Kind::add;create[0].position=0;
    create[0].role=ChannelRole::input;create[0].text="Mic";
    create[1].kind=Kind::add;create[1].position=1;
    create[1].role=ChannelRole::main;create[1].format=ProcessingFormat::stereo;
    create[1].text="MAIN";
    // Preserve the golden microphone equal-power PAN without adding an
    // unrelated second mono-pan attenuation on the MAIN sink.
    const auto added=roster.edit(0,create);
    assert(added.ok());
    const auto mic=added.createdIds[0],main=added.createdIds[1];
    ChannelEdit out{};out.kind=Kind::setPrimaryOutput;out.id=mic;out.target=main;
    assert(roster.edit(roster.revision(),std::span<const ChannelEdit>(&out,1)).ok());
    DynamicGraphRequest req;req.physicalInputs=1;req.maxFrames=64;
    req.sources={{mic,0,-1,false}};
    DynamicNativeSessionPublisher host;
    const auto committed=host.commit(roster,req,0,777,777,true);
    assert(committed.ok()&&committed.revision==1);
    std::array<float,64> input{},left{},right{};input.fill(.25f);
    const float* physical[]={input.data()};
    // A genuine nonlinear processor distinguishes input-before-FX from
    // gain-after-FX. FX runs once regardless of the extra gain stage.
    int calls=0;
    const auto fx=[&](ChannelId id,float* l,float* r,int frames) noexcept {
        if(id!=mic)return;
        ++calls;
        for(int i=0;i<frames;++i) {
            const float v=l[i]>.4f?1.f:0.f;l[i]=v;r[i]=v;
        }
    };
    const auto render=[&](){return host.render(777,physical,1,
                      left.data(),right.data(),64,false,fx);};
    assert(render()&&close(left[63],0.f));
    assert(host.setChannelInputGain(777,1,mic,2.f));
    assert(!host.setChannelInputGain(778,1,mic,1.f));
    assert(!host.setChannelInputGain(777,0,mic,1.f));
    assert(!host.setChannelInputGain(777,1,main,2.f));
    assert(!host.setChannelInputGain(777,1,mic,-1.f));
    assert(!host.setChannelInputGain(777,1,mic,
           std::numeric_limits<float>::quiet_NaN()));
    assert(render());
    constexpr float center=.7071067811865475f;
    assert(close(left[63],center,1.e-4f));
    assert(host.acceptedRevision()==1 && calls==2);
    assert(host.setChannelInputGain(777,1,mic,1.f));
    assert(render()&&close(left[63],0.f));
    // The accepted roster retains the same ChannelId, fader and WIRE after
    // a control-thread digital gain edit; restore/recompile seeds it.
    ChannelEdit gain{};gain.kind=Kind::setInputGain;gain.id=mic;gain.value=2.f;
    assert(roster.edit(roster.revision(),std::span<const ChannelEdit>(&gain,1)).ok());
    assert(close(roster.find(mic)->inputGainLinear,2.f));
    assert(close(roster.find(mic)->faderLinear,1.f));
    assert(roster.find(mic)->sends.size()==1 &&
           roster.find(mic)->sends[0].destination==main);
    assert(host.commit(roster,req,1,777,777,true).ok());
    assert(render()&&close(left[0],center,1.e-4f));
    ChannelEdit bad=gain;bad.id=main;
    assert(!roster.edit(roster.revision(),std::span<const ChannelEdit>(&bad,1)).ok());
}

// A real post-insert PRE tap is independent of the source fader, whereas
// POST follows it. ON/OFF changes no WIRE topology, stored level or EdgeId.
static void verifyNativePrePostAndSendEnablePcm() {
    using Kind=ChannelEdit::Kind;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,3> add{};
    for(int i=0;i<3;++i){
        add[i].kind=Kind::add;add[i].position=static_cast<std::size_t>(i);
        add[i].role=i==0?ChannelRole::input:i==1?ChannelRole::fxReturn:ChannelRole::main;
        // Deliberate mono microphone into stereo FX RETURN and stereo MAIN.
        // Without explicit formats, ChannelEdit defaults ALL THREE to mono:
        // wet and MAIN each apply an additional equal-power -3 dB pan. The
        // golden .25*2*mono*.5 assumes only the input's mono-pan stage.
        add[i].format=i==0?ProcessingFormat::mono:ProcessingFormat::stereo;
        add[i].text=i==0?"Mic":i==1?"Wet":"MAIN";
    }
    const auto created=roster.edit(0,add);
    assert(created.ok());
    const auto mic=created.createdIds[0],wet=created.createdIds[1],main=created.createdIds[2];
    ChannelEdit primary{};primary.kind=Kind::setPrimaryOutput;
    primary.id=wet;primary.target=main;
    ChannelEdit send{};send.kind=Kind::addSendReference;send.id=mic;
    send.target=wet;send.value=.5f;send.preFader=false;
    std::array<ChannelEdit,2> patch{primary,send};
    assert(roster.edit(roster.revision(),patch).ok());
    const auto* row=roster.find(mic);assert(row&&row->sends.size()==1);
    const auto edgeId=row->sends[0].edgeId;
    DynamicGraphRequest req;req.physicalInputs=1;req.maxFrames=64;
    req.sources={{mic,0,-1,false}};
    DynamicNativeSessionPublisher host;
    assert(host.commit(roster,req,0,874,874,true).ok());
    std::array<float,64> input{},left{},right{};input.fill(.25f);
    const float* physical[]={input.data()};
    int fxCalls=0;
    const auto fx=[&](ChannelId id,float* l,float* r,int n) noexcept {
        if(id!=mic)return;
        ++fxCalls;
        for(int k=0;k<n;++k){l[k]*=2.f;r[k]*=2.f;}
    };
    const auto render=[&](){return host.render(874,physical,1,
                        left.data(),right.data(),64,false,fx);};
    constexpr float mono=.7071067811865475f;
    // Keep a real PCM assertion in Release and print both values when it
    // fails: do not accept a DSP regression just to make Windows CI green.
    const bool postRendered=render();
    const float expectedPost=.25f*2.f*mono*.5f;
    if(!postRendered||!close(left[63],expectedPost,1.e-4f))
        std::fprintf(stderr,"PRE_POST_DIAG initial_post=%d L0=%.9g L63=%.9g R63=%.9g expected=%.9g source_format=%d wet_format=%d main_format=%d\\n",
            static_cast<int>(postRendered),left[0],left[63],right[63],expectedPost,
            static_cast<int>(roster.find(mic)->format),
            static_cast<int>(roster.find(wet)->format),
            static_cast<int>(roster.find(main)->format));
    assert(postRendered&&close(left[63],expectedPost,1.e-4f));
    assert(host.setChannelMix(874,1,mic,0.f,0.f));
    assert(roster.rememberLiveMix(mic,0.f,0.f));
    assert(render()&&close(left[63],0.f));
    WireChange tap{};tap.kind=WireChange::Kind::setTap;
    tap.from=mic;tap.edgeId=edgeId;tap.preFader=true;
    assert(roster.wireTransaction(roster.revision(),std::span<const WireChange>(&tap,1)).ok());
    assert(roster.find(mic)->sends[0].edgeId==edgeId);
    assert(roster.find(mic)->sends[0].gain==.5f);
    assert(host.commit(roster,req,1,874,874,true).ok());
    const bool preRendered=render();
    const float expectedPre=.25f*2.f*mono*.5f;
    if(!preRendered || !close(left[63],expectedPre,1.e-4f))
        std::fprintf(stderr,"PRE_POST_DIAG pre_render=%d L0=%.9g L63=%.9g R63=%.9g expected=%.9g gain=%.9g edge_pre=%d edge_gain=%.9g\n",
            static_cast<int>(preRendered),left[0],left[63],right[63],expectedPre,
            roster.find(mic)->faderLinear,static_cast<int>(roster.find(mic)->sends[0].preFader),
            roster.find(mic)->sends[0].gain);
    assert(preRendered&&close(left[63],expectedPre,1.e-4f));
    assert(fxCalls==3); // one nonlinear FX pass per callback, no parallel duplicate
    assert(host.setWireEnabled(874,2,mic,edgeId,false));
    assert(roster.rememberLiveSendEnabled(mic,edgeId,false));
    assert(render()&&close(left[63],0.f));
    assert(roster.find(mic)->sends[0].edgeId==edgeId &&
           roster.find(mic)->sends[0].gain==.5f &&
           roster.find(mic)->sends[0].preFader && !roster.find(mic)->sends[0].enabled);
    assert(!host.setWireEnabled(874,2,wet,edgeId,true));
    assert(!host.setWireEnabled(875,2,mic,edgeId,true));
    assert(!host.setWireEnabled(874,1,mic,edgeId,true));
    assert(host.setWireEnabled(874,2,mic,edgeId,true));
    assert(roster.rememberLiveSendEnabled(mic,edgeId,true));
    assert(render()&&close(left[63],.25f*2.f*mono*.5f,1.e-4f));
    tap.preFader=false;
    assert(roster.wireTransaction(roster.revision(),std::span<const WireChange>(&tap,1)).ok());
    assert(host.commit(roster,req,2,874,874,true).ok());
    assert(render()&&close(left[63],0.f));
    tap.from=wet;
    assert(!roster.wireTransaction(roster.revision(),std::span<const WireChange>(&tap,1)).ok());
}

// B1/B2 deterministic nonzero PCM reference, actual publisher and separate
// callback thread. No hardware claim; report numerical discontinuity bounds.
static void verifyContinuousLiveEditPcm() {
    using Kind=ChannelEdit::Kind;
    for(const int rate:{44100,48000,96000}){
        DynamicChannelRoster roster;
        std::array<ChannelEdit,4> create{};
        for(std::size_t i=0;i<create.size();++i){
            create[i].kind=Kind::add;create[i].position=i;
            create[i].role=i<2?ChannelRole::input:i==2?ChannelRole::main:ChannelRole::monitor;
            create[i].format=ProcessingFormat::stereo;
        }
        const auto made=roster.edit(0,create);assert(made.ok());
        const auto gone=made.createdIds[0],keep=made.createdIds[1];
        const auto main=made.createdIds[2],mon=made.createdIds[3];
        std::array<ChannelEdit,4> wires{};
        for(int i=0;i<4;++i){
            wires[i].kind=Kind::addSendReference;
            wires[i].id=i<2?gone:keep;wires[i].target=i%2?mon:main;
            wires[i].value=i%2?.5f:1.f;wires[i].preFader=i%2!=0;
        }
        assert(roster.edit(roster.revision(),wires).ok());
        DynamicGraphRequest req;req.physicalInputs=4;req.maxFrames=512;
        req.sources={{gone,0,1,true},{keep,2,3,true}};
        // A real retained delay processor on the surviving lane. The graph
        // inserts alignment delays on the removed lane's PRE/POST/direct taps.
        struct FxState {ChannelId keep;armix::dsp::StereoLatencyDelay delay;};
        auto fxState=std::make_shared<FxState>();fxState->keep=keep;
        assert(fxState->delay.prepare(37));
        auto fxPlan=[&](std::uint64_t rev){
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=fxState;fx.context=fxState.get();fx.deviceEpoch=41;fx.graphRevision=rev;
            fx.latency=+[](void* p,ChannelId id) noexcept {
                return static_cast<FxState*>(p)->keep==id?37:0;
            };
            fx.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {
                auto& state=*static_cast<FxState*>(p);
                if(id==state.keep)for(int i=0;i<n;++i)state.delay.process(l[i],r[i]);
            };
            return fx;
        };
        DynamicNativeSessionPublisher host;
        assert(host.commit(roster,req,0,41,41,true,fxPlan(1)).ok());
        assert(host.setExternalOutput(41,1,gone,4,5,8));
        assert(host.setExternalOutput(41,1,keep,6,7,8));
        std::array<float,512> a{},b{},c{},d{},l{},r{},ml{},mr{},xl{},xr{},yl{},yr{};
        a.fill(.4f);b.fill(-.3f);c.fill(.2f);d.fill(-.1f);
        const float* inputs[]{a.data(),b.data(),c.data(),d.data()};
        float* outputs[]{l.data(),r.data(),ml.data(),mr.data(),xl.data(),xr.data(),yl.data(),yr.data()};
        const auto noFx=[](ChannelId,float*,float*,int) noexcept {};
        const auto render=[&](int frames,std::uint64_t* revision=nullptr,bool monitorMapped=true,bool allowUnmapped=false){
            return host.render(41,inputs,4,l.data(),r.data(),frames,false,noFx,
                monitorMapped?ml.data():nullptr,monitorMapped?mr.data():nullptr,
                {},{},{},outputs,8,{},0,revision,nullptr,allowUnmapped);
        };
        assert(render(512));assert(render(512));
        assert(close(l[511],.6f)&&close(ml[511],.3f)&&close(xl[511],.4f)&&close(yl[511],.2f));
        // B2: identical PDC, new FX metadata; mid-fader slew and external tap
        // must continue from last applied coefficient, not reset to the target.
        assert(host.setChannelMix(41,1,keep,.5f,0.f));
        assert(roster.rememberLiveMix(keep,.5f,0.f));
        assert(render(16));
        const float previous=l[15];
        ChannelEdit insert;insert.kind=Kind::addInsertReference;insert.id=gone;insert.text="test.zero.latency";
        assert(roster.edit(roster.revision(),std::span<const ChannelEdit>(&insert,1)).ok());
        assert(host.commit(roster,req,1,41,41,false,fxPlan(2),false,true,nullptr,nullptr,true).ok());
        // The new graph must adopt its predecessor even with a deliberately
        // unbound MONITOR. MAIN and independent direct outputs stay continuous.
        assert(render(17,nullptr,false,true));
        const float expectedStep=-.2f*.5f/64.f;
        assert(close(l[0],previous+expectedStep,2.e-5f));
        assert(close(xl[0],.4f)&&close(yl[0],l[0]-.4f));
        assert(render(512));
        host.pollRetirement();
        assert(close(l[511],.5f));
        // B1: same PDC after deletion. Sample trace covers PRE, POST,
        // dedicated external tap and unaffected surviving signal.
        auto next=roster;assert(next.removeInputAndDisconnect(next.revision(),gone).ok());
        auto nextReq=req;nextReq.sources.erase(nextReq.sources.begin());
        std::atomic<bool> stop{false},failed{false},newRendered{false};
        float maxStep=0.f,maxUnrelated=0.f,maxPreError=0.f,old=.5f,tail=.5f;
        bool heardRamp=false;
        std::thread audio([&]{
            const int blocks[]{16,127,31,512,64,193};
            unsigned block=0;
            while(!stop.load(std::memory_order_acquire)){
                const int n=blocks[block++%6];
                std::uint64_t revision=0;
                if(!render(n,&revision)){failed.store(true);break;}
                for(int j=0;j<n;++j){
                    maxStep=std::max(maxStep,std::abs(l[j]-old));old=l[j];tail=l[j];
                    maxUnrelated=std::max(maxUnrelated,std::abs(yl[j]-.1f));
                    maxPreError=std::max(maxPreError,std::abs(ml[j]-(l[j]-.1f)*.5f-.1f));
                    if(l[j]>.1001f&&l[j]<.4999f)heardRamp=true;
                }
                if(revision==3)newRendered.store(true,std::memory_order_release);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        const int fade=static_cast<int>(std::ceil(rate*.008));
        using Fault=DynamicNativeSessionPublisher::Fault;
        const auto pending=host.commit(next,nextReq,2,41,41,false,fxPlan(3),
            false,false,nullptr,nullptr,false,gone,fade,{},false,false,false,RetirementCommitMode::begin);
        assert(pending.fault==Fault::retirementPending);
        // Drive the production nonblocking receipt protocol from the test
        // control thread. Sleep only here to give the separate audio thread CPU.
        auto receipt=host.pollDeferredRetirement();
        const auto fadeDeadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
        while(receipt.fault==Fault::retirementPending&&!failed.load()&&
              std::chrono::steady_clock::now()<fadeDeadline){
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            receipt=host.pollDeferredRetirement();
        }
        assert(receipt.ok());
        const auto removed=host.commit(next,nextReq,2,41,41,false,fxPlan(3),
            false,false,nullptr,nullptr,false,gone,fade,{},false,false,false,RetirementCommitMode::resume);
        // Wait for the actual revision receipt, not an assumed sleep duration.
        const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
        while(!newRendered.load(std::memory_order_acquire)&&!failed.load()&&
              std::chrono::steady_clock::now()<until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        stop.store(true,std::memory_order_release);audio.join();
        assert(removed.ok()&&newRendered.load()&&!failed.load()&&heardRamp);
        assert(close(tail,.1f)&&maxUnrelated<2.e-5f);
        assert(maxStep<=.4f/static_cast<float>(fade)+2.e-5f);
        assert(maxPreError<2.e-5f);
        assert(!host.acceptedRouting(41,3)->find(gone));
        std::printf("P0_B_CONTINUITY rate=%d fade=%d max_step=%.8f unaffected_error=%.8f pre_error=%.8f\n",
            rate,fade,maxStep,maxUnrelated,maxPreError);
        // Latency-changing live rebuild is rejected before any fade starts.
        auto incompatible=fxPlan(4);incompatible.latency=+[](void*,ChannelId) noexcept {return 0;};
        const auto reject=host.commit(next,nextReq,3,41,41,false,incompatible,
            false,true,nullptr,nullptr,true);
        assert(reject.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable);
        assert(host.acceptedRevision()==3&&render(16)&&close(l[0],.1f));
        // Cancellation with no callback progress must keep the original
        // roster and leave its audio intact on the next callback.
        auto last=next;assert(last.removeInputAndDisconnect(last.revision(),keep).ok());
        auto lastReq=nextReq;lastReq.sources.clear();
        // A same-latency candidate is impossible after deleting the last
        // delayed path; rejection must occur before the fade starts.
        const auto finalRejected=host.commit(last,lastReq,3,41,41,false,fxPlan(4),
            false,false,nullptr,nullptr,false,keep,fade);
        assert(finalRejected.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable);
        assert(host.acceptedRevision()==3&&render(64)&&close(l[63],.1f));
        // Missing pins remain fail-closed unless the installed lease opts in.
        assert(!render(64,nullptr,false,false));
        assert(close(l[63],0.f)&&close(r[63],0.f));
        assert(render(64,nullptr,false,true)&&close(l[63],.1f));
        assert(render(64)&&close(l[63],.1f)&&close(ml[63],.1f));
    }
    // Direct cancellation test: no user mute or fader mutation; a partially
    // applied retirement ramps back to its original audible level.
    DynamicChannelRoster roster;
    std::array<ChannelEdit,2> rows{};
    for(int i=0;i<2;++i){
        rows[i].kind=Kind::add;rows[i].position=i;
        rows[i].role=i==0?ChannelRole::input:ChannelRole::main;
        rows[i].format=ProcessingFormat::stereo;
    }
    const auto made=roster.edit(0,rows);assert(made.ok());
    ChannelEdit route;route.kind=Kind::setPrimaryOutput;route.id=made.createdIds[0];route.target=made.createdIds[1];
    assert(roster.edit(roster.revision(),std::span<const ChannelEdit>(&route,1)).ok());
    DynamicGraphRequest req;req.physicalInputs=2;req.maxFrames=512;
    req.sources={{made.createdIds[0],0,1,true}};
    DynamicPreparedMixerBlock graph;DynamicGraphError error;
    assert(DynamicPreparedMixerBlock::compile(roster,req,graph,error));
    assert(graph.prepareLatency([](ChannelId) noexcept {return 0;},req.maxScratchBytes,error));
    std::array<float,512> in{},l{},r{};in.fill(.5f);
    const float* pins[]{in.data(),in.data()};
    const auto fx=[](ChannelId,float*,float*,int) noexcept {};
    assert(graph.process(pins,2,l.data(),r.data(),64,fx));
    assert(graph.beginRetirement(made.createdIds[0],384));
    assert(graph.process(pins,2,l.data(),r.data(),64,fx));
    const float partial=l[63];assert(partial<.5f&&partial>0.f);
    assert(!graph.retirementComplete(made.createdIds[0]));
    graph.cancelRetirement(made.createdIds[0]);
    assert(graph.process(pins,2,l.data(),r.data(),512,fx));
    assert(l[0]>partial&&l[0]-partial<.002f&&close(l[511],.5f));
    assert(!graph.retirementComplete(made.createdIds[0]));
}

int main() {
    verifyContinuousLiveEditPcm();
    verifyNativePrePostAndSendEnablePcm();
    verifyNativeInputGainBeforeFx();
    verifyDynamicInPlacePhysicalIOBuffers();
    verifyDynamicChannelIdLiveControls();
    verifyDynamicNativeSessionPublication();
    verifyStudioConsoleBusBatchPcm();
    verifyRealtimeFaderRampAcrossShortCallbacks();
    verifyRealtimeAuxMasterPcmBothOutputs();
    verifyRealtimeAuxPostGainWithoutGraphRebuild();
    verifyLegacyToDynamicProductionPcmParity();
    verifyDynamicDualBusPcm();
    verifyDynamicPreparedPcm();
    verifyDynamicChannelRoster();
    Configuration cfg;
    Plan plan;Error err;
    assert(Plan::compile(cfg,2,plan,err));
    assert(plan.activeStrips==0);
    const std::array<float,4> a={1.f,2.f,3.f,4.f};
    const std::array<float,4> b={.25f,.5f,.75f,1.f};
    const std::array<float,4> c={-1.f,-2.f,-3.f,-4.f};
    const float* input[]={a.data(),b.data(),c.data()};
    std::array<float,4> l{},r{},ml{},mr{};
    assert(!plan.extract(0,input,3,l.data(),r.data(),4));
    for(int i=0;i<4;++i)assert(l[i]==0.f&&r[i]==0.f);
    cfg.strips[0]={SourceMode::stereo,0,1,1.f,0.f,false,false};
    cfg.strips[1]={SourceMode::mono,2,-1,1.f,0.f,false,false};
    assert(Plan::compile(cfg,3,plan,err)&&plan.activeStrips==2);
    assert(plan.extract(0,input,3,l.data(),r.data(),4));
    Plan::clearMaster(ml.data(),mr.data(),4);
    plan.accumulate(0,l.data(),r.data(),ml.data(),mr.data(),4);
    assert(close(ml[0],1.f)&&close(mr[0],.25f)); // stereo transparency
    assert(plan.extract(1,input,3,l.data(),r.data(),4));
    plan.accumulate(1,l.data(),r.data(),ml.data(),mr.data(),4);
    constexpr float center=.7071067811865475f;
    assert(close(ml[0],1.f-center)&&close(mr[0],.25f-center));
    plan.finishMaster(ml.data(),mr.data(),4);
    // Muting other bus must be independent, never change strip 0.
    cfg.strips[1].mute=true;
    assert(Plan::compile(cfg,3,plan,err)&&plan.activeStrips==1);
    Plan::clearMaster(ml.data(),mr.data(),4);
    assert(!plan.extract(1,input,3,l.data(),r.data(),4));
    assert(plan.extract(0,input,3,l.data(),r.data(),4));
    plan.accumulate(0,l.data(),r.data(),ml.data(),mr.data(),4);
    assert(close(ml[3],4.f)&&close(mr[3],1.f));
    // Solo arbitration is determined off RT, and mute wins over solo.
    cfg.strips[1].mute=false;cfg.strips[1].solo=true;
    assert(Plan::compile(cfg,3,plan,err)&&plan.activeStrips==1);
    assert(!plan.extract(0,input,3,l.data(),r.data(),4));
    assert(plan.extract(1,input,3,l.data(),r.data(),4));
    cfg.strips[1].mute=true;
    assert(Plan::compile(cfg,3,plan,err)&&plan.activeStrips==1);
    assert(plan.extract(0,input,3,l.data(),r.data(),4));
    // Stereo balance and true mono master happen after summing.
    cfg.strips[1]={};
    cfg.master={2.f,1.f,false,true};
    assert(Plan::compile(cfg,3,plan,err));
    Plan::clearMaster(ml.data(),mr.data(),4);
    assert(plan.extract(0,input,3,l.data(),r.data(),4));
    plan.accumulate(0,l.data(),r.data(),ml.data(),mr.data(),4);
    plan.finishMaster(ml.data(),mr.data(),4);
    assert(close(ml[0],.25f)&&close(mr[0],.25f)); // right-only, doubled, mono
    // Reject illegal hardware routes, NaNs and stereo self-alias; NO partial commit.
    const auto old=plan;
    cfg.strips[2]={SourceMode::stereo,1,9,1.f,0.f,false,false};
    assert(!Plan::compile(cfg,3,plan,err)&&err.code==Fault::inputOutOfRange&&err.strip==2);
    assert(plan.activeStrips==old.activeStrips&&plan.masterMono==old.masterMono);
    cfg.strips[2].inputB=1;
    assert(!Plan::compile(cfg,3,plan,err)&&err.code==Fault::duplicateStereoInput);
    cfg.strips[2]={};
    cfg.strips[0].pan=std::numeric_limits<float>::quiet_NaN();
    assert(!Plan::compile(cfg,3,plan,err)&&err.code==Fault::invalidPan&&err.strip==0);
    cfg.strips[0].pan=0.f;
    cfg.strips[3].source=static_cast<SourceMode>(255);
    assert(!Plan::compile(cfg,3,plan,err)&&err.code==Fault::invalidSourceMode&&err.strip==3);
    cfg.strips[3]={};
    cfg.master.gainLinear=10.f;
    assert(!Plan::compile(cfg,3,plan,err)&&err.code==Fault::invalidGain&&err.strip==-1);
    cfg.master.gainLinear=1.f;
    assert(!Plan::compile(cfg,-1,plan,err)&&err.code==Fault::invalidInputCount);
    // 10 independent mono strips, no fixed 2-channel or 1-channel shortcut.
    cfg=Configuration{};
    std::array<std::array<float,1>,stripCount> sources{};
    std::array<const float*,stripCount> pointers{};
    for(int i=0;i<stripCount;++i){
        sources[i][0]=static_cast<float>(i+1);
        pointers[i]=sources[i].data();
        cfg.strips[i]={SourceMode::mono,i,-1,1.f,-1.f,false,false};
    }
    assert(Plan::compile(cfg,stripCount,plan,err)&&plan.activeStrips==stripCount);
    float sumL=0.f,sumR=0.f,cl=0.f,cr=0.f;
    for(int i=0;i<stripCount;++i){
        assert(plan.extract(i,pointers.data(),stripCount,&cl,&cr,1));
        plan.accumulate(i,&cl,&cr,&sumL,&sumR,1);
    }
    assert(close(sumL,55.f)&&close(sumR,0.f));
    // Bad/null device input fails closed and does not leak another strip.
    assert(!plan.extract(9,pointers.data(),2,&cl,&cr,1));
    assert(cl==0.f&&cr==0.f);
}
