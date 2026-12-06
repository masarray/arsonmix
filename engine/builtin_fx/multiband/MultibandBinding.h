// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MultibandCore.h"
#include "../FxSpsc.h"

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
        rate_=rate;generation_=generation;accepted_=settings;acceptedRevision_=submittedRevision_=1;
        interval_=static_cast<std::uint64_t>(std::max(1.,rate/30.));
        nextTelemetry_=0;return true;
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
        if(!acks_.canPush())return;
        Edit e;if(!edits_.pop(e))return;
        const bool applied=e.generation==generation_&&core_.apply(e.prepared);
        (void)acks_.push({e.generation,e.revision,e.settings,applied});
    }
    void process(float* l,float* r,std::size_t n) noexcept {
        if(!generation_||!l||!r||l==r||!n)return;
        consumeRealtimeEdits();
        core_.process(l,r,n);
        const auto& m=core_.meter();
        if(m.samplePosition>=nextTelemetry_){
            if(telemetry_.push({generation_,m}))nextTelemetry_=m.samplePosition+interval_;
        }
    }
    const Settings& acceptedSettings() const noexcept {return accepted_;}
    std::uint64_t acceptedRevision() const noexcept {return acceptedRevision_;}
    // CONTROL only, after AUDIO retirement. Readback can be persisted only
    // after pending edits have completed; this is not an RT queue fence.
    bool quiescent() const noexcept {return outstanding_==0&&edits_.empty()&&acks_.empty();}
private:
    struct Edit {std::uint64_t generation=0,revision=0;Settings settings{};Prepared prepared{};};
    Core core_{};
    FxSpsc<Edit,8> edits_{};
    FxSpsc<Ack,8> acks_{};
    FxSpsc<Snapshot,8> telemetry_{};
    Settings accepted_{};
    unsigned outstanding_=0;
    double rate_=0.;
    std::uint64_t generation_=0,acceptedRevision_=0,submittedRevision_=0,interval_=1,nextTelemetry_=0;
};
} // namespace armix::builtin_fx::multiband
