// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/device/AsioRestartRecoveryGate.h"
#include "../engine/device/Asio4AllWdmOutputPolicy.h"
#include <array>
#ifdef NDEBUG
 #undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <limits>

// Real constexpr fixtures; no proprietary SDK needed and no driver is opened.
constexpr bool a4aWdmOutputPolicyTest(){
    using P=armix::device::Asio4AllWdmOutputPolicy;
    using O=P::Outcome;using D=P::Direction;using R=P::PhysicalRoute;
    // Equivalent to a virtual cable-only configuration plus disabled physical SST output.
    constexpr P::Pin cable{{"ROOT/VIRTUAL","KS/CABLE",0},"ep-virtual","clock-v",D::playback,
                            R::virtualEndpoint,2,44100,48000,true,false,false,true,true,true};
    constexpr P::Pin speakers{{"PCI/SST","KS/SST-out",4},"ep-speakers","clock-s",D::playback,
                              R::physicalDac,2,44100,48000,true,false,false,true,true,false};
    constexpr P::Pin mic{{"PCI/SST","KS/SST-in",0},"ep-mic","clock-s",D::capture,
                         R::physicalDac,2,44100,48000,true,false,false,true,true,true};
    auto pins=std::array{cable,speakers,mic};
    const P::Inventory snap{pins,19,7,true,true};
    P::Request req{P::Intent::explicitlySelectedEndpoint,"ep-speakers","clock-s",19,7,48000,true,false};
    const auto p=P::plan(snap,req);
    if(p.outcome!=O::enableExactTarget||p.pinIndex!=1||p.enableDevice||p.enableInterface||!p.enablePin)return false;
    // Immutable before + reordered native readback: only selected pin may change.
    auto read=std::array{mic,cable,speakers};
    read[2].pinEnabled=true;
    const P::Inventory confirmed{read,19,8,true,true};
    if(!P::verifiedReadback(snap,req,p,confirmed))return false;
    read[1].pinEnabled=false;
    if(P::verifiedReadback(snap,req,p,confirmed))return false;
    read[1].pinEnabled=true;
    if(P::verifiedReadback(snap,req,p,{read,19,7,true,true}))return false;
    if(P::verifiedReadback(snap,req,p,{read,20,8,true,true}))return false;
    if(P::verifiedReadback(snap,req,p,{read,19,8,false,true}))return false;
    read[2].verifiedEndpointId="stale-endpoint";
    if(P::verifiedReadback(snap,req,p,confirmed))return false;
    req.intent=P::Intent::none;if(P::plan(snap,req).outcome!=O::notAdmitted)return false;
    req.intent=P::Intent::savedVerifiedEndpoint;
    req.endpointId="ep-virtual";if(P::plan(snap,req).outcome!=O::noExactPhysicalTarget)return false;
    req.endpointId="ep-speakers";req.retainedClockDomain="clock-other";
    if(P::plan(snap,req).outcome!=O::clockUnproven)return false;
    req.retainedClockDomain={};if(P::plan(snap,req).outcome!=O::clockUnproven)return false;
    req.retainOtherClock=false;
    if(P::plan(snap,req).outcome!=O::enableExactTarget)return false;
    req.generation=8;if(P::plan(snap,req).outcome!=O::notAdmitted)return false;
    req.generation=7;
    if(P::plan({pins,19,7,true,false},req).outcome!=O::notAdmitted)return false;
    if(P::plan({pins,19,7,false,true},req).outcome!=O::notAdmitted)return false;
    pins[1].available=false;if(P::plan(snap,req).outcome!=O::noExactPhysicalTarget)return false;
    pins[1]=speakers;pins[1].faulted=true;if(P::plan(snap,req).outcome!=O::noExactPhysicalTarget)return false;
    pins[1]=speakers;pins[1].channels=1;if(P::plan(snap,req).outcome!=O::noExactPhysicalTarget)return false;
    pins[1]=speakers;req.sampleRate=96000;if(P::plan(snap,req).outcome!=O::noExactPhysicalTarget)return false;
    req.sampleRate=48000;pins[1]=speakers;pins[1].pinEnabled=true;
    if(P::plan(snap,req).outcome!=O::alreadyEnabled)return false;
    pins[1]=speakers;pins[1].deviceEnabled=false;pins[1].interfaceEnabled=false;pins[2].deviceEnabled=false;
    if(P::plan(snap,req).outcome!=O::ancestorEnableUnqualified)return false;
    req.qualifiedAncestorEnable=true;
    const auto full=P::plan(snap,req);
    if(!full.changesDriver()||!full.enableDevice||!full.enableInterface||!full.enablePin)return false;
    // A qualified device/interface enable expects only shared ancestors,
    // never implicitly enables a sibling pin or disables the virtual route.
    auto fullRead=pins;fullRead[1].deviceEnabled=true;fullRead[1].interfaceEnabled=true;fullRead[1].pinEnabled=true;fullRead[2].deviceEnabled=true;
    if(!P::verifiedReadback(snap,req,full,{fullRead,19,8,true,true}))return false;
    fullRead[0].pinEnabled=false;
    if(P::verifiedReadback(snap,req,full,{fullRead,19,8,true,true}))return false;
    pins[1]=speakers;pins[2]=speakers;pins[2].id.factoryPin=5;
    if(P::plan(snap,req).outcome!=O::ambiguous)return false;
    pins[2]=speakers;if(P::plan(snap,req).outcome!=O::ambiguous)return false;
    pins[2]=mic;pins[0].running=true;
    return P::plan(snap,req).outcome==O::notAdmitted;
}
static_assert(a4aWdmOutputPolicyTest());

int main() {
    using armix::device::AsioRestartRecoveryGate;
    AsioRestartRecoveryGate gate;
    assert(!gate.due(999999));
    gate.observeEpoch(21,1000);
    assert(!gate.due(1349) && gate.due(1350));
    gate.waitForReadback(1350); // no debit when ASIO panel is still settling
    assert(gate.driverTransactions()==0 && !gate.due(2099) && gate.due(2100));
    gate.driverTransaction(2100);
    gate.carryInternalEpoch(22);
    gate.observeEpoch(22,2150);
    assert(gate.trackedEpoch()==22 && gate.driverTransactions()==1);
    assert(!gate.due(3299) && gate.due(3300));
    gate.driverTransaction(3300); // pin correction or reopened device
    assert(gate.driverTransactions()==2 && !gate.due(7299));
    gate.bindFailed(3350); // never shorten a scheduled driver cool-down
    assert(!gate.due(7299) && gate.due(7300));
    gate.driverTransaction(7300);
    assert(!gate.mayChangeDriver());
    assert(!gate.due(15299) && gate.due(15300));
    gate.bindFailed(15300); // read-only rebind is still allowed after budget
    assert(!gate.due(17699) && gate.due(17700));
    gate.observeEpoch(23,18000); // real external device change reopens budget
    assert(gate.driverTransactions()==0 && gate.mayChangeDriver());
    assert(!gate.due(18349) && gate.due(18350));
    gate.recovered();
    assert(gate.driverTransactions()==0);
    // avoid overflow across uptime wrap or synthetic test timestamps
    gate.observeEpoch(24,std::numeric_limits<std::uint64_t>::max()-10);
    assert(!gate.due(std::numeric_limits<std::uint64_t>::max()-1));
    assert(gate.due(std::numeric_limits<std::uint64_t>::max()));
}
