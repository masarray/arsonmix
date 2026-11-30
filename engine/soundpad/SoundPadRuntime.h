#pragma once
#include "PreparedSoundPad.h"
#include <atomic>
#include <memory>
#include <vector>
#include <limits>

namespace armix::soundpad {
// One serialized CONTROL producer and one AUDIO consumer. All control methods
// (including collect) are producer-only. Destruction/reset requires both
// sides quiescent. No worker may call this directly without CONTROL handoff.
class SoundPadRuntime final {
public:
    static constexpr std::size_t capacity=64, maxPerBlock=16;
    static constexpr std::size_t padCount=PreparedSoundPad::pads;
    static constexpr std::size_t defaultBudget=128u*1024u*1024u;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    enum class Result { accepted, invalid, full, budget, stale, empty, exhausted };
    struct Receipt { Result result; std::uint64_t sequence=0; };
    struct Clip {
        std::vector<float> left,right;
    };
    struct Status {
        std::uint64_t applied=0;
        std::uint8_t active=0;
        std::array<std::uint64_t,padCount> lastTrigger{};
    };
    explicit SoundPadRuntime(std::size_t budget=defaultBudget,unsigned fade=64) noexcept
        : budget_(budget),kernel_(fade) {}
    SoundPadRuntime(const SoundPadRuntime&)=delete;
    SoundPadRuntime& operator=(const SoundPadRuntime&)=delete;

    // Pass prepared PCM by reference: no move on rejection. The decoder must
    // separately reserve its staging allocation before decoding. This budget
    // counts owned clip capacities, including retired-but-not-acknowledged clips.
    Receipt assign(std::size_t pad,Clip& clip) {
        if(pad>=padCount || clip.left.size()!=clip.right.size() || clip.left.size()<3)
            return {Result::invalid};
        collect();
        if(!room())return {Result::full};
        if(next_==std::numeric_limits<std::uint64_t>::max())return {Result::exhausted};
        const auto maxFloats=(budget_-owned_)/sizeof(float);
        if(clip.left.capacity()>maxFloats || clip.right.capacity()>maxFloats-clip.left.capacity())
            return {Result::budget};
        const auto valid=[](float f){return std::isfinite(f) && std::abs(f)<=1.f;};
        if(!std::all_of(clip.left.begin(),clip.left.end(),valid) ||
           !std::all_of(clip.right.begin(),clip.right.end(),valid))return {Result::invalid};
        auto* slot=freeLease();
        if(!slot)return {Result::full}; // bounded by queued replacements + live pads
        const auto bytes=(clip.left.capacity()+clip.right.capacity())*sizeof(float);
        auto data=std::make_unique<Clip>(std::move(clip)); // CONTROL only
        const auto seq=next_++;
        retire(pad,seq);
        slot->data=std::move(data);slot->bytes=bytes;slot->retireAt=0;
        owned_+=bytes;current_[pad]=slot;generation_[pad]=seq;
        push({Kind::assign,pad,seq,seq,{slot->data->left.data(),slot->data->right.data(),slot->data->left.size()},1.f});
        return {Result::accepted,seq};
    }
    Receipt clear(std::size_t pad) noexcept {
        if(pad>=padCount)return {Result::invalid};
        if(!room())return {Result::full};
        if(next_==std::numeric_limits<std::uint64_t>::max())return {Result::exhausted};
        const auto seq=next_++;
        retire(pad,seq);generation_[pad]=seq;
        push({Kind::assign,pad,seq,seq,{},1.f});
        return {Result::accepted,seq};
    }
    std::uint64_t generation(std::size_t pad) const noexcept {return pad<padCount?generation_[pad]:0;}
    Receipt trigger(std::size_t pad,std::uint64_t generation,float gain) noexcept {
        if(pad>=padCount || !std::isfinite(gain)||gain<0.f||gain>1.f)return {Result::invalid};
        if(generation!=generation_[pad])return {Result::stale};
        if(!current_[pad])return {Result::empty};
        return enqueue(Kind::trigger,pad,generation,gain);
    }
    Receipt stop(std::size_t pad) noexcept {
        if(pad>=padCount)return {Result::invalid};
        return enqueue(Kind::stop,pad,generation_[pad],1.f);
    }
    // Priority stop-all independent of ordinary queue space. Older triggers
    // not yet consumed are cancelled; assignment edits are not discarded.
    // New triggers explicitly admitted after this fence can play normally.
    void stopAll() noexcept {stopThrough_.store(next_-1,std::memory_order_release);}
    void collect() noexcept {
        const auto applied=applied_.load(std::memory_order_acquire);
        for(auto& l:leases_)if(l.data && l.retireAt && l.retireAt<=applied){
            owned_-=l.bytes;l={};
        }
    }
    std::size_t ownedBytes() const noexcept {return owned_;}
    // Bounded snapshot; false means retry on the next normal CONTROL pass.
    bool status(Status& out) const noexcept {
        const auto before=statusVersion_.load();if(before&1)return false;
        Status s;s.applied=applied_.load();s.active=static_cast<std::uint8_t>(active_.load());
        for(std::size_t i=0;i<padCount;++i)s.lastTrigger[i]=lastTrigger_[i].load();
        if(before!=statusVersion_.load())return false;
        out=s;return true;
    }
    // AUDIO only. Return false for invalid scratch without consuming commands.
    bool render(float* left,float* right,std::size_t frames) noexcept {
        if(!left||!right||left==right||!frames)return false;
        auto read=read_.load(std::memory_order_relaxed);
        // Capture queue tail BEFORE stop fence. If a newer trigger is in this
        // tail, its producer release also orders the preceding stop store.
        const auto end=write_.load(std::memory_order_acquire);
        auto fence=stopThrough_.load(std::memory_order_acquire);
        if(fence!=seenStop_){kernel_.stopAll();seenStop_=fence;}
        const auto start=read;
        for(std::size_t n=0;n<maxPerBlock && read!=end;++n,++read){
            const auto cmd=commands_[read%capacity];
            auto& a=rt_[cmd.pad];
            switch(cmd.kind){
            case Kind::assign: kernel_.stop(cmd.pad);a={cmd.clip,cmd.generation};break;
            case Kind::trigger:
                if(cmd.seq>seenStop_ && a.generation==cmd.generation && kernel_.trigger(cmd.pad,a.clip,cmd.gain))
                    rtLast_[cmd.pad]=cmd.seq;
                break;
            case Kind::stop: kernel_.stop(cmd.pad);break;
            }
            rtApplied_=cmd.seq;
        }
        // A stop arriving during drain must not let an older trigger survive.
        fence=stopThrough_.load(std::memory_order_acquire);
        if(fence!=seenStop_){kernel_.stopAll();seenStop_=fence;}
        kernel_.render(left,right,frames);
        const auto mask=kernel_.activeMask();
        if(read!=start || mask!=rtMask_){
            statusVersion_.fetch_add(1);
            active_.store(mask);for(std::size_t i=0;i<padCount;++i)lastTrigger_[i].store(rtLast_[i]);
            applied_.store(rtApplied_);statusVersion_.fetch_add(1);
            rtMask_=mask;
        }
        // Producer may overwrite only after all queue reads and render end.
        if(read!=start)read_.store(read,std::memory_order_release);
        return true;
    }
    // Device epoch boundary ONLY after producer/consumer quiescence. Drop
    // assigned PCM, commands, voices and status; caller must reprepare
    // for changed sample rate before reusing assignments. No stale replay.
    void resetQuiescent() noexcept {
        kernel_.reset();
        for(auto& a:rt_)a={};
        for(auto& l:leases_)l={};
        current_.fill(nullptr);generation_.fill(0);owned_=0;
        read_.store(0);write_.store(0);stopThrough_.store(0);seenStop_=0;
        rtApplied_=0;rtMask_=0;rtLast_.fill(0);applied_.store(0);active_.store(0);
        for(auto& v:lastTrigger_)v.store(0);
        statusVersion_.store(0); // next_ deliberately never reset: stale generation cannot alias
    }
private:
    enum class Kind {assign,trigger,stop};
    struct Command {Kind kind=Kind::assign;std::size_t pad=0;std::uint64_t seq=0,generation=0;ClipView clip{};float gain=1.f;};
    struct Lease {std::unique_ptr<Clip> data;std::size_t bytes=0;std::uint64_t retireAt=0;};
    struct Assignment {ClipView clip{};std::uint64_t generation=0;};
    bool room() const noexcept {return write_.load(std::memory_order_relaxed)-read_.load(std::memory_order_acquire)<capacity;}
    void push(Command c) noexcept {const auto w=write_.load(std::memory_order_relaxed);commands_[w%capacity]=c;write_.store(w+1,std::memory_order_release);}
    Receipt enqueue(Kind k,std::size_t pad,std::uint64_t gen,float gain) noexcept {
        if(!room())return {Result::full};
        if(next_==std::numeric_limits<std::uint64_t>::max())return {Result::exhausted};
        const auto seq=next_++;push({k,pad,seq,gen,{},gain});return {Result::accepted,seq};
    }
    Lease* freeLease() noexcept {for(auto& l:leases_)if(!l.data)return &l;return nullptr;}
    void retire(std::size_t pad,std::uint64_t at) noexcept {if(current_[pad])current_[pad]->retireAt=at;current_[pad]=nullptr;}
    const std::size_t budget_;
    std::size_t owned_=0;
    std::uint64_t next_=1;
    std::array<Lease,capacity+padCount> leases_{};
    std::array<Lease*,padCount> current_{};
    std::array<std::uint64_t,padCount> generation_{};
    std::array<Command,capacity> commands_{};
    alignas(64) std::atomic<std::uint64_t> write_{0};
    alignas(64) std::atomic<std::uint64_t> read_{0};
    std::atomic<std::uint64_t> stopThrough_{0};
    PreparedSoundPad kernel_;
    std::array<Assignment,padCount> rt_{};
    std::uint64_t seenStop_=0,rtApplied_=0;
    std::uint8_t rtMask_=0;
    std::array<std::uint64_t,padCount> rtLast_{};
    std::atomic<std::uint64_t> statusVersion_{0},applied_{0},active_{0};
    std::array<std::atomic<std::uint64_t>,padCount> lastTrigger_{};
};
} // namespace armix::soundpad
