// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "BrowserSourceIdentity.h"
#if defined(_WIN32)
#include "BrowserPcmMailboxWin.h"
#include "BrowserAudioFirstPolicy.h"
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
            mailboxDropped_=maxPumpGapUs_=0;
            mmcssRegistered_=precisionTimer_=continuityMetadata_=notificationActive_=false;
            capturePriority_=0;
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
    // CONTROL observes actual admitted PCM without taking the receiver mutex.
    // A muted/closed presentation must never manufacture a new route intent.
    bool presentationAudioActive()const noexcept {
        return connected_.load(std::memory_order_acquire)&&
            !(presentation_.load(std::memory_order_acquire)&1u);
    }
    struct Diagnostic {
        device::AdaptiveClockBridge::Status fifo;
        std::uint64_t transferred=0,ipcDropped=0,maxPumpGapUs=0;
        double targetMs=0.;
        bool attached=false,prepared=false,presentationMuted=false,mmcss=false,precisionTimer=false;
        BrowserPcmSource::Continuity continuity{};
        bool continuityMetadata=false,notificationActive=false;
        LONG64 capturePriority=0;
    };
    // One-click diagnostic only. Does not wait on or sample the primary callback.
    Diagnostic diagnostic(){
        std::lock_guard lock(producer_);
        return {source_.status(),transferred_.load(std::memory_order_relaxed),mailboxDropped_,
            maxPumpGapUs_,source_.targetMs(),connected_.load(std::memory_order_acquire),
            ready_,bool(presentation_.load(std::memory_order_acquire)&1u),mmcssRegistered_,precisionTimer_,
            source_.continuityStatus(),continuityMetadata_,notificationActive_,capturePriority_};
    }
    device::AdaptiveClockBridge::Status status(){
        std::lock_guard lock(producer_);
        return source_.status();
    }
private:
    // Best-effort MMCSS scheduling for the bounded IPC receiver, separate from CEF,
    // the mixer callback, or the UI. No process-wide timer/priority change.
    struct ReceiverSchedule {
        using Enter=HANDLE(WINAPI*)(LPCWSTR,LPDWORD);
        using Leave=BOOL(WINAPI*)(HANDLE);
        HMODULE avrt=LoadLibraryExW(L"avrt.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        HANDLE task=nullptr,timer=nullptr;
        Leave leave=nullptr;
        ReceiverSchedule() noexcept {
            if(avrt){
                const auto enter=reinterpret_cast<Enter>(GetProcAddress(avrt,"AvSetMmThreadCharacteristicsW"));
                leave=reinterpret_cast<Leave>(GetProcAddress(avrt,"AvRevertMmThreadCharacteristics"));
                DWORD index=0;
                if(enter&&leave)task=enter(L"Audio",&index);
            }
            // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION (Windows 10 1803+).
            // Older/limited systems use the existing bounded wait fallback.
            constexpr DWORD highResolution=0x00000002;
            timer=CreateWaitableTimerExW(nullptr,nullptr,highResolution,TIMER_MODIFY_STATE|SYNCHRONIZE);
        }
        ~ReceiverSchedule(){
            if(timer)CloseHandle(timer);
            if(task&&leave)(void)leave(task);
            if(avrt)FreeLibrary(avrt);
        }
        bool wait(HANDLE process,HANDLE packetReady,bool playing,bool backlog)noexcept {
            // Event notification is a hint only, with a bounded watchdog.
            // Backpressure retains the head and needs the short timer to
            // retry when the render consumer releases space.
            if(packetReady&&!backlog){
                const HANDLE wake[]{process,packetReady};
                const auto waited=WaitForMultipleObjects(2,wake,FALSE,playing?20:15);
                if(waited==WAIT_OBJECT_0)return false;
                if(waited==WAIT_OBJECT_0+1||waited==WAIT_TIMEOUT)return true;
            }
            // An idle page needs no high-frequency timer wakes.
            if(!playing)return WaitForSingleObject(process,15)==WAIT_TIMEOUT;
            if(timer){
                LARGE_INTEGER due{};due.QuadPart=-50'000; // 5 ms, relative
                if(SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)){
                    const HANDLE wake[]{process,timer};
                    const auto waited=WaitForMultipleObjects(2,wake,FALSE,20);
                    if(waited==WAIT_OBJECT_0)return false;
                    if(waited==WAIT_OBJECT_0+1||waited==WAIT_TIMEOUT)return true;
                }
                CloseHandle(timer);timer=nullptr; // ordinary fallback for this attachment
            }
            return WaitForSingleObject(process,5)==WAIT_TIMEOUT;
        }
    };
    void receive(std::stop_token token)noexcept {
        ReceiverSchedule schedule;
        BrowserRenderPressure renderPressure;
        auto* mailbox=mapping_.get();
        using Clock=std::chrono::steady_clock;
        auto lastPump=Clock::time_point{};
        {
            std::lock_guard lock(producer_);
            mmcssRegistered_=schedule.task!=nullptr;
            precisionTimer_=schedule.timer!=nullptr;
        }
        unsigned observedPresentation=preparedPresentation_.load(std::memory_order_relaxed);
        while(!token.stop_requested()&&WaitForSingleObject(process_,0)==WAIT_TIMEOUT){
            bool playing=false,backlog=false;
            HANDLE packetReady=nullptr;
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
                    renderPressure.reset();
                }
                // Measure actual time between pumps on this worker, not
                // process CPU and not an ASIO driver xrun count.
                precisionTimer_=schedule.timer!=nullptr;
                mailboxDropped_=static_cast<std::uint64_t>(BrowserPcmMailbox::load(mailbox->dropped));
                continuityMetadata_=BrowserPcmMailbox::load(mailbox->continuityMagic)==BrowserPcmMailbox::continuitySignature;
                notificationActive_=mapping_.readyEvent()!=nullptr&&BrowserPcmMailbox::load(mailbox->notificationMagic)==BrowserPcmMailbox::notificationSignature;
                capturePriority_=BrowserPcmMailbox::load(mailbox->capturePriority);
                if(ready_&&!(state&1u)){
                    playing=(BrowserPcmMailbox::load(mailbox->stream)&1)!=0;
                    if(playing){
                        const auto now=Clock::now();
                        if(lastPump!=Clock::time_point{}){
                            const auto gap=std::chrono::duration_cast<std::chrono::microseconds>(now-lastPump).count();
                            maxPumpGapUs_=(std::max)(maxPumpGapUs_,static_cast<std::uint64_t>(gap));
                        }
                        lastPump=now;
                    }else lastPump={};
                    transferred_.fetch_add(mailbox->pump(source_,observed_),std::memory_order_relaxed);
                    backlog=BrowserPcmMailbox::load(mailbox->write)>BrowserPcmMailbox::load(mailbox->read);
                    // A receiver scheduling gap may starve Browser without
                    // losing a mailbox packet. Inform the existing visual
                    // governor from this worker, not the audio callback.
                    const auto active=playing&&observed_==BrowserPcmMailbox::load(mailbox->stream);
                    if(renderPressure.observe(static_cast<std::uint64_t>(observed_),
                            source_.status().underflowFrames,active))
                        mailbox->markPressure(GetTickCount64());
                    if(notificationActive_)packetReady=mapping_.readyEvent();
                }else lastPump={};
            }
            if(!schedule.wait(process_,packetReady,playing,backlog))break;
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
    bool mmcssRegistered_=false,precisionTimer_=false,continuityMetadata_=false,notificationActive_=false; // protected by producer_
    LONG64 capturePriority_=0;
    std::uint64_t mailboxDropped_=0,maxPumpGapUs_=0;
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
