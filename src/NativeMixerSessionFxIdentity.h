// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include <utility>

namespace armix::session {
// A factory may explicitly report an unavailable *verified slot*. An
// ordinary error is a rejected transaction (identity, stale receipt, etc.).
struct FxRestoreResult {
    enum class Local { none, drySerial, silent };
    juce::String error;
    Local local=Local::none;
    FxRestoreResult()=default;
    FxRestoreResult(juce::String message,Local fallback=Local::none)
        :error(std::move(message)),local(fallback){}
};

enum class FxIdentityIssue { none, builtinUnavailable, builtinModified, externalMismatch };

// This is a control-thread check, never a factory, worker or audio callback.
// A catalog omission must not turn a product FX into a vendor executable.
template<class FindBuiltin,class FindExternal>
FxIdentityIssue inspectFxIdentity(const juce::String& id,const juce::String& path,int uid,
                                 bool verifySaved,FindBuiltin&& builtin,FindExternal&& external) {
    if(builtin(id))
        return path.isNotEmpty() || uid!=0 ? FxIdentityIssue::builtinModified : FxIdentityIssue::none;
    // A vendor key has path|UID|variant; synthetic built-in keys are bare.
    if(id.startsWith("armix.builtin.") && !id.containsChar('|'))
        return FxIdentityIssue::builtinUnavailable;
    const auto* registered=external(id);
    if(!registered || registered->key()!=id ||
       (verifySaved && (registered->path!=path || registered->uid!=uid)))
        return FxIdentityIssue::externalMismatch;
    return FxIdentityIssue::none;
}

inline juce::String describeFxIdentityIssue(FxIdentityIssue issue,const juce::String& id) {
    switch(issue) {
        case FxIdentityIssue::builtinUnavailable:
            return "Built-in FX unavailable in this build: "+id+
                   ". Use a build that includes this FX; the saved session is unchanged.";
        case FxIdentityIssue::builtinModified: return "Saved built-in FX identity was modified";
        case FxIdentityIssue::externalMismatch: return "Saved external VST3 identity unavailable: "+id;
        case FxIdentityIssue::none: return {};
    }
    return {};
}
}
