// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/remote/RemoteIntentPolicy.h"
#include <array>
#include <limits>

namespace {
using namespace armix::remote;
using armix::mixer::ChannelSendRef;
constexpr ChannelId voice{1},music{2},aux{3},otherAux{4},main{5},monitor{6};
constexpr Revision revision{10,20,30,40};
constexpr std::array<ChannelId,3> mixScope{voice,music,aux};
constexpr std::array<ChannelId,2> monitorScope{voice,music};

// Use actual canonical strip and send definitions in the fixture; no shadow
// role/route inventory and no audio graph.
struct Fixture {
    std::array<ChannelStripDefinition,6> rows{};
    constexpr Fixture(){
        rows[0].id=voice;
        rows[1].id=music;
        rows[2].id=aux;rows[2].role=ChannelRole::group;
        rows[3].id=otherAux;rows[3].role=ChannelRole::group;
        rows[4].id=main;rows[4].role=ChannelRole::main;
        rows[5].id=monitor;rows[5].role=ChannelRole::monitor;
        rows[0].sends.push_back(ChannelSendRef{aux,1.,false,0.,false,101,true});
        rows[0].sends.push_back(ChannelSendRef{otherAux,1.,false,0.,false,102,true});
        rows[0].sends.push_back(ChannelSendRef{main,1.,false,0.,true,103,true});
        rows[1].sends.push_back(ChannelSendRef{aux,1.,false,0.,false,104,true});
    }
    constexpr AcceptedFrame frame()const {
        return {revision,rows,13,4,100,{aux,revision,19},19,{}};
    }
};
constexpr Intent command(Operation op,ChannelId id,std::variant<double,bool> value,
                         std::uint64_t edge=0) {
    return {revision,13,5,op,id,edge,value,7};
}
// Simulate a trusted, fresh lookup for the fixture only; production must
// read its own owner-maintained fence, never derive generation from q.
constexpr AcceptedFrame withTarget(AcceptedFrame frame,const Intent& q){
    frame.localControl={frame.revision,{q.operation,q.channel,q.edge},7,false};
    return frame;
}
constexpr Grant grant(Role role=Role::mix) {
    return {role,revision.workspace,13,200,mixScope,{},false};
}
constexpr Grant personal() {
    return {Role::personalMonitor,revision.workspace,13,200,monitorScope,aux,false};
}
constexpr bool mixPolicy(){
    const Fixture f;auto g=grant();const auto frame=f.frame();
    const auto check=[&](Intent q,Fault expected){return authorizeMutation(g,withTarget(frame,q),q)==expected;};
    if(!check(command(Operation::faderDb,voice,-60.),Fault::none)||
       !check(command(Operation::faderDb,voice,10.),Fault::none)||
       !check(command(Operation::faderDb,voice,10.01),Fault::invalidValue)||
       !check(command(Operation::faderDb,aux,12.),Fault::none)||
       !check(command(Operation::faderDb,aux,12.01),Fault::invalidValue)||
       !check(command(Operation::pan,music,1.),Fault::none)||
       !check(command(Operation::pan,music,1.1),Fault::invalidValue)||
       !check(command(Operation::mute,voice,true),Fault::none)||
       !check(command(Operation::mute,voice,1.),Fault::invalidValue)||
       !check(command(Operation::solo,voice,true),Fault::denied)||
       !check(command(Operation::faderDb,otherAux,-30.),Fault::denied)||
       !check(command(Operation::faderDb,main,-20.),Fault::denied)||
       !check(command(Operation::mute,monitor,false),Fault::denied)||
       !check(command(Operation::faderDb,ChannelId{},0.),Fault::invalidTarget)||
       !check(command(Operation::faderDb,ChannelId{77},0.),Fault::invalidTarget)||
       !check(command(Operation::faderDb,voice,0.,101),Fault::invalidTarget)||
       !check(command(Operation::sendGain,voice,2.,101),Fault::none)||
       !check(command(Operation::sendGain,voice,2.01,101),Fault::invalidValue)||
       !check(command(Operation::sendEnabled,voice,false,101),Fault::none)||
       !check(command(Operation::sendEnabled,voice,0.,101),Fault::invalidValue)||
       !check(command(Operation::sendEnabled,voice,false,103),Fault::invalidTarget)||
       !check(command(Operation::sendGain,voice,1.,102),Fault::denied)||
       !check(command(Operation::sendGain,music,1.,101),Fault::invalidTarget)||
       !check(command(Operation::sendGain,voice,1.,0),Fault::invalidTarget)||
       !check(command(Operation::sendGain,voice,1.,999),Fault::invalidTarget)||
       !check(command(static_cast<Operation>(255),voice,1.),Fault::denied)||
       !check(command(Operation::faderDb,voice,std::numeric_limits<double>::quiet_NaN()),Fault::invalidValue)||
       !check(command(Operation::sendGain,voice,std::numeric_limits<double>::infinity(),101),Fault::invalidValue))
        return false;
    g.allowSolo=true;
    if(!check(command(Operation::solo,voice,true),Fault::none))return false;
    const std::array<ChannelId,4> mainScope{voice,music,aux,main};
    g.channels=mainScope;
    if(!check(command(Operation::faderDb,main,-2.),Fault::denied))return false;
    g.allowMain=true;
    if(!check(command(Operation::faderDb,main,-2.),Fault::none)||
       !check(command(Operation::mute,main,true),Fault::none)||
       !check(command(Operation::pan,main,0.),Fault::denied)||
       !check(command(Operation::solo,main,true),Fault::denied)||
       !check(command(Operation::faderDb,main,11.),Fault::invalidValue))return false;
    g.role=Role::view;
    return check(command(Operation::faderDb,main,-2.),Fault::denied)&&check(command(Operation::faderDb,voice,-30.),Fault::denied) &&
           check(command(Operation::sendGain,voice,0.,101),Fault::denied);
}
constexpr bool monitorPolicy(){
    Fixture f;auto frame=f.frame();auto g=personal();
    const auto check=[&](Intent q,Fault expected){return authorizeMutation(g,withTarget(frame,q),q)==expected;};
    if(!check(command(Operation::sendGain,voice,0.6,101),Fault::none)||
       !check(command(Operation::sendEnabled,music,true,104),Fault::none)||
       !check(command(Operation::faderDb,aux,-10.),Fault::none)||
       !check(command(Operation::faderDb,aux,1.),Fault::invalidValue)||
       !check(command(Operation::sendGain,voice,1.1,101),Fault::invalidValue)||
       !check(command(Operation::sendGain,voice,0.,102),Fault::denied)||
       !check(command(Operation::sendGain,voice,0.,103),Fault::invalidTarget)||
       !check(command(Operation::faderDb,voice,0.),Fault::denied)||
       !check(command(Operation::faderDb,otherAux,-20.),Fault::denied)||
       !check(command(Operation::faderDb,main,-20.),Fault::denied)||
       !check(command(Operation::mute,aux,true),Fault::denied)||
       !check(command(Operation::solo,aux,true),Fault::denied)||
       !check(command(Operation::pan,aux,0.),Fault::denied))return false;
    // Named/role-only bus cannot become a monitor, regardless of user data.
    frame.independentMonitor={};
    if(!check(command(Operation::faderDb,aux,-10.),Fault::denied))return false;
    frame.independentMonitor={aux,revision,19};
    frame.independentMonitor.revision.graph=31;
    if(!check(command(Operation::faderDb,aux,-10.),Fault::denied))return false;
    frame.independentMonitor.revision=revision;
    frame.admittedOutputBindingGeneration=20;
    if(!check(command(Operation::faderDb,aux,-10.),Fault::denied))return false;
    frame.admittedOutputBindingGeneration=19;
    if(!check(command(Operation::faderDb,aux,-10.),Fault::none))return false;
    // Current graph may now feed MAIN. Even a stale external proof must not permit.
    f.rows[2].sends.push_back(ChannelSendRef{main,1.,false,0.,true,105,true});
    if(!check(command(Operation::sendGain,voice,0.,101),Fault::denied))return false;
    f.rows[2].sends.clear();
    // Different edge destination from the accepted graph is not allowed.
    f.rows[0].sends[0].destination=otherAux;
    if(!check(command(Operation::sendGain,voice,0.,101),Fault::denied))return false;
    f.rows[0].sends[0].destination=aux;
    // A duplicate EdgeId cannot resolve to any target.
    f.rows[1].sends[0].edgeId=101;
    return check(command(Operation::sendGain,voice,0.,101),Fault::invalidTarget);
}
constexpr bool lifecyclePolicy(){
    Fixture f;auto frame=f.frame();auto g=grant();auto q=command(Operation::faderDb,voice,-20.);
    const auto check=[&](Fault expected){return authorizeMutation(g,withTarget(frame,q),q)==expected;};
    if(!check(Fault::none))return false;
    q.sequence=4;if(!check(Fault::replay))return false;
    q.sequence=0;if(!check(Fault::replay))return false;
    q.sequence=5;
    q.observed.workspace=11;if(!check(Fault::staleRevision))return false;
    q.observed=revision;q.observed.graph=31;if(!check(Fault::staleRevision))return false;
    q.observed=revision;q.observed.roster=41;if(!check(Fault::staleRevision))return false;
    q.observed=revision;q.observed.device=21;if(!check(Fault::staleRevision))return false;
    q.observed=revision;q.lease=14;if(!check(Fault::inactiveLease))return false;
    q.lease=13;frame.now=200;if(!check(Fault::inactiveLease))return false;
    frame.now=100;frame.activeLease=0;if(!check(Fault::inactiveLease))return false;
    frame.activeLease=13;g.workspace=11;if(!check(Fault::staleRevision))return false;
    g.workspace=0;frame.revision.workspace=0;q.observed=frame.revision;
    if(!check(Fault::none))return false; // legitimate startup restore, generation 0
    g.workspace=revision.workspace;frame.revision=revision;q.observed=revision;
    f.rows[1].id=voice;
    return check(Fault::invalidTarget);
}
constexpr bool localPriorityPolicy(){
    Fixture f;const auto g=grant();const auto q=command(Operation::faderDb,voice,-20.);
    auto frame=withTarget(f.frame(),q);
    if(authorizeMutation(g,frame,q)!=Fault::none)return false;
    // Local gesture begins while a remote command was in the transport queue.
    frame.localControl.generation=8;frame.localControl.localEditing=true;
    if(authorizeMutation(g,frame,q)!=Fault::localOwner)return false;
    auto during=q;during.observedControlGeneration=8;
    if(authorizeMutation(g,frame,during)!=Fault::localOwner)return false;
    // Gesture completion rotates again, rejecting queued events issued
    // before or during its lifetime even though graph/roster are unchanged.
    frame.localControl.generation=9;frame.localControl.localEditing=false;
    if(authorizeMutation(g,frame,q)!=Fault::staleControl||
       authorizeMutation(g,frame,during)!=Fault::staleControl)return false;
    auto after=q;after.observedControlGeneration=9;
    if(authorizeMutation(g,frame,after)!=Fault::none)return false;
    // Independent target remains available. Wrong lookup cannot authorize
    // another parameter, edge, or channel, even with matching generation.
    const auto unrelated=command(Operation::pan,music,0.4);
    if(authorizeMutation(g,frame,unrelated)!=Fault::staleControl||
       authorizeMutation(g,withTarget(f.frame(),unrelated),unrelated)!=Fault::none)return false;
    frame.localControl.revision.graph=31;
    if(authorizeMutation(g,frame,after)!=Fault::staleControl)return false;
    frame.localControl.revision=revision;frame.localControl.generation=0;
    return authorizeMutation(g,frame,after)==Fault::staleControl;
}
// Compile-time checks remain active regardless of Release/NDEBUG.
static_assert(mixPolicy());
static_assert(monitorPolicy());
static_assert(lifecyclePolicy());
static_assert(localPriorityPolicy());
}
int main(){return 0;}
