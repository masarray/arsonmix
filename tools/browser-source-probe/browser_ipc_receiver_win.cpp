// SPDX-License-Identifier: AGPL-3.0-only
// Actual separate-process receiver. Uses no JUCE, device or mixer graph;
// this qualifies the transport boundary, not an integrated FIELD.
#include "../../engine/browser/BrowserPcmMailboxWin.h"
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
    armix::browser::BrowserPcmSource source;
    if(!source.prepare(44100,441))return 5;
    armix::browser_probe::StereoProbe meter(44100);
    meter.start(2,44100);
    std::wstring cmd=L"\""+std::wstring(argv[1])+L"\" --enable-logging --armix-pcm-map="+name;
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(argv[1],cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))return 6;
    CloseHandle(pi.hThread);
    using namespace std::chrono;
    auto next=steady_clock::now();
    const auto deadline=next+seconds(40);
    LONG64 observed=0;
    std::uint64_t transferred=0;
    std::array<float,441> l{},r{};
    const float* pcm[]={l.data(),r.data()};
    bool timedOut=false;
    // Simulated primary clock; all IPC work is bounded and nonblocking.
    while(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT){
        transferred+=map.get()->pump(source,observed);
        source.pull(l.data(),r.data(),441);
        meter.packet(pcm,441);
        if(steady_clock::now()>=deadline){timedOut=true;TerminateProcess(pi.hProcess,7);break;}
        next+=milliseconds(10);
        std::this_thread::sleep_until(next);
    }
    DWORD code=1;
    if(!timedOut)GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hProcess);
    source.stop(); // process exit invalidates generation regardless of callback
    source.pull(l.data(),r.data(),441);
    const bool silent=std::all_of(l.begin(),l.end(),[](float v){return v==0.f;})&&
                      std::all_of(r.begin(),r.end(),[](float v){return v==0.f;});
    const auto dropped=armix::browser::BrowserPcmMailbox::load(map.get()->dropped);
    const auto status=source.status();
    const bool pass=!timedOut&&code==0&&meter.pass()&&silent&&dropped==0&&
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
