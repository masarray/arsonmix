// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/core/DynamicNativeSessionPublisher.h"
#include "../../engine/builtin_fx/de_ezzer/DeEzzerControl.h"
#include <cstdlib>
#include <iostream>
using namespace armix::mixer;
namespace dz=armix::builtin_fx::de_ezzer;
static constexpr std::uint64_t route=123;
static void require(bool v,const char* why){if(!v){std::cerr<<why<<'\n';std::exit(1);}}
int main(){
    constexpr int n=480;constexpr std::uint64_t ep=19,rev=1,instance=42,instanceEpoch=3;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,3> rows{};
    const std::array<ChannelRole,3> roles{ChannelRole::input,ChannelRole::main,ChannelRole::monitor};
    const std::array<const char*,3> names{"VOICE","MAIN","MONITOR"};
    for(std::size_t i=0;i<rows.size();++i){rows[i].kind=ChannelEdit::Kind::add;rows[i].position=i;rows[i].role=roles[i];rows[i].format=ProcessingFormat::stereo;rows[i].text=names[i];}
    const auto made=roster.edit(0,rows);require(made.ok(),"roster");
    const auto voice=made.createdIds[0],main=made.createdIds[1],monitor=made.createdIds[2];
    ChannelEdit out;out.kind=ChannelEdit::Kind::setPrimaryOutput;out.id=voice;out.target=main;
    ChannelEdit send;send.kind=ChannelEdit::Kind::addSendReference;send.id=voice;send.target=monitor;send.value=.5f;
    std::array<ChannelEdit,2> links{out,send};require(roster.edit(1,links).ok(),"links");
    DynamicGraphRequest request;request.physicalInputs=2;request.maxFrames=n;request.sources={{voice,0,1,true}};
    DynamicNativeSessionPublisher ref,live;
    const std::array<int,4> reserved{0,1,2,3};
    const std::array<DynamicNativeSessionPublisher::InitialExternalTarget,1> targets{{{voice,4,5}}};
    const DynamicNativeSessionPublisher::InitialExternalPlan ext{6,reserved,targets};
    require(ref.commit(roster,request,0,ep,ep,true,{nullptr,nullptr,nullptr,0,0,nullptr},false,false,nullptr,&ext).ok(),"reference graph");
    require(live.commit(roster,request,0,ep,ep,true,{nullptr,nullptr,nullptr,0,0,nullptr},false,false,nullptr,&ext).ok(),"live graph");
    dz::Settings settings;settings.amount=1;settings.sensitivity=1;settings.rangeDb=18;settings.shape=dz::Shape::Focused;
    dz::Control baseline,candidate;require(baseline.prepare({instance,instanceEpoch},48000,2,settings)&&candidate.prepare({instance,instanceEpoch},48000,2,settings),"prepare");
    std::array<float,n> l{},r{};const float* in[]{l.data(),r.data()};
    std::array<std::array<float,n>,6> a{},b{};std::array<float*,6> pa{},pb{};
    for(std::size_t k=0;k<pa.size();++k){pa[k]=a[k].data();pb[k]=b[k].data();}
    int calls=0,block=0;
    const auto reference=[&](ChannelId id,float* x,float* y,int count) noexcept {if(id==voice)(void)baseline.processAudio(x,y,count);};
    const auto effect=[&](ChannelId id,float* x,float* y,int count) noexcept {
        if(id!=voice)return;
        ++calls;(void)candidate.processAudio(x,y,count);
    };
    const auto render=[&](bool monitorReady=true){
        for(int i=0;i<n;++i){const double t=(block*n+i)/48000.;
            l[i]=static_cast<float>(.12*std::sin(2*std::numbers::pi*800*t)+.22*std::sin(2*std::numbers::pi*6300*t));r[i]=-l[i];}
        ++block;const int before=calls;
        require(ref.render(ep,in,2,pa[0],pa[1],n,false,reference,pa[2],pa[3],{},{},{},pa.data(),6),"reference render");
        require(live.render(ep,in,2,pb[0],pb[1],n,false,effect,
            monitorReady?pb[2]:nullptr,monitorReady?pb[3]:nullptr,{},{},{},pb.data(),6,{},0,nullptr,nullptr,
            !monitorReady,nullptr,monitorReady?route:0),"native render");
        require(calls==before+1,"single DSP render per voice");
    };
    const auto sameProgramme=[&]{
        if(a[0]!=b[0]||a[1]!=b[1]){std::cerr<<"PFL MAIN mismatch at block "<<block<<'\n';std::exit(1);}
        require(a[4]==b[4]&&a[5]==b[5],"PFL never alters external PCM");
    };
    render();sameProgramme();
    candidate.setInline(dz::CueMode::Ess);
    for(int i=0;i<12;++i)render(false);
    require(candidate.appliedInline()==dz::CueMode::Ess&&a[0]!=b[0],"ESS audible through MAIN without MON");
    // Start the isolation comparison from identical causal DSP histories.
    // The first test intentionally ran ESS only on the candidate, so the
    // reference's detector/audition envelope cannot be an exact comparison.
    require(baseline.prepare({instance,instanceEpoch+1},48000,2,settings)&&
            candidate.prepare({instance,instanceEpoch+1},48000,2,settings),"matched isolation baseline");
    baseline.setInline(dz::CueMode::Ess);candidate.setInline(dz::CueMode::Ess);
    render();render();sameProgramme();
    require(live.selectPfl(ep,rev,0,voice),"logical PFL");
    render();sameProgramme();
    require(live.pflState(ep,rev,route).applied==voice&&a[2]!=b[2],"PFL independent of ESS");
    baseline.setInline(dz::CueMode::Delta);candidate.setInline(dz::CueMode::Delta);
    render();render();sameProgramme();
    require(candidate.appliedInline()==dz::CueMode::Delta&&live.pflState(ep,rev,route).applied==voice,"PFL and DELTA concurrent");
    require(live.selectPfl(ep,rev,0,ChannelId{}),"clear PFL");
    render();render();sameProgramme();
    require(a[2]==b[2]&&candidate.appliedInline()==dz::CueMode::Delta,"PFL OFF preserves FX mode");
    baseline.setInline(dz::CueMode::Sidechain);candidate.setInline(dz::CueMode::Sidechain);
    render(false);render(false);sameProgramme();
    require(candidate.appliedInline()==dz::CueMode::Sidechain,"sidechain without MON");
    baseline.setInline(dz::CueMode::Mix);candidate.setInline(dz::CueMode::Mix);
    render();render();sameProgramme();
    require(a[2]==b[2]&&candidate.appliedInline()==dz::CueMode::Mix,"normal output restored");
    // The user's MASTER MON dropdown is a distinct Windows output
    // endpoint, NOT another pair of primary-device pins. Exercise the
    // production deferred sink tap with no physical MON, two native slices,
    // normal secondary MAIN copy, and unchanged physical MAIN/EXT.
    constexpr auto secondaryRoute=NativePflMonitor::secondaryRoute(77,false);
    static_assert(secondaryRoute!=0&&NativePflMonitor::secondaryRoute(77,true)==0&&
                  NativePflMonitor::secondaryRoute(0,false)==0);
    DynamicPflCapture slice;
    std::array<float,n> monL{},monR{};
    const auto renderSecondary=[&](bool selected){
        for(int i=0;i<n;++i){l[i]=.16f;r[i]=-.08f;}
        DynamicNativeSessionPublisher::CallbackRender referenceCallback(ref);
        DynamicNativeSessionPublisher::CallbackRender callback(live);
        const bool block=live.beginSecondaryPfl(callback,ep,secondaryRoute,n);
        const auto channel=live.secondaryPflChannel(callback);
        require(block&&channel==(selected?voice:ChannelId{}),"secondary PFL request captured");
        const int before=calls;
        for(int offset=0;offset<n;offset+=n/2){
            const float* shifted[]{l.data()+offset,r.data()+offset};
            std::array<float*,6> outputs{},referenceOutputs{};
            for(std::size_t i=0;i<outputs.size();++i){outputs[i]=pb[i]+offset;referenceOutputs[i]=pa[i]+offset;}
            require(ref.render(ep,shifted,2,referenceOutputs[0],referenceOutputs[1],n/2,false,reference,
                nullptr,nullptr,{},{},{},referenceOutputs.data(),6,{},0,nullptr,nullptr,
                true,nullptr,0,nullptr,&referenceCallback),"matched two-pin reference render");
            slice.requested=channel;
            require(live.render(ep,shifted,2,outputs[0],outputs[1],n/2,false,effect,
                nullptr,nullptr,{},{},{},outputs.data(),6,{},0,nullptr,nullptr,
                true,channel.value?&slice:nullptr,0,nullptr,&callback),"two-pin primary render");
            if(channel.value)require(live.appendSecondaryPfl(callback,slice,offset,n/2),"assemble PFL slices");
        }
        require(calls==before+2,"one FX pass per slice");
        sameProgramme();
        monL=b[0];monR=b[1];
        require(live.finishSecondaryPfl(callback,true,monL.data(),monR.data(),n),"secondary MON override");
        sameProgramme();
    };
    require(live.selectPfl(ep,rev,0,voice),"select Windows MON PFL");
    renderSecondary(true);
    require(live.pflState(ep,rev,secondaryRoute).applied==voice&&monL!=b[0],"secondary PFL applied without primary MON");
    require(live.selectPfl(ep,rev,0,ChannelId{}),"clear Windows MON PFL");
    renderSecondary(false);
    require(monL.back()==b[0].back()&&monR.back()==b[1].back(),"normal secondary programme restored");
    require(live.selectPfl(ep,rev,0,voice),"select PFL before patch");
    live.revokePfl();
    require(live.pflState(ep,rev,0).requested==voice,"MON suspension retains choice");
    require(ref.commit(roster,request,rev,ep,ep,true,{nullptr,nullptr,nullptr,0,0,nullptr},false,false,nullptr,&ext).ok(),"matched reference graph republish");
    require(live.commit(roster,request,rev,ep,ep,true,{nullptr,nullptr,nullptr,0,0,nullptr},false,false,nullptr,&ext).ok(),"MON graph republish");
    require(live.pflState(ep,rev+1,0).requested==voice,"new graph retains logical PFL");
    require(!live.pflState(ep,rev+1,secondaryRoute).applied.value,"no stale receipt");
    renderSecondary(true); // same selected channel, new graph, no extra click
    require(live.pflState(ep,rev+1,secondaryRoute).applied==voice,"MON assignment resumes PFL");
    live.unpublish();
    require(!live.pflState(ep,rev+1,secondaryRoute).requested.value,"workspace close clears cue");
    std::cout<<"PASS: inline FX audition without MON, physical and secondary endpoint PFL, exact MAIN/external PCM during PFL, single DSP pass\n";
}
