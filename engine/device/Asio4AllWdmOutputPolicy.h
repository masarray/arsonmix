// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace armix::device {
// Pure planner for a future vendor-authorised ASIO4ALL WDM transaction.
// No driver ABI, registry I/O, name heuristics, COM calls or PCM here.
// Inventory strings must be copies owned by the control-side transaction;
// never retain pointers supplied by the vendor enumeration callback.
struct Asio4AllWdmOutputPolicy final {
    struct PinIdentity {
        std::string_view deviceInstance, interfacePath; // PnP instance + exact WDM device-interface path
        std::uint32_t factoryPin{};
        constexpr bool valid() const noexcept { return !deviceInstance.empty() && !interfacePath.empty(); }
        constexpr bool operator==(const PinIdentity&) const = default;
    };
    enum class Direction { unknown, capture, playback };
    enum class PhysicalRoute { unknown, virtualEndpoint, physicalDac };
    struct Pin {
        PinIdentity id;
        std::string_view verifiedEndpointId, verifiedClockDomain;
        Direction direction{Direction::unknown};
        PhysicalRoute route{PhysicalRoute::unknown};
        std::uint32_t channels{}, minRate{}, maxRate{};
        bool available{}, faulted{}, running{}, deviceEnabled{}, interfaceEnabled{}, pinEnabled{};
    };
    struct Inventory {
        std::span<const Pin> pins;
        std::uint64_t driverOwner{}, generation{};
        bool complete{}, initializedIdle{};
    };
    enum class Intent { none, explicitlySelectedEndpoint, savedVerifiedEndpoint };
    struct Request {
        Intent intent{Intent::none};
        std::string_view endpointId, retainedClockDomain;
        std::uint64_t driverOwner{}, generation{};
        std::uint32_t sampleRate{};
        // Includes every retained capture/sink; true if any is retained.
        bool retainOtherClock{};
        // True only after the real vendor adapter proves the parent-enable
        // semantics and rollback on the supported build. Default false.
        bool qualifiedAncestorEnable{};
    };
    enum class Outcome { notAdmitted, noExactPhysicalTarget, ambiguous, clockUnproven,
                         ancestorEnableUnqualified, alreadyEnabled, enableExactTarget };
    struct Decision {
        Outcome outcome{Outcome::notAdmitted};
        std::size_t pinIndex{};
        bool enableDevice{}, enableInterface{}, enablePin{};
        constexpr bool changesDriver() const noexcept { return outcome==Outcome::enableExactTarget; }
    };
    static constexpr bool sameDevice(const PinIdentity& a,const PinIdentity& b) noexcept {
        return a.deviceInstance==b.deviceInstance;
    }
    static constexpr bool sameInterface(const PinIdentity& a,const PinIdentity& b) noexcept {
        return sameDevice(a,b)&&a.interfacePath==b.interfacePath;
    }
    static constexpr bool usable(const Pin& pin,const Request& request) noexcept {
        return pin.id.valid() && pin.verifiedEndpointId==request.endpointId &&
               pin.direction==Direction::playback && pin.route==PhysicalRoute::physicalDac &&
               pin.available && !pin.faulted && !pin.running && pin.channels>=2 &&
               pin.minRate>0 && pin.minRate<=request.sampleRate && request.sampleRate<=pin.maxRate;
    }
    static constexpr Decision plan(const Inventory& snapshot,const Request& request) noexcept {
        if(!snapshot.complete||!snapshot.initializedIdle||snapshot.driverOwner==0||snapshot.generation==0||
           request.driverOwner!=snapshot.driverOwner||request.generation!=snapshot.generation||
           (request.intent!=Intent::explicitlySelectedEndpoint&&request.intent!=Intent::savedVerifiedEndpoint)||
           request.endpointId.empty()||request.sampleRate==0||snapshot.pins.size()>256)return {};
        std::size_t index=0,matches=0;
        for(std::size_t i=0;i<snapshot.pins.size();++i){
            if(!snapshot.pins[i].id.valid()||snapshot.pins[i].running)return {};
            for(std::size_t j=0;j<i;++j){
                const auto& a=snapshot.pins[i];const auto& b=snapshot.pins[j];
                if(a.id==b.id)return {Outcome::ambiguous};
                if((sameDevice(a.id,b.id)&&a.deviceEnabled!=b.deviceEnabled)||
                   (sameInterface(a.id,b.id)&&a.interfaceEnabled!=b.interfaceEnabled))return {};
            }
            if(usable(snapshot.pins[i],request)){index=i;++matches;}
        }
        if(matches==0)return {Outcome::noExactPhysicalTarget};
        if(matches!=1)return {Outcome::ambiguous};
        const auto& pin=snapshot.pins[index];
        if(request.retainOtherClock&&(request.retainedClockDomain.empty()||
           pin.verifiedClockDomain.empty()||pin.verifiedClockDomain!=request.retainedClockDomain))
            return {Outcome::clockUnproven};
        const auto needDevice=!pin.deviceEnabled,needInterface=!pin.interfaceEnabled,needPin=!pin.pinEnabled;
        if(!needDevice&&!needInterface&&!needPin)return {Outcome::alreadyEnabled,index};
        if((needDevice||needInterface)&&!request.qualifiedAncestorEnable)
            return {Outcome::ancestorEnableUnqualified};
        return {Outcome::enableExactTarget,index,needDevice,needInterface,needPin};
    }
    // Re-enumeration must be a *new* callback-derived inventory from the same
    // driver. Reject stale or partial readback, identity churn or collateral
    // configured-bit changes. The caller still has to prove actual post-open
    // ASIO channel mapping + output ACK before reporting the route usable.
    static constexpr bool verifiedReadback(const Inventory& before,const Request& request,
                                           const Decision& decision,const Inventory& after) noexcept {
        const auto expected=plan(before,request);
        if(!expected.changesDriver()||decision.outcome!=expected.outcome||
           decision.pinIndex!=expected.pinIndex||decision.enableDevice!=expected.enableDevice||
           decision.enableInterface!=expected.enableInterface||decision.enablePin!=expected.enablePin||
           !after.complete||!after.initializedIdle||after.driverOwner!=before.driverOwner||
           after.generation<=before.generation||after.pins.size()!=before.pins.size())return false;
        const auto& selected=before.pins[decision.pinIndex];
        for(const auto& old:before.pins){
            const Pin* found=nullptr;
            for(const auto& now:after.pins){
                if(now.id!=old.id)continue;
                if(found)return false;
                found=&now;
            }
            if(!found)return false;
            const auto& now=*found;
            if(now.verifiedEndpointId!=old.verifiedEndpointId||now.direction!=old.direction||
               now.route!=old.route||now.verifiedClockDomain!=old.verifiedClockDomain||now.running||
               now.deviceEnabled!=(old.deviceEnabled||(decision.enableDevice&&sameDevice(old.id,selected.id)))||
               now.interfaceEnabled!=(old.interfaceEnabled||(decision.enableInterface&&sameInterface(old.id,selected.id)))||
               now.pinEnabled!=(old.pinEnabled||(decision.enablePin&&old.id==selected.id)))return false;
            if(old.id==selected.id&&!usable(now,request))return false;
        }
        return true;
    }
};
}
