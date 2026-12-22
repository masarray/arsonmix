// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32)
#include "BrowserBlockedRequests.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <new>
#include <string>

namespace armix::browser {
// Optional separate, versioned mapping: old v1 viewport/PCM ABI unchanged.
// One broker producer, one mixer UI reader. No waits, persistence, network
// messages or audio-channel work. A busy reader may omit a diagnostic only.
struct BrowserBlockedRequestsMailbox {
    static constexpr LONG64 signature=0x41524d4958534c31LL;
    alignas(8) volatile LONG64 magic{},dropped{};
    volatile LONG producer{},busy{};
    BrowserBlockedRequests data{};
    bool tryLock() noexcept {return InterlockedCompareExchange(&busy,1,0)==0;}
    void unlock() noexcept {InterlockedExchange(&busy,0);}
    bool available() noexcept{return InterlockedCompareExchange(&producer,0,0)!=0;}
    void publishProducer() noexcept{InterlockedExchange(&producer,1);}
    void record(std::string_view host,std::string_view url) noexcept{
        if(!tryLock()){InterlockedIncrement64(&dropped);return;}
        if(!data.record(host,url))InterlockedIncrement64(&dropped);
        unlock();
    }
    bool read(std::string_view host,BrowserBlockedRequests::Site& out,bool& incomplete)noexcept{
        if(!available()||!tryLock())return false;
        out=data.snapshot(host);
        incomplete=InterlockedCompareExchange64(&dropped,0,0)!=0;
        unlock();return true;
    }
};
class BrowserBlockedRequestsMapping {
public:
    BrowserBlockedRequestsMapping()=default;
    BrowserBlockedRequestsMapping(const BrowserBlockedRequestsMapping&)=delete;
    BrowserBlockedRequestsMapping& operator=(const BrowserBlockedRequestsMapping&)=delete;
    ~BrowserBlockedRequestsMapping(){close();}
    bool create(const wchar_t* viewportName){
        close();auto name=std::wstring(viewportName)+L".ShieldsLog.v1";
        handle_=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,
            static_cast<DWORD>(sizeof(BrowserBlockedRequestsMailbox)),name.c_str());
        if(!handle_||GetLastError()==ERROR_ALREADY_EXISTS||!map()){close();return false;}
        new(view_) BrowserBlockedRequestsMailbox{};
        InterlockedExchange64(&view_->magic,BrowserBlockedRequestsMailbox::signature);return true;
    }
    bool open(const wchar_t* viewportName){
        close();auto name=std::wstring(viewportName)+L".ShieldsLog.v1";
        handle_=OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,FALSE,name.c_str());
        if(!handle_||!map()||InterlockedCompareExchange64(&view_->magic,0,0)!=BrowserBlockedRequestsMailbox::signature){close();return false;}
        return true;
    }
    BrowserBlockedRequestsMailbox* get() const noexcept{return view_;}
    void close()noexcept{if(view_)UnmapViewOfFile(view_);if(handle_)CloseHandle(handle_);view_=nullptr;handle_=nullptr;}
private:
    bool map()noexcept{
        view_=static_cast<BrowserBlockedRequestsMailbox*>(MapViewOfFile(handle_,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(BrowserBlockedRequestsMailbox)));
        return view_!=nullptr;
    }
    HANDLE handle_{};BrowserBlockedRequestsMailbox* view_{};
};
}
#endif
