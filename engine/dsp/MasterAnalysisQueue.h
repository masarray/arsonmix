// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
namespace armix::dsp {
// Analysis-only SPSC queue. Never feeds a speaker, plugin or render clock.
// One producer (device render), one consumer (analysis worker). Device
// lifecycle changes the generation, never resets indices under the consumer.
template<unsigned Capacity=512, int BlockFrames=256>
class MasterAnalysisQueue final {
public:
    static_assert(Capacity>1 && (Capacity&(Capacity-1))==0);
    static_assert(BlockFrames>0);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    struct Block {
        std::uint64_t generation=0,firstFrame=0;
        int channels=0,frames=0;
        std::array<std::array<float,BlockFrames>,2> pcm{};
    };
    bool push(std::uint64_t generation,const float* const* pcm,int channels,int frames,std::uint64_t firstFrame=0) noexcept {
        if(channels<1 || channels>2 || frames<1 || frames>BlockFrames)return false;
        const auto write=write_.load(std::memory_order_relaxed);
        if(write-read_.load(std::memory_order_acquire)>=Capacity)return false;
        auto& b=blocks_[write&(Capacity-1)];
        b.generation=generation;b.firstFrame=firstFrame;b.channels=channels;b.frames=frames;
        for(int c=0;c<channels;++c) {
            if(pcm && pcm[c])std::copy_n(pcm[c],frames,b.pcm[c].data());
            else std::fill_n(b.pcm[c].data(),frames,0.f);
        }
        write_.store(write+1,std::memory_order_release);
        return true;
    }
    template<class Consume>
    bool consume(Consume&& fn) noexcept {
        const auto read=read_.load(std::memory_order_relaxed);
        if(read==write_.load(std::memory_order_acquire))return false;
        fn(static_cast<const Block&>(blocks_[read&(Capacity-1)]));
        read_.store(read+1,std::memory_order_release);
        return true;
    }
    unsigned pending() const noexcept {
        const auto read=read_.load(std::memory_order_acquire);
        const auto write=write_.load(std::memory_order_acquire);
        return static_cast<unsigned>(std::min<std::uint64_t>(write-read,Capacity));
    }
private:
    std::array<Block,Capacity> blocks_{};
    alignas(64) std::atomic<std::uint64_t> write_{0};
    alignas(64) std::atomic<std::uint64_t> read_{0};
};

} // namespace armix::dsp
