// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/HelpPresentation.h"
#include <cstdint>

namespace armix::native_mixer::remote_help {
using armix::remote::HelpPhase;
using armix::remote::HelpScope;
enum class Side : std::uint8_t { owner, helper };
enum class Action : std::uint8_t { invite, join, copyLink, copyCode, approveFull,
    approveLimited, decline, stop, openMixer, closePanel, restore };
enum class Tone : std::uint8_t { neutral, mint, amber, red };
struct Inputs {
    HelpPhase phase=HelpPhase::idle;
    HelpScope scope=HelpScope::none;
    Side side=Side::owner;
    bool fullScopeReady=false,inviteReady=false,codeReady=false,saveAccepted=false,
         restoreReady=false,stopPending=false,mirrorReady=false,
         hasPeerIdentity=false,joinForm=false;
};
struct Face {
    Tone tone=Tone::neutral;
    // A visible Stop remains enabled whenever the local authority can
    // revoke a grant. X is always a view-only action.
    bool stopVisible=false,stopEnabled=false,showJoin=false,showChoices=false;
    bool copyLink=false,copyCode=false,approveFull=false,approveLimited=false,
         decline=false,openMixer=false,restore=false,showSaved=false;
};
constexpr Face makeFace(const Inputs& s) noexcept {
    Face f{};
    const auto idle=s.phase==HelpPhase::idle;
    const auto done=armix::remote::terminal(s.phase);
    const auto owner=s.side==Side::owner;
    f.showJoin=(idle||done)&&!owner&&s.joinForm;
    f.showChoices=(idle||done)&&owner;
    f.copyLink=owner&&s.phase==HelpPhase::inviting&&s.inviteReady&&!s.stopPending;
    f.copyCode=f.copyLink&&s.codeReady;
    const auto consent=owner&&s.phase==HelpPhase::awaitingApproval&&s.hasPeerIdentity&&!s.stopPending;
    f.approveFull=consent&&s.fullScopeReady;
    f.approveLimited=consent&&!s.fullScopeReady;
    f.decline=consent;
    f.stopVisible=!idle&&!done;
    f.stopEnabled=f.stopVisible&&s.phase!=HelpPhase::ending&&!s.stopPending;
    f.openMixer=!owner&&s.phase==HelpPhase::active&&!s.stopPending&&s.mirrorReady&&s.scope!=HelpScope::none;
    f.restore=owner&&s.phase==HelpPhase::ended&&s.restoreReady;
    f.showSaved=owner&&s.phase==HelpPhase::ended&&s.saveAccepted;
    if(s.phase==HelpPhase::active)f.tone=Tone::mint;
    else if(s.phase==HelpPhase::ended)f.tone=Tone::mint;
    else if(s.phase==HelpPhase::failed)f.tone=Tone::red;
    else if(!idle&&!done)f.tone=Tone::amber;
    return f;
}
constexpr bool permits(const Face& f,Action a) noexcept {
    switch(a){
        case Action::invite:return f.showChoices;
        case Action::join:return f.showJoin;
        case Action::copyLink:return f.copyLink;
        case Action::copyCode:return f.copyCode;
        case Action::approveFull:return f.approveFull;
        case Action::approveLimited:return f.approveLimited;
        case Action::decline:return f.decline;
        case Action::stop:return f.stopEnabled;
        case Action::openMixer:return f.openMixer;
        case Action::restore:return f.restore;
        case Action::closePanel:return true;
    }
    return false;
}
} // namespace armix::native_mixer::remote_help
