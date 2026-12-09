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
    bool pull(float* l,float* r,int frames)noexcept {
        if(!connected_.load(std::memory_order_acquire))return false;
        source_.pull(l,r,frames);
        return connected_.load(std::memory_order_acquire);
    }
    std::uint64_t transferredFrames()const noexcept{return transferred_.load(std::memory_order_relaxed);}
    device::AdaptiveClockBridge::Status status(){
        std::lock_guard lock(producer_);
        return source_.status();
    }
private:
    void receive(std::stop_token token)noexcept {
        auto* mailbox=mapping_.get();
        while(!token.stop_requested()&&WaitForSingleObject(process_,0)==WAIT_TIMEOUT){
            {
                std::lock_guard lock(producer_);
                if(flush_||!ready_){
                    mailbox->discardQueued();observed_=0;flush_=false;
                }
                if(ready_)transferred_.fetch_add(mailbox->pump(source_,observed_),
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
