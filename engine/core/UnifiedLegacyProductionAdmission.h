// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LegacyLiveGraphMigration.h"
#include "DmxOutputSinkPlan.h"
#include "DynamicChannelFxLeaseBank.h"
#include "DynamicNativeSessionPublisher.h"
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

// M-U1: full M4 10CH + 4 AUX + MONITOR PCM and real VST leases are admitted
// as ONE identity-preserving dynamic session. No extra audio callback.
// This is CONTROL-only preparation; the physical callback cutover is a
// separate safety transaction and must select only ONE renderer.
// Occupied CH1 external/Orbit may be admitted ONLY with its original
// processor/editor owner and validated ChannelId; never silently drop VST.
namespace armix::mixer {
struct VerifiedNativeOutputs final {
    int activeOutputChannels=0; // EXACT current enabled callback output count
    int mainL=-1,mainR=-1,monitorL=-1,monitorR=-1;
    bool monitorEnabled=false;
    constexpr DmxOutputSinkPlan sinkPlan() const noexcept {
        return {activeOutputChannels,{mainL,mainR},{monitorL,monitorR},monitorEnabled};
    }
    constexpr bool secondaryMain() const noexcept {return sinkPlan().secondaryMain();}
    bool valid() const noexcept {return sinkPlan().valid();}
};
struct UnifiedLegacyAccepted final {
    LegacyMigratedGraph graph{};
    std::shared_ptr<DynamicChannelFxLeaseBank> fxOwners{};
    VerifiedNativeOutputs hardware{};
    std::uint64_t deviceEpoch=0,pcmRevision=0;

    // E2 native GUI seam: bind a VST3 gesture to the CURRENT accepted PCM
    // publisher, never just a retained old FX lease. Old editor handles may
    // stay alive while a graph is retired, but stale controls cannot mutate
    // a processor now referenced by a newer admitted graph. CONTROL only.
    bool matches(const DynamicNativeSessionPublisher& publisher,
                 std::uint64_t epoch,std::uint64_t revision) const noexcept {
        return epoch!=0 && revision!=0 && epoch==deviceEpoch &&
               revision==pcmRevision && fxOwners &&
               fxOwners->epoch()==epoch && fxOwners->revision()==revision &&
               publisher.acceptedRevision()==revision &&
               publisher.acceptedRouting(epoch,revision)!=nullptr;
    }
    bool setFxBypass(const DynamicNativeSessionPublisher& publisher,
                     std::uint64_t epoch,std::uint64_t revision,
                     ChannelId id,std::size_t slot,
                     const juce::String& instanceId,bool bypass) const noexcept {
        return matches(publisher,epoch,revision) &&
               fxOwners->setInsertBypass(epoch,revision,id,slot,
                                         instanceId,bypass);
    }
    bool setFxRackBypass(const DynamicNativeSessionPublisher& publisher,
                         std::uint64_t epoch,std::uint64_t revision,
                         ChannelId id,bool bypass) const noexcept {
        return matches(publisher,epoch,revision) &&
               fxOwners->setRackBypass(epoch,revision,id,bypass);
    }
    DynamicChannelFxLeaseBank::Lease leaseFxEditor(
            const DynamicNativeSessionPublisher& publisher,
            std::uint64_t epoch,std::uint64_t revision,ChannelId id,
            std::size_t slot,const juce::String& instanceId) const noexcept {
        if(!matches(publisher,epoch,revision))return {};
        return fxOwners->leaseEditor(epoch,revision,id,slot,instanceId);
    }
};
class UnifiedLegacyProductionAdmission final {
public:
    enum class Fault : std::uint8_t {
        none,invalidOutputPins,staleHardware,outputArmed,
        legacyCh1ExternalFx,staleFxGraph,legacyGraphInvalid,
        fxLeaseInvalid,nativeRejected
    };
    struct Report final {
        Fault fault=Fault::none;
        LegacyMigrationError migration{};
        DynamicChannelFxLeaseBank::Fault fx=DynamicChannelFxLeaseBank::Fault::none;
        DynamicNativeSessionPublisher::CommitResult native{};
        bool ok() const noexcept {return fault==Fault::none;}
    };

    // A new external FX is fully prepared in its isolated worker before
    // this migration. Append it to the same canonical bank, never to the
    // latency-free M4 renderer or to a second audio graph.
    struct PreparedAppend final {
        int lane=-1,slot=-1;
        DynamicChannelFxLeaseBank::Lease lease;
    };

    // Must be invoked on the SAME serialized M4 native control executor as
    // hardware APPLY, Show capture and editor state. Prior accepted graph,
    // leases and user outputs stay intact on any rejection.
    static Report compileAndCommit(
        const ChannelRoutingConfig& channels,
        std::span<const int> callbackOrderedPhysicalPorts,
        const SendRequest& sends,const AuxBusRequest& aux,
        const std::array<float,stripCount+auxBusCount>& monitorGains,
        const LiveChannelFxGraph& acceptedM4Fx,
        bool legacyExternalCh1FxActive,
        const VerifiedNativeOutputs& hardware,
        int maxFrames,std::size_t scratchBudget,
        std::uint64_t expectedPcmRevision,
        std::uint64_t deviceEpoch,std::uint64_t currentHardwareEpoch,
        bool allOutputsDisarmed,
        DynamicNativeSessionPublisher& publisher,
        UnifiedLegacyAccepted& accepted,
        DynamicChannelFxLeaseBank::ExternalLease externalCh1={},
        const std::atomic<bool>* globalFxOverride=nullptr,
        const PreparedAppend* append=nullptr,
        const std::function<bool()>& beforePublish={},
        bool canonicalRackReferences=false) {
        Report result;
        if(!hardware.valid() ||
           hardware.monitorEnabled!=acceptedM4Fx.monitorEnabled() ||
           hardware.mainL!=acceptedM4Fx.mainOutputLeft() ||
           hardware.mainR!=acceptedM4Fx.mainOutputRight() ||
           (hardware.monitorEnabled &&
            (hardware.monitorL!=acceptedM4Fx.monitorOutputLeft()||
             hardware.monitorR!=acceptedM4Fx.monitorOutputRight()))) {
            result.fault=Fault::invalidOutputPins;return result;
        }
        if(!deviceEpoch || deviceEpoch!=currentHardwareEpoch) {
            result.fault=Fault::staleHardware;return result;
        }
        if(!allOutputsDisarmed) {
            result.fault=Fault::outputArmed;return result;
        }
        // A real legacy CH1 Graph owner may have no ChannelId until the
        // accepted sparse-port topology has been compiled. Validate its
        // lifetime/function now; bind its exact id from the compiled graph,
        // not from a guessed strip index or WebView ordinal.
        if(legacyExternalCh1FxActive!=externalCh1.populated() ||
           (legacyExternalCh1FxActive &&
            (!externalCh1.owner || externalCh1.context!=externalCh1.owner.get() ||
             !externalCh1.render))) {
            result.fault=Fault::legacyCh1ExternalFx;return result;
        }
        // FxInstance owns one already-prepared stereo block. Do not let the
        // dynamic callback deliver a larger quantum and silently bypass it.
        if(maxFrames<1||maxFrames>acceptedM4Fx.capacity()||
           maxFrames>acceptedM4Fx.maxFramesPerPlugin()) {
            result.fault=Fault::staleFxGraph;return result;
        }
        if(expectedPcmRevision!=publisher.acceptedRevision()) {
            result.fault=Fault::nativeRejected;
            result.native.fault=DynamicNativeSessionPublisher::Fault::staleRevision;
            return result;
        }
        LegacyMigratedGraph candidate;
        if(!LegacyGraphMigration::compile(
             channels,callbackOrderedPhysicalPorts,sends,aux,
             hardware.monitorEnabled,monitorGains,maxFrames,scratchBudget,
             candidate,result.migration)) {
            result.fault=Fault::legacyGraphInvalid;return result;
        }
        using Bank=DynamicChannelFxLeaseBank;
        if(externalCh1.populated()) {
            if((externalCh1.id.value &&
                externalCh1.id!=candidate.ids.inputs[0]) ||
               acceptedM4Fx.insertsOn(0)!=0) {
                result.fault=Fault::legacyCh1ExternalFx;return result;
            }
            // The native compiler is the ONLY authority for stable ids.
            // The original CH1 owner can never become an arbitrary bus.
            externalCh1.id=candidate.ids.inputs[0];
        }
        std::array<Bank::Assignment,stripCount+auxBusCount> lanes{};
        for(int i=0;i<stripCount+auxBusCount;++i) {
            const auto id=i<stripCount?candidate.ids.inputs[i]:
                         candidate.ids.aux[i-stripCount];
            const auto* row=candidate.roster.find(id);
            if(!row||!Bank::captureLegacy(i,id,row->format,
                                          acceptedM4Fx,lanes[i])) {
                result.fault=Fault::fxLeaseInvalid;
                result.fx=Bank::Fault::missingLegacyIdentity;
                return result;
            }
        }
        if(append){
            if(append->lane<0||append->lane>=stripCount+auxBusCount||
               append->slot<0||!append->lease||!append->lease->processor||
               (externalCh1.populated()&&append->lane==0)||
               static_cast<std::size_t>(append->slot)!=lanes[append->lane].inserts.size()||
               append->slot>=Bank::maxInserts){
                result.fault=Fault::fxLeaseInvalid;
                result.fx=Bank::Fault::invalidInsertPosition;return result;
            }
            lanes[append->lane].inserts.push_back(append->lease);
        }
        if(append||canonicalRackReferences){
            // Native roster references must describe every actual retained
            // owner, including the newly appended isolated VST3.
            std::vector<ChannelEdit> edits;
            for(const auto& lane:lanes){
                const auto* row=candidate.roster.find(lane.id);
                if(!row){result.fault=Fault::fxLeaseInvalid;return result;}
                if(lane.inserts.empty())continue;
                if(row->insertCatalogIds.size()==1&&row->insertCatalogIds[0]=="legacy:aux-rack"){
                    ChannelEdit remove;remove.kind=ChannelEdit::Kind::removeInsertReference;
                    remove.id=lane.id;remove.position=0;edits.push_back(std::move(remove));
                }else if(!row->insertCatalogIds.empty()){
                    result.fault=Fault::fxLeaseInvalid;return result;
                }
                for(const auto& lease:lane.inserts){
                    if(!lease||lease->catalogId.isEmpty()){
                        result.fault=Fault::fxLeaseInvalid;return result;
                    }
                    ChannelEdit add;add.kind=ChannelEdit::Kind::addInsertReference;
                    add.id=lane.id;add.text=lease->catalogId.toStdString();
                    edits.push_back(std::move(add));
                }
            }
            if(!candidate.roster.edit(candidate.roster.revision(),edits).ok()){
                result.fault=Fault::fxLeaseInvalid;return result;
            }
            candidate.revision=candidate.roster.revision();
        }
        Bank bank;
        result.fx=Bank::prepare(deviceEpoch,expectedPcmRevision+1,lanes,bank,
                                std::move(externalCh1));
        if(result.fx!=Bank::Fault::none) {
            result.fault=Fault::fxLeaseInvalid;return result;
        }
        auto owner=std::make_shared<Bank>(std::move(bank));
        owner->bindGlobalRackOverride(globalFxOverride); // before PCM publication
        DynamicNativeSessionPublisher::FxPlan plan;
        plan.owner=std::static_pointer_cast<void>(owner);
        plan.context=owner.get();
        plan.render=+[](void* ctx,ChannelId id,float* l,float* r,int n) noexcept {
            (*static_cast<Bank*>(ctx))(id,l,r,n);
        };
        plan.latency=+[](void* ctx,ChannelId id) noexcept {
            return static_cast<Bank*>(ctx)->latencySamples(id);
        };
        plan.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
            static_cast<Bank*>(p)->collectPostFaderSidechains(routes);
        };
        plan.deviceEpoch=deviceEpoch;plan.graphRevision=expectedPcmRevision+1;
        result.native=publisher.commit(candidate.roster,candidate.request,
            expectedPcmRevision,deviceEpoch,currentHardwareEpoch,
            allOutputsDisarmed,std::move(plan),false,false,nullptr,nullptr,
            false,{},0,{},false,false,false,RetirementCommitMode::synchronous,beforePublish);
        if(!result.native.ok()) {
            result.fault=Fault::nativeRejected;return result;
        }
        UnifiedLegacyAccepted next;
        next.graph=std::move(candidate);
        next.fxOwners=std::move(owner);
        next.hardware=hardware;
        next.deviceEpoch=deviceEpoch;
        next.pcmRevision=result.native.revision;
        accepted=std::move(next);
        return result;
    }
};
} // namespace armix::mixer
