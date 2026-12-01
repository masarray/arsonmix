// SPDX-License-Identifier: AGPL-3.0-only
// Exercise the actual prepared mixer graph with two distinct virtual sources
// and a physical microphone. No JUCE, no browser or simulated audio engine.
#include "../engine/core/DynamicPreparedMixerBlock.h"
#include "../engine/soundpad/SoundPadRuntime.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <new>
using namespace armix::mixer;
using Runtime=armix::soundpad::SoundPadRuntime;
static std::size_t allocations=0;
void* operator new(std::size_t n){++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
void operator delete[](void* p,std::size_t)noexcept{std::free(p);}
static ChannelEdit add(std::size_t pos,ChannelRole role,const char* name,ProcessingFormat format){
    ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=pos;e.role=role;e.text=name;e.format=format;return e;
}
static ChannelEdit connect(ChannelId from,ChannelId to){ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;e.id=from;e.target=to;return e;}
static bool near(float a,float b){return std::abs(a-b)<1e-5f;}
int main(){
    DynamicChannelRoster roster;
    std::array<ChannelEdit,4> edits{add(0,ChannelRole::input,"MIC",ProcessingFormat::mono),add(1,ChannelRole::input,"MUSIC",ProcessingFormat::stereo),add(2,ChannelRole::input,"SFX",ProcessingFormat::stereo),add(3,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    const auto created=roster.edit(0,edits);assert(created.ok()&&created.createdIds.size()==4);
    const auto mic=created.createdIds[0],music=created.createdIds[1],sfx=created.createdIds[2],main=created.createdIds[3];
    std::array<ChannelEdit,3> links{connect(mic,main),connect(music,main),connect(sfx,main)};assert(roster.edit(1,links).ok());
    DynamicGraphRequest request;request.physicalInputs=1;request.maxFrames=64;
    request.sources={{mic,0,-1,false},{music,-1,-1,true,DynamicSourceKind::playerDeck,1},{sfx,-1,-1,true,DynamicSourceKind::playerDeck,2}};
    DynamicPreparedMixerBlock graph;DynamicGraphError err;assert(DynamicPreparedMixerBlock::compile(roster,request,graph,err));
    assert(graph.prepareLatency([](ChannelId)noexcept{return 0;},request.maxScratchBytes,err));
    Runtime runtime(8192,4);Runtime::Clip clip{std::vector<float>(256,.2f),std::vector<float>(256,-.1f)};
    Runtime::Clip other{std::vector<float>(256,.1f),std::vector<float>(256,.15f)};
    const auto b=runtime.assign(8,other);assert(b.result==Runtime::Result::accepted);
    const auto a=runtime.assign(0,clip);assert(a.result==Runtime::Result::accepted);
    assert(runtime.trigger(0,a.sequence,1.f).result==Runtime::Result::accepted);
    std::array<float,64> m{},ml{},mr{},sl{},sr{},l{},r{};m.fill(.2f);ml.fill(.3f);mr.fill(.1f);
    const float* pins[]{m.data()};const auto fx=[](ChannelId,float*,float*,int)noexcept{};
    std::array<float,4> peaksL{},peaksR{};
    const auto baseline=allocations;
    assert(runtime.hasWork());assert(runtime.render(sl.data(),sr.data(),64));
    const std::array<DynamicPlayerPcmBlock,2> sources{{{1,ml.data(),mr.data()},{2,sl.data(),sr.data()}}};
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    const float micSide=.2f*std::sqrt(.5f);
    assert(near(l[63],micSide+.5f)&&near(r[63],micSide));
    assert(near(peaksL[2],.2f)&&near(peaksR[2],.1f));
    Runtime::Status status{};assert(runtime.status(status)&&status.active==1);
    // Actual channel scalar, not per-pad gain or a second mixer. Existing
    // 64-frame slew changes only the SFX contribution while MIC/MUSIC stay.
    assert(graph.setChannelMix(sfx,.5f,0.f));
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],micSide+.4f)&&near(r[63],micSide+.05f));
    assert(graph.setChannelMix(sfx,0.f,0.f));
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],micSide+.3f)&&near(r[63],micSide+.1f));
    assert(runtime.status(status)&&status.active==1); // fader is not transport
    runtime.stopAll();assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],micSide+.3f)&&near(r[63],micSide+.1f));
    assert(near(peaksL[2],0.f)&&near(peaksR[2],0.f));
    assert(runtime.status(status)&&status.active==0&&!runtime.hasWork());
    // Two banks of 8 are presentation only. Native playback stays polyphonic
    // across pages, same-pad retriggers replace rather than stack, and the
    // real SFX fader can silence and restore a playing sample.
    assert(graph.setChannelMix(sfx,1.f,0.f));
    const auto t0=runtime.trigger(0,a.sequence,1.f),t8=runtime.trigger(8,b.sequence,1.f);
    assert(t0.result==Runtime::Result::accepted&&t8.result==Runtime::Result::accepted);
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],micSide+.6f)&&near(r[63],micSide+.15f));
    assert(runtime.status(status)&&status.active==257&&status.lastTrigger[8]==t8.sequence);
    const auto retrigger=runtime.trigger(0,a.sequence,1.f);
    assert(retrigger.result==Runtime::Result::accepted);
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],micSide+.6f)&&near(r[63],micSide+.15f));
    assert(runtime.status(status)&&status.active==257&&status.lastTrigger[0]==retrigger.sequence);
    assert(runtime.stop(8).result==Runtime::Result::accepted);
    assert(graph.setChannelMix(sfx,0.f,0.f));
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],micSide+.3f)&&near(r[63],micSide+.1f));
    assert(runtime.status(status)&&status.active==1);
    assert(graph.setChannelMix(sfx,1.f,0.f));
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],micSide+.5f)&&near(r[63],micSide));
    assert(near(peaksL[2],.2f)&&near(peaksR[2],.1f));
    runtime.stopAll();assert(runtime.render(sl.data(),sr.data(),64));
    assert(runtime.status(status)&&status.active==0&&!runtime.hasWork());
    // Canonical channel gate and pre-fader PFL capture of a real pad.
    // MUTE is not STOP, PFL stays private and SOLO follows the whole graph.
    DynamicPflCapture cue;cue.requested=sfx;
    assert(runtime.trigger(0,a.sequence,1.f).result==Runtime::Result::accepted);
    assert(graph.setChannelMuteSolo(sfx,true,false));
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources,nullptr,0,false,&cue));
    assert(near(l[63],micSide+.3f)&&near(r[63],micSide+.1f));
    assert(cue.captured()==sfx&&near(cue.left()[63],.2f)&&near(cue.right()[63],-.1f));
    assert(runtime.status(status)&&status.active==1);
    assert(graph.setChannelMuteSolo(sfx,false,true));
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources));
    assert(near(l[63],.2f)&&near(r[63],-.1f));
    assert(graph.setChannelMuteSolo(sfx,false,false));
    assert(graph.setChannelMix(sfx,0.f,0.f));
    assert(runtime.render(sl.data(),sr.data(),64));
    assert(graph.process(pins,1,l.data(),r.data(),64,fx,nullptr,nullptr,peaksL,peaksR,sources,nullptr,0,false,&cue));
    assert(near(l[63],micSide+.3f)&&near(r[63],micSide+.1f));
    assert(cue.captured()==sfx&&near(cue.left()[63],.2f)&&near(cue.right()[63],-.1f));
    assert(runtime.status(status)&&status.active==1);
    runtime.stopAll();assert(runtime.render(sl.data(),sr.data(),64));
    assert(allocations==baseline);
}
