// SPDX-License-Identifier: AGPL-3.0-only
// Optional real Windows host smoke: cl /std:c++20 /EHsc /nologo this.cpp ole32.lib winmm.lib
// Run on a Windows 11 host with an enabled default WASAPI playback endpoint.
#include "../engine/device/WindowsApplicationAudioCapture.h"

#if defined(_WIN32)
#include <mmsystem.h>
#include <array>
#include <cmath>
#include <cwchar>
#include <iostream>
#include <numbers>
#include <string>

namespace {
using Capture=armix::device::WindowsApplicationAudioCapture;
constexpr unsigned frames=48000;
constexpr double targetFrequency=480,otherFrequency=960;
int playTone(double f) {
    WAVEFORMATEX format{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
    HWAVEOUT output{};
    if(waveOutOpen(&output,WAVE_MAPPER,&format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR)return 3;
    std::array<std::int16_t,frames*2> pcm{};
    for(unsigned i=0;i<frames;++i){
        const auto sample=std::sin(2*std::numbers::pi*f*i/48000);
        pcm[i*2]=static_cast<std::int16_t>(sample*6000.);
        pcm[i*2+1]=static_cast<std::int16_t>(sample*3000.);
    }
    WAVEHDR header{};
    header.lpData=reinterpret_cast<char*>(pcm.data());
    header.dwBufferLength=static_cast<DWORD>(sizeof(pcm));
    header.dwFlags=WHDR_BEGINLOOP|WHDR_ENDLOOP;
    header.dwLoops=12;
    const auto prepared=waveOutPrepareHeader(output,&header,sizeof(header));
    if(prepared!=MMSYSERR_NOERROR){waveOutClose(output);return 3;}
    const auto playing=waveOutWrite(output,&header,sizeof(header));
    if(playing==MMSYSERR_NOERROR)::Sleep(12000);
    waveOutReset(output);
    waveOutUnprepareHeader(output,&header,sizeof(header));
    waveOutClose(output);
    return playing==MMSYSERR_NOERROR?0:3;
}
struct Child {
    PROCESS_INFORMATION process{};
    explicit Child(bool target) {
        std::array<wchar_t,32768> exe{};
        const auto n=::GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
        if(n==0||n>=exe.size())return;
        auto args=L"\""+std::wstring(exe.data(),n)+L"\" --tone "+(target?L"480":L"960");
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        if(!::CreateProcessW(exe.data(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
            nullptr,nullptr,&startup,&process))process={};
    }
    ~Child() {
        if(!process.hProcess)return;
        ::TerminateProcess(process.hProcess,0); // own disposable audio test fixture only
        ::WaitForSingleObject(process.hProcess,2000);
        ::CloseHandle(process.hThread);
        ::CloseHandle(process.hProcess);
    }
};
struct Measurement {
    double targetCos[2]{},targetSin[2]{},otherCos{},otherSin{};
    unsigned n{};
    void push(const float* left,const float* right,int count) {
        for(int i=0;i<count&&n<frames*4;++i,++n){
            const auto a=2*std::numbers::pi*targetFrequency*n/48000.;
            const auto b=2*std::numbers::pi*otherFrequency*n/48000.;
            targetCos[0]+=left[i]*std::cos(a); targetSin[0]+=left[i]*std::sin(a);
            targetCos[1]+=right[i]*std::cos(a);targetSin[1]+=right[i]*std::sin(a);
            otherCos+=left[i]*std::cos(b);otherSin+=left[i]*std::sin(b);
        }
    }
};
}
int wmain(int argc,wchar_t** argv) {
    if(argc==3&&std::wstring(argv[1])==L"--tone")return playTone(std::wcstod(argv[2],nullptr));
    if(!Capture::supported()){
        std::cerr<<"This test requires Windows build 20348+ and WASAPI process loopback.\n";
        return 77;
    }
    // Hosted Windows runners are not guaranteed to have a render endpoint.
    // Still compile and link the real Windows path on those machines.
    if(waveOutGetNumDevs()==0){
        std::cerr<<"No Windows playback endpoint; process-isolation replay not run.\n";
        return 77;
    }
    Child target(true),unrelated(false);
    const auto creation=Capture::processCreationTime(target.process.dwProcessId);
    if(!target.process.hProcess||!unrelated.process.hProcess||creation==0)return 2;
    Measurement measured;
    Capture source;
    if(!source.start(target.process.dwProcessId,creation+1,[](const float*,const float*,int){}))return 2;
    for(int i=0;i<100&&!source.tryReap();++i)::Sleep(10);
    if(source.snapshot().state!=Capture::State::targetExited)return 2;
    if(!source.start(target.process.dwProcessId,creation,[&](const float* l,const float* r,int n){
        measured.push(l,r,n);
    }))return 2;
    ::Sleep(3500);
    const auto captureStatus=source.snapshot();
    source.requestStop();
    for(int i=0;i<400&&!source.tryReap();++i)::Sleep(10);
    const bool fixturesAlive=::WaitForSingleObject(target.process.hProcess,0)==WAIT_TIMEOUT&&
        ::WaitForSingleObject(unrelated.process.hProcess,0)==WAIT_TIMEOUT;
    if(!fixturesAlive){
        std::cerr<<"Both simultaneous render fixtures must remain active.\n";
        return 2;
    }
    if(captureStatus.state!=Capture::State::active||source.snapshot().state!=Capture::State::stopped){
        std::cerr<<"Activation/stream failed, HRESULT "<<std::hex<<captureStatus.hresult<<'\n';
        return 2;
    }
    const auto left=std::hypot(measured.targetCos[0],measured.targetSin[0]);
    const auto right=std::hypot(measured.targetCos[1],measured.targetSin[1]);
    const auto other=std::hypot(measured.otherCos,measured.otherSin);
    if(measured.n<48000||left<measured.n*.015||right<left*.35||right>left*.65||other>left*.08){
        std::cerr<<"Missing stereo target tone, or unrelated audio leaked. Frames="<<measured.n
                 <<" L="<<left<<" R="<<right<<" unrelated="<<other<<'\n';
        return 2;
    }
    std::cout<<"PASS process-only capture, channel separation, PID reuse, and async Stop\n";
}
#else
int main() {
    using Capture=armix::device::WindowsApplicationAudioCapture;
    Capture unsupported;
    return Capture::supported() || Capture::processCreationTime(1)!=0 ||
        unsupported.start(1,1,[](const float*,const float*,int){}) ||
        unsupported.snapshot().state!=Capture::State::idle ? 2 : 0;
}
#endif
