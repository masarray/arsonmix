// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>
#include <new>
#include <type_traits>

namespace armix::vst {
// CONTROL-only ownership. A fresh named mapping per generation; Windows
// Job kills descendants if the owning mixer exits (including a crash).
// No native OS operation is required by RuntimeFxHost::render.
template<class Shared>
class RuntimeFxProcessWin final {
    static_assert(std::is_trivially_destructible_v<Shared>);
    static_assert(sizeof(Shared)<0xffffffffu);
public:
    RuntimeFxProcessWin()=default;
    RuntimeFxProcessWin(const RuntimeFxProcessWin&)=delete;
    RuntimeFxProcessWin& operator=(const RuntimeFxProcessWin&)=delete;
    ~RuntimeFxProcessWin(){ close(); }
    Shared* shared() const noexcept {return view_;}
    HANDLE wakeHandle() const noexcept {return wake_;}
    bool create(const std::wstring& name,const std::wstring& wakeName={}) noexcept {
        if(mapping_||name.empty())return false;
        mapping_=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,
            static_cast<DWORD>(sizeof(Shared)),name.c_str());
        const auto error=GetLastError();
        if(!mapping_||error==ERROR_ALREADY_EXISTS){close();return false;}
        auto* view=MapViewOfFile(mapping_,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared));
        if(!view){close();return false;}
        view_=new(view) Shared{};
        // Optional notification: failure degrades to polling, not rejection.
        if(!wakeName.empty()){
            wake_=CreateEventW(nullptr,FALSE,FALSE,wakeName.c_str());
            if(wake_&&GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(wake_);wake_=nullptr;}
        }
        return true;
    }
    // Pass only fixed worker flags and validated nonce tokens, never a shell.
    bool launch(const std::wstring& executable,const std::wstring& arguments) {
        if(!view_||process_||job_||executable.empty())return false;
        auto command=L"\""+executable+L"\" "+arguments;
        job_=CreateJobObjectW(nullptr,nullptr);
        if(!job_)return false;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if(!SetInformationJobObject(job_,JobObjectExtendedLimitInformation,&limits,sizeof(limits))){
            CloseHandle(job_);job_=nullptr;return false;
        }
        STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
        if(!CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,FALSE,
                CREATE_SUSPENDED|CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)){
            CloseHandle(job_);job_=nullptr;return false;
        }
        process_=pi.hProcess;
        // No vendor code can execute before job assignment succeeds.
        const bool assigned=AssignProcessToJobObject(job_,process_)!=FALSE;
        const bool resumed=assigned&&ResumeThread(pi.hThread)!=static_cast<DWORD>(-1);
        CloseHandle(pi.hThread);
        if(!resumed){
            // Assignment can fail before the job owns the suspended
            // process. Terminate it explicitly, then release without wait.
            TerminateProcess(process_,77);closeWithoutWait();return false;
        }
        return true;
    }
    // CONTROL: initiate termination, never wait on a hung vendor process.
    // Keep process handle and parent mapping until observed exit/retirement.
    void requestTermination() noexcept {
        if(job_ && !TerminateJobObject(job_,77)){
            CloseHandle(job_);job_=nullptr; // kill-on-close remains armed
        }
    }
    bool running() const noexcept {
        return process_&&WaitForSingleObject(process_,0)==WAIT_TIMEOUT;
    }
    DWORD pid() const noexcept {return process_?GetProcessId(process_):0;}
    bool waitForExit(DWORD budgetMs) const noexcept {
        return !process_||WaitForSingleObject(process_,budgetMs)==WAIT_OBJECT_0;
    }
    // Does not invalidate the parent PCM mapping. The control owner may
    // stop a hung worker before the audio graph retires the old lease.
    bool stop() noexcept {
        if(job_){CloseHandle(job_);job_=nullptr;}
        if(!process_)return true;
        const bool ended=WaitForSingleObject(process_,2000)==WAIT_OBJECT_0;
        CloseHandle(process_);process_=nullptr;
        return ended;
    }
    // Final graph reader already retired; kernel retains the child's own
    // mapped view until job termination. Never wait for vendor teardown.
    void closeWithoutWait() noexcept {
        requestTermination();
        if(job_){CloseHandle(job_);job_=nullptr;}
        if(process_){CloseHandle(process_);process_=nullptr;}
        if(view_){UnmapViewOfFile(view_);view_=nullptr;}
        if(mapping_){CloseHandle(mapping_);mapping_=nullptr;}
        if(wake_){CloseHandle(wake_);wake_=nullptr;}
    }
    void close() noexcept {
        (void)stop();
        if(view_){UnmapViewOfFile(view_);view_=nullptr;}
        if(mapping_){CloseHandle(mapping_);mapping_=nullptr;}
        if(wake_){CloseHandle(wake_);wake_=nullptr;}
    }
    // Worker-only mapping owner. Mapping is initialized by the parent
    // before process launch; the child must never construct it again.
    class WorkerView final {
    public:
        explicit WorkerView(const std::wstring& name,const std::wstring& wakeName={}) noexcept {
            if(!wakeName.empty())wake_=OpenEventW(SYNCHRONIZE,FALSE,wakeName.c_str());
            auto handle=OpenFileMappingW(FILE_MAP_ALL_ACCESS,FALSE,name.c_str());
            if(handle){
                view_=static_cast<Shared*>(MapViewOfFile(handle,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
                CloseHandle(handle);
            }
        }
        WorkerView(const WorkerView&)=delete;
        WorkerView& operator=(const WorkerView&)=delete;
        ~WorkerView(){if(view_)UnmapViewOfFile(view_);if(wake_)CloseHandle(wake_);}
        Shared* get() const noexcept {return view_;}
        HANDLE wakeHandle() const noexcept {return wake_;}
    private:
        Shared* view_=nullptr;
        HANDLE wake_=nullptr;
    };
private:
    HANDLE mapping_=nullptr,job_=nullptr,process_=nullptr,wake_=nullptr;
    Shared* view_=nullptr;
};
} // namespace armix::vst
#endif
