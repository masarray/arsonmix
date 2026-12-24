// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "RecordingFileSink.h"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace armix::editor {
enum class CaptureIntent{stopped,record,paused};
enum class CapturePhase{ready,starting,waiting,recording,paused,finalizing,error};
struct RecorderSnapshot{
    std::uint64_t revision{},session{},framesWritten{},discardedFrames{};
    CaptureIntent desired{CaptureIntent::stopped};
    CapturePhase phase{CapturePhase::ready};
    unsigned rate{};
    double seconds{};
    std::filesystem::path directory;
    std::vector<SealedTake> sealed;
    std::shared_ptr<const ProgressivePeaks<1024>::View> liveWave;
    StereoPeak recentPeak;
    std::string error;
};
// Lightweight control projection: no paths, file receipts or waveform copies.
struct RecorderControlState{
    std::uint64_t session{},seconds{};
    CaptureIntent desired{CaptureIntent::stopped};
    CapturePhase phase{CapturePhase::ready};
};
 // Owns the recorder thread and stable ingress for the application lifetime.
// Only the callback reads/writes ingress producer APIs. All commands and
// snapshot copies are non-RT; the writer never calls mixer/GUI/device APIs.
class RecorderService final{
public:
    RecorderService():worker_([this]{run();}){}
    ~RecorderService(){
        {
            std::lock_guard lock(mutex_);
            shutdown_=true;command_.mode=CaptureIntent::stopped;
            ++command_.revision;ingress_.close();
        }
        wake_.notify_one();
        if(worker_.joinable())worker_.join();
    }
    RecorderService(const RecorderService&)=delete;
    RecorderService& operator=(const RecorderService&)=delete;
    std::uint64_t record(std::filesystem::path root){
        std::uint64_t session{};
        {
            std::lock_guard lock(mutex_);
            if(shutdown_||command_.mode==CaptureIntent::record)return 0;
            if(command_.mode==CaptureIntent::stopped){
                ++command_.session;command_.root=std::move(root);
            }
            command_.mode=CaptureIntent::record;++command_.revision;session=command_.session;
        }
        wake_.notify_one();
        return session;
    }
    void pause(){
        {
            std::lock_guard lock(mutex_);
            if(command_.mode!=CaptureIntent::record)return;
            command_.mode=CaptureIntent::paused;++command_.revision;ingress_.close();
        }
        wake_.notify_one();
    }
    void stop(){
        {
            std::lock_guard lock(mutex_);
            if(command_.mode==CaptureIntent::stopped)return;
            command_.mode=CaptureIntent::stopped;++command_.revision;ingress_.close();
        }
        wake_.notify_one();
    }
    RecorderSnapshot snapshot()const{
        std::lock_guard lock(mutex_);
        auto s=published_;s.desired=command_.mode;return s;
    }
    RecorderControlState controlState()const{
        std::lock_guard lock(mutex_);
        const bool current=published_.session==command_.session;
        return {command_.session,current?static_cast<std::uint64_t>(published_.seconds):0,command_.mode,
                current?published_.phase:CapturePhase::starting};
    }
    // Independent delivery queue: a new REC status cannot erase a sealed
    // take before the application owner imports it. Files remain on disk.
    std::vector<SealedTake> takeCompleted(){
        std::lock_guard lock(mutex_);
        std::vector<SealedTake> out;out.swap(completed_);return out;
    }
    // Primary admitted audio callback only; no mutex, wake, I/O or allocation.
    std::uint64_t ticket()const noexcept{return ingress_.requested();}
    bool publish(std::uint64_t ticket,std::uint64_t epoch,unsigned rate,
                 const float* l,const float* r,unsigned frames)noexcept{
        return ingress_.push(ticket,epoch,rate,l,r,frames);
    }
    void unavailable(std::uint64_t ticket)noexcept{ingress_.noteUnavailable(ticket);}
private:
    using Clock=std::chrono::steady_clock;
    struct Command{
        CaptureIntent mode{CaptureIntent::stopped};
        std::uint64_t session{},revision{};
        std::filesystem::path root;
    };
    struct Current{
        std::unique_ptr<RecordingFileSink> sink;
        std::uint64_t session{},ticket{},discarded{};
        std::string error;
        Clock::time_point lastPcm{};
    };
    void failCurrent(Current& c,const std::string& message){
        if(c.error.empty())c.error=message;
        std::lock_guard lock(mutex_);
        ingress_.close();
        // Do not cancel a newer explicit Record following Stop.
        if(command_.session==c.session){
            command_.mode=CaptureIntent::stopped;++command_.revision;
        }
    }
    void update(const Current& c,CapturePhase phase){
        RecorderSnapshot s;s.session=c.session;s.phase=phase;s.error=c.error;
        s.discardedFrames=c.discarded;
        if(c.sink){
            s.directory=c.sink->directory();s.sealed=c.sink->sealed();s.rate=c.sink->activeRate();
            for(const auto& part:s.sealed){
                s.framesWritten+=part.frames;
                s.seconds+=double(part.frames)/part.rate;
            }
            if(s.rate){s.framesWritten+=c.sink->activeFrames();s.seconds+=double(c.sink->activeFrames())/s.rate;
                s.liveWave=std::make_shared<const ProgressivePeaks<1024>::View>(c.sink->peaks().snapshot());
                if(phase==CapturePhase::recording)s.recentPeak=c.sink->recentPeak();
            }
        }
        std::lock_guard lock(mutex_);
        s.revision=published_.revision+1;s.desired=command_.mode;
        published_=std::move(s);
    }
    void drain(Current& c){
        // Finite worker quantum; poll frequently, retain FIFO priority.
        for(unsigned i=0;i<64;++i){
            const auto* b=ingress_.front();if(!b)break;
            if(c.sink->failed())c.discarded+=b->frames;
            else if(!c.sink->append(*b)){
                c.discarded+=b->frames;failCurrent(c,c.sink->error());
            }else c.lastPcm=Clock::now();
            ingress_.consume();
        }
        if(c.ticket&&ingress_.failedTicket()==c.ticket)
            failCurrent(c,"Recording interrupted: capture FIFO exhausted. Accepted prefix retained.");
    }
    void run(){
        Current c;std::uint64_t nextTicket=0;
        auto lastStatus=Clock::time_point{};
        CapturePhase lastPhase=CapturePhase::ready;
        for(;;){
            Command cmd;bool quit;
            {
                std::lock_guard lock(mutex_);cmd=command_;quit=shutdown_;
            }
            if(!c.sink){
                if(quit)return;
                if(cmd.mode==CaptureIntent::stopped){
                    // An explicit Start cancelled before the writer picked
                    // it up still settles the exact session without a file.
                    if(controlState().phase==CapturePhase::starting){
                        Current idle;idle.session=cmd.session;update(idle,CapturePhase::ready);
                    }
                    std::unique_lock lock(mutex_);
                    wake_.wait(lock,[&]{return shutdown_||command_.revision!=cmd.revision;});
                    continue;
                }
                c=Current{};c.session=cmd.session;
                c.sink=std::make_unique<RecordingFileSink>();
                update(c,CapturePhase::starting);
                if(!c.sink->begin(cmd.root,c.session)){
                    failCurrent(c,c.sink->error());update(c,CapturePhase::error);c.sink.reset();continue;
                }
                lastPhase=CapturePhase::starting;
            }
            drain(c);
            {
                std::lock_guard lock(mutex_);cmd=command_;quit=shutdown_;
            }
            const bool ending=quit||cmd.session!=c.session||cmd.mode==CaptureIntent::stopped;
            CapturePhase phase=CapturePhase::waiting;
            if(ending){
                ingress_.close();phase=CapturePhase::finalizing;
                if(ingress_.closedAndDrained()){
                    if(!c.sink->finish()&&c.error.empty())c.error=c.sink->error();
                    {
                        std::lock_guard lock(mutex_);
                        const auto& parts=c.sink->sealed();
                        completed_.insert(completed_.end(),parts.begin(),parts.end());
                    }
                    update(c,c.error.empty()?CapturePhase::ready:CapturePhase::error);
                    c.sink.reset();if(quit)return;continue;
                }
            }else if(cmd.mode==CaptureIntent::paused){
                ingress_.close();
                phase=ingress_.closedAndDrained()?CapturePhase::paused:CapturePhase::finalizing;
            }else{
                if(!ingress_.requested()&&ingress_.closedAndDrained()){
                    std::lock_guard lock(mutex_);
                    if(!shutdown_&&command_.session==c.session&&command_.mode==CaptureIntent::record){
                        const auto ticket=nextTicket+1;
                        if(ingress_.open(ticket)){nextTicket=ticket;c.ticket=ticket;c.lastPcm={};}
                    }
                }
                if(c.lastPcm!=Clock::time_point{}&&Clock::now()-c.lastPcm<std::chrono::milliseconds(500))
                    phase=CapturePhase::recording;
            }
            const auto now=Clock::now();
            if(phase!=lastPhase||now-lastStatus>=std::chrono::milliseconds(50)){
                update(c,phase);lastPhase=phase;lastStatus=now;
            }
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock,std::chrono::milliseconds(5),[&]{
                return shutdown_||command_.revision!=cmd.revision;
            });
        }
    }
    CaptureIngress<> ingress_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    Command command_;
    RecorderSnapshot published_;
    std::vector<SealedTake> completed_;
    bool shutdown_{};
    std::thread worker_;
};
} // namespace armix::editor
