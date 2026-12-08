// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/browser/BrowserViewportMailboxWin.h"
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
using namespace armix::browser;
using Mail=BrowserViewportMailbox;
int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 1;
    GUID id{};if(FAILED(CoCreateGuid(&id)))return 2;
    wchar_t tag[40]{};if(!StringFromGUID2(id,tag,40))return 2;
    auto name=[&](const wchar_t* kind){return std::wstring(L"Local\\ArSonMix.Workspace.")+kind+tag;};
    auto un=name(L"view"),pn=name(L"pcm");
    BrowserViewportMapping ui;BrowserPcmMapping pcm;
    if(!ui.create(un.c_str())||!pcm.create(pn.c_str()))return 3;
    auto& m=*ui.get();auto& p=*pcm.get();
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
        L" --armix-parent-pid="+std::to_wstring(GetCurrentProcessId())+L" --armix-workspace-fixture";
    const auto log=std::filesystem::absolute("browser-workspace-cef.log");
    const auto profile=std::filesystem::temp_directory_path()/(std::wstring(L"ArSonMix.Workspace.")+tag);
    cmd+=L" --enable-logging --armix-log-file=\""+log.wstring()+L"\" --armix-profile=\""+profile.wstring()+L"\"";
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,exe.parent_path().c_str(),&si,&pi))return 4;
    CloseHandle(pi.hThread);
    auto finish=[&](int code){
        DWORD before=0;GetExitCodeProcess(pi.hProcess,&before);
        const auto ready=Mail::load(m.ready),serial=Mail::load(m.frameSerial),stage=Mail::load(m.startupStage);
        int width=0,height=0;
        if(m.tryFrame()){width=m.frameWidth;height=m.frameHeight;m.releaseFrame();}
        Mail::store(m.closing,1);
        if(WaitForSingleObject(pi.hProcess,10000)!=WAIT_OBJECT_0){TerminateProcess(pi.hProcess,1);if(!code)code=90;}
        DWORD exit=0;GetExitCodeProcess(pi.hProcess,&exit);CloseHandle(pi.hProcess);
        std::error_code ignored;std::filesystem::remove_all(profile,ignored);
        const int result=code?code:(exit?91:0);
        if(result){
            std::ofstream report("browser-workspace-failure.json");
            report<<"{\"smokeExit\":"<<result<<",\"brokerExitBeforeClose\":"<<before
                <<",\"brokerExitAfterClose\":"<<exit<<",\"startupStage\":"<<stage<<",\"ready\":"<<ready
                <<",\"frameSerial\":"<<serial<<",\"width\":"<<width<<",\"height\":"<<height<<"}\n";
        }
        return result;
    };
    auto wait=[&](auto predicate){
        const auto until=GetTickCount64()+20000;
        while(GetTickCount64()<until&&WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT){
            if(predicate())return true;
            Sleep(15);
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
    Mail::Event e{};e.op=Mail::Op::focus;e.a=1;if(!m.push(e))return finish(6);
    e={};e.op=Mail::Op::mouseDown;e.a=320;e.b=240;e.d=1;e.modifiers=16;if(!m.push(e))return finish(6);
    e.op=Mail::Op::mouseUp;e.modifiers=0;if(!m.push(e))return finish(6);
    if(!wait([&]{return color(640,480,0x008040)&&BrowserPcmMailbox::load(p.write)>0;}))return finish(7);
    p.discardQueued();m.resize(800,500,1000);
    if(!wait([&]{p.discardQueued();return color(800,500,0x008040);}))return finish(8);
    Mail::store(m.visible,0);Sleep(150);const auto serial=Mail::load(m.frameSerial);Mail::store(m.visible,1);
    if(!wait([&]{p.discardQueued();return Mail::load(m.frameSerial)>serial&&color(800,500,0x008040);}))return finish(9);
    const auto code=finish(0);if(code)return code;
    std::ofstream("browser-workspace-receipt.json")<<"{\"pass\":true,\"actualCefFrame\":true,\"pointerInput\":true,\"pcmCaptured\":true,\"resize\":true,\"hideShowSameProcess\":true,\"cleanExit\":true}\n";
    std::cout<<"CEF_WORKSPACE_FRAME_INPUT_PCM_RESIZE_HIDE_SHOW_PASS\n";return 0;
}
