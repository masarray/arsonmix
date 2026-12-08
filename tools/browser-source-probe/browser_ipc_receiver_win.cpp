// SPDX-License-Identifier: AGPL-3.0-only
// Actual separate-process receiver. Uses no JUCE, device or mixer graph;
// this qualifies the transport boundary, not an integrated FIELD.
#include "../../engine/browser/BrowserEngineIngress.h"
#include "../../engine/core/DynamicPreparedMixerBlock.h"
#include "stereo_probe.h"
#include <objbase.h>
#include <chrono>
#include <thread>
#include <string>
#include <fstream>

int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 2;
    GUID id{};
    if(FAILED(CoCreateGuid(&id)))return 3;
    wchar_t guid[40]{};
    if(!StringFromGUID2(id,guid,40))return 3;
    const std::wstring name=std::wstring(L"Local\\ArSonMix.PCM.")+guid;
    armix::browser::BrowserPcmMapping map;
    if(!map.create(name.c_str()))return 4;
    armix::browser::BrowserEngineIngress source;
    if(!source.prepareDevice(44100,441))return 5;
    using namespace armix::mixer;
    DynamicChannelRoster roster;
    const auto add=[](std::size_t pos,ChannelRole role,const char* name,ProcessingFormat format){
        ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=pos;e.role=role;e.text=name;e.format=format;return e;
    };
    const std::array channels{add(0,ChannelRole::input,"MIC",ProcessingFormat::mono),
        add(1,ChannelRole::input,"BROWSER",ProcessingFormat::stereo),
        add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    auto added=roster.edit(0,channels);
    if(!added.ok()||added.createdIds.size()!=3)return 5;
    const auto mic=added.createdIds[0],browser=added.createdIds[1],main=added.createdIds[2];
    const auto wire=[&](ChannelId id){ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;e.id=id;e.target=main;return e;};
    const std::array wires{wire(mic),wire(browser)};
    if(!roster.edit(1,wires).ok())return 5;
    DynamicGraphRequest route;route.physicalInputs=1;route.maxFrames=441;
    route.sources={{mic,0,-1,false},{browser,-1,-1,true,DynamicSourceKind::playerDeck,armix::browser::sourceId}};
    DynamicPreparedMixerBlock graph;DynamicGraphError error;
    if(!DynamicPreparedMixerBlock::compile(roster,route,graph,error)||
       !graph.prepareLatency([](ChannelId)noexcept{return 0;},route.maxScratchBytes,error))return 5;
    armix::browser_probe::StereoProbe meter(44100);
    meter.start(2,44100);
    std::wstring cmd=L"\""+std::wstring(argv[1])+L"\" --enable-logging --armix-pcm-map="+name;
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(argv[1],cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))return 6;
    CloseHandle(pi.hThread);
    if(!source.attach(name.c_str(),pi.hProcess)){TerminateProcess(pi.hProcess,6);CloseHandle(pi.hProcess);return 6;}
    using namespace std::chrono;
    auto next=steady_clock::now();
    const auto deadline=next+seconds(40);
    std::array<float,441> l{},r{},mainL{},mainR{},physical{};
    physical.fill(.2f);
    const float* pins[]={physical.data()};
    const float* pcm[]={mainL.data(),mainR.data()};
    const float micSide=.2f*std::sqrt(.5f);
    const auto fx=[](ChannelId,float*,float*,int)noexcept{};
    bool graphOk=true;
    const auto render=[&]{
        const bool active=source.pull(l.data(),r.data(),441);
        const std::array<DynamicPlayerPcmBlock,1> block{{{armix::browser::sourceId,l.data(),r.data()}}};
        const auto view=active?std::span<const DynamicPlayerPcmBlock>(block):std::span<const DynamicPlayerPcmBlock>{};
        graphOk=graph.process(pins,1,mainL.data(),mainR.data(),441,fx,nullptr,nullptr,{},{},view)&&graphOk;
    };
    bool timedOut=false;
    // Simulated primary clock; all IPC work is bounded and nonblocking.
    while(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT){
        render();
        for(int i=0;i<441;++i){mainL[i]-=micSide;mainR[i]-=micSide;}
        meter.packet(pcm,441);
        if(steady_clock::now()>=deadline){timedOut=true;TerminateProcess(pi.hProcess,7);break;}
        next+=milliseconds(10);
        std::this_thread::sleep_until(next);
    }
    DWORD code=1;
    if(!timedOut)GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hProcess);
    const auto transferred=source.transferredFrames();
    const auto status=source.status();
    source.detach(); // process exit; no browser contribution remains
    render();
    const auto micOnly=[&](float v){return std::abs(v-micSide)<1e-5f;};
    const bool silent=std::all_of(mainL.begin(),mainL.end(),micOnly)&&
                      std::all_of(mainR.begin(),mainR.end(),micOnly);
    const auto dropped=armix::browser::BrowserPcmMailbox::load(map.get()->dropped);
    const bool pass=!timedOut&&code==0&&graphOk&&meter.pass()&&silent&&dropped==0&&
        transferred>=24000&&status.overflowFrames==0;
    std::ofstream report("cef-ipc-receipt.json",std::ios::trunc);
    report<<"{\"separateProcess\":true,\"pass\":"<<(pass?"true":"false")
          <<",\"capturedFrames\":"<<transferred
          <<",\"renderFrames\":"<<meter.activeFrames()
          <<",\"leftHz\":"<<meter.frequency(0)<<",\"rightHz\":"<<meter.frequency(1)
          <<",\"mailboxDroppedFrames\":"<<dropped
          <<",\"overflowFrames\":"<<status.overflowFrames
          <<",\"underflowFrames\":"<<status.underflowFrames
          <<",\"exitSilence\":"<<(silent?"true":"false")<<"}\n";
    report.close();
    return pass&&report.good()?0:8;
}
