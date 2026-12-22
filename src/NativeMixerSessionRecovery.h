// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "NativeMixerSessionStore.h"

namespace armix::session {
// Control-thread policy shared by startup and device-apply recovery. The host
// still owns the physical restore, output authorization and notifications.
class NativeMixerSessionRecovery final {
public:
    using BindingMode = MixerDeviceBindingPolicy::Mode;

    enum class Source { retained, head, previous, missing };

    struct ReadResult {
        Source source;
        juce::String error;
    };

    template <class ReadRetained>
    static ReadResult read(const NativeMixerSessionStore& store, bool retained,
                           MixerSessionDocument& doc,
                           std::vector<armix::shows::BinaryState>& states,
                           ReadRetained&& readRetained) {
        if(retained)
            return {Source::retained,readRetained(doc,states)};
        if(!store.exists())
            return {Source::missing,"No saved dynamic mixer session"};

        auto error=store.load(doc,states);
        if(error.isNotEmpty() && store.recoverPrevious(doc,states).isEmpty())
            return {Source::previous,{}};
        return {Source::head,std::move(error)};
    }

    struct RestoreContext {
        bool outputsDisarmed = false;
        bool workerBusy = false;
        bool vendorEditorOpen = false;
        bool showBusy = false;
        bool backupBusy = false;
        bool graphPending = false;
    };
    static const char* restoreBlocker(const RestoreContext& c) noexcept {
        return (!c.outputsDisarmed || c.workerBusy || c.vendorEditorOpen ||
                c.showBusy || c.backupBusy || c.graphPending) ?
            "MUTE output and finish Studio IO before restoring mixer" : nullptr;
    }

    struct SaveStage {
        juce::String error;
        juce::String fingerprint;
        bool unchanged = false;
    };
    // Canonical fingerprint deliberately ignores savedMs. A failed worker
    // never promotes it; only an accepted automatic checkpoint may dedupe.
    // Disk persistence, binary blob hashing and HEAD admission remain owned
    // by the existing NativeMixerSessionStore/SaveWorker.
    static SaveStage stageSave(MixerSessionDocument& doc,
                               bool automatic,
                               const juce::String& acceptedFingerprint,
                               juce::int64 capturedAtMs) {
        doc.savedMs=1;
        const auto canonical=Codec::encode(doc);
        MixerSessionDocument verified;
        if(!Codec::decode(canonical,verified))
            return {"Mixer session document validation rejected",{},false};
        const auto fingerprint=juce::SHA256(canonical.toRawUTF8(),
            canonical.getNumBytesAsUTF8()).toHexString();
        if(automatic && fingerprint==acceptedFingerprint)
            return {{},fingerprint,true};
        doc.savedMs=capturedAtMs;
        return {{},fingerprint,false};
    }

    // One CONTROL-thread admission policy for .smix SAVE/OPEN. The host
    // supplies observed native authority and keeps OS dialogs, callbacks,
    // physical graph ownership and UI ACK/readback; no shadow session state.
    enum class SaveAction { reject, unchanged, exportLogical, captureInstalled };
    struct SaveContext {
        bool automatic = false;
        bool workerBusy = false;
        bool showBusy = false;
        bool backupBusy = false;
        bool catalogBusy = false;
        bool graphPending = false;
        bool readOnly = false;
        // Explicit export of a verified clean recovery workspace, independent
        // of the damaged/quarantined previous checkpoint.
        bool recoveryExportOfCurrentGraph = false;
        bool deviceBusy = false;
        bool vendorEditorOpen = false;
        bool channelIdInstalled = false;
        bool m4Installed = false;
        bool secondaryArmed = false;
        bool retainedNative = false;
        // An already committed offline .smix workspace has newer FX state
        // than the detached/retained native processor. It may be EXPORTED,
        // never recaptured from the stale physical graph.
        bool retainedOfflinePending = false;
        bool recoveryPending = false;
        bool shutdownCheckpoint = false;
        bool physicalOpen = false;
        bool directAuthorized = false;
        bool mainInterrupted = false;
        bool liveCapture = false; // exact accepted owners support lock-free state readback
    };
    struct SavePlan {
        SaveAction action;
        const char* error = nullptr;
    };
    static constexpr SavePlan planSave(const SaveContext& c) noexcept {
        if(c.workerBusy || c.showBusy || c.backupBusy ||
           c.catalogBusy || c.graphPending || c.deviceBusy)
            return {SaveAction::reject,
                    "Mixer is busy. Try again after the current operation."};
        if(c.vendorEditorOpen)
            return {SaveAction::reject, "Close the vendor FX editor to save its settings first"};
        const bool isolatedExport=c.recoveryExportOfCurrentGraph&&!c.automatic&&
            c.channelIdInstalled&&c.physicalOpen&&c.directAuthorized&&!c.retainedNative&&
            !c.retainedOfflinePending&&!c.mainInterrupted;
        if(c.recoveryExportOfCurrentGraph&&!isolatedExport)
            return {SaveAction::reject,"Verified recovery mixer changed before export"};
        if(c.readOnly&&!isolatedExport)
            return {SaveAction::reject,
                    "Saved mixer recovery required before writing a new session"};
        if(c.retainedOfflinePending) {
            // Explicit Save As copies the latest *durable* logical document
            // including VST3 blobs. Re-admission of a physical callback must
            // never switch the source back to the OLD processor instance.
            // Auto/shutdown checkpoints are already committed by logical FX
            // transactions: no unsolicited PCM/device reads or output ARM.
            if(c.automatic)return {SaveAction::unchanged,nullptr};
            return {SaveAction::exportLogical,nullptr};
        }
        if(!c.channelIdInstalled && !c.m4Installed && !c.secondaryArmed) {
            if(c.retainedNative)
                return {SaveAction::reject, "Retained native mixer still owns the session"};
            return {c.automatic ? SaveAction::unchanged : SaveAction::exportLogical, nullptr};
        }
        if(c.automatic && c.recoveryPending)
            return {SaveAction::reject,
                    "The retained mixer checkpoint is awaiting a verified device"};
        if(c.automatic && !c.shutdownCheckpoint &&
           (!c.physicalOpen || !c.directAuthorized || c.mainInterrupted))
            return {SaveAction::reject,
                    "Automatic checkpoint paused until audio device recovery"};
        if(c.secondaryArmed && !(!c.automatic&&c.channelIdInstalled) &&
           !(c.liveCapture&&c.channelIdInstalled&&
            c.physicalOpen&&c.directAuthorized&&!c.retainedNative&&!c.mainInterrupted))
            return {SaveAction::reject, "No verified installed mixer snapshot available"};
        return {SaveAction::captureInstalled, nullptr};
    }

    enum class OpenAction { reject, openLogical, restoreInstalled };
    struct OpenContext {
        bool operationBusy = false;
        bool epochChanged = false;
        bool vendorEditorOpen = false;
        bool secondaryArmed = false;
        bool channelIdInstalled = false;
        bool m4Installed = false;
        bool retainedNative = false;
    };
    struct OpenPlan {
        OpenAction action;
        const char* error = nullptr;
    };
    static OpenPlan planOpen(const OpenContext& c) noexcept {
        if(c.operationBusy || c.epochChanged)
            return {OpenAction::reject,
                    "Mixer or audio device changed while opening the file"};
        if(c.vendorEditorOpen)
            return {OpenAction::reject, "Close the vendor FX editor to save its settings first"};
        if(c.secondaryArmed && !c.channelIdInstalled && !c.m4Installed)
            return {OpenAction::reject, "The active output has no replaceable mixer; wait for audio recovery"};
        if(!c.channelIdInstalled && !c.m4Installed && c.retainedNative)
            return {OpenAction::reject, "Retained native mixer still owns the session"};
        return {c.channelIdInstalled || c.m4Installed ?
                OpenAction::restoreInstalled : OpenAction::openLogical, nullptr};
    }

    // Rejected publication can restore the exact old programme only if its
    // graph still owns the output. An accepted different workspace may carry
    // a MAIN copy on identical pins, never a per-channel publication.
    static constexpr bool mayResumeSecondaryAfterOpen(bool accepted,bool sameMain,
            bool previousGraphRetained,bool endpointVerified,bool stillWanted,
            std::uint64_t source) noexcept {
        return endpointVerified&&stillWanted&&
            (accepted?(sameMain&&source==0):previousGraphRetained);
    }

    struct Context {
        BindingMode bindingMode;
        Source source;
        bool startupOnSavedDevice;
        bool recoveryPending;
        bool nativeAlreadyActive;
        bool pristineStartup;
        bool firstBinding;
    };

    struct Plan {
        BindingMode bindingMode;
        bool replacePristineStartup;
        bool restoreAllowed;
        bool resumeMain;
    };

    static Plan plan(const MixerSessionDocument& doc, const Context& context) {
        auto mode=context.bindingMode;
        // Cold startup and hot restart share the same capture-loss policy.
        // A vendor ASIO checkpoint with a named output inventory can recover
        // against the verified selected driver without requiring old inputs.
        // Unnamed legacy vendor checkpoints retain exact-only admission.
        if(mode==BindingMode::exact && context.startupOnSavedDevice &&
           doc.binding.backend=="ASIO" &&
           (MixerDeviceBindingPolicy::isAsio4All(doc.binding) ||
            !doc.binding.outputNames.isEmpty()))
            mode=BindingMode::verifiedAsioRestart;

        const bool recoveringAfterDeviceApply=mode!=BindingMode::exact &&
            context.recoveryPending;
        const bool fromDisk=context.source==Source::head ||
            context.source==Source::previous;
        // Only an unmodified starter can be replaced. Previous-gen recovery
        // can restore that graph, but may never inherit MAIN auto-resume.
        const bool replace=context.nativeAlreadyActive && fromDisk &&
            (context.startupOnSavedDevice || recoveringAfterDeviceApply || context.firstBinding) &&
            context.pristineStartup;
        const bool restoreAllowed=!context.nativeAlreadyActive || replace;
        const bool resume=restoreAllowed && !context.firstBinding && context.startupOnSavedDevice &&
            (mode==BindingMode::exact || mode==BindingMode::verifiedAsioRestart ||
             mode==BindingMode::verifiedWasapiStartup) &&
            context.source==Source::head && !doc.outputs.secondaryMain() && doc.resumeMain.value_or(true);
        return {mode,replace,restoreAllowed,resume};
    }
};
} // namespace armix::session
