// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

namespace juce { class MemoryBlock; }

// Optional native FX control mailbox hook. The existing FxInstance invokes
// this on the SAME audio callback before its bypass fast path; the callback
// may drain one bounded edit even when an insert is fully bypassed.
// No allocation, lock, dynamic cast, UI or second renderer in this interface.
namespace armix::mixer {
struct RealtimeNativeFxControl {
    virtual ~RealtimeNativeFxControl() = default;
    virtual void consumeRealtimeEdits() noexcept = 0;
    // CONTROL only under detached graph and processor render permits.
    // Advance one bounded settings mailbox step, without rendering PCM.
    // Latest-intent ports need no receipt adapter; FIFO processors override
    // to drain their own completion and transition bookkeeping.
    // This is not a live ACK or permission to run vendor code.
    virtual void settleDetachedStateStep() {
        if(detachedReceiptStep_)detachedReceiptStep_(*this);
        else consumeRealtimeEdits();
    }
    // Registration-time adapter for processors whose approved source must
    // stay byte-identical. The concrete type is known at construction;
    // never use a catalog whitelist or a cast in the live callback.
    template<class Processor>
    void bindDetachedReceiptAdapter() noexcept {
        detachedReceiptStep_=[](RealtimeNativeFxControl& self) noexcept {
            auto& p=static_cast<Processor&>(self);
            typename Processor::Completion completion{};
            (void)p.pollCompletion(completion);
            p.consumeRealtimeEdits();
            (void)p.pollCompletion(completion);
        };
    }
    // Explicit opt-in for native processors ONLY. The callback hook is an
    // exact state/PCM shortcut, not a generic silence detector or VST suspend.
    // On true, normal processBlock would be equivalent and all required
    // observable bookkeeping has advanced. On false, processBlock must run.
    // Never consume an edit in this hook: the normal block owns edit ACKs.
    virtual bool supportsExactIdle() const noexcept {return false;}
    virtual bool tryExactIdle(const float*,const float*,int) noexcept {return false;}
    // CONTROL-queried once when the native FX lease is prepared. Temporal DSP
    // that cannot resume from stale input (Harmony pitch/history/room) must
    // continue processing the actual PCM while its output is bypassed.
    // Ordinary EQ/compressor/vendor FX retain the CPU-saving bypass fast path.
    virtual bool requiresContinuousBypassProcessing() const noexcept {return false;}
    // Immutable prepared wet-only render contract. Bypass and latency faults
    // must silence this effect, never restore its input into an FX return.
    virtual bool bypassToSilence() const noexcept {return false;}
    // Optional exact parked-bypass proof, AUDIO only AFTER onRealtimeBypass
    // and consumeRealtimeEdits. True means processBlock would do no further
    // state, meter, event or timeline work; host retains aligned dry PCM.
    // Default deny. Must become false immediately on wake or new tail work.
    virtual bool canSkipParkedBypass() const noexcept {return false;}
    // AUDIO callback only. A native performer cue can be dangerous when
    // the rack is OFF: while fully bypassed its capture clock stops.
    // Default no-op preserves Compressor/EQ/Harmony and vendor FX behavior.
    virtual void onRealtimeBypass(bool /*requested*/,bool /*fully*/) noexcept {}

    // CONTROL-only lifecycle: after FxInstance accepts this processor, a
    // vendor-state restore must not mutate published audio-owned filters.
    virtual void sealForRealtime() noexcept {}
    // CONTROL-only Show capture guard: pending DSP edits must first be
    // consumed AND acknowledged, otherwise a saved state could be stale.
    virtual bool stateSnapshotQuiescent() const noexcept {return true;}
    // Opt in only when getStateInformation serializes CONTROL-owned or
    // atomic accepted state without touching the live DSP or its lock.
    virtual bool supportsLiveStateSnapshot() const noexcept {return false;}
    // Optional project-persistence snapshot of validated CONTROL-owned authored
    // intent. It can differ from the currently audible DSP state while an edit
    // is pending. Do not use for Show/rack ACK or live PCM state claims.
    virtual bool captureSessionIntentState(juce::MemoryBlock&) {return false;}
    // Only a restore hold may preserve a verified, originally empty blob.
    // An empty result from a real processor still means capture failed.
    virtual bool preservesEmptyStateSnapshot() const noexcept {return false;}
    // CONTROL readback only. A held placeholder may render dry or silence;
    // marking it here must not trip the AUDIO fault or recovery mechanism.
    virtual bool restoreHeldForControl() const noexcept {return false;}

protected:
    // CONTROL-thread only: an edit is outstanding from successful enqueue
    // until its terminal callback receipt is consumed, even during the
    // interval where AUDIO has popped the edit but not pushed completion.
    // Queue emptiness alone cannot prove an accepted snapshot is current.
    // No callback reads/writes this count, and no audio-thread lock or atomic.
    bool trackControlEdit(bool queued) noexcept {
        if(queued)++pendingControlEdits_;
        return queued;
    }
    bool settleControlEdit(bool received) noexcept {
        if(received&&pendingControlEdits_!=0)--pendingControlEdits_;
        return received;
    }
    bool controlEditsSettled() const noexcept {return pendingControlEdits_==0;}
private:
    unsigned pendingControlEdits_=0;
    void (*detachedReceiptStep_)(RealtimeNativeFxControl&) noexcept=nullptr;
};
} // namespace armix::mixer
