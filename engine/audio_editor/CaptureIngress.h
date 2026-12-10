// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace armix::editor {
// Fixed lifetime, one primary callback producer and one worker consumer.
// Close and drain before reopening. Whole callback accepted or rejected;
// overflow preserves contiguous prefix rather than silently dropping PCM.
template<unsigned Slots=128,unsigned Quantum=2048>
class CaptureIngress final {
    static_assert(Slots>=2&&Quantum>=1);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
public:
    struct Block {
        std::uint64_t ticket{},epoch{},sequence{};
        unsigned rate{},frames{};
        bool gapBefore{};
        std::array<float,Quantum> left{},right{};
    };
    CaptureIngress():blocks_(std::make_unique<Block[]>(Slots)){}
    bool open(std::uint64_t ticket)noexcept{
        if(!ticket||ticket<=lastTicket_||requested_.load(std::memory_order_seq_cst)||
           producerActive_.load(std::memory_order_seq_cst)||!empty())return false;
        failed_.store(0,std::memory_order_relaxed);lastTicket_=ticket;
        requested_.store(ticket,std::memory_order_seq_cst);return true;
    }
    void close()noexcept{requested_.store(0,std::memory_order_seq_cst);}
    std::uint64_t requested()const noexcept{return requested_.load(std::memory_order_seq_cst);}
    std::uint64_t failedTicket()const noexcept{return failed_.load(std::memory_order_acquire);}
    // Caller captures ticket at block entry; stale ticket cannot enter new take.
    bool push(std::uint64_t ticket,std::uint64_t epoch,unsigned rate,
              const float* l,const float* r,unsigned frames)noexcept{
        if(!ticket)return false;
        producerActive_.store(true,std::memory_order_seq_cst);
        struct Done{std::atomic<bool>& flag;~Done(){flag.store(false,std::memory_order_seq_cst);}} done{producerActive_};
        if(requested()!=ticket||failedTicket()==ticket)return false;
        const auto w=write_.load(std::memory_order_relaxed);
        const auto q=read_.load(std::memory_order_acquire);
        const auto need=(std::uint64_t(frames)+Quantum-1)/Quantum;
        if(!epoch||!rate||!l||!r||!frames||w-q>Slots||need>Slots-(w-q)){
            failed_.store(ticket,std::memory_order_release);auto expected=ticket;
            requested_.compare_exchange_strong(expected,0,std::memory_order_seq_cst);return false;
        }
        unsigned pos=0;
        for(std::uint64_t i=0;i<need;++i){
            auto& b=blocks_[(w+i)%Slots];const unsigned n=std::min(Quantum,frames-pos);
            b.ticket=ticket;b.epoch=epoch;b.sequence=w+i;b.rate=rate;b.frames=n;
            b.gapBefore=i==0&&gapTicket_==ticket;
            std::copy_n(l+pos,n,b.left.data());std::copy_n(r+pos,n,b.right.data());pos+=n;
        }
        write_.store(w+need,std::memory_order_release);
        acceptedTicket_=ticket;gapTicket_=0;return true;
    }
    // Same admitted callback producer only. A rejected producer block
    // after real capture marks the next accepted block for segment rotation.
    void noteUnavailable(std::uint64_t ticket)noexcept{
        if(ticket&&ticket==acceptedTicket_&&ticket==requested())gapTicket_=ticket;
    }
    const Block* front()const noexcept{
        const auto q=read_.load(std::memory_order_relaxed);
        return q==write_.load(std::memory_order_acquire)?nullptr:&blocks_[q%Slots];
    }
    void consume()noexcept{
        if(front())read_.store(read_.load(std::memory_order_relaxed)+1,std::memory_order_release);
    }
    bool empty()const noexcept{return read_.load(std::memory_order_acquire)==write_.load(std::memory_order_acquire);}
    bool closedAndDrained()const noexcept{
        return !requested()&&!producerActive_.load(std::memory_order_seq_cst)&&empty();
    }
private:
    std::unique_ptr<Block[]> blocks_;
    std::uint64_t lastTicket_{};
    std::uint64_t acceptedTicket_{},gapTicket_{}; // producer only
    alignas(64) std::atomic<std::uint64_t> requested_{0},failed_{0};
    alignas(64) std::atomic<std::uint64_t> write_{0};
    alignas(64) std::atomic<std::uint64_t> read_{0};
    alignas(64) std::atomic<bool> producerActive_{false};
};
} // namespace armix::editor
