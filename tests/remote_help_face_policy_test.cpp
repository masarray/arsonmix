// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/native_mixer/RemoteHelpFacePolicy.h"
using namespace armix::native_mixer::remote_help;

constexpr bool singleConsent() {
    Inputs s{};s.phase=HelpPhase::awaitingApproval;
    auto f=makeFace(s);
    if(f.approveFull||f.approveLimited||f.decline||!f.stopEnabled)return false;
    s.hasPeerIdentity=true;f=makeFace(s);
    if(f.approveFull||!f.approveLimited||!f.decline)return false;
    s.fullScopeReady=true;f=makeFace(s);
    if(!f.approveFull||f.approveLimited||!f.decline)return false;
    s.stopPending=true;f=makeFace(s);
    return !f.approveFull&&!f.approveLimited&&!f.decline&&!f.stopEnabled;
}
constexpr bool stableActiveAndLoss() {
    Inputs s{};s.phase=HelpPhase::active;s.scope=HelpScope::fullMixer;
    auto f=makeFace(s);
    if(f.tone!=Tone::mint||!f.stopVisible||!f.stopEnabled||f.approveFull||f.copyLink)return false;
    s.side=Side::helper;s.mirrorReady=false;
    if(makeFace(s).openMixer)return false;
    s.mirrorReady=true;
    if(!makeFace(s).openMixer)return false;
    s.phase=HelpPhase::disconnected;f=makeFace(s);
    if(f.openMixer||!f.stopEnabled||f.tone!=Tone::amber)return false;
    s.phase=HelpPhase::reconnecting;f=makeFace(s);
    if(f.openMixer||!f.stopEnabled)return false;
    s.phase=HelpPhase::ending;f=makeFace(s);
    return f.stopVisible&&!f.stopEnabled&&!f.openMixer;
}
constexpr bool receiptsAndSecrets() {
    Inputs s{};s.phase=HelpPhase::inviting;
    if(makeFace(s).copyCode)return false;
    s.inviteReady=true;
    if(!makeFace(s).copyLink||makeFace(s).copyCode)return false;
    s.codeReady=true;if(!makeFace(s).copyCode)return false;
    s.side=Side::helper;
    if(makeFace(s).copyCode||makeFace(s).copyLink)return false;
    s.side=Side::owner;s.phase=HelpPhase::ended;
    auto f=makeFace(s);
    if(f.stopVisible||f.restore||f.showSaved||f.copyCode)return false;
    s.restoreReady=s.saveAccepted=true;f=makeFace(s);
    return f.restore&&f.showSaved&&permits(f,Action::closePanel)&&!permits(f,Action::stop);
}
constexpr bool explicitHelperNavigation() {
    Inputs s{};s.side=Side::helper;
    if(makeFace(s).showJoin)return false;
    s.joinForm=true;if(!makeFace(s).showJoin)return false;
    s.phase=HelpPhase::ended;s.joinForm=false;
    if(makeFace(s).showJoin)return false;
    s.joinForm=true;return makeFace(s).showJoin;
}
static_assert(explicitHelperNavigation());
static_assert(singleConsent());
static_assert(stableActiveAndLoss());
static_assert(receiptsAndSecrets());
int main(){return 0;}
