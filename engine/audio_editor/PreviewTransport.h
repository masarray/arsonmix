// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ProjectStore.h"
#include "../player/PreparedStereoPcmRing.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace armix::editor {
// Plain Play near the project end should replay, while explicit selections
// always play as chosen. Limit the window for short takes so ordinary seeks work.
inline Range recordPlayRange(Frame length, Frame cursor, Range selection, unsigned rate) noexcept {
    if(length<=0||length>maxFrame)return {};
    if(selection.valid()&&selection.end<=length)return selection;
    const auto from=std::clamp<Frame>(cursor,0,length);
    const auto tail=std::min<Frame>(rate/4,std::max<Frame>(1,length/20));
    return {from>=length-tail?0:from,length};
}
// Dedicated read-ahead worker. Only an admitted MON consumer may pull.
// Generation invalidates old PCM before seek/stop/device-rate changes.
// Nothing in pull() acquires a lock, allocates or calls the filesystem.
class PreviewTransport final{
public:
    enum class Phase{stopped,buffering,waitingMon,playing,error};
    struct Status{Phase phase{};Frame cursor{};std::uint64_t generation{};};
    PreviewTransport(){ring_.prepare(65536);}
    ~PreviewTransport(){
        exit_.store(true);generation_.fetch_add(1);generation_.notify_all();
        if(worker_.joinable())worker_.join();
    }
    PreviewTransport(const PreviewTransport&)=delete;
    PreviewTransport& operator=(const PreviewTransport&)=delete;
    void play(fs::path root,Snapshot snapshot,unsigned rate,Range range,bool loop){
        if(!range.valid()||range.end>snapshot.length()||!StereoRateConverter::validRate(rate))return;
        {
            std::lock_guard lock(mutex_);
            request_={std::move(root),std::move(snapshot),rate,range,loop};
            cursor_.store(range.begin);requested_.store(true);
            phase_.store(Phase::buffering);invalidate();
            if(!worker_.joinable())worker_=std::thread([this]{run();});
        }
    }
    void stop(){
        std::lock_guard lock(mutex_);requested_.store(false);phase_.store(Phase::stopped);invalidate();
    }
    // Device lifecycle/control (not RT); preserve cursor if still playing.
    void deviceRate(unsigned rate){
        std::lock_guard lock(mutex_);
        if(rate_.load()==rate)return;
        rate_.store(rate);
        if(requested_.load()){
            if(!request_.loop){
                const auto at=cursor_.load();
                if(at>=request_.range.end){requested_.store(false);phase_.store(Phase::stopped);}
                else request_.range.begin=std::max(request_.range.begin,at);
            }
            phase_.store(requested_.load()?Phase::buffering:Phase::stopped);
        }
        invalidate();
    }
    void setMonitorGain(float linear)noexcept{
        if(std::isfinite(linear))monitorGain_.store(std::clamp(linear,0.f,4.f),std::memory_order_relaxed);
    }
    float monitorGain()const noexcept{return monitorGain_.load(std::memory_order_relaxed);}
    Status status()const noexcept{return {phase_.load(),cursor_.load(),generation_.load()};}
    bool requested()const noexcept{return requested_.load(std::memory_order_relaxed)&&finished_.load(std::memory_order_relaxed)!=generation_.load(std::memory_order_relaxed);}
    void unavailable()noexcept{
        if(requested()&&phase_.load()!=Phase::error)phase_.store(Phase::waitingMon);
    }
    // Single callback consumer. If MON is not authorized, do not advance
    // the cursor or emit to another output. The worker can prebuffer.
    std::size_t pull(float* l,float* r,int frames,unsigned rate,bool mon)noexcept{
        if(!requested()||frames<=0||!l||!r||l==r)return 0;
        const auto g=generation_.load();
        if(finished_.load()==g||phase_.load()==Phase::error)return 0;
        if(!mon||!rate||rate_.load()!=rate){phase_.store(Phase::waitingMon);return 0;}
        if(ready_.load()!=g){phase_.store(Phase::buffering);return 0;}
        readers_.fetch_add(1);
        struct Done{std::atomic<unsigned>& readers;~Done(){readers.fetch_sub(1);}} done{readers_};
        if(ready_.load()!=g||generation_.load()!=g||!requested())return 0;
        const auto n=ring_.read(l,r,static_cast<std::size_t>(frames));
        if(generation_.load()!=g||!requested()){
            std::fill_n(l,frames,0.f);std::fill_n(r,frames,0.f);return 0;
        }
        // Single callback owns smoothing; no file/render graph mutation.
        const auto target=monitorGain();
        if(gainGeneration_!=g){gainGeneration_=g;currentGain_=target;}
        if(currentGain_!=1.f||target!=1.f){
            constexpr float step=1.f/64.f;
            for(std::size_t i=0;i<n;++i){
                currentGain_+=std::clamp(target-currentGain_,-step,step);
                l[i]*=currentGain_;r[i]*=currentGain_;
            }
        }
        const auto consumed=consumed_.fetch_add(n)+n;
        const auto total=total_.load(std::memory_order_relaxed);
        const auto sourceRate=sourceRate_.load(std::memory_order_relaxed);
        const auto origin=origin_.load(std::memory_order_relaxed);
        const auto end=end_.load(std::memory_order_relaxed);
        const auto offset=loop_.load(std::memory_order_relaxed)&&total?consumed%total:consumed;
        const auto source=(offset/rate)*sourceRate+(offset%rate)*sourceRate/rate;
        cursor_.store(std::min(end,origin+static_cast<Frame>(source)));
        if(!loop_.load()&&consumed>=total&&eof_.load()==g){
            // Do not clear requested_ here: a newer control Play might race.
            // EOF is scoped to generation; worker/control own intent.
            finished_.store(g);phase_.store(Phase::stopped);
        }else phase_.store(n?Phase::playing:Phase::buffering);
        return n;
    }
private:
    struct Request{fs::path root;Snapshot snapshot;unsigned rate{};Range range;bool loop{};};
    void invalidate()noexcept{ready_.store(0);generation_.fetch_add(1);generation_.notify_all();}
    bool obsolete(std::uint64_t g)const noexcept{return exit_.load()||generation_.load()!=g;}
    void run(){
        std::uint64_t seen=0;
        while(!exit_.load()){
            const auto g=generation_.load();
            if(g==seen){generation_.wait(seen);continue;}
            seen=g;ready_.store(0);
            while(readers_.load()!=0&&!obsolete(g))std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if(obsolete(g))continue;
            ring_.resetQuiescent();consumed_.store(0);eof_.store(0);finished_.store(0);
            Request q;unsigned rate;
            {std::lock_guard lock(mutex_);q=request_;rate=rate_.load();}
            if(!requested()||!StereoRateConverter::validRate(rate))continue;
            StereoRateConverter converter(q.rate,rate);
            const auto total=converter.outputLength(q.range.length());
            if(!total){phase_.store(Phase::error);continue;}
            total_.store(static_cast<std::uint64_t>(total));sourceRate_.store(q.rate);
            origin_.store(q.range.begin);end_.store(q.range.end);loop_.store(q.loop);cursor_.store(q.range.begin);
            ProjectStore::Reader reader(q.root);
            auto input=[&](Frame at,int n,float* l,float* r){
                return render(q.snapshot,q.range.begin+at,n,l,r,reader);
            };
            std::array<float,2048> l{},r{};
            Frame pos=0;
            while(!obsolete(g)&&requested()){
                if(!q.loop&&pos==total){
                    eof_.store(g);if(!obsolete(g))ready_.store(g);
                    // Callback consumes the final buffered samples; sleep
                    // until next explicit play/stop/device generation.
                    break;
                }
                if(q.loop&&pos==total)pos=0;
                const auto free=ring_.capacityFrames()-ring_.bufferedFrames();
                const auto n=static_cast<int>(std::min<Frame>({total-pos,static_cast<Frame>(l.size()),static_cast<Frame>(free)}));
                if(!n){
                    if(!obsolete(g))ready_.store(g);
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));continue;
                }
                if(!converter.read(q.range.length(),pos,n,l.data(),r.data(),input)){
                    if(!obsolete(g)){ready_.store(0);phase_.store(Phase::error);}break;
                }
                if(obsolete(g))break;
                if(ring_.write(l.data(),r.data(),static_cast<std::size_t>(n))!=static_cast<std::size_t>(n)){
                    ready_.store(0);phase_.store(Phase::error);break;
                }
                pos+=n;
                if(ring_.bufferedFrames()>=8192&&!obsolete(g))ready_.store(g);
            }
        }
    }
    armix::player::PreparedStereoPcmRing ring_;
    std::mutex mutex_;Request request_;std::thread worker_;
    std::atomic<bool> exit_{false},requested_{false},loop_{false};
    std::atomic<unsigned> rate_{0},sourceRate_{0},readers_{0};
    std::atomic<std::uint64_t> generation_{1},ready_{0},eof_{0},finished_{0},consumed_{0},total_{0};
    std::atomic<Frame> origin_{0},end_{0},cursor_{0};
    std::atomic<float> monitorGain_{1.f};
    std::uint64_t gainGeneration_{};float currentGain_{1.f}; // single PCM consumer
    std::atomic<Phase> phase_{Phase::stopped};
};
} // namespace armix::editor
