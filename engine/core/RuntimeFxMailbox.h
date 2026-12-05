// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <cmath>
#include <memory>
#include <utility>
#include <type_traits>
#include "StereoLatencyDelay.h"
#include "FxLifecyclePolicy.h"

namespace armix::vst {
// CONTROL-owned restart circuit. A valid wet receipt clears only the
// unresolved-episode budget; it cannot erase the rolling launch history.
// No clock, retry accounting or global mixer gate on PCM. Manual remove/
// replace creates a new logical owner; internal PDC migration preserves it.
class RuntimeFxRecoveryBudget final {
public:
    using Clock=std::chrono::steady_clock;
    static constexpr unsigned maxAttempts=3;
    static constexpr unsigned maxLaunchesPerWindow=12;
    static constexpr auto launchWindow=std::chrono::seconds(60);
    bool tryLaunch(Clock::time_point now=Clock::now()) noexcept {
        if(exhausted())return false;
        // The ring retains the last N admitted launches. At the limit,
        // refuse a new launch if the oldest still lies inside the window.
        if(launchCount_==maxLaunchesPerWindow&&now-launches_[next_] < launchWindow){
            rateLatched_=true;
            return false;
        }
        launches_[next_]=now;
        next_=(next_+1)%maxLaunchesPerWindow;
        if(launchCount_<maxLaunchesPerWindow)++launchCount_;
        ++attempts_;return true;
    }
    bool exhausted() const noexcept {return rateLatched_||attempts_>=maxAttempts;}
    void verifiedWet() noexcept {attempts_=0;}
private:
    std::array<Clock::time_point,maxLaunchesPerWindow> launches_{};
    unsigned attempts_=0,launchCount_=0,next_=0;
    bool rateLatched_=false;
};
// Same-build x64 shared-memory ABI. Construct once in the parent before the
// worker maps it; never reset or recycle a mapping while a worker owns it.
// The host has exactly one RT caller; the worker has exactly one DSP caller.
// No pointers, handles, mutexes, allocations or waits cross the PCM boundary.
template<std::size_t MaxFrames>
struct RuntimeFxMailbox final {
    static_assert(MaxFrames>0 && MaxFrames<=8192);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    enum State : std::uint32_t { free, queued, processing, ready, failed };
    struct alignas(64) Slot final {
        std::atomic<std::uint32_t> state{free};
        std::uint32_t frames=0;
        std::uint64_t sequence=0;
        // Same slot ownership as PCM; host request tag, worker duration.
        std::uint64_t profileToken=0,workerNs=0;
        std::array<float,MaxFrames> left{},right{};
    };
    std::array<Slot,2> slots{};
    // Worker-only cursor; bounded chronological dispatch when both slots are queued.
    std::size_t workerCursor=0;
    // AUDIO requests only after its timeline loses an input. DSP acknowledges
    // at a block boundary; only then may AUDIO reclaim slots. No vendor
    // reset, lifecycle call, second instance or shared mutable cursor.
    enum Resync : std::uint32_t { synchronized, parkRequested, parked, resyncFailed };
    // Phase and generation share one lock-free word: a delayed watchdog
    // can never revoke a different park request after an ABA round trip.
    using ResyncTicket=std::uint64_t;
    static_assert(std::atomic<ResyncTicket>::is_always_lock_free);
    std::atomic<ResyncTicket> resync{synchronized};
    static constexpr Resync phaseOf(ResyncTicket t) noexcept {return static_cast<Resync>(t&3u);}
    static constexpr ResyncTicket withPhase(ResyncTicket t,Resync p) noexcept {return (t&~ResyncTicket{3})|p;}
    Resync resyncPhase() const noexcept {return phaseOf(resync.load(std::memory_order_acquire));}
    bool failParkRequest(ResyncTicket ticket) noexcept {
        if(phaseOf(ticket)!=parkRequested)return false;
        return resync.compare_exchange_strong(ticket,withPhase(ticket,resyncFailed),
            std::memory_order_acq_rel,std::memory_order_acquire);
    }
    // Sticky worker-owned revocation: changed vendor PDC cannot publish wet PCM.
    std::atomic<std::uint32_t> latencyChanged{0};
    // CONTROL supervisor or exiting worker revokes this exact generation
    // before termination. Independent of PCM callbacks and vendor latency.
    std::atomic<std::uint32_t> workerRevoked{0};
    bool revoked() const noexcept {
        return workerRevoked.load(std::memory_order_acquire)!=0||
               latencyChanged.load(std::memory_order_acquire)!=0;
    }

    // Worker only. A hung DLL may retain this slot forever, but never owns
    // the parent PCM buffers. No exception crosses this process boundary.
    template<class Process>
    bool tryProcess(Process&& process) noexcept {
        auto ticket=resync.load(std::memory_order_acquire);
        const auto phase=phaseOf(ticket);
        if(phase!=synchronized){
            if(phase==parkRequested){
                workerCursor=0;
                (void)resync.compare_exchange_strong(ticket,withPhase(ticket,parked),std::memory_order_release,std::memory_order_relaxed);
            }
            return false; // no slot access until AUDIO releases the fence
        }
        // Producer uses sequence parity for every policy. Never skip the
        // expected slot: the worker could be preempted between two probes.
        {
            const auto index=workerCursor;
            auto& slot=slots[index];
            auto expected=static_cast<std::uint32_t>(queued);
            if(!slot.state.compare_exchange_strong(expected,processing,
                    std::memory_order_acquire,std::memory_order_relaxed))return false;
            bool ok=slot.frames>0 && slot.frames<=MaxFrames && slot.sequence!=0 &&
                !revoked();
            if(ok)try {
                if constexpr(std::is_invocable_r_v<std::uint64_t,Process&,float*,float*,std::uint32_t,std::uint64_t>)
                    slot.workerNs=process(slot.left.data(),slot.right.data(),slot.frames,slot.profileToken);
                else {slot.profileToken=0;process(slot.left.data(),slot.right.data(),slot.frames);}
            }
            catch(...) {ok=false;}
            // Central mailbox invariant: a revoked generation cannot issue a
            // successful receipt, including notifications during vendor DSP.
            if(revoked())ok=false;
            slot.state.store(ok?ready:failed,std::memory_order_release);
            workerCursor=(index+1)%slots.size();
            return true;
        }
    }
};

// Parent-only adapter; one fixed quantum of transport latency. Its prepared
// dry history is private to the parent, not trusted to the worker. Only the
// previous block's exact receipt may reach output. Late/missing/failed work
// never blocks the graph. Fallback is a prepared operator/host policy, not
// automatic permission to bypass a generator, gate or safety processor.
template<std::size_t MaxFrames>
class RuntimeFxHost final {
public:
    using Mailbox=RuntimeFxMailbox<MaxFrames>;
    enum class Fallback { silence, alignedDry };
    // Preserve every submitted input in order while capacity exists. The
    // strict fixture/legacy contract remains selectable; no extra PDC.
    enum class LatePolicy { strict, preserveTimeline };
    enum class Result { priming, wet, fallback, reprepareRequired };
    enum class Fault : std::uint32_t { none, missedDeadline, workerFailure, invalidPcm, interruptedQuantum, latencyChanged };
    struct Receipt {Result result;bool submitted;std::uint64_t workerToken=0,workerNs=0;};
    // CONTROL construction. Reuse the canonical graph delay for vendor PDC;
    // the transport itself adds exactly one fixed block. No RT allocation.
    RuntimeFxHost(Mailbox& mailbox,std::uint32_t frames,Fallback fallback,
                  std::uint32_t vendorLatency=0,LatePolicy late=LatePolicy::strict)
        : mailbox_(&mailbox),frames_(frames),late_(late),
          vendorLatency_(vendorLatency),totalLatency_(preparedLatency(frames,vendorLatency)),
          invalid_(totalLatency_==0),warmupRemaining_(warmupBlocks()) {
        if(fallback==Fallback::alignedDry)prepareAlignedDry();
    }
    // CONTROL before publication. Reserve exactly two negotiated stereo blocks.
    void prepareAlignedDry() {
        if(invalid_||dry_)return;
        if(vendorLatency_)vendorDryDelay_.prepare(static_cast<int>(vendorLatency_));
        dry_=std::make_unique<float[]>(4u*frames_);
    }
    static constexpr std::uint32_t maxTotalLatency=
        static_cast<std::uint32_t>(armix::dsp::StereoLatencyDelay::maximumSamples);
    static constexpr std::uint32_t preparedLatency(std::uint32_t frames,
                                                    std::uint32_t vendor) noexcept {
        return frames>0&&frames<=MaxFrames&&frames<=maxTotalLatency&&
               vendor<=maxTotalLatency-frames?frames+vendor:0;
    }
    RuntimeFxHost(const RuntimeFxHost&)=delete;
    RuntimeFxHost& operator=(const RuntimeFxHost&)=delete;
    using WakeNotification=void(*)(void*) noexcept;
    // Set before publication or at the exclusive mailbox adoption boundary.
    void setWakeNotification(WakeNotification notify,void* context) noexcept {wake_=notify;wakeContext_=context;}
    std::uint32_t latencySamples() const noexcept {return totalLatency_;}
    Fault fault() const noexcept {return fault_.load(std::memory_order_acquire);}
    // AUDIO boundary only. CONTROL prepares a FRESH worker + mapping and
    // publishes that owner through the existing graph lifetime mechanism.
    // Old memory must remain mapped until readers retire; never recycle it.
    // The private dry timeline continues across the replacement.
    bool replaceFaultedMailbox(Mailbox& fresh,std::uint32_t vendorLatency=0) noexcept {
        // A changed vendor latency requires the canonical graph/PDC reprepare.
        // CONTROL can prepare a replacement while no PCM callbacks occur.
        // Observe the old generation's revocation before checking the fault;
        // do not require an extra callback to discard an already dead worker.
        observeRevocation();
        if(invalid_||vendorLatency!=vendorLatency_||fault()==Fault::none||&fresh==mailbox_||
           fresh.revoked())return false;
        for(auto& slot:fresh.slots)
            if(slot.state.load(std::memory_order_acquire)!=Mailbox::free)return false;
        mailbox_=&fresh;sequence_=1;warmupRemaining_=warmupBlocks();
        fault_.store(Fault::none,std::memory_order_release);
        return true;
    }
    // AUDIO or exclusive detached render owner only. A returned DSP block
    // proves the worker is no longer touching these slots. Failed/nonfinite
    // vendor output is NOT reclassified as a harmless transport gap.
    bool resumeParkedTimeline() noexcept {
        if(invalid_||fault()!=Fault::missedDeadline)return false;
        const auto ticket=mailbox_->resync.load(std::memory_order_acquire);
        if(Mailbox::phaseOf(ticket)!=Mailbox::parked||mailbox_->revoked())return false;
        for(auto& slot:mailbox_->slots){
            const auto state=slot.state.load(std::memory_order_acquire);
            Fault failure=Fault::none;
            if(state==Mailbox::failed||state==Mailbox::processing)failure=Fault::workerFailure;
            else if(state==Mailbox::ready&&(slot.frames!=frames_||
                    !armix::rt::finiteStereo(slot.left.data(),slot.right.data(),static_cast<int>(frames_))))
                failure=Fault::invalidPcm;
            if(failure!=Fault::none){
                fault_.store(failure,std::memory_order_release);
                mailbox_->resync.store(Mailbox::withPhase(ticket,Mailbox::resyncFailed),std::memory_order_release);
                return false;
            }
        }
        for(auto& slot:mailbox_->slots)slot.state.store(Mailbox::free,std::memory_order_relaxed);
        sequence_=1;warmupRemaining_=warmupBlocks();
        // Keep the private dry PDC timeline and plugin state. Missing input
        // cannot be reconstructed; discard old wet and refill declared delay.
        fault_.store(Fault::none,std::memory_order_release);
        mailbox_->resync.store(Mailbox::withPhase(ticket,Mailbox::synchronized),std::memory_order_release);
        return true;
    }
    // AUDIO only. Retire the old wet timeline and refill dry history with
    // fresh input after an unsupported callback period. Never expose stale PCM.
    bool interruptTimeline() noexcept {
        if(invalid_)return false;
        historyValid_=false;
        dryWarmupRemaining_=vendorLatency_;
        fault_.store(Fault::interruptedQuantum,std::memory_order_release);
        return true;
    }
    Receipt render(float* left,float* right,std::uint32_t frames,std::uint64_t profileToken=0) noexcept {
        if(invalid_||frames!=frames_||sequence_==std::numeric_limits<std::uint64_t>::max()) {
            invalid_=true;
            std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);
            return {Result::reprepareRequired,false};
        }
        (void)resumeParkedTimeline();
        auto* currentL=dry_?dry_.get()+2u*historyIndex_*frames_:nullptr;
        auto* previousL=dry_?dry_.get()+2u*(historyIndex_^1u)*frames_:nullptr;
        if(currentL){
            std::copy_n(left,frames,currentL);
            std::copy_n(right,frames,currentL+frames_);
        }
        // Keep a valid previous receipt owned until current input has been
        // submitted. The other slot is free; the worker cannot touch READY.
        // This removes the input->scratch->mailbox copy for silence policy.
        typename Mailbox::Slot* wetSlot=nullptr;
        bool validReceipt=false;
        auto failure=Fault::none;
        observeRevocation();
        // Only the parent changes READY/FAILED to FREE. Never steal a
        // processing slot; cancellation of queued work uses CAS.
        const bool preserve=late_==LatePolicy::preserveTimeline;
        // Sequence parity reserves the next slot; consume older receipts
        // first so even late completed blocks advance vendor warmup in order.
        if(fault()==Fault::none)for(std::size_t n=0;n<mailbox_->slots.size();++n) {
            const auto index=preserve&&sequence_>=3?(sequence_-3+n)%mailbox_->slots.size():n;
            auto& slot=mailbox_->slots[index];
            const auto state=slot.state.load(std::memory_order_acquire);
            if(state==Mailbox::ready||state==Mailbox::failed) {
                if(!validReceipt&&state==Mailbox::ready&&sequence_>1&&
                    slot.sequence==sequence_-1&&slot.frames==frames) {
                    if(armix::rt::finiteStereo(slot.left.data(),slot.right.data(),static_cast<int>(frames))){
                        validReceipt=true;
                        // New vendor delay history must fill before wet
                        // re-entry. Keep aligned dry/silence while feeding.
                        if(warmupRemaining_)--warmupRemaining_;
                        else wetSlot=&slot;
                    }else failure=Fault::invalidPcm;
                }else if(state==Mailbox::ready&&preserve&&sequence_>2&&slot.sequence==sequence_-2&&slot.frames==frames){
                    // A late receipt is never emitted, but its input WAS
                    // processed. Preserve the stateful chronology.
                    if(!armix::rt::finiteStereo(slot.left.data(),slot.right.data(),static_cast<int>(frames)))
                        failure=Fault::invalidPcm;
                    else if(warmupRemaining_)--warmupRemaining_;
                }else if(state==Mailbox::failed&&sequence_>1&&
                         (slot.sequence==sequence_-1||(preserve&&sequence_>2&&slot.sequence==sequence_-2)))
                    failure=Fault::workerFailure;
                if(wetSlot!=&slot)slot.state.store(Mailbox::free,std::memory_order_release);
            }else if(state==Mailbox::queued&&!preserve) {
                auto expected=static_cast<std::uint32_t>(Mailbox::queued);
                (void)slot.state.compare_exchange_strong(expected,Mailbox::free,
                    std::memory_order_acq_rel,std::memory_order_relaxed);
            }
        }
        // The worker may revoke its latency AFTER our initial flag read but
        // BEFORE publishing READY/FAILED. Acquire the flag again after slot
        // acquisition, so the notification cannot be mistaken for valid wet
        // PCM or a mere worker deadline/failure. Release only a parent-owned
        // READY slot; never reclaim a worker-owned PROCESSING slot.
        const auto revokeWet=[&]() noexcept {
            observeRevocation();
            if(fault()==Fault::none)return;
            if(wetSlot){
                wetSlot->state.store(Mailbox::free,std::memory_order_release);
                wetSlot=nullptr;
            }
        };
        if(fault()==Fault::none)revokeWet();
        // A late output alone is not a broken plugin. With preservation
        // enabled, feed the next input if the chronological slot is free.
        // Only actual failure or exhausted capacity interrupts the timeline.
        if(fault()==Fault::none&&failure!=Fault::none)
            fault_.store(failure,std::memory_order_release);
        if(fault()==Fault::none&&!preserve&&sequence_>1&&!validReceipt)
            fault_.store(Fault::missedDeadline,std::memory_order_release);
        bool submitted=false;
        if(fault()==Fault::none)for(std::size_t n=0;n<mailbox_->slots.size();++n) {
            if(n!=(sequence_-1)%mailbox_->slots.size())continue;
            auto& slot=mailbox_->slots[n];
            if(slot.state.load(std::memory_order_acquire)!=Mailbox::free)continue;
            slot.frames=frames;slot.sequence=sequence_;
            slot.profileToken=profileToken;slot.workerNs=0;
            std::copy_n(left,frames,slot.left.data());
            std::copy_n(right,frames,slot.right.data());
            slot.state.store(Mailbox::queued,std::memory_order_release);
            submitted=true;
            if(wake_&&wakeContext_)wake_(wakeContext_);
            break;
        }
        if(preserve&&fault()==Fault::none&&!submitted){
            fault_.store(Fault::missedDeadline,std::memory_order_release);
            const auto ticket=mailbox_->resync.load(std::memory_order_relaxed);
            mailbox_->resync.store(Mailbox::withPhase(ticket+4,Mailbox::parkRequested),std::memory_order_release);
            if(wake_&&wakeContext_)wake_(wakeContext_);
        }
        // Submit undelayed input to the worker first. Maintain a separate
        // chronological dry timeline in the parent even while wet is healthy
        // or the worker is dead. Previous block + vendor delay == total PDC.
        if(currentL&&vendorDryDelay_.active()){
            auto* currentR=currentL+frames_;
            for(std::uint32_t i=0;i<frames;++i)
                vendorDryDelay_.process(currentL[i],currentR[i]);
            const auto stale=std::min(dryWarmupRemaining_,frames);
            if(stale){
                std::fill_n(currentL,stale,0.f);
                std::fill_n(currentR,stale,0.f);
                dryWarmupRemaining_-=stale;
            }
        }
        const bool priming=!historyValid_;
        // A control-thread vendor notification may also arrive during the
        // bounded submission/dry-history work. Linearize wet admission at
        // the last acquire before copying the immutable receipt.
        if(wetSlot)revokeWet();
        std::uint64_t workerToken=0,workerNs=0;
        if(wetSlot){
            // Only final accepted exact-sequence wet receipts, never stale work.
            if(profileToken&&wetSlot->profileToken==profileToken){workerToken=profileToken;workerNs=wetSlot->workerNs;}
            std::copy_n(wetSlot->left.data(),frames,left);
            std::copy_n(wetSlot->right.data(),frames,right);
            wetSlot->state.store(Mailbox::free,std::memory_order_release);
        }else if(historyValid_&&previousL) {
            std::copy_n(previousL,frames,left);
            std::copy_n(previousL+frames_,frames,right);
        }else {std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);}
        historyValid_=true;historyIndex_^=1u;
        if(fault()==Fault::none)++sequence_;
        return {priming?Result::priming:wetSlot?Result::wet:Result::fallback,submitted,workerToken,workerNs};
    }
private:
    // AUDIO only. Never touch the worker's PROCESSING slot or reset the
    // private aligned-dry history when a CONTROL generation is revoked.
    void observeRevocation() noexcept {
        if(fault()!=Fault::none)return;
        if(mailbox_->workerRevoked.load(std::memory_order_acquire))
            fault_.store(Fault::workerFailure,std::memory_order_release);
        else if(mailbox_->latencyChanged.load(std::memory_order_acquire))
            fault_.store(Fault::latencyChanged,std::memory_order_release);
    }
    Mailbox* mailbox_;
    const std::uint32_t frames_;
    const LatePolicy late_;
    WakeNotification wake_=nullptr;
    void* wakeContext_=nullptr;
    const std::uint32_t vendorLatency_,totalLatency_;
    bool invalid_;
    std::uint32_t warmupBlocks() const noexcept {
        return totalLatency_?vendorLatency_/frames_+(vendorLatency_%frames_!=0):0;
    }
    std::uint32_t warmupRemaining_=0;
    armix::dsp::StereoLatencyDelay vendorDryDelay_;
    std::atomic<Fault> fault_{Fault::none};
    static_assert(std::atomic<Fault>::is_always_lock_free);
    std::uint64_t sequence_=1;
    unsigned historyIndex_=0;
    bool historyValid_=false;
    std::uint32_t dryWarmupRemaining_=0;
    std::unique_ptr<float[]> dry_; // CONTROL allocation only when needed
};

// AUDIO-only segmentation of a variable callback into a fixed vendor
// quantum. Two stereo blocks sized to the *prepared* period, not MaxFrames.
// The extra block gives a real asynchronous worker one full quantum to
// return its previous receipt even when the current callback straddles a
// quantum boundary. No waits/allocations or sample-rate changes on AUDIO.
template<std::size_t MaxFrames>
class RuntimeFxQuantumAdapter final {
public:
    explicit RuntimeFxQuantumAdapter(std::uint32_t quantum)
        : quantum_(quantum>0&&quantum<=MaxFrames?quantum:0),
          storage_(quantum_?std::make_unique<float[]>(4u*quantum_):nullptr) {
        if(quantum_){
            inputL_=storage_.get();inputR_=inputL_+quantum_;
            outputL_=inputR_+quantum_;outputR_=outputL_+quantum_;
        }
    }
    static constexpr std::uint32_t preparedLatency(std::uint32_t quantum,
                                                    std::uint32_t vendor) noexcept {
        using Host=RuntimeFxHost<MaxFrames>;
        return quantum>0&&quantum<=MaxFrames&&quantum<=Host::maxTotalLatency/2&&
            vendor<=Host::maxTotalLatency-2*quantum?2*quantum+vendor:0;
    }
    // Only the negotiated maximum is admitted; larger calls require new
    // graph preparation. A zero-length host callback does not alter time.
    template<class RenderQuantum>
    bool render(float* left,float* right,std::uint32_t frames,RenderQuantum&& renderQuantum) noexcept {
        if(!quantum_||frames>quantum_)return false;
        std::uint32_t cursor=0;
        while(cursor<frames){
            const auto count=std::min(frames-cursor,quantum_-position_);
            // Store input before overwriting the caller's buffers.
            std::copy_n(left+cursor,count,inputL_+position_);
            std::copy_n(right+cursor,count,inputR_+position_);
            std::copy_n(outputL_+position_,count,left+cursor);
            std::copy_n(outputR_+position_,count,right+cursor);
            cursor+=count;position_+=count;
            if(position_==quantum_){
                renderQuantum(inputL_,inputR_);
                std::swap(inputL_,outputL_);std::swap(inputR_,outputR_);
                position_=0;
            }
        }
        return true;
    }
    void reset() noexcept {
        if(storage_)std::fill_n(storage_.get(),4u*quantum_,0.f);
        position_=0;
    }
private:
    const std::uint32_t quantum_;
    std::unique_ptr<float[]> storage_;
    float *inputL_=nullptr,*inputR_=nullptr,*outputL_=nullptr,*outputR_=nullptr;
    std::uint32_t position_=0;
};
} // namespace armix::vst
