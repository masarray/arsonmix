// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MultibandCore.h"
#include "../FxSpsc.h"
#include <atomic>

namespace armix::builtin_fx::multiband {
// Single CONTROL producer/consumer; single AUDIO consumer/producer.
// Lifecycle prepare only before publication or after graph retirement and
// draining completions/telemetry. Accepted readback is CONTROL-owned, advanced
// only from an actual AUDIO ACK. Revision and graph generation fence edits.
class Binding final {
public:
    struct Ack {
        std::uint64_t generation=0,revision=0;
        Settings settings{};
        bool applied=false;
    };
    struct Snapshot {
        std::uint64_t generation=0;
        Meter meter{};
    };
    bool prepare(const Settings& settings,double rate,std::uint64_t generation) noexcept {
        if(!generation||!quiescent()||!telemetry_.empty())return false;
        Prepared packet;
        if(!Core::prepareSettings(settings,rate,1,packet)||!core_.prepare(packet))return false;
        rate_=rate;generation_=generation;accepted_=settings;acceptedRevision_=submittedRevision_=appliedRevision_=1;
        interval_=static_cast<std::uint64_t>(std::max(1.,rate/30.));
        nextTelemetry_=0;window_={};resetHolds_.store(false,std::memory_order_relaxed);return true;
    }
    // Entire desired setting set (e.g. linked transaction) is prevalidated.
    // On full queue, caller may coalesce latest intent and retry off RT.
    bool submit(const Settings& settings,std::uint64_t generation,std::uint64_t revision) noexcept {
        if(!generation_||generation!=generation_||revision<=submittedRevision_)return false;
        Edit e;e.generation=generation;e.revision=revision;e.settings=settings;
        if(!Core::prepareSettings(settings,rate_,revision,e.prepared)||!edits_.push(e))return false;
        submittedRevision_=revision;++outstanding_;return true;
    }
    bool pollAck(Ack& ack) noexcept {
        if(!acks_.pop(ack))return false;
        --outstanding_;
        if(ack.applied&&ack.generation==generation_&&ack.revision>acceptedRevision_){
            accepted_=ack.settings;acceptedRevision_=ack.revision;
        }
        return true;
    }
    // CONTROL-only ordered consumption for measurements that cannot discard
    // intermediate RMS/peak windows. A full producer queue may drop a window;
    // measurement consumers must detect sample-timeline discontinuity.
    bool pollMeterWindow(Snapshot& next) noexcept {
        return telemetry_.pop(next)&&next.generation==generation_;
    }
    static bool contiguousMeterWindow(std::uint64_t previousEnd,const Meter& meter) noexcept {
        return meter.frames>0&&meter.samplePosition>=meter.frames&&meter.samplePosition-meter.frames==previousEnd;
    }
    bool pollMeter(Snapshot& latest) noexcept {
        Snapshot next;bool found=false;
        // bounded drain (capacity), even if the producer is still running
        for(unsigned i=0;i<8&&telemetry_.pop(next);++i){
            if(next.generation==generation_){latest=next;found=true;}
        }
        return found;
    }
    void consumeRealtimeEdits() noexcept {
        // At most one transaction per block. Never discard a completion.
        if(resetHolds_.exchange(false,std::memory_order_relaxed))core_.resetHolds();
        if(!acks_.canPush())return;
        Edit e;if(!edits_.pop(e))return;
        const bool applied=e.generation==generation_&&core_.apply(e.prepared);
        if(applied)appliedRevision_=e.revision;
        (void)acks_.push({e.generation,e.revision,e.settings,applied});
    }
    void process(float* l,float* r,std::size_t n) noexcept {
        if(!generation_||!l||!r||l==r||!n)return;
        consumeRealtimeEdits();
        processAudio(l,r,n,false);
    }
    // AUDIO only: host may already have consumed one edit while bypassed.
    void processAudio(float* l,float* r,std::size_t n,bool hostDry) noexcept {
        if(!generation_||!l||!r||l==r||!n)return;
        const auto& before=core_.meter();
        const bool capturing=capture_.begin(generation_,appliedRevision_,rate_,before.samplePosition,
            spectrumEnabled_.load(std::memory_order_relaxed),hostDry||core_.fullyBypassed());
        core_.process(l,r,n,capturing?&capture_:nullptr,hostDry);
        const auto& m=core_.meter();
        const auto prior=window_;window_=m;
        if(prior.revision==m.revision&&prior.bypass==m.bypass){
            window_.frames+=prior.frames;
            for(std::size_t c=0;c<2;++c){
                window_.inputPeak[c]=std::max(prior.inputPeak[c],m.inputPeak[c]);
                window_.outputPeak[c]=std::max(prior.outputPeak[c],m.outputPeak[c]);
                window_.inputPower[c]+=prior.inputPower[c];window_.outputPower[c]+=prior.outputPower[c];
                for(std::size_t b=0;b<bands;++b)window_.detectorPeak[b][c]=std::max(prior.detectorPeak[b][c],m.detectorPeak[b][c]);
            }
        }
        if(m.samplePosition>=nextTelemetry_){
            (void)telemetry_.push({generation_,window_});
            nextTelemetry_=m.samplePosition+interval_;window_={};
        }
    }
    void setSpectrumEnabled(bool enabled) noexcept {spectrumEnabled_.store(enabled,std::memory_order_relaxed);}
    bool pollSpectrum(SpectrumFrame& f) noexcept {return capture_.poll(f)&&f.generation==generation_;}
    void requestResetHolds() noexcept {resetHolds_.store(true,std::memory_order_relaxed);}
    const Settings& acceptedSettings() const noexcept {return accepted_;}
    std::uint64_t acceptedRevision() const noexcept {return acceptedRevision_;}
    // CONTROL only, after AUDIO retirement. Readback can be persisted only
    // after pending edits have completed; this is not an RT queue fence.
    bool quiescent() const noexcept {return outstanding_==0&&edits_.empty()&&acks_.empty();}
private:
    struct Edit {std::uint64_t generation=0,revision=0;Settings settings{};Prepared prepared{};};
    Core core_{};
    SpectrumCapture capture_{};
    Meter window_{};
    static_assert(std::atomic<bool>::is_always_lock_free);
    std::atomic<bool> spectrumEnabled_{false},resetHolds_{false};
    std::uint64_t appliedRevision_=0;
    FxSpsc<Edit,8> edits_{};
    FxSpsc<Ack,8> acks_{};
    FxSpsc<Snapshot,8> telemetry_{};
    Settings accepted_{};
    unsigned outstanding_=0;
    double rate_=0.;
    std::uint64_t generation_=0,acceptedRevision_=0,submittedRevision_=0,interval_=1,nextTelemetry_=0;
};
} // namespace armix::builtin_fx::multiband
