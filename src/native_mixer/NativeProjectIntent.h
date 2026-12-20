// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "CanonicalMixerProjection.h"

namespace armix::native_mixer {
enum class ProjectAction { empty, defaults, resetIo, archive };

// Capture only the accepted authority and exact IDs. Confirmation is invalid
// if the renderer, route, workspace or eligible operation changes meanwhile.
struct ProjectIntent {
    ProjectAction action{};
    bool live=false;
    std::uint64_t epoch=0,revision=0,roster=0,workspace=0,defaultsRevision=0;
    juce::String token;
    bool operator==(const ProjectIntent&) const=default;

    static std::optional<ProjectIntent> read(ProjectAction action,const MixerProjection& view,const juce::var& snapshot){
        std::uint64_t defaultsRevision=0;
        if(action==ProjectAction::defaults||action==ProjectAction::resetIo){
            const auto defaults=snapshot.getProperty("ioDefaults",{});
            const auto rev=decimalId(defaults.getProperty("revision",{}),true);
            if(!rev||defaults.getProperty("readOnly",{})!=juce::var(false)||
                (int(defaults.getProperty("inputs",0))<=0&&int(defaults.getProperty("outputs",0))<=0))return {};
            defaultsRevision=*rev;
        }
        if((action==ProjectAction::empty||action==ProjectAction::defaults)&&view.admitted&&
            snapshot.getProperty("liveNewSessionAvailable",{})==juce::var(true))
            return ProjectIntent{action,true,view.epoch,view.revision,view.roster,view.workspace,defaultsRevision,{}};
        if(!view.logicalOnly||view.logicalToken.isEmpty()||
            snapshot.getProperty("offlineNewSessionAvailable",{})!=juce::var(true))return {};
        if(action==ProjectAction::resetIo&&snapshot.getProperty("offlineResetIoAvailable",{})!=juce::var(true))return {};
        return ProjectIntent{action,false,0,view.revision,view.roster,view.workspace,defaultsRevision,view.logicalToken};
    }
    juce::var confirmedRequest()const{
        auto q=std::make_unique<juce::DynamicObject>();
        q->setProperty("confirmed",true);
        if(live){
            q->setProperty("action","nativeMixerNewLive");
            q->setProperty("mode",action==ProjectAction::defaults?"DEFAULT":"EMPTY");
            q->setProperty("deviceEpoch",decimalText(epoch));
            q->setProperty("graphRevision",decimalText(revision));
            q->setProperty("rosterRevision",decimalText(roster));
        }else{
            q->setProperty("workspaceToken",token);
            q->setProperty("baseRevision",decimalText(revision));
            if(action==ProjectAction::archive)q->setProperty("action","nativeMixerOpenArchive");
            else{
                q->setProperty("action","nativeMixerNewOffline");
                q->setProperty("mode",action==ProjectAction::empty?"EMPTY":action==ProjectAction::defaults?"DEFAULT":"RESET_IO");
            }
        }
        if(action==ProjectAction::defaults||action==ProjectAction::resetIo)
            q->setProperty("defaultsRevision",decimalText(defaultsRevision));
        return juce::var(q.release());
    }
};
}
