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
    static constexpr std::size_t nativeBankBudget=96u*1024u*1024u;
    // Bound the final device-rate stereo PCM before allocating or casting.
    static std::size_t preparedFrames(std::uint64_t input,double sourceRate,int deviceRate,std::size_t bytes) noexcept {
        if(input<3||!std::isfinite(sourceRate)||sourceRate<8000||sourceRate>192000||deviceRate<8000||deviceRate>192000)return 0;
        const double frames=std::ceil(static_cast<double>(input)*deviceRate/sourceRate);
        if(frames<3||frames>static_cast<double>(bytes/(2*sizeof(float)))||frames>std::numeric_limits<int>::max())return 0;
        return static_cast<std::size_t>(frames);
    }
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    enum class Result { accepted, invalid, full, budget, stale, empty, exhausted };
    struct Receipt { Result result; std::uint64_t sequence=0; };
    struct Clip {
        std::vector<float> left,right;
        std::shared_ptr<StreamCache> stream{}; // lifetime held by CONTROL lease and disk owner
    };
    // Move-only validation receipt; the producer hands off exclusive PCM
    // ownership, not a caller-set "validated" bit. No sample scan or second
    // allocation is needed at CONTROL publication after worker preparation.
    class ValidatedClip final {
    public:
        ValidatedClip()=default;
        ValidatedClip(ValidatedClip&&) noexcept=default;
        ValidatedClip& operator=(ValidatedClip&&) noexcept=default;
        explicit operator bool() const noexcept {return bool(data_);}
        static ValidatedClip seal(Clip& clip) {
            ValidatedClip result;
            const auto valid=[](float f){return std::isfinite(f)&&std::abs(f)<=4.f;};
            if(clip.stream){
                if(!clip.left.empty()||!clip.right.empty()||!clip.stream->prepared()||clip.stream->failed())return result;
            }else if(clip.left.size()!=clip.right.size()||clip.left.size()<3||
               !std::all_of(clip.left.begin(),clip.left.end(),valid)||
               !std::all_of(clip.right.begin(),clip.right.end(),valid))return result;
            result.data_=std::make_unique<Clip>(std::move(clip));
            return result;
        }
    private:
        friend class SoundPadRuntime;
        std::unique_ptr<Clip> data_;
    };
    struct Status {
        std::uint64_t applied=0,epoch=0;
        PreparedSoundPad::ActiveMask active=0,streamFaults=0;
        std::array<std::uint64_t,padCount> lastTrigger{};
    };
    explicit SoundPadRuntime(std::size_t budget=defaultBudget,unsigned fade=64) noexcept
        : budget_(budget),kernel_(fade) {}
    SoundPadRuntime(const SoundPadRuntime&)=delete;
    SoundPadRuntime& operator=(const SoundPadRuntime&)=delete;

    // Pass prepared PCM by reference: no move on rejection. The decoder must
    // separately reserve its staging allocation before decoding. This budget
    // counts owned clip capacities, including retired-but-not-acknowledged clips.
    // Epoch invalidation is lock-free and may be invoked by host lifecycle.
    // It is not a substitute for the host hardware-output safety gate.
    std::uint64_t epoch() const noexcept {return epoch_.load(std::memory_order_acquire);}
    void invalidate() noexcept {epoch_.fetch_add(1,std::memory_order_acq_rel);}
    Receipt assign(std::size_t pad,Clip& clip) {return assign(pad,clip,epoch());}
    Receipt assign(std::size_t pad,Clip& clip,std::uint64_t expectedEpoch) {
        const auto check=checkAssignment(pad,clip,expectedEpoch);
        if(check!=Result::accepted)return {check};
        auto validated=ValidatedClip::seal(clip);
        if(!validated)return {Result::invalid};
        return publishAssignment(pad,validated,expectedEpoch);
    }
    Receipt assign(std::size_t pad,ValidatedClip& clip,std::uint64_t expectedEpoch) {
        if(expectedEpoch!=epoch())return {Result::stale};
        if(!clip)return {Result::invalid};
        const auto check=checkAssignment(pad,*clip.data_,expectedEpoch);
        if(check!=Result::accepted)return {check};
        return publishAssignment(pad,clip,expectedEpoch);
    }
    Receipt clear(std::size_t pad) noexcept {
        if(pad>=padCount)return {Result::invalid};
        if(!room())return {Result::full};
        if(next_==std::numeric_limits<std::uint64_t>::max())return {Result::exhausted};
        const auto seq=next_++;
        const auto ep=epoch();
        retire(pad,seq);generation_[pad]=seq;assignmentEpoch_[pad]=ep;
        push({Kind::assign,pad,seq,seq,ep,{},1.f});
        return {Result::accepted,seq};
    }
    std::uint64_t generation(std::size_t pad) const noexcept {return pad<padCount?generation_[pad]:0;}
    Receipt trigger(std::size_t pad,std::uint64_t generation,float gain,bool loop=false,PlaybackStyle style=PlaybackStyle::replay) noexcept {
        if(pad>=padCount || !std::isfinite(gain)||gain<0.f||gain>maxPadGain||!validPlaybackStyle(int(style)))return {Result::invalid};
        const auto ep=epoch();
        if(generation!=generation_[pad]||assignmentEpoch_[pad]!=ep)return {Result::stale};
        if(!current_[pad])return {Result::empty};
        if(current_[pad]->data->stream&&current_[pad]->data->stream->failed())return {Result::invalid};
        return enqueue(Kind::trigger,pad,generation,ep,gain,loop,style);
    }
    Receipt setGain(std::size_t pad,float gain) noexcept {
        if(pad>=padCount||!std::isfinite(gain)||gain<0.f||gain>maxPadGain)return {Result::invalid};
        const auto ep=epoch();
        if(!current_[pad]||assignmentEpoch_[pad]!=ep)return {Result::accepted};
        return enqueue(Kind::gain,pad,generation_[pad],ep,gain);
    }
    Receipt stop(std::size_t pad) noexcept {
        if(pad>=padCount)return {Result::invalid};
        const auto ep=epoch();
        // A vacant pad has no current-epoch render lease. A pending clear
        // already stops the old voice in queue order; epoch advance also
        // resets old voices. In either case no extra STOP is needed.
        // Offline Loop Play metadata edits must not fill an unserviced queue.
        if(!current_[pad]||assignmentEpoch_[pad]!=ep)return {Result::accepted};
        return enqueue(Kind::stop,pad,generation_[pad],ep,1.f);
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
        // Once AUDIO has reset its kernel/assignments and published the new
        // epoch, a previous-epoch current lease can never be dereferenced.
        // Queued old-epoch commands are discarded before touching ClipView.
        // Reclaim these invalidated banks on CONTROL even if no replacement
        // has been admitted yet (otherwise a full bank cannot reprepare).
        const auto ep=epoch();
        if(publishedEpoch_.load(std::memory_order_acquire)==ep){
            for(std::size_t i=0;i<padCount;++i)
                if(current_[i]&&assignmentEpoch_[i]<ep){
                    auto* l=current_[i];current_[i]=nullptr;
                    owned_-=l->bytes;*l={};
                }
        }
    }
    std::size_t ownedBytes() const noexcept {return owned_;}
    std::size_t availableBytes() const noexcept {return budget_-owned_;}
    // Old device-rate leases are a temporary shortage, not a failed load.
    // CONTROL only, no wait; an empty bank can prepare before callback ACK.
    bool preparationBudget(std::uint64_t expectedEpoch,std::size_t& bytes) noexcept {
        if(expectedEpoch!=epoch())return false;
        collect();
        for(const auto& l:leases_)
            if(l.data&&l.epoch!=expectedEpoch)return false;
        if(expectedEpoch!=epoch())return false;
        bytes=availableBytes();
        return true;
    }
    // Bounded snapshot; false means retry on the next normal CONTROL pass.
    bool status(Status& out) const noexcept {
        const auto before=statusVersion_.load();if(before&1)return false;
        Status s;s.applied=applied_.load();s.epoch=publishedEpoch_.load();s.active=active_.load();s.streamFaults=streamFaults_.load();
        for(std::size_t i=0;i<padCount;++i)s.lastTrigger[i]=lastTrigger_[i].load();
        if(before!=statusVersion_.load())return false;
        const auto ep=epoch();
        if(s.epoch!=ep){s.epoch=ep;s.active=0;s.streamFaults=0;s.lastTrigger.fill(0);}
        out=s;return true;
    }
    // AUDIO only: idle branch avoids clearing unused PCM scratch, and still
    // services epoch invalidation and a STOP even when no voice is active.
    bool hasWork() const noexcept {
        return rtMask_!=0 || rtEpoch_!=epoch() ||
            read_.load(std::memory_order_relaxed)!=write_.load(std::memory_order_acquire) ||
            seenStop_!=stopThrough_.load(std::memory_order_acquire);
    }
    // AUDIO only. Return false for invalid scratch without consuming commands.
    bool render(float* left,float* right,std::size_t frames) noexcept {
        if(!left||!right||left==right||!frames)return false;
        auto read=read_.load(std::memory_order_relaxed);
        // Capture queue tail BEFORE stop fence. If a newer trigger is in this
        // tail, its producer release also orders the preceding stop store.
        const auto end=write_.load(std::memory_order_acquire);
        auto ep=epoch();
        const bool epochChanged=rtEpoch_!=ep;
        if(epochChanged)advanceEpoch(ep);
        auto fence=stopThrough_.load(std::memory_order_acquire);
        if(fence!=seenStop_){kernel_.stopAll();seenStop_=fence;}
        const auto start=read;
        for(std::size_t n=0;n<maxPerBlock && read!=end;++n,++read){
            const auto cmd=commands_[read%capacity];
            rtApplied_=cmd.seq;
            if(cmd.epoch!=rtEpoch_)continue;
            auto& a=rt_[cmd.pad];
            switch(cmd.kind){
            case Kind::assign: kernel_.stop(cmd.pad);kernel_.clearFault(cmd.pad);a={cmd.clip,cmd.generation};break;
            case Kind::trigger:
                if(cmd.seq>seenStop_ && a.generation==cmd.generation && kernel_.trigger(cmd.pad,a.clip,cmd.gain,cmd.loop,cmd.style))
                    rtLast_[cmd.pad]=cmd.seq;
                break;
            case Kind::stop: kernel_.stop(cmd.pad);break;
            case Kind::gain: if(a.generation==cmd.generation)kernel_.setGain(cmd.pad,cmd.gain);break;
            }
        }
        // A stop arriving during drain must not let an older trigger survive.
        fence=stopThrough_.load(std::memory_order_acquire);
        if(fence!=seenStop_){kernel_.stopAll();seenStop_=fence;}
        ep=epoch();
        if(rtEpoch_!=ep)advanceEpoch(ep);
        kernel_.render(left,right,frames);
        const auto mask=kernel_.activeMask();
        const auto faults=kernel_.streamFaults();
        if(read!=start || mask!=rtMask_ || faults!=rtFaults_ || epochChanged || publishedEpoch_.load(std::memory_order_relaxed)!=rtEpoch_){
            statusVersion_.fetch_add(1);
            publishedEpoch_.store(rtEpoch_);active_.store(mask);streamFaults_.store(faults);for(std::size_t i=0;i<padCount;++i)lastTrigger_[i].store(rtLast_[i]);
            applied_.store(rtApplied_);statusVersion_.fetch_add(1);
            rtMask_=mask;rtFaults_=faults;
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
        current_.fill(nullptr);generation_.fill(0);assignmentEpoch_.fill(0);owned_=0;
        read_.store(0);write_.store(0);stopThrough_.store(0);seenStop_=0;
        rtApplied_=0;rtMask_=0;rtFaults_=0;rtLast_.fill(0);applied_.store(0);active_.store(0);streamFaults_.store(0);
        for(auto& v:lastTrigger_)v.store(0);
        invalidate();rtEpoch_=epoch();publishedEpoch_.store(rtEpoch_);
        statusVersion_.store(0); // next_ deliberately never reset: stale generation cannot alias
    }
private:
    Result checkAssignment(std::size_t pad,const Clip& clip,std::uint64_t expectedEpoch) {
        if(expectedEpoch!=epoch())return Result::stale;
        if(pad>=padCount||(clip.stream?(!clip.stream->prepared()||clip.stream->failed()||!clip.left.empty()||!clip.right.empty()):
           (clip.left.size()!=clip.right.size()||clip.left.size()<3)))
            return Result::invalid;
        collect();
        // A cache has a single AUDIO cursor and worker owner. Do not assign
        // the same cache to a second voice or reuse a retired live lease.
        if(clip.stream)for(const auto& lease:leases_)
            if(lease.data&&lease.data->stream==clip.stream)return Result::invalid;
        if(!room()||!freeLease())return Result::full;
        if(next_==std::numeric_limits<std::uint64_t>::max())return Result::exhausted;
        if(clip.stream&&sizeof(StreamCache)>budget_-owned_)return Result::budget;
        const auto maxFloats=(budget_-owned_-(clip.stream?sizeof(StreamCache):0))/sizeof(float);
        if(clip.left.capacity()>maxFloats||clip.right.capacity()>maxFloats-clip.left.capacity())
            return Result::budget;
        return Result::accepted;
    }
    Receipt publishAssignment(std::size_t pad,ValidatedClip& validated,std::uint64_t ep) noexcept {
        auto* slot=freeLease();
        const auto bytes=(validated.data_->left.capacity()+validated.data_->right.capacity())*sizeof(float)+(validated.data_->stream?sizeof(StreamCache):0);
        const auto seq=next_++;
        retire(pad,seq);
        slot->data=std::move(validated.data_);slot->bytes=bytes;slot->retireAt=0;slot->epoch=ep;
        owned_+=bytes;current_[pad]=slot;generation_[pad]=seq;assignmentEpoch_[pad]=ep;
        auto& data=*slot->data;
        push({Kind::assign,pad,seq,seq,ep,{data.left.data(),data.right.data(),data.stream?data.stream->frames():data.left.size(),data.stream.get()},1.f});
        return {Result::accepted,seq};
    }
    enum class Kind {assign,trigger,stop,gain};
    struct Command {Kind kind=Kind::assign;std::size_t pad=0;std::uint64_t seq=0,generation=0,epoch=0;ClipView clip{};float gain=1.f;bool loop=false;PlaybackStyle style=PlaybackStyle::replay;};
    struct Lease {std::unique_ptr<Clip> data;std::size_t bytes=0;std::uint64_t retireAt=0,epoch=0;};
    struct Assignment {ClipView clip{};std::uint64_t generation=0;};
    bool room() const noexcept {return write_.load(std::memory_order_relaxed)-read_.load(std::memory_order_acquire)<capacity;}
    void push(Command c) noexcept {const auto w=write_.load(std::memory_order_relaxed);commands_[w%capacity]=c;write_.store(w+1,std::memory_order_release);}
    Receipt enqueue(Kind k,std::size_t pad,std::uint64_t gen,std::uint64_t ep,float gain,bool loop=false,PlaybackStyle style=PlaybackStyle::replay) noexcept {
        if(!room())return {Result::full};
        if(next_==std::numeric_limits<std::uint64_t>::max())return {Result::exhausted};
        const auto seq=next_++;push({k,pad,seq,gen,ep,{},gain,loop,style});return {Result::accepted,seq};
    }
    void advanceEpoch(std::uint64_t ep) noexcept {
        kernel_.reset();for(auto& a:rt_)a={};rtLast_.fill(0);rtEpoch_=ep;
    }
    Lease* freeLease() noexcept {for(auto& l:leases_)if(!l.data)return &l;return nullptr;}
    void retire(std::size_t pad,std::uint64_t at) noexcept {if(current_[pad])current_[pad]->retireAt=at;current_[pad]=nullptr;}
    const std::size_t budget_;
    std::size_t owned_=0;
    std::uint64_t next_=1;
    std::array<Lease,capacity+padCount> leases_{};
    std::array<Lease*,padCount> current_{};
    std::array<std::uint64_t,padCount> generation_{},assignmentEpoch_{};
    std::array<Command,capacity> commands_{};
    alignas(64) std::atomic<std::uint64_t> write_{0};
    alignas(64) std::atomic<std::uint64_t> read_{0};
    std::atomic<std::uint64_t> stopThrough_{0},epoch_{1};
    PreparedSoundPad kernel_;
    std::array<Assignment,padCount> rt_{};
    std::uint64_t seenStop_=0,rtApplied_=0,rtEpoch_=1;
    PreparedSoundPad::ActiveMask rtMask_=0,rtFaults_=0;
    std::array<std::uint64_t,padCount> rtLast_{};
    std::atomic<std::uint64_t> statusVersion_{0},applied_{0},publishedEpoch_{1};
    std::atomic<PreparedSoundPad::ActiveMask> active_{0},streamFaults_{0};
    std::array<std::atomic<std::uint64_t>,padCount> lastTrigger_{};
};
} // namespace armix::soundpad
