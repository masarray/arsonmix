// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/browser/BrowserViewportMailboxWin.h"
#include "resume_endpoint_probe_win.h"
#include "../../engine/browser/BrowserProcessJobWin.h"
#include "../../engine/browser/BrowserEngineIngress.h"
#include "../../engine/core/DynamicPreparedMixerBlock.h"
#include <array>
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
using namespace armix::browser;
using Mail=BrowserViewportMailbox;
int wmain(int argc,wchar_t** argv){
    const bool resumeFixture=argc==3&&std::wstring_view(argv[2])==L"--resume-audio";
    if(argc!=2&&!resumeFixture)return 1;
    GUID id{};if(FAILED(CoCreateGuid(&id)))return 2;
    wchar_t tag[40]{};if(!StringFromGUID2(id,tag,40))return 2;
    auto name=[&](const wchar_t* kind){return std::wstring(L"Local\\ArSonMix.Workspace.")+kind+tag;};
    auto un=name(L"view"),pn=name(L"pcm");
    BrowserViewportMapping ui;BrowserPcmMapping pcm;
    if(!ui.create(un.c_str())||!pcm.create(pn.c_str()))return 3;
    auto& m=*ui.get();
    // Pointer flood must not starve a critical ordered release.
    Mail::Event motion{};motion.op=Mail::Op::mouseMove;
    for(int i=0;i<Mail::capacity-16;++i)if(!m.push(motion))return 10;
    if(m.push(motion))return 10;
    Mail::Event critical{};critical.op=Mail::Op::mouseUp;
    if(!m.push(critical))return 10;
    Mail::Event drained{};
    for(int i=0;i<Mail::capacity-16;++i)if(!m.pop(drained)||drained.op!=Mail::Op::mouseMove)return 10;
    if(!m.pop(drained)||drained.op!=Mail::Op::mouseUp||m.pop(drained))return 10;
    m.resize(640,480,1000);Mail::store(m.visible,1);
    auto exe=std::filesystem::absolute(argv[1]);
    std::wstring cmd=L"\""+exe.wstring()+L"\" --armix-ui-map="+un+L" --armix-pcm-map="+pn+
        L" --armix-parent-pid="+std::to_wstring(GetCurrentProcessId())+
        (resumeFixture?L" --armix-workspace-fixture --armix-workspace-resume-fixture":L" --armix-workspace-fixture");
    const auto log=std::filesystem::absolute("browser-workspace-cef.log");
    const auto profile=std::filesystem::temp_directory_path()/(std::wstring(L"ArSonMix.Workspace.")+tag);
    cmd+=L" --enable-logging --armix-log-file=\""+log.wstring()+L"\" --armix-profile=\""+profile.wstring()+L"\"";
    BrowserProcessJob job;PROCESS_INFORMATION pi{};
    if(!job.launch(exe.c_str(),cmd.data(),exe.parent_path().c_str(),pi))return 4;
    if(!job.limitsActive()){job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 4;}
    BrowserEngineIngress ingress;
    if(!ingress.prepareDevice(48000,480)||!ingress.attach(pn.c_str(),pi.hProcess)){
        job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 4;
    }
    // Actual canonical graph: independent physical MIC plus Browser.
    using namespace armix::mixer;
    DynamicChannelRoster roster;
    const auto add=[](std::size_t pos,ChannelRole role,const char* name,ProcessingFormat format){
        ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=pos;e.role=role;e.text=name;e.format=format;return e;
    };
    const std::array channels{add(0,ChannelRole::input,"MIC",ProcessingFormat::mono),
        add(1,ChannelRole::input,"BROWSER",ProcessingFormat::stereo),add(2,ChannelRole::main,"MAIN",ProcessingFormat::stereo)};
    auto added=roster.edit(0,channels);
    if(!added.ok()||added.createdIds.size()!=3){job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 11;}
    const auto mic=added.createdIds[0],browser=added.createdIds[1],main=added.createdIds[2];
    const auto wire=[&](ChannelId id){ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;e.id=id;e.target=main;return e;};
    const std::array wires{wire(mic),wire(browser)};
    DynamicGraphRequest route;route.physicalInputs=1;route.maxFrames=480;
    route.sources={{mic,0,-1,false},{browser,-1,-1,true,DynamicSourceKind::playerDeck,armix::browser::sourceId}};
    DynamicPreparedMixerBlock graph;DynamicGraphError error;
    if(!roster.edit(1,wires).ok()||!DynamicPreparedMixerBlock::compile(roster,route,graph,error)||
       !graph.prepareLatency([](ChannelId)noexcept{return 0;},route.maxScratchBytes,error)){
        job.terminate();CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 11;
    }
    std::array<float,480> l{},r{},mainL{},mainR{},physical{};physical.fill(.2f);
    const float* pins[]={physical.data()};
    const auto micSide=.2f*std::sqrt(.5f);
    const auto fx=[](ChannelId,float*,float*,int)noexcept{};
    bool graphOk=true,micOnly=false,browserHeard=false;
    std::uint64_t pulseSignalFrames=0;
    probe::ResumeEndpointProbe endpointProbe;
    auto endpointResult=resumeFixture?endpointProbe.start():E_NOTIMPL;
    const auto render=[&]{
        if(resumeFixture&&SUCCEEDED(endpointResult))endpointResult=endpointProbe.poll(true);
        const bool active=ingress.pull(l.data(),r.data(),480);
        const std::array<DynamicPlayerPcmBlock,1> block{{{armix::browser::sourceId,l.data(),r.data()}}};
        const auto view=active?std::span<const DynamicPlayerPcmBlock>(block):std::span<const DynamicPlayerPcmBlock>{};
        graphOk=graph.process(pins,1,mainL.data(),mainR.data(),480,fx,nullptr,nullptr,{},{},view)&&graphOk;
        const auto micSample=[&](float x){return std::abs(x-micSide)<1e-5f;};
        micOnly=std::all_of(mainL.begin(),mainL.end(),micSample)&&std::all_of(mainR.begin(),mainR.end(),micSample);
        if(active&&!micOnly){
            browserHeard=true;
            if(resumeFixture)for(std::size_t i=0;i<mainL.size();++i)
                if(std::abs(mainL[i]-micSide)>.04f&&std::abs(mainR[i]-micSide)>.04f)
                    ++pulseSignalFrames;
        }
        if(!active&&!micOnly)graphOk=false;
    };
    Mail* diagnosticMail=&m;
    const char* faultStage="startup";
    DWORD terminationError=0,brokerWait=WAIT_TIMEOUT;
    bool treeEmpty=false;
    auto finish=[&](int code){
        auto& reportMail=*diagnosticMail;
        DWORD before=0;GetExitCodeProcess(pi.hProcess,&before);
        const auto ready=Mail::load(reportMail.ready),serial=Mail::load(reportMail.frameSerial),stage=Mail::load(reportMail.startupStage);
        int width=0,height=0;
        if(reportMail.tryFrame()){width=reportMail.frameWidth;height=reportMail.frameHeight;reportMail.releaseFrame();}
        Mail::store(reportMail.closing,1);
        if(WaitForSingleObject(pi.hProcess,10000)!=WAIT_OBJECT_0){job.terminate();if(!code)code=90;}
        DWORD exit=0;GetExitCodeProcess(pi.hProcess,&exit);CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
        ingress.detach();job.close();
        std::error_code ignored;std::filesystem::remove_all(profile,ignored);
        const int result=code?code:(exit?91:0);
        if(result){
            std::ofstream report("browser-workspace-failure.json");
            report<<"{\"smokeExit\":"<<result<<",\"brokerExitBeforeClose\":"<<before
                <<",\"brokerExitAfterClose\":"<<exit<<",\"startupStage\":"<<stage<<",\"ready\":"<<ready
                <<",\"frameSerial\":"<<serial<<",\"width\":"<<width<<",\"height\":"<<height
                <<",\"faultStage\":\""<<faultStage<<"\",\"terminationError\":"<<terminationError
                <<",\"brokerWait\":"<<brokerWait<<",\"treeEmpty\":"<<(treeEmpty?"true":"false")<<"}\n";
        }
        return result;
    };
    auto wait=[&](auto predicate){
        const auto until=GetTickCount64()+20000;
        while(GetTickCount64()<until&&WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT){
            render();if(predicate())return true;
            Sleep(10);
        }
        return false;
    };
    auto color=[&](int w,int h,std::uint32_t rgb){
        if(!m.tryFrame())return false;
        const bool ok=m.frameWidth==w&&m.frameHeight==h&&
            (m.pixels[std::size_t(h/2)*w+w/2]&0xffffffu)==rgb;
        m.releaseFrame();return ok;
    };
    if(!wait([&]{return Mail::load(m.ready)&&color(640,480,0x223344);}))return finish(5);
#if defined(ARMIX_BROWSER_DOCUMENT_FILTER)
    wchar_t scriptletSmokeUrl[256]{};
    if(GetEnvironmentVariableW(L"ARMIX_SCRIPTLET_SMOKE_URL",scriptletSmokeUrl,256)){
        const auto sendUrl=[&](std::string_view url){Mail::Event e{};e.op=Mail::Op::navigate; if(url.size()>=sizeof(e.text))return false;std::copy(url.begin(),url.end(),e.text);return m.push(e);};
        const auto setFilter=[&](bool on){Mail::Event e{};e.op=Mail::Op::setAdFilter;e.a=on;return m.push(e);};
        const auto readPixels=[&](std::array<std::uint32_t,4>& values){
            if(!m.tryFrame())return false;
            const bool size=m.frameWidth==640&&m.frameHeight==480;
            if(size){
                values={m.pixels[100*640+20]&0xffffffu,m.pixels[100*640+620]&0xffffffu,
                        m.pixels[380*640+20]&0xffffffu,m.pixels[240*640+320]&0xffffffu};
            }
            m.releaseFrame();return size;
        };
        const auto receipt=[&](std::uint32_t mode){
            std::array<std::uint32_t,4> v{};
            const bool ok=wait([&]{return readPixels(v)&&v==std::array<std::uint32_t,4>{0x008040,0x008040,0x008040,mode};});
            std::cout<<"ARMIX_SCRIPTLET_FIXTURE pixels early/redirect/child/late "<<std::hex<<v[0]<<" "<<v[1]<<" "<<v[2]<<" "<<v[3]<<std::dec<<" result="<<ok<<std::endl;
            return ok;
        };

        const std::string base="http://127.0.0.1:18764/scriptlet-smoke.html?";
        faultStage="scriptlet-profile-ready";
        if(!setFilter(true)||!wait([&]{return (Mail::load(m.ready)&Mail::adFilterEnabled)!=0;}))return finish(60);
        faultStage="scriptlet-first-inline-dynamic-redirect";
        if(!sendUrl(base+"on")||!receipt(0x028040))return finish(61);
        faultStage="scriptlet-same-origin";
        if(!sendUrl(base+"again")||!receipt(0x286c92))return finish(62);
        faultStage="scriptlet-cross-origin-hyperlink-not-prearmed";
        Mail::Event click{};click.op=Mail::Op::mouseDown;click.a=20;click.b=18;click.d=1;
        if(!m.push(click))return finish(63);click.op=Mail::Op::mouseUp;
        if(!m.push(click)||!receipt(0x544d91))return finish(63);
        faultStage="scriptlet-explicit-new-origin";
        const std::string base2="http://127.0.0.1:18765/scriptlet-smoke.html?";
        if(!sendUrl(base2+"second")||!receipt(0x405870))return finish(64);
        faultStage="scriptlet-disabled-next-document";
        if(!setFilter(false)||!sendUrl(base2+"off")||!receipt(0xd88318))return finish(65);
        const auto status=finish(0);
        if(!status)std::cout<<"CEF_SCRIPTLET_DOCUMENT_START_DYNAMIC_REDIRECT_PASS\n";
        return status;
    }
    wchar_t documentSmokeUrl[256]{};
    const auto documentSmokeLength=GetEnvironmentVariableW(L"ARMIX_DOCUMENT_SMOKE_URL",documentSmokeUrl,256);
    if(documentSmokeLength){
        std::wstring_view target(documentSmokeUrl);
        if(documentSmokeLength>=256||!target.starts_with(L"http://127.0.0.1:"))return finish(30);
        const auto navigate=[&](std::string_view suffix){
            Mail::Event nav{};nav.op=Mail::Op::navigate;
            if(target.size()+suffix.size()>=sizeof(nav.text))return false;
            std::size_t index=0;
            for(const auto ch:target){if(ch>127)return false;nav.text[index++]=static_cast<char>(ch);}
            for(const auto ch:suffix)nav.text[index++]=ch;
            return m.push(nav);
        };
        const auto filter=[&](bool enabled){
            Mail::Event event{};event.op=Mail::Op::setAdFilter;event.a=enabled?1:0;return m.push(event);
        };
        faultStage="document-loaded-filter-off";
        if(!navigate("")||!wait([&]{return color(640,480,0xc02b73);}))return finish(31);
        faultStage="same-document-filter-on";
        if(!filter(true)||!wait([&]{return color(640,480,0x20406a);}))return finish(32);
        faultStage="new-document-filter-on";
        if(!navigate("?second")||!wait([&]{return color(640,480,0x1f8060);}))return finish(33);
        faultStage="same-document-filter-off-again";
        if(!filter(false)||!wait([&]{return color(640,480,0xd88318);}))return finish(34);
        const auto status=finish(0);
        if(!status)std::cout<<"CEF_DOCUMENT_CSS_ON_NAVIGATE_OFF_PASS\\n";
        return status;
    }
#endif
    if(resumeFixture){
        // Optional exact-runtime diagnostic. The interval leaves at least
        // two seconds of real silence between the two user-initiated bursts.
        std::array<std::uint64_t,2> measured{},endpointWindows{};
        const auto baselineEndpointWindows=endpointProbe.toneWindows;
        for(std::size_t i=0;i<measured.size();++i){
            pulseSignalFrames=0;
            if(SUCCEEDED(endpointResult))endpointResult=endpointProbe.poll(false);
            endpointProbe.resetWindow();
            const auto startEndpointWindows=endpointProbe.toneWindows;
            Mail::Event click{};click.op=Mail::Op::mouseDown;
            click.a=320;click.b=240;click.d=1;click.modifiers=16;
            if(!m.push(click))return finish(20);
            click.op=Mail::Op::mouseUp;click.modifiers=0;
            if(!m.push(click))return finish(20);
            const auto clicked=GetTickCount64();
            if(!wait([&]{return GetTickCount64()-clicked>=4000;}))return finish(20);
            measured[i]=pulseSignalFrames;
            endpointWindows[i]=endpointProbe.toneWindows-startEndpointWindows;
        }
        constexpr std::uint64_t expected=48000;
        const bool complete=graphOk&&std::all_of(measured.begin(),measured.end(),[](auto n){
            return n>=expected*98/100&&n<=expected*102/100;
        });
        std::ofstream("browser-resume-pcm-receipt.json")
            <<"{\"expectedFrames\":"<<expected<<",\"firstSignalFrames\":"<<measured[0]
            <<",\"resumeSignalFrames\":"<<measured[1]<<",\"mixerPcmComplete\":"<<(complete?"true":"false")
            <<",\"directEndpointMeasured\":"<<(SUCCEEDED(endpointResult)?"true":"false")
            <<",\"endpointHresult\":"<<endpointResult
            <<",\"endpointBaselineToneWindows\":"<<baselineEndpointWindows
            <<",\"endpointFirstToneWindows\":"<<endpointWindows[0]
            <<",\"endpointResumeToneWindows\":"<<endpointWindows[1]<<"}\n";
        if(FAILED(endpointResult)||baselineEndpointWindows!=0){
            faultStage="resume-endpoint-inconclusive";return finish(21);
        }
        if(endpointWindows[0]!=0||endpointWindows[1]!=0){
            faultStage="resume-direct-endpoint-leak";return finish(22);
        }
        faultStage="resume-pcm-coverage";
        return finish(complete?0:20);
    }
    // Read actual CEF host zoom, not a host-side optimistic percentage.
    faultStage="zoom-readback";
    if(!wait([&]{return Mail::load(m.zoomPercent)==100;}))return finish(17);
    const auto zoom=[&](int direction,int expected){
        Mail::Event z{};z.op=Mail::Op::zoom;z.a=direction;
        return m.push(z)&&wait([&]{return Mail::load(m.zoomPercent)==expected;});
    };
    if(!zoom(1,110)||!zoom(-1,100)||!zoom(-1,90)||!zoom(0,100))return finish(17);
    faultStage="keyboard-once";
    if(!(Mail::load(m.ready)&Mail::nativeKeyProtocol))return finish(19);
    Mail::Event e{};e.op=Mail::Op::focus;e.a=1;if(!m.push(e))return finish(6);
    e={};e.op=Mail::Op::mouseDown;e.a=30;e.b=20;e.d=1;e.modifiers=16;if(!m.push(e))return finish(19);
    e.op=Mail::Op::mouseUp;e.modifiers=0;if(!m.push(e))return finish(19);
    const auto sendKey=[&](int vk,int text,int modifiers=0){
        using Phase=Mail::KeyPhase;
        const auto scan=int(MapVirtualKeyW(UINT(vk),MAPVK_VK_TO_VSC)<<16)|1;
        Mail::Event key{};key.op=Mail::Op::key;key.a=vk;key.b=scan;
        key.c=int(Phase::down);key.modifiers=modifiers;
        if(!m.push(key))return false;
        if(text){key.a=text;key.c=int(Phase::text);if(!m.push(key))return false;}
        key.a=vk;key.c=int(Phase::up);key.b=scan|0xc0000000u;return m.push(key);
    };
    // Repeated letters must remain, while one Backspace and a shifted
    // punctuation event must each apply exactly once in a real CEF input.
    if(!sendKey('O','o')||!sendKey('O','o')||!sendKey('K','k')||
       !sendKey('X','x')||!sendKey(VK_BACK,8)||!sendKey('1','!',2)||!sendKey(VK_ESCAPE,0)||
       !wait([&]{return color(640,480,0x5f2070)||color(640,480,0xd01010);})||
       !color(640,480,0x5f2070))return finish(19);
    faultStage="pointer-pcm";
    e={};e.op=Mail::Op::mouseDown;e.a=320;e.b=240;e.d=1;e.modifiers=16;if(!m.push(e))return finish(6);
    e.op=Mail::Op::mouseUp;e.modifiers=0;if(!m.push(e))return finish(6);
    if(!wait([&]{return color(640,480,0x008040)&&browserHeard&&ingress.transferredFrames()>0;}))return finish(7);
    const bool hasAdFilter=(Mail::load(m.ready)&Mail::adFilterProtocol)!=0;
#if defined(ARMIX_BROWSER_BRAVE_STANDARD)
    constexpr bool standardRequired=true;
    if(!hasAdFilter){faultStage="standard-runtime-no-filter-protocol";return finish(23);}
#else
    constexpr bool standardRequired=false;
#endif
    if(hasAdFilter){
        faultStage="ad-filter-toggle-live-pcm";
        const auto framesBefore=ingress.transferredFrames();
        if(Mail::load(m.ready)&(Mail::adFilterEnabled|Mail::adFilterPending))return finish(23);
        Mail::Event optIn{};optIn.op=Mail::Op::setAdFilter;optIn.a=1;
        browserHeard=false;
        if(!m.push(optIn)||!wait([&]{return (Mail::load(m.ready)&(Mail::adFilterEnabled|Mail::adPageScriptRegistered))==
            (Mail::adFilterEnabled|Mail::adPageScriptRegistered)&&
            ingress.transferredFrames()>framesBefore+4800&&browserHeard&&graphOk;}))return finish(23);
        optIn.a=0;
        if(!m.push(optIn)||!wait([&]{return (Mail::load(m.ready)&
            (Mail::adFilterEnabled|Mail::adFilterPending|Mail::adFilterFailed|Mail::adPageScriptRegistered))==0;}))return finish(23);
    }
    m.resize(800,500,1000);
    if(!wait([&]{return color(800,500,0x008040);}))return finish(8);
    faultStage="hidden-pcm";
    Mail::store(m.visible,0);
    const auto hiddenFrames=ingress.transferredFrames(),hiddenAt=GetTickCount64();
    browserHeard=false;
    // Verify producer progress and actual graph contribution while the viewport is hidden.
    if(!wait([&]{return GetTickCount64()-hiddenAt>=500&&
        ingress.transferredFrames()>hiddenFrames+4800&&browserHeard&&graphOk;}))return finish(18);
    if(Mail::load(m.ready)&Mail::mediaToggleProtocol){
        faultStage="hidden-media-ack-retention";
        // The data: fixture is intentionally ineligible for transport. The real
        // worker must return unavailable WITH the request token, while hidden
        // and after several ad-filter ticks. Do not relax the URL guard.
        Mail::Event transport{};transport.op=Mail::Op::toggleMedia;transport.a=41;
        constexpr auto expected=(LONG64(41)<<Mail::mediaTokenShift)|
            Mail::mediaStateBits(Mail::MediaState::unavailable);
        const auto matches=[&]{return
            (Mail::load(m.ready)&(Mail::mediaTokenMask|Mail::mediaStateMask))==expected;};
        if(!m.push(transport)||!wait(matches))return finish(24);
        const auto acknowledgedAt=GetTickCount64();
        if(!wait([&]{return GetTickCount64()-acknowledgedAt>=340;})||
            !matches()||Mail::load(m.visible)!=0||!graphOk)return finish(24);
    }
    const auto serial=Mail::load(m.frameSerial);Mail::store(m.visible,1);
    if(!wait([&]{return Mail::load(m.frameSerial)>serial&&color(800,500,0x008040);}))return finish(9);
    // Real broker UI-thread stall at actual monotonic watchdog expiry.
    faultStage="heartbeat";
    if(!wait([&]{return Mail::load(m.heartbeat)>0;}))return finish(12);
    if(SuspendThread(pi.hThread)==DWORD(-1))return finish(12);
    const auto beat=static_cast<ULONGLONG>(Mail::load(m.heartbeat));
    if(!wait([&]{return browserHeartbeatExpired(GetTickCount64(),beat);})||
       Mail::load(m.heartbeat)!=static_cast<LONG64>(beat)||
       browserHeartbeatExpired(beat+9999,beat)){
        ResumeThread(pi.hThread);return finish(12);
    }
    // Match host recovery: detach the source without waiting for the worker.
    ingress.requestDetach();
    render();if(!graphOk||!micOnly){ResumeThread(pi.hThread);return finish(14);}
    faultStage="terminate";
    if(!job.terminate()){
        terminationError=GetLastError();
        ResumeThread(pi.hThread);return finish(13);
    }
    // Job accounting and process signalling are independent observations.
    // Wait for BOTH, with a bounded deadline and uninterrupted graph pulls.
    faultStage="tree-and-broker-exit";
    const auto deadline=GetTickCount64()+5000;
    do{
        render();treeEmpty=job.empty();
        brokerWait=WaitForSingleObject(pi.hProcess,0);
        if(treeEmpty&&brokerWait==WAIT_OBJECT_0)break;
        Sleep(10);
    }while(GetTickCount64()<deadline);
    if(!treeEmpty||brokerWait!=WAIT_OBJECT_0)return finish(13);
    faultStage="ingress-retire";
    const auto reapDeadline=GetTickCount64()+5000;
    while(GetTickCount64()<reapDeadline&&!ingress.tryReap()){render();Sleep(10);}
    if(!ingress.tryReap())return finish(14);
    render();if(!graphOk||!micOnly)return finish(14);
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);job.close();
    // Restart with fresh IPC but same profile. Keep canonical graph alive.
    const auto un2=un+L".restart",pn2=pn+L".restart";
    BrowserViewportMapping ui2;BrowserPcmMapping pcm2;
    if(!ui2.create(un2.c_str())||!pcm2.create(pn2.c_str()))return 15;
    auto& m2=*ui2.get();diagnosticMail=&m2;faultStage="restart";
    m2.resize(640,480,1000);Mail::store(m2.visible,1);
    // CreateProcess may modify its input: construct a new command line.
    std::wstring cmd2=L"\""+exe.wstring()+L"\" --armix-ui-map="+un2+L" --armix-pcm-map="+pn2+
        L" --armix-parent-pid="+std::to_wstring(GetCurrentProcessId())+L" --armix-workspace-fixture"+
        L" --armix-profile=\""+profile.wstring()+L"\"";
    if(!job.launch(exe.c_str(),cmd2.data(),exe.parent_path().c_str(),pi))return 15;
    if(!ingress.attach(pn2.c_str(),pi.hProcess))return finish(15);
    if(!wait([&]{return Mail::load(m2.ready)&&Mail::load(m2.frameSerial)>0&&Mail::load(m2.heartbeat)>0;})){
        Mail::store(m2.closing,1);return finish(15);
    }
    faultStage="restart-pcm";
    browserHeard=false;
    e={};e.op=Mail::Op::focus;e.a=1;if(!m2.push(e))return finish(15);
    e={};e.op=Mail::Op::mouseDown;e.a=320;e.b=240;e.d=1;e.modifiers=16;if(!m2.push(e))return finish(15);
    e.op=Mail::Op::mouseUp;e.modifiers=0;if(!m2.push(e))return finish(15);
    if(!wait([&]{return browserHeard&&ingress.transferredFrames()>0;}))return finish(15);
    faultStage="restart-clean-exit";
    ingress.requestDetach(); // close follows the same immediate, nonblocking disconnect as the host
    render();if(!graphOk||!micOnly)return finish(19);
    Mail::store(m2.closing,1);
    const auto closeDeadline=GetTickCount64()+10000;
    while(GetTickCount64()<closeDeadline){
        render();if(WaitForSingleObject(pi.hProcess,0)==WAIT_OBJECT_0&&job.empty())break;Sleep(10);
    }
    if(WaitForSingleObject(pi.hProcess,0)!=WAIT_OBJECT_0||!job.empty())return finish(16);
    const auto retireDeadline=GetTickCount64()+5000;
    while(GetTickCount64()<retireDeadline&&!ingress.tryReap()){render();Sleep(10);}
    if(!ingress.tryReap())return finish(19);
    render();if(!graphOk||!micOnly)return finish(19);
    const auto code=finish(0);if(code||!graphOk)return code?code:16;
    std::ofstream("browser-workspace-receipt.json")<<"{\"pass\":true,\"actualCefFrame\":true,\"pointerInput\":true,\"keyboardTextExactlyOnce\":true,\"pcmCaptured\":true,\"resize\":true,\"hideShowSameProcess\":true,\"cleanExit\":true,\"jobLimits\":true,\"heartbeatStall\":true,\"forcedTreeExit\":true,\"micContinued\":true,\"sameProfileRestart\":true,\"zoomReadbackReset\":true,\"hiddenPcmContinued\":true,\"closeMicContinued\":true,\"closeTreeAndWorkerReaped\":true,\"adFilterTogglePreservedPcm\":"<<(hasAdFilter?"true":"false")<<",\"adFilterBraveStandardProfile\":"<<(standardRequired?"true":"false")<<"}\n";
    std::cout<<"CEF_WORKSPACE_FRAME_INPUT_PCM_RESIZE_HIDE_SHOW_PASS\n";return 0;
}
