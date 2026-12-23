// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <string_view>

namespace armix::device {

/** Passive recovery reuses the exact approved backend. Shared, low-latency
    shared, and Exclusive are separate profiles, never fallback aliases. */
struct DirectWasapiRecoveryMode final {
    static constexpr bool supported(std::string_view name) noexcept {
        return name == "Windows Audio"
            || name == "Windows Audio (Low Latency Mode)"
            || name == "Windows Audio (Exclusive Mode)";
    }
    static constexpr bool same(std::string_view approved, std::string_view active) noexcept {
        return supported(approved) && approved == active;
    }
};

// Graph-only MON continuation may use a verified WASAPI source on the same
// device epoch. It is not permission to re-open an endpoint after hotplug.
constexpr bool sameWasapiMonitorSource(std::string_view capturedBackend,
        std::string_view activeBackend,std::uint64_t capturedEpoch,std::uint64_t activeEpoch,
        std::wstring_view capturedEndpoint,std::wstring_view activeEndpoint) noexcept {
    return DirectWasapiRecoveryMode::same(capturedBackend,activeBackend)&&
        capturedEpoch!=0&&capturedEpoch==activeEpoch&&!capturedEndpoint.empty()&&
        capturedEndpoint==activeEndpoint;
}

// UI/display power is deliberately NOT audio power. These notifications must
// never change the operator's mixer graph, MAIN intent or driver selection.
enum class NativePowerEvent : std::uint8_t {
    displayOff, displayOn, systemSuspend, systemResume
};
struct AudioPowerPolicy final {
    static constexpr bool inspectDevice(NativePowerEvent event) noexcept {
        return event == NativePowerEvent::systemResume;
    }
    static constexpr bool changeMixerIntent(NativePowerEvent) noexcept {
        return false;
    }
};

// Desired MAIN/monitoring state belongs to the operator, not the JUCE device
// callback lifetime. Only a user mute/explicit stop clears it. Hardware loss
// gates physical output separately; same verified endpoint may resume later.
// A real MAIN mute and a safety feedback latch remain independent of this.
class OutputContinuityIntent final {
public:
    void operatorRequested(bool active) noexcept {
        desired_.store(active, std::memory_order_release);
        interrupted_.store(false, std::memory_order_release);
    }
    void deviceInterrupted() noexcept {
        if (desired_.load(std::memory_order_acquire))
            interrupted_.store(true, std::memory_order_release);
    }
    void deviceRecovered() noexcept {
        interrupted_.store(false, std::memory_order_release);
    }
    bool desired() const noexcept {
        return desired_.load(std::memory_order_acquire);
    }
    bool interrupted() const noexcept {
        return interrupted_.load(std::memory_order_acquire);
    }
    // CONTROL-only temporary capture mute: a later operator STOP always wins,
    // even when the driver and routing revision did not change.
    // A previously armed epoch is an authorization lease, not a new START.
    // Driver STOP/START needs the separate verified device-rebind path.
    bool mayResumeVerifiedEpoch(std::uint64_t authorizedEpoch,
                                std::uint64_t currentEpoch,
                                bool operatorMuted) const noexcept {
        return authorizedEpoch!=0 && authorizedEpoch==currentEpoch &&
            !operatorMuted && desired() && !interrupted();
    }
    bool mayResumeTemporaryMute(bool wasArmed, bool sameRoute,
                                bool operatorMuted) const noexcept {
        return wasArmed && sameRoute && !operatorMuted && desired() && !interrupted();
    }
private:
    std::atomic<bool> desired_{false}, interrupted_{false};
};

// CONTROL-only liveness observation. An entry into a vendor callback is
// not proof that the block returned. A long UI pause must not invent a
// stall, nor clear an already confirmed stall without a completed block.
class CallbackProgressWatch final {
public:
    bool observe(std::uint64_t now,std::uint64_t completed,bool eligible,
                 bool inFlight=false) noexcept {
        // A revoked route/device is not proof that its previous callback
        // exited. Keep watching the existing render owner until it releases.
        if(!eligible && !inFlight) { reset();return false; }
        if(!observed_ || completed!=completed_) {
            observed_=true;stalled_=false;progressMs_=now;
        } else if(!stalled_) {
            if(now<tickMs_ || now-tickMs_>1500)
                progressMs_=now;
            else if(now>=progressMs_ && now-progressMs_>=3500)
                stalled_=true;
        }
        tickMs_=now;completed_=completed;
        return stalled_;
    }
    // JUCE stop() flushes pending callback calls before returning. Never
    // initiate an automatic synchronous lifecycle transaction on CONTROL
    // while a confirmed stalled callback still owns the render permit.
    // This is containment, not proof that a vendor call is otherwise safe.
    bool blocksDriverLifecycle(bool inFlight) const noexcept {
        return stalled_ && inFlight;
    }
    void reset() noexcept {
        observed_=false;stalled_=false;tickMs_=progressMs_=completed_=0;
    }
private:
    bool observed_=false,stalled_=false;
    std::uint64_t tickMs_=0,progressMs_=0,completed_=0;
};

// A first-run retry consumes one debounced OS arrival. It is eligible only
// before the operator applies a setup or any workspace claims the binding.
enum class FirstPlaybackArrival { wait, discard, inspect };
constexpr FirstPlaybackArrival firstPlaybackArrival(std::uint64_t now,std::uint64_t seen,
        bool pristineAndAutomatic,bool availableForOpen,std::uint64_t lastAttempt=0) noexcept {
    if(!seen)return FirstPlaybackArrival::wait;
    if(!pristineAndAutomatic||now<seen||now-seen>8000)return FirstPlaybackArrival::discard;
    // Re-enumerating a USB driver can produce a new OS notification.
    // Cap those failure loops without disabling a later genuine reconnect.
    if(!availableForOpen||now-seen<1000||(lastAttempt&&
       (now<lastAttempt||now-lastAttempt<5000)))return FirstPlaybackArrival::wait;
    return FirstPlaybackArrival::inspect;
}

// A device epoch is disposable; the accepted mixer workspace and selected
// programme are not. This proof grants only permission to carry intent,
// never a producer ticket or permission to open a different driver.
constexpr bool mayCarrySecondaryAcrossDeviceEpoch(
        std::uint64_t capturedEpoch, std::uint64_t retainedEpoch,
        std::uint64_t liveEpoch, std::uint64_t capturedWorkspace,
        std::uint64_t liveWorkspace, std::uint64_t capturedSource,
        std::uint64_t selectedSource) noexcept {
    return capturedEpoch!=0 && retainedEpoch==capturedEpoch &&
        liveEpoch!=0 && liveEpoch!=capturedEpoch &&
        capturedWorkspace!=0 && capturedWorkspace==liveWorkspace &&
        capturedSource==selectedSource;
}

// The captured offline workspace owns monotonically allocated ChannelIds.
// A committed edit advances its revision but does not change that identity.
// A different workspace, removed source, or changed retained owner must not
// carry the old broadcast authorization. Source 0 is the MAIN programme.
constexpr bool mayCarryOfflineSecondaryProgramme(
        bool sameWorkspace,std::uint64_t capturedEpoch,
        std::uint64_t retainedEpoch,std::uint64_t source,
        bool sourceEligible) noexcept {
    return sameWorkspace && capturedEpoch!=0 && capturedEpoch==retainedEpoch &&
        (source==0 || sourceEligible);
}

// Secondary output authorization is captured BEFORE a primary render, not
// when its PCM eventually arrives at the independent sink. One CONTROL
// writer prepares/authorizes; callback/device faults may revoke concurrently.
// SC operations intentionally pair with the producer/consumer lease counts:
// after revoke, a reader that still holds the old ticket cannot enter the
// ring, and one that entered earlier must be visible to the reset owner.
class SecondaryOutputGeneration final {
public:
    using Ticket=std::uint64_t;
    Ticket beginRearm() noexcept {return generation_.fetch_add(1)+1;}
    void revoke() noexcept {generation_.fetch_add(1);}
    bool current(Ticket ticket) const noexcept {
        return ticket!=0&&generation_.load()==ticket;
    }
    bool authorize(Ticket ticket) noexcept {
        if(!current(ticket))return false;
        authorized_.store(ticket);
        return valid(ticket); // concurrent revoke wins, even after publication
    }
    bool valid(Ticket ticket) const noexcept {
        return ticket!=0&&authorized_.load()==ticket&&generation_.load()==ticket;
    }
    Ticket capture() const noexcept {
        const auto ticket=authorized_.load();
        return current(ticket)?ticket:0;
    }
private:
    static_assert(std::atomic<Ticket>::is_always_lock_free);
    std::atomic<Ticket> generation_{1},authorized_{0};
};

// A saved CONNECT-only preference is distinct from a previously playing
// output. A temporary MAIN hold must not downgrade the latter to CONNECT.
enum class ColdMonitorAction { wait, prepare, resume };
constexpr ColdMonitorAction coldMonitorAction(bool autoResume, bool outputHeld,
        bool mainEnabled, bool mainObserved) noexcept {
    if(!autoResume)return ColdMonitorAction::prepare;
    return !outputHeld&&mainEnabled&&mainObserved?
        ColdMonitorAction::resume:ColdMonitorAction::wait;
}

// Counts from the exact sink generation, not "device open" or raw callbacks.
// A block of legitimate input silence counts; ASRC priming/starvation do not.
constexpr bool secondaryOutputRenderedPcm(std::uint64_t pushed,std::uint64_t rendered,
        std::uint64_t priming,std::uint64_t underflow) noexcept {
    return pushed>0&&rendered>priming&&rendered-priming>underflow;
}
enum class ColdMonitorReceipt { waiting, playing, retry, superseded };
struct ColdMonitorAttempt {
    std::uint64_t ticket,epoch,deadline;
    constexpr ColdMonitorReceipt poll(std::uint64_t currentTicket,std::uint64_t currentEpoch,
                                      std::uint64_t now,bool rendered) const noexcept {
        if(currentTicket&&currentTicket!=ticket)return ColdMonitorReceipt::superseded;
        if(currentEpoch!=epoch||!currentTicket)return ColdMonitorReceipt::retry;
        if(rendered)return ColdMonitorReceipt::playing;
        return now>=deadline?ColdMonitorReceipt::retry:ColdMonitorReceipt::waiting;
    }
};

// Presentation only. A verified device may still have a failed MAIN gate.
// PCM amplitude is not device health; intentional MUTE or SOURCE NONE
// must not be mistaken for a failed MAIN.
constexpr bool audioRecoveryNeedsSetup(bool endpointLost,bool mainExpected,
        bool mainEnabled,bool operatorMuted,bool masterMuted,bool outputPinsMissing,
        bool callbackStalled=false,bool directRecoveryExhausted=false) noexcept {
    // A latched monitor flag is not proof of callback progress. A real
    // driver fault is actionable even when MAIN was deliberately muted.
    return endpointLost || callbackStalled || directRecoveryExhausted ||
        (!operatorMuted&&!masterMuted&&(outputPinsMissing || (mainExpected&&!mainEnabled)));
}
// A cold saved Show can fail for hardware or unavailable FX. The temporary
// media path never authorizes a new endpoint, restores old plug-ins or
// overrides saved STOP. An FX-rescue graph is explicitly not an autosave
// replacement, even after the listener adjusts its temporary volume.
enum class CheckpointMediaRescue : std::uint8_t { none, deviceRemap, savedFx };
constexpr CheckpointMediaRescue coldCheckpointMediaRescue(bool fromVerifiedHead,
        bool selectedOutputVerified,bool pristine,bool outputIntended,bool vendorBarrier,
        CheckpointMediaRescue cause) noexcept {
    return fromVerifiedHead&&selectedOutputVerified&&pristine&&outputIntended&&
        !vendorBarrier?cause:CheckpointMediaRescue::none;
}
constexpr bool temporaryCheckpointMayAutosave(CheckpointMediaRescue cause) noexcept {
    return cause==CheckpointMediaRescue::deviceRemap;
}

// CONTROL-only observation of already published native meter and driver
// receipts. A single zero amplitude is never a fault. No new PCM pass,
// callback lock, route mutation, or endpoint selection originates here.
class MixerSignalPathRecoveryPolicy final {
public:
    enum class Stage : std::uint8_t { none, outputNotArmed, mainSinkUnavailable,
        directSourceToMainSilent, mainToDriverSilent };
    struct Sample {
        std::uint64_t epoch=0,graph=0,completedCallbacks=0;
        bool meterCurrent=false,callbackHealthy=false,mainExpected=false,mainArmed=false;
        bool intentionallySilent=false,alternateMain=false,mainSinkUnavailable=false;
        bool directSourceExpected=false;
        float directSourcePeak=0.f,nativeMainPeak=0.f,postMainPeak=0.f,driverPeak=0.f;
    };
    static Stage classify(const Sample& s) noexcept {
        constexpr float signal=.003f, silence=.00001f;
        if(!s.epoch||!s.graph||!s.completedCallbacks||!s.meterCurrent||
           !s.callbackHealthy||!s.mainExpected||s.intentionallySilent||
           s.alternateMain)return Stage::none;
        const auto positive=[](float value){return std::isfinite(value)&&value>=signal;};
        const auto zero=[](float value){return std::isfinite(value)&&value>=0.f&&value<=silence;};
        // Missing physical MAIN readback is a mapping fault, independently
        // of a healthy MON or EXT destination carrying programme PCM.
        if(s.mainSinkUnavailable)return Stage::mainSinkUnavailable;
        if(!s.mainArmed)
            return positive(s.nativeMainPeak)?Stage::outputNotArmed:Stage::none;
        if(!zero(s.driverPeak))return Stage::none;
        if(positive(s.postMainPeak))return Stage::mainToDriverSilent;
        // Only an observed, direct, unmuted and uncomplicated INPUT->MAIN
        // path qualifies. Deliberate SOURCE ONLY, solo, zero fader or an FX
        // that may intentionally suppress programme do not qualify.
        if(s.directSourceExpected&&positive(s.directSourcePeak)&&zero(s.nativeMainPeak))
            return Stage::directSourceToMainSilent;
        return Stage::none;
    }
    Stage observe(std::uint64_t now,const Sample& sample) noexcept {
        if(sample.epoch!=epoch_||sample.graph!=graph_||now<lastTick_||
           now-lastTick_>750||sample.completedCallbacks<callbacks_){
            reset();epoch_=sample.epoch;graph_=sample.graph;
            lastTick_=now;callbacks_=sample.completedCallbacks;
            return Stage::none;
        }
        if(!sample.completedCallbacks||sample.completedCallbacks==callbacks_){
            // A stalled callback or absent fresh receipt cannot accumulate
            // positive evidence; quiet until the watchdog owns recovery.
            candidate_=Stage::none;since_=0;return Stage::none;
        }
        callbacks_=sample.completedCallbacks;lastTick_=now;
        const auto stage=classify(sample);
        if(stage==Stage::none){
            candidate_=Stage::none;since_=0;
            if(!quietSince_)quietSince_=now;
            if(now-quietSince_>=4000){announced_=Stage::none;repairAttempted_=false;}
            return Stage::none;
        }
        quietSince_=0;
        if(stage!=candidate_){candidate_=stage;since_=now;return Stage::none;}
        if(stage==announced_||now-since_<1800)return Stage::none;
        // A changing fault may be actionable, but do not machine-gun speech.
        if(spoken_&&now-lastSpoken_<12000)return Stage::none;
        return stage;
    }
    // The host may requeue its existing verified MAIN arm owner once per
    // episode. The policy itself never grants output/device authorization.
    bool takeOutputArmRepair(Stage stage) noexcept {
        if(stage!=Stage::outputNotArmed||stage!=candidate_||repairAttempted_)return false;
        repairAttempted_=true;
        return true;
    }
    void acknowledge(Stage stage,std::uint64_t now) noexcept {
        if(stage==Stage::none||stage!=candidate_)return;
        announced_=stage;spoken_=true;lastSpoken_=now;
    }
private:
    void reset() noexcept {candidate_=announced_=Stage::none;since_=quietSince_=0;repairAttempted_=false;}
    std::uint64_t epoch_=0,graph_=0,lastTick_=0,callbacks_=0,since_=0,quietSince_=0,lastSpoken_=0;
    Stage candidate_=Stage::none,announced_=Stage::none;
    bool spoken_=false,repairAttempted_=false;
};

// One offer per sustained fault; the native session receipt governs whether
// it may actually open Audio I/O. No hardware calls or PCM mutation.
class AudioRecoveryOffer final {
public:
    std::uint64_t observe(std::uint64_t now,bool needsSetup,bool eligible,bool deviceLost=false) noexcept {
        if(!needsSetup){tracking_=false;offered_=false;return 0;}
        if(!eligible){if(!offered_)tracking_=false;return 0;}
        if(!tracking_){tracking_=true;since_=now;++episode_;}
        if(now>=since_ && now-since_>=(deviceLost?1000u:1500u))offered_=true;
        return offered_?episode_:0;
    }
private:
    bool tracking_=false,offered_=false;
    std::uint64_t since_=0,episode_=0;
};

// A render endpoint can become ACTIVE after a generic device-list hint.
// Keep the progress baseline for an open episode, but let the newer event
// have its own settling window. This does not grant another driver retry.
inline void refreshEndpointArrival(std::uint64_t& arrivalAt,
                                   std::uint64_t& callbackBaseline,
                                   std::uint64_t now,
                                   std::uint64_t completedCallbacks) noexcept {
    if(!arrivalAt||now-arrivalAt>8000)callbackBaseline=completedCallbacks;
    arrivalAt=now;
}

// Zero means no reopen has been attempted, not a timestamp at boot.
constexpr bool retainedReopenWindowExpired(std::uint64_t now,std::uint64_t lastReopen) noexcept {
    return lastReopen&&now>=lastReopen&&now-lastReopen>=8000;
}

// A broad PnP/JUCE notification may be an echo of our own reopen (or
// an unrelated USB device). Never slide an existing episode or replenish
// its attempts just because more generic notifications arrived.
constexpr bool mayStartGenericEndpointArrival(std::uint64_t now,
                                              std::uint64_t arrivalAt,
                                              std::uint64_t lastReopen) noexcept {
    return (!arrivalAt||(now>=arrivalAt&&now-arrivalAt>8000)) &&
           (!lastReopen||retainedReopenWindowExpired(now,lastReopen));
}

// CONTROL-thread scheduler: event-driven, non-blocking and generation-safe.
// A device can be absent for hours; never exhaust all attempts permanently,
// spin on each 12Hz tick, or substitute the Windows default audio endpoint.
class AudioContinuityRetry final {
public:
    void fault(std::uint64_t now) noexcept {
        if (pending_) return;
        pending_ = true;
        attempts_ = 0;
        dueMs_ = now + 350;
        ++generation_;
    }
    void endpointReturned(std::uint64_t now) noexcept {
        if (!pending_) return;
        const auto settled = now > UINT64_MAX - 350 ? UINT64_MAX : now + 350;
        // Arrival can accelerate slow backoff, never postpone a queued
        // attempt every time Windows repeats an ACTIVE notification.
        if(settled<dueMs_)dueMs_=settled;
    }
    bool due(std::uint64_t now) const noexcept {
        return pending_ && now >= dueMs_;
    }
    void failed(std::uint64_t now) noexcept {
        if (!pending_) return;
        if(attempts_<4)++attempts_; // saturate after reaching the steady 30s cadence
        const auto waitMs = attempts_ == 1 ? 1000ull
            : attempts_ == 2 ? 3000ull
            : attempts_ == 3 ? 8000ull : 30000ull;
        dueMs_ = now > UINT64_MAX - waitMs ? UINT64_MAX : now + waitMs;
    }
    void recovered() noexcept { cancel(); }
    void cancel() noexcept {
        ++generation_;
        pending_ = false;
        attempts_ = 0;
        dueMs_ = 0;
    }
    bool pending() const noexcept { return pending_; }
    unsigned attempts() const noexcept { return attempts_; }
    std::uint64_t generation() const noexcept { return generation_; }
private:
    bool pending_ = false;
    unsigned attempts_ = 0;
    std::uint64_t generation_ = 0, dueMs_ = 0;
};
} // namespace armix::device
