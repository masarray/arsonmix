// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "BrowserSourceIdentity.h"
#if defined(_WIN32)
#include "BrowserPcmMailboxWin.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#endif

namespace armix::browser {
// One primary render consumer. Device start/stop run between callbacks;
// only the worker and control lifecycle share the mutex. The audio callback
// reads a stable source object, never performs IPC or waits on the producer.
class BrowserEngineIngress final {
public:
#if defined(_WIN32)
    BrowserEngineIngress()=default;
    BrowserEngineIngress(const BrowserEngineIngress&)=delete;
    BrowserEngineIngress& operator=(const BrowserEngineIngress&)=delete;
    ~BrowserEngineIngress(){detach();}
    // CONTROL, after parent creates a fresh mapping and launches its broker.
    // Duplicate only the process wait right; the host retains original handle.
    bool attach(const wchar_t* mappingName,HANDLE browserProcess) {
        // A control caller never waits for a live previous worker.
        if(!tryReap())return false;
        if(!browserProcess||!mapping_.open(mappingName))return false;
        if(!DuplicateHandle(GetCurrentProcess(),browserProcess,GetCurrentProcess(),
                            &process_,SYNCHRONIZE,FALSE,0)){
            mapping_.close();return false;
        }
        {
            std::lock_guard lock(producer_);
            observed_=0;
            transferred_.store(0,std::memory_order_relaxed);
        }
        finished_.store(false,std::memory_order_relaxed);
        connected_.store(true,std::memory_order_release);
        try{
            worker_=std::jthread([this](std::stop_token token){receive(token);});
        }catch(...){finished_.store(true,std::memory_order_release);detach();return false;}
        return true;
    }
    // GUI stop/recovery: immediate render disconnection, no mutex or join.
    void requestDetach()noexcept {
        connected_.store(false,std::memory_order_release);
        if(worker_.joinable())worker_.request_stop();
    }
    // CONTROL only: mappings and duplicated handle stay owned until the
    // worker has finished all accesses. Join only a completed worker.
    bool tryReap()noexcept {
        if(worker_.joinable()){
            if(!finished_.load(std::memory_order_acquire))return false;
            worker_.join();
        }
        if(process_)CloseHandle(process_);
        process_=nullptr;mapping_.close();return true;
    }
    // Destruction / standalone test teardown only, never browser UI stop.
    void detach()noexcept {
        requestDetach();
        if(worker_.joinable())worker_.join();
        (void)tryReap();
    }
    // Both device callbacks quiescent; exclude the capture worker only.
    bool prepareDevice(double rate,int period) {
        std::lock_guard lock(producer_);
        ready_=source_.prepare(rate,period);
        observed_=0;
        flush_=true;
        return ready_;
    }
    void deviceStopped()noexcept {
        std::lock_guard lock(producer_);
        ready_=false;source_.stop();observed_=0;flush_=true;
    }
    // Control-thread only. Retain the broker/page and revoke only this
    // Browser source; the render callback never waits for the worker.
    void setPresentationMuted(bool muted)noexcept {
        const auto state=presentation_.load(std::memory_order_relaxed);
        if(bool(state&1u)!=muted)presentation_.store(state+1u,std::memory_order_release);
    }
    bool pull(float* l,float* r,int frames)noexcept {
        const auto state=presentation_.load(std::memory_order_acquire);
        if((state&1u)||state!=preparedPresentation_.load(std::memory_order_acquire)||
           !connected_.load(std::memory_order_acquire))return false;
        source_.pull(l,r,frames);
        if(state==presentation_.load(std::memory_order_acquire)&&connected_.load(std::memory_order_acquire))return true;
        if(l&&r&&frames>0){std::fill_n(l,frames,0.f);std::fill_n(r,frames,0.f);}
        return false;
    }
    std::uint64_t transferredFrames()const noexcept{return transferred_.load(std::memory_order_relaxed);}
    device::AdaptiveClockBridge::Status status(){
        std::lock_guard lock(producer_);
        return source_.status();
    }
private:
    void receive(std::stop_token token)noexcept {
        auto* mailbox=mapping_.get();
        unsigned observedPresentation=preparedPresentation_.load(std::memory_order_relaxed);
        while(!token.stop_requested()&&WaitForSingleObject(process_,0)==WAIT_TIMEOUT){
            {
                std::lock_guard lock(producer_);
                const auto state=presentation_.load(std::memory_order_acquire);
                if(state!=observedPresentation){
                    source_.stop();mailbox->discardQueued();observed_=0;
                    observedPresentation=state;
                    preparedPresentation_.store(state,std::memory_order_release);
                }
                if(flush_||!ready_||(state&1u)){
                    mailbox->discardQueued();observed_=0;flush_=false;
                }
                if(ready_&&!(state&1u))transferred_.fetch_add(mailbox->pump(source_,observed_),
                                                  std::memory_order_relaxed);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        {
            std::lock_guard lock(producer_);
            source_.stop();
        }
        connected_.store(false,std::memory_order_release);
        finished_.store(true,std::memory_order_release);
    }
    BrowserPcmSource source_;
    BrowserPcmMapping mapping_;
    std::mutex producer_; // worker/control only
    HANDLE process_=nullptr;
    LONG64 observed_=0;
    bool ready_=false,flush_=false;
    std::atomic<unsigned> presentation_{0},preparedPresentation_{0};
    std::atomic<bool> connected_{false},finished_{true};
    std::atomic<std::uint64_t> transferred_{0};
    std::jthread worker_;
#else
    bool prepareDevice(double,int) noexcept{return false;}
    void deviceStopped() noexcept{}
    bool pull(float*,float*,int) noexcept{return false;}
#endif
};
}
