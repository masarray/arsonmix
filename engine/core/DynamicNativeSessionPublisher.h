// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GraphLatencyObservation.h"
#include "DynamicPreparedMixerBlock.h"
#include "../device/MultiDeviceInputPlan.h"
#include "DynamicConsoleRoutingView.h"
#include "NativeMusicTempoMonitor.h"
#include "NativeBeatFrameContext.h"
#include "NativePflMonitor.h"
#include "RealtimeRoutePublisher.h"
#include "RealtimeRenderPermit.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <set>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <chrono>
#include <thread>
#include <functional>

// M3B: one callback-ready ChannelId session publisher, NOT another audio
// device/callback. Control thread prepares immutable graph + publisher lease;
// the existing JUCE callback may eventually use render() INSTEAD OF the old
// PreparedMixerBlock after CH1/Show/native VST owner migration succeeds.
// Never run both renderers or sum their outputs. No browser-only LIVE status.
namespace armix::mixer {
class DynamicNativeSessionPublisher final {
public:
    // Control-owned native FX lifetime travels IN the same accepted PCM
    // snapshot. JUCE types stay outside this portable DSP publisher.
    struct FxPlan final {
        std::shared_ptr<void> owner; // CONTROL-only copy/destruction
        void* context=nullptr;       // unchanged owner.get(), RT raw pointer
        void (*render)(void*,ChannelId,float*,float*,int) noexcept=nullptr;
        std::uint64_t deviceEpoch=0,graphRevision=0;
        int (*latency)(void*,ChannelId) noexcept=nullptr;
        // CONTROL only: derive sidechain topology from exact owned FX state.
        void (*sidechains)(void*,std::vector<DynamicSidechainDependency>&)=nullptr;
        void (*renderForRole)(void*,ChannelId,float*,float*,int,ChannelRole) noexcept=nullptr;
        ChannelId rackJoin{}; // verified FX-local transition
        ChannelId sourceJoin{}; // one strip source handoff on an unchanged timeline
        ChannelId rackMoveDestination{}; // optional second joined rack, never a general live edit
        bool valid() const noexcept {
            return (!owner&&!rackJoin.value&&!sourceJoin.value&&!rackMoveDestination.value&&!context&&!render&&!deviceEpoch&&!graphRevision&&!latency&&!sidechains&&!renderForRole) ||
                   (owner&&context==owner.get()&&(bool(render)!=bool(renderForRole))&&
                    deviceEpoch>0&&graphRevision>0);
        }
    };
    // CONTROL-only complete external destination set for an unpublished
    // graph. Caller attests physical identity and exclusive MAIN/MONITOR
    // ownership. These values are callback ordinals, never saved pin IDs.
    using InitialExternalTarget=DynamicPreparedMixerBlock::ExternalTarget;
    struct InitialExternalPlan final {
        int outputCount=0;
        std::span<const int> reserved; // MAIN/MONITOR callback ordinals
        std::span<const InitialExternalTarget> targets;
    };
private:
    struct Prepared final {
        std::shared_ptr<DynamicPreparedMixerBlock> graph=std::make_shared<DynamicPreparedMixerBlock>();
        std::shared_ptr<DynamicPreparedMixerBlock> predecessor; // CONTROL-owned lifetime; never released on AUDIO
        DynamicPreparedMixerBlock::ContinuityPlan continuity;
        std::atomic<bool> adopted{true};
        DynamicConsoleRoutingView routing;
        FxPlan fx; // SAME lifetime and revision as native PCM graph
        // IO-2B: optional immutable qualified physical source map in THIS
        // same graph lease. Never publish/retire it independently of FX/PCM.
        std::unique_ptr<armix::device::MultiDeviceInputPlan> inputMap;
        int physicalInputs=0;
        bool monitor=false;
    };
    using Publisher=armix::rt::RealtimeRoutePublisher<Prepared>;
public:
    enum class Fault : std::uint8_t {
        none, staleDevice, staleRevision, outputArmed, invalidGraph,
        retirementFull, invalidCandidate, continuityUnavailable, retirementTimeout,
        retirementPending, retirementCancelled
    };
    struct CommitResult final {
        Fault fault=Fault::none;
        DynamicGraphError graphError{};
        std::uint64_t revision=0;
        bool ok() const noexcept {return fault==Fault::none;}
    };

    // CONTROL only. One transient fade, owned by the existing single writer.
    // The old graph remains accepted until the final publication succeeds.
    void cancelDeferredRetirement() noexcept {
        if(pendingRetirement_){
            if(pendingRetirement_->channel.value)pendingRetirement_->graph->cancelRetirement(pendingRetirement_->channel);
            else pendingRetirement_->graph->cancelWireRetirement(pendingRetirement_->edges);
            pendingRetirement_.reset();
        }
    }
    CommitResult pollDeferredRetirement() {
        CommitResult r; r.revision=publisher_.lastRevision();
        if(!pendingRetirement_){r.fault=Fault::retirementCancelled;return r;}
        const auto& p=*pendingRetirement_;
        if(!publisher_.controlPrepared(p.epoch,p.revision)||
           (p.valid&&!p.valid())){
            cancelDeferredRetirement();r.fault=Fault::retirementCancelled;return r;
        }
        if(p.channel.value?p.graph->retirementComplete(p.channel):
                           p.graph->wireRetirementComplete(p.edges,p.ticket))return r;
        if(std::chrono::steady_clock::now()>=p.deadline){
            cancelDeferredRetirement();r.fault=Fault::retirementTimeout;return r;
        }
        r.fault=Fault::retirementPending;return r;
    }

    explicit DynamicNativeSessionPublisher(MainLatencyPolicy mainTiming=MainLatencyPolicy::aligned)
        : mainTiming_(mainTiming) {}
    DynamicNativeSessionPublisher(const DynamicNativeSessionPublisher&)=delete;
    DynamicNativeSessionPublisher& operator=(const DynamicNativeSessionPublisher&)=delete;

    // Deliberate workspace switch to a silent graph. The caller proves the
    // existing physical pins/epoch and output authorization are unchanged.
    CommitResult commitSilentWorkspace(const DynamicChannelRoster& roster,
            const DynamicGraphRequest& request,std::uint64_t revision,std::uint64_t epoch,
            FxPlan fx,const InitialExternalPlan& outputs,const std::function<bool()>& stillValid) {
        return commit(roster,request,revision,epoch,epoch,false,std::move(fx),false,false,
            nullptr,&outputs,false,{},0,stillValid,false,false,false,
            RetirementCommitMode::synchronous,{},0,{},true);
    }

    // CONTROL ONLY: caller already verified the real hardware capture mask
    // and independently disarmed MAIN, MONITOR and secondary outputs.
    // A rejected compile/publish never changes the previous accepted PCM.
    CommitResult commit(const DynamicChannelRoster& roster,
                        const DynamicGraphRequest& request,
                        std::uint64_t expectedRevision,
                        std::uint64_t proposedDeviceEpoch,
                        std::uint64_t activeDeviceEpoch,
                        bool allOutputsDisarmed,
                        FxPlan fx={nullptr,nullptr,nullptr,0,0,nullptr,nullptr,nullptr,{},{},{}},bool verifiedInternalWireOnly=false,
                        bool verifiedInternalFxOnly=false,
                        const armix::device::MultiDeviceInputPlan* qualifiedInputMap=nullptr,
                        const InitialExternalPlan* initialExternal=nullptr,
                        bool continuousFx=false,ChannelId retiring={},int fadeFrames=0,
                        const std::function<bool()>& stillValid={},bool dormantRosterEdit=false,bool wireAddition=false,bool wireRemoval=false,
                        RetirementCommitMode retirementMode=RetirementCommitMode::synchronous,
                        const std::function<bool()>& beforePublish={},
                        int sameEpochExternalCount=0,
                        const std::function<void(int)>& prepareRuntimeRetime={},
                        bool silentWorkspace=false) {
        CommitResult report;report.revision=publisher_.lastRevision();
        const bool runtimeRetime=static_cast<bool>(prepareRuntimeRetime);
        if(silentWorkspace&&(allOutputsDisarmed||!stillValid||!fx.owner||
           !initialExternal||initialExternal->reserved.size()!=2||!initialExternal->targets.empty()||qualifiedInputMap||
           !request.sources.empty()||!request.postFaderSidechains.empty()||
           verifiedInternalFxOnly||verifiedInternalWireOnly||continuousFx||retiring.value||
           fadeFrames||dormantRosterEdit||wireAddition||wireRemoval||runtimeRetime||
           beforePublish||sameEpochExternalCount||retirementMode!=RetirementCommitMode::synchronous||
           std::any_of(roster.channels().begin(),roster.channels().end(),[](const auto& row){
               return row.role==ChannelRole::monitor||!row.insertCatalogIds.empty();}))){
            report.fault=Fault::invalidCandidate;return report;
        }
        const auto localJoin=fx.rackJoin.value?fx.rackJoin:fx.sourceJoin;
        if(localJoin.value&&(allOutputsDisarmed||!fx.owner||!continuousFx||
            !verifiedInternalFxOnly||verifiedInternalWireOnly||initialExternal||qualifiedInputMap||
            retiring.value||fadeFrames||dormantRosterEdit||wireAddition||wireRemoval||runtimeRetime||
            (fx.rackJoin.value&&fx.sourceJoin.value)||!roster.find(localJoin))){
            report.fault=Fault::invalidCandidate;return report;
        }
        if(fx.rackMoveDestination.value&&(!fx.rackJoin.value||
           fx.rackMoveDestination==fx.rackJoin||!roster.find(fx.rackMoveDestination))){
            report.fault=Fault::invalidCandidate;return report;
        }
        if(runtimeRetime&&(allOutputsDisarmed||!continuousFx||!verifiedInternalFxOnly||
            verifiedInternalWireOnly||retiring.value||fadeFrames||dormantRosterEdit||wireAddition||wireRemoval||
            qualifiedInputMap||initialExternal||beforePublish||retirementMode!=RetirementCommitMode::synchronous||
            !canRetimeLatency(proposedDeviceEpoch,expectedRevision))){
            report.fault=Fault::continuityUnavailable;return report;
        }
        if(retirementMode==RetirementCommitMode::resume){
            report=pollDeferredRetirement();if(!report.ok())return report;
        }
        struct CancelResume {
            DynamicNativeSessionPublisher* owner;
            ~CancelResume(){if(owner)owner->cancelDeferredRetirement();}
        } cancelResume{retirementMode==RetirementCommitMode::resume?this:nullptr};
        // A physical gate is only valid for the existing gated, non-retiring
        // path. Live continuity/fade transactions own their own boundary.
        if(beforePublish&&(!allOutputsDisarmed||retirementMode!=RetirementCommitMode::synchronous||
           continuousFx||retiring.value||fadeFrames||dormantRosterEdit||wireAddition||wireRemoval)){
            report.fault=Fault::invalidCandidate;return report;
        }
        // Opt-in only for an unchanged, caller-verified physical sink map.
        // Explicit restore/remap plans and same-epoch carry are mutually exclusive.
        if(sameEpochExternalCount!=0&&(initialExternal||qualifiedInputMap||
           sameEpochExternalCount<2||sameEpochExternalCount>256)){
            report.fault=Fault::invalidCandidate;return report;
        }
        const bool channelRemoval=retiring.value&&!dormantRosterEdit&&fadeFrames>0;
        if(retirementMode!=RetirementCommitMode::synchronous&&
           (allOutputsDisarmed||wireRemoval==channelRemoval)){
            report.fault=Fault::invalidCandidate;return report;
        }
        if(!fx.valid() ||
           (fx.owner && (fx.deviceEpoch!=proposedDeviceEpoch ||
                         fx.graphRevision!=expectedRevision+1))) {
            report.fault=Fault::invalidCandidate;return report;
        }
        if(proposedDeviceEpoch==0 ||
           proposedDeviceEpoch!=activeDeviceEpoch) {
            report.fault=Fault::staleDevice;return report;
        }
        if(expectedRevision!=publisher_.lastRevision() ||
           expectedRevision==std::numeric_limits<std::uint64_t>::max()) {
            report.fault=Fault::staleRevision;return report;
        }
        // All armed graph publications share the retime boundary, including
        // non-continuous internal edits. An explicit disarmed transaction may
        // replace the graph, but an armed edit must not discard live history.
        if(!allOutputsDisarmed){
            const auto* current=publisher_.controlPrepared(proposedDeviceEpoch,expectedRevision);
            if(current&&current->graph->retimePending()){
                report.fault=Fault::continuityUnavailable;return report;
            }
        }
        // A latency-budgeted vendor FX lease can be prepared off-RT and
        // published on the SAME physical device/patch as the existing
        // ChannelId graph. Neither WIRE nor this in-place FX edit can
        // change physical pins. Other structural edits still disarm.
        if(verifiedInternalFxOnly && !fx.owner) {
            report.fault=Fault::invalidCandidate;return report;
        }
        // A monitor timing-domain change cannot be hidden in live WIRE/FX.
        // A track retirement is different: prepareContinuity proves the
        // same surviving schedule, key topology, delay history and policy
        // BEFORE starting a channel-local fade. No general live exception.
        if(dormantRosterEdit&&(fadeFrames!=0||continuousFx||verifiedInternalWireOnly||
                            verifiedInternalFxOnly||initialExternal)){
            report.fault=Fault::invalidCandidate;return report;
        }
        if((wireAddition||wireRemoval)&&((wireAddition&&wireRemoval)||!verifiedInternalWireOnly||verifiedInternalFxOnly||continuousFx||
                          retiring.value||fadeFrames||dormantRosterEdit||initialExternal)){
            report.fault=Fault::invalidCandidate;return report;
        }
        const bool verifiedRetirement=retiring.value!=0&&fadeFrames>0&&
            !continuousFx&&!verifiedInternalWireOnly&&!verifiedInternalFxOnly;
        if(!allOutputsDisarmed && !dormantRosterEdit && !silentWorkspace &&
           ((!runtimeRetime&&!localJoin.value&&!verifiedRetirement&&!wireAddition&&!wireRemoval&&(independentMonitorPublished_ ||
             request.monitorLatencyPolicy!=MonitorLatencyPolicy::aligned)) ||
            (!verifiedInternalWireOnly && !verifiedInternalFxOnly && !verifiedRetirement))) {
            report.fault=Fault::outputArmed;return report;
        }
        // A qualified capture namespace belongs to the accepted PCM lease.
        // An internal FX/WIRE edit (including PDC recovery) must not silently
        // reinterpret its virtual ordinals as primary-driver inputs. Carry
        // the exact immutable map only when the proposed sources still match.
        // Explicit remapping requires a separately verified map and cannot
        // borrow continuity/history from a different capture identity.
        const auto* current=publisher_.controlPrepared(proposedDeviceEpoch,expectedRevision);
        if(silentWorkspace&&(!current||current->inputMap||pendingRetirement_||
           current->physicalInputs!=request.physicalInputs)){
            report.fault=Fault::invalidCandidate;return report;
        }
        const bool carriedInputMap=!qualifiedInputMap&&current&&current->inputMap;
        if(carriedInputMap)qualifiedInputMap=current->inputMap.get();
        // CONTROL: validate every physical source against ONE actual
        // device-qualified map before starting a potentially costly graph
        // compile. Reject mixed old/new source namespaces as a transaction.
        if(qualifiedInputMap) {
            if(qualifiedInputMap->primaryEpoch()!=proposedDeviceEpoch ||
               qualifiedInputMap->deviceCount()<1 ||
               qualifiedInputMap->virtualInputCount()!=request.physicalInputs) {
                report.fault=Fault::invalidCandidate;return report;
            }
            std::size_t matched=0;
            for(const auto& source:request.sources) {
                if(source.kind!=DynamicSourceKind::physical)continue;
                bool verified=false;
                for(int i=0;i<qualifiedInputMap->sourceCount();++i) {
                    const auto& mapped=qualifiedInputMap->source(i);
                    if(source.id==mapped.channel &&
                       source.inputL==mapped.inputL &&
                       source.inputR==mapped.inputR &&
                       source.stereo==mapped.stereo) {
                        verified=true;break;
                    }
                }
                if(!verified) {
                    report.fault=Fault::invalidCandidate;return report;
                }
                ++matched;
            }
            if(matched!=static_cast<std::size_t>(qualifiedInputMap->sourceCount())) {
                report.fault=Fault::invalidCandidate;return report;
            }
        }
        auto next=std::make_unique<Publisher::Snapshot>();
        next->deviceEpoch=proposedDeviceEpoch;
        next->graphRevision=expectedRevision+1;
        auto prepared=std::make_unique<Prepared>();
        // FX state is the canonical source of production sidechain routes.
        // Preserve missing source IDs in processor state, not dangling edges.
        auto effective=request;
        if(fx.sidechains){
            effective.postFaderSidechains.clear();
            fx.sidechains(fx.context,effective.postFaderSidechains);
            auto& deps=effective.postFaderSidechains;
            deps.erase(std::remove_if(deps.begin(),deps.end(),[&](const auto& d){
                return !roster.find(d.source);
            }),deps.end());
        }
        if(!DynamicPreparedMixerBlock::compile(
              roster,effective,*prepared->graph,report.graphError)) {
            report.fault=Fault::invalidGraph;return report;
        }
        if(!prepared->graph->prepareLatency([&](ChannelId id) noexcept {
               return fx.latency?fx.latency(fx.context,id):0;
           },request.maxScratchBytes,report.graphError,
           fx.sidechains?SidechainTimingPolicy::causalLive:
                         SidechainTimingPolicy::requireCoincidence,mainTiming_)) {
            report.fault=Fault::invalidGraph;return report;
        }
        // Install all eligible external targets on the UNPUBLISHED graph.
        // An invalid member discards the entire candidate. No new callback
        // locks, buffers or generation reads; the existing publisher is
        // the only atomic publication boundary.
        if(initialExternal){
            if((!allOutputsDisarmed&&!silentWorkspace)||initialExternal->outputCount<2||
               initialExternal->outputCount>256||
               initialExternal->targets.size()>512){
                report.fault=Fault::invalidCandidate;return report;
            }
            std::bitset<256> reserved;
            for(const int pin:initialExternal->reserved){
                if(pin<0||pin>=initialExternal->outputCount||reserved[static_cast<std::size_t>(pin)]){
                    report.fault=Fault::invalidCandidate;return report;
                }
                reserved.set(static_cast<std::size_t>(pin));
            }
            std::array<int,256> pairByPin;pairByPin.fill(-1);
            std::set<std::uint64_t> seen;
            for(const auto& target:initialExternal->targets){
                const int l=target.left,r=target.right;
                const auto* row=roster.find(target.channel);
                if(!row||(row->role!=ChannelRole::input&&row->role!=ChannelRole::group&&
                          row->role!=ChannelRole::fxReturn)||
                   !seen.insert(target.channel.value).second||
                   l<0||r<0||l==r||l>=initialExternal->outputCount||r>=initialExternal->outputCount||
                   reserved[static_cast<std::size_t>(l)]||reserved[static_cast<std::size_t>(r)]){
                    report.fault=Fault::invalidCandidate;return report;
                }
                const int pair=l*256+r;
                if((pairByPin[l]>=0&&pairByPin[l]!=pair)||(pairByPin[r]>=0&&pairByPin[r]!=pair)){
                    report.fault=Fault::invalidCandidate;return report;
                }
                pairByPin[l]=pairByPin[r]=pair; // exact ordered sharing only
                // A dormant strip retains a verified destination in its
                // existing target slot; it still owns no PCM scratch.
                if(!prepared->graph->setExternalOutput(target.channel,l,r,initialExternal->outputCount)){
                    report.fault=Fault::invalidCandidate;return report;
                }
            }
        }
        // The Console data and PCM schedule must originate from one and the
        // same accepted roster. No browser-side inferred BUS assignments.
        if(!DynamicConsoleRoutingView::build(roster,prepared->routing)) {
            report.fault=Fault::invalidGraph;return report;
        }
        prepared->physicalInputs=request.physicalInputs;
        if(qualifiedInputMap)
            prepared->inputMap=
                std::make_unique<armix::device::MultiDeviceInputPlan>(*qualifiedInputMap);
        prepared->fx=std::move(fx); // one accepted control-plane publication
        prepared->monitor=std::any_of(roster.channels().begin(),
          roster.channels().end(),[](const ChannelStripDefinition& row) {
              return row.role==ChannelRole::monitor;
          });
        const bool continuous=continuousFx||retiring.value!=0||dormantRosterEdit||wireAddition||wireRemoval;
        const auto* previous=(continuous||sameEpochExternalCount)?
            publisher_.controlPrepared(proposedDeviceEpoch,expectedRevision):nullptr;
        // Copy only installed CONTROL targets from the exact predecessor.
        // No saved pin inference, no APPLIED receipt, no callback allocation.
        // Continuous adoption still owns the delay/ramp history transfer.
        if(sameEpochExternalCount){
            if(!previous||(previous->inputMap&&!carriedInputMap)){
                report.fault=Fault::staleDevice;return report;
            }
            for(const auto& row:roster.channels()){
                const auto [left,right]=previous->graph->externalOutput(row.id);
                if(left<0&&right<0)continue;
                if(!prepared->graph->setExternalOutput(row.id,left,right,sameEpochExternalCount)){
                    report.fault=Fault::invalidCandidate;return report;
                }
            }
        }
        if(continuous){
            if(!previous||!previous->adopted.load(std::memory_order_acquire)||
               ((previous->inputMap||qualifiedInputMap)&&!carriedInputMap)||initialExternal||
               !prepared->graph->prepareContinuity(*previous->graph,retiring,prepared->continuity,dormantRosterEdit,
                   wireAddition,wireRemoval,runtimeRetime,prepared->fx.sourceJoin,
                   prepared->fx.rackMoveDestination.value?prepared->fx.rackJoin:ChannelId{},
                   prepared->fx.rackMoveDestination)){
                report.fault=Fault::continuityUnavailable;return report;
            }
            if(prepared->fx.rackJoin.value)
                prepared->continuity.rackJoin=prepared->fx.rackJoin;
            prepared->continuity.rackMoveDestination=prepared->fx.rackMoveDestination;
            if(runtimeRetime)prepareRuntimeRetime(prepared->continuity.retimeFrames);
            prepared->predecessor=previous->graph;
            prepared->adopted.store(false,std::memory_order_relaxed);
        }
        // Only a validated competing candidate supersedes the pending fade.
        // Rejected graph compilation must not disturb unrelated live audio.
        if(stillValid&&!stillValid()){report.fault=Fault::staleDevice;return report;}
        // Reject a caller with no continuation without disturbing a valid
        // deferred operation that already owns the current channel/edge.
        auto* fading=!dormantRosterEdit&&retiring.value&&previous&&previous->graph->channelScheduled(retiring)?
            previous->graph.get():nullptr;
        if(retirementMode==RetirementCommitMode::synchronous&&
           (fading||(wireRemoval&&!prepared->continuity.retiringEdges.empty()))){
            report.fault=Fault::continuityUnavailable;return report;
        }
        if(retirementMode!=RetirementCommitMode::resume&&!beforePublish)cancelDeferredRetirement();
        // Start only a scoped ramp. CONTROL polls on later ticks.
        if(fading&&retirementMode==RetirementCommitMode::begin){
            PendingRetirement wait{previous->graph,{},stillValid,proposedDeviceEpoch,
                expectedRevision,0,std::chrono::steady_clock::now()+std::chrono::milliseconds(250),retiring};
            if(!fading->beginRetirement(retiring,fadeFrames)){
                report.fault=Fault::continuityUnavailable;return report;
            }
            pendingRetirement_.emplace(std::move(wait));
            report.fault=Fault::retirementPending;return report;
        }
        // Candidate already passed every topology/PDC check. Do not touch
        // persistent SEND targets; cancel only this transient request on failure.
        auto* wireFading=wireRemoval&&!prepared->continuity.retiringEdges.empty()?previous->graph.get():nullptr;
        const auto retired=prepared->continuity.retiringEdges; // CONTROL copy survives rejected publication
        if(retirementMode==RetirementCommitMode::resume){
            const bool sameTarget=channelRemoval?
                fading&&pendingRetirement_->channel==retiring&&pendingRetirement_->graph.get()==fading:
                wireFading&&!pendingRetirement_->channel.value&&pendingRetirement_->graph.get()==wireFading&&pendingRetirement_->edges==retired;
            if(!sameTarget||pendingRetirement_->epoch!=proposedDeviceEpoch||
               pendingRetirement_->revision!=expectedRevision){
                report.fault=Fault::retirementCancelled;return report;
            }
        }else if(wireFading&&retirementMode==RetirementCommitMode::begin){
            // Allocate/copy only before arming the transient fade. The next
            // message-thread service compiles from CURRENT accepted controls.
            PendingRetirement wait{previous->graph,retired,stillValid,proposedDeviceEpoch,
                expectedRevision,0,std::chrono::steady_clock::now()+std::chrono::milliseconds(250)};
            wait.ticket=wireFading->beginWireRetirement(retired);
            if(!wait.ticket){report.fault=Fault::continuityUnavailable;return report;}
            pendingRetirement_.emplace(std::move(wait));
            report.fault=Fault::retirementPending;return report;
        }
        if((stillValid&&!stillValid())||
           (retirementMode==RetirementCommitMode::resume&&pendingRetirement_->valid&&!pendingRetirement_->valid())){
            if(wireFading)wireFading->cancelWireRetirement(retired);
            if(fading)fading->cancelRetirement(retiring);
            report.fault=Fault::staleDevice;return report;
        }
        next->prepared=std::move(prepared);
        // All graph compilation, PDC allocation and final identity checks
        // have passed. Gate physical output only at the publication edge.
        // CONTROL only; never called for a rejected candidate or RT render.
        if(beforePublish&&!beforePublish()){report.fault=Fault::staleDevice;return report;}
        if(beforePublish)cancelDeferredRetirement(); // accepted gate may now supersede the old fade
        const auto status=continuous?
            publisher_.publishContinuous(std::move(next),expectedRevision,activeDeviceEpoch):
            publisher_.publish(std::move(next),expectedRevision,activeDeviceEpoch);
        if(status!=Publisher::Result::applied){
            if(fading)fading->cancelRetirement(retiring);
            if(wireFading)wireFading->cancelWireRetirement(retired);
        }
        switch(status) {
            case Publisher::Result::applied: {
                // Do not cancel a committed old-graph fade: an in-flight
                // callback may still own that revision until its boundary.
                if(retirementMode==RetirementCommitMode::resume)pendingRetirement_.reset();
                continuityEpoch_=proposedDeviceEpoch;
                independentMonitorPublished_=request.monitorLatencyPolicy==MonitorLatencyPolicy::independent;
                // Retain logical PFL on the same surviving channel; bind to
                // the new graph identity, never to old physical output pins.
                const auto cue=pflMonitor_.logicalSelection();
                if(!silentWorkspace&&cue.value&&pflEligible(proposedDeviceEpoch,expectedRevision+1,cue))
                    pflMonitor_.select({proposedDeviceEpoch,expectedRevision+1,0,cue});
                else pflMonitor_.cancel();
                const auto source=musicTempo_.selectedSource();
                if(source.value) {
                    const auto* published=publisher_.controlPrepared(
                        proposedDeviceEpoch,expectedRevision+1);
                    const auto* channel=published?
                        published->routing.find(source):nullptr;
                    const bool retained=published&&channel&&
                        (channel->role==ChannelRole::input||
                         channel->role==ChannelRole::group||
                         channel->role==ChannelRole::fxReturn)&&
                        published->graph->channelScheduled(source);
                    musicTempo_.onGraphCommitted(proposedDeviceEpoch,
                        expectedRevision,expectedRevision+1,retained);
                }
                report.revision=expectedRevision+1;return report;
            }
            case Publisher::Result::staleDevice:
                report.fault=Fault::staleDevice;break;
            case Publisher::Result::staleRevision:
                report.fault=Fault::staleRevision;break;
            case Publisher::Result::retirementFull:
                report.fault=Fault::retirementFull;break;
            default:report.fault=Fault::invalidCandidate;break;
        }
        report.revision=publisher_.lastRevision();
        return report;
    }

    // AUDIO-only, stack-owned scope. Reserve the render permit BEFORE the
    // existing snapshot lease; destruction releases the lease before the permit.
    // A host that slices a hardware callback must reuse this scope for every
    // slice. No new graph acquisition or refcount traffic between slices.
    class CallbackRender final {
    public:
        explicit CallbackRender(DynamicNativeSessionPublisher& owner) noexcept
            : owner_(&owner),permit_(owner.rendering_),lease_(owner.publisher_.acquire(!permit_)) {}
        CallbackRender(const CallbackRender&)=delete;
        CallbackRender& operator=(const CallbackRender&)=delete;
    private:
        friend class DynamicNativeSessionPublisher;
        DynamicNativeSessionPublisher* const owner_;
        armix::rt::RealtimeRenderPermit permit_;
        Publisher::ReadLease lease_;
        bool deferredPfl_=false;
    };

    // A secondary Windows MON is not a physical monitor pin in this graph.
    // Reuse the one PFL controller and one pinned graph across every slice.
    bool beginSecondaryPfl(CallbackRender& callback,std::uint64_t epoch,
                           std::uint64_t route,int frames) noexcept {
        if(callback.owner_!=this||!callback.permit_||!route)return false;
        callback.deferredPfl_=true;
        const auto* snap=callback.lease_.get(epoch);
        pflMonitor_.begin(epoch,snap?snap->graphRevision:0,snap&&snap->prepared?route:0,frames);
        return pflMonitor_.hasBlock();
    }
    ChannelId secondaryPflChannel(const CallbackRender& callback) const noexcept {
        return callback.owner_==this&&callback.deferredPfl_?pflMonitor_.blockChannel():ChannelId{};
    }
    bool appendSecondaryPfl(const CallbackRender& callback,const DynamicPflCapture& slice,
                            int offset,int frames) noexcept {
        return callback.owner_==this&&callback.deferredPfl_&&pflMonitor_.append(slice,offset,frames);
    }
    bool finishSecondaryPfl(const CallbackRender& callback,bool ok,float* l,float* r,int frames) noexcept {
        return callback.owner_==this&&callback.deferredPfl_&&pflMonitor_.finish(ok,l,r,frames);
    }

    // Sole AUDIO CALLBACK path when connected by DYN1 live migration:
    // no alloc, mutex, wait, refcount, graph sorting or VST creation.
    // Caller-supplied FX owns its native ChannelId-keyed VST instance lease.
    // outputMuted is the physical output safety gate, not a UI preview.
    template<class Fx>
    bool render(std::uint64_t deviceEpoch,const float* const* physical,
                int physicalCount,float* mainL,float* mainR,int frames,
                bool outputMuted,Fx&& effect,
                float* monitorL=nullptr,float* monitorR=nullptr,
                std::span<float> channelPeaksL={},
                std::span<float> channelPeaksR={},
                std::span<const DynamicPlayerPcmBlock> playerPcm={},
                float* const* hardwareOutputs=nullptr,
                int hardwareOutputCount=0,
                std::span<const armix::device::MultiDeviceInputPlan::CaptureBlock>
                    qualifiedCaptureBlocks={},std::uint64_t /*retiredFxCueRoute*/=0,
                    std::uint64_t* renderedRevision=nullptr,
                    std::size_t* renderedMeterCount=nullptr,bool allowUnmappedMonitor=false,
                    DynamicPflCapture* pfl=nullptr,std::uint64_t pflRoute=0,
                    DynamicProgrammeTap* programme=nullptr,
                    CallbackRender* callback=nullptr,
                    std::bitset<256>* occupiedOutputs=nullptr,
                    ChannelPostFaderTap endpointTap={},float auxRelease=.000115734f,
                    bool runAcceptedFx=true) noexcept {
        if(occupiedOutputs)occupiedOutputs->reset();
        if(pfl)pfl->reset();
        if(programme)programme->reset();
        if(renderedRevision)*renderedRevision=0;
        if(renderedMeterCount)*renderedMeterCount=0;
        static_assert(std::is_nothrow_invocable_v<Fx,ChannelId,float*,float*,int>,
                      "Realtime VST dispatch must be noexcept");
        const auto clearOutputs=[&]() noexcept {
            pflMonitor_.revokePublished();
            // A rejected/stale/muted native render must silence *every*
            // ASIO destination, not only MAIN/MONITOR. Otherwise a previous
            // external tap can remain in a driver-provided output buffer.
            // Bounded callback-ordinal traversal; no allocations or locks.
            if(frames<=0 || frames>8192)return;
            if(hardwareOutputs && hardwareOutputCount>0 && hardwareOutputCount<=256)
                for(int c=0;c<hardwareOutputCount;++c)
                    if(hardwareOutputs[c])std::fill_n(hardwareOutputs[c],frames,0.f);
            if(mainL)std::fill_n(mainL,frames,0.f);
            if(mainR && mainR!=mainL)std::fill_n(mainR,frames,0.f);
            if(monitorL)std::fill_n(monitorL,frames,0.f);
            if(monitorR && monitorR!=monitorL)std::fill_n(monitorR,frames,0.f);
        };
        if(frames<=0 || frames>8192 || !mainL || !mainR ||
           mainL==mainR || physicalCount<0 || physicalCount>256 ||
           (physicalCount>0 && !physical) ||
           (monitorL==nullptr)!=(monitorR==nullptr) ||
           (monitorL && (monitorL==monitorR || monitorL==mainL ||
                         monitorL==mainR || monitorR==mainL ||
                         monitorR==mainR))) {
            if(frames>0 && frames<=8192)clearOutputs();
            return false;
        }
        if(outputMuted) {
            clearOutputs();
            return false;
        }
        // Standalone callers retain the original one-render/one-lease API.
        // A sliced hardware callback supplies its already reserved scope.
        std::optional<CallbackRender> local;
        if(!callback)callback=&local.emplace(*this);
        if(callback->owner_!=this||!callback->permit_){clearOutputs();return false;}
        const auto* snap=callback->lease_.get(deviceEpoch);
        // The source-map lifetime and its PCM DSP graph are protected by
        // this SAME publisher acquire() lease; never acquire them separately.
        // For installed multi-device topology, only explicit per-device
        // generations + native leases authorize the borrowed input pointers.
        armix::device::MultiDeviceInputPlan::VirtualFrame virtualFrame;
        if(snap && snap->prepared && snap->prepared->inputMap) {
            if(physical || physicalCount!=0 ||
               !snap->prepared->inputMap->assemble(deviceEpoch,frames,
                                                   qualifiedCaptureBlocks,
                                                   virtualFrame)) {
                // The installed external destinations cannot retain an
                // APPLIED readback from a previous, now invalid input map.
                snap->prepared->graph->invalidateAppliedExternalOutputs();
                snap->prepared->graph->invalidateAppliedPhysicalSources();
                clearOutputs();return false;
            }
            physical=virtualFrame.pointers.data();
            physicalCount=virtualFrame.count;
        } else if(!qualifiedCaptureBlocks.empty()) {
            clearOutputs();return false; // not qualified for legacy ASIO
        }
        if(!snap || !snap->prepared ||
           physicalCount!=snap->prepared->physicalInputs ||
           (snap->prepared->monitor && !monitorL && !allowUnmappedMonitor) ||
           frames>snap->prepared->graph->capacity()) {
            // A real, current-epoch callback with a changed input count or
            // unsafe quantum must not retain last block's EXTERNAL LIVE
            // readback after every hardware buffer was silenced.
            if(snap && snap->prepared){
                snap->prepared->graph->invalidateAppliedExternalOutputs();
                snap->prepared->graph->invalidateAppliedPhysicalSources();
            }
            clearOutputs();return false;
        }
        if(!snap->prepared->adopted.load(std::memory_order_acquire)){
            snap->prepared->graph->adoptContinuity(*snap->prepared->predecessor,snap->prepared->continuity);
            snap->prepared->adopted.store(true,std::memory_order_release);
        }
        // One sample domain for all ChannelIds and their FX racks. This
        // fixed-time callback-local scope also fences bypassed/stale inserts;
        // no second transport thread, allocation or callback is introduced.
        const auto startFrame=musicTempo_.beginAudioBlock(deviceEpoch,frames);
        NativeBeatFrameScope frameScope{deviceEpoch,snap->graphRevision,startFrame};
        auto* nativePfl=callback->deferredPfl_?nullptr:pflMonitor_.begin(deviceEpoch,snap->graphRevision,
            !pfl&&snap->prepared->monitor&&monitorL&&monitorR?pflRoute:0,frames);
        // Prepared FX takes precedence over the legacy external callback.
        // NEVER invoke both: that would double-compress or double-reverb.
        // Snapshot ownership pins the M4 instance throughout this callback;
        // only control-thread retirement releases the shared owner.
        const bool observing=latencyObservation_.begin(deviceEpoch,snap->graphRevision,frames,
            physical,physicalCount,hardwareOutputs&&hardwareOutputCount>0);
        const auto dispatch=[&](ChannelId id,float* l,float* r,int n,ChannelRole role) noexcept {
            if(observing)latencyObservation_.reference(id,l,r);
            // Analysis source is the installed ChannelId MUSIC PCM, before
            // its VST rack; never microphone/echo/main unless explicitly
            // selected and role-checked on CONTROL. No analysis on AUDIO.
            musicTempo_.capture(id,l,r,n,snap->deviceEpoch,snap->graphRevision);
            const auto& acceptedFx=snap->prepared->fx;
            if(!runAcceptedFx) return; // drain-only when FX cannot leave the hardware lifecycle
            if(acceptedFx.renderForRole)
                acceptedFx.renderForRole(acceptedFx.context,id,l,r,n,role);
            else if(acceptedFx.render)
                acceptedFx.render(acceptedFx.context,id,l,r,n);
            else effect(id,l,r,n);
        };
        // Only the opted-in host requests the actual prepared roster prefix.
        if(renderedMeterCount&&channelPeaksL.size()==channelPeaksR.size()){
            const auto count=std::min(channelPeaksL.size(),snap->prepared->graph->channelCount());
            channelPeaksL=channelPeaksL.first(count);channelPeaksR=channelPeaksR.first(count);
        }
        const bool ok=snap->prepared->graph->process(
             physical,physicalCount,mainL,mainR,frames,
             dispatch,monitorL,monitorR,channelPeaksL,channelPeaksR,playerPcm,
              hardwareOutputs,hardwareOutputCount,allowUnmappedMonitor,pfl?pfl:nativePfl,programme,occupiedOutputs,endpointTap,auxRelease);
        if(observing)latencyObservation_.finish(ok,mainL,mainR,monitorL,monitorR);
        if(!callback->deferredPfl_)pflMonitor_.finish(ok,monitorL,monitorR,frames);
        if(!ok) {
            if(programme)programme->reset();
            // A rejected physical callback (including aliased independent
            // amplifier buffers) emits silence, not a stale LIVE snapshot.
            // The approved GUI will report PENDING until a later successful
            // PCM callback re-publishes APPLIED on the same ChannelId graph.
            snap->prepared->graph->invalidateAppliedExternalOutputs();
            snap->prepared->graph->invalidateAppliedPhysicalSources();
            clearOutputs();
        }
        if(ok&&renderedRevision)*renderedRevision=snap->graphRevision;
        if(ok&&renderedMeterCount)*renderedMeterCount=channelPeaksL.size();
        return ok;
    }

    // One no-device render quantum for the clock owner. Reuse the installed
    // graph/FX and its existing lease, never publish a hardware callback or
    // forward PCM to MAIN, MON, EXT, DLMS, STREAM or a recorder. The host must
    // transfer clock ownership before calling this; a free render permit alone
    // is not proof that the hardware clock has stopped.
    struct DiscardScratch final {
        std::array<float,DynamicProgrammeTap::capacity> left{},right{};
    };
    // CONTROL preflight only. The worker still verifies the same epoch,
    // revision and graph capacity under the render lease every block.
    bool canRenderDiscard(std::uint64_t epoch,std::uint64_t revision,int frames) const noexcept{
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p&&frames>0&&frames<=DynamicProgrammeTap::capacity&&
               frames<=p->graph->capacity();
    }
    template<class Fx>
    bool renderDiscardOnly(std::uint64_t epoch,std::uint64_t revision,
                           int frames,DiscardScratch& scratch,
                           std::span<const DynamicPlayerPcmBlock> virtualPcm,
                           Fx&& effect,bool runAcceptedFx=true,
                           std::span<float> channelPeaksL={},
                           std::span<float> channelPeaksR={},
                           std::size_t* renderedMeterCount=nullptr) noexcept {
        if(!epoch||!revision||frames<=0||
           frames>static_cast<int>(scratch.left.size())||
           virtualPcm.size()>maxVirtualPcmSources)return false;
        CallbackRender callback(*this);
        if(!callback.permit_)return false;
        const auto* snap=callback.lease_.get(epoch);
        if(!snap||snap->graphRevision!=revision||!snap->prepared||
           frames>snap->prepared->graph->capacity())return false;
        // Feed the prepared map one unadmitted block per device. No device
        // pointers or epochs are invented; assemble() maps each to silence.
        using InputPlan=armix::device::MultiDeviceInputPlan;
        const auto* inputMap=snap->prepared->inputMap.get();
        const std::array<InputPlan::CaptureBlock,InputPlan::maxDevices> missing{};
        const std::array<const float*,256> noPhysicalInput{};
        const auto absent=inputMap?std::span(missing).first(std::size_t(inputMap->deviceCount())):
            std::span<const InputPlan::CaptureBlock>{};
        return render(epoch,inputMap?nullptr:noPhysicalInput.data(),inputMap?0:snap->prepared->physicalInputs,
                      scratch.left.data(),scratch.right.data(),frames,false,
                      std::forward<Fx>(effect),nullptr,nullptr,channelPeaksL,channelPeaksR,virtualPcm,
                      nullptr,0,absent,0,nullptr,renderedMeterCount,true,nullptr,0,nullptr,&callback,
                      nullptr,{},.000115734f,runAcceptedFx);
    }

    // CONTROL ONLY: choose an actual active backing input/GROUP/FX return.
    // Preserve the one authoritative PCM graph and reject stale selectors.
    bool setMusicTempoSource(std::uint64_t epoch,std::uint64_t revision,
                             ChannelId source,double sampleRate) noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        if(!p)return false;
        if(source.value) {
            const auto* ch=p->routing.find(source);
            if(!ch || (ch->role!=ChannelRole::input &&
                       ch->role!=ChannelRole::group &&
                       ch->role!=ChannelRole::fxReturn) ||
               !p->graph->channelScheduled(source))return false;
        }
        return musicTempo_.select(source,epoch,revision,sampleRate);
    }
    NativeMusicTempoMonitor::State pollMusicTempo(std::uint64_t epoch,
                                                 std::uint64_t revision) noexcept {
        return musicTempo_.poll(epoch,revision);
    }
    // CONTROL ONLY; pointer is valid until the next structural commit.
    // The caller must COPY needed fields before yielding the writer thread.
    // Future WebView event serializes this only after native ACK, never draft.
    const DynamicConsoleRoutingView* acceptedRouting(
        std::uint64_t epoch,std::uint64_t revision) const noexcept {
        const auto* current=publisher_.controlPrepared(epoch,revision);
        return current?&current->routing:nullptr;
    }
    auto latencyPaths(std::uint64_t epoch,std::uint64_t revision,ChannelId source,bool detailed=false) const {
        const auto* current=publisher_.controlPrepared(epoch,revision);
        return current?current->graph->latencyPaths(source,detailed):
            std::vector<DynamicPreparedMixerBlock::LatencyPath>{};
    }
    GraphLatencyObservation& latencyObservation() noexcept {return latencyObservation_;}

    // O1 CONTROL only: one epoch/revision-guarded target in the same PCM graph.
    // Caller validates actual driver pins and MAIN/MONITOR collision first.
    bool setExternalOutput(std::uint64_t epoch,std::uint64_t revision,
                           ChannelId id,int left,int right,int outputCount) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                return active.graph->setExternalOutput(id,left,right,outputCount);
            });
    }
    // One accepted graph, all target validations before publication.
    bool setExternalOutputs(std::uint64_t epoch,std::uint64_t revision,
                            std::span<const InitialExternalTarget> targets,int outputCount) noexcept {
        return publisher_.updateActiveControl(epoch,revision,[&](Prepared& active) noexcept{
            return active.graph->setExternalOutputs(targets,outputCount);
        });
    }
    std::pair<int,int> externalOutput(std::uint64_t epoch,
                std::uint64_t revision,ChannelId id) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p?p->graph->externalOutput(id):std::pair<int,int>{-1,-1};
    }

    // CONTROL only: distinguish configured silence from a scheduled tap
    // awaiting the audio callback. Never synthesize an APPLIED receipt.
    bool externalOutputDormant(std::uint64_t epoch,std::uint64_t revision,
                               ChannelId id) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p&&p->graph->contains(id)&&!p->graph->channelScheduled(id);
    }
    std::pair<int,int> appliedExternalOutput(std::uint64_t epoch,
                std::uint64_t revision,ChannelId id) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p?p->graph->appliedExternalOutput(id):std::pair<int,int>{-1,-1};
    }

    // M3C realtime parameters on the accepted ChannelId graph ONLY.
    // Caller must propagate the real device epoch and native ACK revision.
    // Rejected/stale edits leave the last accepted PCM unchanged.
    bool canSwitchPhysicalSource(std::uint64_t epoch,std::uint64_t revision,
                                 ChannelId id,int inputL,int inputR,bool stereo) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p&&!p->inputMap&&p->graph->channelScheduled(id)&&
            p->graph->canSwitchPhysicalSource(id,inputL,inputR,stereo);
    }
    std::uint64_t requestedPhysicalSourceTicket(std::uint64_t epoch,std::uint64_t revision,
                                                ChannelId id) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p&&!p->inputMap?p->graph->requestedPhysicalSourceTicket(id):0;
    }
    std::uint64_t appliedPhysicalSourceTicket(std::uint64_t epoch,std::uint64_t revision,
                                              ChannelId id) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p&&!p->inputMap?p->graph->appliedPhysicalSourceTicket(id):0;
    }
    bool setPhysicalSource(std::uint64_t epoch,std::uint64_t revision,
                           ChannelId id,int inputL,int inputR,bool stereo,
                           std::uint64_t* ticket=nullptr) noexcept {
        const DynamicSourcePatch patch{id,inputL,inputR,stereo};
        return setPhysicalSources(epoch,revision,{&patch,1},ticket);
    }
    bool setPhysicalSources(std::uint64_t epoch,std::uint64_t revision,
                            std::span<const DynamicSourcePatch> patches,
                            std::uint64_t* ticket=nullptr) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                // A qualified virtual namespace needs DeviceKey attestation
                // through the prepared map, never ordinal-only retargeting.
                return !active.inputMap&&active.graph->setPhysicalSources(patches,ticket);
            });
    }
    bool setChannelMix(std::uint64_t epoch,std::uint64_t revision,
                       ChannelId id,float gain,float pan) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                return active.graph->setChannelMix(id,gain,pan);
            });
    }
    bool setChannelInputGain(std::uint64_t epoch,std::uint64_t revision,
                             ChannelId id,float gain) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                return active.graph->setChannelInputGain(id,gain);
            });
    }
    bool setAuxOutputLimiter(std::uint64_t epoch,std::uint64_t revision,ChannelId id,bool enabled) noexcept {
        return publisher_.updateActiveControl(epoch,revision,[&](Prepared& active) noexcept {
            return active.graph->setAuxOutputLimiter(id,enabled);
        });
    }
    bool setChannelPolarity(std::uint64_t epoch,std::uint64_t revision,ChannelId id,bool inverted) noexcept {
        return publisher_.updateActiveControl(epoch,revision,[&](Prepared& active) noexcept {
            return active.graph->setChannelPolarity(id,inverted);
        });
    }
    bool setChannelWireSumGain(std::uint64_t epoch,std::uint64_t revision,
                             ChannelId id,float gain) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                return active.graph->setChannelWireSumGain(id,gain);
            });
    }
    bool setChannelMuteSolo(std::uint64_t epoch,std::uint64_t revision,
                            ChannelId id,bool mute,bool solo) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                return active.graph->setChannelMuteSolo(id,mute,solo);
            });
    }
    bool setParallelSendGain(std::uint64_t epoch,std::uint64_t revision,
                             ChannelId source,ChannelId destination,
                             bool preFader,float gain) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                if(!std::isfinite(gain)||gain<0.f||gain>4.f)return false;
                const bool admitted=std::any_of(active.routing.edges.begin(),active.routing.edges.end(),
                    [&](const auto& edge){return edge.from==source&&edge.to==destination&&
                        edge.preFader==preFader&&!edge.primaryOutput;});
                if(!admitted)return false;
                if(active.graph->channelScheduled(source)&&!active.graph->setParallelSendGain(
                    source,destination,preFader,gain))return false;
                // A dormant send has no scratch/atomic DSP edge yet. Its
                // accepted gain is still editable and seeds the next source
                // preparation through the authoritative remembered roster.
                // Routing readback is CONTROL-only; AUDIO reads only the
                // graph's atomic gain target and preallocated 64-sample slew.
                for(auto& edge:active.routing.edges)
                    if(edge.from==source&&edge.to==destination&&
                       edge.preFader==preFader&&!edge.primaryOutput)
                        edge.gainLinear=gain;
                for(auto& row:active.routing.channels)if(row.id==source)
                    for(auto& edge:row.parallelSends)
                        if(edge.destination==destination&&edge.preFader==preFader)
                            edge.gain=gain;
                return true;
            });
    }
    bool setParallelSendEnabled(std::uint64_t epoch,std::uint64_t revision,
                                ChannelId source,ChannelId destination,
                                bool preFader,bool enabled) noexcept {
        return publisher_.updateActiveControl(epoch,revision,
            [&](Prepared& active) noexcept {
                const bool admitted=std::any_of(active.routing.edges.begin(),
                    active.routing.edges.end(),[&](const auto& edge){
                        return edge.from==source&&edge.to==destination&&
                          edge.preFader==preFader&&!edge.primaryOutput;
                    });
                if(!admitted)return false;
                if(active.graph->channelScheduled(source)&&
                   !active.graph->setParallelSendEnabled(source,destination,preFader,enabled))
                    return false;
                for(auto& edge:active.routing.edges)
                    if(edge.from==source&&edge.to==destination&&
                       edge.preFader==preFader&&!edge.primaryOutput)edge.enabled=enabled;
                for(auto& row:active.routing.channels)if(row.id==source)
                    for(auto& edge:row.parallelSends)
                        if(edge.destination==destination&&edge.preFader==preFader)
                            edge.enabled=enabled;
                return true;
            });
    }
    bool setWireEnabled(std::uint64_t epoch,std::uint64_t revision,
                        ChannelId source,std::uint64_t edgeId,bool enabled) noexcept {
        const auto* routing=acceptedRouting(epoch,revision);
        if(!routing||!edgeId)return false;
        for(const auto& edge:routing->edges)
            if(edge.edgeId==edgeId&&edge.from==source&&!edge.primaryOutput)
                return setParallelSendEnabled(epoch,revision,source,edge.to,
                                               edge.preFader,enabled);
        return false;
    }
    bool setWireGain(std::uint64_t epoch,std::uint64_t revision,
                     ChannelId source,std::uint64_t edgeId,float gain) noexcept {
        const auto* routing=acceptedRouting(epoch,revision);
        if(!routing||!edgeId)return false;
        for(const auto& edge:routing->edges)
            if(edge.edgeId==edgeId&&edge.from==source&&!edge.primaryOutput)
                return setParallelSendGain(epoch,revision,source,edge.to,edge.preFader,gain);
        return false;
    }

    // CONTROL ONLY; never destroy the last live graph in a callback.
    bool canRetimeLatency(std::uint64_t epoch,std::uint64_t revision) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p&&p->adopted.load(std::memory_order_acquire)&&
            !pendingRetirement_&&!p->graph->retimePending();
    }
    int latencySamples(std::uint64_t epoch,std::uint64_t revision) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p?p->graph->latencySamples():0;
    }
    DynamicPreparedMixerBlock::LatencyPlanSummary latencyPlanSummary(
            std::uint64_t epoch,std::uint64_t revision) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p?p->graph->latencyPlanSummary():DynamicPreparedMixerBlock::LatencyPlanSummary{};
    }
    bool pflEligible(std::uint64_t epoch,std::uint64_t revision,ChannelId id) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        if(!p||!id.value)return false;
        const auto* row=p->routing.find(id);
        return row&&(row->role==ChannelRole::input||row->role==ChannelRole::group||
                    row->role==ChannelRole::fxReturn);
    }
    bool pflAvailable(std::uint64_t epoch,std::uint64_t revision) const noexcept {
        const auto* p=publisher_.controlPrepared(epoch,revision);
        return p&&p->monitor;
    }
    bool pflSelectable(std::uint64_t epoch,std::uint64_t revision) const noexcept {
        return publisher_.controlPrepared(epoch,revision)!=nullptr;
    }
    bool selectPfl(std::uint64_t epoch,std::uint64_t revision,std::uint64_t route,ChannelId id) noexcept {
        if(!pflSelectable(epoch,revision)||(route&&!pflAvailable(epoch,revision))||
           (id.value&&!pflEligible(epoch,revision,id)))return false;
        return pflMonitor_.select({epoch,revision,route,id});
    }
    NativePflMonitor::State pflState(std::uint64_t epoch,std::uint64_t revision,std::uint64_t route) const noexcept {
        return pflMonitor_.state(epoch,revision,route);
    }
    void revokePfl() noexcept {pflMonitor_.revokePublished();}
    void unpublish(bool retainLogicalPfl=false) noexcept {
        cancelDeferredRetirement();
        latencyObservation_.cancel();
        if(retainLogicalPfl)pflMonitor_.revokePublished();else pflMonitor_.cancel();
        publisher_.unpublish();independentMonitorPublished_=false;continuityEpoch_=0;
    }
    void pollRetirement() noexcept {
        publisher_.pollRetirement();
        // Release the old graph's swapped-out rings on CONTROL, after the
        // audio handoff receipt. No retained chain and no RT destruction.
        const auto rev=publisher_.lastRevision();
        if(continuityEpoch_&&rev)
            publisher_.updateActiveControl(continuityEpoch_,rev,[](Prepared& p) noexcept {
                if(!p.adopted.load(std::memory_order_acquire))return false;
                p.predecessor.reset();p.continuity.lanes.clear();p.continuity.edges.clear();
                return true;
            });
    }
    std::uint64_t acceptedRevision() const noexcept {
        return publisher_.lastRevision(); // CONTROL only
    }
    std::size_t pendingRetirements() const noexcept {
        return publisher_.pendingRetirements(); // CONTROL only
    }
private:
    struct PendingRetirement final {
        std::shared_ptr<DynamicPreparedMixerBlock> graph;
        std::vector<std::size_t> edges;
        std::function<bool()> valid;
        std::uint64_t epoch=0,revision=0,ticket=0;
        std::chrono::steady_clock::time_point deadline;
        ChannelId channel{}; // zero denotes parallel SEND retirement
    };
    std::optional<PendingRetirement> pendingRetirement_; // CONTROL only, at most one
    const MainLatencyPolicy mainTiming_;
    Publisher publisher_;
    std::uint64_t continuityEpoch_=0; // CONTROL only
    bool independentMonitorPublished_=false; // CONTROL-only accepted-policy fence
    NativeMusicTempoMonitor musicTempo_{};
    NativePflMonitor pflMonitor_{};
    GraphLatencyObservation latencyObservation_;
    std::atomic_flag rendering_=ATOMIC_FLAG_INIT;
};
} // namespace armix::mixer
