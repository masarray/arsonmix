// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#include "BrowserPcmMailboxWin.h"
#include "BrowserCommitBudget.h"
namespace armix::browser {
// A private job owns only the browser tree. Assign before any CEF code runs;
// no breakaway, no UI restrictions, compatible with nested sandbox jobs.
// Memory is a process-tree commit budget, not a working-set trim.
class BrowserProcessJob final {
public:
    BrowserProcessJob()=default;
    BrowserProcessJob(const BrowserProcessJob&)=delete;
    BrowserProcessJob& operator=(const BrowserProcessJob&)=delete;
    ~BrowserProcessJob(){close();}
    bool launch(const wchar_t* exe,wchar_t* command,const wchar_t* directory,
                PROCESS_INFORMATION& pi)noexcept{
        if(job_)return false;
        pi={};
        job_=CreateJobObjectW(nullptr,nullptr);
        if(!job_)return false;
        MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
        const bool memoryKnown=GlobalMemoryStatusEx(&memory)!=FALSE;
        const auto budget=browserCommitBudget(memoryKnown,memory.ullTotalPhys,memory.ullAvailPhys,memory.ullAvailPageFile);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|
            JOB_OBJECT_LIMIT_JOB_MEMORY;
        limits.JobMemoryLimit=static_cast<SIZE_T>(budget);
        if(!SetInformationJobObject(job_,JobObjectExtendedLimitInformation,&limits,sizeof(limits))){
            close();return false;
        }
        STARTUPINFOW si{};si.cb=sizeof(si);
        if(!CreateProcessW(exe,command,nullptr,nullptr,FALSE,
            CREATE_SUSPENDED|CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS,nullptr,directory,&si,&pi)){
            close();return false;
        }
        if(!AssignProcessToJobObject(job_,pi.hProcess)||ResumeThread(pi.hThread)==DWORD(-1)){
            TerminateProcess(pi.hProcess,1);CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
            pi={};close();return false;
        }
        return true;
    }
    bool terminate()noexcept{return job_&&TerminateJobObject(job_,1)!=FALSE;}
    // One fault-time snapshot only; no polling or change to the memory budget.
    bool memoryReceipt(std::uint64_t& peak,std::uint64_t& limit)const noexcept{
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        if(!job_||!QueryInformationJobObject(job_,JobObjectExtendedLimitInformation,
             &info,sizeof(info),nullptr))return false;
        peak=static_cast<std::uint64_t>(info.PeakJobMemoryUsed);
        limit=static_cast<std::uint64_t>(info.JobMemoryLimit);
        return true;
    }
    bool empty()const noexcept{
        if(!job_)return true;
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION accounting{};
        return QueryInformationJobObject(job_,JobObjectBasicAccountingInformation,
            &accounting,sizeof(accounting),nullptr)&&accounting.ActiveProcesses==0;
    }
    bool limitsActive()const noexcept{
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        return job_&&QueryInformationJobObject(job_,JobObjectExtendedLimitInformation,
            &limits,sizeof(limits),nullptr)&&
            (limits.BasicLimitInformation.LimitFlags&JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE)&&
            (limits.BasicLimitInformation.LimitFlags&JOB_OBJECT_LIMIT_JOB_MEMORY)&&limits.JobMemoryLimit>0;
    }
    void close()noexcept{if(job_)CloseHandle(job_);job_=nullptr;}
private:
    HANDLE job_{};
};
// GetTickCount64 is a shared monotonic system clock. No frame/audio traffic
// is required: an idle or hidden browser is still healthy.
inline bool browserHeartbeatExpired(ULONGLONG now,ULONGLONG beat)noexcept{
    return beat!=0&&now>=beat&&now-beat>=10000;
}
}
#endif
