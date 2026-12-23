// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/remote/HelpPresentation.h"

namespace {
using namespace armix::remote;
constexpr HelpSnapshot snapshot(std::uint64_t session,std::uint64_t revision,
        HelpPhase phase,HelpScope scope=HelpScope::none,
        std::uint64_t peer=0,std::uint64_t detail=0) {
    return {session,revision,{phase,scope,peer,detail}};
}
constexpr bool stableViewAndDuplicateUpdates(){
    HelpPresentation p;
    if(p.open()!=ViewAction::present||p.open()!=ViewAction::none||
       !p.visible()||p.flush(0)||!p.begin(snapshot(1,1,HelpPhase::inviting)))return false;
    const auto initial=p.flush(0);
    if(!initial.toolbar||!initial.panel)return false;
    // Very frequent status polling with same semantic face must never make
    // the window visible again, reset its contents, or trigger repaints.
    for(std::uint64_t i=2;i<2000;++i){
        if(!p.observe(snapshot(1,i,HelpPhase::inviting))||p.flush(i))return false;
    }
    if(p.revision()!=1999||p.face().phase!=HelpPhase::inviting||!p.visible()||
       p.observe(snapshot(1,1998,HelpPhase::failed)))return false;
    if(p.close()!=ViewAction::hide||p.close()!=ViewAction::none||
       p.visible()||p.session()!=1||p.stopPending())return false;
    // Once hidden, no status update opens/recreates a peer or paints panel.
    if(!p.observe(snapshot(1,2000,HelpPhase::awaitingApproval,HelpScope::none,4)))return false;
    const auto hidden=p.flush(2000);
    if(!hidden.toolbar||hidden.panel||p.visible())return false;
    if(p.open()!=ViewAction::present||p.face().phase!=HelpPhase::awaitingApproval||
       p.flush(2001))return false;
    p.presentationFailed(); // actual synchronous owned peer present() failed
    return !p.visible()&&p.session()==1&&p.open()==ViewAction::present;
}
constexpr bool connectionSequenceAndBurst(){
    HelpPresentation p;p.open();
    if(!p.begin(snapshot(5,1,HelpPhase::inviting))||!p.flush(100))return false;
    if(!p.observe(snapshot(5,2,HelpPhase::awaitingApproval,HelpScope::none,8))||
       !p.observe(snapshot(5,3,HelpPhase::connecting,HelpScope::fullMixer,8))||
       !p.observe(snapshot(5,4,HelpPhase::active,HelpScope::fullMixer,8))||p.flush(120))return false;
    const auto one=p.flush(150);
    if(!one.panel||!one.toolbar||p.flush(151)||!p.visible()||
       p.face().phase!=HelpPhase::active)return false;
    // Genuine connection transitions (host-owned) are stable visible state;
    // raw heartbeat and meter events have no reducer API.
    if(!p.observe(snapshot(5,5,HelpPhase::disconnected,HelpScope::fullMixer,8))||
       p.face().phase!=HelpPhase::disconnected||
       !p.observe(snapshot(5,6,HelpPhase::reconnecting,HelpScope::fullMixer,8))||
       p.observe(snapshot(5,7,HelpPhase::connecting,HelpScope::fullMixer,8))||
       p.observe(snapshot(5,7,HelpPhase::active,HelpScope::none,8))||
       !p.observe(snapshot(5,7,HelpPhase::active,HelpScope::fullMixer,8)))return false;
    // The disconnected/reconnecting burst ended before the next paint;
    // current visible face matches the last painted active face.
    if(p.flush(199)||p.flush(200)||!p.visible()||
       p.observe(snapshot(5,8,HelpPhase::awaitingApproval,HelpScope::none,8)))return false;
    // Detail-only updates invalidate Panel's corresponding region, not the
    // stable toolbar. No full-window action or remount.
    if(!p.observe(snapshot(5,8,HelpPhase::active,HelpScope::fullMixer,8,1)))return false;
    const auto detail=p.flush(201);
    if(detail.toolbar||!detail.panel||p.open()!=ViewAction::none)return false;
    // If disconnection persists it must visibly publish once, without a
    // show/hide cycle, and genuinely accepted reconnection then publishes.
    if(!p.observe(snapshot(5,9,HelpPhase::disconnected,HelpScope::fullMixer,8,1))||
       p.flush(250))return false;
    const auto lost=p.flush(251);
    if(!lost.panel||!lost.toolbar||p.face().phase!=HelpPhase::disconnected)return false;
    if(!p.observe(snapshot(5,10,HelpPhase::reconnecting,HelpScope::fullMixer,8,1)))return false;
    const auto retry=p.flush(301);
    return retry.panel&&retry.toolbar&&p.face().phase==HelpPhase::reconnecting&&
        p.open()==ViewAction::none;
}
constexpr bool stopAndTerminalIsolation(){
    HelpPresentation p;p.open();
    if(!p.begin(snapshot(7,1,HelpPhase::inviting))||
       !p.observe(snapshot(7,2,HelpPhase::active,HelpScope::fullMixer,9))||
       !p.flush(0))return false;
    // X only hides; explicit Stop sends local revocation intent. Pending
    // feedback must never assert credentials are revoked before owner ACK.
    if(p.close()!=ViewAction::hide||p.face().phase!=HelpPhase::active||
       p.stopPending())return false;
    const auto first=p.requestStop();
    if(!first||p.requestStop()||!p.stopPending()||p.face().phase!=HelpPhase::active||
       !p.stopNotDispatched(first)||p.stopPending())return false;
    const auto second=p.requestStop();
    if(!second||second==first||p.stopNotDispatched(first)||!p.stopPending()||
       !p.observe(snapshot(7,3,HelpPhase::active,HelpScope::fullMixer,9))||
       !p.stopPending()||!p.observe(snapshot(7,4,HelpPhase::ending,HelpScope::none,9))||
       p.stopPending()||p.requestStop()||
       p.observe(snapshot(7,5,HelpPhase::active,HelpScope::fullMixer,9)))return false;
    if(!p.observe(snapshot(7,6,HelpPhase::ended,HelpScope::none,9))||
       p.face().phase!=HelpPhase::ended||p.visible()||
       p.observe(snapshot(7,100,HelpPhase::active,HelpScope::fullMixer,9))||
       p.observe(snapshot(7,100,HelpPhase::failed,HelpScope::none,9))||
       !p.observe(snapshot(7,7,HelpPhase::ended,HelpScope::none,9,1))||
       p.observe(snapshot(7,8,HelpPhase::ended,HelpScope::none,10,1))||
       p.begin(snapshot(7,9,HelpPhase::inviting)))return false;
    // A later local session starts only explicitly and never reuses the
    // retired identity; late old-session packets/ACKs are irrelevant.
    if(!p.begin(snapshot(8,1,HelpPhase::inviting))||
       p.observe(snapshot(7,101,HelpPhase::ended,HelpScope::none,9,2))||
       p.stopNotDispatched(second))return false;
    const auto hidden=p.flush(50);
    return hidden.toolbar&&!hidden.panel&&p.session()==8&&
        p.face().phase==HelpPhase::inviting&&p.open()==ViewAction::present;
}
constexpr bool rejectionAndClock(){
    HelpPresentation p;
    if(p.begin(snapshot(0,1,HelpPhase::inviting))||
       p.begin(snapshot(1,0,HelpPhase::inviting))||
       p.begin(snapshot(1,1,HelpPhase::active,HelpScope::fullMixer,4))||
       !p.begin(snapshot(1,1,HelpPhase::inviting))||
       p.begin(snapshot(2,1,HelpPhase::inviting))||
       p.observe(snapshot(1,2,HelpPhase::awaitingApproval,HelpScope::fullMixer,4))||
       p.observe(snapshot(1,2,HelpPhase::active,HelpScope::fullMixer,0)))return false;
    if(!p.flush(1000)||!p.observe(snapshot(1,2,HelpPhase::awaitingApproval,HelpScope::none,4))||
       p.flush(999)||p.flush(1049)||!p.hasPendingInvalidation()||!p.flush(1050)||p.hasPendingInvalidation())return false;
    return p.observe(snapshot(1,3,HelpPhase::declined,HelpScope::none,4))&&
        !p.observe(snapshot(1,4,HelpPhase::inviting))&&
        p.begin(snapshot(2,1,HelpPhase::inviting));
}
static_assert(stableViewAndDuplicateUpdates());
static_assert(connectionSequenceAndBurst());
static_assert(stopAndTerminalIsolation());
static_assert(rejectionAndClock());
}
int main(){return 0;}
