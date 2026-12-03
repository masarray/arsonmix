// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace armix::soundpad {
// Single disk-reader owner + single render owner. Worker prepares immutable
// prefix before publication; pages are borrowed only under atomic ownership.
// No allocations, OS calls, locks, retries or disk operations on AUDIO.
class StreamCache final {
public:
    struct Frame {float l=0.f,r=0.f;};
    static constexpr std::size_t pageFrames=8192,prefixFrames=2*pageFrames,pageCount=4;
    static constexpr auto idle=std::numeric_limits<std::size_t>::max();
    static_assert(sizeof(Frame)==2*sizeof(float));
    static_assert(std::atomic<std::size_t>::is_always_lock_free);
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    explicit StreamCache(std::size_t frames) noexcept:frames_(frames){}
    StreamCache(const StreamCache&)=delete;
    StreamCache& operator=(const StreamCache&)=delete;
    std::size_t frames()const noexcept{return frames_;}
    bool prepared()const noexcept{return frames_>prefixFrames&&prefixWritten_==prefixFrames;}
    bool failed()const noexcept{return failed_.load(std::memory_order_acquire);}
    // Only before the cache is published. Caller validates all source PCM,
    // including the disk tail, once on the decoding worker.
    bool appendPrefix(const Frame* data,std::size_t count) noexcept {
        if(!data||count>prefixFrames-prefixWritten_)return false;
        for(std::size_t i=0;i<count;++i)
            if(!valid(data[i]))return false;
        std::copy_n(data,count,prefix_.data()+prefixWritten_);
        prefixWritten_+=count;return true;
    }
    void request(std::size_t frame) noexcept {position_.store(frame,std::memory_order_release);}
    void deactivate() noexcept {request(idle);}
    bool requested() const noexcept {return position_.load(std::memory_order_acquire)!=idle;}
private:
    enum State:unsigned {vacant,writing,ready,reading};
    struct Page {
        std::atomic<unsigned> state{vacant};
        std::size_t start=0,count=0;
        std::array<Frame,pageFrames> pcm{};
    };
    static bool valid(Frame f) noexcept {
        return std::isfinite(f.l)&&std::isfinite(f.r)&&std::abs(f.l)<=4.f&&std::abs(f.r)<=4.f;
    }
public:
    // AUDIO-only page lease. One CAS on page entry, not per sample.
    class Cursor final {
    public:
        Cursor()=default;
        Cursor(const Cursor&)=delete;
        Cursor& operator=(const Cursor&)=delete;
        ~Cursor(){release();}
        bool read(StreamCache& cache,std::size_t frame,Frame& out) noexcept {
            if(frame>=cache.frames_)return false;
            if(frame<prefixFrames){release();out=cache.prefix_[frame];return true;}
            if(page_&&frame>=page_->start&&frame-page_->start<page_->count){
                out=page_->pcm[frame-page_->start];return true;
            }
            release();
            for(auto& page:cache.pages_){
                unsigned expected=ready;
                if(!page.state.compare_exchange_strong(expected,reading,std::memory_order_acquire,std::memory_order_relaxed))continue;
                if(frame>=page.start&&frame-page.start<page.count){
                    page_=&page;out=page.pcm[frame-page.start];return true;
                }
                page.state.store(ready,std::memory_order_release);
            }
            return false;
        }
    private:
        void release() noexcept {if(page_){page_->state.store(ready,std::memory_order_release);page_=nullptr;}}
        Page* page_=nullptr;
    };
    // WORKER only; fills at most one page per visit for multi-pad fairness.
    // Read function receives device-rate interleaved PCM position/count.
    template<class Read> bool serviceOne(Read&& read) {
        const auto pos=position_.load(std::memory_order_acquire);
        if(pos==idle||pos>=frames_||failed())return false;
        const auto first=std::max(prefixFrames,(pos/pageFrames)*pageFrames);
        for(std::size_t n=0;n<pageCount-1;++n){
            const auto wanted=first+n*pageFrames;
            if(wanted>=frames_)break;
            bool present=false;
            // Only this worker writes page metadata; AUDIO only reads it.
            for(auto& page:pages_){
                const auto state=page.state.load(std::memory_order_acquire);
                if((state==ready||state==reading)&&page.start==wanted){present=true;break;}
            }
            if(present)continue;
            for(auto& page:pages_){
                auto state=page.state.load(std::memory_order_acquire);
                if(state!=vacant&&(state!=ready||(page.start>=first&&page.start-first<(pageCount-1)*pageFrames)))continue;
                if(!page.state.compare_exchange_strong(state,writing,std::memory_order_acq_rel,std::memory_order_relaxed))continue;
                const auto count=std::min(pageFrames,frames_-wanted);
                bool ok=false;
                try {ok=read(wanted,count,page.pcm.data());}catch(...){}
                if(ok)for(std::size_t i=0;i<count;++i)if(!valid(page.pcm[i])){ok=false;break;}
                if(!ok){failed_.store(true,std::memory_order_release);page.state.store(vacant,std::memory_order_release);return false;}
                page.start=wanted;page.count=count;
                page.state.store(ready,std::memory_order_release);return true;
            }
            return false;
        }
        return false;
    }
private:
    const std::size_t frames_;
    std::size_t prefixWritten_=0;
    std::array<Frame,prefixFrames> prefix_{};
    std::array<Page,pageCount> pages_{};
    alignas(64) std::atomic<std::size_t> position_{idle};
    std::atomic<bool> failed_{false};
};
} // namespace armix::soundpad
