// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "StereoPan.h"
#include "NativePresetArchive.h"
#include "VstBusLayout.h"
#include "RuntimeVendorCrashJournal.h"
#include "RuntimeVst3GraphProcessor.h"
#include "LiveGraphHandoff.h"
#include "../engine/diagnostics/PhysicalLoopback.h"
#include "LiveDryRoutingLab.h"
#include "NativeMixerSessionFxRestore.h"
#include "lms/DlmsLocalProfile.h"
#include <unordered_set>
#include "SessionCheckpointCadence.h"
#include "NativeTopologyEditSafety.h"
#include "../engine/dsp/NativeMasterAnalysisTap.h"
#include "../engine/player/NativePlayerShowDeck.h"
#include "../engine/player/PlayerOutputTrim.h"
#include "../engine/audio_editor/RecorderService.h"
#include "../engine/audio_editor/PreviewTransport.h"
#include "../engine/audio_editor/MainAuditionMix.h"
#include "../engine/device/ApplicationPcmIngress.h"
#include "../engine/browser/BrowserEngineIngress.h"
#include "../engine/soundpad/SoundPadRuntime.h"
#include "../engine/builtin_fx/ChannelEqProcessor.h"
#include "../engine/builtin_fx/KeyControlProcessor.h"
#include "../engine/builtin_fx/ChannelCompressorProcessor.h"
#include "../engine/builtin_fx/AutoDuckerProcessor.h"
#include "../engine/builtin_fx/ChannelHarmonyProcessor.h"
#include "../engine/builtin_fx/VocalThrowProcessor.h"
#include "DiagnosticTone.h"
#include "../engine/device/JuceIndependentClockDevice.h"
#include "../engine/device/LiveSecondaryOutputDevice.h"
#include "../engine/device/DlmsWasapiSink.h"
#include "../engine/device/ExtWasapiOutputBank.h"
#include "../engine/core/LiveOutputRouteGate.h"
#include "../engine/core/NativeOutputTransition.h"
#include "../engine/core/BusPatchEnvelope.h"
#include "../engine/core/NativeRenderAuthority.h"
#include "../engine/core/PrimaryRenderClock.h"
#include "../engine/core/DiscardRenderWorker.h"
#include "../engine/device/AsioPriorityDeviceManager.h"
#include "../engine/device/AsioRegistryIdentityProbe.h"
#include "../engine/device/DirectRouteFence.h"
#include "../engine/device/DeviceSessionTransitionPolicy.h"
#include "../engine/device/AudioContinuityPolicy.h"
#include "../engine/device/StandbyPlaybackPolicy.h"
#include "../engine/device/WasapiEndpointIdentityGuard.h"
#include "../engine/core/FxOrderPlan.h"
#include "../engine/core/FxMoveRamp.h"
#include "../engine/core/RealtimeHealthHistogram.h"
#include "../engine/core/CallbackCadenceEvidence.h"
#include "../engine/core/RenderPressureEvidence.h"
#include "../engine/core/CaptureBoundaryEvidence.h"
#include "../engine/core/FxBypassEnvelope.h"
#include "../engine/core/FxWorkloadEvidence.h"
#include "../engine/core/FxLifecyclePolicy.h"
#include "../engine/core/FxTimingSampler.h"
#include "../engine/core/NativeOutputPairTap.h"
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

// One live stereo input path and up to 8 actual VST3 processors.
// The audio callback never scans files, creates plugins, mutates the chain,
// enters UI code, locks host mutexes, logs, or changes device settings.
// P2.5 recall pre-stages a graph and transitions at callback boundaries.
// R0B: ADD/REMOVE and preset recall use bounded graph handoff; MOVE uses atomic order publication.
class LiveAudioEngine final : private juce::AudioIODeviceCallback
{
public:
    static constexpr int maxFx = 8;

    // One last-owner vendor teardown, always on the control thread. No manual
    // refcount-dependent releaseResources calls at scattered exit paths.
    struct PluginRelease final
    {
        void operator()(juce::AudioPluginInstance* processor) const noexcept
        {
            if (!processor) return;
            try { processor->releaseResources(); } catch (...) {}
            delete processor;
        }
    };
    static std::shared_ptr<juce::AudioPluginInstance> ownPlugin (
        std::unique_ptr<juce::AudioPluginInstance> processor)
    {
        return {processor.release(),PluginRelease{}};
    }

    struct Slot
    {
        std::shared_ptr<juce::AudioPluginInstance> processor;
        // CONTROL allocation; structural copies retain the same fault latch.
        std::shared_ptr<std::atomic<bool>> processFault;
        bool processFaulted() const noexcept {return processFault&&processFault->load(std::memory_order_acquire);}
        juce::String name, catalogId, path;
        int uid = 0;
        bool bypass = false;
        int latency = 0;
        bool faultDryEligible=false; // admitted non-instrument VST3
    };

    struct Graph
    {
        // This same Graph owns the original CH1 vendor rack, its bypass
        // envelopes and transition scratch, for BOTH M4 and the admitted
        // ChannelId external lease. All memory is allocated on CONTROL;
        // the audio callback only dereferences the leased Graph*.
        Graph() { dryScratch.setSize(2,maxFrames,false,true,false); }
        juce::AudioBuffer<float> dryScratch;
        std::uint64_t stagedStart=0,stagedStop=0; // immutable after stage()
        armix::dsp::FxMoveChannelRamp routedMoveRamp; // primary AUDIO lease only
        // Eight 4-bit physical slot indices in one x64 lock-free word.
        // Moving an insert publishes one complete order for the NEXT audio
        // block; the processor objects and their binary states never move.
        static constexpr std::uint64_t canonicalOrder = armix::dsp::FxOrderPlan::canonical;
        std::atomic<std::uint64_t> orderPacked {canonicalOrder};
        static int physicalAt (std::uint64_t order, int logical) noexcept
        {
            return armix::dsp::FxOrderPlan::physicalAt (order, logical);
        }
        int physicalAt (int logical) const noexcept
        {
            return physicalAt (orderPacked.load (std::memory_order_acquire), logical);
        }
        std::array<Slot, maxFx> slots {};
        std::array<std::atomic<bool>, maxFx> bypassFlags {};
        std::atomic<bool> rackBypassed{false}; // does not overwrite per-slot flags
        // Stable, CONTROL-bound pointer to lab's single global bypass atomic.
        const std::atomic<bool>* globalRackOverride=nullptr;
        // Owned and advanced exclusively by the realtime render callback.
        // Physical-slot identity survives an atomic logical reorder (PR #102).
        std::array<armix::dsp::FxBypassEnvelope, maxFx> bypassEnvelope {};
        // Physical-slot observations survive MOVE, never attach stale
        // measurements to a replacement graph or changed device format.
        inline static std::atomic<std::uint64_t> nextWorkloadGraph{1};
        const std::uint64_t workloadGraphId=nextWorkloadGraph.fetch_add(1,std::memory_order_relaxed);
        std::array<armix::rt::FxWorkloadEvidence,maxFx> workload{};
        std::array<armix::rt::FxTimingSampler,maxFx> workloadSampler{};
        void prepareWorkload(int i,double rate) noexcept {
            workload[i].prepare(rate);
            workloadSampler[i].seed(static_cast<std::uint32_t>(workloadGraphId*17u+i+1u));
        }
        int count = 0;
        int latency = 0;
        bool hasRecallState = false;
        float channelDb = 0.f, masterDb = 0.f, pan = 0.f;
        float channelLinear = 1.f, masterLinear = 1.f;
        bool channelMute = false, masterMute = false;
    };

    LiveAudioEngine()
    {
        formats_.addFormat (std::make_unique<juce::VST3PluginFormat>());
        scratch_.setSize (2, maxFrames, false, true, false);
        // CH1 bypass scratch now belongs to its shared Graph lifetime so
        // a ChannelId PCM snapshot can retain the SAME original FX state.
        graphOwned_->globalRackOverride=dryRoutingLab_.globalFxBypassFlag();
        handoff_.initialize (graphOwned_.get());
    }

    ~LiveAudioEngine() override { stop(); }

    // Control/message-thread facade; no recorder ownership in UI windows.
    armix::editor::RecorderService& audioEditorRecorder() noexcept {return audioEditorRecorder_;}
    // CONTROL only. Keep the optional writer alive until after detach();
    // the admitted callback borrows a stable pointer, never shared ownership.
    armix::editor::RecorderService& prepareSoundPadRecorder(){
        if(!soundPadRecorder_){
            soundPadRecorder_=std::make_unique<armix::editor::RecorderService>();
            soundPadRecorderRt_.store(soundPadRecorder_.get(),std::memory_order_release);
        }
        return *soundPadRecorder_;
    }
    armix::editor::PreviewTransport& audioEditorPreview() noexcept {return audioEditorPreview_;}

    juce::AudioDeviceManager& devices() noexcept { return deviceManager_; }
    // Message/control-thread reporting only. The normal JUCE manager is
    // intentionally closed while independent WASAPI capture/render runs.
    // Diagnostics must use the ACTUAL render/capture device in that mode.
    juce::AudioIODevice* diagnosticRenderDevice() noexcept
    {
        return independent_.active() ? independent_.renderDevice()
                                    : deviceManager_.getCurrentAudioDevice();
    }
    juce::AudioIODevice* diagnosticCaptureDevice() noexcept
    {
        return independent_.active() ? independent_.captureDevice()
                                    : deviceManager_.getCurrentAudioDevice();
    }

    juce::String start (const juce::XmlElement* savedSettings = nullptr,bool retrySavedAsio=false,
                        bool deferPhysicalOpen=false,
                        const armix::device::WasapiEndpointIdentityGuard::RenderSelection* firstRunPlayback=nullptr, bool firstRunVendorAsio=false)
    {
        firstRunVendorAsioEpoch_=0;
        if(!retrySavedAsio)startupAsioRetryIdentity_.reset();
        else if(!startupAsioRetryIdentity_||!attached_||directRouteAuthorized()||
                hasRetainedNativeSession()||dryRoutingLab_.ready()||
                !savedSettings||savedSettings->getStringAttribute("deviceType")!="ASIO")
            return "Saved ASIO cold-start retry is no longer admissible";
        // No saved physical INPUT PATCH is automatically trusted on launch.
        // A verified device starts with one native 10CH/4AUX SILENT topology;
        // the user must explicitly patch inputs and arm OUTPUT separately.
        monitor_.store (false, std::memory_order_release);
        directFence_.suspend(); // silence until the selected backend is verified
        asioPinnedRegistration_ = {};
        asioRegistrationScope_ = "NONE";
        // Register the host callback BEFORE opening any physical device.
        // If saved ASIO is absent/busy and startup deliberately fails closed,
        // AUDIO SETUP can still select a replacement and JUCE will call the
        // already-registered host's aboutToStart() on the new device.
        // No RT worker, no second callback registration on successful start.
        if(!attached_) {
            deviceManager_.addAudioCallback (this);
            attached_ = true;
        }
        // Recovery launch attaches the one callback for later explicit
        // Audio I/O Apply, but does not initialise ANY physical device.
        if(deferPhysicalOpen)return "Previous automatic audio device open was interrupted; choose Audio I/O";
#if defined(_WIN32)
        // Windows first-run must arrive with a verified physical selection,
        // never JUCE initialiseDefault (which may choose an ASIO aggregate).
        if(!savedSettings&&!firstRunPlayback)return "Choose a verified speaker or audio interface";
#endif
        // Non-persisted, playback-only onboarding; never open a generic
        // ASIO or OS default by accident and never choose a capture source.
        juce::XmlElement firstRunSetup("DEVICESETUP");
        if(firstRunPlayback) {
            jassert(!savedSettings && !retrySavedAsio);
            const juce::String name(firstRunPlayback->name.c_str());
            const auto fault=armix::device::WasapiEndpointIdentityGuard::verifyRender(*firstRunPlayback,name);
            if(fault.isNotEmpty())return fault;
            firstRunSetup.setAttribute("deviceType","Windows Audio");
            firstRunSetup.setAttribute("audioOutputDeviceName",name);
            firstRunSetup.setAttribute("audioDeviceInChans","0");
            savedSettings=&firstRunSetup; // strict open: no implicit JUCE fallback
        }
        const bool savedRoute = savedSettings != nullptr
            && savedSettings->hasTagName ("DEVICESETUP");
        #if defined(_WIN32)
        if(!savedRoute)return "Choose a verified speaker or audio interface";
        #endif
        const auto expectedBackend = savedRoute
            ? savedSettings->getStringAttribute ("deviceType") : juce::String();
        // Saved ASIO device labels are never sufficient to trust a registered
        // COM driver class. The native registry lookup mirrors pinned JUCE's
        // SOFTWARE/ASIO view. Recheck after JUCE has actually opened it.
        // This comparison is a control-thread transaction, not a callback.
        std::optional<armix::device::AsioRegistrationPolicy::Identity> savedAsioPreflight;
        if (savedRoute && expectedBackend == "ASIO")
        {
            auto name = savedSettings->getStringAttribute ("audioDeviceName");
            if (name.isEmpty()) name = savedSettings->getStringAttribute ("audioOutputDeviceName");
            if (name.isEmpty()) name = savedSettings->getStringAttribute ("audioInputDeviceName");
            const auto identity = armix::device::AsioRegistryIdentityProbe::resolve (
                std::wstring (name.toWideCharPointer()));
            if (!identity.registration.ok())
            {
                if(retrySavedAsio) {
                    startupAsioRetryIdentity_.reset();
                    return "Saved ASIO registration no longer verified; use AUDIO SETUP";
                }
                // JUCE requires initialise() to establish its default minimum
                // channel requirements for AUDIO SETUP, even if this saved ASIO
                // route must never be opened. Only initialise a transient
                // Windows Audio fallback while the DIRECT fence is SUSPENDED,
                // then close it. Never instantiate the rejected ASIO class.
                juce::XmlElement safeRequirements ("DEVICESETUP");
                safeRequirements.setAttribute ("deviceType", "Windows Audio");
                (void) deviceManager_.initialise (1, 2, &safeRequirements, false);
                deviceManager_.closeAudioDevice();
                asioRegistrationScope_ = "SAVED_ASIO_PREFLIGHT_REJECTED";
                return "Saved ASIO registration preflight rejected: " +
                    juce::String (armix::device::AsioRegistrationPolicy::reason (
                        identity.registration.error));
            }
            savedAsioPreflight = identity.registration.identity;
            if(retrySavedAsio&&!startupAsioRetryIdentity_->sameDriverClass(*savedAsioPreflight)) {
                startupAsioRetryIdentity_.reset();
                return "Saved ASIO driver class changed; use AUDIO SETUP";
            }
        }
        // Saved explicit device choice MUST NOT be silently replaced by
        // JUCE's selectDefaultDeviceOnFailure path (e.g. ASIO -> WASAPI).
        // Prefer both input pins on a verified stereo endpoint; saved explicit
        // channel masks still take precedence. Outputs remain DISARMED.
        auto error = deviceManager_.initialise (firstRunPlayback ? 0 : 2, 2, savedSettings, !savedRoute);
        if(savedAsioPreflight && (error.isNotEmpty() || !deviceManager_.getCurrentAudioDevice() ||
           deviceManager_.getCurrentAudioDevice()->getActiveOutputChannels().countNumberOfSetBits()<2)) {
            auto fallback=*savedSettings;
            auto name=fallback.getStringAttribute("audioDeviceName");
            if(name.isEmpty())name=fallback.getStringAttribute("audioOutputDeviceName");
            if(name.startsWithIgnoreCase("ASIO4ALL")) {
                const bool captureDisabled=fallback.getStringAttribute("audioDeviceInChans")=="0";
                if(!captureDisabled)fallback.removeAttribute("audioDeviceInChans");
                fallback.removeAttribute("audioDeviceOutChans");
                deviceManager_.closeAudioDevice();
                error=deviceManager_.initialise(2,2,&fallback,false);
            }
        }

        // On first installation only, an output-only endpoint is a valid
        // playback/Player host. Never replace a saved explicit ASIO route.
        // Physical output is still muted and DIRECT-fenced until verified.
        if(error.isNotEmpty() && !savedRoute) {
            const auto outputError=deviceManager_.initialise(0,2,nullptr,true);
            const auto* candidate=deviceManager_.getCurrentAudioDevice();
            if(outputError.isEmpty() && candidate &&
               candidate->getActiveOutputChannels().countNumberOfSetBits()>=2) {
                startupFallbackReason_="AUTO_OUTPUT_ONLY_NO_CAPTURE";
                error.clear();
            } else if(outputError.isNotEmpty())
                error+=" | Output-only startup: "+outputError;
        }
        if (error.isNotEmpty()) {
            // Retry only a previously verified registration that failed to open.
            // Rejected registrations and post-open identity mismatches are terminal.
            if(savedAsioPreflight) {
                startupAsioRetryIdentity_=*savedAsioPreflight;
                deviceManager_.closeAudioDevice();
            }
            return error;
        }
        startupAsioRetryIdentity_.reset();
        auto* active = deviceManager_.getCurrentAudioDevice();
        if (active == nullptr)
            return "Selected audio backend has no open device";
        if (savedRoute)
        {
            // JUCE's missing-backend XML compatibility logic may otherwise
            // infer another driver by friendly name, even with fallback=false.
            // A persisted manually selected ASIO/WASAPI route must not hijack
            // a different physical output on startup.
            const auto expectedDuplexName = savedSettings->getStringAttribute ("audioDeviceName");
            const auto inputName = expectedDuplexName.isNotEmpty()
                ? expectedDuplexName
                : savedSettings->getStringAttribute ("audioInputDeviceName");
            const auto outputName = expectedDuplexName.isNotEmpty()
                ? expectedDuplexName
                : savedSettings->getStringAttribute ("audioOutputDeviceName");
            juce::AudioDeviceManager::AudioDeviceSetup actual;
            deviceManager_.getAudioDeviceSetup (actual);
            if ((expectedBackend.isNotEmpty() &&
                 deviceManager_.getCurrentAudioDeviceType() != expectedBackend)
                || (inputName.isNotEmpty() && actual.inputDeviceName != inputName)
                || (outputName.isNotEmpty() && actual.outputDeviceName != outputName))
            {
                deviceManager_.closeAudioDevice();
                return "Saved audio route identity changed: choose an explicit ASIO/WASAPI device in AUDIO SETUP";
            }
        }
        std::optional<std::pair<int,int>> firstRunMain;
        if(firstRunVendorAsio) {
            // Preserve all verified pins; a unique hardware MAIN pair is
            // independent of the total number of exposed playback pins.
            const auto fail=[this]{deviceManager_.closeAudioDevice();
                return juce::String("First-run ASIO pins or MAIN pair could not be verified");};
            const auto ins=active->getInputChannelNames(),outs=active->getOutputChannelNames();
            if(!savedAsioPreflight||!active->isOpen()||outs.size()<2||outs.size()>64||
                ins.size()>64)return fail();
            auto setup=deviceManager_.getAudioDeviceSetup();
            setup.inputChannels.clear();setup.outputChannels.clear();
            setup.inputChannels.setRange(0,ins.size(),true);
            setup.outputChannels.setRange(0,outs.size(),true);
            firstRunMain=armix::session::MixerDeviceBindingPolicy::initialDedicatedAsioMainPhysicalPair(setup.outputChannels,outs);
            if(!firstRunMain)return fail();
            setup.useDefaultInputChannels=false;setup.useDefaultOutputChannels=false;
            if(active->getActiveInputChannels()!=setup.inputChannels||
               active->getActiveOutputChannels()!=setup.outputChannels){
                // Cache the exact accepted pin selection in JUCE's state too;
                // the first-run owner authorizes disk persistence separately.
                if(deviceManager_.setAudioDeviceSetup(setup,true).isNotEmpty())return fail();
                active=deviceManager_.getCurrentAudioDevice();
            }
            const auto actual=deviceManager_.getAudioDeviceSetup();
            if(!active||!active->isOpen()||deviceManager_.getCurrentAudioDeviceType()!="ASIO"||
                actual.inputDeviceName!=setup.inputDeviceName||actual.outputDeviceName!=setup.outputDeviceName||
                active->getInputChannelNames()!=ins||active->getOutputChannelNames()!=outs||
                active->getActiveInputChannels()!=setup.inputChannels||
                active->getActiveOutputChannels()!=setup.outputChannels)return fail();
        }
        if(firstRunPlayback) {
            const auto setup=deviceManager_.getAudioDeviceSetup();
            const auto fault=armix::device::WasapiEndpointIdentityGuard::verifyRender(
                *firstRunPlayback,setup.outputDeviceName);
            if(fault.isNotEmpty()||!active->isOpen()||
               active->getActiveOutputChannels().countNumberOfSetBits()<2||
               !setup.inputDeviceName.isEmpty()||!active->getActiveInputChannels().isZero()) {
                deviceManager_.closeAudioDevice();
                return fault.isNotEmpty()?fault:juce::String("Headphone or speaker output could not start");
            }
        }
        // The native registration comparison MUST complete while the DIRECT
        // fence is still suspended. approveDirectRoute() publishes permission
        // only AFTER its post-open full CLSID/key check has succeeded.
        if (!approveDirectRoute (savedAsioPreflight
                                 ? &*savedAsioPreflight : nullptr))
        {
            deviceManager_.closeAudioDevice();
            return "Device backend or saved ASIO registration changed; choose AUDIO SETUP explicitly";
        }
        if (savedAsioPreflight)
            asioRegistrationScope_ = "SAVED_PREFLIGHT_POSTOPEN_REGISTRATION_CONSISTENT";
        const auto sessionError=startUnpatchedProductionSession(firstRunMain);
        if(sessionError.isNotEmpty())
            return "Native production mixer cannot start: "+sessionError;
        firstRunVendorAsioEpoch_=firstRunVendorAsio?dryRoutingLab_.epoch():0;
        return {};
    }

    bool savedAsioStartupRetryAvailable() const noexcept {return startupAsioRetryIdentity_.has_value();}
    void stop()
    {
        // Shutdown alone joins the software worker, before any owner teardown.
        primaryRenderClock_.cancelStandby(discardClockTicket_);
        revokeStandbyOutput();
        discardWorker_.stopAndJoin();
        stopStandbyOutput();
        discardClockTicket_=0;
        soundPad_.stopAll();
        startupAsioRetryIdentity_.reset();
        dryRoutingLab_.disable();
        directFence_.suspend();
        asioPinnedRegistration_ = {};
        asioRegistrationScope_ = "NONE";
        secondaryOutput_.stop(); // stop independent OBS consumer before audio graph teardown
        clearDlmsWasapiEndpoint();
        resetExtWasapi();
        independent_.close();
        detach();
        soundPadRate_.store(0,std::memory_order_release);
        soundPad_.resetQuiescent(); // callback detached; release PCM on CONTROL
        handoff_.resetAfterStop (graphOwned_.get());
        // Last owner releases vendor resources exactly once after detach.
        // Reused instances remain valid until their final control-owned slot.
        stagedOwner_.reset();
        fxMovePhase_.store (0, std::memory_order_release);
        fxMovePendingOrder_.store (Graph::canonicalOrder, std::memory_order_relaxed);
        for (int i = 0; i < graphOwned_->count; ++i)
        {
            graphOwned_->slots[i] = Slot {}; // last-owner control release
        }
        graphOwned_->count = 0;
        deviceManager_.closeAudioDevice();
        dryRoutingLab_.poll();
    }

    // Route MAIN to a user-selected secondary playback device
    // (hardware or software). No second MIX/FX engine.
    bool secondarySharesExt() const noexcept {return secondaryOutput_.shared();}
    bool hasExtIntentForEndpoint(const std::wstring& id) const {
        if(id.empty()||extWasapiIntentOwner_!=dryRoutingLab_.programmeWorkspace())return false;
        const auto endpoint=juce::String(id.c_str());
        return std::any_of(extWasapiIntent_.begin(),extWasapiIntent_.end(),
            [&](const auto& intent){return intent.endpointId==endpoint;});
    }
    bool canShareWithExt(const juce::String& selected,const std::wstring& id) const {
        return extWasapiOwnerCurrent()&&!id.empty()&&
            bool(extWasapi_.plainReady({selected.toWideCharPointer(),id},extWasapiEpoch_));
    }
    bool hasDlmsIntentForEndpoint(const std::wstring& id) const {
        if(id.empty())return false;
        const auto identity=juce::String(id.c_str());
        return std::any_of(dlmsLocalIntents_.begin(),dlmsLocalIntents_.end(),[&](const auto& row){
            return row.second.type==DlmsOutputIntent::Type::wasapi&&row.second.identity==identity;
        });
    }
    bool canShareWithDlms(const juce::String& selected,const std::wstring& id) const {
        if(!extWasapiOwnerCurrent()||id.empty()||!dlmsOwnsWasapiEndpoint(selected,id))return false;
        const auto choice=extWasapi_.plainReady({selected.toWideCharPointer(),id},extWasapiEpoch_,true);
        return hasDlmsWasapiChoice(choice);
    }
    juce::String connectSecondaryOutput(const juce::String& selected,
                                             const std::wstring& expectedEndpointId={},bool allowExtSum=false) {
        ++secondarySelectionSerial_;
        const bool dlms=dlmsOwnsWasapiEndpoint(selected,expectedEndpointId);
        if(dlms&&(!allowExtSum||!canShareWithDlms(selected,expectedEndpointId)))
            return "Choose the verified DLMS destination from the MON menu.";
        if(independent_.active() || routeReconfiguring_.load(std::memory_order_acquire) ||
           handoff_.busy() || !directFence_.permitted() || !dryRoutingLab_.hasExplicitRoute() ||
           diagnosticRoute_.load(std::memory_order_acquire)
                !=armix::diagnostics::Route::normal)
            return "Additional output needs a ready audio device and accepted mixer routing";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||!device->isOpen())return "Direct capture/output hardware is not available";
        const auto setup=deviceManager_.getAudioDeviceSetup();
        if(knownVirtualCableFeedbackPair(setup.inputDeviceName,selected))
            return "Additional output would feed the same virtual cable back into the mixer";
        const auto epoch=dryRoutingLab_.epoch();
        const auto rate=device->getCurrentSampleRate();
        const auto period=device->getCurrentBufferSizeSamples();
        if(allowExtSum||extWasapi_.owns({selected.toWideCharPointer(),expectedEndpointId})){
            if(!allowExtSum||(!dlms&&!canShareWithExt(selected,expectedEndpointId)))
                return "This output is assigned to EXT. Use its SUM EXT choice when ready.";
            const auto current=armix::device::WasapiEndpointIdentityGuard::resolveRender(selected);
            if(!current.ok())return current.error;
            if(current.selection.id!=expectedEndpointId)
                return "Playback endpoint changed; refresh the MON menu";
            const auto shared=extWasapi_.plainReady(current.selection,epoch,dlms);
            if(dlms&&!hasDlmsWasapiChoice(shared))return "DLMS output changed; refresh the MON menu";
            if(!shared||!extWasapiOwnerCurrent()||epoch!=dryRoutingLab_.epoch())
                return "EXT playback is no longer ready; refresh the MON menu";
            secondaryOutput_.openShared(selected,expectedEndpointId,0.);
            secondaryExtChoice_=shared;
            secondaryProtectedMonitor_.store(dlms,std::memory_order_release);
            return {};
        }
        const auto error=secondaryOutput_.open(selected,device->getName(),rate,period,expectedEndpointId);
        if(!secondaryOutput_.shared()){
            secondaryExtChoice_={};
            secondaryProtectedMonitor_.store(false,std::memory_order_release);
        }
        if(error.isNotEmpty())return error;
        // Recheck the actual ID before ARM. A native message can run during device open.
        if(dlmsOwnsWasapiEndpoint({},secondaryOutput_.endpointId())||
           extWasapi_.owns({{},secondaryOutput_.endpointId()})){
            secondaryOutput_.stop();
            return "This playback device is assigned to DLMS or EXT. Select a different output for STREAM.";
        }
        auto* current=deviceManager_.getCurrentAudioDevice();
        if(!current || current!=device || dryRoutingLab_.epoch()!=epoch ||
           !directFence_.permitted() || current->getCurrentSampleRate()!=rate ||
           current->getCurrentBufferSizeSamples()!=period){
            secondaryOutput_.stop();return "Primary audio changed during connection; choose the output again";
        }
        return {};
    }
    // One explicit destination selection is consent to open and send MAIN.
    // Never manipulate primary output intent or its ASIO clock.
    juce::String enableSecondaryOutput(const juce::String& selected,
                                             const std::wstring& expectedEndpointId={},bool allowExtSum=false) {
        if(dryRoutingLab_.nativeBusPatchAwaitingCallback())
            return "Wait for the mixer output mapping to finish";
        if(secondaryOutput_.ready()&&!secondaryOutput_.faulted()&&secondaryOutput_.name()==selected&&
           (expectedEndpointId.empty()||secondaryOutput_.endpointId()==expectedEndpointId))
            return secondaryOutput_.armed()?juce::String{}:armSecondaryOutput(true);
        // Failure to switch a MON destination must not discard the last
        // working endpoint. Restore only its exact identity, never a default.
        const auto prior=captureSecondaryResumeIntent();
        const auto previousEpoch=dryRoutingLab_.epoch();
        const auto error=connectSecondaryOutput(selected,expectedEndpointId,allowExtSum);
        const auto result=error.isNotEmpty()?error:armSecondaryOutput(true);
        if(result.isEmpty())return {};
        if(error.isEmpty())secondaryOutput_.stop();
        if(prior&&(!secondaryOutput_.ready()||secondaryOutput_.faulted())&&
           dryRoutingLab_.epoch()==previousEpoch&&dryRoutingLab_.programmeWorkspace()==prior->workspace&&
           secondaryProgrammeSource_.load(std::memory_order_acquire)==prior->source){
            auto restore=connectSecondaryOutput(prior->name,prior->endpointId,prior->shareExt);
            if(restore.isEmpty()){
                restore=armSecondaryOutput(true);
                if(restore.isNotEmpty())secondaryOutput_.stop();
            }
            if(restore.isNotEmpty())return result+"; previous monitor could not be restored: "+restore;
        }
        return result;
    }
    bool hasSecondaryProgrammeSource() const noexcept {
        return secondaryProgrammeSource_.load(std::memory_order_acquire)!=0;
    }
    bool secondaryProgrammeSourceValid() const noexcept {
        const auto id=secondaryProgrammeSource_.load(std::memory_order_acquire);
        return !id||(secondaryProgrammeEpoch_.load(std::memory_order_acquire)==dryRoutingLab_.epoch()&&
            secondaryProgrammeWorkspace_.load(std::memory_order_acquire)==dryRoutingLab_.programmeWorkspace()&&
            dryRoutingLab_.programmeSourceEligible(armix::mixer::ChannelId{id}));
    }
    // CONTROL only. Revoke the old producer ticket BEFORE changing the
    // source. Rearm only the existing WASAPI clock; ASIO is never detached.
    // Invalid/deleted sources remain assigned but cannot fall back to MAIN.
    juce::String selectSecondaryProgramme(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,armix::mixer::ChannelId id) {
        if(!secondaryResumeReady()||!attached_||fxMovePhase_.load(std::memory_order_acquire)!=0||
           !dryRoutingLab_.programmeSourceRequestMatches(ep,rev,roster,id))
            return "Programme source unavailable · refresh the mixer routing";
        const auto previous=secondaryProgrammeSource_.load(std::memory_order_acquire);
        if(previous==id.value&&secondaryProgrammeSourceValid())return {};
        ++secondarySelectionSerial_;
        const bool armed=secondaryOutput_.armed();
        secondaryOutput_.disarm();
        secondaryProgrammeAppliedTicket_.store(0,std::memory_order_release);
        secondaryProgrammeEpoch_.store(ep,std::memory_order_release);
        secondaryProgrammeWorkspace_.store(dryRoutingLab_.programmeWorkspace(),std::memory_order_release);
        secondaryProgrammeSource_.store(id.value,std::memory_order_release);
        if(armed)return armSecondaryOutput(true);
        return {};
    }
    juce::String armSecondaryOutput(bool wanted) {
        if(!wanted)++secondarySelectionSerial_;
        if(wanted&&dlmsOwnsWasapiEndpoint({},secondaryOutput_.endpointId())&&
           !(secondaryOutput_.shared()&&hasDlmsWasapiChoice(secondaryExtChoice_)))
            return "This DLMS output is still preparing; keep the current MON selection.";
        if(wanted&&!secondaryProgrammeSourceValid())
            return "Programme source changed or unavailable · select the source again";
        if(wanted&&dryRoutingLab_.nativeBusPatchAwaitingCallback())
            return "Wait for native bus mapping callback readback before arming STREAM";
        if(wanted && (independent_.active() || !directFence_.permitted() ||
           !dryRoutingLab_.hasExplicitRoute() ||
           routeReconfiguring_.load(std::memory_order_acquire) ||
           diagnosticRoute_.load(std::memory_order_acquire)
                !=armix::diagnostics::Route::normal))
            return "Secondary output requires accepted native route and verified DIRECT clock";
        if(!secondaryOutput_.arm(wanted))
            return "Secondary playback endpoint is unavailable or has a device fault; reconnect explicitly";
        if(wanted&&secondaryOutput_.shared()&&
           (!extWasapiOwnerCurrent()||!publishExtWasapi(extWasapiEpoch_,extWasapiAccepted_))){
            secondaryOutput_.disarm();
            return "Shared MON/EXT endpoint could not be verified; refresh and retry";
        }
        return {};
    }
    // Resume only a previously armed sink with the full endpoint ID.
    struct SecondaryResumeIntent {
        juce::String name,driver;
        std::wstring endpointId;
        std::uint64_t workspace=0,source=0;
        bool shareExt=false;
        juce::String sourceBackend;
        std::uint64_t sourceEpoch=0;
        std::wstring sourceWasapiRenderId;
    };
    std::optional<SecondaryResumeIntent> captureSecondaryResumeIntent() {
        if(!secondaryOutput_.armed()||secondaryOutput_.endpointId().empty()||
           !secondaryProgrammeSourceValid())return {};
        juce::String driver,backend;
        std::wstring wasapiId;
        const auto epoch=dryRoutingLab_.epoch();
        if(driverReadbackBlocked_){
            if(!acceptedMixerBinding_||acceptedMixerBinding_->backend!="ASIO"||
               !directFence_.permitted()||!asioPinnedRegistration_.valid())return {};
            driver=acceptedMixerBinding_->playback;
            backend=acceptedMixerBinding_->backend;
        }else{
            auto* d=deviceManager_.getCurrentAudioDevice();
            if(!d||!d->isOpen())return {};
            driver=d->getName();
            backend=deviceManager_.getCurrentAudioDeviceType();
            if(armix::device::DirectWasapiRecoveryMode::supported(backend.toRawUTF8())){
                if(!directFence_.permitted()||!acceptedWasapiBinding_||
                   acceptedWasapiBinding_->epoch!=epoch||
                   acceptedWasapiBinding_->backend!=backend||
                   acceptedWasapiBinding_->endpoints.renderId.empty())return {};
                wasapiId=acceptedWasapiBinding_->endpoints.renderId;
            }
        }
        return SecondaryResumeIntent{secondaryOutput_.name(),driver,secondaryOutput_.endpointId(),
            dryRoutingLab_.programmeWorkspace(),secondaryProgrammeSource_.load(std::memory_order_acquire),
            secondaryOutput_.shared(),backend,epoch,std::move(wasapiId)};
    }
    bool ownsSecondaryResumeWorkspace(const SecondaryResumeIntent& intent) const noexcept {
        return intent.workspace==dryRoutingLab_.programmeWorkspace()&&
            intent.source==secondaryProgrammeSource_.load(std::memory_order_acquire)&&
            secondaryProgrammeSourceValid();
    }
    // CONTROL only, also safe while the device object is absent. The old
    // accepted ASIO identity is checked again by reattachRetainedAsioMixer().
    bool retainedSecondaryIntentMatches(const SecondaryResumeIntent& intent,
                                        std::uint64_t capturedEpoch) const noexcept {
        return intent.sourceBackend=="ASIO"&&secondaryOutput_.faulted() && !secondaryOutput_.armed() &&
            hasRetainedNativeSession() && acceptedMixerBinding_ &&
            acceptedMixerBinding_->backend=="ASIO" &&
            acceptedMixerBinding_->playback==intent.driver &&
            asioPinnedRegistration_.valid() && !intent.endpointId.empty() &&
            armix::device::mayCarrySecondaryAcrossDeviceEpoch(capturedEpoch,retainedNativeEpoch(),
                dryRoutingLabEpoch(),intent.workspace,dryRoutingLab_.programmeWorkspace(),
                intent.source,secondaryProgrammeSource_.load(std::memory_order_acquire));
    }
    // Only the caller that successfully reattached the retained document
    // may retoken this parked intent. Never silently fall back to MAIN.
    bool retokenReattachedSecondaryIntent(SecondaryResumeIntent& intent,std::uint64_t epoch) {
        if(epoch!=dryRoutingLabEpoch()||!directRouteAuthorized()||!hasBoundMixerRoute()||
           !secondarySourceMatches(intent)||!secondaryProgrammeSourceValid()||
           intent.source!=secondaryProgrammeSource_.load(std::memory_order_acquire))return false;
        intent.workspace=dryRoutingLab_.programmeWorkspace();
        return epoch==dryRoutingLabEpoch();
    }
    // Called only after a verified restore of the same captured offline
    // workspace and surviving programme. The old source token is not a new ARM.
    bool retokenOfflineSecondaryIntent(SecondaryResumeIntent& intent,
                                      std::uint64_t oldEpoch,std::uint64_t epoch) {
        if(epoch!=dryRoutingLabEpoch()||!directRouteAuthorized()||!hasBoundMixerRoute()||
           !sameRetainedAsioDriver()||!secondarySourceMatches(intent)||
           intent.source!=secondaryProgrammeSource_.load(std::memory_order_acquire))return false;
        if(intent.source) {
            if(secondaryProgrammeEpoch_.load(std::memory_order_acquire)!=oldEpoch||
               secondaryProgrammeWorkspace_.load(std::memory_order_acquire)!=intent.workspace||
               !dryRoutingLab_.programmeSourceEligible(armix::mixer::ChannelId{intent.source}))return false;
            secondaryProgrammeEpoch_.store(epoch,std::memory_order_release);
            secondaryProgrammeWorkspace_.store(dryRoutingLab_.programmeWorkspace(),std::memory_order_release);
            secondaryProgrammeAppliedTicket_.store(0,std::memory_order_release);
        }
        return retokenReattachedSecondaryIntent(intent,epoch);
    }
    // CONTROL preflight: the currently admitted native PCM revision and
    // physical mapping must have been observed by a completed callback.
    bool verifiedMainPlaybackObserved() const noexcept {
        return !dryRoutingLab_.channelIdPhysicalPcmActive()||dryRoutingLab_.nativeBusOutputObserved();
    }
    bool secondaryResumeReady() const noexcept {
        return directFence_.permitted()&&dryRoutingLab_.hasExplicitRoute()&&dryRoutingLab_.ready()&&
            !dryRoutingLab_.nativeBusPatchAwaitingCallback()&&!handoff_.busy()&&
            !routeReconfiguring_.load(std::memory_order_acquire)&&!independent_.active()&&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal;
    }
    bool secondarySourceMatches(const SecondaryResumeIntent& intent) {
        if(driverReadbackBlocked_)return false; // cached identity cannot authorize ARM
        auto* d=deviceManager_.getCurrentAudioDevice();
        if(!d||!d->isOpen()||d->getName()!=intent.driver||intent.endpointId.empty())return false;
        const auto backend=deviceManager_.getCurrentAudioDeviceType();
        if(backend=="ASIO")return intent.sourceBackend==backend; // existing ASIO recovery owns reattachment
        // This is the accepted, already-open primary; never scan/open the
        // primary or use a name match alone to resume WASAPI monitoring.
        return directFence_.permitted()&&acceptedWasapiBinding_&&
            acceptedWasapiBinding_->backend==backend&&
            acceptedWasapiBinding_->epoch==dryRoutingLab_.epoch()&&
            d->getCurrentSampleRate()==acceptedWasapiBinding_->rate&&
            d->getCurrentBufferSizeSamples()==acceptedWasapiBinding_->frames&&
            armix::device::sameWasapiMonitorSource(intent.sourceBackend.toRawUTF8(),backend.toRawUTF8(),
                intent.sourceEpoch,dryRoutingLab_.epoch(),intent.sourceWasapiRenderId,
                acceptedWasapiBinding_->endpoints.renderId);
    }
    juce::String restoreSecondaryOutput(const SecondaryResumeIntent& intent) {
        if(!secondaryResumeReady()||!secondarySourceMatches(intent))
            return "Additional output could not verify the previous audio route";
        // A graph-only mode change has not invalidated the prepared clock.
        // Reuse the exact healthy render device, without closing/reopening it.
        // Source stop/start invalidates ready(), so driver/rate changes still
        // go through full preparation and two-phase identity verification.
        if(secondaryOutput_.ready()&&!secondaryOutput_.faulted()&&
           secondaryOutput_.name()==intent.name&&secondaryOutput_.endpointId()==intent.endpointId) {
            const auto setup=deviceManager_.getAudioDeviceSetup();
            if(knownVirtualCableFeedbackPair(setup.inputDeviceName,intent.name))
                return "Additional output would feed the same virtual cable back into the mixer";
            const auto current=armix::device::WasapiEndpointIdentityGuard::resolveRender(intent.name);
            if(!current.ok())return current.error;
            if(current.selection.id!=intent.endpointId)
                return "Additional output device identity changed; choose the device again";
            return armSecondaryOutput(true);
        }
        const auto error=connectSecondaryOutput(intent.name,intent.endpointId,intent.shareExt);
        if(error.isNotEmpty())return error;
        const auto armed=armSecondaryOutput(true);
        if(armed.isNotEmpty())secondaryOutput_.stop();
        return armed;
    }
    void disarmSecondaryOutput() noexcept {++secondarySelectionSerial_;secondaryOutput_.disarm();}
    void disconnectSecondaryOutput(){++secondarySelectionSerial_;secondaryOutput_.stop();}
    // Verified endpoint identity is a machine preference, not ARM authority.
    std::wstring secondarySelectedEndpointId() const {
        return secondaryOutput_.ready()&&!secondaryOutput_.faulted()?secondaryOutput_.endpointId():std::wstring{};
    }
    bool secondaryArmed() const noexcept{return secondaryOutput_.armed();}
    std::uint64_t secondaryPlaybackTicket() const noexcept {return secondaryOutput_.captureProducerTicket();}
    bool canKeepNewProjectSecondary() const noexcept {
        // A standalone MON that copies MAIN stays on the same clock and
        // output pair. Project-owned programme IDs and shared EXT do not.
        return !secondaryOutput_.armed()||(!secondaryOutput_.shared()&&
            !hasSecondaryProgrammeSource()&&secondaryPlaybackTicket()!=0);
    }
    bool secondaryPlaybackObserved(std::uint64_t ticket) const noexcept {
        // The secondary clock can consume injected zero blocks as well as
        // routed PCM. A running clock alone cannot acknowledge startup.
        if(!ticket||secondaryProgrammeAppliedTicket_.load(std::memory_order_acquire)!=ticket)return false;
        if(secondaryOutput_.shared())
            return secondaryOutput_.captureProducerTicket()==ticket&&extWasapiOwnerCurrent()&&
                extWasapi_.playbackReceipt(secondaryExtChoice_).observed;
        return secondaryOutput_.playbackObserved(ticket);
    }
    bool secondaryFaulted() const noexcept{return secondaryOutput_.faulted();}

    // FAST1: control-thread output arm preflight; physical MUTE always works.
    // No auto-arm on device reopen, no RT allocation or driver reconfiguration.
    // Names are only an extra conservative policy for one identifiable
    // VB-Cable *self loop*. Never guess that an arbitrary virtual endpoint
    // equals another physical card; the native output gate remains primary.
    static bool knownVirtualCableFeedbackPair(const juce::String& capture,
                                              const juce::String& playback) noexcept
    {
        const auto in=capture.toLowerCase(),out=playback.toLowerCase();
        return (in.contains("vb-audio") || out.contains("vb-audio")) &&
               in.contains("cable output") && out.contains("cable input");
    }

    // Explicit operator ARM/Resume authorizes the verified output on an
    // accepted ChannelId PCM graph, independently of physical input patches.
    // SOURCE NONE is valid silence (or internal PLAYER/WIRE/FX processing).
    // Keep the legacy M4 source requirement and all device, feedback,
    // mapping/readback and transition safety fences below.
    juce::String liveOutputArmFault() {
        return liveOutputArmFault(!dryRoutingLab_.channelIdPhysicalPcmActive());
    }
    juce::String liveOutputArmFault(bool requirePhysicalSource)
    {
        // Every ARM caller shares this fence, including Player/SoundPad
        // first sound. Never query a held driver's native device object.
        if(driverReadbackBlocked_)return "Audio driver is not responding; waiting for recovery.";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if (!device || !device->isOpen() || !directFence_.permitted()
            || independent_.active())
            return "Select a verified DIRECT ASIO/Windows Audio device first.";
        // Do not turn on a known VB-Cable -> same VB-Cable feedback loop,
        // even if JS or an external host sends a monitor request. CONTROL
        // thread only; no DSP callback cost, no implicit hardware redirect.
        juce::AudioDeviceManager::AudioDeviceSetup currentSetup;
        deviceManager_.getAudioDeviceSetup(currentSetup);
        if (knownVirtualCableFeedbackPair(currentSetup.inputDeviceName,
                                          currentSetup.outputDeviceName))
            return "MONITOR OFF: VB-Cable capture/playback self-loop. Choose a physical output or separate virtual cable.";
        if (routeReconfiguring_.load(std::memory_order_acquire) || handoff_.busy()
            || !dryRoutingLab_.active() || !dryRoutingLab_.ready()
            || !dryRoutingLab_.hasExplicitRoute())
            return "Apply a real INPUT PATCH and wait for native routing ACK.";
        if (device->getActiveOutputChannels().countNumberOfSetBits()<2)
            return "MAIN needs two verified hardware output pins.";
        if(dryRoutingLab_.nativeBusPatchAwaitingCallback())
            return "Wait for native output mapping callback readback before START AUDIO.";
        if(dryRoutingLab_.channelIdPhysicalPcmActive())
            return !requirePhysicalSource || dryRoutingLab_.hasVerifiedNativeSources()
                ?juce::String{}:juce::String("No physical input assigned. Select a channel IN first.");
        const auto readback=dryRoutingLab_.status(device);
        const auto accepted=readback.getProperty("acceptedRoute",juce::var());
        const auto channels=accepted.getProperty("channels",juce::var());
        const auto* rows=channels.getArray();
        if (!rows) return "No native-accepted channel mapping available.";
        bool physicalSource=false;
        for (const auto& row:*rows)
            if(row.getProperty("mode",juce::var()).toString()=="MONO" ||
               row.getProperty("mode",juce::var()).toString()=="STEREO")
            {physicalSource=true;break;}
        if (!physicalSource && requirePhysicalSource)
            return "No physical input assigned. Connect CH1/CH2 first.";
        return {};
    }
    // User/approved-workflow MAIN intent is NOT the volatile JUCE callback gate.
    // Screen-off does not touch either; device stop gates only physical output.
    void setMonitorEnabled (bool value) noexcept {
        mainOutputIntent_.operatorRequested(value);
        refreshStandbyMute();
        monitor_.store(value,std::memory_order_release);
        if (!value) {dryRoutingLab_.revokePfl();resumeMainAfterAsioReset_.store(false,std::memory_order_release);}
    }
    bool isMonitorEnabled() const noexcept { return monitor_.load(std::memory_order_acquire); }
    bool wantsMainContinuation() const noexcept { return mainOutputIntent_.desired(); }
    bool mayResumeVerifiedMainEpoch(std::uint64_t authorizedEpoch,bool operatorMuted) const noexcept {
        return mainOutputIntent_.mayResumeVerifiedEpoch(authorizedEpoch,dryRoutingLabEpoch(),operatorMuted);
    }
    bool mayResumeCapturedMain(bool wasArmed,std::uint64_t epoch,
                               std::uint64_t revision,bool operatorMuted) const noexcept {
        return mainOutputIntent_.mayResumeTemporaryMute(wasArmed,
            epoch==dryRoutingLabEpoch() && revision==outputArmRevision(),operatorMuted);
    }
    bool mainInterruptedByDevice() const noexcept { return mainOutputIntent_.interrupted(); }
    std::uint64_t directCallbackCount() const noexcept {
        return callbackCompletedCount_.load(std::memory_order_acquire);
    }
    // CONTROL read-only observation of the existing nonblocking RT owner.
    // Standby work must never count as a hardware callback in flight.
    bool directCallbackInFlight() const noexcept {
        return primaryRenderClock_.hardwareInFlight();
    }
    // Emergency output mute, not a prerequisite for receiving audio.
    void setOutputMuted (bool mute) noexcept { monitor_.store (!mute, std::memory_order_release); if(mute){dryRoutingLab_.revokePfl();} }
    bool isOutputMuted() const noexcept { return !monitor_.load (std::memory_order_acquire); }
    bool allOutputsDisarmed() const noexcept {
        return isOutputMuted() && !secondaryOutput_.armed();
    }
    bool directRouteAuthorized() const noexcept { return directFence_.permitted(); }
    bool unexpectedDirectRoute() const noexcept
    {
        return directFence_.fault() == armix::device::DirectRouteFence::Fault::unexpectedRoute;
    }
    // Native AUDIO SETUP is the explicit user authorization boundary.
    // Suppress any live output while selecting/changing a device, even if JUCE
    // starts its new callback before the selector window is closed.
    void beginManualAudioSetup(bool preserveMonitorIntent=false) noexcept {
        offeredWasapiBinding_.reset();
        if(!preserveMonitorIntent)resumeMainAfterAsioReset_.store(false,std::memory_order_release);
        else if(wantsMainContinuation())resumeMainAfterAsioReset_.store(true,std::memory_order_release);
        setOutputMuted(true);
        secondaryOutput_.disarm();
        directFence_.suspend();
        // Do NOT disable the accepted ChannelId graph. Audio Setup is a
        // device-binding operation, not an implicit CLEAR MIXER command.
        // The JUCE selector may change the driver before its window closes.
    }
    bool finishManualAudioSetup(
            armix::session::MixerDeviceBindingPolicy::Mode mode=
                armix::session::MixerDeviceBindingPolicy::Mode::verifiedAsioRestart,
            bool deferRetainedRebind=false) {
        if(!approveDirectRoute())return false;
        // Pending offline edits own the document. Verify the physical edge
        // only; the caller must publish that exact newer graph before MAIN.
        if(deferRetainedRebind)return true;
        using Decision=armix::device::DeviceSessionDecision;
        switch(armix::device::decideDeviceSession(
                   true,dryRoutingLab_.ready(),
                   dryRoutingLab_.hasAuthoredMixerContent())) {
            case Decision::retainBoundMixer:
                return true; // no-op dialog: keep the exact FX/WIRE/PCM graph
            case Decision::createFirstSilentMixer:
                return startUnpatchedProductionSession().isEmpty();
            case Decision::retainUnboundMixer: {
                using Mode=armix::session::MixerDeviceBindingPolicy::Mode;
                // Explicit MAIN selection still uses the existing same-format
                // retained FX owners. Only the mapping policy changes.
                const auto retainedMode=mode==Mode::verifiedMainPinApply?
                    mode:Mode::verifiedAsioRestart;
                return reattachRetainedAsioMixer(retainedMode) || rebindRetainedWasapiSession();
            }
            case Decision::rejectedDevice:
                return false;
        }
        return false;
    }
    // Explicit operator consent can bind matching numbered pins on another
    // uniquely identified WASAPI endpoint pair. It never authorizes output.
    bool stageRetainedWasapiPortMapping() {
        offeredWasapiBinding_.reset();
        if(!hasRetainedUnboundMixer() || !acceptedWasapiBinding_)return false;
        try {
            auto current=inspectWasapiBinding();
            if(!current || !acceptedWasapiBinding_->samePinLayout(*current) ||
               acceptedWasapiBinding_->sameEndpoints(*current) ||
               acceptedWasapiBinding_->rate!=current->rate)
                return false;
            offeredWasapiBinding_=std::move(current);
            return true;
        } catch(...) {return false;}
    }
    bool confirmRetainedWasapiPortMapping() {
        auto offered=std::move(offeredWasapiBinding_);
        offeredWasapiBinding_.reset();
        return offered && hasRetainedUnboundMixer() && directFence_.permitted() &&
               rebindRetainedWasapiSession(&*offered);
    }
    // CONTROL only: positively resolve the original active endpoint before
    // reopening after an OS arrival. A progressing incidental default
    // callback is not proof of the original endpoint returning.
    bool retainedWasapiReopenTargetAvailable(const juce::AudioDeviceManager::AudioDeviceSetup& wanted,
                                            const juce::String& backend) {
        if(driverReadbackBlocked_||!hasRetainedNativeSession()||!acceptedWasapiBinding_||
           !allOutputsDisarmed()||independent_.active()||
           !armix::device::DirectWasapiRecoveryMode::same(
               acceptedWasapiBinding_->backend.toRawUTF8(),backend.toRawUTF8()))return false;
        const auto selected=resolveDirectWasapiEndpoints(wanted);
        return selected&&armix::device::EndpointIdentityPolicy::sameDirectIdentity(
            acceptedWasapiBinding_->endpoints,*selected);
    }
    bool retainedWasapiCallbackMatches() {
        if(!acceptedWasapiBinding_)return false;
        const auto current=inspectWasapiBinding(false);
        return current&&acceptedWasapiBinding_->sameEndpoints(*current)&&
            acceptedWasapiBinding_->samePinLayout(*current);
    }
    // A UI receipt, not an endpoint probe. The accepted stable identity is
    // current only after native render published this epoch and graph.
    std::wstring_view verifiedLiveWasapiRenderId() const noexcept {
        if(!acceptedWasapiBinding_||!directFence_.permitted()||
           acceptedWasapiBinding_->epoch!=dryRoutingLab_.epoch()||
           !dryRoutingLab_.ready()||!dryRoutingLab_.channelIdPhysicalPcmActive()||
           !dryRoutingLab_.nativeBusOutputObserved())return {};
        return acceptedWasapiBinding_->endpoints.renderId;
    }
    bool recoverSameWasapiMixer() {
        return hasRetainedUnboundMixer() &&
            (directFence_.permitted() || authorizeRetainedWasapiReturn()) &&
            rebindRetainedWasapiSession();
    }
    // Inspect only the already-authorized callback; never open a driver or
    // approve a different WASAPI endpoint on behalf of the offline editor.
    bool verifiedRetainedWasapiReturn(bool allowFormatChange=false) {
        if(!hasRetainedNativeSession() || !allOutputsDisarmed() || !acceptedWasapiBinding_)
            return false;
        if(!directFence_.permitted() && !authorizeRetainedWasapiReturn())return false;
        const auto current=inspectWasapiBinding();
        return current && acceptedWasapiBinding_->sameEndpoints(*current) &&
            acceptedWasapiBinding_->samePinLayout(*current) &&
            (allowFormatChange||acceptedWasapiBinding_->rate==current->rate);
    }
    // The JUCE ASIO device may restart itself after a control panel change.
    // Reauthorize only the previously approved driver class and session.
    bool sameRetainedAsioDriver() {
        return acceptedMixerBinding_&&matchesPinnedAsioDriver(acceptedMixerBinding_->playback);
    }
    // CONTROL-only: announce a virtual ASIO MAIN only from the installed,
    // callback-observed pair and accepted named binding. The driver name
    // alone does not distinguish speakers from its virtual WDM endpoints.
    bool verifiedMainIsVirtualAsio() const {
        if(!acceptedMixerBinding_||acceptedMixerBinding_->backend!="ASIO"||
           !directFence_.permitted()||!dryRoutingLab_.channelIdPhysicalPcmActive()||
           !dryRoutingLab_.nativeBusOutputObserved())return false;
        const auto pair=dryRoutingLab_.acceptedMainCallbackPair();
        const auto& binding=*acceptedMixerBinding_;
        juce::BigInteger pins;pins.parseString(binding.outputMask,16);
        const auto isVirtual=[&](int ordinal){
            if(ordinal<0)return false;
            int pin=pins.findNextSetBit(0);
            while(ordinal>0&&pin>=0){pin=pins.findNextSetBit(pin+1);--ordinal;}
            if(pin<0||pin>=binding.outputNames.size())return false;
            return armix::session::MixerDeviceBindingPolicy::isVirtualAsioOutputLabel(binding.outputNames[pin]);
        };
        return isVirtual(pair[0])&&isVirtual(pair[1]);
    }
    // Cold restore has no retained render graph. It must still prove the
    // selected, pre/post-open pinned ASIO driver, never a name-only route.
    bool matchesPinnedAsioDriver(const juce::String& playback) {
        if(driverReadbackBlocked_)return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !asioPinnedRegistration_.valid() ||
           device->getTypeName()!="ASIO" || device->getName()!=playback)return false;
        const auto registered=armix::device::AsioRegistryIdentityProbe::resolve(
            std::wstring(device->getName().toWideCharPointer()));
        return registered.registration.ok() &&
            asioPinnedRegistration_.sameDriverClass(registered.registration.identity);
    }
    // CONTROL: prove the *installed* native graph still owns this exact
    // live ASIO configuration, not just a matching device selection name.
    // No output gate, FX state call, or driver lifecycle operation here.
    bool verifiedUnchangedLiveAsioBinding() {
        if(!directFence_.permitted() || !dryRoutingLab_.ready() ||
           !dryRoutingLab_.channelIdPhysicalPcmActive() ||
           !dryRoutingLab_.nativeBusOutputObserved() || !sameRetainedAsioDriver())
            return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto ep=dryRoutingLab_.epoch();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if(!device || !device->isOpen() || !acceptedMixerBinding_ ||
           !armix::device::JuceActivePortSnapshot::capture(device,ep,pins,fault))return false;
        const auto live=readMixerBinding(*device);
        const auto& accepted=*acceptedMixerBinding_;
        return armix::session::MixerDeviceBindingPolicy::sameBinding(accepted,live) &&
            accepted.inputNames==live.inputNames && accepted.outputNames==live.outputNames &&
            accepted.frames==live.frames && deviceManager_.getCurrentAudioDevice()==device &&
            dryRoutingLab_.matchesSessionDevice(pins) && dryRoutingLab_.epoch()==ep &&
            directFence_.permitted();
    }
    // JUCE may clear its current setup when a failed reopen has destroyed
    // the driver object. Reconstruct only from the last accepted binding,
    // never from the failed setup or Windows' default.
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> retainedAsioSetupForReopen() {
        if(driverReadbackBlocked_||!acceptedMixerBinding_||acceptedMixerBinding_->backend!="ASIO"||
           !asioPinnedRegistration_.valid()||!attached_||independent_.active()||
           deviceManager_.getCurrentAudioDeviceType()!="ASIO")return {};
        const auto& accepted=*acceptedMixerBinding_;
        const auto registered=armix::device::AsioRegistryIdentityProbe::resolve(
            std::wstring(accepted.playback.toWideCharPointer()));
        if(!registered.registration.ok()||
           !asioPinnedRegistration_.sameDriverClass(registered.registration.identity))return {};
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        setup.outputDeviceName=accepted.playback;
        setup.inputDeviceName=accepted.capture;
        setup.sampleRate=accepted.rate;
        setup.bufferSize=accepted.frames;
        setup.inputChannels.parseString(accepted.inputMask,16);
        setup.outputChannels.parseString(accepted.outputMask,16);
        setup.useDefaultInputChannels=false;
        setup.useDefaultOutputChannels=false;
        if(setup.outputChannels.countNumberOfSetBits()<2)return {};
        return setup;
    }
    struct AsioReturnBinding {
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        juce::StringArray inputs,outputs;
        armix::device::AsioRegistrationPolicy::Identity registration;
    };
    std::optional<AsioReturnBinding> captureAsioReturnBinding() {
        // Read the accepted binding, never the vanished driver object's pins.
        const auto setup=retainedAsioSetupForReopen();
        if(!setup||acceptedMixerBinding_->outputNames.size()<2)return {};
        return AsioReturnBinding{*setup,acceptedMixerBinding_->inputNames,
            acceptedMixerBinding_->outputNames,asioPinnedRegistration_};
    }
    // An open ASIO callback is not an accepted MAIN. Positively distinguish
    // a previously physical MAIN that lost its named pins to a virtual reset.
    // No driver mutation or retained processor reads here.
    bool retainedAsioPhysicalMainLostToVirtual() {
        using Binding=armix::session::MixerDeviceBindingPolicy;
        if(!directFence_.permitted()||!hasRetainedUnboundMixer()||
           !hasRetainedNativeSession()||!allOutputsDisarmed()||!retainedFxSafeForAutomaticCapture()||
           !acceptedMixerBinding_||!Binding::isAsio4All(*acceptedMixerBinding_)||
           masterMute_.load(std::memory_order_acquire)||
           !extWasapiAccepted_.empty()||!extWasapiPending_.empty()||!extWasapiIntent_.empty()||
           dlmsWasapiPending_||std::any_of(dlmsWasapiRoutes_.begin(),dlmsWasapiRoutes_.end(),
                [](const auto& r){return bool(r.choice);}))return false;
        armix::session::MixerSessionDocument doc;
        if(!dryRoutingLab_.describeRetainedAsioSession(doc))return false;
        doc.binding=*acceptedMixerBinding_;
        MixerBindingInspection inspection;
        return inspectNativeMixerSessionBinding(doc,inspection,Binding::Mode::verifiedAsioRestart).isEmpty()&&
            Binding::physicalMainLostToVirtualReset(doc,inspection.live,inspection.pins.outputCount);
    }
    bool selectedRetainedAsioDriverForReopen() {
        return !deviceManager_.getCurrentAudioDevice()&&retainedAsioSetupForReopen().has_value();
    }
    bool authorizeRetainedAsioRestart() {
        if(driverReadbackBlocked_||!hasRetainedNativeSession() || !acceptedMixerBinding_ ||
           acceptedMixerBinding_->backend!="ASIO" || !asioPinnedRegistration_.valid() ||
           !allOutputsDisarmed() || independent_.active() || !attached_ || handoff_.busy() ||
           fxMovePhase_.load(std::memory_order_acquire)!=0 ||
           routeReconfiguring_.load(std::memory_order_acquire) ||
           diagnosticRoute()!=armix::diagnostics::Route::normal)return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !device->isOpen() || device->getTypeName()!="ASIO" ||
           device->getName()!=acceptedMixerBinding_->playback)return false;
        return approveDirectRoute(&asioPinnedRegistration_);
    }
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> asioRestartPinCorrection() {
        using Policy=armix::session::MixerDeviceBindingPolicy;
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !acceptedMixerBinding_ || !directFence_.permitted())return {};
        const auto& previous=*acceptedMixerBinding_;
        const auto live=readMixerBinding(*device);
        if(live.backend!=previous.backend || live.capture!=previous.capture ||
           live.playback!=previous.playback)return {};
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager_.getAudioDeviceSetup(setup);
        const auto correct=[](const juce::String& oldMask,const juce::StringArray& oldNames,
                              const juce::StringArray& newNames,juce::BigInteger& mask,
                              bool& useDefault) {
            if(oldNames==newNames)return false;
            juce::BigInteger before;
            before.parseString(oldMask,16);
            const auto mapped=Policy::translateNamedPins(before,oldNames,newNames);
            if(!mapped || *mapped==mask)return false;
            mask=*mapped;
            useDefault=false;
            return true;
        };
        const bool input=correct(previous.inputMask,previous.inputNames,live.inputNames,
                                 setup.inputChannels,setup.useDefaultInputChannels);
        const bool returning=Policy::addReturningCapturePins(
            dryRoutingLab_.waitingAsioInputs(),live.inputNames,setup.inputChannels);
        const bool output=correct(previous.outputMask,previous.outputNames,live.outputNames,
                                  setup.outputChannels,setup.useDefaultOutputChannels);
        if(!input && !output && !returning)return {};
        setup.useDefaultInputChannels=false;
        setup.useDefaultOutputChannels=false;
        return setup;
    }
    bool reattachRetainedAsioMixer(
            armix::session::MixerDeviceBindingPolicy::Mode mode=
                armix::session::MixerDeviceBindingPolicy::Mode::verifiedAsioRestart) {
        using Policy=armix::session::MixerDeviceBindingPolicy;
        if(mode!=Policy::Mode::verifiedAsioRestart &&
           mode!=Policy::Mode::verifiedMainPinApply)return false;
        if(!acceptedMixerBinding_ || acceptedMixerBinding_->backend!="ASIO" ||
           !hasRetainedNativeSession() || !allOutputsDisarmed() ||
           !directFence_.permitted() || handoff_.busy() ||
           !sameRetainedAsioDriver())return false;
        const auto oldEpoch=retainedNativeEpoch();
        const auto oldWorkspace=dryRoutingLab_.programmeWorkspace();
        const auto programme=secondaryProgrammeSource_.load(std::memory_order_acquire);
        const bool keepProgramme=programme!=0 &&
            secondaryProgrammeEpoch_.load(std::memory_order_acquire)==oldEpoch &&
            secondaryProgrammeWorkspace_.load(std::memory_order_acquire)==oldWorkspace;
        armix::session::MixerSessionDocument document;
        if(!dryRoutingLab_.describeRetainedAsioSession(document))return false;
        document.binding=*acceptedMixerBinding_;
        const bool resetTiming=document.request.alignLiveMonitor||
            document.request.monitorLatencyPolicy!=armix::mixer::MonitorLatencyPolicy::aligned;
        MixerBindingInspection inspected;
        if(inspectNativeMixerSessionBinding(document,inspected,mode).isNotEmpty() ||
           inspected.live.rate!=document.binding.rate ||
           Policy::apply(document,inspected.live,inspected.outputs,inspected.callbackInputs,mode).isNotEmpty() ||
           !dryRoutingLab_.rebindRetainedAsioSession(std::move(document),inspected.pins,
                                                    inspected.live.frames))return false;
        acceptedMixerBinding_=std::move(inspected.live);
        // Same retained document and stable ChannelId only. Full restores
        // still invalidate programme selection; a deleted/ineligible source
        // stays invalid instead of redirecting the broadcast to MAIN.
        if(keepProgramme && dryRoutingLab_.programmeSourceEligible(armix::mixer::ChannelId{programme})) {
            secondaryProgrammeEpoch_.store(inspected.pins.epoch,std::memory_order_release);
            secondaryProgrammeWorkspace_.store(dryRoutingLab_.programmeWorkspace(),std::memory_order_release);
            secondaryProgrammeAppliedTicket_.store(0,std::memory_order_release);
        }
        if(resetTiming)setMonitorEnabled(false); // explicit re-arm after changed timing domain
        return true;
    }
    // A SOURCE NONE starter is not an authored Show: it has no FX/WIRE to
    // rebind, yet still must survive an ASIO STOP/START as an actual PCM
    // mixer. Keep the old playback identity and pin names; no auto-redirect.
    bool hasPristineSilentMixerAwaitingAsio() const noexcept {
        return dryRoutingLab_.hasPristineSilentMixerAwaitingDevice() &&
            acceptedMixerBinding_ && acceptedMixerBinding_->backend=="ASIO" &&
            asioPinnedRegistration_.valid() && attached_ && !independent_.active();
    }
    bool rebuildPristineSilentAsioMixer() {
        if(!hasPristineSilentMixerAwaitingAsio() || !allOutputsDisarmed() ||
           handoff_.busy() ||
           routeReconfiguring_.load(std::memory_order_acquire) ||
           diagnosticRoute()!=armix::diagnostics::Route::normal)return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !device->isOpen() || !sameRetainedAsioDriver())return false;
        const auto current=readMixerBinding(*device);
        if(current.backend!="ASIO" ||
           current.playback!=acceptedMixerBinding_->playback ||
           current.outputMask!=acceptedMixerBinding_->outputMask ||
           current.outputNames!=acceptedMixerBinding_->outputNames ||
           current.rate!=acceptedMixerBinding_->rate)return false;
        if(!approveDirectRoute(&asioPinnedRegistration_))return false;
        return startUnpatchedProductionSession().isEmpty() &&
            dryRoutingLab_.channelIdPhysicalPcmActive();
    }
    bool takeAsioResetMonitorIntent() noexcept {
        return resumeMainAfterAsioReset_.exchange(false,std::memory_order_acq_rel);
    }
    void cancelAsioResetMonitorIntent() noexcept {
        resumeMainAfterAsioReset_.store(false,std::memory_order_release);
    }
    bool hasRetainedNativeSession() const noexcept {
        return dryRoutingLab_.hasRetainedNativeSession();
    }
    std::uint64_t retainedNativeEpoch() const noexcept {
        return dryRoutingLab_.retainedNativeEpoch();
    }
    bool hasRetainedUnboundMixer() const noexcept {
        return dryRoutingLab_.hasAuthoredMixerContent() && !dryRoutingLab_.ready();
    }

    using StandbyEndpoint=armix::device::WasapiEndpointIdentityGuard::RenderSelection;
    void setStandbyEndpoint(StandbyEndpoint endpoint) {
        stopStandbyOutput();
        standbySelection_=std::move(endpoint); // input comes only from exact native device inventory
        standbyAttempt_={};
    }
    // A recovery choice belongs to this exact software-clock ticket only.
    // It never replaces the operator's preferred ASIO or saved WASAPI spare.
    bool tryTemporaryStandbyEndpoint(StandbyEndpoint endpoint) {
        const auto clock=discardClockTicket_;
        if(!endpoint.valid()||!discardPlaybackSupported())return false;
        stopStandbyOutput();
        temporaryStandbySelection_=std::move(endpoint);
        temporaryStandbyClock_=clock;
        standbyAttempt_={};
        return true;
    }
    bool discardClockActive() const noexcept {
        return primaryRenderClock_.standbyCurrent(discardClockTicket_);
    }
    bool discardPlaybackSupported() const noexcept {
        return discardClockActive()&&discardFxSafe_&&!secondaryOutput_.armed()&&
            extWasapiAccepted_.empty()&&extWasapiPending_.empty()&&!dlmsWasapiPending_&&
            std::none_of(dlmsWasapiRoutes_.begin(),dlmsWasapiRoutes_.end(),
                [](const auto& r){return bool(r.choice);});
    }
    bool discardClockHasRendered() const noexcept {
        return discardClockActive()&&discardRenderedTicket_.load(std::memory_order_acquire)==discardClockTicket_;
    }
    juce::String standbyOutputName() const {
        const auto& selected=primaryRenderClock_.standbyCurrent(temporaryStandbyClock_)?
            temporaryStandbySelection_:standbySelection_;
        return juce::String(selected.name.c_str());
    }
    juce::String standbyOutputStatus() const {
        const auto clock=standbyOutputClock_.load(std::memory_order_acquire);
        if(primaryRenderClock_.standbyCurrent(clock)&&standbyOutput_.ready(clock))
            return standbyOperatorHold_.load(std::memory_order_acquire)||
                masterMute_.load(std::memory_order_acquire)||!mainOutputIntent_.desired()?"Muted":"Connected";
        return standbyStatus_;
    }
    void setStandbyOperatorHold(bool blocked) noexcept {
        standbyOperatorHold_.store(blocked,std::memory_order_release);
        refreshStandbyMute();
    }
    // CONTROL timer only, after all existing physical recovery checks. A
    // valid JUCE STOP is required, not a missing callback, MUTE or a slow UI.
    void serviceDiscardClock() {
        // Saved EXT/DLMS routes do not own the renderer. The worker never
        // writes to them, so their reservation cannot block dummy output.
        const bool eligible=attached_&&!independent_.active()&&!secondaryOutput_.armed()&&
            !audioEditorRecorder_.ticket()&&(!soundPadRecorder_||!soundPadRecorder_->ticket())&&
            !handoff_.busy()&&!routeReconfiguring_.load(std::memory_order_acquire)&&
            !topologyPublicationMute_.load(std::memory_order_acquire)&&
            diagnosticRoute()==armix::diagnostics::Route::normal;
        if(discardClockTicket_&&(!eligible||!primaryRenderClock_.standbyCurrent(discardClockTicket_))){
            primaryRenderClock_.cancelStandby(discardClockTicket_);
            discardWorker_.requestStop();
            discardClockTicket_=0;
            discardFxSafe_=false;
        }
        discardWorker_.reap();
        if(!eligible||discardWorker_.running())return;
        const auto proof=primaryRenderClock_.stoppedProof();
        if(!proof)return;
        // Both format fields are published before STOP proof. A new START
        // racing this read invalidates proof and cannot arm the stale format.
        const auto rate=discardRate_.load(std::memory_order_relaxed);
        const auto frames=discardFrames_.load(std::memory_order_relaxed);
        const auto session=dryRoutingLab_.discardSession(static_cast<int>(frames),soundPadDeckId);
        const auto padEpoch=standbyPadEpoch_.load(std::memory_order_relaxed);
        const auto stopGeneration=deviceStopCount_.load(std::memory_order_relaxed);
        if(!rate||!session)return;
        if(const auto ticket=primaryRenderClock_.tryStandby(proof)){
            if(discardWorker_.start(primaryRenderClock_,ticket,rate,frames,
                [this,session,padEpoch,stopGeneration,ticket](int n) noexcept{
                    armix::rt::StandbyMeterMailbox::Frame meter{};
                    meter.ticket=ticket;meter.epoch=session.epoch;meter.revision=session.revision;
                    std::array<armix::mixer::DynamicPlayerPcmBlock,1> pad{};
                    bool hasPad=false;
                    if(session.padRouted&&padEpoch&&padEpoch==soundPad_.epoch()&&soundPad_.hasWork()){
                        (void)soundPad_.render(soundPadScratch_[0].data(),soundPadScratch_[1].data(),n);
                        if(padEpoch==soundPad_.epoch()){
                            pad[0]={soundPadDeckId,soundPadScratch_[0].data(),soundPadScratch_[1].data()};
                            hasPad=true;
                        }
                    }
                    if(!dryRoutingLab_.renderDiscard(session,n,discardScratch_,
                        std::span<const armix::mixer::DynamicPlayerPcmBlock>{pad.data(),hasPad?1u:0u},meter)){
                        revokeStandbyOutput();return false;
                    }
                    if(meter.count)standbyMeters_.publish(meter);
                    if(hasPad)standbyPadRendered_.store(stopGeneration,std::memory_order_release);
                    discardClockBlocks_.fetch_add(1,std::memory_order_relaxed);
                    discardRenderedTicket_.store(ticket,std::memory_order_release);
                    if(session.fxSafe)publishStandbyOutput(n);
                    return true;
                })){
                discardClockTicket_=ticket;
                discardFxSafe_=session.fxSafe;
            }else primaryRenderClock_.cancelStandby(ticket);
        }
    }

    // CONTROL only. This asynchronously opens a render-only WASAPI sink.
    // It never reconfigures the chosen primary device or its capture pins.
    void serviceStandbyOutput(std::uint64_t topology,std::uint64_t now) {
        const auto clock=discardClockTicket_;
        if(temporaryStandbyClock_&&!primaryRenderClock_.standbyCurrent(temporaryStandbyClock_)){
            temporaryStandbyClock_=0;
            temporaryStandbySelection_={};
        }
        const auto& selection=temporaryStandbyClock_==clock&&clock?
            temporaryStandbySelection_:standbySelection_;
        if(!clock||!primaryRenderClock_.standbyCurrent(clock)||!discardPlaybackSupported()||!selection.valid()) {
            if(standbyOpenSerial_||standbyStatus_.isNotEmpty())stopStandbyOutput();
            return;
        }
        if(standbyOutputClock_.load(std::memory_order_acquire)==clock&&!standbyOutput_.ready(clock)){
            revokeStandbyOutput();
            standbyAttempt_.lost(clock);
            standbyStatus_="Unavailable";
        }
        if(auto result=standbyOutput_.takeResult()){
            if(result->serial==standbyOpenSerial_&&result->epoch==clock){
                const bool ready=result->error.isEmpty()&&result->device.id==selection.id&&
                    primaryRenderClock_.standbyCurrent(clock)&&standbyOutput_.ready(clock);
                standbyAttempt_.finish(clock,ready);
                standbyStatus_=ready?"":"Unavailable";
                if(ready)standbyOutputClock_.store(clock,std::memory_order_release);
            }
        }
        if(standbyOperatorHold_.load(std::memory_order_acquire)||masterMute_.load(std::memory_order_acquire)||
           !mainOutputIntent_.desired()||!standbyAttempt_.begin(clock,topology,now))return;
        refreshStandbyMute();
        standbyOpenSerial_=standbyOutput_.connect(selection,{},clock,
            discardRate_.load(std::memory_order_relaxed),
            static_cast<int>(discardFrames_.load(std::memory_order_relaxed)));
        if(!standbyOpenSerial_)standbyAttempt_.finish(clock,false);
        standbyStatus_=standbyOpenSerial_?"Connecting":"Unavailable";
    }

    // Device changes are exclusively CONTROL-THREAD transactions.
    // Normal ASIO / verified single-clock devices remain on the zero-SRC
    // JUCE direct callback. Independent capture/render is opt-in in P0.
    bool independentClockActive() const noexcept { return independent_.active(); }
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
    auto limiterInsertAnalysis() const noexcept {return masterLoudness_.insertAnalysis();}
#endif
    // Control-thread-only: true after an unsuccessful DIRECT rollback.
    // The original endpoint selection is retained for bounded recovery.
    bool hasPendingDirectRestore() const noexcept { return savedDirectSetup_.has_value(); }

    // Explicit user escape hatch when the previous endpoint has disappeared.
    // Called only from AUDIO SETUP on the message thread. No RT work, and no
    // fallback silently routed to unknown speakers.
    bool abandonPendingDirectRestoreForSetup()
    {
        if (independent_.active() || !savedDirectSetup_) return false;
        setOutputMuted (true);
        detach();
        deviceManager_.closeAudioDevice();
        savedDirectSetup_.reset();
        // Register with the manager even while no device is open. JUCE then
        // prepares this callback when the user selects a replacement endpoint.
        // attach() deliberately requires a live device; it cannot do this.
        deviceManager_.addAudioCallback (this);
        attached_ = true;
        return true;
    }
    bool independentClockFaulted() const noexcept { return independent_.active() && independent_.faulted(); }
    void pollIndependentClockHealth (std::uint64_t nowMs) noexcept
    {
        independent_.pollStreamHealth (nowMs);
    }

    juce::String setIndependentClockEnabled (bool wanted)
    {
        if (dryRoutingLab_.hasAuthoredMixerContent())
            return "Preserve the authored mixer first: changing the device clock requires a full non-destructive session rebind";
        if (handoff_.busy()) return "Finish pending VST3 graph switch before changing audio backend";
        if (wanted == independent_.active() && !(savedDirectSetup_ && !wanted)) return {};
        if (wanted && savedDirectSetup_) return "Restore old device backend before another transition";
        if (wanted && (hasTemporaryDiagnosticDevice() ||
                       diagnosticRoute() != armix::diagnostics::Route::normal))
            return "Return SIGNAL CHECK to NORMAL before adaptive clock mode";

        struct Transition final
        {
            std::atomic<bool>& flag;
            explicit Transition (std::atomic<bool>& b):flag(b)
                { flag.store (true,std::memory_order_release); }
            ~Transition() { flag.store (false,std::memory_order_release); }
        } muting (routeReconfiguring_);

        if (!wanted)
        {
            independent_.close();
            if (!savedDirectSetup_) return {};
            const auto error = deviceManager_.setAudioDeviceSetup (*savedDirectSetup_, false);
            if (error.isNotEmpty() || !verifyRestoredDirectDevice (*savedDirectSetup_))
            {
                setOutputMuted (true);
                return "Direct device restoration failed: " +
                    (error.isNotEmpty() ? error : juce::String ("Expected capture/render endpoints or channel masks were not reopened"));
            }
            if (!resumeVerifiedDirectRoute())
            {
                setOutputMuted (true);
                return "DIRECT backend changed during restoration; user must select a device";
            }
            savedDirectSetup_.reset();
            attach();
            const auto sessionError=startUnpatchedProductionSession();
            if(sessionError.isNotEmpty())
                return "DIRECT restored but native mixer unpatched session failed: "+sessionError;
            return {};
        }
        // ASIO or another known direct hardware clock bypasses the SRC.
        if (deviceManager_.getCurrentAudioDeviceType() != "Windows Audio")
            return "Independent mode is limited to WASAPI shared endpoints; existing ASIO/device path stays direct";
        juce::AudioDeviceManager::AudioDeviceSetup original;
        deviceManager_.getAudioDeviceSetup (original);
        if (original.inputDeviceName.isEmpty() || original.outputDeviceName.isEmpty())
            return "Both capture and render endpoints must be configured before independent mode";
        // Fail before touching the working DIRECT stream. JUCE's Windows
        // adapter chooses hardware by *friendly name*. Native MMDevice IDs
        // must resolve uniquely to that selection, with a second comparison
        // after both independent JUCE managers have actually opened.
        const auto identity = armix::device::WasapiEndpointIdentityGuard::resolve (
            original.inputDeviceName, original.outputDeviceName);
        if (!identity.ok()) return "Independent Windows endpoint preflight failed: " + identity.error;
        // Only release the unpatched graph AFTER all opt-in backend
        // preflight gates pass. A rejected unsupported driver must leave the
        // native NORMAL mixer ready, not stranded without a session.
        if(dryRoutingLab_.active()) {
            setOutputMuted(true);
            dryRoutingLab_.disable();
        }
        directFence_.suspend(); // independent path bypasses only this DIRECT fence
        detach();
        deviceManager_.closeAudioDevice();
        savedDirectSetup_ = original;
        auto error = independent_.open (original,
                                        static_cast<juce::AudioIODeviceCallback*> (this),
                                        identity.selection);
        if (error.isNotEmpty())
        {
            independent_.close();
            const auto restore = deviceManager_.setAudioDeviceSetup (original, false);
            const bool restored = restore.isEmpty() && verifyRestoredDirectDevice (original);
            if (restored)
            {
                if (resumeVerifiedDirectRoute())
                {
                    savedDirectSetup_.reset();
                    attach();
                    (void) startUnpatchedProductionSession(); // fail silent on rollback
                }
                else setOutputMuted (true);
            }
            else setOutputMuted (true);
            return "Independent clock startup failed: " + error
                 + (!restored ? " | direct rollback failed: " +
                     (restore.isNotEmpty() ? restore : juce::String ("Expected endpoints unavailable"))
                     : juce::String (" | direct device restored"));
        }
        return {};
    }
    // Called on the JUCE message thread, never from an audio callback.
    // One-sided tests actually close the unused device endpoint. The saved
    // user setup is restored on exit; temporary routes must not be persisted.
    juce::String setDiagnosticRoute (armix::diagnostics::Route wanted)
    {
        using Route = armix::diagnostics::Route;
        const auto currentRoute=diagnosticRoute_.load(std::memory_order_acquire);
        if(wanted==Route::mainOutputTone) {
            if(currentRoute==wanted)return {};
            if(currentRoute!=Route::normal || independent_.active())
                return "Return to NORMAL on the DIRECT device before testing MAIN.";
            if(const auto error=liveOutputArmFault(false);error.isNotEmpty())return error;
            if(secondaryOutput_.armed())
                return "Stop STREAM before testing the physical MAIN output.";
            const auto pair=dryRoutingLab_.acceptedMainCallbackPair();
            if(pair[0]<0 || pair[1]<0 || pair[0]==pair[1])
                return "No verified MAIN output pair.";
            mainTestEpoch_.store(dryRoutingLab_.epoch(),std::memory_order_relaxed);
            mainTestPair_.store(static_cast<unsigned>(pair[0]) |
                (static_cast<unsigned>(pair[1])<<16),std::memory_order_relaxed);
            mainTestWasArmed_=isMonitorEnabled();
            mainTestPeak_.store(0.f,std::memory_order_relaxed);
            diagnosticRoute_.store(wanted,std::memory_order_release);
            setOutputMuted(false); // temporary tone gate only; never grant MAIN continuation
            return {};
        }
        if(currentRoute==Route::mainOutputTone) {
            // A diagnostic ARM does not authorize microphone audio on exit.
            if(!mainTestWasArmed_)setOutputMuted(true);
            diagnosticRoute_.store(Route::normal,std::memory_order_release);
            if(wanted==Route::normal)return {};
        }
        if (dryRoutingLab_.hasAuthoredMixerContent())
            return "Use MAIN OUTPUT TONE to test the output without reopening the authored mixer.";
        if (handoff_.busy()) return "Finish the pending FX graph transition first";
        if (independent_.active()) return "Disable independent clock mode before endpoint isolation tests";
        if (wanted == diagnosticRoute_.load (std::memory_order_acquire) &&
            !(wanted == Route::normal && savedLiveSetup_)) return {};
        if (wanted < Route::normal || wanted > Route::captureOnly)
            return "Unknown audio diagnostic route";
        if(!savedLiveSetup_ && (wanted == Route::outputOnlyTone ||
                               wanted == Route::captureOnly)) {
            juce::AudioDeviceManager::AudioDeviceSetup current;
            deviceManager_.getAudioDeviceSetup(current);
            if(wanted == Route::outputOnlyTone && current.outputDeviceName.isEmpty())
                return "Choose an audio output before starting the output-only test";
            if(wanted == Route::captureOnly && current.inputDeviceName.isEmpty())
                return "Choose an audio input before starting the capture-only test";
        }

        // Explicit diagnostic isolation is still available when no user patch
        // is active. Release the silent production graph on CONTROL before
        // selecting a one-sided device. No phantom hardware output or CH1 mix.
        if(dryRoutingLab_.active()) {
            setOutputMuted(true);
            dryRoutingLab_.disable();
        }
        // Muting the old/new combined backend callback during an intermediate
        // device restart prevents briefly leaking microphone audio when changing
        // from OUTPUT ONLY to CAPTURE ONLY (which first restores full duplex).
        struct TransitionMute final
        {
            std::atomic<bool>& flag;
            explicit TransitionMute (std::atomic<bool>& target) : flag (target)
                { flag.store (true, std::memory_order_release); }
            ~TransitionMute() { flag.store (false, std::memory_order_release); }
        } transitionMute (routeReconfiguring_);

        if (savedLiveSetup_)
        {
            const auto restore = *savedLiveSetup_;
            const auto previousRoute = diagnosticRoute_.load (std::memory_order_acquire);
            diagnosticRoute_.store (Route::normal, std::memory_order_release);
            const auto error = deviceManager_.setAudioDeviceSetup (restore, false);
            if (error.isNotEmpty())
            {
                // Keep the temporary-route identity/restore token for retry.
                // A driver can disappear and reappear during a diagnostic run.
                diagnosticRoute_.store (previousRoute, std::memory_order_release);
                setOutputMuted (true);
                return "Cannot restore previous audio routing: " + error;
            }
            savedLiveSetup_.reset();
        }

        if (wanted == Route::outputOnlyTone || wanted == Route::captureOnly)
        {
            juce::AudioDeviceManager::AudioDeviceSetup original;
            deviceManager_.getAudioDeviceSetup (original);
            if (wanted == Route::outputOnlyTone && original.outputDeviceName.isEmpty())
                return "Choose an audio output before starting the output-only test";
            if (wanted == Route::captureOnly && original.inputDeviceName.isEmpty())
                return "Choose an audio input before starting the capture-only test";
            auto isolated = original;
            if (wanted == Route::outputOnlyTone)
            {
                isolated.inputDeviceName.clear();
                isolated.inputChannels.clear();
                isolated.useDefaultInputChannels = false;
            }
            else
            {
                isolated.outputDeviceName.clear();
                isolated.outputChannels.clear();
                isolated.useDefaultOutputChannels = false;
            }
            // The backend stop/start sequence provides a safe callback boundary.
            // Set mode before starting a new one-sided device.
            diagnosticRoute_.store (wanted, std::memory_order_release);
            juce::String error = deviceManager_.setAudioDeviceSetup (isolated, false);
            const auto* active = deviceManager_.getCurrentAudioDevice();
            // Fail closed even when an audio backend ignores requested endpoint isolation.
            if (error.isEmpty() && active != nullptr)
            {
                if (wanted == Route::outputOnlyTone &&
                    (active->getActiveInputChannels().countNumberOfSetBits() != 0 ||
                     active->getActiveOutputChannels().isZero()))
                    error = "The driver did not provide output-only isolation";
                if (wanted == Route::captureOnly &&
                    (active->getActiveOutputChannels().countNumberOfSetBits() != 0 ||
                     active->getActiveInputChannels().isZero()))
                    error = "The driver did not provide capture-only isolation";
            }
            if (error.isNotEmpty() || active == nullptr)
            {
                diagnosticRoute_.store (Route::normal, std::memory_order_release);
                const auto rollback = deviceManager_.setAudioDeviceSetup (original, false);
                if (rollback.isEmpty() && resumeVerifiedDirectRoute()) {
                    (void) startUnpatchedProductionSession(); // original DIRECT, silent
                } else setOutputMuted(true);
                return "Unable to isolate endpoint: " + (error.isNotEmpty() ? error : "Device not available")
                     + (rollback.isNotEmpty() ? " | restore failed: " + rollback : juce::String());
            }
            savedLiveSetup_ = original;
        }
        diagnosticRoute_.store (wanted, std::memory_order_release);
        if(wanted == Route::normal) {
            if(!resumeVerifiedDirectRoute()) {
                setOutputMuted(true);
                return "Diagnostic DIRECT route identity changed; choose a device in AUDIO SETUP";
            }
            const auto error=startUnpatchedProductionSession();
            if(error.isNotEmpty())return "Cannot resume native production mixer: "+error;
        }
        return {};
    }

    armix::diagnostics::Route diagnosticRoute() const noexcept
    {
        return diagnosticRoute_.load (std::memory_order_acquire);
    }
    bool hasTemporaryDiagnosticDevice() const noexcept { return savedLiveSetup_.has_value(); }
    void setDryTestEnabled (bool value) noexcept { dryTest_.store (value); }
    bool isDryTestEnabled() const noexcept { return dryTest_.load(); }
    void setMasterGainDb (float value) noexcept
    {
        if (std::isfinite (value)) masterGain_.store (juce::Decibels::decibelsToGain (juce::jlimit (-60.f, 10.f, value)));
    }
    // Restored Show snapshots preserve exact linear zero, unlike a dB
    // conversion clamped at -60 dB. Message thread, atomic publish only.
    void setMasterGainLinear(float value) noexcept {
        if(std::isfinite(value) && value>=0.f && value<=2.f)
            masterGain_.store(value,std::memory_order_release);
    }
    void setChannelGainDb (float value) noexcept
    {
        if (std::isfinite (value)) channelGain_.store (juce::Decibels::decibelsToGain (juce::jlimit (-60.f, 10.f, value)));
    }
    // True stereo-to-stereo pan: centre preserves stereo; extremes fold
    // both stereo input channels to the chosen side at unity for dual-mono.
    // Parameter is normalized on the UI thread; callback only loads atomic.
    void setChannelPan (float value) noexcept
    {
        if (std::isfinite (value))
            channelPan_.store (juce::jlimit (-1.f, 1.f, value), std::memory_order_relaxed);
    }
    void setChannelMuted (bool value) noexcept { channelMute_.store (value); }
    void setMasterMuted (bool value) noexcept { masterMute_.store(value);refreshStandbyMute(); }
    void setMasterMono (bool value) noexcept { masterMono_.store (value, std::memory_order_relaxed); }

    int chainSize() const noexcept { return graphOwned_->count; }
    bool isGraphSwitchPending() const noexcept { return handoff_.busy(); }
    // No driver reads, waits, or vendor calls under the render lease. A
    // vanished callback cannot ACK an edit prepared for the previous device
    // generation. Keep the last accepted graph and clear only the queued edit.
    bool withdrawInterruptedGraphSwitch()
    {
        if(!stagedOwner_||matchesGraphStage(*stagedOwner_))return false;
        {
            armix::rt::PrimaryRenderClock::Lease quiescent(primaryRenderClock_,
                armix::rt::PrimaryRenderClock::Role::quiescentControl);
            if(!quiescent||!handoff_.withdrawQueuedWhileQuiescent(stagedOwner_.get()))return false;
        }
        stagedOwner_.reset();
        handoff_.completeRetirement();
        return true;
    }
    // Invoke from the JUCE message thread, at most once per timer tick.
    // Retire only after the callback has acknowledged and left the old graph.
    bool finalizeGraphSwitch()
    {
        auto* retired = handoff_.takeRetired();
        if (!retired) return false;
        jassert (retired == graphOwned_.get());
        if (retired != graphOwned_.get() || !stagedOwner_) return false;
        auto old = std::move (graphOwned_);
        graphOwned_ = std::move (stagedOwner_);
        old.reset(); // Vendor cleanup only on final CONTROL-owned reference.
        totalLatency_.store(graphOwned_->latency,std::memory_order_release);
        handoff_.completeRetirement();
        completedSwaps_.fetch_add (1, std::memory_order_relaxed);
        // Only after the original host graph is the new accepted owner,
        // safely migrate its exact original CH1 VSTs/Orbit and all M4 lanes.
        // No plugin is recreated; retain M4 if the hardware is armed,
        // stale or PDC disallows this graph. CONTROL/timer thread only.
        if(allOutputsDisarmed() && dryRoutingLab_.hasExplicitRoute() &&
           directFence_.permitted() && !independent_.active()) {
            if(auto* device=deviceManager_.getCurrentAudioDevice())
                (void)dryRoutingLab_.admitChannelIdFromAcceptedM4(
                    graphOwned_->count,
                    juce::jmax(32,device->getCurrentBufferSizeSamples()),
                    true,currentOriginalCh1Lease());
        }
        return true;
    }

    // Non-RT UI readers show the requested order even during the two-buffer
    // de-click handoff. DSP still uses the active order until fade-out reaches 0.
    std::uint64_t visibleFxOrder() const noexcept
    {
        return fxMovePhase_.load (std::memory_order_acquire) != 0
            ? fxMovePendingOrder_.load (std::memory_order_acquire)
            : graphOwned_->orderPacked.load (std::memory_order_acquire);
    }

    juce::AudioPluginInstance* pluginAt (int index) noexcept
    {
        return index >= 0 && index < graphOwned_->count
            ? graphOwned_->slots[Graph::physicalAt (visibleFxOrder(), index)].processor.get() : nullptr;
    }

    juce::var chainState() const
    {
        juce::Array<juce::var> nodes;
        const auto logicalOrder = visibleFxOrder();
        for (int i = 0; i < graphOwned_->count; ++i)
        {
            auto node = std::make_unique<juce::DynamicObject>();
            node->setProperty ("index", i);
            const auto& slot = graphOwned_->slots[Graph::physicalAt (logicalOrder, i)];
            node->setProperty ("name", slot.name);
            node->setProperty ("id", slot.catalogId);
            node->setProperty ("bypass", slot.bypass);
            node->setProperty ("latency", slot.latency);
            nodes.add (juce::var (node.release()));
        }
        return juce::var (nodes);
    }

    // R0B FX lifecycle: one prepared graph transaction shared by ADD,
    // REMOVE, and preset recall. Only the CONTROL thread clones strong
    // ownership of vendor processors. RT uses raw pointer views from the
    // selected graph, never a shared_ptr copy, constructor or destructor.
    std::unique_ptr<Graph> preparedFxEdit() const
    {
        auto next=std::make_unique<Graph>();
        next->globalRackOverride=dryRoutingLab_.globalFxBypassFlag();
        next->rackBypassed.store(
            graphOwned_->rackBypassed.load(std::memory_order_acquire),
            std::memory_order_relaxed);
        next->count=graphOwned_->count;
        // A previous lock-free MOVE may have changed logical order, not
        // physical plugin addresses. Normalize only in the NEW graph.
        const auto order=graphOwned_->orderPacked.load(std::memory_order_acquire);
        for(int i=0;i<next->count;++i)
            next->slots[i]=graphOwned_->slots[Graph::physicalAt(order,i)];
        return next;
    }

    void prepareFxEditEnvelope(Graph& next,double rate) const
    {
        next.latency=0;
        for(int i=0;i<next.count;++i)
        {
            auto& slot=next.slots[i];
            next.bypassFlags[i].store(slot.bypass,std::memory_order_relaxed);
            next.bypassEnvelope[i].prepare(slot.bypass,rate,slot.latency);
            next.prepareWorkload(i,rate);
            if(!slot.bypass)next.latency+=slot.latency;
        }
    }

    bool matchesGraphStage(const Graph& g) const noexcept {
        return g.stagedStart==deviceStartCount_.load(std::memory_order_acquire)&&
               g.stagedStop==deviceStopCount_.load(std::memory_order_acquire);
    }
    bool publishFxEdit(std::unique_ptr<Graph> next,
                       juce::AudioIODevice* device,
                       std::uint64_t expectedEpoch,std::uint64_t expectedStop,
                       double expectedRate,int expectedFrames)
    {
        // All checks precede staging: a rejected edit must not alter the
        // currently audible graph or any accepted route revision.
        // An extra native GROUP/FX RETURN has no equivalent M4 fallback.
        // Do not silently reroute its sources during an original CH1
        // structural FX edit; remove native BUSes or replace the patch first.
        if(dryRoutingLab_.nativeBusTopologyLive())return false;
        if(!next || !attached_ || !device || independent_.active() ||
           !directFence_.permitted() || handoff_.busy() ||
           fxMovePhase_.load(std::memory_order_acquire)!=0 ||
           routeReconfiguring_.load(std::memory_order_acquire) ||
           device!=deviceManager_.getCurrentAudioDevice() ||
           expectedEpoch!=deviceStartCount_.load(std::memory_order_acquire) ||
           expectedStop!=deviceStopCount_.load(std::memory_order_acquire) ||
           expectedRate!=device->getCurrentSampleRate() ||
           expectedFrames!=juce::jmax(32,device->getCurrentBufferSizeSamples()))
            return false;
        prepareFxEditEnvelope(*next,device->getCurrentSampleRate());
        next->stagedStart=expectedEpoch;
        next->stagedStop=expectedStop;
        stagedOwner_=std::move(next);
        // CHANGE of original CH1 ownership must finish on the existing
        // M4 buffer-boundary handoff first. Revoke the old native lease;
        // once the staged Graph is accepted, re-admit its identical plugin
        // state/editor/order into ChannelId without double processing.
        dryRoutingLab_.revokeChannelIdPcm();
        if(!handoff_.stage(stagedOwner_.get()))
        {
            stagedOwner_.reset();
            return false;
        }
        return true;
    }

    juce::String addVst3(const juce::String& filename,int uid,
                        const juce::String& catalogId,
                        const juce::String& expectedName={})
    {
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        if(runtimeVst3IsolationRequired())return "VST3 requires an isolated rack transaction";
#endif
        if(independent_.active())return "Return to DIRECT mode before editing VST3";
        if(handoff_.busy() || fxMovePhase_.load(std::memory_order_acquire)!=0)
            return "Finish current FX transition before adding another insert";
        if(graphOwned_->count>=maxFx)return "FX Rack is full (maximum 8 VST3 effects)";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !attached_ || !directFence_.permitted())
            return "Select a verified DIRECT audio device before editing VST3";
        auto* fmt=formats_.getFormat(0);
        if(!fmt || !fmt->fileMightContainThisPluginType(filename))
            return "VST3 module not found: "+filename;
        const auto epoch=deviceStartCount_.load(std::memory_order_acquire);
        const auto stopped=deviceStopCount_.load(std::memory_order_acquire);
        const auto rate=device->getCurrentSampleRate();
        const auto frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
        if(!(rate>0.0) || frames>maxFrames)
            return "Unsupported device sample rate or buffer quantum";
        armix::startup::RuntimeVendorCrashJournal::Operation vendorGuard(
            armix::startup::RuntimeVendorCrashJournal::process(),filename,"ADD");
        if(!vendorGuard)return "VST3 recovery journal unavailable or vendor operation busy";
        const auto chosen=armix::vst::DescriptionCache::resolve(*fmt,filename,uid,expectedName);
        if(!chosen)return "Effect identity not found inside VST3 module";
        juce::String error;
        auto instance=formats_.createPluginInstance(*chosen,rate,frames,error);
        if(!instance)return "Failed to instantiate VST3: "+error;
        const auto layout=armix::vst::prepareStereoEffectLayout(*instance);
        if(layout.isNotEmpty())return chosen->name+": "+layout;
        auto prepared=ownPlugin(std::move(instance));
        int latency=0;
        try {
            prepared->prepareToPlay(rate,frames);
            latency=prepared->getLatencySamples();
        }
        catch(const std::exception& ex){return "VST3 prepare failed: "+juce::String(ex.what());}
        catch(...){return "VST3 prepare failed (unknown exception)";}
        // Explicit PDC gate: PRE/POST sends must never combine misaligned FX.
        // This rejects a new latent CH1 insert, even if bypassed at insertion.
        if(dryRoutingLab_.hasExplicitRoute() && latency!=0)
            return "Native sends require zero-latency CH1 FX until PDC is implemented";
        // Construct/prepare entirely on the native message thread. Existing
        // processor identities, binary state, Orbit and tails are shared with
        // the old graph until an acknowledged buffer-boundary swap.
        auto next=preparedFxEdit();
        Slot added;
        added.name=chosen->name;added.catalogId=catalogId;
        added.path=filename;added.uid=uid;
        added.latency=latency;
        added.faultDryEligible=chosen->pluginFormatName=="VST3"&&!chosen->isInstrument;
        added.processFault=std::make_shared<std::atomic<bool>>(false);
        added.processor=std::move(prepared);
        next->slots[next->count++]=std::move(added);
        // A failed publish destroys the candidate on CONTROL, invoking
        // PluginRelease only for newly unreferenced vendor instances.
        if(!publishFxEdit(std::move(next),device,epoch,stopped,rate,frames))
            return "Audio device or FX graph changed during ADD; retry when stable";
        return {};
    }

    // Capture VST3 vendor binary state, not the legacy WebView2 mock settings.
    // Must only run when output is muted (caller enforces): callback is detached
    // exactly once, no plugin state methods ever execute on the audio thread.
    juce::String captureSnapshot (armix::storage::Snapshot& snapshot)
    {
        if (dryRoutingLab_.hasExplicitRoute()) return "CLEAR PATCH before capturing CH1 native FX state";
        if (!allOutputsDisarmed()) return "MUTE physical output and DISARM STREAM before saving a native preset";
        if (handoff_.busy() || fxMovePhase_.load (std::memory_order_acquire) != 0) return "Finish pending FX graph transition before saving";
        snapshot.effects.clear();
        snapshot.channelDb = juce::Decibels::gainToDecibels (
            channelGain_.load (std::memory_order_relaxed), -60.f);
        snapshot.masterDb = juce::Decibels::gainToDecibels (
            masterGain_.load (std::memory_order_relaxed), -60.f);
        snapshot.pan = channelPan_.load (std::memory_order_relaxed);
        snapshot.channelMute = channelMute_.load (std::memory_order_relaxed);
        snapshot.masterMute = masterMute_.load (std::memory_order_relaxed);
        detach();
        juce::String error;
        try
        {
            for (int i = 0; i < graphOwned_->count; ++i)
            {
                const int physical = graphOwned_->physicalAt (i);
                const auto& slot = graphOwned_->slots[physical];
                if (!slot.processor) { error = "Invalid active FX slot"; break; }
                if(slot.processFaulted()) {error="Faulted VST3 state not captured: "+slot.name;break;}
                armix::storage::FxState state;
                state.path = slot.path;
                state.name = slot.name;
                state.catalogId = slot.catalogId;
                state.uid = slot.uid;
                state.bypass = graphOwned_->bypassFlags[physical].load (std::memory_order_acquire);
                slot.processor->getStateInformation (state.binary);
                if (state.binary.getSize() > armix::storage::NativePresetArchive::maxStateBytes)
                {
                    error = "Plugin state exceeds 8 MB: " + slot.name;
                    break;
                }
                snapshot.effects.push_back (std::move (state));
            }
        }
        catch (...)
        {
            error = "Plugin threw while saving its state";
        }
        attach();
        if (error.isNotEmpty()) snapshot.effects.clear();
        return error;
    }

    // Stage all VST3 binary states before publication; callback never owns
    // or destroys a plugin. No manual output mute is required for recall.
    juce::String restoreSnapshot (const armix::storage::Snapshot& snapshot)
    {
        if (dryRoutingLab_.hasExplicitRoute()) return "CLEAR PATCH before recalling CH1 native preset";
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        if(runtimeVst3IsolationRequired())return "Isolated preset requires the canonical CH1 rack";
#endif
        if (handoff_.busy())
            return "A live FX graph transition is already in progress";
        if (snapshot.effects.size() > maxFx) return "Too many plugins in preset";
        auto* device = deviceManager_.getCurrentAudioDevice();
        if (!device) return "No active audio device";
        auto* fmt = formats_.getFormat (0);
        if (!fmt) return "No VST3 format available";
        const auto rate = device->getCurrentSampleRate();
        const auto buffer = juce::jmax (32, device->getCurrentBufferSizeSamples());
        const auto deviceEpoch = deviceStartCount_.load (std::memory_order_acquire);
        const auto stopped=deviceStopCount_.load(std::memory_order_acquire);

        std::array<Slot, maxFx> stagedSlots;
        for (int i = 0; i < static_cast<int> (snapshot.effects.size()); ++i)
        {
            const auto& fx = snapshot.effects[static_cast<size_t> (i)];
            if (fx.binary.getSize() > armix::storage::NativePresetArchive::maxStateBytes ||
                !juce::File (fx.path).exists() || !fx.path.endsWithIgnoreCase (".vst3"))
                return "Plugin is missing or invalid: " + fx.name;
            armix::startup::RuntimeVendorCrashJournal::Operation vendorGuard(
                armix::startup::RuntimeVendorCrashJournal::process(),fx.path,"PRESET_RESTORE");
            if(!vendorGuard)return "VST3 recovery journal unavailable or vendor operation busy";
            const auto match=armix::vst::DescriptionCache::resolve(*fmt,fx.path,fx.uid,fx.name);
            if (!match) return "VST3 plugin identity missing: " + fx.name;

            juce::String error;
            auto processor = formats_.createPluginInstance (*match, rate, buffer, error);
            if (!processor) return "Cannot open preset plugin " + fx.name + ": " + error;
            const auto busError = armix::vst::prepareStereoEffectLayout (*processor);
            if (busError.isNotEmpty())
                return "Unsupported VST3 bus layout for " + fx.name + ": " + busError;
            auto owned=ownPlugin(std::move(processor));
            try
            {
                // Each prepared candidate has one control-thread cleanup owner,
                // even if vendor restore or a later stage fails.
                owned->prepareToPlay (rate, buffer);
                if (fx.binary.getSize() > 0)
                    owned->setStateInformation (
                        fx.binary.getData(), static_cast<int> (fx.binary.getSize()));
            }
            catch (...)
            {
                return "Plugin failed to restore its binary state: " + fx.name;
            }
            Slot slot;
            slot.name = match->name;
            slot.catalogId = fx.catalogId;
            slot.path = fx.path;
            slot.uid = fx.uid;
            slot.bypass = fx.bypass;
            slot.faultDryEligible=match->pluginFormatName=="VST3"&&!match->isInstrument;
            slot.processFault=std::make_shared<std::atomic<bool>>(false);
            slot.processor = std::move (owned);
            stagedSlots[static_cast<size_t> (i)] = std::move (slot);
        }

        // Reject a graph prepared against stale rate/buffer.
        if (deviceEpoch != deviceStartCount_.load (std::memory_order_acquire) ||
            stopped!=deviceStopCount_.load(std::memory_order_acquire) ||
            device != deviceManager_.getCurrentAudioDevice() ||
            rate != device->getCurrentSampleRate() ||
            buffer != juce::jmax (32, device->getCurrentBufferSizeSamples()))
            return "Audio device changed during preset preparation. Retry recall.";

        // Ownership stays with the control thread. The audio thread switches
        // only an immutable pointer at a callback boundary (never detach).
        auto staged = std::make_unique<Graph>();
        staged->globalRackOverride=dryRoutingLab_.globalFxBypassFlag();
        staged->slots = std::move (stagedSlots);
        staged->count = static_cast<int> (snapshot.effects.size());
        staged->stagedStart=deviceEpoch;
        staged->stagedStop=stopped;
        staged->hasRecallState = true;
        staged->channelDb = snapshot.channelDb;
        staged->masterDb = snapshot.masterDb;
        staged->channelLinear = juce::Decibels::decibelsToGain (snapshot.channelDb);
        staged->masterLinear = juce::Decibels::decibelsToGain (snapshot.masterDb);
        staged->pan = snapshot.pan;
        staged->channelMute = snapshot.channelMute;
        staged->masterMute = snapshot.masterMute;
        for (int i = 0; i < staged->count; ++i)
        {
            staged->bypassFlags[i].store (staged->slots[i].bypass, std::memory_order_relaxed);
            staged->slots[i].latency = staged->slots[i].processor->getLatencySamples();
            staged->bypassEnvelope[i].prepare (staged->slots[i].bypass, rate,
                                                staged->slots[i].latency);
            staged->prepareWorkload(i,rate);
            if (!staged->slots[i].bypass) staged->latency += staged->slots[i].latency;
        }
        // Show recall can replace original CH1 owner and all its binary
        // plugin state. Revoke ChannelId PCM BEFORE staging the pointer:
        // the original handoff then owns the next audible vendor graph.
        dryRoutingLab_.revokeChannelIdPcm();
        stagedOwner_ = std::move (staged);
        if (!handoff_.stage (stagedOwner_.get()))
        {
            stagedOwner_.reset();
            return "Cannot schedule live FX graph swap";
        }
        return {};
    }

    bool setBypass (int index, bool value)
    {
        if (handoff_.busy() || fxMovePhase_.load (std::memory_order_acquire) != 0) return false;
        if (index < 0 || index >= graphOwned_->count) return false;
        // Message-thread metadata and an atomic value consumed by the audio thread.
        const int physical = Graph::physicalAt (visibleFxOrder(), index);
        // No PDC: a bypassed latent CH1 processor must not be re-enabled
        // after routing was ACKed (otherwise parallel sends misalign).
        if(dryRoutingLab_.hasExplicitRoute() && !value &&
           graphOwned_->slots[physical].latency!=0)return false;
        graphOwned_->slots[physical].bypass = value;
        graphOwned_->bypassFlags[physical].store (value, std::memory_order_release);
        // Recompute the advertised steady-state graph latency on the control
        // thread. The audible transition is managed sample-by-sample by RT.
        int activeLatency=0;
        for(int i=0;i<graphOwned_->count;++i)
            if(!graphOwned_->bypassFlags[i].load(std::memory_order_acquire))
                activeLatency+=graphOwned_->slots[i].latency;
        totalLatency_.store(activeLatency,std::memory_order_release);
        return true;
    }

    bool removeAt(int index)
    {
        if(index<0 || index>=graphOwned_->count || independent_.active() ||
           handoff_.busy() || fxMovePhase_.load(std::memory_order_acquire)!=0)
            return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !attached_ || !directFence_.permitted())return false;
        const auto epoch=deviceStartCount_.load(std::memory_order_acquire);
        const auto stopped=deviceStopCount_.load(std::memory_order_acquire);
        auto next=preparedFxEdit();
        // Do not call vendor releaseResources or destroy a processor here:
        // an in-flight audio buffer still owns the original graph lease.
        for(int i=index;i+1<next->count;++i)
            next->slots[i]=std::move(next->slots[i+1]);
        next->slots[--next->count]=Slot{};
        return publishFxEdit(std::move(next),device,epoch,stopped,
                             device->getCurrentSampleRate(),
                             juce::jmax(32,device->getCurrentBufferSizeSamples()));
    }

    bool moveSlot (int from, int to)
    {
        // The processor instances remain at stable PHYSICAL addresses.
        // A 64-bit release store publishes the complete logical order.
        // The callback takes one acquire snapshot per audio buffer.
        // R0B slice: CH1 rack MOVE is a pure atomic physical-slot reorder,
        // including while the native 10CH/4AUX graph borrows this same rack.
        // The routed callback below owns the identical two-block de-click
        // publication that the legacy callback already uses.
        if (independent_.active()) return false;
        if (handoff_.busy() || fxMovePhase_.load (std::memory_order_acquire) != 0)
            return false;
        const int count = graphOwned_->count;
        if (from < 0 || to < 0 || from >= count || to >= count || from == to)
            return false;
        const auto previous = graphOwned_->orderPacked.load (std::memory_order_acquire);
        const auto next = armix::dsp::FxOrderPlan::moved (previous, count, from, to);
        // Plugin objects are not moved. Acknowledge UI intent immediately,
        // then ramp CH1 1->0, publish at 0, ramp 0->1 in callback.
        if (!attached_ && !independent_.active())
        {
            graphOwned_->orderPacked.store (next, std::memory_order_release);
            return true; // no callback exists to acknowledge a fade
        }
        fxMovePendingOrder_.store (next, std::memory_order_relaxed);
        fxMovePhase_.store (1, std::memory_order_release);
        return true;
    }

    // R0B B3 single graph owner: verified physical DIRECT device only.
    // Never restore a previous device's input port numbers or auto-arm output.
    // All plan preparation / JUCE vars remain on the control thread.
    juce::String startUnpatchedProductionSession(std::optional<std::pair<int,int>> firstRunMain={}) {
        setOutputMuted(true);
        secondaryOutput_.disarm(); // never carry LIVE STREAM into a new unpatched graph
        if(hasRetainedUnboundMixer())
            return "Mixer session preserved, but device changed: full ChannelId graph and plugin-state rebind required (output stays muted)";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !directFence_.permitted() || independent_.active())
            return "No verified DIRECT full-duplex device";
        const auto epoch=dryRoutingLab_.epoch();
        auto profile=inspectWasapiBinding();
        const auto error=dryRoutingLab_.startUnpatchedSession(
            directFence_.permitted(),independent_.active(),graphOwned_->count,
            formats_,device->getCurrentSampleRate(),
            juce::jmax(32,device->getCurrentBufferSizeSamples()),firstRunMain);
        if(error.isEmpty() && dryRoutingLab_.epoch()==epoch) {
            // The real SOURCE NONE graph is editable before any hardware IN
            // patch; one ChannelId publisher remains the PCM authority.
            if(!dryRoutingLab_.admitChannelIdFromAcceptedM4(
                   graphOwned_->count,
                   juce::jmax(32,device->getCurrentBufferSizeSamples()),
                   allOutputsDisarmed(),currentOriginalCh1Lease(),true))
                return "Prepared silent mixer could not admit native ChannelId graph";
            acceptedMixerBinding_=readMixerBinding(*device);
            acceptedWasapiBinding_=std::move(profile);
        }
        return error;
    }

    // Historical STOP command retained as a safe CLEAR PATCH alias.
    // Returning to legacy CH1 is explicitly forbidden in NORMAL production.
    juce::String clearProductionRouting() {
        soundPad_.stopAll();
        setOutputMuted(true);
        secondaryOutput_.disarm();
        dryRoutingLab_.disable();
        return startUnpatchedProductionSession();
    }

    // Explicit message-thread transaction. NO VST is processed in this LAB.
    juce::String applyDryRoutingLab (
        const juce::var& command,
        const LiveDryRoutingLab::FxSelections& fx,
        const LiveDryRoutingLab::FxRestores* restored=nullptr,
        const LiveDryRoutingLab::PreparedRoutingFx* preparedFx=nullptr) {
        if (dryRoutingLab_.nativeBusTopologyLive())
            return "REMOVE native GROUP/FX RETURN buses before applying an M4 route";
        if (!allOutputsDisarmed()) return "MUTE hardware output and DISARM STREAM before APPLY routing";
        if (handoff_.busy()) return "A VST3 graph handoff is in progress";
        if (routeReconfiguring_.load(std::memory_order_acquire))
            return "Audio device is changing; retry when stable";
        if (diagnosticRoute_.load(std::memory_order_acquire)
            != armix::diagnostics::Route::normal)
            return "Return SIGNAL CHECK to NORMAL before routing LAB";
        if (savedDirectSetup_ || savedLiveSetup_)
            return "Restore the full DIRECT audio device before routing LAB";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device)return "Select a verified DIRECT audio device first";
        // Without PDC, do not mix a latent CH1 chain with uncompensated
        // PRE/POST channel/AUX sends. Preserve existing rack and reject safely.
        // Include bypassed slots too: enabling them later must not introduce
        // uncompensated latency into CH1 -> BUS/AUX signal paths.
        for(int i=0;i<graphOwned_->count;++i)
            if(graphOwned_->slots[i].latency!=0)
                return "CH1 rack contains a latent VST3: zero-latency settings are required for native multi-channel sends";
        const auto frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        if(runtimeVst3IsolationRequired()&&!preparedFx&&
           std::any_of(fx.begin(),fx.end(),[](const auto& lane){
               return std::any_of(lane.begin(),lane.end(),[](const auto& slot){return slot.id.isNotEmpty();});
           }))return "Isolated routing requires prepared workers";
#endif
        const auto result=dryRoutingLab_.apply(
            command,directFence_.permitted(),independent_.active(),
            graphOwned_->count,fx,formats_,device->getCurrentSampleRate(),
            frames,true,restored,{},false,preparedFx,
            preparedFx?currentOriginalCh1Lease():armix::mixer::DynamicChannelFxLeaseBank::ExternalLease{});
        // Same original PCM callback/hardware gate; a failed ChannelId
        // admission retains the last accepted M4 with original Orbit/Show.
        if(result.isEmpty()&&!preparedFx)
            (void)dryRoutingLab_.admitChannelIdFromAcceptedM4(
                graphOwned_->count,frames,allOutputsDisarmed(),
                currentOriginalCh1Lease());
        return result;
    }
    juce::String planQualifiedRoutingFx(const juce::var& command,
            const LiveDryRoutingLab::FxSelections& fx,int frames,
            std::vector<armix::session::StoredInsert>& missing) const {
        return dryRoutingLab_.planQualifiedRoutingFx(command,fx,frames,missing);
    }
    void disableDryRoutingLab() noexcept {
        setOutputMuted(true); // never expose CH1 unexpectedly on STOP
        dryRoutingLab_.disable();
    }
    // One structural graph transaction for SOURCE, OUT, M/ST and FX inserts:
    // keep the last accepted PCM audible while the CONTROL thread validates,
    // clones, and prepares the candidate. Disarm MAIN only at the atomic
    // publication boundary, then re-admit ChannelId before restoring it.
    // Rejected preparation must never cause a hardware mute or a fake GUI ACK.
    // STREAM forbids structural editing and fast scalar controls stay atomic.
    template<class Edit>
    juce::String applyGuardedDryTopology(std::uint64_t expectedEpoch,
                                        int frames,Edit&& edit) {
        if(secondaryOutput_.armed())
            return "STOP STREAM before a structural INPUT/OUT change";
        const bool wasMonitoring=isMonitorEnabled();
        bool enteredPublication=false;
        juce::String error;
        try {
            error=edit([&] {
                enteredPublication=true;
                // A topology publication is NOT an operator MONITOR OFF.
                // Preserve the authorized MAIN decision across NONE -> STEREO.
                // Only gate the physical render for this short commit window.
                if(wasMonitoring)
                    topologyPublicationMute_.store(true,std::memory_order_release);
            });
        }
        catch(const std::exception& ex) {
            error="NATIVE TOPOLOGY: preparation failed: "+juce::String(ex.what());
        }
        catch(...) { error="NATIVE TOPOLOGY: preparation failed"; }
        // A syntactically valid request can still reject before publication:
        // retain the previous monitor, graph and ChannelId authority.
        if(!enteredPublication)return error;
        return finishGuardedDryTopology(
            expectedEpoch,frames,wasMonitoring,std::move(error));
    }
    // One post-publication authority handoff/restoration policy for all
    // structural controls. Never confuse muted hardware with detached DSP.
    juce::String finishGuardedDryTopology(std::uint64_t expectedEpoch,
                    int frames,bool wasMonitoring,juce::String error) {
        if(error.isEmpty() && expectedEpoch==dryRoutingLab_.epoch() &&
           dryRoutingLab_.hasExplicitRoute())
            (void)dryRoutingLab_.admitChannelIdFromAcceptedM4(
                graphOwned_->count,frames,true,currentOriginalCh1Lease());
        const bool sameEpoch=expectedEpoch==dryRoutingLab_.epoch();
        const bool safeToResume=wasMonitoring && sameEpoch &&
            armix::mixer::NativeTopologyEditSafety::mayRestoreMonitor(
                // An accepted NONE source is silent, but never removes the
                // user's previously authorized output destination.
                wasMonitoring,sameEpoch,liveOutputArmFault(false).isEmpty(),
                secondaryOutput_.armed());
        // When a device/handoff/output fence fails, revoke authorization
        // instead of accidentally reopening a changed or unsafe endpoint.
        // For a safe same-device edit, do NOT rewrite the user's MONITOR bit:
        // the temporary publication gate is a separate realtime control.
        if(wasMonitoring && !safeToResume)setOutputMuted(true);
        topologyPublicationMute_.store(false,std::memory_order_release);
        return error;
    }
    juce::String switchDryRoutingLabSource(int strip,std::uint64_t epoch,
            std::uint64_t revision,const juce::String& mode,
            int left,int right) {
        if(independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
           handoff_.busy()||!directFence_.permitted()||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal||
           savedDirectSetup_||savedLiveSetup_)
            return "SOURCE SWITCH: live DIRECT device or graph unavailable";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device)return "SOURCE: active DIRECT audio device unavailable";
        try {
            const auto frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
            const bool structural=dryRoutingLab_.sourceNeedsPreparedGraph(strip,mode);
            if(!armix::mixer::NativeTopologyEditSafety::mayEdit(
                   structural,secondaryOutput_.armed()))
                return "SOURCE: STOP STREAM before changing source format";
            // Existing same-format physical pin changes remain live, atomic
            // and 64-sample crossfaded; no unnecessary mute or recompile.
            if(!structural)
                return dryRoutingLab_.repatchPhysicalSource(
                    strip,epoch,revision,mode,left,right,
                    directFence_.permitted(),independent_.active(),
                    graphOwned_->count,formats_,device->getCurrentSampleRate(),frames);
            return applyGuardedDryTopology(epoch,frames,[&](const auto& beforePublish){
                return dryRoutingLab_.repatchPhysicalSource(
                    strip,epoch,revision,mode,left,right,
                    directFence_.permitted(),independent_.active(),
                    graphOwned_->count,formats_,device->getCurrentSampleRate(),
                    frames,beforePublish);
            });
        } catch(const std::exception& ex) {
            return "SOURCE: native prepare failed; prior audio kept: " + juce::String(ex.what());
        } catch(...) {
            return "SOURCE: native prepare failed; prior audio kept";
        }
    }
    // O1 physical External OUT: solely CONTROL, on the already-approved
    // single ASIO/ChannelId PCM callback. Hardware pin masks and labels
    // are read atomically with the current device lifecycle generation.
    juce::String patchDmxSplitOutput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t rosterRev,bool enable,bool seedStarter=false,bool continuingMain=false) {
        if(!allOutputsDisarmed()||(!continuingMain&&wantsMainContinuation())||independent_.active()||
           !attached_||!directFence_.permitted()||handoff_.busy()||
           savedDirectSetup_||savedLiveSetup_||
           routeReconfiguring_.load(std::memory_order_acquire)||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute()!=armix::diagnostics::Route::normal||
           deviceManager_.getCurrentAudioDeviceType()!="ASIO")
            return "DMX: explicitly MUTE hardware and DISARM STREAM first";
        if(enable&&hasSecondaryProgrammeSource())
            return "DMX: choose MAIN as the secondary programme source first";
        if(enable&&(!secondaryOutput_.ready()||secondaryOutput_.faulted()))
            return "DMX: connect a verified Windows playback endpoint first";
        auto* device=deviceManager_.getCurrentAudioDevice();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if(!device||!device->isOpen()||!acceptedMixerBinding_||
           !armix::device::JuceActivePortSnapshot::capture(device,ep,pins,fault))
            return "DMX: verified device pin inventory unavailable";
        const auto live=readMixerBinding(*device);
        if(!armix::session::MixerDeviceBindingPolicy::sameBinding(*acceptedMixerBinding_,live)||
           acceptedMixerBinding_->outputNames!=live.outputNames||
           deviceManager_.getCurrentAudioDevice()!=device)
            return "DMX: verified playback identity changed";
        return dryRoutingLab_.patchDmxSplitOutput(ep,rev,rosterRev,enable,pins,allOutputsDisarmed(),seedStarter);
    }

    enum class OutputFadeScope { whole,mainPins,monitorPins };
    armix::mixer::BusPatchEnvelope& busFade(OutputFadeScope scope) noexcept {
        if(scope==OutputFadeScope::mainPins)return mainPatchEnvelope_;
        if(scope==OutputFadeScope::monitorPins)return monitorPatchEnvelope_;
        return busPatchEnvelope_;
    }
    bool beginPhysicalBusPatchFade(OutputFadeScope scope=OutputFadeScope::whole) noexcept {
        return secondaryResumeReady()&&attached_&&dryRoutingLab_.channelIdPhysicalPcmActive()&&
            fxMovePhase_.load(std::memory_order_acquire)==0&&busFade(scope).begin();
    }
    bool physicalBusPatchFadeReady(OutputFadeScope scope=OutputFadeScope::whole) noexcept {
        return busFade(scope).ready();
    }
    void finishPhysicalBusPatchFade(bool resume,OutputFadeScope scope=OutputFadeScope::whole) noexcept {
        busFade(scope).finish(resume);
    }
    juce::String patchPhysicalBusOutput(std::uint64_t ep,std::uint64_t rev,
            bool monitor,std::array<int,2> previous,std::array<int,2> wanted,
            const juce::String& leftName,const juce::String& rightName,
            bool validateOnly=false,const std::function<bool()>& stillValid={}) {
        // Only the selected, verified pair needs a physical fade receipt.
        // A live STREAM ticket is not an authorization for hardware output.
        if((isMonitorEnabled()&&!validateOnly&&
            !busFade(monitor?OutputFadeScope::monitorPins:OutputFadeScope::mainPins).ready())||
           driverReadbackBlocked_||independent_.active()||
           !attached_||!directFence_.permitted()||handoff_.busy()||
           savedDirectSetup_||savedLiveSetup_||
           routeReconfiguring_.load(std::memory_order_acquire)||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute()!=armix::diagnostics::Route::normal||
           deviceManager_.getCurrentAudioDeviceType()!="ASIO")
            return "BUS OUTPUT: explicitly MUTE MAIN and STREAM first";
        auto* device=deviceManager_.getCurrentAudioDevice();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if(!device||!device->isOpen()||!acceptedMixerBinding_||
           !armix::device::JuceActivePortSnapshot::capture(device,ep,pins,fault))
            return "BUS OUTPUT: device pin inventory unavailable";
        const auto live=readMixerBinding(*device);
        if(!armix::session::MixerDeviceBindingPolicy::sameBinding(*acceptedMixerBinding_,live)||
           acceptedMixerBinding_->outputNames!=live.outputNames||
           deviceManager_.getCurrentAudioDevice()!=device)
            return "BUS OUTPUT: verified playback identity changed";
        if(!directFence_.permitted()||(stillValid&&!stillValid()))
            return "BUS OUTPUT: operation superseded; current mapping retained";
        return dryRoutingLab_.patchNativeBusOutput(ep,rev,monitor,previous,wanted,leftName,rightName,pins,validateOnly);
    }

    juce::String setMonitorTimingPolicy(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::MonitorLatencyPolicy wanted,std::array<int,2> main,std::array<int,2> monitor,
            const std::function<bool()>& lateSecondaryGate={}) {
        if((!lateSecondaryGate&&(!allOutputsDisarmed()||wantsMainContinuation()))||independent_.active()||
           !attached_||!directFence_.permitted()||handoff_.busy()||savedDirectSetup_||savedLiveSetup_||
           routeReconfiguring_.load(std::memory_order_acquire)||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute()!=armix::diagnostics::Route::normal||
           deviceManager_.getCurrentAudioDeviceType()!="ASIO")
            return "MONITOR timing: verified device or topology transition unavailable";
        auto* device=deviceManager_.getCurrentAudioDevice();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if(!device||!device->isOpen()||!acceptedMixerBinding_||
           !armix::device::JuceActivePortSnapshot::capture(device,ep,pins,fault))
            return "MONITOR timing: device inventory unavailable";
        const auto live=readMixerBinding(*device);
        if(!armix::session::MixerDeviceBindingPolicy::sameBinding(*acceptedMixerBinding_,live)||
           acceptedMixerBinding_->outputNames!=live.outputNames||
           deviceManager_.getCurrentAudioDevice()!=device)
            return "MONITOR timing: playback identity changed";
        if(!lateSecondaryGate)return dryRoutingLab_.setMonitorTimingPolicy(ep,rev,roster,wanted,main,monitor,pins,
            allOutputsDisarmed()&&!wantsMainContinuation());
        juce::String error="MONITOR timing: topology transition unavailable";
        const auto result=editNativeInputTopology(ep,"MONITOR_TIMING_DEVICE_UNAVAILABLE",
            "MONITOR_TIMING_PUBLICATION_EXCEPTION",[&](const auto& beforePublish){
                LiveDryRoutingLab::NativeBusResult reply;
                error=dryRoutingLab_.setMonitorTimingPolicy(ep,rev,roster,wanted,main,monitor,pins,
                    false,beforePublish);
                reply.accepted=error.isEmpty();
                return reply;
            },lateSecondaryGate);
        if(!result.accepted&&error.isEmpty())return "MONITOR timing: publication failed";
        return error;
    }

    void scanExtWasapi(){extWasapi_.scan();}
    juce::var extWasapiDevices() const {
        juce::Array<juce::var> rows;
        if(const auto inventory=extWasapi_.inventory())for(const auto& d:inventory->devices){
            if(!extWasapiEndpointAllowed(d))continue;
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("name",juce::String(d.name.c_str()));
            row->setProperty("endpointId",juce::String(d.id.c_str()));
            row->setProperty("sharesDlms",dlmsOwnsWasapiEndpoint({},d.id));
            rows.add(juce::var(row.release()));
        }
        return juce::var(rows);
    }
    juce::var extWasapiRoutes() const {
        juce::Array<juce::var> rows;
        const auto emit=[&](const ExtWasapiRoute& route,bool accepted){
            const auto* state=extWasapi_.state(route.choice);
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("channelId",juce::String(std::to_string(route.channel)));
            row->setProperty("name",juce::String(route.device.name.c_str()));
            row->setProperty("endpointId",juce::String(route.device.id.c_str()));
            const auto waitingForSpeaker=state&&state->speakerProtected&&
                !hasDlmsWasapiChoice(route.choice);
            const auto message=route.error.isNotEmpty()?route.error:waitingForSpeaker?
                juce::String("Waiting for the assigned DLMS speaker route"):state?state->error:juce::String{};
            row->setProperty("state",message.isNotEmpty()?"failed":accepted?"active":"pending");
            row->setProperty("message",message);
            if(accepted&&message.isEmpty()){
                const auto receipt=extWasapi_.playbackReceipt(route.choice);
                // Endpoint-wide receipt (multiple sources may feed this worker).
                // This is PCM delivery, not proof of acoustic signal per channel.
                row->setProperty("endpointPcmObserved",receipt.observed);
                row->setProperty("endpointPushedFrames",static_cast<juce::int64>(receipt.pushed));
                row->setProperty("endpointRenderedFrames",static_cast<juce::int64>(receipt.rendered));
                row->setProperty("endpointClockedSilenceFrames",static_cast<juce::int64>(receipt.substituted));
                row->setProperty("endpointUnderflowFrames",static_cast<juce::int64>(receipt.underflow));
            }
            rows.add(juce::var(row.release()));
        };
        if(extWasapiOwnerCurrent()){
            for(const auto& r:extWasapiAccepted_)
                if(std::none_of(extWasapiPending_.begin(),extWasapiPending_.end(),
                    [&](const auto& p){return p.channel==r.channel&&p.error.isEmpty();}))
                    emit(r,true);
            for(const auto& r:extWasapiPending_)emit(r,false);
        }
        if(extWasapiIntentOwner_==dryRoutingLab_.programmeWorkspace())
            for(const auto& wanted:extWasapiIntent_){
                if(std::any_of(rows.begin(),rows.end(),[&](const auto& r){
                    return r.getProperty("channelId",{}).toString()==juce::String(std::to_string(wanted.channel.value));
                }))continue;
                auto row=std::make_unique<juce::DynamicObject>();
                row->setProperty("channelId",juce::String(std::to_string(wanted.channel.value)));
                row->setProperty("name",wanted.label);
                row->setProperty("endpointId",wanted.endpointId);
                row->setProperty("state","failed");
                row->setProperty("message","Waiting for the saved playback device");
                rows.add(juce::var(row.release()));
            }
        return juce::var(rows);
    }
    juce::String setExtWasapiRoute(armix::mixer::ChannelId channel,std::uint64_t ep,
            std::uint64_t revision,const juce::String& endpointId) {
        if(!nativeTopologyMatches(ep,revision)||!channel.value)return "EXT: audio setup or channel changed";
        if(!extWasapiOwnerCurrent())resetExtWasapi();
        syncExtWasapiIntentOwner();
        if(endpointId.isEmpty()){
            auto next=extWasapiAccepted_;
            std::erase_if(next,[channel](const auto& r){return r.channel==channel.value;});
            if(extWasapiOwnerCurrent()&&!publishExtWasapi(ep,next))
                return "EXT: could not remove selected playback route";
            extWasapiAccepted_=std::move(next);
            if(std::erase_if(extWasapiIntent_,[channel](const auto& r){return r.channel==channel;}))
                ++extWasapiIntentRevision_;
            std::erase_if(extWasapiPending_,[channel](const auto& r){return r.channel==channel.value;});
            releaseUnusedExtWasapi();
            return {};
        }
        const auto prior=dryRoutingLab_.assignedAsioExtPair(channel);
        if(!dryRoutingLab_.wasapiExtSourceEligible(channel,true))
            return "EXT: channel or logical output is unavailable";
        const auto inventory=extWasapi_.inventory();
        if(!inventory)return "EXT: playback device scan is still running";
        const auto found=std::find_if(inventory->devices.begin(),inventory->devices.end(),
            [&](const auto& device){return juce::String(device.id.c_str())==endpointId;});
        if(found==inventory->devices.end()||!extWasapiEndpointAllowed(*found))
            return "EXT: selected playback device is unavailable or in use";
        return startExtWasapiRoute(channel,ep,*found,prior.first>=0?revision:0,prior,true)
            ?juce::String{}:juce::String("EXT: could not start the playback worker");
    }
    juce::String setPhysicalExternalOutput(armix::mixer::ChannelId channel,
            std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
            int physicalLeft,int physicalRight,bool confirmed) {
        // Disconnect never claims a new physical pin. Keep the exact
        // epoch/graph/owner checks below, but do not require an audible
        // receipt from a different physical bus before removing a sink.
        if((physicalLeft!=-1||physicalRight!=-1)&&dryRoutingLab_.nativeBusPatchAwaitingCallback())
            return "EXTERNAL OUT: wait for native bus mapping callback readback";
        if(independent_.active() || !directFence_.permitted() ||
           routeReconfiguring_.load(std::memory_order_acquire) ||
           handoff_.busy() || savedDirectSetup_ || savedLiveSetup_ ||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)
            return "EXTERNAL OUT: DIRECT ASIO output is not available";
        if(!acceptedMixerBinding_||acceptedMixerBinding_->backend!="ASIO")
            return "EXTERNAL OUT: active audio backend must be ASIO";
        const bool none=physicalLeft==-1&&physicalRight==-1;
        armix::device::JuceActivePortSnapshot pins;
        if(!none){
            if(driverReadbackBlocked_||deviceManager_.getCurrentAudioDeviceType()!="ASIO")
                return "EXTERNAL OUT: verified device readback unavailable";
            auto* device=deviceManager_.getCurrentAudioDevice();
            armix::device::JuceActivePortSnapshot::Fault fault{};
            if(!armix::device::JuceActivePortSnapshot::capture(device,expectedEpoch,pins,fault)||
               !device||!device->isOpen())
                return "EXTERNAL OUT: device pin inventory not verified";
        }
        const auto result=dryRoutingLab_.setExternalOutput(channel,expectedEpoch,
            expectedRevision,physicalLeft,physicalRight,confirmed,none?nullptr:&pins);
        if(result.isNotEmpty())return result; // WASAPI remains untouched on rejection
        // The RT pin snapshot suppresses WASAPI during this same channel's
        // ASIO fade-in. Other channels sharing the WASAPI worker stay live.
        syncExtWasapiIntentOwner();
        if(std::erase_if(extWasapiIntent_,[channel](const auto& r){return r.channel==channel;}))
            ++extWasapiIntentRevision_;
        if(extWasapiOwnerCurrent()){
            std::erase_if(extWasapiPending_,[channel](const auto& r){return r.channel==channel.value;});
            auto next=extWasapiAccepted_;
            std::erase_if(next,[channel](const auto& r){return r.channel==channel.value;});
            if(publishExtWasapi(expectedEpoch,next))extWasapiAccepted_=std::move(next);
            // If publication has no slot yet, the normal poll prunes the
            // retired mapping. The RT pin gate is already authoritative.
            releaseUnusedExtWasapi();
        }
        return {};
    }

    // Direct compact OUT / MONO-STEREO operator edits. One existing M4
    // prepared graph is republished; original VST3 instances/Orbit remain
    // owned by the same native callback. Never touched on RT.
    juce::String repatchDryRoutingLabChannel(int strip,std::uint64_t epoch,
            std::uint64_t revision,const juce::String& operation,
            const juce::String& value) {
        if(independent_.active()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           handoff_.busy()||!directFence_.permitted()||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal||
           savedDirectSetup_||savedLiveSetup_)
            return "CHANNEL PATCH: DIRECT device or VST3 handoff unavailable";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device)return "CHANNEL PATCH: no active native audio interface";
        try {
            const auto frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
            return applyGuardedDryTopology(epoch,frames,[&](const auto& beforePublish) {
                return dryRoutingLab_.repatchChannelStructure(
                    strip,epoch,revision,operation,value,
                    directFence_.permitted(),independent_.active(),
                    graphOwned_->count,formats_,device->getCurrentSampleRate(),
                    frames,beforePublish);
            });
        } catch(...) {
            return "CHANNEL PATCH: native preparation failed; previous mix preserved";
        }
    }

    // Existing single-callback native FX rack. Internally mute for a
    // structural vendor prepare, then restore monitoring only on verified
    // same-device/safe routing. The operator never needs an Arm/Patch wizard.
    juce::String insertDryRoutingLabFx(int lane,int slot,
        std::uint64_t epoch,std::uint64_t revision,
        const LiveDryRoutingLab::FxSelection& chosen) {
        if(independent_.active()||handoff_.busy()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           !directFence_.permitted()||savedDirectSetup_||savedLiveSetup_||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)
            return "FX INSERT: native direct graph or device unavailable";
        if(secondaryOutput_.armed())
            return "FX INSERT: stop the secondary stream before changing VST topology";
        for(int i=0;i<graphOwned_->count;++i)
            if(graphOwned_->slots[i].latency!=0)
                return "FX INSERT: CH1 latent VST3 needs PDC before routed inserts";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device)return "FX INSERT: select an actual audio device";
        const auto preflight=dryRoutingLab_.fxInsertPreflight(
            lane,slot,epoch,revision,chosen);
        if(preflight.isNotEmpty())return preflight;
        auto* pluginFormat=formats_.getFormat(0);
        if(!pluginFormat ||
           !pluginFormat->fileMightContainThisPluginType(chosen.path))
            return "FX INSERT: VST3 bundle unavailable or invalid; rescan catalog";
        const auto frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
        return applyGuardedDryTopology(epoch,frames,[&](const auto& beforePublish) {
            return dryRoutingLab_.insertCatalogFx(lane,slot,epoch,revision,
                chosen,directFence_.permitted(),independent_.active(),
                graphOwned_->count,formats_,device->getCurrentSampleRate(),
                frames,beforePublish);
        });
    }
    bool setDryRoutingLabParameter(int strip,std::uint64_t epoch,
            std::uint64_t revision,const juce::String& parameter,
            float value) noexcept {
        return dryRoutingLab_.setChannelParameter(strip,epoch,revision,parameter,value);
    }
    bool setDryRoutingLabAuxBusGain(int bus,std::uint64_t epoch,
            std::uint64_t revision,float gain) noexcept {
        if(independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal||
           !directFence_.permitted()||savedDirectSetup_||savedLiveSetup_)
            return false;
        return dryRoutingLab_.setAuxBusGain(bus,epoch,revision,gain);
    }
    bool setDryRoutingLabAuxSendGain(int source,int bus,std::uint64_t epoch,
            std::uint64_t revision,float gain,
            armix::mixer::SendTap tap=armix::mixer::SendTap::postFader) noexcept {
        if(independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal||
           !directFence_.permitted()||savedDirectSetup_||savedLiveSetup_)
            return false;
        return dryRoutingLab_.setAuxSendGain(source,bus,epoch,revision,gain,tap);
    }
    juce::String connectDryRoutingLabAuxSend(int source,int bus,
            std::uint64_t epoch,std::uint64_t revision,
            armix::mixer::SendTap tap,float gain,float pan) {
        if(independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
           handoff_.busy()||!directFence_.permitted()||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal||
           savedDirectSetup_||savedLiveSetup_)
            return "AUX CONNECT: DIRECT device or VST graph handoff unavailable";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device)return "AUX CONNECT: no verified audio interface";
        try {
            const auto frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
            const auto changed=dryRoutingLab_.connectPreparedAuxSend(
                source,bus,epoch,revision,tap,gain,pan,
                directFence_.permitted(),independent_.active(),graphOwned_->count,
                formats_,device->getCurrentSampleRate(),frames);
            if(changed.isEmpty() && allOutputsDisarmed())
                (void)dryRoutingLab_.admitChannelIdFromAcceptedM4(
                    graphOwned_->count,frames,true,
                    currentOriginalCh1Lease());
            return changed;
        } catch(...) {
            return "AUX CONNECT: failed native preparation; previous route retained";
        }
    }
    bool setDryRoutingLabMonitorSendGain(int source,std::uint64_t epoch,
            std::uint64_t revision,float gain) noexcept {
        if(independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal||
           !directFence_.permitted()||savedDirectSetup_||savedLiveSetup_)
            return false;
        return dryRoutingLab_.setMonitorSendGain(source,epoch,revision,gain);
    }
    bool setDryRoutingLabFxBypass(int lane,int slot,std::uint64_t epoch,
            std::uint64_t revision,const juce::String& instanceId,
            bool bypass) noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.setFxBypass(lane,slot,epoch,revision,instanceId,bypass);
    }
    bool setDryRoutingLabFxRackBypass(int lane,std::uint64_t epoch,
             std::uint64_t revision,bool bypass) noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        if(!dryRoutingLab_.setFxRackBypass(lane,epoch,revision,bypass))return false;
        if(lane==0 && graphOwned_)
            graphOwned_->rackBypassed.store(bypass,std::memory_order_release);
        return true;
    }
    armix::mixer::LiveChannelFxGraph::InstanceLease leaseRoutedFxForEditor(
            int lane,int slot,std::uint64_t epoch,std::uint64_t revision,
            const juce::String& instanceId) const noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)
               !=armix::diagnostics::Route::normal ||
           independent_.active())return {};
        return dryRoutingLab_.leaseFxEditor(lane,slot,epoch,revision,instanceId);
    }
    juce::String captureRoutedFxStates(std::uint64_t epoch,std::uint64_t revision,
            std::vector<LiveDryRoutingLab::CapturedFxState>& states) noexcept {
        if(!allOutputsDisarmed()||independent_.active()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)
              !=armix::diagnostics::Route::normal)
            return "MUTE OUTPUT and use verified DIRECT before FX state capture";
        return dryRoutingLab_.captureRoutedFxStates(epoch,revision,states);
    }

    bool retainedCaptureAllowed() noexcept {
        return allOutputsDisarmed() && !independent_.active() &&
            dryRoutingLab_.hasRetainedNativeSession() && static_cast<bool>(acceptedMixerBinding_) &&
            !routeReconfiguring_.load(std::memory_order_acquire) && !handoff_.busy() &&
            fxMovePhase_.load(std::memory_order_acquire)==0 &&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal;
    }
    bool retainedFxSafeForAutomaticCapture() const {
        return dryRoutingLab_.allAcceptedOwnedFx([](const auto& fx){
            if(armix::builtin_fx::findNativeBuiltInFx(fx.catalogId))return true;
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
            return runtimeVst3IsolationRequired()&&
                dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(fx.processor.get())!=nullptr;
#else
            return false;
#endif
        });
    }
    juce::String beginRetainedMixerCapture(LiveDryRoutingLab::RetainedMixerCapture& capture) {
        // Read accepted binding data, never query an absent driver.
        if(!retainedCaptureAllowed())return "Retained mixer is not safely detached";
        auto error=dryRoutingLab_.beginRetainedMixerCapture(capture);
        if(error.isNotEmpty())return error;
        capture.document.binding=*acceptedMixerBinding_;
        capture.document.masterGain=masterGain_.load(std::memory_order_acquire);
        capture.document.masterMute=masterMute_.load(std::memory_order_acquire);
        capture.document.masterMono=masterMono_.load(std::memory_order_acquire);
        return {};
    }
    juce::String stepRetainedMixerCapture(LiveDryRoutingLab::RetainedMixerCapture& capture,bool& done) {
        if(!retainedCaptureAllowed())return "Retained mixer changed during capture";
        return dryRoutingLab_.stepRetainedMixerCapture(capture,done);
    }

    // Native session serialization is CONTROL-owned; all vendor binary reads
    // require MUTED MAIN/STREAM, with zero I/O in the physical audio callback.
    // Native view entry point, intentionally independent of driver readiness.
    std::uint64_t dlmsDesignRevision() const noexcept {return dryRoutingLab_.dlmsDesignRevision();}
    const std::optional<armix::lms::OfflineSpeakerDraft>& dlmsDesign() const noexcept {
        return dryRoutingLab_.dlmsDesign();
    }
    bool replaceDlmsDesign(std::uint64_t expected,std::optional<armix::lms::OfflineSpeakerDraft> next) {
        return dryRoutingLab_.replaceDlmsDesign(expected,std::move(next));
    }
    using DlmsWasapiDevice=armix::device::DlmsWasapiSink::Device;
    bool dlmsCanSelectWasapi() const noexcept {
#if JUCE_WINDOWS
        return attached_&&directFence_.permitted()&&acceptedMixerBinding_&&
               !independent_.active()&&dryRoutingLab_.dlmsAuxFirstOrdinal()>=0;
#else
        return false;
#endif
    }
    int dlmsWasapiFirstOrdinal() const noexcept{return dryRoutingLab_.dlmsAuxFirstOrdinal();}
    bool dlmsWasapiSharesExt(const DlmsWasapiDevice& target)const noexcept{
        return std::any_of(extWasapiAccepted_.begin(),extWasapiAccepted_.end(),
            [&](const auto& route){return route.device.id==target.id&&route.error.isEmpty();});
    }
    bool dlmsWasapiSharesMonitor(const DlmsWasapiDevice& target)const{
        return target.valid()&&secondaryOutput_.ready()&&secondaryOutput_.endpointId()==target.id;
    }
    bool dlmsWasapiDestinationAllowed(const DlmsWasapiDevice& target)const{
        return extWasapiEndpointAllowed(target,true);
    }
    juce::String dlmsPlaybackBackend()const{return acceptedMixerBinding_?acceptedMixerBinding_->backend:juce::String{};}
    using DlmsOutputIntent=armix::lms::LocalOutputIntent;
    const auto& dlmsLocalIntents()const noexcept{return dlmsLocalIntents_;}
    std::uint64_t dlmsLocalRevision()const noexcept{return dlmsLocalRevision_;}
    bool dlmsSavedMute(const std::string& id)const noexcept {
        const auto it=dlmsLocalIntents_.find(id);
        return it!=dlmsLocalIntents_.end()&&it->second.mute;
    }
    void updateDlmsPendingMute(const std::string& id,bool mute){
        if(dlmsWasapiPending_&&dlmsWasapiPending_->id==id)dlmsWasapiPending_->mute=mute;
        auto choice=dlmsLocalIntents_[id];choice.mute=mute;
        rememberDlmsOutput(id,std::move(choice));
    }
    void loadDlmsLocalIntents(armix::lms::LocalOutputIntents intents){
        clearDlmsRoutes();dlmsLocalIntents_=std::move(intents);++dlmsLocalRevision_;
        dlmsRecallEpoch_=0;dlmsRecallAttempted_.clear();
    }
    // No driver or MAIN mutation. Yield to manual choices and revalidate the
    // saved physical identity; never promote stale pin ordinals into a new device.
    void serviceDlmsLocalRecall(){
        if(!dlmsCanSelectWasapi()||driverReadbackBlocked_||!dlmsDesign()||
           !wantsMainContinuation()||isOutputMuted()||hasTemporaryDiagnosticDevice()||
           diagnosticRoute()!=armix::diagnostics::Route::normal||
           dlmsWasapiPending_||dlmsLocalIntents_.empty())return;
        const auto ep=dryRoutingLab_.epoch();
        if(ep!=dlmsRecallEpoch_){dlmsRecallEpoch_=ep;dlmsRecallAttempted_.clear();}
        for(const auto& [id,intent]:dlmsLocalIntents_){
            if(intent.type==DlmsOutputIntent::Type::none||dlmsRecallAttempted_.contains(id))continue;
            if(std::none_of(dlmsDesign()->outputs.begin(),dlmsDesign()->outputs.end(),
                [&](const auto& output){return output.outputId==id;}))continue;
            const auto& activeRoutes=dryRoutingLab_.dlmsRoutes();
            if(std::any_of(activeRoutes.begin(),activeRoutes.end(),
                [&](const auto& route){return route.outputId==id;}))continue;
            dlmsRecallAttempted_.insert(id); // at most one attempt for this device epoch
            if(intent.type==DlmsOutputIntent::Type::wasapi){
                const DlmsWasapiDevice target{intent.device.toWideCharPointer(),intent.identity.toWideCharPointer()};
                (void)selectDlmsWasapi(dlmsDesignRevision(),ep,id,target,intent.pin,intent.mute);
                return; // second side waits for the worker's ACK
            }
            if(dlmsPlaybackDevice()==intent.device&&dlmsDirectIdentity()==intent.identity)
                (void)setDlmsRoute(dlmsDesignRevision(),ep,id,intent.pin,intent.port,intent.mute,false);
            return;
        }
    }
    void scanDlmsWasapi() {if(dlmsCanSelectWasapi())extWasapi_.scan();}
    auto dlmsWasapiInventory() const {return extWasapi_.inventory();}
    const juce::String& dlmsWasapiNotice()const noexcept{return dlmsWasapiNotice_;}
    struct DlmsWasapiFeedback {juce::String label;bool failed=false;};
    DlmsWasapiFeedback dlmsWasapiFeedback(const std::string& id)const {
        if(dlmsWasapiPending_&&dlmsWasapiPending_->id==id)return {dlmsWasapiPending_->label,false};
        if(dlmsWasapiFailed_&&dlmsWasapiFailed_->id==id)return {dlmsWasapiFailed_->label,true};
        return {};
    }
    bool selectDlmsWasapi(std::uint64_t revision,std::uint64_t epoch,const std::string& id,
                          const DlmsWasapiDevice& target,int side,bool mute) {
        dlmsWasapiNotice_.clear();
        if(!dlmsCanSelectWasapi()||epoch!=dryRoutingLab_.epoch()||revision!=dlmsDesignRevision()||
           !target.valid()||side<0||side>1)return false;
        const auto first=dryRoutingLab_.dlmsAuxFirstOrdinal();
        const auto setup=deviceManager_.getAudioDeviceSetup();
        const auto label=juce::String(target.name.c_str());
        const auto& binding=*acceptedMixerBinding_;
        if(label==binding.playback||knownVirtualCableFeedbackPair(setup.inputDeviceName,label)){
            dlmsWasapiNotice_="Choose a separate playback endpoint; use direct ports for the current device.";
            return false;
        }
        if(!dlmsWasapiDestinationAllowed(target)){
            dlmsWasapiNotice_="This playback device cannot be shared with the active mixer routing.";
            return false;
        }
        if(dlmsWasapiPending_){
            dlmsWasapiNotice_="Finishing the previous DLMS output selection";
            return false;
        }
        const auto& routes=dryRoutingLab_.dlmsRoutes();
        int lane=-1;
        for(const auto& route:routes)if(route.outputId==id&&route.ordinal>=first)
            lane=route.ordinal-first;
        if(lane<0)for(int i=0;i<LiveDryRoutingLab::DlmsStage::extraChannels&&first+i<LiveDryRoutingLab::DlmsStage::maxPins;++i)
            if(std::none_of(routes.begin(),routes.end(),[&](const auto& r){return r.ordinal==first+i;})){lane=i;break;}
        if(lane<0){dlmsWasapiNotice_="No free crossover output lane";return false;}
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||!device->isOpen())return false;
        const auto rate=device->getCurrentSampleRate();
        const auto period=device->getCurrentBufferSizeSamples();
        const auto sideLabel=side==0?"Left":"Right";
        const auto caption=label+" / "+sideLabel;
        const auto identity=("WASAPI|"+label.replaceCharacter('|','/')+"|"+sideLabel+"|"+
            armix::device::WasapiEndpointIdentityGuard::fingerprint(target.id)+"|"+juce::String(lane)).toStdString();
        if(!extWasapiOwnerCurrent())resetExtWasapi();
        std::optional<PendingProtectedMonitor> monitor;
        if(dlmsWasapiSharesMonitor(target)){
            monitor=PendingProtectedMonitor{juce::String(target.name.c_str()),target.id,
                secondarySelectionSerial_,dryRoutingLab_.programmeWorkspace(),secondaryOutput_.armed(),
                !secondaryOutput_.shared()};
            // A standalone MON becomes the one existing shared-owner path:
            // revoke before closing; no second writer is granted this endpoint.
            if(monitor->wasStandalone)secondaryOutput_.stop();
            else secondaryProtectedMonitor_.store(true,std::memory_order_release);
        }
        const auto choice=extWasapi_.open(target,device->getName(),epoch,rate,period,true);
        if(!choice){
            if(monitor)restoreUnpatchedMonitor(*monitor,epoch);
            dlmsWasapiNotice_="Could not start DLMS output worker";
            return false;
        }
        extWasapiEpoch_=epoch;
        extWasapiWorkspace_.store(dryRoutingLab_.programmeWorkspace(),std::memory_order_release);
        // Promotion revokes the former raw ticket and flushes its FIFO on
        // the existing verified stream; no driver reopen for a route edit.
        // Refresh every logical contributor to the same physical owner.
        for(auto& r:extWasapiAccepted_)if(r.device.id==target.id)r.choice=choice;
        for(auto& r:extWasapiPending_)if(r.device.id==target.id)r.choice=choice;
        clearFailedDlmsWasapi(id);
        if(monitor&&!monitor->wasStandalone)secondaryExtChoice_=choice;
        dlmsWasapiPending_=DlmsWasapiPending{choice,epoch,revision,id,identity,caption,target,side,lane,rate,mute,false,monitor};
        dlmsWasapiNotice_="Opening DLMS WASAPI output…";
        pollDlmsWasapi();
        return !dlmsWasapiFailed_||dlmsWasapiFailed_->id!=id;
    }
    juce::String dlmsPlaybackDevice() const {
        return acceptedMixerBinding_&&directFence_.permitted()&&!independent_.active()
            ?acceptedMixerBinding_->playback:juce::String{};
    }
    auto dlmsPorts() const {
        return acceptedMixerBinding_&&directFence_.permitted()&&!independent_.active()
            ?dryRoutingLab_.dlmsPorts(acceptedMixerBinding_->outputNames,
                acceptedMixerBinding_->backend=="ASIO"?acceptedMixerBinding_->playback:juce::String{}):std::vector<LiveDryRoutingLab::DlmsPort>{};
    }
    const auto& dlmsRoutes() const noexcept {return dryRoutingLab_.dlmsRoutes();}
    auto dlmsReadback() const noexcept {return dryRoutingLab_.dlmsReadback();}
    struct DlmsMainMeter {std::uint64_t epoch{},frame{};float left{},right{};bool valid{};};
    DlmsMainMeter dlmsMainMeter() const noexcept {
        const auto ep=dryRoutingLab_.epoch(),frame=directCallbackCount();
        if(!directRouteAuthorized()||independent_.active()||isOutputMuted()||
           !dryRoutingLab_.channelIdPhysicalPcmActive()||!dryRoutingLab_.renderedNativeRevision())return {};
        const auto l=dryRoutingLab_.peakLeft(),r=dryRoutingLab_.peakRight();
        if(ep!=dryRoutingLab_.epoch()||!std::isfinite(l)||!std::isfinite(r))return {};
        return {ep,frame,l,r,true};
    }
    auto dlmsAfsReadback() const {return dryRoutingLab_.dlmsAfsReadback();}
    auto dlmsPeqReadback()const{return dryRoutingLab_.dlmsPeqReadback();}
    void setDlmsPeqTap(int pin)noexcept{dryRoutingLab_.setDlmsPeqTap(pin);}
    void setDlmsLimiterTap(int pin)noexcept{dryRoutingLab_.setDlmsLimiterTap(pin);}
    void setDlmsAfsSpectrum(armix::lms::afs::Runtime::Source s) noexcept {dryRoutingLab_.setDlmsAfsSpectrum(s);}
    auto dlmsAfsScope() const noexcept {return dryRoutingLab_.dlmsAfsScope();}
    bool setDlmsAfsMode(armix::lms::afs::Runtime::Mode m) noexcept {return dryRoutingLab_.setDlmsAfsMode(m);}
    bool editDlmsAfs(armix::lms::afs::Edit e,int slot,std::uint64_t gen) noexcept {return dryRoutingLab_.editDlmsAfs(e,slot,gen);}
    bool setDlmsAfsOptions(armix::lms::afs::Options options) noexcept {return dryRoutingLab_.setDlmsAfsOptions(options);}
    bool setDlmsRoute(std::uint64_t expected,std::uint64_t ep,const std::string& id,int physical,const juce::String& name,bool muted=true,bool explicitPatch=true){
        // Unassign always succeeds locally, without a driver call.
        if(physical<0){
            const bool ok=dryRoutingLab_.removeDlmsRoute(expected,id);
            if(ok){
                cancelPendingDlmsWasapi(id);dropUnusedDlmsWasapi();
                DlmsOutputIntent unassigned;unassigned.mute=muted;
                rememberDlmsOutput(id,std::move(unassigned));
            }
            return ok;
        }
        if(ep!=dryRoutingLab_.epoch()||driverReadbackBlocked_||!directFence_.permitted()||
           !attached_||independent_.active()||!acceptedMixerBinding_||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute()!=armix::diagnostics::Route::normal)return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if(!device||!armix::device::JuceActivePortSnapshot::capture(device,ep,pins,fault))return false;
        const auto binding=readMixerBinding(*device);
        if(deviceManager_.getCurrentAudioDevice()!=device||
           !armix::session::MixerDeviceBindingPolicy::sameBinding(*acceptedMixerBinding_,binding)||
           acceptedMixerBinding_->outputNames!=binding.outputNames)return false;
        const bool ok=dryRoutingLab_.setDlmsRoute(expected,pins,binding.rate,id,physical,name,muted,explicitPatch);
        if(ok){
            cancelPendingDlmsWasapi(id);dropUnusedDlmsWasapi();
            const auto identity=dlmsDirectIdentity();
            if(identity.isNotEmpty())
                rememberDlmsOutput(id,{DlmsOutputIntent::Type::direct,binding.playback,identity,name,physical,muted});
            else {
                DlmsOutputIntent unverified;unverified.mute=muted;
                rememberDlmsOutput(id,std::move(unverified));
            }
        }
        return ok;
    }
    void keepDlmsDirectRoute(const std::string& id) {cancelPendingDlmsWasapi(id);dropUnusedDlmsWasapi();}
    bool setDlmsRouteMute(std::uint64_t expected,const std::string& id,bool mute){
        const bool ok=dryRoutingLab_.setDlmsRouteMute(expected,id,mute);
        if(ok)updateDlmsPendingMute(id,mute);
        return ok;
    }
    void clearDlmsRoutes() noexcept {dryRoutingLab_.clearDlmsRoutes();clearDlmsWasapiEndpoint();}
    juce::String captureLiveMixerControls(armix::session::MixerSessionDocument& document) {
        if(!secondaryResumeReady()||!acceptedMixerBinding_||mainInterruptedByDevice()||
           fxMovePhase_.load(std::memory_order_acquire)!=0)
            return "Live checkpoint awaits verified mixer binding";
        const auto ep=dryRoutingLab_.epoch();
        auto error=dryRoutingLab_.captureLiveMixerControls(document);
        if(error.isNotEmpty())return error;
        document.binding=*acceptedMixerBinding_;
        document.masterGain=masterGain_.load(std::memory_order_acquire);
        document.masterMute=masterMute_.load(std::memory_order_acquire);
        document.masterMono=masterMono_.load(std::memory_order_acquire);
        if(ep!=dryRoutingLab_.epoch()||!secondaryResumeReady())
            return "Live checkpoint device changed";
        captureExtWasapiIntent(document);
        return {};
    }

    // CONTROL-only capability. No processor lock, driver query or PCM gate.
    bool canCaptureLiveMixerSession(bool explicitPortable=false) const {
        return !driverReadbackBlocked_&&!independent_.active()&&
            directFence_.permitted()&&acceptedMixerBinding_&&
            !dryRoutingLab_.hasRetainedNativeSession()&&
            dryRoutingLab_.channelIdPhysicalPcmActive()&&
            !routeReconfiguring_.load(std::memory_order_acquire)&&!handoff_.busy()&&
            fxMovePhase_.load(std::memory_order_acquire)==0&&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal&&
            dryRoutingLab_.allAcceptedOwnedFx([explicitPortable](const auto& fx){
                return LiveDryRoutingLab::supportsSessionLiveCapture(fx,explicitPortable);
            });
    }
    juce::String captureNativeMixerSession(
            armix::session::MixerSessionDocument& document,
            std::vector<armix::shows::BinaryState>& states,bool retained=false,bool live=false,bool explicitPortable=false) {
        if(live&&(retained||!canCaptureLiveMixerSession(explicitPortable)))
            return "Live mixer snapshot capability changed";
        auto* device=deviceManager_.getCurrentAudioDevice();
        const bool deviceOpen=device && device->isOpen();
        // A retained graph has NO active ChannelId callback. JUCE may keep
        // its unplugged device object open while routing is already STOPPED;
        // do not require the device handle to be null before capturing a
        // disconnected FX snapshot. No PCM admission, device reopen or ARM.
        const bool detachedRetained=retained &&
            dryRoutingLab_.hasRetainedNativeSession() &&
            static_cast<bool>(acceptedMixerBinding_);
        if((!live&&!allOutputsDisarmed())||independent_.active()||
           (!directFence_.permitted()&&!detachedRetained)||
           routeReconfiguring_.load(std::memory_order_acquire)||
           handoff_.busy()||fxMovePhase_.load(std::memory_order_acquire)!=0)
            return "MUTE MAIN/STREAM and finish FX handoff before session save";
        if(!deviceOpen&&!detachedRetained)
            return "Audio device unavailable for session capture";
        if(retained && !acceptedMixerBinding_)
            return "Retained mixer device identity unavailable";
        const auto captureEpoch=dryRoutingLabEpoch();
        auto error=dryRoutingLab_.captureNativeMixerSession(document,states,retained,live,explicitPortable);
        if(error.isNotEmpty())return error;
        // Vendor state capture may re-enter CONTROL or span a driver STOP.
        // Never dereference the pre-capture device pointer after that call.
        if(captureEpoch!=dryRoutingLabEpoch()||(live&&!canCaptureLiveMixerSession(explicitPortable)))
            return "Audio device changed during session capture";
        if(live){
            // The verified binding belongs to the accepted epoch; no new
            // vendor channel inventory query during a live state snapshot.
            document.binding=*acceptedMixerBinding_;
        }else if(retained){
            if(!acceptedMixerBinding_ || !dryRoutingLab_.hasRetainedNativeSession())
                return "Retained mixer changed during session capture";
            document.binding=*acceptedMixerBinding_;
        }else{
            auto* current=deviceManager_.getCurrentAudioDevice();
            if(!current || current!=device || !current->isOpen() || !directFence_.permitted())
                return "Audio device changed during session capture";
            document.binding=readMixerBinding(*current);
        }
        document.masterGain=masterGain_.load(std::memory_order_acquire);
        document.masterMute=masterMute_.load(std::memory_order_acquire);
        document.masterMono=masterMono_.load(std::memory_order_acquire);
        captureExtWasapiIntent(document);
        return {};
    }

    struct MixerBindingInspection final {
        armix::session::HardwareBinding live;
        armix::mixer::VerifiedNativeOutputs outputs{};
        armix::device::JuceActivePortSnapshot pins;
        int callbackInputs=0;
        std::uint64_t epoch=0;
    };
    // Read-only control-thread verification of the currently opened pins.
    juce::String inspectNativeMixerSessionBinding(
            const armix::session::MixerSessionDocument& saved,
            MixerBindingInspection& out,
            armix::session::MixerDeviceBindingPolicy::Mode mode) {
        if(driverReadbackBlocked_)return "NEEDS_REMAP: current audio driver stalled";
        if(independent_.active()||!attached_||
           !directFence_.permitted()||handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute_.load(std::memory_order_acquire)!=
             armix::diagnostics::Route::normal||
           routeReconfiguring_.load(std::memory_order_acquire))
            return "Verify DIRECT before device inspection";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||!device->isOpen())
            return "NEEDS_REMAP: current audio device unavailable";
        MixerBindingInspection candidate;
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager_.getAudioDeviceSetup(setup);
        const auto inputMask=device->getActiveInputChannels();
        const auto outputMask=device->getActiveOutputChannels();
        const auto rate=device->getCurrentSampleRate();
        const auto frames=device->getCurrentBufferSizeSamples();
        candidate.epoch=dryRoutingLab_.epoch();
        armix::device::JuceActivePortSnapshot::Fault pinFault{};
        if(inputMask!=setup.inputChannels || outputMask!=setup.outputChannels ||
           rate!=setup.sampleRate || frames!=setup.bufferSize ||
           // Restore needs the full verified device identity and physical
           // output names as well as callback ordinals. A mask-only snapshot
           // cannot attest saved external ASIO destinations (e.g. VC OUT).
           !armix::device::JuceActivePortSnapshot::capture(
                device,candidate.epoch,candidate.pins,pinFault) ||
           !dryRoutingLab_.matchesSessionDevice(candidate.pins))
            return "NEEDS_REMAP: audio device pin readback does not match callback";
        candidate.live={
            deviceManager_.getCurrentAudioDeviceType(),
            setup.inputDeviceName,setup.outputDeviceName,
            inputMask.toString(16),outputMask.toString(16),rate,frames,
            device->getInputChannelNames(),candidate.pins.outputNames};
        // Reject a concurrent driver reset or changed topology before the
        // prepared FX/session can acquire this physical binding.
        if(deviceManager_.getCurrentAudioDevice()!=device ||
           !device->isOpen() ||
           inputMask!=device->getActiveInputChannels() ||
           outputMask!=device->getActiveOutputChannels() ||
           rate!=device->getCurrentSampleRate() ||
           frames!=device->getCurrentBufferSizeSamples() ||
           candidate.live.inputNames!=device->getInputChannelNames() ||
           candidate.live.outputNames!=device->getOutputChannelNames() ||
           (candidate.live.backend=="ASIO" &&
            (candidate.pins.typeName!="ASIO" ||
             candidate.pins.deviceName!=candidate.live.playback)))
            return "NEEDS_REMAP: driver changed during named pin inspection";
        candidate.callbackInputs=candidate.pins.inputs.enabledCount;
        candidate.outputs=armix::session::MixerDeviceBindingPolicy::proposedOutputs(
            saved,candidate.live,candidate.pins.outputCount,mode);
        if(candidate.epoch!=dryRoutingLab_.epoch())
            return "NEEDS_REMAP: device changed during inspection";
        out=std::move(candidate);
        return {};
    }

    juce::String prepareUnboundMixerFx(const armix::session::StoredInsert& insert,
            const armix::shows::BinaryState* state,double rate,
            std::unique_ptr<juce::AudioProcessor>& processor) {
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        if(runtimeVst3IsolationRequired()&&!armix::builtin_fx::findNativeBuiltInFx(insert.catalogId))
            return "Isolated offline VST3 requires a prepared worker";
#endif
        // Control-side processor ownership only. No device, render publisher or callback.
        return armix::session::NativeMixerSessionFxRestore::prepareProcessor(
            insert,state,formats_,rate,256,processor);
    }

    // Prepare fresh vendor processors before publishing the replacement.
    // A successful publication leaves MAIN disarmed for caller verification.
    juce::String restoreNativeMixerSession(
            armix::session::MixerSessionDocument document,
            const std::vector<armix::shows::BinaryState>& states,
            bool replaceActive=false,bool* sameLiveOutputs=nullptr,
            armix::session::MixerDeviceBindingPolicy::Mode mode=
                armix::session::MixerDeviceBindingPolicy::Mode::exact,
            const armix::session::NativeMixerSessionFxRestore::ExternalFactory* external=nullptr,
            bool keepVerifiedMain=false,juce::StringArray* heldBuiltIns=nullptr,
            const std::function<bool()>* pauseSecondaryAtCommit=nullptr,
            std::optional<std::uint64_t> keepNewProjectSecondary={}) {
        const auto secondaryLeaseMatches=[this,keepNewProjectSecondary]{
            return keepNewProjectSecondary&&canKeepNewProjectSecondary()&&
                secondaryPlaybackTicket()==*keepNewProjectSecondary;
        };
        if((keepNewProjectSecondary&&(!keepVerifiedMain||!secondaryLeaseMatches()))||
           (replaceActive?secondaryOutput_.armed()&&!pauseSecondaryAtCommit&&!keepNewProjectSecondary:!allOutputsDisarmed())||
           independent_.active()||!attached_||
           !directFence_.permitted()||handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute_.load(std::memory_order_acquire)!=
             armix::diagnostics::Route::normal||
           routeReconfiguring_.load(std::memory_order_acquire))
            return "MUTE output and verify DIRECT before restoring mixer";
        MixerBindingInspection inspected;
        auto bindingError=inspectNativeMixerSessionBinding(document,inspected,mode);
        if(bindingError.isNotEmpty())return bindingError;
        if(document.logicalOnly) {
            // First binding borrows only the MAIN pair of the already
            // verified native callback. Never translate unbound data into
            // microphone patches or choose a different output device.
            if(!replaceActive || !dryRoutingLab_.channelIdPhysicalPcmActive())
                return "Choose a verified MAIN audio output for this mixer";
            const auto pair=dryRoutingLab_.acceptedMainCallbackPair();
            inspected.outputs={inspected.pins.outputCount,pair[0],pair[1],-1,-1,false};
            if(!armix::session::Codec::bindLogicalToVerifiedMain(
                    document,inspected.live,inspected.outputs,inspected.callbackInputs))
                return "Offline mixer layout cannot bind to the verified native callback";
            mode=armix::session::MixerDeviceBindingPolicy::Mode::exact;
        }
        using BindingPolicy=armix::session::MixerDeviceBindingPolicy;
        const bool sameOutputs=dryRoutingLab_.matchesNativeMixerOutputs(inspected.outputs);
        if(sameLiveOutputs)*sameLiveOutputs=sameOutputs;
        if(keepVerifiedMain&&(!sameOutputs||!replaceActive||!states.empty()||
           !document.inserts.empty()||!document.request.sources.empty()))
            return "New Project needs the same verified MAIN mapping; previous mixer retained";
        bindingError=BindingPolicy::apply(document,inspected.live,inspected.outputs,
                                         inspected.callbackInputs,mode);
        if(bindingError.isNotEmpty())return bindingError;
        const auto ep=inspected.epoch;
        const auto next=dryRoutingLab_.nativeGraphRevisionForRestore();
        if(!next || !dryRoutingLab_.matchesSessionDevice(inspected.pins))
            return "NEEDS_REMAP: device epoch changed before FX preparation";
        document.request.maxFrames=juce::jmax(32,inspected.live.frames);
        std::shared_ptr<armix::mixer::DynamicChannelFxLeaseBank> bank;
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        // Physical restore may only consume prepared vendor workers.
        if(runtimeVst3IsolationRequired()&&!external&&
           std::any_of(document.inserts.begin(),document.inserts.end(),[](const auto& i){
               return !armix::builtin_fx::findNativeBuiltInFx(i.catalogId);}))
            return "Isolated VST3 restore requires prepared workers: open the saved .smix explicitly";
#endif
        // Graph capacity may be rounded up to 32, but an isolated worker
        // has an exact transport quantum and PDC contract. Validate the
        // consumed owner against actual device readback, not capacity.
        auto checkedExternal=external;
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        armix::session::NativeMixerSessionFxRestore::ExternalFactory verifiedFactory;
        if(external){
            verifiedFactory=[&](const auto& insert,const auto& state,auto& out){
                const auto failure=(*external)(insert,state,out);
                if(failure.isNotEmpty())return failure;
                auto* proxy=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(out.get());
                if(!proxy||proxy->getSampleRate()!=inspected.live.rate||
                   !proxy->preparedQuantumMatches(inspected.live.frames))
                    return juce::String("Isolated VST3 owner format changed before publication");
                const auto* row=document.roster.find(insert.channel);
                if(row&&row->role!=armix::mixer::ChannelRole::fxReturn&&
                   row->role!=armix::mixer::ChannelRole::monitor)
                    proxy->prepareSerialFaultFallback();
                return juce::String{};
            };
            checkedExternal=&verifiedFactory;
        }
#endif
        juce::StringArray held;
        const auto error=armix::session::NativeMixerSessionFxRestore::prepare(
            document,states,formats_,inspected.live.rate,document.request.maxFrames,ep,next,bank,checkedExternal,
            heldBuiltIns?&held:nullptr);
        if(error.isNotEmpty())return "FX_PREPARE_FAILED: "+error;
        if(!directFence_.permitted())
            return "NEEDS_REMAP: DIRECT authorization changed during FX preparation";
        auto profile=inspectWasapiBinding();
        // Prepare and validate first. A bad file or failed processor must
        // never interrupt the old program; only manual Open can pause this sink.
        if(ep!=dryRoutingLab_.epoch()||!dryRoutingLab_.matchesSessionDevice(inspected.pins))
            return "NEEDS_REMAP: device changed during mixer preparation";
        if(keepNewProjectSecondary&&!secondaryLeaseMatches())
            return "MON changed during New Project; previous mixer retained";
        if(secondaryOutput_.armed()&&!keepNewProjectSecondary&&
           (!pauseSecondaryAtCommit||!(*pauseSecondaryAtCommit)()||secondaryOutput_.armed()))
            return "Additional output changed during Open; previous mixer retained";
        const auto gain=document.masterGain;
        const auto mute=document.masterMute;
        const auto mono=document.masterMono;
        const bool monitoring=isMonitorEnabled();
        // Graph publication is a temporary PHYSICAL silence, not a user MUTE.
        // Retain MAIN intent across the accepted ChannelId/FX rebind.
        if(monitoring&&!keepVerifiedMain)setOutputMuted(true);
        auto wasapiIntent=std::move(document.wasapiExternalOutputs);
        const auto applied=dryRoutingLab_.restoreNativeMixerSession(
            std::move(document),std::move(bank),inspected.pins,
            allOutputsDisarmed(),replaceActive,keepVerifiedMain);
        if(applied.isNotEmpty()) {
            if(monitoring&&!keepVerifiedMain&&ep==dryRoutingLab_.epoch()&&liveOutputArmFault(false).isEmpty())
                setOutputMuted(false); // same user intent; safe original graph
            return applied;
        }
        acceptedWasapiBinding_=std::move(profile);
        acceptedMixerBinding_=std::move(inspected.live);
        resetExtWasapi();
        extWasapiIntentOwner_=dryRoutingLab_.programmeWorkspace();
        extWasapiIntent_=std::move(wasapiIntent);
        ++extWasapiIntentRevision_;
        extWasapiRetryAt_=0;
        extWasapiReconnectInventory_=false;
        if(!keepVerifiedMain){
            setMasterGainLinear(gain);
            setMasterMuted(mute);setMasterMono(mono);
        }
        if(heldBuiltIns)*heldBuiltIns=std::move(held);
        return {};
    }

    juce::String startBlankWorkspaceWithVerifiedMain(armix::session::MixerSessionDocument document,
                                                     std::uint64_t secondaryTicket) {
        if(!document.logicalOnly)return "New Project must be empty";
        return restoreNativeMixerSession(std::move(document),{},true,nullptr,
            armix::session::MixerDeviceBindingPolicy::Mode::exact,nullptr,true,nullptr,nullptr,secondaryTicket);
    }

    // Cold-start restore ONLY: the installed native SOURCE NONE starter has
    // never been edited, so the durable saved Show can safely take ownership.
    bool hasPristineStartupMixer() const noexcept {
        return dryRoutingLab_.canReplacePristineStartupMixer();
    }
#if defined(_WIN32)
    // CONTROL only: verify the existing bootstrap MAIN, not an output
    // proposed from a failed checkpoint. No driver reopen or graph mutation.
    // Read the existing WASAPI endpoint and verify the same stable ID,
    // format and pins accepted when the source-none bootstrap opened.
    // No reopen, fallback endpoint or output authorization is performed.
    bool verifiedColdWasapiMediaStarter() {
        if(!hasPristineStartupMixer()||!allOutputsDisarmed()||hasRetainedNativeSession()||
           !acceptedWasapiBinding_||!directFence_.permitted())return false;
        const auto current=inspectWasapiBinding();
        const auto& accepted=*acceptedWasapiBinding_;
        if(!current||current->backend!="Windows Audio"||
           current->epoch!=accepted.epoch||current->rate!=accepted.rate||
           current->frames!=accepted.frames||!current->sameEndpoints(accepted)||
           !current->samePinLayout(accepted)||!current->inputs.isZero()||
           current->outputs.countNumberOfSetBits()!=2||
           !current->outputs[0]||!current->outputs[1])return false;
        const auto pair=dryRoutingLab_.acceptedMainCallbackPair();
        return pair[0]==0&&pair[1]==1;
    }
    bool verifiedColdAsioMediaStarter() {
        if(!hasPristineStartupMixer()||!allOutputsDisarmed()||hasRetainedNativeSession())
            return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||driverReadbackBlocked_||device->getTypeName()!="ASIO"||
           device->getName().startsWithIgnoreCase("ASIO4ALL")||
           !matchesPinnedAsioDriver(device->getName()))return false;
        MixerBindingInspection current;
        if(inspectNativeMixerSessionBinding({},current,
                armix::session::MixerDeviceBindingPolicy::Mode::exact).isNotEmpty())return false;
        const auto pair=dryRoutingLab_.acceptedMainCallbackPair();
        using Binding=armix::session::MixerDeviceBindingPolicy;
        return Binding::sameVerifiedPhysicalAsioMain(current.live,
            {current.pins.outputCount,pair[0],pair[1],-1,-1,false});
    }
#endif
    // CONTROL only, after accepted explicit Audio Setup. Never open a
    // driver, unmute MAIN, or publish a second graph for the two inputs.
    int seedStartupMonoInputs(bool verifiedMicOneOnly=false) {
        if(!hasPristineStartupMixer()||!allOutputsDisarmed()||
           driverReadbackBlocked_||!attached_||!directFence_.permitted()||
           independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
           handoff_.busy()||diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)
            return 0;
        return dryRoutingLab_.seedStartupMonoInputs(verifiedMicOneOnly);
    }
    // A single explicit user Play gesture prepares the previously verified
    // MAIN and creates its owned virtual MUSIC channel if absent. No manual
    // PATCH, MONITOR or ARM control is part of the ordinary user workflow.
    using SoundPadRuntime=armix::soundpad::SoundPadRuntime;
    static constexpr std::uint64_t soundPadDeckId=2;
    // CONTROL only: native browser host owns process launch and mapping.
    armix::browser::BrowserEngineIngress& browserInput() noexcept {return browserIngress_;}
    armix::mixer::ChannelId browserInputChannel() const noexcept {
        return dryRoutingLab_.nativePlayerSource(armix::browser::sourceId);
    }
    juce::String verifiedBrowserChannelName(armix::mixer::ChannelId id,std::uint64_t epoch,
                                            std::uint64_t revision) const {
        return dryRoutingLab_.verifiedNativeMediaChannelName(armix::browser::sourceId,id,epoch,revision);
    }
    // Shared media first-sound admission: same verified MAIN, no device reopen.
    // Actual automatic MAIN activation stays in the existing host coordinator.
    bool smartMediaRouteReadbackReady() {
        const auto ep=dryRoutingLab_.epoch(),rev=dryRoutingLab_.renderedNativeRevision();
        return rev&&dormantAdditionReady(ep,rev)&&verifiedMainPlaybackObserved()&&
            !masterMute_.load(std::memory_order_acquire)&&liveOutputArmFault(false).isEmpty();
    }
    LiveDryRoutingLab::NativeBusResult prepareSmartMediaRoute(std::uint64_t deck) {
        LiveDryRoutingLab::NativeBusResult rejected;rejected.error="MEDIA_ROUTE_NOT_READY";
        const bool browserSource=deck==armix::browser::sourceId;
        if(deck<1||deck>3||driverReadbackBlocked_||!attached_||!directFence_.permitted()||
           independent_.active()||(!browserSource&&masterMute_.load(std::memory_order_acquire))||
           routeReconfiguring_.load(std::memory_order_acquire)||handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)
            return rejected;
        // Browser can be the first source too. Admit the existing silent
        // graph here, before the native revision gate, not in Player alone.
        // This does not select a device, patch a mic, or arm any output.
        if(!dryRoutingLab_.channelIdPhysicalPcmActive()){
            // JUCE 8 AudioIODevice readback methods are non-const. This is
            // the existing CONTROL-thread device owner; do not const_cast.
            auto* device=deviceManager_.getCurrentAudioDevice();
            if(!device||!device->isOpen()||!allOutputsDisarmed()||!dryRoutingLab_.ready()||
               device->getActiveOutputChannels().countNumberOfSetBits()<2)
                return rejected;
            const int frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
            if(!dryRoutingLab_.admitChannelIdFromAcceptedM4(
                graphOwned_->count,frames,allOutputsDisarmed(),currentOriginalCh1Lease(),
                /*admitSilentUnpatched=*/true))
                return rejected;
        }
        const auto ep=dryRoutingLab_.epoch(),rev=dryRoutingLab_.renderedNativeRevision();
        const auto disarmed=allOutputsDisarmed();
        // Browser input assignment is not hardware output authorization.
        // Keep observed hardware for a live join; a disarmed Browser join
        // can use the accepted graph without passing the MAIN arm policy.
        if(!rev||!dormantAdditionReady(ep,rev)||
           ((!browserSource||!disarmed)&&!verifiedMainPlaybackObserved())||
           (!browserSource&&liveOutputArmFault(false).isNotEmpty()))return rejected;
        const auto ticket=secondaryOutput_.captureProducerTicket();
        const auto valid=[this,ep,rev,disarmed,ticket]{
            return dormantAdditionReady(ep,rev)&&disarmed==allOutputsDisarmed()&&
                ticket==secondaryOutput_.captureProducerTicket()&&!driverReadbackBlocked_;
        };
        return dryRoutingLab_.ensureSmartMediaSource(deck,disarmed,valid);
    }
    // CONTROL only: capture is an explicit, separately owned source.
    armix::device::ApplicationPcmIngress& applicationInput() noexcept {return applicationIngress_;}
    auto applicationRestoreLease(armix::mixer::ChannelId id) const noexcept {
        return dryRoutingLab_.applicationRestoreLease(id);
    }
    armix::mixer::ChannelId applicationInputChannel() const noexcept {
        return dryRoutingLab_.nativePlayerSource(armix::device::applicationSourceId);
    }
    // CONTROL only. Steady-state pad hits never open/arm a device or alter routing.
    bool soundPadCanTrigger() const noexcept {
        return attached_ && soundPadRate()>0 && !independent_.active() && directFence_.permitted() &&
            dryRoutingLab_.channelIdPhysicalPcmActive() &&
            dryRoutingLab_.nativePlayerSource(soundPadDeckId).value!=0 &&
            !allOutputsDisarmed() &&
            !routeReconfiguring_.load(std::memory_order_acquire) &&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal;
    }
    // Explicit first-use route creation on CONTROL. Existing assignments are never
    // overwritten, and output authorization remains with the existing mixer.
    juce::String prepareSoundPadRoute() {
        if(soundPadCanTrigger())return {};
        if(!attached_||soundPadRate()<=0||independent_.active()||!directFence_.permitted()||
           !isMonitorEnabled()||masterMute_.load(std::memory_order_acquire)||
           routeReconfiguring_.load(std::memory_order_acquire)||handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)
            return "SoundPad requires an already active verified MAIN";
        if(!dryRoutingLab_.channelIdPhysicalPcmActive()||liveOutputArmFault(false).isNotEmpty())
            return "Native MAIN routing is not ready";
        if(dryRoutingLab_.nativePlayerSource(soundPadDeckId).value)return "Check SoundPad routing";
        // Same trusted internal-source publication as the existing Music
        // Player; the physical MAIN and MON/STREAM bindings are unchanged.
        // Do not use the physical-input edit gate, which rejects armed STREAM.
        const auto result=prepareSmartMediaRoute(soundPadDeckId);
        if(!result.accepted)return juce::String(result.error?result.error:"SoundPad route rejected");
        return soundPadCanTrigger()?juce::String{}:juce::String("SoundPad route not ready; retry");
    }
    auto soundPadFaderState()const noexcept{
        return dryRoutingLab_.soundPadFaderState(pflOutputAllowed(),pflSecondaryTicket());
    }
    bool setSoundPadFader(std::uint64_t id,std::uint64_t ep,std::uint64_t rev,float db)noexcept {
        const auto s=soundPadFaderState();
        if(!id||id!=s.channel||ep!=s.deviceEpoch||rev!=s.graphRevision||
           !std::isfinite(db)||db< -60.f||db>10.f)return false;
        return setNativeInputMix(ep,rev,armix::mixer::ChannelId{id},db<=-60.f?0.f:std::pow(10.f,db/20.f),s.pan);
    }
    int soundPadRate() const noexcept {return soundPadRate_.load(std::memory_order_acquire);}
    std::uint64_t soundPadEpoch() const noexcept {return soundPad_.epoch();}
    std::uint64_t soundPadGeneration(std::size_t pad) const noexcept {return soundPad_.generation(pad);}
    bool soundPadStatus(SoundPadRuntime::Status& s) const noexcept {return soundPad_.status(s);}
    SoundPadRuntime::Receipt soundPadAssign(std::size_t pad,SoundPadRuntime::Clip& clip,std::uint64_t ep,int rate) {
        if(rate<=0||rate!=soundPadRate()||ep!=soundPadEpoch())return {SoundPadRuntime::Result::stale};
        return soundPad_.assign(pad,clip,ep);
    }
    SoundPadRuntime::Receipt soundPadAssign(std::size_t pad,SoundPadRuntime::ValidatedClip& clip,std::uint64_t ep,int rate) {
        if(rate<=0||rate!=soundPadRate()||ep!=soundPadEpoch())return {SoundPadRuntime::Result::stale};
        return soundPad_.assign(pad,clip,ep);
    }
    SoundPadRuntime::Receipt soundPadTrigger(std::size_t pad,std::uint64_t generation,float gain,bool loop=false,
            armix::soundpad::PlaybackStyle style=armix::soundpad::PlaybackStyle::replay) noexcept {
        if(!soundPadCanTrigger())return {SoundPadRuntime::Result::stale};
        return soundPad_.trigger(pad,generation,gain,loop,style);
    }
    SoundPadRuntime::Receipt soundPadClear(std::size_t pad) noexcept {return soundPad_.clear(pad);}
    SoundPadRuntime::Receipt soundPadSetGain(std::size_t pad,float gain) noexcept {return soundPad_.setGain(pad,gain);}
    SoundPadRuntime::Receipt soundPadStop(std::size_t pad) noexcept {return soundPad_.stop(pad);}
    void soundPadStopAll() noexcept {soundPad_.stopAll();}
    void soundPadInvalidateBank() noexcept {soundPad_.invalidate();} // SoundPad only, not device/graph epoch
    void soundPadCollect() noexcept {soundPad_.collect();}
    bool soundPadPreparationBudget(std::uint64_t ep,std::size_t& bytes) noexcept {
        return soundPad_.preparationBudget(ep,bytes);
    }
    juce::String loadPlayerMusic(const juce::File& file,
                                 double cueIn=0.,double cueOut=0.) {
        if(!file.existsAsFile())return "Music file is missing";
        if(!file.hasFileExtension("wav;aiff;aif;mp3;flac;ogg"))
            return "Choose a supported music file (WAV, MP3, FLAC, AIFF, OGG)";
        if(independent_.active() || !attached_ || !directFence_.permitted() ||
           // The secondary STREAM consumer may copy the same already-verified
           // native MAIN PCM. PLAYER A never selects/opens its hardware.
           routeReconfiguring_.load(std::memory_order_acquire) ||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal ||
           handoff_.busy() || fxMovePhase_.load(std::memory_order_acquire)!=0 ||
           masterMute_.load(std::memory_order_acquire))
            return "Choose a verified MAIN output; the music and mixer are preserved";
        // Reuse the existing accepted assignment, or allocate a free stereo
        // input on the verified graph. No user PATCH prerequisite.
        const auto result=prepareSmartMediaRoute(1);
        if(!result.accepted) {
            return result.error&&result.error[0]?
                juce::String(result.error):juce::String("Unable to prepare MUSIC route");
        }
        playerChannelId_=result.created;
        playerFile_=file;
        playerPendingFile_= juce::File{};
        playerBoundEpoch_=dryRoutingLab_.epoch();
        if(!playerDeck_.setCueRange(cueIn,cueOut))
            return "Invalid song IN/OUT markers";
        playerCueIn_=cueIn;playerCueOut_=cueOut;
        playerDeck_.load(file,true); // async worker; real PLAYING only after PCM
        // The host requests automatic MAIN through its existing coordinator.
        // Never clear the global output hold from a decoder/source transaction.
        return {};
    }
    juce::String playerPlay() {
        // An explicit Play after hardware restart automatically rebinds
        // the user-selected song to the newly VERIFIED device epoch.
        // Device reopen by itself never starts music or unmutes a port.
        if((playerBoundEpoch_!=dryRoutingLab_.epoch() ||
            dryRoutingLab_.nativePlayerSource()!=playerChannelId_) &&
           playerFile_!=juce::File{})
            return loadPlayerMusic(playerFile_,playerCueIn_,playerCueOut_);
        if(!playerChannelId_.value || !directFence_.permitted() ||
           !dryRoutingLab_.channelIdPhysicalPcmActive() ||
           masterMute_.load(std::memory_order_acquire) ||
           liveOutputArmFault(false).isNotEmpty())
            return "Choose a verified MAIN output; player remains ready";
        playerDeck_.play();
        return {};
    }
    bool setPlayerPitchTempo(int semitones,int percent) noexcept {
        // A per-song operator intent. No sample-rate/device reconfiguration:
        // the decoder worker consumes more/fewer backing-track PCM frames.
        return playerDeck_.setPitchTempo(semitones,percent);
    }
    // Preloading never touches the native graph or opens another physical
    // output. Both decoded sources ultimately share PLAYER A ChannelId.
    bool preloadPlayerMusic(const juce::File& file,int key,int tempo,
                            double cueIn=0.,double cueOut=0.) {
        // A queued repeat of CURRENT is legitimate: the inactive decoder
        // must preload a second instance without stopping current PCM.
        if(playerFile_==juce::File{} ||
           playerBoundEpoch_!=dryRoutingLab_.epoch() ||
           !directFence_.permitted() ||
           !dryRoutingLab_.channelIdPhysicalPcmActive())
            return false;
        return playerDeck_.preload(file,key,tempo,cueIn,cueOut);
    }
    bool queuePlayerTransition(const juce::File& file,int key,int tempo,
                               int fadeMilliseconds=180,
                               double cueIn=0.,double cueOut=0.) {
        if(playerFile_==juce::File{} || !file.existsAsFile() ||
           !file.hasFileExtension("wav;mp3;flac;aif;aiff;ogg") ||
           playerBoundEpoch_!=dryRoutingLab_.epoch() ||
           !directFence_.permitted() ||
           !dryRoutingLab_.channelIdPhysicalPcmActive())
            return false;
        if(!playerDeck_.queueTransition(file,key,tempo,fadeMilliseconds,
                                        cueIn,cueOut))
            return false;
        playerPendingCueIn_=cueIn;playerPendingCueOut_=cueOut;
        playerPendingFile_=file;
        return true;
    }
    bool cancelPlayerPendingTransition() noexcept {
        if(!playerDeck_.cancelPendingTransition())return false;
        playerPendingFile_= juce::File{};
        return true;
    }
    bool playerTransitionFailed() const noexcept {
        return playerDeck_.transitionFailed();
    }
    bool servicePlayerTransition() {
        if(!playerDeck_.service()) {
            if(playerDeck_.transitionFailed() ||
               (!playerDeck_.transitionPending() &&
                !playerDeck_.transitionActive()))
                playerPendingFile_= juce::File{};
            return false;
        }
        if(playerPendingFile_!=juce::File{}) {
            playerFile_=playerPendingFile_;
            playerCueIn_=playerPendingCueIn_;
            playerCueOut_=playerPendingCueOut_;
        }
        playerPendingFile_= juce::File{};
        return true;
    }
    bool setPlayerCueRange(double in,double out) noexcept {
        if(!playerDeck_.setCueRange(in,out))return false;
        playerCueIn_=in;playerCueOut_=out;
        return true;
    }
    void playerPause() noexcept {playerDeck_.pause();}
    void playerStop() noexcept {
        playerPendingFile_= juce::File{};
        playerDeck_.stop();
    }
    bool playerSeekSeconds(double seconds) noexcept {
        return playerFile_!=juce::File{} &&
               playerDeck_.seekSeconds(seconds);
    }
    void setPlayerVolume(double percent) noexcept { playerTrim_.setPercent(percent); }
    juce::var playerStatus() const {
        const auto status=playerDeck_.snapshot();
        const auto* state="EMPTY";
        using State=armix::player::NativePlayerDeck::State;
        switch(status.state) {
            case State::empty:state="EMPTY";break;
            case State::loading:state="PREPARING";break;
            case State::ready:state="READY";break;
            case State::playing:state="PLAYING";break;
            case State::paused:state="PAUSED";break;
            case State::stopped:state="STOPPED";break;
            case State::ended:state="ENDED";break;
            case State::error:state="ERROR";break;
        }
        auto data=std::make_unique<juce::DynamicObject>();
        data->setProperty("state",state);
        data->setProperty("volumePercent",playerTrim_.percent());
        data->setProperty("transitionPending",playerDeck_.transitionPending());
        data->setProperty("crossfading",playerDeck_.transitionActive());
        data->setProperty("title",status.title);
        data->setProperty("error",status.error);
        // Operator seek/IN/OUT always use the ORIGINAL media clock.
        // Output-frame counters (separately retained on the deck) control
        // physical end-of-stream and stretch/tempo latency accounting.
        data->setProperty("currentSeconds",status.deviceRate>0?
            static_cast<double>(status.mediaPlayed)/status.deviceRate:0.0);
        data->setProperty("durationSeconds",status.deviceRate>0?
            static_cast<double>(status.mediaDuration)/status.deviceRate:0.0);
        data->setProperty("underrunFrames",juce::String(
            static_cast<juce::int64>(status.underruns)));
        data->setProperty("keySemitones",status.keySemitones);
        data->setProperty("tempoPercent",status.tempoPercent);
        data->setProperty("requestedKey",status.requestedKey);
        data->setProperty("requestedTempo",status.requestedTempo);
        data->setProperty("processingChangePending",
                          status.processingChangePending);
        // A bounded 256-bin atomic snapshot, not a second audio decode.
        juce::Array<juce::var> waveform;
        waveform.ensureStorageAllocated(
            static_cast<int>(armix::player::PlayerWaveformIndex::bins));
        for(const auto sample:status.waveform)
            waveform.add(static_cast<int>(sample));
        data->setProperty("waveform",juce::var(waveform));
        data->setProperty("generation",juce::String(
            static_cast<juce::int64>(status.generation)));
        data->setProperty("channelId",juce::String(
            static_cast<juce::int64>(playerChannelId_.value)));
        const bool physicalReady=directFence_.permitted() &&
            !isOutputMuted() && !masterMute_.load(std::memory_order_acquire);
        data->setProperty("outputReady",physicalReady);
        data->setProperty("routeAudible",
            physicalReady && dryRoutingLab_.playerDeckHasMainPath());
        return juce::var(data.release());
    }

    std::uint64_t dryRoutingLabEpoch() const noexcept {return dryRoutingLab_.epoch();}
    std::uint64_t dryRoutingLabRevision() const noexcept {return dryRoutingLab_.revision();}
    std::uint64_t outputArmRevision() const noexcept {return dryRoutingLab_.controlRevision();}
    armix::session::CheckpointStamp sessionCheckpointStamp() const noexcept {
        return {dryRoutingLab_.epoch(),dryRoutingLab_.controlRevision(),
            dryRoutingLab_.sessionLiveControlRevision(),dryRoutingLab_.logicalInputRevision(),
            dryRoutingLab_.logicalOutputRevision(),masterGain_.load(std::memory_order_relaxed),
            masterMute_.load(std::memory_order_relaxed),masterMono_.load(std::memory_order_relaxed),
            wantsMainContinuation(),dryRoutingLab_.dlmsDesignRevision(),extWasapiIntentRevision_};
    }
    // Keep vendor parameter notifications out of routing/remote/restore
    // transaction stamps. Only the regular full checkpoint debounce uses this.
    armix::session::CheckpointStamp automaticSessionCheckpointStamp() const noexcept {
        auto stamp=sessionCheckpointStamp();
        stamp.opaqueFxRevision=runtimeStateCheckpointRevision_;
        return stamp;
    }
    bool setNativeAuxOutputLimiter(std::uint64_t ep,std::uint64_t rev,armix::mixer::ChannelId id,bool enabled) noexcept {
        return dryRoutingLab_.setNativeAuxOutputLimiter(ep,rev,id,enabled);
    }
    bool nativeTopologyMatches(std::uint64_t ep,std::uint64_t rev) const noexcept {
        return dryRoutingLab_.nativeTopologyMatches(ep,rev);
    }
    bool nativeTopologyMatches(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster) const noexcept {
        return dryRoutingLab_.nativeTopologyMatches(ep,rev,roster);
    }
    // One native ChannelId bus transaction on the installed DIRECT device.
    // The GUI only obtains accepted state after successful native publisher
    // commit; no speculative UI role or second audio engine.
    // An unchanged scheduled graph needs neither physical mute nor an
    // ASRC reset. The native publisher proves the old PCM histories first.
    bool dormantAdditionReady(std::uint64_t ep,std::uint64_t rev) const noexcept {
        return attached_&&directFence_.permitted()&&!independent_.active()&&
            dryRoutingLab_.nativeTopologyMatches(ep,rev)&&
            !dryRoutingLab_.nativeBusPatchAwaitingCallback()&&
            !routeReconfiguring_.load(std::memory_order_acquire)&&
            !topologyPublicationMute_.load(std::memory_order_acquire)&&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal&&
            !handoff_.busy()&&fxMovePhase_.load(std::memory_order_acquire)==0;
    }
    bool nativeStripDormant(std::uint64_t ep,std::uint64_t rev,armix::mixer::ChannelId id) const noexcept {
        return dormantAdditionReady(ep,rev)&&dryRoutingLab_.nativeStripDormant(ep,rev,id);
    }
    LiveDryRoutingLab::NativeBusResult editNativeBus(
           std::uint64_t epoch,std::uint64_t pcmRevision,
           std::uint64_t rosterRevision,
           armix::mixer::ChannelRole role,
           std::span<const armix::mixer::ChannelId> selected,
           const std::string& name,float gain,
           armix::mixer::ChannelId remove={},bool connectMain=true,bool silentAddition=false,bool silentRemoval=false,
           const std::function<bool()>& lateSecondaryGate={}) {
        LiveDryRoutingLab::NativeBusResult rejected;
        rejected.error="NATIVE_BUS_DEVICE_UNAVAILABLE";
        if(silentRemoval&&!allOutputsDisarmed()){
            if(silentAddition||!remove.value||role!=armix::mixer::ChannelRole::group||!selected.empty()||
               !nativeStripDormant(epoch,pcmRevision,remove))return rejected;
            return dryRoutingLab_.editNativeBus(epoch,pcmRevision,rosterRevision,role,
                selected,name,gain,remove,false,{},connectMain,{},false,
                [&]{return nativeStripDormant(epoch,pcmRevision,remove);},true);
        }
        if(silentAddition&&!allOutputsDisarmed()){
            if(remove.value||role!=armix::mixer::ChannelRole::group||!selected.empty()||
               !dormantAdditionReady(epoch,pcmRevision))return rejected;
            return dryRoutingLab_.editNativeBus(epoch,pcmRevision,rosterRevision,role,
                selected,name,gain,{},false,{},connectMain,{},true,
                [&]{return dormantAdditionReady(epoch,pcmRevision);});
        }
        if(independent_.active() || !attached_ || (secondaryOutput_.armed()&&!lateSecondaryGate) ||
           !directFence_.permitted() ||
           routeReconfiguring_.load(std::memory_order_acquire) ||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal ||
           handoff_.busy() || fxMovePhase_.load(std::memory_order_acquire)!=0)
            return rejected;
        const bool wasMonitoring=isMonitorEnabled();
        bool publishing=false;
        try {
            armix::mixer::DynamicChannelFxLeaseBank::Lease wetReturn;
            if(!remove.value&&role==armix::mixer::ChannelRole::fxReturn){
                auto* device=deviceManager_.getCurrentAudioDevice();
                if(!device||!selected.empty()||!connectMain)return rejected;
                const auto rate=device->getCurrentSampleRate();
                const int frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
                auto processor=armix::builtin_fx::prepareNativeVocalReverbReturn(rate,frames,nullptr,0);
                if(!processor||deviceManager_.getCurrentAudioDevice()!=device||
                   epoch!=dryRoutingLab_.epoch()||device->getCurrentSampleRate()!=rate||
                   juce::jmax(32,device->getCurrentBufferSizeSamples())!=frames){
                    rejected.error="NATIVE_WET_RETURN_PREPARE_REJECTED";return rejected;
                }
                wetReturn=std::make_shared<armix::mixer::LiveChannelFxGraph::FxInstance>(
                    std::move(processor),armix::builtin_fx::VocalReverbProcessor::wetReturnIdentity,
                    "Reverb-Sis Return",LiveDryRoutingLab::Block::hardFrameLimit);
            }
            const auto result=dryRoutingLab_.editNativeBus(
                epoch,pcmRevision,rosterRevision,role,selected,
                name,gain,remove,true,[&] {
                    if(!nativeTopologyMatches(epoch,pcmRevision)||
                       (lateSecondaryGate&&(!dormantAdditionReady(epoch,pcmRevision)||!lateSecondaryGate()))||
                       secondaryOutput_.armed())return false;
                    publishing=true;
                    // The old graph and secondary endpoint remain active
                    // until the prepared candidate reaches publication.
                    if(wasMonitoring)topologyPublicationMute_.store(
                        true,std::memory_order_release);
                    return true;
                },connectMain,std::move(wetReturn));
            if(publishing) {
                if(wasMonitoring &&
                   !armix::mixer::NativeTopologyEditSafety::mayRestoreMonitor(
                       wasMonitoring,epoch==dryRoutingLab_.epoch(),
                       liveOutputArmFault(false).isEmpty(),
                       secondaryOutput_.armed()))
                    setOutputMuted(true);
                topologyPublicationMute_.store(false,std::memory_order_release);
            }
            return result;
        } catch(...) {
            if(publishing) {
                setOutputMuted(true);
                topologyPublicationMute_.store(false,std::memory_order_release);
            }
            rejected.error="NATIVE_BUS_PUBLICATION_EXCEPTION";
            return rejected;
        }
    }
    // Prefer a proved channel-local BUS/FX retirement. Exclusive primary
    // reroutes or changed PDC must fail the native proof before any fade.
    LiveDryRoutingLab::NativeBusResult removeNativeBusLive(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelRole role,armix::mixer::ChannelId id,
            armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous) {
        using armix::mixer::RetirementCommitMode;
        if(allOutputsDisarmed()&&!wantsMainContinuation()&&retirementMode!=RetirementCommitMode::resume)
            return editNativeBus(ep,rev,roster,role,{},"",1.f,id);
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="NATIVE_BUS_DEVICE_UNAVAILABLE";
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto ticket=secondaryOutput_.captureProducerTicket();
        const auto valid=[this,device,ticket,ep,rev]{
            return device&&deviceManager_.getCurrentAudioDevice()==device&&device->isOpen()&&
                dormantAdditionReady(ep,rev)&&secondaryOutput_.captureProducerTicket()==ticket&&
                (!allOutputsDisarmed()||wantsMainContinuation());
        };
        if(!valid())return fail;
        try{
            const auto rate=device->getCurrentSampleRate();
            if(!std::isfinite(rate)||rate<8000.||rate>384000.)return fail;
            return dryRoutingLab_.editNativeBus(ep,rev,roster,role,{},"",1.f,id,
                false,{},true,{},false,valid,false,static_cast<int>(std::ceil(rate*.008)),retirementMode);
        }catch(...){
            fail.error="NATIVE_BUS_PUBLICATION_EXCEPTION";return fail;
        }
    }
    // Processing M/ST is an accepted ChannelId PCM topology transaction.
    // The host gates physical output only at publication, then preserves
    // the operator's original MONITOR decision on the same verified device.
    LiveDryRoutingLab::NativeBusResult editNativeProcessingFormat(
            std::uint64_t epoch,std::uint64_t pcmRevision,
            std::uint64_t rosterRevision,armix::mixer::ChannelId id,
            armix::mixer::ProcessingFormat format) {
        LiveDryRoutingLab::NativeBusResult rejected{};
        rejected.error="NATIVE_PROCESSING_DEVICE_UNAVAILABLE";
        if(independent_.active()||!attached_||secondaryOutput_.armed()||
           !directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal||
           handoff_.busy()||fxMovePhase_.load(std::memory_order_acquire)!=0)
            return rejected;
        const bool wasMonitoring=isMonitorEnabled();
        bool publishing=false;
        try {
            const auto result=dryRoutingLab_.editNativeProcessingFormat(
                epoch,pcmRevision,rosterRevision,id,format,true,[&] {
                    publishing=true;
                    if(wasMonitoring)topologyPublicationMute_.store(
                        true,std::memory_order_release);
                    return true;
                });
            if(publishing) {
                if(wasMonitoring &&
                   !armix::mixer::NativeTopologyEditSafety::mayRestoreMonitor(
                       wasMonitoring,epoch==dryRoutingLab_.epoch(),
                       liveOutputArmFault(false).isEmpty(),
                       secondaryOutput_.armed()))
                    setOutputMuted(true);
                topologyPublicationMute_.store(false,std::memory_order_release);
            }
            return result;
        } catch(...) {
            if(publishing) {
                setOutputMuted(true);
                topologyPublicationMute_.store(false,std::memory_order_release);
            }
            rejected.error="NATIVE_PROCESSING_PUBLICATION_EXCEPTION";
            return rejected;
        }
    }
    // Native built-in EQ travels through EXACTLY the same ordered FxInstance
    // lease, ChannelId graph revision, bypass envelope, and PDC as VST3.
    // It is not the legacy fixed pre-VST EQ bank.
    LiveDryRoutingLab::NativeBusResult installNativeBuiltInFx(
            const armix::builtin_fx::NativeBuiltInFx& fx,
            std::uint64_t ep,std::uint64_t pcmRevision,
            std::uint64_t rosterRevision,armix::mixer::ChannelId id,
            std::span<const unsigned char> authoredState={}) {
        LiveDryRoutingLab::NativeBusResult fail{};
        fail.error=fx.hostUnavailable;
        auto* device=deviceManager_.getCurrentAudioDevice();
        // STREAM only consumes the accepted post-FX MAIN PCM. It does not
        // own a graph or a hardware patch; do not block same-device inserts.
        // The publisher still fences independent monitor policy and stale revisions.
        if(independent_.active()||!attached_||!device||
           !directFence_.permitted()||
           handoff_.busy()||fxMovePhase_.load(std::memory_order_acquire)!=0||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return fail;
        if(ep!=dryRoutingLab_.epoch()){
            fail.error=fx.deviceChanged;return fail;
        }
        const auto rate=device->getCurrentSampleRate();
        const int frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
        if(!(rate>=fx.minimumLiveRate && rate<=fx.maximumLiveRate)||
           frames>LiveDryRoutingLab::Block::hardFrameLimit) {
            fail.error=fx.unsupportedFormat;return fail;
        }
        try {
            auto processor=fx.prepare(rate,frames,authoredState.empty()?nullptr:authoredState.data(),
                                      static_cast<int>(authoredState.size()));
            if(!processor ||
               processor->getLatencySamples()>armix::dsp::StereoLatencyDelay::maximumSamples) {
                fail.error=fx.prepareRejected;return fail;
            }
            auto lease=std::make_shared<armix::mixer::LiveChannelFxGraph::FxInstance>(
                std::move(processor),juce::String(fx.id),fx.name,
                LiveDryRoutingLab::Block::hardFrameLimit);
            return dryRoutingLab_.attachNativeInsert(ep,pcmRevision,rosterRevision,id,
                fx.id,std::move(lease),true,allOutputsDisarmed());
        } catch(...) {
            fail.error=fx.prepareException;return fail;
        }
    }

    bool selectNativeMusicTempoSource(std::uint64_t epoch,std::uint64_t revision,
            armix::mixer::ChannelId musicChannel) noexcept {
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||independent_.active()||!attached_||!directFence_.permitted())
            return false;
        return dryRoutingLab_.selectMusicTempoSource(epoch,revision,
                    musicChannel,device->getCurrentSampleRate());
    }
    armix::mixer::NativeMusicTempoMonitor::State pollNativeMusicTempo() noexcept {
        return dryRoutingLab_.pollMusicTempo();
    }
    // CONTROL-only status over retained owners; never scan from audio.
    bool hasRuntimeFxFault() const noexcept {
        if(graphOwned_)for(int i=0;i<graphOwned_->count;++i)
            if(graphOwned_->slots[i].processFaulted())return true;
        return dryRoutingLab_.hasRuntimeFxFault();
    }
    template<class Callback>
    void forEachNativeProcessor(Callback&& visit) const {
        dryRoutingLab_.forEachNativeProcessor(std::forward<Callback>(visit));
    }

#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
    // Windows vendor DSP must stay out of the primary audio callback.
    static constexpr bool runtimeVst3IsolationRequired() noexcept {return true;}
    struct PendingQualifiedRuntimeInsert final {
        std::uint64_t epoch=0,revision=0,roster=0,outputRevision=0;
        armix::mixer::ChannelId target{};
        juce::String catalogId;
        juce::PluginDescription description;
        juce::File executable;
        double rate=0.;
        int frames=0;
        bool captureStarted=false;
        int m4Lane=-1,m4Slot=-1;
        LiveDryRoutingLab::FxSelection m4Selection{};
        std::chrono::steady_clock::time_point deadline;
        std::unique_ptr<armix::vst::RuntimeVst3Process> worker;
        ~PendingQualifiedRuntimeInsert(){if(worker)worker->retireWithoutWait();}
    };
    std::unique_ptr<PendingQualifiedRuntimeInsert> beginQualifiedRuntimeInsert(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,armix::mixer::ChannelId target,
            const juce::String& path,int uid,const juce::String& catalogId,
            const juce::String& expectedName,juce::String& error) {
        error="RUNTIME_VST3_STALE_TARGET";
        if(!runtimeVst3IsolationRequired()||!rackFileTargetAvailable(ep,rev,roster,target))return {};
        return startQualifiedRuntimeInsert(ep,rev,roster,target,path,uid,catalogId,expectedName,error);
    }
    bool qualifiedM4InsertAvailable(int lane,int slot,std::uint64_t ep,std::uint64_t rev,
            const LiveDryRoutingLab::FxSelection& selected) {
        return runtimeVst3IsolationRequired()&&!driverReadbackBlocked_&&!independent_.active()&&
            attached_&&directFence_.permitted()&&!handoff_.busy()&&
            !secondaryOutput_.armed()&&!savedDirectSetup_&&!savedLiveSetup_&&
            fxMovePhase_.load(std::memory_order_acquire)==0&&
            !routeReconfiguring_.load(std::memory_order_acquire)&&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal&&
            dryRoutingLab_.qualifiedM4InsertCurrent(lane,slot,ep,rev,selected);
    }
    std::unique_ptr<PendingQualifiedRuntimeInsert> beginQualifiedM4RuntimeInsert(
            int lane,int slot,std::uint64_t ep,std::uint64_t rev,
            const LiveDryRoutingLab::FxSelection& selected,juce::String& error) {
        error="RUNTIME_VST3_M4_STALE_OR_STREAM_ARMED";
        if(!qualifiedM4InsertAvailable(lane,slot,ep,rev,selected))return {};
        auto job=startQualifiedRuntimeInsert(ep,rev,0,{},selected.path,selected.uid,
            selected.id,selected.name,error);
        if(job){job->m4Lane=lane;job->m4Slot=slot;job->m4Selection=selected;}
        return job;
    }
    std::unique_ptr<PendingQualifiedRuntimeInsert> beginRuntimeLegacyInsert(
            const LiveDryRoutingLab::FxSelection& selected,juce::String& error) {
        if(const auto target=legacyPresetTarget())
            return beginQualifiedRuntimeInsert(target->epoch,target->revision,target->roster,
                target->channel,selected.path,selected.uid,selected.id,selected.name,error);
        const auto epoch=dryRoutingLab_.epoch(),revision=dryRoutingLab_.revision();
        const auto slot=dryRoutingLab_.m4AppendSlot(0,epoch,revision);
        return beginQualifiedM4RuntimeInsert(0,slot,epoch,revision,selected,error);
    }
    std::unique_ptr<PendingQualifiedRuntimeInsert> startQualifiedRuntimeInsert(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,armix::mixer::ChannelId target,
            const juce::String& path,int uid,const juce::String& catalogId,
            const juce::String& expectedName,juce::String& error) {
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||!device->isOpen())return {};
        try {
            // Existing isolated catalog scan supplies exact identity; no
            // synchronous scanning or in-process vendor DLL in this lane.
            auto description=armix::vst::DescriptionCache{}.find(path,uid,expectedName);
            if(!description){error="RUNTIME_VST3_SCAN_CACHE_REQUIRED";return {};}
            auto job=std::make_unique<PendingQualifiedRuntimeInsert>();
            job->epoch=ep;job->revision=rev;job->roster=roster;job->target=target;
            job->outputRevision=outputArmRevision();job->catalogId=catalogId;
            job->description=*description;job->rate=device->getCurrentSampleRate();
            job->frames=device->getCurrentBufferSizeSamples();
            job->executable=juce::File::getSpecialLocation(juce::File::currentExecutableFile);
            job->deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);
            job->worker=std::make_unique<armix::vst::RuntimeVst3Process>();
            if(!job->worker->start(job->executable,job->description,job->rate,job->frames)){
                error="RUNTIME_VST3_WORKER_LAUNCH_FAILED";return {};
            }
            error.clear();return job;
        }catch(...){error="RUNTIME_VST3_PREPARE_FAILED";return {};}
    }
    std::optional<LiveDryRoutingLab::NativeBusResult> pollQualifiedRuntimeInsert(
            PendingQualifiedRuntimeInsert& job,bool cancel) {
        using Process=armix::vst::RuntimeVst3Process;
        using Shared=armix::vst::RuntimeVst3Shared;
        using Proxy=armix::vst::RuntimeVst3GraphProcessor;
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="RUNTIME_VST3_STALE_TARGET";
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto current=[&]{
            return job.m4Lane>=0?
                qualifiedM4InsertAvailable(job.m4Lane,job.m4Slot,job.epoch,job.revision,job.m4Selection):
                rackFileTargetAvailable(job.epoch,job.revision,job.roster,job.target);
        };
        if(cancel||!current()||
           outputArmRevision()!=job.outputRevision||!device||
           device->getCurrentSampleRate()!=job.rate||device->getCurrentBufferSizeSamples()!=job.frames)
            return fail;
        fail.error="RUNTIME_VST3_WORKER_PREPARE_TIMEOUT";
        if(std::chrono::steady_clock::now()>=job.deadline)return fail;
        try {
            if(!job.worker->serviceStartup()){
                if(job.worker->startupFailed())return fail;
                return std::nullopt;
            }
            if(!job.worker->serviceMessageHealth())return fail;
            if(!job.captureStarted){
                if(!job.worker->beginControl(Shared::captureState))return fail;
                job.captureStarted=true;return std::nullopt;
            }
            auto receipt=job.worker->pollControl();
            if(receipt.result==Process::ControlResult::pending)return std::nullopt;
            fail.error="RUNTIME_VST3_INITIAL_STATE_REJECTED";
            if(!job.worker->initialStateReceiptCurrent(receipt))return fail;
            auto proxy=Proxy::create(job.executable,job.description,job.rate,job.frames,
                receipt.state,std::move(job.worker),Proxy::Host::Fallback::silence);
            if(!proxy)return fail;
            if(job.m4Lane>=0?job.m4Lane<LiveDryRoutingLab::count:
                            dryRoutingLab_.isSerialInsertTarget(job.target))
                proxy->prepareSerialFaultFallback();
            auto lease=std::make_shared<armix::mixer::LiveChannelFxGraph::FxInstance>(
                std::move(proxy),job.catalogId,job.description.name,LiveDryRoutingLab::Block::hardFrameLimit);
            if(job.m4Lane>=0){
                // Stage all DSP/PDC first. The old M4 callback remains
                // selected until the one native publisher accepts the graph.
                // A brief publication gate is not an operator STOP.
                const bool wasMonitoring=isMonitorEnabled();
                const auto beforePublish=[&]{
                    if(!current()||outputArmRevision()!=job.outputRevision)return false;
                    if(wasMonitoring)topologyPublicationMute_.store(true,std::memory_order_release);
                    return true;
                };
                auto result=dryRoutingLab_.commitQualifiedM4Insert(job.m4Lane,job.m4Slot,
                    job.epoch,job.revision,job.m4Selection,std::move(lease),
                    graphOwned_->count,juce::jmax(32,job.frames),currentOriginalCh1Lease(),beforePublish);
                if(wasMonitoring&&(job.epoch!=dryRoutingLab_.epoch()||
                   !directFence_.permitted()||secondaryOutput_.armed()))
                    setOutputMuted(true);
                topologyPublicationMute_.store(false,std::memory_order_release);
                return result;
            }
            return dryRoutingLab_.attachNativeInsert(job.epoch,job.revision,job.roster,
                job.target,job.catalogId,std::move(lease),true,allOutputsDisarmed());
        }catch(...){fail.error="RUNTIME_VST3_GRAPH_ADMISSION_FAILED";return fail;}
    }
    void serviceQualifiedRuntimeProcessors(bool superviseRetained=false) {
        bool latencyPending=false,stateChanged=false;
        const bool detached=superviseRetained&&retainedCaptureAllowed();
        dryRoutingLab_.forEachNativeProcessor([&](armix::mixer::ChannelId,juce::AudioProcessor* processor){
            if(auto* isolated=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(processor))
                try{
                    isolated->serviceRecovery();
                    latencyPending|=isolated->latencyReplacementRequired();
                    stateChanged|=isolated->consumeSessionCheckpointChange();
                }catch(...){/* retain bounded fallback */}
        },detached);
        if(stateChanged)++runtimeStateCheckpointRevision_;
        // Same-PDC recovery is mailbox-only. A changed-PDC candidate
        // retimes the same direct ChannelId graph without forcing STOP.
        // Unqualified input maps/ongoing retirement defer in the publisher.
        if(latencyPending&&!hasRetainedNativeSession()&&
           !independent_.active()&&attached_&&
           directFence_.permitted()&&!handoff_.busy()&&fxMovePhase_.load(std::memory_order_acquire)==0&&
           !routeReconfiguring_.load(std::memory_order_acquire)&&
           diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal)
            (void)dryRoutingLab_.serviceRuntimeLatencyReplacement(allOutputsDisarmed()&&!wantsMainContinuation());
    }
    // Poll all accepted isolated owners before taking any output/render
    // capture gate. A partially ready rack never starts a muted transaction.
    juce::String prepareQualifiedRuntimeStateCapture(bool shutdownDrain) {
        if(!runtimeVst3IsolationRequired())return {};
        using Proxy=armix::vst::RuntimeVst3GraphProcessor;
        bool pending=false,rejected=false;
        forEachNativeProcessor([&](armix::mixer::ChannelId,juce::AudioProcessor* processor){
            if(auto* isolated=dynamic_cast<Proxy*>(processor)){
                try {
                    // The regular CONTROL timer is already stopped in the
                    // destructor. Service the separate worker's editor-close
                    // and capture receipts, NOT a nested JUCE event loop.
                    const auto result=shutdownDrain?isolated->serviceShutdownStateCapture():
                        isolated->requestFreshState();
                    pending|=result==Proxy::FreshState::pending;
                    rejected|=result==Proxy::FreshState::rejected;
                }catch(...){rejected=true;}
            }
        });
        if(rejected)return "Isolated VST3 state unavailable; existing mixer and audio unchanged";
        return pending?juce::String("RUNTIME_VST3_STATE_PENDING"):juce::String{};
    }
    juce::String prepareQualifiedRuntimeStateCapture() {
        return prepareQualifiedRuntimeStateCapture(false);
    }
    // Graceful exit only: outputs are already disarmed, but the separate
    // VST3 process still owns its UI/control mailbox. Do not destroy it
    // until the last request has returned or the single global budget ends.
    juce::String completeQualifiedRuntimeStateCaptureAtShutdown() {
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        do {
            auto result=prepareQualifiedRuntimeStateCapture(true);
            if(result!="RUNTIME_VST3_STATE_PENDING")return result;
            juce::Thread::sleep(5);
        }while(std::chrono::steady_clock::now()<deadline);
        return "Isolated VST3 shutdown state timed out; last verified mixer preserved";
    }
    juce::String prepareQualifiedRuntimeRackStateCapture(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,armix::mixer::ChannelId target,int slot,const juce::String& token) {
        if(!runtimeVst3IsolationRequired())return {};
        if(!rackFileTargetAvailable(ep,rev,roster,target))return "FX rack changed before state capture";
        using Proxy=armix::vst::RuntimeVst3GraphProcessor;
        bool pending=false,rejected=false;
        const bool selected=dryRoutingLab_.visitRackFileProcessors(ep,rev,roster,target,slot,token,
            [&](juce::AudioProcessor* processor){
                if(auto* isolated=dynamic_cast<Proxy*>(processor)){
                    const auto result=isolated->requestFreshState();
                    pending|=result==Proxy::FreshState::pending;
                    rejected|=result==Proxy::FreshState::rejected;
                }
            });
        if(!selected)return "FX rack or instance changed before state capture";
        if(rejected)return "Isolated rack state unavailable; existing rack and audio unchanged";
        return pending?juce::String("RUNTIME_VST3_STATE_PENDING"):juce::String{};
    }
    bool closeQualifiedRuntimeRackEditors(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,armix::mixer::ChannelId target) {
        return dryRoutingLab_.visitRackFileProcessors(ep,rev,roster,target,-1,{},
            [](juce::AudioProcessor* processor){
                if(auto* isolated=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(processor))
                    isolated->requestEditorClose();
            });
    }
    void closeQualifiedRuntimeEditors() noexcept {
        if(!runtimeVst3IsolationRequired())return;
        forEachNativeProcessor([](armix::mixer::ChannelId,juce::AudioProcessor* processor){
            if(auto* isolated=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(processor))
                isolated->requestEditorClose();
        });
    }
#endif

    // User-owned VST3 on a true dynamic ChannelId. Instantiation/scan/layout
    // work is CONTROL only; the callback receives an immutable fx lease.
    LiveDryRoutingLab::NativeBusResult installNativeVst3(
            std::uint64_t ep,std::uint64_t pcmRevision,
            std::uint64_t rosterRevision,armix::mixer::ChannelId id,
            const juce::String& path,int uid,const juce::String& catalogId,
            const juce::String& expectedName={}) {
        LiveDryRoutingLab::NativeBusResult fail{};
        fail.error="NATIVE_VST3_HOST_UNAVAILABLE";
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        if(runtimeVst3IsolationRequired()){
            fail.error="RUNTIME_VST3_WORKER_REQUIRED";return fail;
        }
#endif
        auto* device=deviceManager_.getCurrentAudioDevice();
        // STREAM only consumes the accepted post-FX MAIN PCM. It does not
        // own a graph or a hardware patch; do not block same-device inserts.
        // The publisher still fences independent monitor policy and stale revisions.
        if(independent_.active()||!attached_||!device||
           !directFence_.permitted()||
           handoff_.busy()||fxMovePhase_.load(std::memory_order_acquire)!=0||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return fail;
        if(ep!=dryRoutingLab_.epoch())
            {fail.error="NATIVE_VST3_DEVICE_CHANGED";return fail;}
        const auto rate=device->getCurrentSampleRate();
        const int frames=juce::jmax(32,device->getCurrentBufferSizeSamples());
        if(!(rate>0.)||frames>LiveDryRoutingLab::Block::hardFrameLimit)
            {fail.error="NATIVE_VST3_UNSUPPORTED_DEVICE_QUANTUM";return fail;}
        auto* fmt=formats_.getFormat(0);
        if(!fmt||!fmt->fileMightContainThisPluginType(path))
            {fail.error="NATIVE_VST3_MODULE_NOT_FOUND";return fail;}
        try {
            armix::startup::RuntimeVendorCrashJournal::Operation vendorGuard(
                armix::startup::RuntimeVendorCrashJournal::process(),path,"CHANNEL_ADD");
            if(!vendorGuard){fail.error="NATIVE_VST3_RECOVERY_JOURNAL_UNAVAILABLE";return fail;}
            const auto chosen=armix::vst::DescriptionCache::resolve(*fmt,path,uid,expectedName);
            if(!chosen){fail.error="NATIVE_VST3_IDENTITY_NOT_FOUND";return fail;}
            juce::String pluginError;
            auto instance=formats_.createPluginInstance(*chosen,rate,
                frames,pluginError);
            if(!instance){fail.error="NATIVE_VST3_CREATE_FAILED";return fail;}
            const auto layout=armix::vst::prepareStereoEffectLayout(*instance);
            if(layout.isNotEmpty()){
                fail.error="NATIVE_VST3_INCOMPATIBLE_STEREO_LAYOUT";return fail;
            }
            instance->prepareToPlay(rate,frames);
            if(instance->getLatencySamples()<0 ||
               instance->getLatencySamples()>armix::dsp::StereoLatencyDelay::maximumSamples) {
                fail.error="NATIVE_VST3_LATENCY_EXCEEDS_BUDGET";return fail;
            }
            auto lease=std::make_shared<
                armix::mixer::LiveChannelFxGraph::FxInstance>(
                std::move(instance),catalogId,chosen->name,
                LiveDryRoutingLab::Block::hardFrameLimit,juce::String{},
                chosen->pluginFormatName=="VST3"&&!chosen->isInstrument);
            return dryRoutingLab_.attachNativeInsert(ep,pcmRevision,
                rosterRevision,id,catalogId,std::move(lease),true,allOutputsDisarmed());
        } catch(...) {
            fail.error="NATIVE_VST3_VENDOR_PREPARE_FAILED";return fail;
        }
    }
    // Browsing and disk I/O do not grant permission to alter the audio graph.
    bool rackFileTargetAvailable(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target) {
        return !independent_.active()&&attached_&&directFence_.permitted()&&!handoff_.busy()&&
            fxMovePhase_.load(std::memory_order_acquire)==0&&
            !routeReconfiguring_.load(std::memory_order_acquire)&&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal&&
            dryRoutingLab_.rackFileTargetCurrent(ep,rev,roster,target);
    }
    bool rackFileAllowed(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target) {
        return (busPatchEnvelope_.ready()||(allOutputsDisarmed()&&!wantsMainContinuation()))&&
            rackFileTargetAvailable(ep,rev,roster,target);
    }
    bool rackSupportsLiveSnapshot(armix::mixer::ChannelId target,int slot) const noexcept {
        return dryRoutingLab_.rackSupportsLiveSnapshot(target,slot,true);
    }
    juce::String captureRackFile(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target,int slot,const juce::String& token,
            armix::storage::FxRackFile& rack) {
        const bool live=rackSupportsLiveSnapshot(target,slot);
        if(!rackFileTargetAvailable(ep,rev,roster,target)||(!live&&!rackFileAllowed(ep,rev,roster,target)))
            return "Device or rack changed before state capture";
        return dryRoutingLab_.captureRackFile(ep,rev,roster,target,slot,token,rack,live,true);
    }
    struct PreparedRackFile {
        juce::AudioIODevice* device=nullptr;
        double rate=0;
        int frames=0;
        std::vector<armix::mixer::LiveChannelFxGraph::InstanceLease> leases;
    };
    juce::String prepareRackFile(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target,const armix::storage::FxRackFile& rack,
            bool append,bool remove,PreparedRackFile& prepared,
            const armix::session::NativeMixerSessionFxRestore::ExternalFactory* external=nullptr) {
        if(!rackFileTargetAvailable(ep,rev,roster,target))return "Device or rack changed";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||!device->isOpen())return "Audio device unavailable";
        const double rate=device->getCurrentSampleRate();
        const int frames=device->getCurrentBufferSizeSamples();
        try{
            PreparedRackFile next{device,rate,frames,{}};
            if(!remove){
                if(rack.single!=append||rack.effects.size()>8||
                   (append&&rack.effects.size()!=1))return "Choose matching rack or single FX file";
                for(const auto& fx:rack.effects){
                    armix::session::StoredInsert insert;
                    insert.channel=target;insert.slot=next.leases.size();insert.bypass=fx.bypass;
                    insert.catalogId=fx.catalogId;insert.path=fx.path;insert.uid=fx.uid;insert.name=fx.name;
                    armix::shows::BinaryState state;
                    state.bytes=fx.binary;state.sha256=juce::SHA256(state.bytes).toHexString();
                    insert.sha256=state.sha256;
                    const bool vendor=!armix::builtin_fx::findNativeBuiltInFx(insert.catalogId);
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
                    if(vendor&&runtimeVst3IsolationRequired()&&!external)
                        return "Isolated rack restore requires prepared workers";
#endif
                    std::unique_ptr<juce::AudioProcessor> processor;
                    bool faultDryEligible=false;
                    const auto error=vendor&&external?(*external)(insert,state,processor):
                        armix::session::NativeMixerSessionFxRestore::prepareProcessor(
                            insert,&state,formats_,rate,juce::jmax(32,frames),processor,&faultDryEligible);
                    if(error.isNotEmpty())return error;
                    if(!processor)return "FX preparation failed";
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
                    if(vendor&&external){
                        auto* proxy=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(processor.get());
                        if(!proxy||proxy->getSampleRate()!=rate||!proxy->preparedQuantumMatches(frames))
                            return "Isolated rack owner format changed before publication";
                        if(dryRoutingLab_.isSerialInsertTarget(target))
                            proxy->prepareSerialFaultFallback();
                    }
#endif
                    auto lease=std::make_shared<armix::mixer::LiveChannelFxGraph::FxInstance>(
                        std::move(processor),fx.catalogId,fx.name,LiveDryRoutingLab::Block::hardFrameLimit,
                        juce::String{},faultDryEligible);
                    lease->bypassRequested.store(fx.bypass,std::memory_order_release);
                    next.leases.push_back(std::move(lease)); // fresh identity, never import tokens
                }
            }
            if(!rackFileTargetAvailable(ep,rev,roster,target))return "Device or rack changed during preparation";
            prepared=std::move(next);
            return {};
        }catch(...){return "FX rack preparation failed; current rack retained";}
    }
    juce::String applyRackFile(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target,PreparedRackFile& prepared,bool append,
            bool rackBypassed,int removeSlot,const juce::String& token,
            const armix::storage::Snapshot* preset=nullptr,
            const armix::mixer::NativeTrackMix* trackMix=nullptr) {
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(driverReadbackBlocked_||!rackFileTargetAvailable(ep,rev,roster,target)||
           (preset&&!rackFileAllowed(ep,rev,roster,target))||
           !device||device!=prepared.device||device->getCurrentSampleRate()!=prepared.rate||
           device->getCurrentBufferSizeSamples()!=prepared.frames)
            return "Device or rack changed before restore";
        armix::mixer::LegacyPresetMix mix;
        if(preset){
            if(!std::isfinite(preset->channelDb)||preset->channelDb< -60.f||preset->channelDb>10.f||
               !std::isfinite(preset->masterDb)||preset->masterDb< -60.f||preset->masterDb>10.f)
                return "Invalid legacy preset gain";
            mix={juce::Decibels::decibelsToGain(preset->channelDb),preset->pan,preset->channelMute};
        }
        const auto result=dryRoutingLab_.replaceRackFile(ep,rev,roster,target,std::move(prepared.leases),
            append,rackBypassed,removeSlot,token,preset||allOutputsDisarmed(),preset?&mix:nullptr,trackMix);
        if(result.accepted&&preset){
            setMasterGainDb(preset->masterDb);setMasterMuted(preset->masterMute);
        }
        return result.accepted?juce::String{}:juce::String(result.error);
    }
    std::optional<LiveDryRoutingLab::LegacyPresetTarget> legacyPresetTarget() {
        auto target=dryRoutingLab_.legacyPresetTarget();
        if(!target||!rackFileTargetAvailable(target->epoch,target->revision,target->roster,target->channel))return {};
        return target;
    }
    juce::String captureLegacyChannelPreset(const LiveDryRoutingLab::LegacyPresetTarget& target,
            armix::storage::Snapshot& snapshot,armix::storage::FxRackFile& rack) {
        if(!allOutputsDisarmed())return "MUTE output before saving a native sound preset";
        const auto current=legacyPresetTarget();
        if(!current||current->epoch!=target.epoch||current->revision!=target.revision||
           current->roster!=target.roster||current->channel!=target.channel)
            return "CH1 changed before preset capture";
        snapshot.channelDb=juce::Decibels::gainToDecibels(current->gain,-60.f);
        snapshot.pan=current->pan;snapshot.channelMute=current->mute;
        snapshot.masterDb=juce::Decibels::gainToDecibels(masterGain_.load(std::memory_order_acquire),-60.f);
        snapshot.masterMute=masterMute_.load(std::memory_order_acquire);
        if(snapshot.channelDb>10.f||snapshot.masterDb>10.f)
            return "Legacy preset gain range exceeded; use a mixer session instead";
        return captureRackFile(target.epoch,target.revision,target.roster,target.channel,-1,{},rack);
    }
    bool rackOutputRevisionObserved(std::uint64_t ep,std::uint64_t rev) const noexcept {
        return nativeTopologyMatches(ep,rev)&&dryRoutingLab_.renderedNativeRevision()==rev;
    }
    juce::var latencyCheckGraph(std::uint64_t ep,std::uint64_t rev,armix::mixer::ChannelId source) const {
        return dryRoutingLab_.latencyCheckGraph(ep,rev,source);
    }
    auto& latencyObservation() noexcept {return dryRoutingLab_.latencyObservation();}
    juce::var performanceRows(std::uint64_t ep,std::uint64_t rev,std::uint64_t token,bool paths=false) const {
        return dryRoutingLab_.performanceRows(ep,rev,token,paths);
    }
    juce::var performanceCallback(std::uint64_t token) const {
        return LiveDryRoutingLab::performanceStats(performanceCallback_.snapshot(token));
    }
    LiveDryRoutingLab::NativeBusResult convertNativeReverbReturn(std::uint64_t ep,
            std::uint64_t revision,std::uint64_t roster,armix::mixer::ChannelId source,
            std::size_t slot,const juce::String& token) {
        LiveDryRoutingLab::NativeBusResult fail;fail.error="DMX_CONVERSION_DISARM_MONITOR_AND_STREAM";
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device||independent_.active()||!attached_||!directFence_.permitted()||
           isMonitorEnabled()||secondaryOutput_.armed()||
           routeReconfiguring_.load(std::memory_order_acquire)||handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)
            return fail;
        return dryRoutingLab_.convertNativeReverbReturn(ep,revision,roster,source,slot,token,
            device->getCurrentSampleRate(),juce::jmax(32,device->getCurrentBufferSizeSamples()),
            armix::builtin_fx::prepareNativeVocalReverbReturn,true);
    }
    LiveDryRoutingLab::NativeBusResult editNativeFxRack(std::uint64_t ep,
            std::uint64_t revision,std::uint64_t roster,armix::mixer::ChannelId source,
            std::size_t slot,const juce::String& token,armix::mixer::ChannelId target,std::size_t position) {
        LiveDryRoutingLab::NativeBusResult fail;fail.error="NATIVE_FX_RACK_HOST_BUSY";
        if(independent_.active()||!attached_||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)
            return fail;
        return dryRoutingLab_.editNativeFxRack(ep,revision,roster,source,slot,token,target,position,
            allOutputsDisarmed()&&!wantsMainContinuation());
    }
    bool retainsRoutedFxEditor(std::uint64_t epoch,
            const armix::mixer::LiveChannelFxGraph::InstanceLease& owner) const noexcept {
        return dryRoutingLab_.retainsFxEditor(epoch,owner);
    }
    bool retainsFxControlReceipt(const armix::mixer::LiveChannelFxGraph::InstanceLease& owner) const noexcept {
        return dryRoutingLab_.retainsFxControlReceipt(owner);
    }
    using RetainedFxPowerState=LiveDryRoutingLab::RetainedFxPowerState;
    // Same verified control authority as FX Rack, but the native editor
    // resolves the CURRENT graph revision for its retained exact instance.
    RetainedFxPowerState retainedNativeFxPower(
            const armix::mixer::LiveChannelFxGraph::InstanceLease& held,
            armix::mixer::ChannelId id,std::size_t slot,
            const juce::String& token) const noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           independent_.active())return {};
        return dryRoutingLab_.retainedNativeFxPower(held,id,slot,token);
    }
    juce::String setNativeDuckerSources(
            const armix::mixer::LiveChannelFxGraph::InstanceLease& held,
            armix::mixer::ChannelId id,std::size_t slot,const juce::String& token,
            const armix::builtin_fx::AutoDuckerProcessor::Settings& settings) {
        if(routeReconfiguring_.load(std::memory_order_acquire)||independent_.active()||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)
            return "AUTO_DUCKER_HOST_UNAVAILABLE";
        const auto result=dryRoutingLab_.setNativeDuckerSources(held,id,slot,token,settings);
        return result.accepted?juce::String{}:result.error;
    }
    bool bypassRetainedNativeFx(
            const armix::mixer::LiveChannelFxGraph::InstanceLease& held,
            armix::mixer::ChannelId id,std::size_t slot,
            const juce::String& token,bool bypass) noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           independent_.active()||
           diagnosticRoute_.load(std::memory_order_acquire)!=
                armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.bypassRetainedNativeFx(
            held,id,slot,token,bypass);
    }
    RetainedFxPowerState retainedRoutedFxPower(
            const armix::mixer::LiveChannelFxGraph::InstanceLease& held,
            int lane,int slot,const juce::String& token) const noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           independent_.active())return {};
        return dryRoutingLab_.retainedRoutedFxPower(held,lane,slot,token);
    }
    bool bypassRetainedRoutedFx(
            const armix::mixer::LiveChannelFxGraph::InstanceLease& held,
            int lane,int slot,const juce::String& token,bool bypass) noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           independent_.active()||
           diagnosticRoute_.load(std::memory_order_acquire)!=
                armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.bypassRetainedRoutedFx(
            held,lane,slot,token,bypass);
    }
    bool bypassNativeVst3(std::uint64_t epoch,std::uint64_t revision,
            armix::mixer::ChannelId id,std::size_t slot,
            const juce::String& token,bool bypass) noexcept {
        return dryRoutingLab_.bypassNativeInsert(epoch,revision,id,slot,
                                                 token,bypass);
    }
    // Native global A/B is one DSP atomic, never N per-lane intents. All
    // processors retain their slot bypass and latency-aligned fade envelopes.
    bool setGlobalFxBypassed(std::uint64_t epoch,std::uint64_t revision,
                             bool bypass) noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire) ||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal ||
           independent_.active())return false;
        return dryRoutingLab_.setGlobalFxBypassed(epoch,revision,bypass);
    }
    bool globalFxBypassed() const noexcept {
        return dryRoutingLab_.globalFxBypassed();
    }
    bool bypassNativePowerGroup(std::uint64_t epoch,std::uint64_t revision,
            std::span<const armix::mixer::NativeFxBypassTarget> targets,bool bypass) noexcept {
        if(independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal||isGraphSwitchPending())return false;
        if(!dryRoutingLab_.bypassNativePowerGroup(epoch,revision,targets,bypass))return false;
        for(const auto& target:targets)
            if(target.slot==-1&&graphOwned_&&dryRoutingLab_.nativeChannelIsOriginalCh1(target.channel))
                graphOwned_->rackBypassed.store(bypass,std::memory_order_release);
        return true;
    }
    bool bypassNativeFxRack(std::uint64_t epoch,std::uint64_t revision,
            armix::mixer::ChannelId id,bool bypass) noexcept {
        if(routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        if(!dryRoutingLab_.bypassNativeRack(epoch,revision,id,bypass))return false;
        // The original CH1 VST3 instance can be external-leased into the
        // native ChannelId publisher. Its own crossfade gate must agree.
        if(graphOwned_ && dryRoutingLab_.nativeChannelIsOriginalCh1(id))
            graphOwned_->rackBypassed.store(bypass,std::memory_order_release);
        return true;
    }
    armix::mixer::LiveChannelFxGraph::InstanceLease leaseNativeVst3Editor(
            std::uint64_t epoch,std::uint64_t revision,
            armix::mixer::ChannelId id,std::size_t slot,
            const juce::String& token) const noexcept {
        return dryRoutingLab_.leaseNativeInsertEditor(
            epoch,revision,id,slot,token);
    }

    bool pflRenderAuthorized() const noexcept {
        return directFence_.permitted()&&!independent_.active()&&
            !routeReconfiguring_.load(std::memory_order_acquire)&&
            !topologyPublicationMute_.load(std::memory_order_acquire)&&
            diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal;
    }
    bool pflOutputAllowed() const noexcept {return isMonitorEnabled()&&pflRenderAuthorized();}
    std::uint64_t pflSecondaryTicket() const noexcept {
        // A speaker band is not a private cue/earphone destination.
        return pflRenderAuthorized()&&!secondaryProtectedMonitor_.load(std::memory_order_acquire)?
            secondaryOutput_.captureProducerTicket():0;
    }
    bool selectPfl(std::uint64_t ep,std::uint64_t rev,armix::mixer::ChannelId id,bool enabled) noexcept {
        return dryRoutingLab_.selectPfl(ep,rev,id,enabled);
    }
    juce::var nativePflSnapshot() {
        return dryRoutingLab_.nativePflSnapshot(pflOutputAllowed(),pflSecondaryTicket());
    }

    LiveDryRoutingLab::NativeBusResult createNativeInputChannel(
            std::uint64_t epoch,std::uint64_t pcmRevision,
            std::uint64_t rosterRevision,const std::string& name,
            armix::mixer::ProcessingFormat format,bool silentAddition=false) {
        if(silentAddition&&!allOutputsDisarmed()){
            LiveDryRoutingLab::NativeBusResult rejected;
            rejected.error="NATIVE_TRACK_DEVICE_UNAVAILABLE";
            if(!dormantAdditionReady(epoch,pcmRevision))return rejected;
            return dryRoutingLab_.createNativeInputChannel(epoch,pcmRevision,rosterRevision,
                name,format,false,{},0,false,true,
                [&]{return dormantAdditionReady(epoch,pcmRevision);});
        }
        return editNativeInputTopology(epoch,"NATIVE_TRACK_DEVICE_UNAVAILABLE",
            "NATIVE_TRACK_PUBLICATION_EXCEPTION",[&](const auto& beforePublish){
                return dryRoutingLab_.createNativeInputChannel(
                    epoch,pcmRevision,rosterRevision,name,format,true,beforePublish);
            });
    }
    // CONTROL only: prefer the existing channel-local retirement without
    // revoking the independently clocked output. A native proof rejection
    // permits the caller's ordinary gated fallback; a timeout/device change
    // never silently replays the edit.
    LiveDryRoutingLab::NativeBusResult removeNativeInputChannelLive(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId id,
            armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous) {
        using armix::mixer::RetirementCommitMode;
        LiveDryRoutingLab::NativeBusResult fail;
        // A stopped mixer has no audio receipt to wait for. Preserve the
        // normal immediate stopped edit rather than manufacturing a timeout.
        if(allOutputsDisarmed()&&!wantsMainContinuation()&&retirementMode!=RetirementCommitMode::resume)
            return removeNativeInputChannel(ep,rev,roster,id);
        fail.error="NATIVE_TRACK_DEVICE_UNAVAILABLE";
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto ticket=secondaryOutput_.captureProducerTicket();
        const auto valid=[this,device,ticket,ep,rev]{
            return device&&deviceManager_.getCurrentAudioDevice()==device&&device->isOpen()&&
                dormantAdditionReady(ep,rev)&&secondaryOutput_.captureProducerTicket()==ticket&&
                (!allOutputsDisarmed()||wantsMainContinuation());
        };
        if(!valid())return fail;
        try{
            const auto rate=device->getCurrentSampleRate();
            if(!std::isfinite(rate)||rate<8000.||rate>384000.)return fail;
            return dryRoutingLab_.removeNativeInputChannel(ep,rev,roster,id,false,{},
                static_cast<int>(std::ceil(rate*.008)),valid,false,retirementMode);
        }catch(...){
            fail.error="NATIVE_TRACK_DELETE_PUBLICATION_EXCEPTION";return fail;
        }
    }
    LiveDryRoutingLab::NativeBusResult removeNativeInputChannel(
            std::uint64_t epoch,std::uint64_t pcmRevision,
            std::uint64_t rosterRevision,armix::mixer::ChannelId id,bool silentRemoval=false) {
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="NATIVE_TRACK_DEVICE_UNAVAILABLE";
        if(silentRemoval&&!allOutputsDisarmed()){
            if(!nativeStripDormant(epoch,pcmRevision,id))return fail;
            return dryRoutingLab_.removeNativeInputChannel(epoch,pcmRevision,rosterRevision,id,false,{},0,
                [&]{return nativeStripDormant(epoch,pcmRevision,id);},true);
        }
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto valid=[&]{
            return device&&deviceManager_.getCurrentAudioDevice()==device&&
                device->isOpen()&&dryRoutingLab_.ready()&&dryRoutingLab_.channelIdPhysicalPcmActive()&&
                epoch==dryRoutingLab_.epoch()&&attached_&&directFence_.permitted()&&
                !independent_.active()&&!secondaryOutput_.armed()&&
                !routeReconfiguring_.load(std::memory_order_acquire)&&
                diagnosticRoute_.load(std::memory_order_acquire)==armix::diagnostics::Route::normal&&
                !handoff_.busy()&&fxMovePhase_.load(std::memory_order_acquire)==0;
        };
        if(!valid())return fail;
        try{
            const auto rate=device->getCurrentSampleRate();
            if(!std::isfinite(rate)||rate<8000.||rate>384000.)return fail;
            const bool stopped=allOutputsDisarmed();
            const int fade=static_cast<int>(std::ceil(rate*.008));
            auto result=dryRoutingLab_.removeNativeInputChannel(
                epoch,pcmRevision,rosterRevision,id,stopped,{},fade,valid);
            // Channel-local retirement is preferred. If topology/PDC or a
            // bounded fade prevents continuity, the publisher has NOT
            // committed and has cancelled the ramp. Reuse the ordinary
            // roster publication gate instead of demanding operator MUTE.
            const juce::String reason(result.error ? result.error : "");
            if(!stopped&&!result.accepted&&valid()&&
               nativeTopologyMatches(epoch,pcmRevision)&&
               (reason=="DELETE_REQUIRES_MUTED_OUTPUTS_PDC_OR_ROUTING"||
                reason=="DELETE_FADE_NOT_CONFIRMED_RETRY_MUTED")){
                return editNativeInputTopology(epoch,"NATIVE_TRACK_DEVICE_UNAVAILABLE",
                    "NATIVE_TRACK_DELETE_PUBLICATION_EXCEPTION",[&](const auto& beforePublish){
                        return dryRoutingLab_.removeNativeInputChannel(
                            epoch,pcmRevision,rosterRevision,id,true,beforePublish,0,valid);
                    });
            }
            return result;
        }catch(...){
            fail.error="NATIVE_TRACK_DELETE_PUBLICATION_EXCEPTION";return fail;
        }
    }
    // The live retirement proof already declined. Prepare once for the
    // existing physical publication gate, never start a second fade or wait
    // for a callback on the message thread.
    LiveDryRoutingLab::NativeBusResult removeNativeInputChannelGated(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId id,const std::function<bool()>& lateSecondaryGate) {
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="NATIVE_TRACK_DEVICE_UNAVAILABLE";
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto valid=[&]{
            return device&&deviceManager_.getCurrentAudioDevice()==device&&device->isOpen()&&
                dormantAdditionReady(ep,rev);
        };
        if(!lateSecondaryGate||!valid())return fail;
        return editNativeInputTopology(ep,"NATIVE_TRACK_DEVICE_UNAVAILABLE",
            "NATIVE_TRACK_DELETE_PUBLICATION_EXCEPTION",[&](const auto& beforePublish){
                return dryRoutingLab_.removeNativeInputChannel(ep,rev,roster,id,
                    true,beforePublish,0,valid);
            },lateSecondaryGate);
    }
    LiveDryRoutingLab::NativeBusResult removeNativeInputChannelsGated(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            std::span<const armix::mixer::ChannelId> ids,const std::function<bool()>& lateSecondaryGate) {
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="NATIVE_TRACK_DEVICE_UNAVAILABLE";
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto valid=[&]{
            return device&&deviceManager_.getCurrentAudioDevice()==device&&device->isOpen()&&
                dormantAdditionReady(ep,rev);
        };
        if(ids.size()<2||!lateSecondaryGate||!valid())return fail;
        return editNativeInputTopology(ep,"NATIVE_TRACK_DEVICE_UNAVAILABLE",
            "NATIVE_TRACK_DELETE_PUBLICATION_EXCEPTION",[&](const auto& beforePublish){
                return dryRoutingLab_.removeNativeInputChannels(ep,rev,roster,ids,
                    true,beforePublish,0,valid);
            },lateSecondaryGate);
    }
    bool nativeInputPatchAdmitted(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,armix::mixer::ChannelId id,int l,int r,
            bool stereo,bool player=false) const noexcept {
        return dryRoutingLab_.nativeInputPatchPins(ep,rev,roster,id,l,r,stereo,player).has_value();
    }
    bool canSwitchNativePhysicalSource(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,armix::mixer::ChannelId id,int l,int r,bool stereo) const noexcept {
        return dormantAdditionReady(ep,rev)&&
            dryRoutingLab_.livePhysicalSourceCandidate(ep,rev,roster,id,l,r,stereo).has_value();
    }
    LiveDryRoutingLab::NativeBusResult switchNativePhysicalSource(std::uint64_t ep,
            std::uint64_t rev,std::uint64_t roster,armix::mixer::ChannelId id,
            int l,int r,bool stereo) noexcept {
        if(!canSwitchNativePhysicalSource(ep,rev,roster,id,l,r,stereo)){
            LiveDryRoutingLab::NativeBusResult rejected;
            rejected.error="NATIVE_LIVE_SOURCE_NOT_VERIFIED";return rejected;
        }
        return dryRoutingLab_.switchNativePhysicalSource(ep,rev,roster,id,l,r,stereo);
    }
    LiveDryRoutingLab::NativeBusResult patchNativeInputSource(
            std::uint64_t epoch,std::uint64_t pcmRevision,
            std::uint64_t rosterRevision,armix::mixer::ChannelId channel,
            int left,int right,bool stereo,std::uint64_t virtualDeckId=0,
            const std::function<bool()>& lateSecondaryGate={}) {
        // Explicit NONE for a prepared physical feeder uses the callback's
        // existing source slew. Do not retire the strip/FX or rebuild PDC.
        if(!lateSecondaryGate&&!virtualDeckId&&left==-1&&right==-1&&!stereo&&
           canSwitchNativePhysicalSource(epoch,pcmRevision,rosterRevision,channel,-1,-1,false))
            return switchNativePhysicalSource(epoch,pcmRevision,rosterRevision,channel,-1,-1,false);
        if(!lateSecondaryGate&&!allOutputsDisarmed()){
            const auto ticket=secondaryOutput_.captureProducerTicket();
            const auto valid=[this,epoch,pcmRevision,ticket]{
                return dormantAdditionReady(epoch,pcmRevision)&&
                    ticket==secondaryOutput_.captureProducerTicket()&&!allOutputsDisarmed();
            };
            if(!valid()){
                LiveDryRoutingLab::NativeBusResult result;
                result.error="NATIVE_SOURCE_DEVICE_UNAVAILABLE";return result;
            }
            return dryRoutingLab_.patchNativeInputSource(epoch,pcmRevision,rosterRevision,
                channel,left,right,stereo,false,{},virtualDeckId,valid);
        }
        const auto oldSfx=dryRoutingLab_.nativePlayerSource(soundPadDeckId);
        auto result=editNativeInputTopology(epoch,"NATIVE_SOURCE_DEVICE_UNAVAILABLE",
            "NATIVE_SOURCE_PUBLICATION_EXCEPTION",[&](const auto& beforePublish){
                return dryRoutingLab_.patchNativeInputSource(
                    epoch,pcmRevision,rosterRevision,channel,left,right,stereo,
                    true,beforePublish,virtualDeckId);
            },lateSecondaryGate);
        if(result.accepted&&oldSfx!=dryRoutingLab_.nativePlayerSource(soundPadDeckId))soundPad_.stopAll();
        return result;
    }
    bool nativeLogicalEditMatches(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,bool output) const noexcept {
        return dryRoutingLab_.nativeLogicalEditMatches(ep,rev,roster,logical,output);
    }
    std::uint64_t logicalInputRevision() const noexcept {return dryRoutingLab_.logicalInputRevision();}
    std::uint64_t logicalOutputRevision() const noexcept {return dryRoutingLab_.logicalOutputRevision();}
    bool captureIoPortLayout(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            std::uint64_t inRev,std::uint64_t outRev,armix::session::IoPortLayout& layout) const {
        return dryRoutingLab_.captureIoPortLayout(ep,rev,roster,inRev,outRev,layout);
    }
    bool installIoPortDefaults(const armix::session::IoPortLayout& layout){
        if(!allOutputsDisarmed()||wantsMainContinuation()||!attached_||independent_.active()||
           !directFence_.permitted()||handoff_.busy()||savedDirectSetup_||savedLiveSetup_||
           routeReconfiguring_.load(std::memory_order_acquire)||fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute()!=armix::diagnostics::Route::normal||!hasPristineStartupMixer())return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if(!device||!acceptedMixerBinding_||!armix::device::JuceActivePortSnapshot::capture(
            device,dryRoutingLab_.epoch(),pins,fault))return false;
        const auto live=readMixerBinding(*device);
        if(!armix::session::MixerDeviceBindingPolicy::sameBinding(*acceptedMixerBinding_,live)||
           acceptedMixerBinding_->inputNames!=live.inputNames||acceptedMixerBinding_->outputNames!=live.outputNames||
           deviceManager_.getCurrentAudioDevice()!=device||!allOutputsDisarmed())return false;
        return dryRoutingLab_.installIoPortDefaults(layout,live,pins,true);
    }
    LiveDryRoutingLab::NativeBusResult editNativeLogicalOutput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,armix::session::LogicalOutputProjection::Edit edit){
        LiveDryRoutingLab::NativeBusResult fail;fail.error="LOGICAL_OUTPUT_STALE_OR_UNAVAILABLE";
        if(independent_.active()||!attached_||
           !directFence_.permitted()||handoff_.busy()||savedDirectSetup_||savedLiveSetup_||
           routeReconfiguring_.load(std::memory_order_acquire)||fxMovePhase_.load(std::memory_order_acquire)!=0||
           diagnosticRoute()!=armix::diagnostics::Route::normal||
           !nativeLogicalEditMatches(ep,rev,roster,logical,true))return fail;
        using Projection=armix::session::LogicalOutputProjection;
        // Definitions cannot energize a pin or change a PCM destination.
        // Use accepted binding provenance; never read the vendor inventory.
        if(Projection::definitionOnly(edit.operation)){
            if(!acceptedMixerBinding_||acceptedMixerBinding_->backend!="ASIO")return fail;
            return dryRoutingLab_.editNativeLogicalOutputDefinition(ep,rev,roster,logical,std::move(edit));
        }
        if(!acceptedMixerBinding_||acceptedMixerBinding_->backend!="ASIO")return fail;
        // A confirmed external disconnect cannot energize any pin. Use the
        // same target slot as physical NONE without touching the driver.
        using Op=armix::session::LogicalOutputProjection::Operation;
        if(edit.operation==Op::clear&&dryRoutingLab_.externalLogicalOutputChannel({edit.channel}))
            return dryRoutingLab_.clearExternalLogicalOutput(ep,rev,roster,logical,edit.channel,edit.confirmed);
        const bool local=dryRoutingLab_.localLogicalOutputEdit(edit);
        if(local&&edit.operation==Op::unbind)
            return dryRoutingLab_.unbindLocalLogicalOutput(ep,rev,roster,logical,edit);
        // Alias edits preserve physical MAIN/MONITOR; external destinations
        // publish only their verified target batch. Neither requires STOP.
        // A hung driver is not an inventory source. NONE above still needs
        // no readback. New output pins require the same bus proof as direct OUT.
        fail.error="LOGICAL_OUTPUT_DEVICE_READBACK_UNAVAILABLE";
        if(driverReadbackBlocked_||deviceManager_.getCurrentAudioDeviceType()!="ASIO"||
           (edit.operation!=Op::unbind&&dryRoutingLab_.nativeBusPatchAwaitingCallback()))return fail;
        try{
            auto* device=deviceManager_.getCurrentAudioDevice();
            armix::device::JuceActivePortSnapshot pins;
            armix::device::JuceActivePortSnapshot::Fault fault{};
            if(!device||!device->isOpen()||!acceptedMixerBinding_||
               !armix::device::JuceActivePortSnapshot::capture(device,ep,pins,fault))return fail;
            const auto live=readMixerBinding(*device);
            if(!armix::session::MixerDeviceBindingPolicy::sameBinding(*acceptedMixerBinding_,live)||
               acceptedMixerBinding_->outputNames!=live.outputNames||deviceManager_.getCurrentAudioDevice()!=device||
               !dryRoutingLab_.matchesSessionDevice(pins)||
               driverReadbackBlocked_)return fail;
            return dryRoutingLab_.editNativeLogicalOutput(ep,rev,roster,logical,std::move(edit),pins);
        }catch(...){fail.error="LOGICAL_OUTPUT_PUBLICATION_EXCEPTION";return fail;}
    }
    LiveDryRoutingLab::NativeBusResult editNativeLogicalInputDefinition(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,armix::session::LogicalInputProjection::Edit edit){
        LiveDryRoutingLab::NativeBusResult fail;fail.error="LOGICAL_INPUT_STALE_OR_UNAVAILABLE";
        if(independent_.active()||!attached_||!directFence_.permitted()||handoff_.busy()||
           savedDirectSetup_||savedLiveSetup_||routeReconfiguring_.load(std::memory_order_acquire)||
           fxMovePhase_.load(std::memory_order_acquire)!=0||diagnosticRoute()!=armix::diagnostics::Route::normal||
           !acceptedMixerBinding_||!nativeLogicalEditMatches(ep,rev,roster,logical,false))return fail;
        return dryRoutingLab_.editNativeLogicalInputDefinition(ep,rev,roster,logical,std::move(edit));
    }
    LiveDryRoutingLab::NativeBusResult editNativeLogicalInput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,
            armix::session::LogicalInputProjection::Edit edit,
            const std::function<bool()>& lateSecondaryGate={}) {
        if(armix::session::LogicalInputProjection::definitionOnly(edit.operation))
            return editNativeLogicalInputDefinition(ep,rev,roster,logical,std::move(edit));
        if(driverReadbackBlocked_){
            LiveDryRoutingLab::NativeBusResult fail;fail.error="LOGICAL_INPUT_DEVICE_READBACK_UNAVAILABLE";return fail;
        }
        return editNativeInputTopology(ep,"LOGICAL_INPUT_DEVICE_UNAVAILABLE",
            "LOGICAL_INPUT_PUBLICATION_EXCEPTION",[&](const auto& beforePublish){
                LiveDryRoutingLab::NativeBusResult fail;fail.error="LOGICAL_INPUT_DEVICE_CHANGED";
                auto* device=deviceManager_.getCurrentAudioDevice();
                armix::device::JuceActivePortSnapshot pins;
                armix::device::JuceActivePortSnapshot::Fault fault{};
                if(!device||!acceptedMixerBinding_||
                   !armix::device::JuceActivePortSnapshot::capture(device,ep,pins,fault))return fail;
                const auto live=readMixerBinding(*device);
                if(!armix::session::MixerDeviceBindingPolicy::sameBinding(*acceptedMixerBinding_,live)||
                   acceptedMixerBinding_->inputNames!=live.inputNames||
                   acceptedMixerBinding_->outputNames!=live.outputNames||
                   deviceManager_.getCurrentAudioDevice()!=device||
                   device->getInputChannelNames()!=live.inputNames||
                   !dryRoutingLab_.matchesSessionDevice(pins))return fail;
                return dryRoutingLab_.editNativeLogicalInput(ep,rev,roster,logical,
                    std::move(edit),live,pins,beforePublish);
            },lateSecondaryGate);
    }
    template<class Edit>
    LiveDryRoutingLab::NativeBusResult editNativeInputTopology(
            std::uint64_t epoch,const char* unavailable,const char* exception,
            Edit&& edit,const std::function<bool()>& lateSecondaryGate={}) {
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error=unavailable;
        if(independent_.active()||!attached_||!directFence_.permitted()||
           (secondaryOutput_.armed()&&!lateSecondaryGate)||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal ||
           handoff_.busy()||fxMovePhase_.load(std::memory_order_acquire)!=0)
            return fail;
        const bool wasMonitoring=isMonitorEnabled();
        bool publishing=false;
        try{
            const auto result=edit([&]{
                if(epoch!=dryRoutingLab_.epoch()||!attached_||!directFence_.permitted()||
                   independent_.active()||routeReconfiguring_.load(std::memory_order_acquire)||
                   diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal||
                   handoff_.busy()||fxMovePhase_.load(std::memory_order_acquire)!=0||
                   (lateSecondaryGate&&!lateSecondaryGate())||secondaryOutput_.armed())return false;
                publishing=true;
                if(wasMonitoring)topologyPublicationMute_.store(
                    true,std::memory_order_release);
                return true;
            });
            if(publishing){
                if(wasMonitoring &&
                   !armix::mixer::NativeTopologyEditSafety::mayRestoreMonitor(
                       wasMonitoring,epoch==dryRoutingLab_.epoch(),
                       liveOutputArmFault(false).isEmpty(),
                       secondaryOutput_.armed()))
                    setOutputMuted(true);
                topologyPublicationMute_.store(false,std::memory_order_release);
            }
            return result;
        }catch(...){
            if(publishing){
                setOutputMuted(true);
                topologyPublicationMute_.store(false,std::memory_order_release);
            }
            fail.error=exception;
            return fail;
        }
    }
    LiveDryRoutingLab::NativeBusResult setNativePrimaryOutput(
            std::uint64_t ep,std::uint64_t pcmRev,std::uint64_t rosterRev,
            armix::mixer::ChannelId src,armix::mixer::ChannelId dst) {
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="HARDWARE_NOT_DISARMED";
        if(independent_.active()||!attached_||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal||
           !allOutputsDisarmed()||handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0)return fail;
        return dryRoutingLab_.setNativePrimaryOutput(
            ep,pcmRev,rosterRev,src,dst,true);
    }
    // JUCE control-thread gateway to the already installed ChannelId renderer.
    // No callback detach or alternate route ownership. Preserve device,
    // original vendor VST3 leases and physical output-arm safety gates.
    LiveDryRoutingLab::NativeBusResult seedIndependentMonitor(
            std::uint64_t ep,std::uint64_t pcmRev,std::uint64_t rosterRev) {
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="Wait for verified headphone and stream routing";
        if(!secondaryOutput_.armed()||!secondaryResumeReady()||!attached_||
           fxMovePhase_.load(std::memory_order_acquire)!=0)return fail;
        return dryRoutingLab_.seedIndependentMonitor(ep,pcmRev,rosterRev);
    }
    LiveDryRoutingLab::NativeBusResult applyNativeWireTransaction(
            std::uint64_t ep,std::uint64_t pcmRev,std::uint64_t rosterRev,
            std::span<const armix::mixer::WireChange> changes,
            armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous,
            const std::function<bool()>& lateSecondaryGate={}) {
        using armix::mixer::RetirementCommitMode;
        LiveDryRoutingLab::NativeBusResult fail;
        fail.error="NATIVE_WIRE_DEVICE_NOT_READY";
        if(independent_.active()||!attached_||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal||
           handoff_.busy()||
           fxMovePhase_.load(std::memory_order_acquire)!=0)
            return fail;
        auto* device=deviceManager_.getCurrentAudioDevice();
        const auto ticket=secondaryOutput_.captureProducerTicket();
        const bool stopped=allOutputsDisarmed()&&!wantsMainContinuation();
        const auto valid=[this,device,ticket,ep,pcmRev,stopped]{
            return device&&deviceManager_.getCurrentAudioDevice()==device&&device->isOpen()&&
                dormantAdditionReady(ep,pcmRev)&&secondaryOutput_.captureProducerTicket()==ticket&&
                stopped==(allOutputsDisarmed()&&!wantsMainContinuation());
        };
        if(!valid()||(retirementMode==RetirementCommitMode::resume&&stopped))return fail;
        // A rejected live continuity proof is not an invalid routing intent.
        // Prepare the same graph with a short publication gate, after
        // CONTROL preserves the original secondary endpoint intent.
        if(lateSecondaryGate){
            if(retirementMode==RetirementCommitMode::resume)return fail;
            return editNativeInputTopology(ep,"NATIVE_WIRE_DEVICE_NOT_READY",
                "NATIVE_WIRE_PREPARE_FAILED",[&](const auto& beforePublish){
                    return dryRoutingLab_.applyNativeWireTransaction(ep,pcmRev,rosterRev,changes,
                        true,valid,RetirementCommitMode::synchronous,beforePublish);
                },lateSecondaryGate);
        }
        return dryRoutingLab_.applyNativeWireTransaction(
            ep,pcmRev,rosterRev,changes,stopped,valid,retirementMode);
    }
    auto pollDeferredRetirement(){return dryRoutingLab_.pollDeferredRetirement();}
    void cancelDeferredRetirement() noexcept {dryRoutingLab_.cancelDeferredRetirement();}
    bool setNativeWireGain(std::uint64_t epoch,std::uint64_t rev,
                           std::uint64_t roster,armix::mixer::ChannelId source,
                           std::uint64_t edge,float gain) noexcept {
        if(independent_.active()||!attached_||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.setNativeWireGain(epoch,rev,roster,source,edge,gain);
    }
    bool setNativeWireEnabled(std::uint64_t epoch,std::uint64_t rev,
                              std::uint64_t roster,armix::mixer::ChannelId source,
                              std::uint64_t edge,bool enabled) noexcept {
        if(independent_.active()||!attached_||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.setNativeWireEnabled(epoch,rev,roster,source,edge,enabled);
    }
    using MidiChannelId=armix::mixer::ChannelId;
    std::optional<armix::midi::MixerScalar> nativeMidiScalar(MidiChannelId id) const noexcept {
        if(independent_.active()||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)return {};
        auto s=dryRoutingLab_.nativeMidiScalar(id);
        if(s&&s->mainHost){s->gain=masterGain_.load(std::memory_order_acquire);s->mute=masterMute_.load(std::memory_order_acquire);}
        return s;
    }
    bool setNativeMidiMain(uint64_t ep,uint64_t rev,MidiChannelId id,armix::midi::Param p,double x)noexcept{
        const auto s=nativeMidiScalar(id);
        if(!s||!s->mainHost||s->epoch!=ep||s->graph!=rev||!std::isfinite(x)||x<0||x>1)return false;
        if(p==armix::midi::Param::mute){setMasterMuted(x>=.5);return true;}
        if(p!=armix::midi::Param::fader)return false;
        const auto gain=armix::midi::gainFromTravel(x);
        setMasterGainDb(gain>0?static_cast<float>(20*std::log10(gain)):-60.f);
        return true;
    }
    std::optional<armix::midi::MixerScalar> nativeMidiSendScalar(MidiChannelId id,uint64_t edge,uint64_t dest)const noexcept{
        if(independent_.active()||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)return {};
        return dryRoutingLab_.nativeMidiSendScalar(id,edge,dest);
    }
    std::optional<armix::midi::MixerScalar> nativeMidiFxScalar(MidiChannelId id,
            armix::midi::Param param,uint64_t insert) const noexcept {
        if(independent_.active()||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)return {};
        return dryRoutingLab_.nativeMidiFxScalar(id,param,insert);
    }
    // Exact live lease for dedicated native controls and isolated vendor mailbox.
    // No vendor calls on the MIDI timer or PCM callback.
    armix::mixer::LiveChannelFxGraph::InstanceLease nativeMidiFxOwner(MidiChannelId id,uint64_t insert,uint64_t ep,uint64_t rev,uint64_t roster)const noexcept{
        const auto s=nativeMidiFxScalar(id,armix::midi::Param::fxSlotBypass,insert);
        if(!s||s->epoch!=ep||s->graph!=rev||s->roster!=roster)return {};
        return leaseNativeVst3Editor(ep,rev,id,s->fxSlot,"g5c-"+juce::String(static_cast<juce::int64>(insert)));
    }
    std::vector<armix::midi::FxParameterOption> nativeMidiFxParameterList(MidiChannelId id,uint64_t insert,uint64_t ep,uint64_t rev,uint64_t roster)const{
        std::vector<armix::midi::FxParameterOption> result;
        const auto owner=nativeMidiFxOwner(id,insert,ep,rev,roster);
        if(!owner||!owner->processor)return result;
        if(const auto* native=dynamic_cast<const armix::builtin_fx::NativeMidiScalarOwner*>(owner->processor.get())){
            if(native->midiNativeReady())for(size_t i=0;i<native->midiCount();++i)if(const auto spec=native->midiSpec(i)){
                armix::midi::FxParameterOption item;
                if(armix::midi::FxIdentity::assign(item.identity.parameter,spec->id)&&
                   armix::midi::FxIdentity::assign(item.identity.catalog,owner->catalogId.toStdString())){
                    item.label=std::string(spec->label);item.toggle=spec->steps==2;result.push_back(std::move(item));
                }
            }
            return result;
        }
        if(const auto* key=dynamic_cast<const armix::builtin_fx::KeyControlProcessor*>(owner->processor.get())){
            if(key->isReady()&&!key->faulted()&&owner->catalogId==armix::builtin_fx::KeyControlProcessor::catalogIdentity){
                armix::midi::FxParameterOption item;
                if(armix::midi::FxIdentity::assign(item.identity.parameter,"semitones")&&
                   armix::midi::FxIdentity::assign(item.identity.catalog,owner->catalogId.toStdString())){
                    item.label="KeyControl · Semitones";result.push_back(std::move(item));
                }
            }
            return result;
        }
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        const auto* proxy=dynamic_cast<const armix::vst::RuntimeVst3GraphProcessor*>(owner->processor.get());
        if(!proxy)return result;
        for(const auto& p:proxy->browseParameters()){
            armix::midi::FxParameterOption item;
            if(!armix::midi::FxIdentity::assign(item.identity.parameter,p.id.toStdString())||
               !armix::midi::FxIdentity::assign(item.identity.catalog,owner->catalogId.toStdString()))continue;
            item.label=p.name.toStdString();item.toggle=p.toggle;result.push_back(std::move(item));
        }
#else
        (void)id;(void)insert;(void)ep;(void)rev;(void)roster;
#endif
        return result;
    }
    std::optional<armix::midi::Accepted> nativeMidiFxParameterRead(const armix::midi::Target& t,uint64_t ep,uint64_t rev,uint64_t roster)const{
        const auto owner=nativeMidiFxOwner(MidiChannelId{t.channel},t.insert,ep,rev,roster);
        if(!owner||!owner->processor||owner->catalogId!=juce::String(t.fx.catalog.data()))return {};
        if(const auto* native=dynamic_cast<const armix::builtin_fx::NativeMidiScalarOwner*>(owner->processor.get())){
            const auto index=native->midiIndex(t.fx.parameter.data(),t.param==armix::midi::Param::fxParameterToggle);
            return index?native->midiRead(*index):std::nullopt;
        }
        if(auto* key=dynamic_cast<armix::builtin_fx::KeyControlProcessor*>(owner->processor.get())){
            if(t.param!=armix::midi::Param::fxParameter||juce::String(t.fx.parameter.data())!="semitones"||
               !key->isReady()||key->faulted())return {};
            const auto receipt=key->midiReceipt();
            if(!receipt.pendingTicket&&!key->stateSnapshotQuiescent())return {};
            const auto norm=[](int x){return double(x+6)/12.;};
            return armix::midi::Accepted{norm(receipt.accepted),1,receipt.pendingTicket,receipt.settledTicket,
                norm(receipt.pending),norm(receipt.settled),receipt.settledOk,13};
        }
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        const auto* proxy=dynamic_cast<const armix::vst::RuntimeVst3GraphProcessor*>(owner->processor.get());
        if(!proxy)return {};
        const auto s=proxy->midiParameterReadback(juce::String(t.fx.parameter.data()),t.param==armix::midi::Param::fxParameterToggle);
        if(s)return armix::midi::Accepted{s->value,1,s->pendingTicket,s->settledTicket,s->pendingValue,s->settledValue,s->settledOk,s->steps};
#else
        (void)t;(void)ep;(void)rev;(void)roster;
#endif
        return {};
    }
    bool nativeMidiFxParameterWrite(const armix::midi::Target& t,uint64_t ep,uint64_t rev,uint64_t roster,double value,
            const std::shared_ptr<std::atomic<uint64_t>>& fence,uint64_t generation){
        const auto owner=nativeMidiFxOwner(MidiChannelId{t.channel},t.insert,ep,rev,roster);
        if(!owner||!owner->processor||owner->catalogId!=juce::String(t.fx.catalog.data()))return false;
        if(auto* native=dynamic_cast<armix::builtin_fx::NativeMidiScalarOwner*>(owner->processor.get())){
            const auto index=native->midiIndex(t.fx.parameter.data(),t.param==armix::midi::Param::fxParameterToggle);
            if(!index)return false;
            const auto it=std::find_if(midiBuiltinEdits_.begin(),midiBuiltinEdits_.end(),[&](const auto& e){return e.lock()==owner;});
            if(it==midiBuiltinEdits_.end()&&midiBuiltinEdits_.size()>=64)return false;
            if(!native->queueMidiScalar(*index,value,fence,generation))return false;
            if(native->midiPending()&&it==midiBuiltinEdits_.end())midiBuiltinEdits_.push_back(owner);
            return true;
        }
        if(auto* key=dynamic_cast<armix::builtin_fx::KeyControlProcessor*>(owner->processor.get())){
            if(t.param!=armix::midi::Param::fxParameter||juce::String(t.fx.parameter.data())!="semitones"||
               !std::isfinite(value)||value<0||value>1)return false;
            const auto it=std::find_if(midiBuiltinEdits_.begin(),midiBuiltinEdits_.end(),[&](const auto& e){return e.lock()==owner;});
            if(it==midiBuiltinEdits_.end()&&midiBuiltinEdits_.size()>=64)return false;
            if(!key->queueMidiKey(static_cast<int>(std::lround(value*12))-6,fence,generation))return false;
            if(key->midiPending()&&it==midiBuiltinEdits_.end())midiBuiltinEdits_.push_back(owner);
            return true;
        }
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        auto* proxy=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(owner->processor.get());
        return proxy&&proxy->queueMidiParameterValue(juce::String(t.fx.parameter.data()),t.param==armix::midi::Param::fxParameterToggle,static_cast<float>(value),fence,generation);
#else
        (void)t;(void)ep;(void)rev;(void)roster;(void)value;(void)fence;(void)generation;return false;
#endif
    }
    // Control-only bounded receipt service, independent of manager visibility.
    void serviceNativeMidiBuiltinFx(){
        std::erase_if(midiBuiltinEdits_,[](const auto& e){
            const auto owner=e.lock();if(!owner||!owner->processor)return true;
            if(auto* native=dynamic_cast<armix::builtin_fx::NativeMidiScalarOwner*>(owner->processor.get())){
                native->serviceMidiScalar();return !native->midiPending();
            }
            auto* key=dynamic_cast<armix::builtin_fx::KeyControlProcessor*>(owner->processor.get());
            if(!key)return true;
            key->serviceMidiKey();return !key->midiPending();
        });
    }
    bool setNativeMidiFxSlot(uint64_t ep,uint64_t rev,MidiChannelId id,size_t slot,uint64_t insert,bool bypass) noexcept {
        if(!nativeMidiFxScalar(id,armix::midi::Param::fxSlotBypass,insert))return false;
        return bypassNativeVst3(ep,rev,id,slot,"g5c-"+juce::String(static_cast<juce::int64>(insert)),bypass);
    }
    bool setNativeInputMix(std::uint64_t epoch,std::uint64_t rev,
                           armix::mixer::ChannelId id,float gain,float pan) noexcept {
        if(independent_.active()||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.setNativeInputMix(epoch,rev,id,gain,pan);
    }
    bool setNativeInputGain(std::uint64_t epoch,std::uint64_t rev,
                            armix::mixer::ChannelId id,float gain) noexcept {
        if(independent_.active()||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.setNativeInputGain(epoch,rev,id,gain);
    }
    bool setNativeWireSumGain(std::uint64_t epoch,std::uint64_t rev,
                            armix::mixer::ChannelId id,float gain) noexcept {
        if(independent_.active()||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire)||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.setNativeWireSumGain(epoch,rev,id,gain);
    }
    bool setNativeInputMuteSolo(std::uint64_t epoch,std::uint64_t rev,
                           armix::mixer::ChannelId id,bool mute,bool solo) noexcept {
        // Scalar edit only: the lab validates the accepted epoch/revision and
        // ChannelId. It cannot arm hardware or alter the physical route.
        if(independent_.active())return false;
        return dryRoutingLab_.setNativeInputMuteSolo(epoch,rev,id,mute,solo);
    }
    bool setNativeBusMuteSolo(std::uint64_t epoch,std::uint64_t rev,
                              armix::mixer::ChannelId id,
                              bool mute,bool solo) noexcept {
        // Scalar edit only: the lab validates the accepted epoch/revision and
        // ChannelId. It cannot arm hardware or alter the physical route.
        if(independent_.active())return false;
        return dryRoutingLab_.setNativeBusMuteSolo(epoch,rev,id,mute,solo);
    }
    bool nativeBusTopologyLive() const noexcept {
        return dryRoutingLab_.nativeBusTopologyLive();
    }
    bool setNativeBusMix(std::uint64_t epoch,
                         std::uint64_t revision,
                         armix::mixer::ChannelId id,float gain,float pan) noexcept {
        if(independent_.active()||!directFence_.permitted()||
           routeReconfiguring_.load(std::memory_order_acquire) ||
           diagnosticRoute_.load(std::memory_order_acquire)!=
               armix::diagnostics::Route::normal)return false;
        return dryRoutingLab_.setNativeBusMix(epoch,revision,id,gain,pan);
    }
    struct LoopbackPins {
        juce::String identity;
        juce::Array<int> inputs, outputs;
        int rate = 0, block = 0, inputOrdinal = -1, outputOrdinal = -1;
        int inputCount = 0, outputCount = 0;
        std::uint64_t epoch = 0;
    };

    std::optional<LoopbackPins> inspectLoopback(int input = -1, int output = -1)
    {
        if (independent_.active() || !directFence_.permitted() ||
            !dryRoutingLab_.channelIdPhysicalPcmActive() || !asioPinnedRegistration_.valid())
            return {};
        auto* device = deviceManager_.getCurrentAudioDevice();
        if (!device || device->getTypeName() != "ASIO" ||
            device->getName().containsIgnoreCase("ASIO4ALL"))
            return {};
        const auto epoch = dryRoutingLab_.epoch();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if (!armix::device::JuceActivePortSnapshot::capture(device, epoch, pins, fault))
            return {};
        const auto inputNames = device->getInputChannelNames();
        const auto main = dryRoutingLab_.acceptedMainCallbackPair();
        LoopbackPins info;
        info.epoch = epoch;
        const auto rate = device->getCurrentSampleRate();
        info.block = device->getCurrentBufferSizeSamples();
        if (rate < 44100 || rate > 192000 || std::floor(rate) != rate ||
            info.block < 16 || info.block > 2048 || epoch != dryRoutingLab_.epoch())
            return {};
        info.rate = static_cast<int>(rate);
        info.inputCount = pins.inputs.enabledCount;
        info.outputCount = pins.outputCount;
        for (int i = 0; i < info.inputCount; ++i)
            if (const int pin = pins.inputs.physicalIndex(i); pin >= 0 && pin < 64 &&
                pin < inputNames.size() && dryRoutingLab_.loopbackInputUnpatched(i))
                info.inputs.add(pin);
        for (const int i : main)
            if (const int pin = pins.outputPhysicalPort(i); pin >= 0 && pin < 64 &&
                pin < pins.outputNames.size())
                info.outputs.addIfNotAlreadyThere(pin);
        if (info.inputs.isEmpty() || info.outputs.isEmpty())
            return {};
        if (info.inputs.contains(input) && info.outputs.contains(output)) {
            info.inputOrdinal = pins.inputs.callbackIndex(input);
            info.outputOrdinal = output == pins.outputPhysicalPort(main[0]) ? main[0] : main[1];
            // Exact configured driver and physical pin scope. The raw probe
            // bypasses the mixer graph, FX, and compensating delays.
            juce::Array<juce::var> key;
            key.add("arsonmix.physical-loopback.v1");
            key.add(pins.typeName);
            key.add(pins.deviceName);
            key.add(juce::String(asioPinnedRegistration_.registryKey.c_str()));
            key.add(juce::String(asioPinnedRegistration_.canonicalClsid.c_str()));
            key.add(device->getActiveInputChannels().toString(16));
            key.add(device->getActiveOutputChannels().toString(16));
            key.add(info.rate);
            key.add(info.block);
            key.add(input);
            key.add(inputNames[input]);
            key.add(output);
            key.add(pins.outputNames[output]);
            info.identity = juce::JSON::toString(juce::var(key), true);
        }
        return info;
    }

    using Loopback = armix::diagnostics::PhysicalLoopback;
    bool beginLoopback(const LoopbackPins& pins)
    {
        if (pins.identity.isEmpty() || pins.epoch != dryRoutingLab_.epoch() ||
            !directFence_.permitted() || isOutputMuted() || secondaryOutput_.armed() ||
            masterMute_.load(std::memory_order_acquire) || handoff_.busy() ||
            routeReconfiguring_.load(std::memory_order_acquire) ||
            topologyPublicationMute_.load(std::memory_order_acquire) ||
            diagnosticRoute() != armix::diagnostics::Route::normal)
            return false;
        return loopback_.start(pins.rate, pins.block, pins.inputOrdinal, pins.outputOrdinal,
                               pins.inputCount, pins.outputCount, pins.epoch);
    }
    Loopback::State loopbackState() const noexcept { return loopback_.state(); }
    Loopback::Capture takeLoopback() { return loopback_.take(); }
    void cancelLoopback() noexcept { loopback_.requestCancel(); }

    bool dryRoutingLabActive() const noexcept {return dryRoutingLab_.active();}
    bool hasBoundMixerRoute() const noexcept {return dryRoutingLab_.hasExplicitRoute();}
    // CONTROL readback only; no additional hardware query or callback work.
    bool hasVerifiedMixerSource() const noexcept {
        return dryRoutingLab_.hasVerifiedNativeSources()||
            (dryRoutingLab_.hasExplicitRoute()&&!dryRoutingLab_.channelIdPhysicalPcmActive());
    }
    // An installed EXT path can be the only intended destination, even
    // with Browser/Player and no capture pins. A pending/failed worker
    // must not grant first-sound authorization.
    bool hasVerifiedExternalOutputIntent() const noexcept {
        if(dryRoutingLab_.hasVerifiedExternalOutputIntent())return true;
        if(!extWasapiOwnerCurrent())return false;
        return std::any_of(extWasapiAccepted_.begin(),extWasapiAccepted_.end(),[this](const auto& route){
            const auto* state=extWasapi_.state(route.choice);
            return state&&!state->opening&&state->error.isEmpty()&&
                (!state->speakerProtected||hasDlmsWasapiChoice(route.choice));
        });
    }
    // The shell control timer, not a status read or the RT callback, owns
    // async endpoint completion even when WebView and the DLMS tab are hidden.
    bool serviceDlmsEndpointControl() {
        const bool selected=pollExtWasapi();
        pollDlmsWasapi();
        return selected;
    }

    // CONTROL only: the existing callback watchdog owns this observation.
    // It is not a new RT fence or hardware authorization.
    void setDriverReadbackBlocked(bool blocked) noexcept { driverReadbackBlocked_=blocked; }
    // Cheap generation fence: never query a driver or assemble GUI status.
    std::uint64_t currentDeviceGeneration() const noexcept {
        return deviceStartCount_.load(std::memory_order_acquire);
    }
    juce::var status()
    {
        dryRoutingLab_.poll(); // off-RT reclaim after callback quiescence
        auto o = std::make_unique<juce::DynamicObject>();
        const bool dual = independent_.active();
        const auto startGeneration=deviceStartCount_.load();
        const auto stopGeneration=deviceStopCount_.load();
        const auto routeEpoch=dryRoutingLab_.epoch();
        const bool blocked=driverReadbackBlocked_;
        auto* d = blocked ? nullptr : (dual ? independent_.renderDevice()
                       : deviceManager_.getCurrentAudioDevice());
        auto* capture = blocked ? nullptr : (dual ? independent_.captureDevice() : d);
        const bool cached=blocked&&driverReadbackCache_.isObject()&&
            driverReadbackStart_==startGeneration&&driverReadbackStop_==stopGeneration&&
            driverReadbackEpoch_==routeEpoch;
        armix::rt::StandbyMeterMailbox::Frame standbyMeter{};
        const auto standbyTicket=discardClockTicket_;
        const auto* meter=primaryRenderClock_.standbyCurrent(standbyTicket)&&
            standbyMeters_.read(standbyTicket,standbyMeter)&&
            primaryRenderClock_.standbyCurrent(standbyTicket)?&standbyMeter:nullptr;
        auto nativeRoutingStatus = dryRoutingLab_.status(capture,meter);
        if(cached)nativeRoutingStatus.getDynamicObject()->setProperty("ports",
            driverReadbackCache_.getProperty("ports",{}));
        o->setProperty("driverReadbackStale",blocked);
        o->setProperty("driverReadbackCached",cached);
        o->setProperty ("dryRoutingLab", nativeRoutingStatus);
        // INT-1B: native DRY is an accepted DSP fact, NOT the legacy
        // dryTest_ UI flag (which only tracks operator intent).
        // Count installed/effectively processing inserts from the already
        // generated CONTROL readback. No extra render/FX scan on RT.
        const bool globalFxBypassed = dryRoutingLab_.globalFxBypassed();
        int installedNativeFx = 0, processingNativeFx = 0, sleepingNativeFx = 0;
        double nativeWorst=-1.;
        juce::String nativeWorstName,nativeWorstInstance;
        int nativeTimingLeases=0;
        int workloadMeasured=0,workloadOverBudget=0,workloadLegacyMeasured=0;
        int workloadReviewCount=0,workloadWindowLeases=0,workloadWindowOverBudgetLeases=0;
        juce::Array<juce::var> workloadReviews;
        std::array<std::uint64_t,32> reviewPriorities{};
        const auto recordReview=[&](const juce::String& name,const juce::String& identity,
                const juce::String& channel,bool sampledOnly,bool valid,
                std::uint64_t calls,std::uint64_t over,std::uint64_t worst,
                std::uint64_t observed,std::uint64_t silent,int latency,bool bypass,bool fault,
                armix::rt::FxWorkloadEvidence::Window window){
            if(window.valid){
                ++workloadWindowLeases;
                if(window.overBudget)++workloadWindowOverBudgetLeases;
            }
            const auto action=armix::rt::reviewFx(valid,calls,over,worst,observed,silent,latency,bypass,fault);
            if(action==armix::rt::FxReview::noEvidence||action==armix::rt::FxReview::keep)return;
            ++workloadReviewCount;
            // Keep the 32 highest-priority reviews, not merely the first
            // 32 channels in roster order. Stable ties preserve traversal.
            const auto priority=armix::rt::fxReviewPriority(action,window.valid?window.overBudget:0,
                window.valid?window.meanPermille:0,worst);
            int position=0;
            while(position<workloadReviews.size()&&reviewPriorities[static_cast<std::size_t>(position)]>=priority)++position;
            if(position>=32)return;
            if(workloadReviews.size()==32)workloadReviews.remove(31);
            for(int i=workloadReviews.size();i>position;--i)
                reviewPriorities[static_cast<std::size_t>(i)]=reviewPriorities[static_cast<std::size_t>(i-1)];
            reviewPriorities[static_cast<std::size_t>(position)]=priority;
            auto item=std::make_unique<juce::DynamicObject>();
            item->setProperty("name",name);item->setProperty("instance",identity);
            item->setProperty("channel",channel);
            item->setProperty("recommendation",armix::rt::fxReviewName(action));
            item->setProperty("sampledOnly",sampledOnly);
            item->setProperty("worstPermille",valid?juce::var(static_cast<double>(worst)):juce::var());
            item->setProperty("latencySamples",latency);
            item->setProperty("silentObservations",static_cast<double>(silent));
            item->setProperty("observations",static_cast<double>(observed));
            item->setProperty("windowValid",window.valid);
            item->setProperty("windowMeanPermille",window.valid?juce::var(static_cast<int>(window.meanPermille)):juce::var());
            item->setProperty("windowPeakPermille",window.valid?juce::var(static_cast<int>(window.peakPermille)):juce::var());
            item->setProperty("windowOverBudget",window.valid?juce::var(static_cast<int>(window.overBudget)):juce::var());
            workloadReviews.insert(position,juce::var(item.release()));
        };
        double workloadWorst=-1.;
        bool workloadWorstSampledOnly=false;
        juce::String workloadWorstName,workloadWorstInstance;
        int exactIdleCount=0, nativeLatentCount=0, nativeLatentBypassedCount=0, nativeMaxInsertLatency=0;
        juce::String nativeMaxLatencyName,nativeMaxLatencyInstance;
        bool nativeMaxLatencyBypassRequested=false;
        const auto accountInserts = [&] (const juce::var& inserts,
                                         bool rackBypassed,const juce::String& channel)
        {
            if (const auto* list = inserts.getArray())
                for (const auto& insert : *list)
                    if (insert.isObject())
                    {
                        ++installedNativeFx;
                        const bool measured=bool(insert.getProperty("workloadBudgetValid",false));
                        if(bool(insert.getProperty("dspTelemetryLive",false))){
                            const auto count=[&](const char* key){return static_cast<std::uint64_t>(
                                static_cast<double>(insert.getProperty(key,0.)));};
                            recordReview(insert.getProperty("name","").toString(),
                                insert.getProperty("instanceId","").toString(),channel,false,measured,
                                count("workloadObservedCalls"),count("workloadOverBudgetCalls"),
                                count("workloadWorstPermille"),count("workloadSilenceObserved"),
                                count("workloadSilentInOut"),static_cast<int>(insert.getProperty("latencySamples",0)),
                                globalFxBypassed||rackBypassed||bool(insert.getProperty("bypassed",false)),
                                bool(insert.getProperty("latencyChanged",false)),
                                {bool(insert.getProperty("workloadWindowValid",false)),
                                 static_cast<unsigned>(count("workloadWindowMeanPermille")),
                                 static_cast<unsigned>(count("workloadWindowPeakPermille")),
                                 static_cast<unsigned>(count("workloadWindowOverBudget"))});
                        }
                        if(measured){
                            ++workloadMeasured;
                            if(static_cast<double>(insert.getProperty("workloadOverBudgetCalls",0.))>0.)
                                ++workloadOverBudget;
                            const double ratio=static_cast<double>(insert.getProperty("workloadWorstPermille",0.));
                            if(ratio>workloadWorst){
                                workloadWorst=ratio;
                                workloadWorstSampledOnly=false;
                                workloadWorstName=insert.getProperty("name","").toString();
                                workloadWorstInstance=insert.getProperty("instanceId","").toString();
                            }
                        }
                        if(bool(insert.getProperty("dspTelemetryLive",false))){
                            const int samples=static_cast<int>(insert.getProperty("latencySamples",0));
                            const bool bypassRequested=globalFxBypassed||rackBypassed||
                                bool(insert.getProperty("bypassed",false));
                            if(samples>0){
                                ++nativeLatentCount;
                                if(bypassRequested)++nativeLatentBypassedCount;
                                if(samples>nativeMaxInsertLatency){
                                    nativeMaxInsertLatency=samples;
                                    nativeMaxLatencyName=insert.getProperty("name","").toString();
                                    nativeMaxLatencyInstance=insert.getProperty("instanceId","").toString();
                                    nativeMaxLatencyBypassRequested=bypassRequested;
                                }
                            }
                            if(!bypassRequested && bool(insert.getProperty("dspSleeping",false)) &&
                               insert.getProperty("dspIdlePolicy","").toString()=="NATIVE_EXACT_STATE")
                                ++exactIdleCount;
                        }
                        if(bool(insert.getProperty("dspTelemetryLive",false)) &&
                           static_cast<double>(insert.getProperty("dspProcessedBlocks",0.))>0.) {
                            ++nativeTimingLeases;
                            const auto worst=static_cast<double>(insert.getProperty("dspWorstUs",0.));
                            if(worst>nativeWorst){nativeWorst=worst;
                                nativeWorstName=insert.getProperty("name","").toString();
                                nativeWorstInstance=insert.getProperty("instanceId","").toString();}
                        }
                        if (!globalFxBypassed && !rackBypassed &&
                            !bool (insert.getProperty ("bypassed", false))) {
                            ++processingNativeFx; // historical effective-enabled count
                            if (bool(insert.getProperty("dspSleeping",false)))
                                ++sleepingNativeFx;
                        }
                    }
        };
        const auto bus = nativeRoutingStatus.getProperty ("nativeBus", {});
        if (bus.isObject())
        {
            const auto channelRows = bus.getProperty ("channels", {});
            if (const auto* channels = channelRows.getArray())
                for (const auto& channel : *channels)
                    accountInserts (
                        channel.getProperty ("inserts", {}),
                        bool (channel.getProperty ("fxRackBypassed", false)),
                        channel.getProperty("id","").toString());
        }
        else
        {
            const auto rackFlags =
                nativeRoutingStatus.getProperty ("fxRackBypassed", {});
            const auto* flags = rackFlags.getArray();
            const auto rackInstances =
                nativeRoutingStatus.getProperty ("fxInstances", {});
            if (const auto* racks = rackInstances.getArray())
                for (int lane = 0; lane < racks->size(); ++lane)
                    accountInserts ((*racks)[lane],
                        flags != nullptr && lane < flags->size()
                        && bool ((*flags)[lane]),juce::String(lane+1));
        }
        // Original Channel 1 vendor/Orbit inserts are one SHARED Graph
        // leased by the admitted ChannelId renderer, not ordinary entries
        // of nativeBus.channels[].inserts. Those entries are intentionally
        // zero for the external channel. Never report the live vendor rack
        // as DRY simply because its FX live in a distinct native lease.
        int externalCh1Installed = 0, externalCh1Processing = 0;
        const auto* acceptedExternal =
            dryRoutingLab_.acceptedOriginalCh1ExternalLeaseForControl();
        // Admit only OUR historical JUCE Graph callback. Future external
        // lease types must not be cast into Graph or falsely labeled DRY.
        const bool externalCh1Leased = acceptedExternal != nullptr &&
            acceptedExternal->render == &processOwnedChannelOne;
        const bool externalFxActivityComplete =
            !bool (nativeRoutingStatus.getProperty (
                "originalCh1GraphLeased", false)) || externalCh1Leased;
        if (externalCh1Leased)
        {
            const auto* acceptedGraph =
                static_cast<const Graph*> (acceptedExternal->context);
            const bool externalRackBypassed =
                acceptedGraph->rackBypassed.load (std::memory_order_acquire);
            for (int i = 0; i < acceptedGraph->count; ++i)
            {
                const int physical = acceptedGraph->physicalAt (i);
                if (!acceptedGraph->slots[physical].processor)
                    continue;
                ++externalCh1Installed;
                const auto evidence=acceptedGraph->workload[physical].snapshot();
                const bool measured=evidence.validRate&&evidence.calls>0;
                const auto identity="ch1-"+juce::String(static_cast<juce::int64>(
                    acceptedGraph->workloadGraphId))+"-"+juce::String(physical);
                const auto& slot=acceptedGraph->slots[physical];
                recordReview(slot.name,identity,"CH1_EXTERNAL",true,measured,
                    evidence.calls,evidence.overBudget,evidence.worstPermille,
                    evidence.silenceObserved,evidence.silentInOut,slot.latency,
                    globalFxBypassed||externalRackBypassed||
                        acceptedGraph->bypassFlags[physical].load(std::memory_order_acquire),false,
                    evidence.lastWindow);
                if(measured){
                    ++workloadMeasured;++workloadLegacyMeasured;
                    if(evidence.overBudget)++workloadOverBudget;
                    if(static_cast<double>(evidence.worstPermille)>workloadWorst){
                        workloadWorst=static_cast<double>(evidence.worstPermille);
                        workloadWorstSampledOnly=true;
                        workloadWorstName=slot.name;workloadWorstInstance=identity;
                    }
                }
                if (!globalFxBypassed && !externalRackBypassed &&
                    !acceptedGraph->bypassFlags[physical].load (
                        std::memory_order_acquire))
                    ++externalCh1Processing;
            }
            installedNativeFx += externalCh1Installed;
            processingNativeFx += externalCh1Processing;
        }
        o->setProperty("nativeFxWorstUs",nativeWorst>=0.?juce::var(nativeWorst):juce::var());
        o->setProperty("nativeFxWorstName",nativeWorstName);
        o->setProperty("nativeFxWorstInstance",nativeWorstInstance);
        o->setProperty("nativeFxTimingLeases",nativeTimingLeases);
        o->setProperty("nativeFxWorkloadMeasuredLeases",workloadMeasured);
        o->setProperty("nativeFxWorkloadOverBudgetLeases",workloadOverBudget);
        o->setProperty("nativeFxWorkloadWorstPermille",workloadWorst>=0.?juce::var(workloadWorst):juce::var());
        o->setProperty("nativeFxWorkloadWorstName",workloadWorstName);
        o->setProperty("nativeFxWorkloadWorstInstance",workloadWorstInstance);
        o->setProperty("nativeFxWorkloadWorstSampledOnly",workloadWorstSampledOnly);
        o->setProperty("nativeFxWorkloadLegacySampledLeases",workloadLegacyMeasured);
        o->setProperty("nativeFxWorkloadReviewCount",workloadReviewCount);
        o->setProperty("nativeFxWorkloadWindowLeases",workloadWindowLeases);
        o->setProperty("nativeFxWorkloadWindowOverBudgetLeases",workloadWindowOverBudgetLeases);
        o->setProperty("nativeFxWorkloadWindowProvenance",
            "LAST_COMPLETE_32_OBSERVATIONS_FRAME_WEIGHTED_NOT_TIME_WINDOW_OR_CURRENT_LOAD");
        o->setProperty("nativeFxWorkloadReviews",juce::var(workloadReviews));
        o->setProperty("nativeFxWorkloadProvenance",
            "NATIVE_ALL_CALLS_EXTERNAL_CH1_SPARSE_SAMPLES_WALL_TIME_VS_FRAMES_RATE_NOT_XRUN");
        o->setProperty("nativeExactIdleCount",exactIdleCount);
        // These are individual live native lease declarations, NOT the
        // end-to-end critical path or physical round trip. Bypass requests
        // preserve the accepted aligned PDC; no silent delay removal.
        o->setProperty("nativeLatentInsertCount",nativeLatentCount);
        o->setProperty("nativeLatentBypassRequestedCount",nativeLatentBypassedCount);
        o->setProperty("nativeMaxInsertLatencySamples",nativeLatentCount?juce::var(nativeMaxInsertLatency):juce::var());
        o->setProperty("nativeMaxInsertLatencyName",nativeMaxLatencyName);
        o->setProperty("nativeMaxInsertLatencyInstance",nativeMaxLatencyInstance);
        o->setProperty("nativeMaxInsertLatencyBypassRequested",nativeMaxLatencyBypassRequested);
        o->setProperty("nativeInsertLatencyProvenance","LIVE_NATIVE_DECLARED_INSERT_LATENCY_EXCLUDES_EXTERNAL_CH1_NOT_ROUND_TRIP");
        o->setProperty("nativeFxTimingProvenance","LIVE_NATIVE_INSERT_LIFETIME_WALL_US_EXCLUDES_EXTERNAL_CH1");
        o->setProperty("legacyFxTimingProvenance","LEGACY_GRAPH_SLOT_TIMING_NOT_NATIVE_INSERT_TIMING");
        o->setProperty ("nativeFxActivityComplete", externalFxActivityComplete);
        o->setProperty ("nativeExternalCh1Leased", externalCh1Leased);
        o->setProperty ("nativeExternalCh1InstalledCount", externalCh1Installed);
        o->setProperty ("nativeExternalCh1ProcessingCount", externalCh1Processing);
        o->setProperty ("nativeGlobalFxBypassed", globalFxBypassed);
        o->setProperty ("nativeFxInstalledCount", installedNativeFx);
        o->setProperty ("nativeFxProcessingCount", processingNativeFx);
        o->setProperty ("nativeFxSleepingCount", sleepingNativeFx);
        o->setProperty ("nativeFxIdleProvenance",
            "CHANNELID_INSERT_LEASE_CALLBACK_SLEEP_OBSERVATION_NOT_USER_BYPASS");
        o->setProperty ("nativeFxCountProvenance",
            "ACCEPTED_CHANNELID_PLUS_LEASED_EXTERNAL_CH1_SLOT_RACK_GLOBAL_BYPASS_NOT_dryTest");
        o->setProperty ("nativeFxGraphRevision",
            nativeRoutingStatus.getProperty ("revision", {}).toString());
        o->setProperty("waitingAsioInputs",dryRoutingLab_.waitingAsioInputCount());
        // NORMAL mode is never silently served by the legacy CH1 fallback.
        // This state is for operator feedback; it does not authorize output.
        o->setProperty ("productionRoutingState",
            dryRoutingLab_.hasExplicitRoute() ? "NATIVE_ROUTE_ACCEPTED"
            : dryRoutingLab_.ready() ? "NATIVE_UNPATCHED_SILENT"
            : dryRoutingLab_.active() ? "NATIVE_ROUTE_STALE_FAIL_SILENT"
            : "UNPATCHED_SILENT");
        o->setProperty ("connected", d != nullptr && capture != nullptr);
        // WASAPI virtual cable output is a second CLOCK only, not another
        // DSP graph. These metrics are real ASRC frames, not driver XRUNs.
        o->setProperty ("secondaryOutputReady",secondaryOutput_.ready());
        o->setProperty ("secondaryOutputSharedWithExt",secondaryOutput_.shared());
        o->setProperty ("secondaryOutputArmed",secondaryOutput_.armed());
        o->setProperty ("secondaryOutputFault",secondaryOutput_.faulted());
        o->setProperty ("secondaryOutputName",secondaryOutput_.name());
        o->setProperty ("secondaryOutputEndpointHash",secondaryOutput_.endpointHash());
        o->setProperty ("secondaryOutputRate",secondaryOutput_.rate());
        o->setProperty ("secondaryOutputBridgeMs",secondaryOutput_.targetMs());
        o->setProperty ("secondaryProgrammeSourceId",juce::String(std::to_string(
            secondaryProgrammeSource_.load(std::memory_order_acquire))));
        o->setProperty ("secondaryProgrammeSourceValid",secondaryProgrammeSourceValid());
        const auto programmeTicket=secondaryOutput_.captureProducerTicket();
        o->setProperty ("secondaryProgrammeSourceApplied",programmeTicket!=0&&
            secondaryProgrammeSourceValid()&&
            secondaryProgrammeAppliedTicket_.load(std::memory_order_acquire)==programmeTicket);
        const auto streamFifo=secondaryOutput_.status();
        o->setProperty ("secondaryOutputFrames",static_cast<double>(streamFifo.renderedFrames));
        o->setProperty ("secondaryOutputUnderflow",static_cast<double>(streamFifo.underflowFrames));
        o->setProperty ("secondaryOutputPriming",static_cast<double>(streamFifo.primingFrames));
        o->setProperty ("secondaryOutputOverflow",static_cast<double>(streamFifo.overflowFrames));
        o->setProperty ("secondaryOutputSubstitutedFrames",static_cast<double>(secondaryOutput_.substitutedFrames()));
        o->setProperty ("adaptiveClockActive", dual);
        o->setProperty ("adaptiveClockFaulted", dual && independent_.faulted());
        o->setProperty ("adaptiveClockMode", dual ? "INDEPENDENT_WASAPI_RENDER_MASTER" : "DIRECT");
        const auto backend = dual ? juce::String ("Windows Audio")
                                  : blocked ? (cached?driverReadbackCache_.getProperty("driver",{}).toString():juce::String{})
                                            : deviceManager_.getCurrentAudioDeviceType();
        o->setProperty ("directRouteAuthorized", directFence_.permitted());
        o->setProperty ("directRouteFault",
            armix::device::DirectRouteFence::reason (directFence_.fault()));
        o->setProperty ("directSuppressedFrames",
            static_cast<double> (directSuppressedFrames_.load (std::memory_order_relaxed)));
        o->setProperty ("directRouteProtection",
            "PINNED_BACKEND_AND_DRIVER_NAME_NOT_HARDWARE_ID");
        o->setProperty ("directRouteChannelMapGuard",
            "EXACT_ACTIVE_INPUT_AND_OUTPUT_CHANNEL_BITMASKS");
        o->setProperty ("asioRegistryAttestation", asioRegistrationScope_);
        o->setProperty ("asioRegistryIdentityProvenance",
            "WINDOWS_ASIO_REGISTRY_CLSID_NOT_PHYSICAL_HARDWARE_OR_OPEN_COM_OBJECT");
        const auto asioHash = armix::device::AsioRegistryIdentityProbe::diagnosticFingerprint (
            asioPinnedRegistration_);
        o->setProperty ("asioRegisteredClassHash", asioHash != 0
            ? juce::String::toHexString (static_cast<juce::int64> (asioHash))
            : juce::String());
        o->setProperty ("liveBackendClass", dual ? "WASAPI_BRIDGED_ASRC"
            : backend == "ASIO" ? "ASIO_DIRECT_ZERO_EXTRA_FIFO"
            : backend.startsWith ("Windows Audio") ? "WASAPI_DIRECT_ZERO_EXTRA_FIFO"
            : "OTHER_DIRECT");
        o->setProperty ("asioFirstBootEligible", !blocked&&firstRunVendorAsioEpoch_!=0&&firstRunVendorAsioEpoch_==dryRoutingLab_.epoch());
        o->setProperty ("startupFallbackReason", startupFallbackReason_);
        o->setProperty ("driverReportedInputLatencyFrames",
            capture ? juce::var (capture->getInputLatencyInSamples()) : juce::var());
        o->setProperty ("driverReportedOutputLatencyFrames",
            d ? juce::var (d->getOutputLatencyInSamples()) : juce::var());
        o->setProperty ("driverLatencyProvenance",
            "DRIVER_HINT_NOT_MEASURED_ROUND_TRIP");
        o->setProperty ("driver", dual ? juce::String("Windows Audio / dual independent clocks")
                                         : backend);
        o->setProperty ("captureRate", capture ? capture->getCurrentSampleRate() : 0.0);
        o->setProperty ("renderRate", d ? d->getCurrentSampleRate() : 0.0);
        o->setProperty ("device", d ? d->getName() : "No device");
        o->setProperty ("rate", d ? d->getCurrentSampleRate() : 0.0);
        o->setProperty ("buffer", d ? d->getCurrentBufferSizeSamples() : 0);
        o->setProperty ("monitor", monitor_.load());
        o->setProperty ("masterMute", masterMute_.load());
        o->setProperty ("masterMono", masterMono_.load (std::memory_order_relaxed));
        o->setProperty ("channelMute", channelMute_.load());
        o->setProperty ("channelPan", channelPan_.load());
        // Live controls are authoritative: never trust an old WebView localStorage fader/mute.
        o->setProperty ("channelDb", juce::Decibels::gainToDecibels (
            channelGain_.load (std::memory_order_relaxed), -60.f));
        o->setProperty ("masterDb", juce::Decibels::gainToDecibels (
            masterGain_.load (std::memory_order_relaxed), -60.f));
        o->setProperty ("masterLinear", masterGain_.load (std::memory_order_relaxed));
        o->setProperty ("dryTest", dryTest_.load());
        const auto route = diagnosticRoute();
        o->setProperty ("diagnosticRoute", armix::diagnostics::routeName (route));
        o->setProperty ("diagnosticTemporary", savedLiveSetup_.has_value());
        o->setProperty ("deviceGeneration", static_cast<double> (deviceStartCount_.load()));
        o->setProperty ("lateCallbackIntervals", static_cast<double> (lateCallbackIntervals_.load()));
        o->setProperty ("callbackCadenceProvenance",
            armix::rt::CallbackCadenceEvidence::provenance());
        o->setProperty ("callbackCadenceComparedIntervals",
            static_cast<double> (cadenceComparedIntervals_.load (std::memory_order_relaxed)));
        o->setProperty ("callbackCadenceClockRegressions",
            static_cast<double> (cadenceClockRegressions_.load (std::memory_order_relaxed)));
        o->setProperty ("callbackCadenceLastExpectedUs",
            static_cast<double> (cadenceLastExpectedUs_.load (std::memory_order_relaxed)));
        o->setProperty ("callbackCadenceGapThresholds", "SUGGESTIVE_1_5X_AND_2_3X_PREVIOUS_BLOCK_PERIOD");
        const auto renderScopeBefore=renderPressure_.scope();
        const auto pressure=renderPressure_.snapshot();
        o->setProperty("renderPressureWindowValid",pressure.valid);
        if(pressure.valid){
            o->setProperty("renderPressureWithinThenOnTime",static_cast<int>(pressure.withinThenOnTime));
            o->setProperty("renderPressureWithinThenLate",static_cast<int>(pressure.withinThenLate));
            o->setProperty("renderPressureOverThenOnTime",static_cast<int>(pressure.overThenOnTime));
            o->setProperty("renderPressureOverThenLate",static_cast<int>(pressure.overThenLate));
        }
        o->setProperty("renderPressureProvenance",
            "LAST_COMPLETE_64_ADJACENT_ARMED_NATIVE_RENDER_PAIRS_PREVIOUS_QUANTUM_NOT_CAUSAL_OR_XRUN");
        o->setProperty ("testOutputFrames", static_cast<double> (testOutputFrames_.load()));
        o->setProperty ("testCaptureFrames", static_cast<double> (testCaptureFrames_.load()));
        o->setProperty ("renderUnderrunSource", "UNAVAILABLE_THROUGH_CURRENT_JUCE_AUDIODEVICE");
        // AudioIODevice::getXRunCount is backend-specific, not comprehensive.
        // Pinned JUCE WASAPI reports input capture discontinuity flags only.
        const int reported = capture != nullptr ? capture->getXRunCount() : -1;
        o->setProperty ("backendXrunCount", reported >= 0 ? juce::var (reported) : juce::var());
        const auto type = backend;
        o->setProperty ("backendXrunMeaning", reported < 0 ? "UNAVAILABLE"
            : type.startsWith ("Windows Audio") ? "WASAPI_CAPTURE_DISCONTINUITIES_ONLY"
            : "DRIVER_DEFINED");
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        if(!blocked)deviceManager_.getAudioDeviceSetup (setup);
        o->setProperty ("inputDevice", dual && capture ? capture->getName() : setup.inputDeviceName);
        o->setProperty ("outputDevice", dual && d ? d->getName() : setup.outputDeviceName);
        o->setProperty ("deviceInputChannels", capture ? capture->getActiveInputChannels().countNumberOfSetBits() : 0);
        o->setProperty ("deviceOutputChannels", d ? d->getActiveOutputChannels().countNumberOfSetBits() : 0);
        // Control-only pin-mask evidence: matching channel COUNTS do not
        // imply the same physical ASIO pin assignment after a remap.
        o->setProperty ("activeInputMaskHex", capture ?
            capture->getActiveInputChannels().toString (16) : juce::String());
        o->setProperty ("activeOutputMaskHex", d ?
            d->getActiveOutputChannels().toString (16) : juce::String());
        o->setProperty ("callbackInputChannels", callbackInputs_.load());
        o->setProperty ("callbackOutputChannels", callbackOutputs_.load());
        o->setProperty ("callbackCount", static_cast<double> (callbackCount_.load()));
        o->setProperty ("callbackCompletedCount", static_cast<double> (directCallbackCount()));
        o->setProperty ("standbyOutputName",standbyOutputName());
        o->setProperty ("discardClockBlocks", static_cast<double> (discardClockBlocks_.load(std::memory_order_relaxed)));
        o->setProperty ("callbackDurationUs", static_cast<double> (lastCallbackUs_.load()));
        o->setProperty ("worstCallbackUs", static_cast<double> (worstCallbackUs_.load()));
        o->setProperty ("slowCallbackCount", static_cast<double> (slowCallbacks_.load()));
        o->setProperty ("overBudgetCount", static_cast<double> (overBudgetCallbacks_.load()));
        o->setProperty ("callbackGapCount", static_cast<double> (callbackGaps_.load()));
        o->setProperty ("worstCallbackGapUs", static_cast<double> (worstCallbackGapUs_.load()));
        o->setProperty ("worstPluginUs", static_cast<double> (worstPluginUs_.load()));
        o->setProperty ("deviceStartCount", static_cast<double> (deviceStartCount_.load()));
        o->setProperty ("deviceStopCount", static_cast<double> (deviceStopCount_.load()));
        juce::Array<juce::var> pluginTimings;
        for (int i = 0; i < graphOwned_->count; ++i)
        {
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty ("slot", i + 1);
            const int physical = graphOwned_->physicalAt (i);
            item->setProperty ("name", graphOwned_->slots[physical].name);
            item->setProperty ("lastUs", static_cast<double> (lastPluginUsBySlot_[physical].load()));
            item->setProperty ("worstUs", static_cast<double> (worstPluginUsBySlot_[physical].load()));
            pluginTimings.add (juce::var (item.release()));
        }
        o->setProperty ("pluginTimings", juce::var (pluginTimings));
        o->setProperty ("slowPluginCount", static_cast<double> (slowPlugins_.load()));
        o->setProperty ("periodUs", d && d->getCurrentSampleRate() > 0
            ? 1000000.0 * d->getCurrentBufferSizeSamples() / d->getCurrentSampleRate() : 0.0);
        o->setProperty ("performanceNote", "Over-budget and callback-gap counts are timing indicators, not driver-confirmed xruns.");
        auto histogram = realtimeHistogram_.snapshot();
        const auto renderScopeAfter=renderPressure_.scope();
        // Cumulative counters include diagnostic/muted work. Only difference
        // snapshots inside one uninterrupted armed native render segment.
        if(renderScopeBefore.token && renderScopeBefore==renderScopeAfter){
            o->setProperty("performanceRenderToken",juce::String(static_cast<juce::int64>(renderScopeAfter.token)));
            o->setProperty("performanceRenderEpoch",juce::String(static_cast<juce::int64>(renderScopeAfter.epoch)));
            o->setProperty("performanceRenderRevision",juce::String(static_cast<juce::int64>(renderScopeAfter.revision)));
        }
        o->setProperty ("callbackP95BudgetUpperPct", histogram.p95Ceiling < 0
            ? juce::var() : juce::var (histogram.p95Ceiling * 100.0));
        o->setProperty ("callbackP99BudgetUpperPct", histogram.p99Ceiling < 0
            ? juce::var() : juce::var (histogram.p99Ceiling * 100.0));
        o->setProperty ("callbackP95BeyondDeadline", histogram.p95Ceiling < 0);
        o->setProperty ("callbackP99BeyondDeadline", histogram.p99Ceiling < 0);
        o->setProperty ("callbackBudgetSamples", static_cast<double> (histogram.total));
        o->setProperty ("callbackTimingScope","RENDER_THROUGH_FINAL_OUTPUT_PUBLICATION_V2");
        // INT-1B: cumulative buckets enable true 1 Hz interval percentiles
        // without resetting/replacing RT atomics at ASIO device transitions.
        // The message thread alone allocates this 13-value readback array.
        // Never label these host callback timing buckets as hardware XRUNs.
        juce::Array<juce::var> budgetBuckets;
        for (const auto count : histogram.counts)
            budgetBuckets.add (static_cast<double> (count));
        o->setProperty ("callbackBudgetBuckets", juce::var (budgetBuckets));
        juce::Array<juce::var> phaseObserved,phaseOver;
        for(unsigned i=0;i<4;++i){
            phaseObserved.add(static_cast<double>(histogram.phaseObserved[i]));
            phaseOver.add(static_cast<double>(histogram.phaseOverBudget[i]));
        }
        o->setProperty("callbackModulo4Observed",juce::var(phaseObserved));
        o->setProperty("callbackModulo4OverBudget",juce::var(phaseOver));
        o->setProperty("callbackModulo4Provenance","MEASURED_RENDER_SEQUENCE_CUMULATIVE_BATCH64_NOT_DRIVER_XRUN");
        o->setProperty ("callbackBudgetBucketProvenance",
            "HOST_CALLBACK_BUDGET_CUMULATIVE_13_BUCKETS_NOT_DRIVER_RENDER_XRUN");
        o->setProperty ("inputPeak", inputPeak_.load());
        o->setProperty ("inputPeakProvenance", "RAW_PCM_BEFORE_HARDWARE_MUTE");
        // First Sound: JUCE supplies callback-COMPACT input channels.
        // Do not confuse indices with ASIO pin numbers. The GUI may map
        // them to driver labels only using same-epoch native enabled masks.
        // All arrays are assembled on control/status thread, never RT.
        juce::Array<juce::var> callbackPeaks, callbackSignalBlocks;
        const int observedPorts=juce::jlimit(0,armix::rt::CaptureBoundaryEvidence::maxObservedPorts,
            callbackInputs_.load(std::memory_order_relaxed));
        for (int c=0;c<observedPorts;++c) {
            callbackPeaks.add(captureBoundary_.portPeak(c));
            callbackSignalBlocks.add(static_cast<double>(captureBoundary_.portSignalBlocks(c)));
        }
        o->setProperty ("captureCallbackPeaks",juce::var(callbackPeaks));
        o->setProperty ("captureCallbackSignalBlocks",juce::var(callbackSignalBlocks));
        o->setProperty ("captureObservationBlocks",
            static_cast<double>(captureObservationBlocks_.load(std::memory_order_relaxed)));
        o->setProperty ("capturePortProvenance",
            "JUCE_COMPACT_CALLBACK_ORDER_RAW_BEFORE_ROUTING_AND_OUTPUT_MUTE");
        o->setProperty ("captureSignalBlocks",static_cast<double>(captureSignalBlocks_.load(std::memory_order_relaxed)));
        o->setProperty ("captureZeroHeadCandidateBlocks",static_cast<double>(captureBoundary_.candidateBlocks()));
        o->setProperty ("captureZeroHeadCandidateFrames",static_cast<double>(captureBoundary_.candidateFrames()));
        o->setProperty ("captureNonFiniteSamples",static_cast<double>(captureBoundary_.nonFiniteSamples()));
        o->setProperty ("captureZeroHeadProvenance",armix::rt::CaptureBoundaryEvidence::provenance());
        o->setProperty ("postFxPeak", postFxPeak_.load());
        o->setProperty ("peak", outputPeak_.load());
        o->setProperty ("peakLeft", outputPeakL_.load());
        o->setProperty ("peakRight", outputPeakR_.load());
        o->setProperty ("driverBufferPeakLeft",driverBufferPeakL_.load(std::memory_order_relaxed));
        o->setProperty ("driverBufferPeakRight",driverBufferPeakR_.load(std::memory_order_relaxed));
        o->setProperty ("driverOverrangeBlocks", static_cast<double>(driverOverrangeBlocks_.load(std::memory_order_relaxed)));
        o->setProperty ("driverBufferProvenance","JUCE_CALLBACK_OUTPUT_POST_GATE");
        o->setProperty ("mainTestLastPeak",mainTestPeak_.load(std::memory_order_relaxed));
        const auto loudness = masterLoudness_.read();
        const bool measuredDirect = !dual && loudness.state==armix::dsp::NativeMasterAnalysisTap::State::measured;
        o->setProperty ("masterAnalysisProvenance",
            measuredDirect ? "MEASURED_48K_BS1770_K_4X_FIR" : "UNSUPPORTED");
        o->setProperty("masterAnalysisState",dual?"UNSUPPORTED":
            armix::dsp::NativeMasterAnalysisTap::stateName(loudness.state));
        o->setProperty("masterAnalysisExecution","NON_REALTIME_SPSC_ANALYSIS_ONLY");
        o->setProperty("masterAnalysisGeneration",static_cast<double>(loudness.generation));
        o->setProperty("masterAnalysisProcessedFrames",static_cast<double>(loudness.processedFrames));
        o->setProperty("masterAnalysisPendingBlocks",static_cast<int>(loudness.pendingBlocks));
        o->setProperty("masterAnalysisDroppedFramesLifetime",static_cast<double>(loudness.droppedFramesLifetime));
        o->setProperty("masterAnalysisSegmentRestartsLifetime",static_cast<double>(loudness.segmentRestartsLifetime));
        if (measuredDirect && loudness.integratedValid)
            o->setProperty ("masterLufs", loudness.integratedLufs);
        if (measuredDirect && loudness.truePeakValid)
            o->setProperty ("masterDbtp", loudness.dbtp);
        o->setProperty ("latencySamples", dryRoutingLab_.channelIdPhysicalPcmActive()?
            dryRoutingLab_.nativePcmLatencySamples():totalLatency_.load());
        // Read-only evidence from the accepted MAIN/MONITOR and direct-tap timelines.
        const auto latencyPlan=dryRoutingLab_.nativePcmLatencyPlan();
        o->setProperty("nativeLatencyPlanValid",latencyPlan.valid);
        o->setProperty("nativeLatencyPlanRetiming",latencyPlan.retiming);
        if(latencyPlan.valid) {
            o->setProperty("nativeLatencyPlanProvenance","ACCEPTED_GRAPH_DECLARED_PDC_NOT_PHYSICAL_RTL");
            o->setProperty("nativeLatencyPlanAlignedSamples",latencyPlan.alignedSamples);
            o->setProperty("nativeLatencyPlanMainEarliestSamples",latencyPlan.mainEarliestSamples);
            o->setProperty("nativeLatencyPlanMainBeforeAlignment",latencyPlan.mainBeforeAlignment);
            o->setProperty("nativeLatencyPlanMainAlignmentPad",latencyPlan.alignedSamples-latencyPlan.mainBeforeAlignment);
            o->setProperty("nativeLatencyPlanHasMonitor",latencyPlan.hasMonitor);
            o->setProperty("nativeLatencyPlanMainIndependent",latencyPlan.mainIndependent);
            o->setProperty("nativeLatencyPlanMonitorIndependent",latencyPlan.monitorIndependent);
            o->setProperty("nativeLatencyPlanMonitorPolicy",
                latencyPlan.monitorPolicy==armix::mixer::MonitorLatencyPolicy::independent?
                    "INDEPENDENT_MONITOR":latencyPlan.monitorPolicy==armix::mixer::MonitorLatencyPolicy::monitorOnly?
                        "MONITOR_ONLY_ALIGNED":"GLOBAL_ALIGNED");
            if(latencyPlan.hasMonitor) {
                o->setProperty("nativeLatencyPlanMonitorBeforeAlignment",latencyPlan.monitorBeforeAlignment);
                o->setProperty("nativeLatencyPlanMonitorAlignmentPad",latencyPlan.monitorAlignmentPad());
                o->setProperty("nativeLatencyPlanMonitorOutputSamples",latencyPlan.monitorOutputSamples);
                o->setProperty("nativeLatencyPlanMonitorEarliestSamples",latencyPlan.monitorEarliestSamples);
                o->setProperty("nativeLatencyPlanMonitorIndependentSaving",latencyPlan.monitorIndependentSaving());
            }
            o->setProperty("nativeLatencyPlanPotentialDirectMax",latencyPlan.potentialDirectMaxSamples);
            if(latencyPlan.potentialDirectMaxTies) {
                o->setProperty("nativeLatencyPlanPotentialDirectChannel",
                    juce::String(static_cast<juce::int64>(latencyPlan.potentialDirectMaxChannel.value)));
                o->setProperty("nativeLatencyPlanPotentialDirectTies",static_cast<int>(latencyPlan.potentialDirectMaxTies));
            }
        }
        o->setProperty ("chainCount", graphOwned_->count);
        o->setProperty ("graphSwitchPending", handoff_.busy());
        o->setProperty ("completedGraphSwaps", static_cast<double> (completedSwaps_.load()));
        if (dual)
        {
            const auto clock = independent_.bridgeStatus();
            o->setProperty ("bridgeOccupancyFrames", static_cast<double> (clock.fillFrames));
            o->setProperty ("bridgeOverflowFrames", static_cast<double> (clock.overflowFrames));
            o->setProperty ("bridgeUnderflowFrames", static_cast<double> (clock.underflowFrames));
            o->setProperty ("bridgePrimingFrames", static_cast<double> (clock.primingFrames));
            o->setProperty ("bridgeNonFiniteCaptureSamples",
                static_cast<double> (clock.nonFiniteInputSamples));
            o->setProperty ("bridgeCorrectionPpm", clock.correctionPpm);
            o->setProperty ("bridgeTargetLatencyMs", independent_.bridgeTargetLatencyMs());
            o->setProperty ("bridgeEndpointIdentityVerification",
                "UNIQUE_WINDOWS_ID_PREFLIGHT_AND_POSTOPEN_NOT_ID_BOUND");
            o->setProperty ("bridgeCaptureEndpointIdHash", independent_.captureIdentityHash());
            o->setProperty ("bridgeRenderEndpointIdHash", independent_.renderIdentityHash());
            o->setProperty ("bridgeCaptureCallbacks", static_cast<double> (independent_.captureCallbacks()));
            o->setProperty ("bridgeRenderCallbacks", static_cast<double> (independent_.renderCallbacks()));
            o->setProperty ("bridgeNegotiationFault", independent_.formatFaultReason());
            o->setProperty ("bridgeNegotiationProtection",
                "FULL_CHANNEL_MASK_RATE_PERIOD_AT_START_PLUS_RT_CHANNEL_COUNT");
            const auto watch = independent_.streamWatchdogStatus();
            o->setProperty ("bridgeWatchdogFault",
                armix::device::IndependentStreamWatchdog::name (watch.stall));
            o->setProperty ("bridgeCaptureSilentMs", static_cast<double> (watch.captureSilentMs));
            o->setProperty ("bridgeRenderSilentMs", static_cast<double> (watch.renderSilentMs));
            o->setProperty ("bridgeWatchdogArmed", watch.armed);
            o->setProperty ("bridgeWatchdogThresholdMs",
                static_cast<double> (armix::device::IndependentStreamWatchdog::silenceThresholdMs));
            const auto continuity = independent_.continuityStatus();
            o->setProperty ("bridgeContinuityFault",
                armix::device::BridgeContinuityGate::name (continuity.fault));
            o->setProperty ("bridgeContinuityWindowReason",
                armix::device::BridgeContinuityGate::name (continuity.lastWindowFault));
            o->setProperty ("bridgeContinuityBadWindows",
                static_cast<int> (continuity.consecutiveBadWindows));
            o->setProperty ("bridgeContinuityLossBp",
                static_cast<int> (continuity.lossBasisPoints));
            o->setProperty ("bridgeContinuityWindowFrames",
                static_cast<double> (continuity.windowFrames));
        }
        // Preserve last observed identity/format/pins only for the exact
        // same device/route generation. Never replay xrun or latency receipts.
        static constexpr const char* hardwareKeys[]={"connected","driver","device",
            "captureRate","renderRate","rate","buffer","inputDevice","outputDevice",
            "deviceInputChannels","deviceOutputChannels","activeInputMaskHex",
            "activeOutputMaskHex","periodUs","liveBackendClass","asioFirstBootEligible"};
        if(cached){
            for(const auto* key:hardwareKeys)o->setProperty(key,driverReadbackCache_.getProperty(key,{}));
            // Existing accepted binding owns exact labels; reuse only for
            // identical last-observed hardware identity and format.
            if(!dual&&acceptedMixerBinding_&&directFence_.permitted()){
                const auto& b=*acceptedMixerBinding_;
                if(b.backend==o->getProperty("driver").toString()&&
                   b.capture==o->getProperty("inputDevice").toString()&&
                   b.playback==o->getProperty("outputDevice").toString()&&
                   b.inputMask==o->getProperty("activeInputMaskHex").toString()&&
                   b.outputMask==o->getProperty("activeOutputMaskHex").toString()&&
                   b.rate==static_cast<double>(o->getProperty("rate"))&&
                   b.frames==static_cast<int>(o->getProperty("buffer"))){
                    juce::Array<juce::var> inputs,outputs;
                    for(const auto& name:b.inputNames)inputs.add(name);
                    for(const auto& name:b.outputNames)outputs.add(name);
                    o->setProperty("cachedDriverInputNames",juce::var(inputs));
                    o->setProperty("cachedDriverOutputNames",juce::var(outputs));
                }
            }
        }else if(!blocked&&startGeneration==deviceStartCount_.load()&&
                 stopGeneration==deviceStopCount_.load()&&routeEpoch==dryRoutingLab_.epoch()){
            auto snapshot=std::make_unique<juce::DynamicObject>();
            for(const auto* key:hardwareKeys)snapshot->setProperty(key,o->getProperty(key));
            snapshot->setProperty("ports",nativeRoutingStatus.getProperty("ports",{}));
            driverReadbackCache_=juce::var(snapshot.release());
            driverReadbackStart_=startGeneration;driverReadbackStop_=stopGeneration;
            driverReadbackEpoch_=routeEpoch;
        }
        if(blocked&&!cached)o->setProperty("device","Device readback unavailable");
        return juce::var (o.release());
    }

private:
    std::vector<std::weak_ptr<armix::mixer::LiveChannelFxGraph::FxInstance>> midiBuiltinEdits_;
    // Message-thread presentation cache only; never used to authorize hardware.
    bool driverReadbackBlocked_=false;
    juce::var driverReadbackCache_;
    std::uint64_t driverReadbackStart_=0,driverReadbackStop_=0,driverReadbackEpoch_=0;
    armix::session::HardwareBinding readMixerBinding(juce::AudioIODevice& device) {
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager_.getAudioDeviceSetup(setup);
        return {deviceManager_.getCurrentAudioDeviceType(),setup.inputDeviceName,
                setup.outputDeviceName,device.getActiveInputChannels().toString(16),
                device.getActiveOutputChannels().toString(16),device.getCurrentSampleRate(),
                device.getCurrentBufferSizeSamples(),device.getInputChannelNames(),
                device.getOutputChannelNames()};
    }
    struct WasapiBinding {
        armix::device::EndpointIdentityPolicy::Selection endpoints;
        juce::String backend;
        juce::BigInteger inputs,outputs;
        juce::StringArray inputLabels,outputLabels;
        double rate=0.0;
        int frames=0;
        std::uint64_t epoch=0;

        bool samePinLayout(const WasapiBinding& other) const {
            return backend==other.backend && inputs==other.inputs && outputs==other.outputs &&
                inputLabels==other.inputLabels && outputLabels==other.outputLabels;
        }
        bool sameEndpoints(const WasapiBinding& other) const noexcept {
            return armix::device::EndpointIdentityPolicy::sameDirectIdentity(endpoints,other.endpoints);
        }
    };

    static std::optional<armix::device::EndpointIdentityPolicy::Selection> resolveDirectWasapiEndpoints(
        const juce::AudioDeviceManager::AudioDeviceSetup& setup) {
        using Guard=armix::device::WasapiEndpointIdentityGuard;
        if(setup.inputDeviceName.isEmpty()){
            if(!setup.inputChannels.isZero())return {};
            const auto render=Guard::resolveRender(setup.outputDeviceName);
            if(!render.ok())return {};
            return armix::device::EndpointIdentityPolicy::Selection{
                {},render.selection.name,{},render.selection.id};
        }
        const auto pair=Guard::resolve(setup.inputDeviceName,setup.outputDeviceName);
        if(!pair.ok())return {};
        return pair.selection;
    }
    std::optional<WasapiBinding> inspectWasapiBinding(bool requireAuthorized=true) {
        if(driverReadbackBlocked_)return {};
        auto* device=deviceManager_.getCurrentAudioDevice();
        if(!device || !device->isOpen() || independent_.active() ||
           (requireAuthorized&&!directFence_.permitted()) || !device->getTypeName().startsWith("Windows Audio"))
            return {};
        const auto epoch=dryRoutingLab_.epoch();
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager_.getAudioDeviceSetup(setup);
        const auto endpoints=resolveDirectWasapiEndpoints(setup);
        if(!endpoints)return {};
        const auto inputs=device->getActiveInputChannels();
        const auto outputs=device->getActiveOutputChannels();
        const auto rate=device->getCurrentSampleRate();
        const auto frames=device->getCurrentBufferSizeSamples();
        if(inputs!=setup.inputChannels || outputs!=setup.outputChannels ||
           outputs.countNumberOfSetBits()<2 ||
           !std::isfinite(rate) || rate<8000.0 || rate!=setup.sampleRate ||
           frames<16 || frames>LiveDryRoutingLab::Block::hardFrameLimit ||
           frames!=setup.bufferSize)return {};
        const auto inLabels=device->getInputChannelNames();
        const auto outLabels=device->getOutputChannelNames();
        const auto uniqueActiveLabels=[](const juce::BigInteger& mask,const juce::StringArray& labels) {
            juce::StringArray seen;
            for(int pin=mask.findNextSetBit(0);pin>=0;pin=mask.findNextSetBit(pin+1)) {
                if(pin>=labels.size() || labels[pin].isEmpty() || seen.contains(labels[pin]))
                    return false;
                seen.add(labels[pin]);
            }
            return true;
        };
        if(!uniqueActiveLabels(inputs,inLabels) || !uniqueActiveLabels(outputs,outLabels) ||
           dryRoutingLab_.epoch()!=epoch || deviceManager_.getCurrentAudioDevice()!=device ||
           (requireAuthorized&&!directFence_.permitted()))return {};
        return WasapiBinding{*endpoints,device->getTypeName(),inputs,outputs,
                             inLabels,outLabels,rate,frames,epoch};
    }

    // An intermediate OS fallback latches DIRECT closed. Inspect the returned
    // endpoint WITHOUT opening that gate; only the original stable MMDevice
    // IDs, pin layout and callback generation may restore the old fingerprint.
    // This never approves a new device or calls a driver open/close API.
    bool authorizeRetainedWasapiReturn() {
        if(!hasRetainedNativeSession() || !acceptedWasapiBinding_ ||
           !allOutputsDisarmed() || !attached_ || independent_.active() ||
           routeReconfiguring_.load(std::memory_order_acquire) || handoff_.busy() ||
           fxMovePhase_.load(std::memory_order_acquire)!=0 ||
           diagnosticRoute()!=armix::diagnostics::Route::normal)return false;
        const auto current=inspectWasapiBinding(false);
        if(!current || !acceptedWasapiBinding_->sameEndpoints(*current) ||
           !acceptedWasapiBinding_->samePinLayout(*current) ||
           current->epoch<=acceptedWasapiBinding_->epoch)return false;
        auto* device=deviceManager_.getCurrentAudioDevice();
        armix::device::JuceActivePortSnapshot pins;
        armix::device::JuceActivePortSnapshot::Fault fault{};
        if(!device || !armix::device::JuceActivePortSnapshot::capture(device,current->epoch,pins,fault) ||
           !dryRoutingLab_.matchesSessionDevice(pins) ||
           deviceManager_.getCurrentAudioDevice()!=device ||
           dryRoutingLab_.epoch()!=current->epoch)return false;
        // resumeExpected verifies the ORIGINAL fingerprint (not approve).
        // Physical MAIN remains gated until native rebind + PCM readback.
        return resumeVerifiedDirectRoute();
    }

    bool rebindRetainedWasapiSession(const WasapiBinding* offered=nullptr) {
        if(!acceptedWasapiBinding_ || !allOutputsDisarmed() || !attached_ ||
           routeReconfiguring_.load(std::memory_order_acquire) || handoff_.busy() ||
           fxMovePhase_.load(std::memory_order_acquire)!=0 ||
           diagnosticRoute_.load(std::memory_order_acquire)!=armix::diagnostics::Route::normal)
            return false;
        try {
            auto current=inspectWasapiBinding();
            if(!current || !acceptedWasapiBinding_->samePinLayout(*current))
                return false;
            if(offered) {
                if(offered->epoch!=current->epoch || offered->rate!=current->rate ||
                   offered->frames!=current->frames || !offered->sameEndpoints(*current) ||
                   !offered->samePinLayout(*current))
                    return false;
            } else if(!acceptedWasapiBinding_->sameEndpoints(*current))return false;
            const bool rateChanged=acceptedWasapiBinding_->rate!=current->rate;
            // The external CH1/Orbit rack is prepared by the device callback
            // rather than the retained ChannelId lease bank. Keep the same
            // policy for it as for other authored effects.
            if((rateChanged && graphOwned_->count>0) ||
               !dryRoutingLab_.rebindVerifiedDevice(acceptedWasapiBinding_->epoch,
                   current->epoch,current->frames,rateChanged))
                return false;
            if(auto* device=deviceManager_.getCurrentAudioDevice())
                acceptedMixerBinding_=readMixerBinding(*device);
            acceptedWasapiBinding_=std::move(current);
            return true;
        } catch(...) {return false;}
    }

    bool approveDirectRoute (
        const armix::device::AsioRegistrationPolicy::Identity* expectedAsio = nullptr)
    {
        auto* device=deviceManager_.getCurrentAudioDevice();
        if (device == nullptr || device->getActiveOutputChannels().isZero())
            return false;
        // JUCE BigInteger has no fixed 64-bit channel limit: preserve all
        // channel bits when locking an explicitly approved ASIO/WASAPI route.
        // Device setup/control thread only; NEVER run hashing in processBlock.
        const auto backend=device->getTypeName();
        const auto name=device->getName();
        const auto inputMask=device->getActiveInputChannels().toString (16);
        const auto outputMask=device->getActiveOutputChannels().toString (16);
        armix::device::AsioRegistrationPolicy::Identity candidate;
        if (backend != "ASIO" && expectedAsio != nullptr)return false;
        if (backend == "ASIO")
        {
            const auto selected = armix::device::AsioRegistryIdentityProbe::resolve (
                std::wstring (name.toWideCharPointer()));
            if (!selected.registration.ok() ||
                (expectedAsio != nullptr &&
                 !expectedAsio->sameDriverClass(selected.registration.identity)))
            {
                directFence_.suspend();
                asioRegistrationScope_ = !selected.registration.ok()
                    ? juce::String (armix::device::AsioRegistrationPolicy::reason (
                        selected.registration.error))
                    : juce::String ("SAVED_ASIO_DRIVER_REGISTRATION_CHANGED_DURING_OPEN");
                return false;
            }
            candidate = selected.registration.identity;
        }
        const bool approved = directFence_.approve (
            backend.toRawUTF8(), name.toRawUTF8(),
            inputMask.toRawUTF8(), outputMask.toRawUTF8());
        if (approved)
        {
            asioPinnedRegistration_ = std::move(candidate);
            asioRegistrationScope_ = backend == "ASIO"
                ? "POSTOPEN_REGISTERED_ASIO_DRIVER_CLASS_PINNED"
                : "NOT_ASIO";
        }
        return approved;
    }
    bool resumeVerifiedDirectRoute()
    {
        auto* device=deviceManager_.getCurrentAudioDevice();
        if (device == nullptr || device->getActiveOutputChannels().isZero())
            return false;
        const auto backend=device->getTypeName();
        const auto name=device->getName();
        const auto inputMask=device->getActiveInputChannels().toString (16);
        const auto outputMask=device->getActiveOutputChannels().toString (16);
        if (backend == "ASIO")
        {
            const auto selected = armix::device::AsioRegistryIdentityProbe::resolve (
                std::wstring (name.toWideCharPointer()));
            if (!selected.registration.ok() ||
                !asioPinnedRegistration_.sameDriverClass(selected.registration.identity))
                return false; // no new ASIO driver class without explicit user approval
        }
        else if (asioPinnedRegistration_.valid()) return false;
        return directFence_.resumeExpected (backend.toRawUTF8(), name.toRawUTF8(),
                                            inputMask.toRawUTF8(), outputMask.toRawUTF8());
    }
    static constexpr int maxFrames = 8192;
    armix::device::AsioPriorityDeviceManager deviceManager_;
    armix::device::DirectRouteFence directFence_;
    std::optional<armix::session::HardwareBinding> acceptedMixerBinding_;
    std::optional<WasapiBinding> acceptedWasapiBinding_; // CONTROL only
    std::optional<WasapiBinding> offeredWasapiBinding_;  // one explicit remap
    // Control-thread only; retain full class identity for exact comparison,
    // publish correlation HASH only. Never read registry in audio callback.
    armix::device::AsioRegistrationPolicy::Identity asioPinnedRegistration_;
    std::optional<armix::device::AsioRegistrationPolicy::Identity> startupAsioRetryIdentity_;
    juce::String asioRegistrationScope_ {"NONE"};
    std::atomic<std::uint64_t> directSuppressedFrames_ {0};
    juce::String startupFallbackReason_; // control-thread-only startup diagnostics
    std::uint64_t firstRunVendorAsioEpoch_=0;
    armix::device::JuceIndependentClockDevice independent_;
    armix::device::LiveSecondaryOutputDevice secondaryOutput_;
    using ExtWasapiBank=armix::device::ExtWasapiOutputBank;
    struct ExtWasapiRoute {
        std::uint64_t channel=0;
        ExtWasapiBank::Device device;
        ExtWasapiBank::Choice choice;
        juce::String error;
        std::uint64_t replaceAsioRevision=0;
        std::pair<int,int> replaceAsioPair{-1,-1};
        bool explicitSelection=false;
    };
    ExtWasapiBank extWasapi_;
    ExtWasapiBank::Choice secondaryExtChoice_; // CONTROL, exact reservation only
    std::vector<ExtWasapiRoute> extWasapiAccepted_,extWasapiPending_;
    std::vector<armix::session::StoredWasapiExternalOutput> extWasapiIntent_; // CONTROL only
    std::uint64_t extWasapiIntentOwner_=0,extWasapiIntentRevision_=0;
    std::uint64_t runtimeStateCheckpointRevision_=0; // CONTROL only
    juce::int64 extWasapiRetryAt_=0;
    bool extWasapiReconnectInventory_=false;

    void syncExtWasapiIntentOwner(){
        const auto workspace=dryRoutingLab_.programmeWorkspace();
        if(extWasapiIntentOwner_==workspace)return;
        extWasapiIntent_.clear();
        extWasapiIntentOwner_=workspace;
        ++extWasapiIntentRevision_;
        extWasapiRetryAt_=0;
        extWasapiReconnectInventory_=false;
    }
    void captureExtWasapiIntent(armix::session::MixerSessionDocument& doc) const {
        if(extWasapiIntentOwner_==dryRoutingLab_.programmeWorkspace())
            doc.wasapiExternalOutputs=extWasapiIntent_;
    }
    bool startExtWasapiRoute(armix::mixer::ChannelId channel,std::uint64_t ep,const ExtWasapiBank::Device& device,
            std::uint64_t replaceAsioRevision=0,std::pair<int,int> replaceAsioPair={-1,-1},
            bool explicitSelection=false){
        auto* primary=deviceManager_.getCurrentAudioDevice();
        if(!primary||!primary->isOpen())return false;
        const auto endpoint=juce::String(device.id.c_str());
        const bool protectedSpeaker=std::any_of(extWasapiIntent_.begin(),extWasapiIntent_.end(),
            [&](const auto& intent){return intent.endpointId==endpoint&&intent.speakerProtected;});
        const auto choice=extWasapi_.open(device,primary->getName(),ep,
            primary->getCurrentSampleRate(),primary->getCurrentBufferSizeSamples(),protectedSpeaker);
        if(!choice)return false;
        std::erase_if(extWasapiPending_,[channel](const auto& r){return r.channel==channel.value;});
        extWasapiPending_.push_back({channel.value,device,choice,{},replaceAsioRevision,replaceAsioPair,explicitSelection});
        extWasapiEpoch_=ep;
        extWasapiWorkspace_.store(dryRoutingLab_.programmeWorkspace(),std::memory_order_release);
        return true;
    }
    void rememberExtWasapiIntent(const ExtWasapiRoute& r){
        const auto endpoint=juce::String(r.device.id.c_str());
        auto previous=std::find_if(extWasapiIntent_.begin(),extWasapiIntent_.end(),
            [&](const auto& i){return i.channel.value==r.channel;});
        const auto* state=extWasapi_.state(r.choice);
        const bool protectedSpeaker=state&&state->speakerProtected;
        if(previous!=extWasapiIntent_.end()&&previous->endpointId==endpoint&&
           previous->speakerProtected==protectedSpeaker)return;
        armix::session::StoredWasapiExternalOutput next{{r.channel},endpoint,
            juce::String(r.device.name.c_str()).substring(0,256),protectedSpeaker};
        if(previous==extWasapiIntent_.end())extWasapiIntent_.push_back(std::move(next));
        else *previous=std::move(next);
        ++extWasapiIntentRevision_;
    }
    void retryStoredExtWasapi(){
#if JUCE_WINDOWS
        const auto ep=dryRoutingLab_.epoch();
        if(extWasapiIntent_.empty()||!dryRoutingLab_.nativeExtTopologyReady()||
           !directFence_.permitted()||!acceptedMixerBinding_)return;
        const auto needs=[&](const auto& wanted){
            if(!dryRoutingLab_.wasapiExtSourceEligible(wanted.channel))return false;
            if(std::any_of(extWasapiPending_.begin(),extWasapiPending_.end(),
                [&](const auto& r){return r.channel==wanted.channel.value&&r.error.isEmpty();}))return false;
            return std::none_of(extWasapiAccepted_.begin(),extWasapiAccepted_.end(),[&](const auto& r){
                if(r.channel!=wanted.channel.value||juce::String(r.device.id.c_str())!=wanted.endpointId)return false;
                const auto* state=extWasapi_.state(r.choice);
                return state&&state->error.isEmpty()&&!state->opening;
            });
        };
        if(std::none_of(extWasapiIntent_.begin(),extWasapiIntent_.end(),needs))return;
        if(extWasapiReconnectInventory_){
            const auto inventory=extWasapi_.inventory();
            if(!inventory)return;
            extWasapiReconnectInventory_=false;
            for(const auto& wanted:extWasapiIntent_){
                if(!needs(wanted))continue;
                const auto device=std::find_if(inventory->devices.begin(),inventory->devices.end(),[&](const auto& d){
                    return juce::String(d.id.c_str())==wanted.endpointId&&extWasapiEndpointAllowed(d);
                });
                if(device!=inventory->devices.end())startExtWasapiRoute(wanted.channel,ep,*device);
            }
            return;
        }
        const auto now=juce::Time::getMillisecondCounterHiRes();
        if(now<extWasapiRetryAt_)return;
        extWasapiRetryAt_=static_cast<juce::int64>(now)+5000;
        extWasapiReconnectInventory_=true;
        scanExtWasapi();
#endif
    }
    std::uint64_t extWasapiEpoch_=0,extWasapiInventoryEpoch_=0; // CONTROL
    std::atomic<std::uint64_t> extWasapiWorkspace_{0};
    bool extWasapiOwnerCurrent()const noexcept {
        return extWasapiEpoch_&&extWasapiEpoch_==dryRoutingLab_.epoch()&&
            extWasapiWorkspace_.load(std::memory_order_acquire)==dryRoutingLab_.programmeWorkspace();
    }
    bool extWasapiEndpointAllowed(const ExtWasapiBank::Device& d,bool migrateMonitor=false) const {
        if(!d.valid()||!acceptedMixerBinding_||!directFence_.permitted()||independent_.active()||
           (!migrateMonitor&&secondaryOutput_.endpointId()==d.id&&!secondaryOutput_.shared()))return false;
        if(acceptedWasapiBinding_&&acceptedWasapiBinding_->epoch==dryRoutingLab_.epoch()&&
           acceptedWasapiBinding_->endpoints.renderId==d.id)return false;
        const auto label=juce::String(d.name.c_str());
        return acceptedMixerBinding_->playback!=label&&
            !knownVirtualCableFeedbackPair(acceptedMixerBinding_->capture,label);
    }
    bool publishExtWasapi(std::uint64_t ep,const std::vector<ExtWasapiRoute>& routes){
        std::vector<ExtWasapiBank::Mix::Route> next;
        next.reserve(routes.size());
        std::array<std::pair<ExtWasapiBank::Choice,unsigned>,ExtWasapiBank::Mix::maxSpeakerLanes> speakers{};
        for(unsigned i=0;i<speakers.size();++i){
            const auto& route=dlmsWasapiRoutes_[i];
            const auto* state=extWasapi_.state(route.choice);
            if(state&&state->epoch==ep&&!state->opening&&state->error.isEmpty())
                speakers[i]={route.choice,route.side};
        }
        for(const auto& r:routes){
            const auto* state=extWasapi_.state(r.choice);
            if(state&&state->error.isEmpty()&&!state->opening&&
               (!state->speakerProtected||hasDlmsWasapiChoice(r.choice)))
                next.push_back({r.channel,r.choice.slot});
        }
        const auto monitorGeneration=secondaryOutput_.shared()&&
            (!secondaryProtectedMonitor_.load(std::memory_order_acquire)||hasDlmsWasapiChoice(secondaryExtChoice_))
                ?secondaryOutput_.captureProducerTicket():0;
        return extWasapi_.install(ep,next,{},secondaryExtChoice_,monitorGeneration,speakers);
    }
    void resetExtWasapi(){
        if(secondaryOutput_.shared())secondaryOutput_.invalidateSource();
        secondaryExtChoice_={};
        secondaryProtectedMonitor_.store(false,std::memory_order_release);
        extWasapiWorkspace_.store(0,std::memory_order_release);
        extWasapiEpoch_=0;
        extWasapiAccepted_.clear();extWasapiPending_.clear();extWasapi_.clear();
        dlmsWasapiRoutes_={};dlmsWasapiPending_.reset();
    }
    void releaseUnusedExtWasapi(){
        for(unsigned slot=0;slot<ExtWasapiBank::Mix::maxEndpoints;++slot){
            const auto used=[slot](const auto& r){return r.choice.slot==slot&&r.error.isEmpty();};
            if((secondaryOutput_.shared()&&secondaryOutput_.ready()&&secondaryExtChoice_&&secondaryExtChoice_.slot==slot)||
               (std::any_of(dlmsWasapiRoutes_.begin(),dlmsWasapiRoutes_.end(),
                   [slot](const auto& r){return r.choice&&r.choice.slot==slot;}))||
               (dlmsWasapiPending_&&dlmsWasapiPending_->choice.slot==slot))continue;
            if(std::none_of(extWasapiAccepted_.begin(),extWasapiAccepted_.end(),used)&&
               std::none_of(extWasapiPending_.begin(),extWasapiPending_.end(),used))
                extWasapi_.close(slot);
        }
    }
    bool pollExtWasapi(){
        bool explicitRouteInstalled=false;
#if JUCE_WINDOWS
        if(const auto ep=dryRoutingLab_.epoch();ep&&attached_&&acceptedMixerBinding_&&
           directFence_.permitted()&&extWasapiInventoryEpoch_!=ep){
            extWasapiInventoryEpoch_=ep;
            scanExtWasapi(); // one asynchronous inventory warmup on each clock epoch
        }
#endif
        extWasapi_.poll();
        if(secondaryOutput_.shared()&&secondaryOutput_.ready()){
            const auto* state=extWasapi_.state(secondaryExtChoice_);
            const bool pending=dlmsWasapiPending_&&dlmsWasapiPending_->monitor&&
                dlmsWasapiPending_->choice.request==secondaryExtChoice_.request&&
                dlmsWasapiPending_->choice.slot==secondaryExtChoice_.slot;
            if(!pending&&(!state||state->opening||state->error.isNotEmpty()||
                (state->speakerProtected&&!hasDlmsWasapiChoice(secondaryExtChoice_))))
                secondaryOutput_.invalidateSource();
        }
        if(!extWasapiOwnerCurrent()&&extWasapiEpoch_)resetExtWasapi();
        syncExtWasapiIntentOwner();
        if(!extWasapiIntent_.empty()&&dryRoutingLab_.nativeExtTopologyReady()&&
           std::erase_if(extWasapiIntent_,[this](const auto& wanted){
               return !dryRoutingLab_.wasapiExtIntentEligible(wanted.channel);
           }))++extWasapiIntentRevision_;
        retryStoredExtWasapi();
        if(!extWasapiOwnerCurrent())return false;
        auto retained=extWasapiAccepted_;
        std::erase_if(retained,[this](const auto& r){return !dryRoutingLab_.wasapiExtSourceEligible({r.channel});});
        if(retained.size()!=extWasapiAccepted_.size()&&publishExtWasapi(extWasapiEpoch_,retained))
            extWasapiAccepted_=std::move(retained);
        for(auto& r:extWasapiPending_){
            if(r.error.isNotEmpty())continue;
            const bool replacing=r.replaceAsioRevision!=0;
            if(!dryRoutingLab_.wasapiExtSourceEligible({r.channel},replacing)||!extWasapiEndpointAllowed(r.device)||
               (replacing&&(!nativeTopologyMatches(extWasapiEpoch_,r.replaceAsioRevision)||
                  dryRoutingLab_.assignedAsioExtPair({r.channel})!=r.replaceAsioPair))){
                r.error="EXT: channel or playback device changed";continue;
            }
            const auto* state=extWasapi_.state(r.choice);
            if(!state){r.error="EXT: playback request superseded";continue;}
            if(state->opening)continue;
            if(state->error.isNotEmpty()){r.error=state->error;continue;}
            auto next=extWasapiAccepted_;
            std::erase_if(next,[&](const auto& a){return a.channel==r.channel;});
            next.push_back(r);
            if(!publishExtWasapi(extWasapiEpoch_,next))continue;
            if(replacing){
                // The new worker is ready and its map published but the PCM
                // tap is suppressed until the actual ASIO fade completes.
                const auto error=dryRoutingLab_.setExternalOutput({r.channel},extWasapiEpoch_,
                    r.replaceAsioRevision,-1,-1,true,nullptr);
                if(error.isNotEmpty()){
                    r.error=error;
                    (void)publishExtWasapi(extWasapiEpoch_,extWasapiAccepted_);
                    continue;
                }
            }
            extWasapiAccepted_=std::move(next);
            rememberExtWasapiIntent(r);
            explicitRouteInstalled|=r.explicitSelection&&
                (!state->speakerProtected||hasDlmsWasapiChoice(r.choice));
            r.channel=0;
        }
        std::erase_if(extWasapiPending_,[](const auto& r){return r.channel==0;});
        releaseUnusedExtWasapi();
        return explicitRouteInstalled;
    }
    struct PendingProtectedMonitor {
        juce::String name;
        std::wstring endpoint;
        std::uint64_t serial=0,workspace=0;
        bool armed=false,wasStandalone=false;
    };
    std::uint64_t secondarySelectionSerial_=0; // CONTROL only
    std::atomic<bool> secondaryProtectedMonitor_{false};
    bool monitorSelectionCurrent(const PendingProtectedMonitor& m,std::uint64_t epoch)const noexcept {
        return m.serial==secondarySelectionSerial_&&epoch==dryRoutingLab_.epoch()&&
               m.workspace==dryRoutingLab_.programmeWorkspace();
    }
    void restoreUnpatchedMonitor(const PendingProtectedMonitor& m,std::uint64_t epoch){
        if(!monitorSelectionCurrent(m,epoch))return;
        if(!m.wasStandalone){secondaryOutput_.invalidateSource();return;}
        const auto restored=connectSecondaryOutput(m.name,m.endpoint);
        if(restored.isEmpty()&&m.armed)(void)armSecondaryOutput(true);
    }
    struct DlmsWasapiPending {
        ExtWasapiBank::Choice choice;
        std::uint64_t epoch=0,revision=0;
        std::string id,identity;
        juce::String label;
        DlmsWasapiDevice target;
        int side=0,lane=0;double rate=0.;bool mute=false,routeInstalled=false;
        std::optional<PendingProtectedMonitor> monitor;
    };
    struct DlmsWasapiFailure {std::string id;juce::String label;};
    std::optional<DlmsWasapiPending> dlmsWasapiPending_;
    std::optional<DlmsWasapiFailure> dlmsWasapiFailed_;
    struct DlmsWasapiRoute {
        ExtWasapiBank::Choice choice;
        DlmsWasapiDevice target;
        unsigned side=0;
        std::string identity;
    };
    static_assert(LiveDryRoutingLab::DlmsStage::extraChannels==ExtWasapiBank::Mix::maxSpeakerLanes);
    std::array<DlmsWasapiRoute,ExtWasapiBank::Mix::maxSpeakerLanes> dlmsWasapiRoutes_{};
    bool hasDlmsWasapiChoice(ExtWasapiBank::Choice choice)const noexcept{
        return choice&&std::any_of(dlmsWasapiRoutes_.begin(),dlmsWasapiRoutes_.end(),
            [&](const auto& r){return r.choice.slot==choice.slot&&r.choice.request==choice.request;});
    }
    juce::String dlmsWasapiNotice_;
    armix::lms::LocalOutputIntents dlmsLocalIntents_;
    std::unordered_set<std::string> dlmsRecallAttempted_;
    std::uint64_t dlmsLocalRevision_=0,dlmsRecallEpoch_=0;
    void rememberDlmsOutput(const std::string& id,DlmsOutputIntent value){
        const auto it=dlmsLocalIntents_.find(id);
        if(it!=dlmsLocalIntents_.end()&&it->second==value)return;
        dlmsLocalIntents_[id]=std::move(value);++dlmsLocalRevision_;
    }
    void rememberDlmsWasapi(const std::string& id,const DlmsWasapiDevice& d,int side,bool mute){
        rememberDlmsOutput(id,{DlmsOutputIntent::Type::wasapi,juce::String(d.name.c_str()),
            juce::String(d.id.c_str()),{},side,mute});
    }
    juce::String dlmsDirectIdentity()const {
        if(!acceptedMixerBinding_)return {};
        if(acceptedMixerBinding_->backend=="ASIO"&&asioPinnedRegistration_.valid())
            return "ASIO|"+juce::String(asioPinnedRegistration_.registryKey.c_str())+"|"+
                juce::String(asioPinnedRegistration_.canonicalClsid.c_str());
        if(acceptedMixerBinding_->backend.startsWith("Windows Audio")&&acceptedWasapiBinding_&&
           acceptedWasapiBinding_->epoch==dryRoutingLab_.epoch())
            return "WASAPI|"+juce::String(acceptedWasapiBinding_->endpoints.renderId.c_str());
        return {};
    }
    std::array<std::array<float,LiveDryRoutingLab::Block::hardFrameLimit>,ExtWasapiBank::Mix::maxSpeakerLanes> dlmsWasapiScratch_{};
    // CONTROL only: a physical WASAPI endpoint must have one PCM owner.
    bool dlmsOwnsWasapiEndpoint(const juce::String& label,const std::wstring& id)const {
        const auto matches=[&](const DlmsWasapiDevice& device){
            return device.valid()&&(!id.empty()?device.id==id:
                (label.isNotEmpty()&&label==juce::String(device.name.c_str())));
        };
        return (dlmsWasapiPending_&&matches(dlmsWasapiPending_->target))||
            std::any_of(dlmsWasapiRoutes_.begin(),dlmsWasapiRoutes_.end(),[&](const auto& r){return matches(r.target);});
    }
    void clearDlmsWasapiEndpoint(){
        dlmsWasapiPending_.reset();dlmsWasapiFailed_.reset();
        dlmsWasapiRoutes_={};dlmsWasapiNotice_.clear();
        if(extWasapiOwnerCurrent())publishExtWasapi(extWasapiEpoch_,extWasapiAccepted_);
        releaseUnusedExtWasapi();
    }
    void clearFailedDlmsWasapi(const std::string& id){
        if(dlmsWasapiFailed_&&dlmsWasapiFailed_->id==id){
            dlmsWasapiFailed_.reset();dlmsWasapiNotice_.clear();
        }
    }
    void cancelPendingDlmsWasapi(const std::string& id){
        if(dlmsWasapiPending_&&dlmsWasapiPending_->id==id){
            auto p=std::move(*dlmsWasapiPending_);dlmsWasapiPending_.reset();dlmsWasapiNotice_.clear();
            releaseUnusedExtWasapi();
            if(p.monitor)restoreUnpatchedMonitor(*p.monitor,p.epoch);
        }
        clearFailedDlmsWasapi(id);
    }
    void dropUnusedDlmsWasapi(){
        if(dlmsWasapiPending_)return;
        const auto first=dryRoutingLab_.dlmsAuxFirstOrdinal();
        const auto& routes=dryRoutingLab_.dlmsRoutes();
        bool changed=false;
        for(unsigned i=0;i<dlmsWasapiRoutes_.size();++i){
            auto& route=dlmsWasapiRoutes_[i];
            if(route.choice&&(first<0||std::none_of(routes.begin(),routes.end(),[&](const auto& r){
                return r.ordinal==first+int(i)&&r.identity==route.identity;
            }))){route={};changed=true;}
        }
        if(changed){
            if(extWasapiOwnerCurrent())publishExtWasapi(extWasapiEpoch_,extWasapiAccepted_);
            releaseUnusedExtWasapi();
        }
    }
    bool installDlmsWasapiLanes(const DlmsWasapiPending& p,std::uint64_t stamp){
        std::array<int,ExtWasapiBank::Mix::maxSpeakerLanes> refreshed{};
        unsigned count=0;
        for(unsigned i=0;i<dlmsWasapiRoutes_.size();++i)
            if(int(i)!=p.lane&&dlmsWasapiRoutes_[i].target.id==p.target.id)
                refreshed[count++]=int(i);
        if(!dryRoutingLab_.setDlmsAuxRoute(p.revision,p.epoch,p.rate,p.id,p.lane,p.identity,p.mute,stamp,
                std::span<const int>(refreshed.data(),count)))return false;
        for(unsigned i=0;i<count;++i)dlmsWasapiRoutes_[static_cast<unsigned>(refreshed[i])].choice=p.choice;
        return true;
    }
    void pollDlmsWasapi() {
        if(!dlmsWasapiPending_){dropUnusedDlmsWasapi();return;}
        const auto* state=extWasapi_.state(dlmsWasapiPending_->choice);
        if(state&&state->opening)return;
        auto p=std::move(*dlmsWasapiPending_);dlmsWasapiPending_.reset();
        if(!state||state->error.isNotEmpty()||!dlmsCanSelectWasapi()||p.epoch!=dryRoutingLab_.epoch()||
           (!p.routeInstalled&&!installDlmsWasapiLanes(p,state->speakerStamp))){
            dlmsWasapiFailed_=DlmsWasapiFailure{p.id,p.label};
            const auto reason=state&&state->error.isNotEmpty()?state->error:juce::String("Output changed; select it again");
            dlmsWasapiNotice_=p.label+": "+reason;
            releaseUnusedExtWasapi();
            if(p.monitor)restoreUnpatchedMonitor(*p.monitor,p.epoch);
            return;
        }
        dlmsWasapiRoutes_[static_cast<unsigned>(p.lane)]={p.choice,p.target,static_cast<unsigned>(p.side),p.identity};
        p.routeInstalled=true;
        if(p.monitor&&p.monitor->wasStandalone&&monitorSelectionCurrent(*p.monitor,p.epoch)&&
           !secondaryOutput_.ready()){
            secondaryOutput_.openShared(p.monitor->name,p.monitor->endpoint,0.);
            secondaryExtChoice_=p.choice;
            secondaryProtectedMonitor_.store(true,std::memory_order_release);
            if(p.monitor->armed&&secondaryResumeReady()&&secondaryProgrammeSourceValid())
                (void)secondaryOutput_.arm(true);
        }
        if(!publishExtWasapi(p.epoch,extWasapiAccepted_)){
            // No successful receipt until both DSP and exact sink ticket are installed.
            dlmsWasapiPending_=p;
            return;
        }
        rememberDlmsWasapi(p.id,p.target,p.side,p.mute);
        const auto endpoint=juce::String(p.target.id.c_str());
        for(auto& intent:extWasapiIntent_)if(intent.endpointId==endpoint&&!intent.speakerProtected){
            intent.speakerProtected=true;++extWasapiIntentRevision_;
        }
        releaseUnusedExtWasapi();
        dlmsWasapiNotice_.clear();
    }
    armix::mixer::DynamicProgrammeBlock secondaryProgrammePcm_; // primary callback lease
    std::atomic<std::uint64_t> secondaryProgrammeSource_{0},secondaryProgrammeEpoch_{0},
        secondaryProgrammeWorkspace_{0},secondaryProgrammeAppliedTicket_{0};
    void refreshStandbyMute() noexcept {
        standbyOutput_.setContentMuted(standbyOperatorHold_.load(std::memory_order_acquire)||
            masterMute_.load(std::memory_order_acquire)||!mainOutputIntent_.desired());
    }
    void revokeStandbyOutput() noexcept {
        standbyOutputClock_.store(0,std::memory_order_release);
        standbyOutput_.invalidateSource(); // atomics only, no worker join/device call
    }
    void stopStandbyOutput() {
        revokeStandbyOutput();
        if(standbyOpenSerial_)standbyOutput_.clear();
        standbyOpenSerial_=0;
        standbyStatus_.clear();
    }
    void publishStandbyOutput(int n) noexcept {
        const auto clock=standbyOutputClock_.load(std::memory_order_acquire);
        if(!primaryRenderClock_.standbyCurrent(clock))return;
        const auto ticket=standbyOutput_.capture(clock);
        if(!ticket)return;
        standbyEnvelope_.process(clock,ticket,discardRate_.load(std::memory_order_relaxed),
            masterGain_.load(std::memory_order_relaxed),masterMono_.load(std::memory_order_relaxed),
            discardScratch_.left.data(),discardScratch_.right.data(),n);
        if(primaryRenderClock_.standbyCurrent(clock)&&
           standbyOutputClock_.load(std::memory_order_acquire)==clock)
            standbyOutput_.publish(clock,ticket,discardScratch_.left.data(),discardScratch_.right.data(),n);
    }
    armix::device::DlmsWasapiSink standbyOutput_;
    StandbyEndpoint standbySelection_,temporaryStandbySelection_; // CONTROL only
    std::uint64_t temporaryStandbyClock_=0;
    bool discardFxSafe_=false;
    juce::String standbyStatus_;
    std::uint64_t standbyOpenSerial_=0;
    armix::device::StandbyPlaybackAttempt standbyAttempt_;
    std::atomic<std::uint64_t> standbyOutputClock_{0};
    std::atomic<bool> standbyOperatorHold_{true};
    std::atomic<std::uint64_t> standbyPadEpoch_{0},standbyPadRendered_{0};
    armix::device::StandbyPlaybackEnvelope standbyEnvelope_; // discard worker only
    armix::rt::PrimaryRenderClock primaryRenderClock_;
    LiveDryRoutingLab::DiscardScratch discardScratch_{};
    armix::rt::StandbyMeterMailbox standbyMeters_;
    armix::rt::DiscardRenderWorker discardWorker_;
    std::atomic<unsigned> discardRate_{0},discardFrames_{0};
    std::atomic<std::uint64_t> discardClockBlocks_{0},discardRenderedTicket_{0};
    std::uint64_t discardClockTicket_=0; // CONTROL only
    armix::editor::RecorderService audioEditorRecorder_;
    std::unique_ptr<armix::editor::RecorderService> soundPadRecorder_;
    std::atomic<armix::editor::RecorderService*> soundPadRecorderRt_{nullptr};
    armix::editor::PreviewTransport audioEditorPreview_;
    armix::editor::MainAuditionMix editorMainMix_;
    std::array<std::array<float,maxFrames>,2> editorPreviewScratch_{};
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> savedDirectSetup_;
    juce::AudioPluginFormatManager formats_;
    // Strong ownership stays on CONTROL. The admitted native ChannelId
    // snapshot may retain exactly this Graph while the vendor plugin, Show
    // state and editor remain alive through an in-flight callback.
    // Handoff still publishes Graph* atomically; no shared_ptr on AUDIO.
    std::shared_ptr<Graph> graphOwned_ {std::make_shared<Graph>()};
    std::shared_ptr<Graph> stagedOwner_;
    armix::rt::LiveGraphHandoff<Graph> handoff_;
    // 0 idle, 1 fade-out, 2 fade-in. One controller producer, one RT reader.
    // No allocation, plugin re-instantiation or extra processing pass.
    std::atomic<int> fxMovePhase_ {0};
    std::atomic<std::uint64_t> fxMovePendingOrder_ {Graph::canonicalOrder};
    bool attached_ = false;
    juce::AudioBuffer<float> scratch_;
    // Independent internal SFX source, consumed by the SAME primary graph.
    armix::soundpad::SoundPadRuntime soundPad_{SoundPadRuntime::nativeBankBudget}; // reserve 32 MiB for bounded decoder scratch
    std::array<std::array<float,maxFrames>,2> soundPadScratch_{};
    std::atomic<int> soundPadRate_{0};
    armix::player::NativePlayerShowDeck playerDeck_; // A/B workers, ONE mixer PCM source
    armix::player::PlayerOutputTrim playerTrim_; // after A/B fade, before channel FX
    armix::browser::BrowserEngineIngress browserIngress_;
    std::array<std::array<float,maxFrames>,2> browserScratch_{};
    armix::device::ApplicationPcmIngress applicationIngress_;
    std::array<std::array<float,maxFrames>,2> applicationScratch_{};
    armix::mixer::ChannelId playerChannelId_{}; // CONTROL only, native identity
    juce::File playerFile_; // CONTROL only, last active song
    juce::File playerPendingFile_; // CONTROL only, next decoded song
    double playerCueIn_=0.,playerCueOut_=0.;
    double playerPendingCueIn_=0.,playerPendingCueOut_=0.;
    std::uint64_t playerBoundEpoch_=0; // never borrow old device approval
    std::array<std::array<float,maxFrames>,2> playerScratch_{}; // preallocated RT block
    armix::dsp::NativeMasterAnalysisTap masterLoudness_;
    armix::diagnostics::DiagnosticTone diagnosticTone_;
    LiveDryRoutingLab dryRoutingLab_;
    std::atomic<armix::diagnostics::Route> diagnosticRoute_ {armix::diagnostics::Route::normal};
    std::atomic<bool> routeReconfiguring_ {false};
    std::atomic<std::uint64_t> mainTestEpoch_{0};
    std::atomic<unsigned> mainTestPair_{0};
    bool mainTestWasArmed_=false; // control thread only
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> savedLiveSetup_;
    // Indexed atomic bypass flags: instant RT-safe toggles, no graph detachment.
    // Temporary publication silence never changes operator MONITOR or MAIN MUTE.
    // The DIRECT device fence and physical-output verification remain separate.
    Loopback loopback_;
    std::atomic_flag loopbackRendering_=ATOMIC_FLAG_INIT;
    std::atomic<bool> topologyPublicationMute_ { false };
    armix::mixer::BusPatchEnvelope busPatchEnvelope_,mainPatchEnvelope_,monitorPatchEnvelope_;
    // Persistent in-process operator intent; independent of audio device epoch.
    armix::device::OutputContinuityIntent mainOutputIntent_;
    std::atomic<bool> resumeMainAfterAsioReset_{false};
    std::atomic<bool> monitor_ { false }, channelMute_ { false }, masterMute_ { false }, masterMono_ { false }, dryTest_ { false };
    std::atomic<float> masterGain_ { 1.f }, channelGain_ { 1.f }, channelPan_ { 0.f };
    std::atomic<float> inputPeak_ { 0.f }, postFxPeak_ { 0.f }, outputPeak_ { 0.f };
    std::atomic<std::uint64_t> captureSignalBlocks_ {0}; // per native device epoch
    std::atomic<std::uint64_t> captureObservationBlocks_ {0}; // per native device epoch, even UNPATCHED
    armix::rt::CaptureBoundaryEvidence captureBoundary_; // callback-only PCM continuity
    std::atomic<float> outputPeakL_ { 0.f }, outputPeakR_ { 0.f };
    std::atomic<float> driverBufferPeakL_{0.f},driverBufferPeakR_{0.f},mainTestPeak_{0.f};
    std::atomic<std::uint64_t> driverOverrangeBlocks_{0};
    std::atomic<int> callbackInputs_ { 0 }, callbackOutputs_ { 0 };
    std::atomic<unsigned long long> callbackCount_ { 0 }; // entry/telemetry
    std::atomic<std::uint64_t> callbackCompletedCount_{0};
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    struct CompletedCallback final {
        std::atomic<std::uint64_t>& count;
        ~CompletedCallback() noexcept {count.fetch_add(1,std::memory_order_release);}
    };
    // Audio-thread-only timestamp and cheap atomically published counters.
    // No log writes, allocations, locks or WebView interactions in callback.
    armix::rt::RealtimeHealthHistogram realtimeHistogram_;
    armix::rt::PerformanceObservation performanceCallback_;
    std::atomic<std::uint64_t> lastCallbackUs_ {0}, worstCallbackUs_ {0};
    std::atomic<std::uint64_t> slowCallbacks_ {0}, overBudgetCallbacks_ {0};
    std::atomic<std::uint64_t> callbackGaps_ {0}, worstCallbackGapUs_ {0};
    std::atomic<std::uint64_t> lateCallbackIntervals_ {0};
    std::atomic<std::uint64_t> cadenceComparedIntervals_ {0}, cadenceClockRegressions_ {0};
    std::atomic<std::uint64_t> cadenceLastExpectedUs_ {0};
    std::atomic<std::uint64_t> testOutputFrames_ {0}, testCaptureFrames_ {0};
    std::atomic<std::uint64_t> worstPluginUs_ {0}, slowPlugins_ {0};
    std::atomic<std::uint64_t> deviceStartCount_ {0}, deviceStopCount_ {0};
    std::array<std::atomic<std::uint64_t>, maxFx> lastPluginUsBySlot_ {};
    std::array<std::atomic<std::uint64_t>, maxFx> worstPluginUsBySlot_ {};
    armix::rt::CallbackCadenceEvidence cadence_; // one render producer; lifecycle reset
    armix::rt::RenderPressureEvidence renderPressure_;
    double sampleRateHz_ = 48000.0;

    static std::uint64_t clockMicros() noexcept
    {
        return static_cast<std::uint64_t> (
            std::chrono::duration_cast<std::chrono::microseconds> (
                std::chrono::steady_clock::now().time_since_epoch()).count());
    }

    static void publishMax (std::atomic<std::uint64_t>& dst, std::uint64_t value) noexcept
    {
        auto old = dst.load (std::memory_order_relaxed);
        while (old < value && !dst.compare_exchange_weak (
            old, value, std::memory_order_relaxed)) {}
    }
    std::atomic<int> totalLatency_ { 0 };
    std::atomic<unsigned long long> completedSwaps_ {0};

    // Do not equate JUCE's empty error string with the selected hardware
    // being present. Drivers can disappear between device discovery and open;
    // a wrong fallback endpoint must never be presented as restored audio.
    bool verifyRestoredDirectDevice (
        const juce::AudioDeviceManager::AudioDeviceSetup& expected)
    {
        const auto* active = deviceManager_.getCurrentAudioDevice();
        // A previously verified OUTPUT-ONLY mixer must be recoverable with
        // the same zero-capture identity. Only the physical stereo output is
        // compulsory; resumeVerifiedDirectRoute() separately rechecks exact
        // backend/device/input/output masks before PCM can be armed.
        if (active == nullptr ||
            deviceManager_.getCurrentAudioDeviceType() != "Windows Audio" ||
            active->getActiveOutputChannels().countNumberOfSetBits()<2) return false;
        juce::AudioDeviceManager::AudioDeviceSetup current;
        deviceManager_.getAudioDeviceSetup (current);
        return current.inputDeviceName == expected.inputDeviceName
            && current.outputDeviceName == expected.outputDeviceName
            && (expected.useDefaultInputChannels ||
                current.inputChannels == expected.inputChannels)
            && (expected.useDefaultOutputChannels ||
                current.outputChannels == expected.outputChannels);
    }

    void detach()
    {
        if (attached_)
        {
            deviceManager_.removeAudioCallback (this);
            attached_ = false;
        }
    }
    void attach()
    {
        if (! attached_ && deviceManager_.getCurrentAudioDevice() != nullptr)
        {
            deviceManager_.addAudioCallback (this);
            attached_ = true;
        }
    }

    void audioDeviceAboutToStart (juce::AudioIODevice* d) override
    {
        primaryRenderClock_.hardwareStarting();
        revokeStandbyOutput();
        const auto rate=d->getCurrentSampleRate();
        const auto frames=d->getCurrentBufferSizeSamples();
        const auto newRate=rate>=8000.&&rate<=384000.?static_cast<unsigned>(rate+.5):0;
        const auto priorRate=discardRate_.exchange(newRate,std::memory_order_relaxed);
        const auto padEpoch=standbyPadEpoch_.exchange(0,std::memory_order_acq_rel);
        const bool preservePad=padEpoch!=0&&newRate==priorRate&&
            standbyPadRendered_.load(std::memory_order_acquire)==deviceStopCount_.load(std::memory_order_relaxed)&&
            soundPad_.epoch()==padEpoch;
        discardFrames_.store(frames>0&&frames<=maxFrames?static_cast<unsigned>(frames):0,std::memory_order_relaxed);
        // Some ASIO implementations announce a new callback before STOP.
        // Remember the existing MAIN intent before muting this epoch; only
        // the verified same-driver CONTROL rebind may resume it. No RT work.
        if(mainOutputIntent_.desired()) {
            mainOutputIntent_.deviceInterrupted();
            resumeMainAfterAsioReset_.store(true,std::memory_order_release);
        }
        setOutputMuted(true); // transient hardware gate, NOT an operator MUTE
        loopback_.interrupted();
        secondaryOutput_.invalidateSource(); // source clock may have changed
        extWasapi_.invalidateSource();
        dryRoutingLab_.prepareDevice(d); // exact active mask, before callback
        if (!independent_.active())
        {
            const auto backend=d->getTypeName();
            const auto name=d->getName();
            const auto inputMask=d->getActiveInputChannels().toString (16);
            const auto outputMask=d->getActiveOutputChannels().toString (16);
            directFence_.observeStart (backend.toRawUTF8(), name.toRawUTF8(),
                                       inputMask.toRawUTF8(), outputMask.toRawUTF8());
        }
        inputPeak_.store(0.f,std::memory_order_relaxed);
        captureSignalBlocks_.store(0,std::memory_order_relaxed);
        captureObservationBlocks_.store(0,std::memory_order_relaxed);
        captureBoundary_.reset(); // only between device generations
        callbackInputs_.store(0,std::memory_order_relaxed);
        callbackOutputs_.store(0,std::memory_order_relaxed);
        deviceStartCount_.fetch_add (1, std::memory_order_relaxed);
        sampleRateHz_ = juce::jmax (1.0, d->getCurrentSampleRate());
        soundPadRate_.store(0,std::memory_order_release);
        if(!preservePad)soundPad_.invalidate();
        soundPadRate_.store(static_cast<int>(sampleRateHz_+.5),std::memory_order_release);
        playerDeck_.deviceRate(sampleRateHz_); // worker resampler rebind, no ASIO disk I/O
        audioEditorPreview_.deviceRate(static_cast<unsigned>(sampleRateHz_+.5));editorMainMix_.reset();
        (void)browserIngress_.prepareDevice(sampleRateHz_,d->getCurrentBufferSizeSamples());
        (void)applicationIngress_.prepareDevice(sampleRateHz_,d->getCurrentBufferSizeSamples());
        diagnosticTone_.prepare (sampleRateHz_); // device stopped; no RT allocation
        masterLoudness_.prepare (sampleRateHz_); // epoch only; worker owns 48k analyzer
        for (int i = 0; i < maxFx; ++i)
        {
            lastPluginUsBySlot_[i].store (0, std::memory_order_relaxed);
            worstPluginUsBySlot_[i].store (0, std::memory_order_relaxed);
        }
        cadence_.prepare (sampleRateHz_);
        renderPressure_.breakSequence();
        cadenceLastExpectedUs_.store (0, std::memory_order_relaxed);
        int latency = 0;
        for (int i = 0; i < graphOwned_->count; ++i)
        {
            auto& slot = graphOwned_->slots[i];
            if (slot.processor)
            {
                // A returned failure in one vendor must not abort the
                // device-start loop or call that quarantined owner again.
                if(slot.processFault)
                    armix::rt::prepareUnlessQuarantined(*slot.processFault,[&]{
                        slot.processor->releaseResources();
                        slot.processor->prepareToPlay(d->getCurrentSampleRate(),
                            juce::jmax(32,d->getCurrentBufferSizeSamples()));
                        slot.latency=slot.processor->getLatencySamples();
                    });
                const bool bypass=graphOwned_->bypassFlags[i].load (std::memory_order_relaxed);
                graphOwned_->bypassEnvelope[i].prepare(bypass,sampleRateHz_,slot.latency);
                graphOwned_->prepareWorkload(i,sampleRateHz_);
                if (!bypass) latency += slot.latency;
            }
        }
        totalLatency_.store (latency);
        inputPeak_.store (0.f);
        postFxPeak_.store (0.f);
        outputPeak_.store (0.f);
        publishDriverBufferPeaks(0.f,0.f);
    }

    void audioDeviceStopped() override
    {
        busPatchEnvelope_.reset();
        mainPatchEnvelope_.reset();
        monitorPatchEnvelope_.reset();
        // Never turn a device STOP into a persistent MUTE. Display idle is not
        // a device event, and even a genuine device STOP preserves desired MAIN.
        if(mainOutputIntent_.desired()) {
            mainOutputIntent_.deviceInterrupted();
            resumeMainAfterAsioReset_.store(true,std::memory_order_release);
        }
        monitor_.store(false,std::memory_order_release);
        loopback_.interrupted();
        secondaryOutput_.invalidateSource(); // explicit reconnect required after device stop
        extWasapi_.invalidateSource();
        renderPressure_.breakSequence();cadence_.breakSequence();
        masterLoudness_.prepare (0.0); // clear validity across device epoch
        dryRoutingLab_.deviceStopped();
        const bool keepPad=soundPadRate()>0;
        standbyPadRendered_.store(0,std::memory_order_release);
        soundPadRate_.store(0,std::memory_order_release); // no new trigger on a missing hardware epoch
        if(!keepPad)soundPad_.invalidate();
        standbyPadEpoch_.store(keepPad?soundPad_.epoch():0,std::memory_order_release);
        playerDeck_.deviceRate(0.0); // invalidates old PCM generation
        audioEditorPreview_.deviceRate(0);editorMainMix_.reset();
        browserIngress_.deviceStopped();
        applicationIngress_.deviceStopped();
        deviceStopCount_.fetch_add (1, std::memory_order_relaxed);
        callbackInputs_.store(0,std::memory_order_relaxed);
        callbackOutputs_.store(0,std::memory_order_relaxed);
        inputPeak_.store(0.f,std::memory_order_relaxed);
        captureObservationBlocks_.store(0,std::memory_order_relaxed);
        captureBoundary_.reset(); // no stale pin peaks after disconnect
        inputPeak_.store (0.f);
        outputPeak_.store (0.f);
        publishDriverBufferPeaks(0.f,0.f);
        primaryRenderClock_.hardwareStopped();
    }

    // ONE original CH1 rack processor for M4 compatibility and the native
    // ChannelId external lease. Graph lifetime is owned by CONTROL and the
    // accepted publisher, never acquired or released inside audio callback.
    static void renderOriginalChannelOneGraph(Graph& graph,float* left,
                                              float* right,int frames) noexcept
    {
        if(!left||!right||left==right||frames<=0||frames>maxFrames||
           graph.count<=0)return;
        float* channels[]{left,right};
        juce::AudioBuffer<float> buffer(channels,2,frames);
        juce::MidiBuffer midi;
        const auto order=graph.orderPacked.load(std::memory_order_acquire);
        for(int logical=0;logical<graph.count;++logical)
        {
            const int physical=Graph::physicalAt(order,logical);
            auto& slot=graph.slots[physical];
            if(!slot.processor)continue;
            // The original CH1 compatibility renderer has no serial PDC
            // history per insert. Only verified zero-latency effects may
            // fall through; a latent/unknown owner remains fail-closed.
            const bool faultDry=slot.faultDryEligible&&slot.latency==0;
            if(slot.processFaulted()) {
                if(faultDry)continue;
                juce::FloatVectorOperations::clear(left,frames);
                juce::FloatVectorOperations::clear(right,frames);
                return;
            }
            auto& bypass=graph.bypassEnvelope[physical];
            bypass.request(graph.rackBypassed.load(std::memory_order_acquire) ||
                           (graph.globalRackOverride &&
                            graph.globalRackOverride->load(std::memory_order_acquire)) ||
                           graph.bypassFlags[physical].load(std::memory_order_acquire));
            const bool blend=bypass.transitioning();
            if(blend||(faultDry&&bypass.shouldProcessWet()))
            {
                juce::FloatVectorOperations::copy(graph.dryScratch.getWritePointer(0),left,frames);
                juce::FloatVectorOperations::copy(graph.dryScratch.getWritePointer(1),right,frames);
            }
            if(bypass.shouldProcessWet())
            {
                // Sparse, jittered observations: no added clock calls on
                // the other 24–40 invocations. Not all-call peak evidence.
                const bool sampled=graph.workloadSampler[physical].shouldSample();
                const bool silentInput=sampled&&armix::rt::exactSilentStereo(left,right,frames);
                const auto start=sampled?std::chrono::steady_clock::now():
                    std::chrono::steady_clock::time_point{};
                bool dspOk=true;
                try {
                    slot.processor->processBlock(buffer,midi);
                    dspOk=armix::rt::finiteStereo(left,right,frames);
                    if(sampled&&dspOk){
                        const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now()-start).count();
                        graph.workload[physical].observe(static_cast<std::uint64_t>(
                            std::max<std::int64_t>(0,elapsed)),frames);
                        graph.workload[physical].observeSilence(silentInput&&
                            armix::rt::exactSilentStereo(left,right,frames));
                    }
                }
                catch(...) {dspOk=false;}
                // The borrowed legacy rack shares the same untrusted PCM
                // boundary as the native ChannelId rack. Do not propagate
                // corrupt samples or re-enter this exact vendor owner.
                if(!dspOk)
                {
                    if(slot.processFault)slot.processFault->store(true,std::memory_order_release);
                    if(faultDry){
                        juce::FloatVectorOperations::copy(left,graph.dryScratch.getReadPointer(0),frames);
                        juce::FloatVectorOperations::copy(right,graph.dryScratch.getReadPointer(1),frames);
                        midi.clear();
                        continue; // remaining healthy serial FX still run
                    }
                    juce::FloatVectorOperations::clear(left,frames);
                    juce::FloatVectorOperations::clear(right,frames);
                    return; // unknown/latent legacy insert is not PDC-qualified
                }
            }
            if(blend)
            {
                const float* dryL=graph.dryScratch.getReadPointer(0);
                const float* dryR=graph.dryScratch.getReadPointer(1);
                for(int i=0;i<frames;++i)
                {
                    const auto gains=bypass.next();
                    left[i]=gains.wet*left[i]+gains.dry*dryL[i];
                    right[i]=gains.wet*right[i]+gains.dry*dryR[i];
                }
            }
            midi.clear();
        }
    }

    static void renderRoutedOriginalChannelOneGraph(Graph& graph,float* left,
                                                    float* right,int frames) noexcept
    {
        renderOriginalChannelOneGraph(graph,left,right,frames);
        // This is the rack output before sends, faders and summing, including
        // when a failed insert returned local dry/silence for this slice.
        graph.routedMoveRamp.apply(left,right,frames);
    }

    // The M4 callback borrows the already-active graph from the same native
    // handoff cycle. No vendor object is copied or re-instantiated.
    struct LegacyChannelOneLease final {Graph* graph;};
    static void processLegacyChannelOne(void* token,int lane,float* left,
                                        float* right,int frames) noexcept
    {
        if(lane!=0||!token)return;
        auto* graph=static_cast<LegacyChannelOneLease*>(token)->graph;
        if(graph)renderRoutedOriginalChannelOneGraph(*graph,left,right,frames);
    }

    // Native external FX is a raw callback on the EXACT shared Graph owner
    // bound by UnifiedLegacyProductionAdmission. The snapshot owns the
    // strong reference and validates context==owner.get() off realtime.
    static void processOwnedChannelOne(void* token,float* left,
                                       float* right,int frames) noexcept
    {
        if(token)renderRoutedOriginalChannelOneGraph(
            *static_cast<Graph*>(token),left,right,frames);
    }
    armix::mixer::DynamicChannelFxLeaseBank::ExternalLease
    currentOriginalCh1Lease() const noexcept {
        armix::mixer::DynamicChannelFxLeaseBank::ExternalLease fx;
        if(!graphOwned_||graphOwned_->count<=0)return fx;
        // Native PRE/POST/AUX cannot accept the original external rack
        // with latent inserts until graph-wide PDC exists. A missing lease
        // keeps the original M4 callback audible without false admission.
        for(int i=0;i<graphOwned_->count;++i)
            if(graphOwned_->slots[i].latency!=0)return fx;
        fx.owner=std::static_pointer_cast<void>(graphOwned_); // CONTROL
        fx.context=graphOwned_.get();
        fx.render=&processOwnedChannelOne;
        // id is bound from the compiled native ChannelId roster, NEVER a
        // guessed display index/port; no native owner can be misdirected.
        return fx;
    }

    void publishDriverBufferPeaks(float left,float right) noexcept {
        if(left>1.f||right>1.f)driverOverrangeBlocks_.fetch_add(1,std::memory_order_relaxed);
        driverBufferPeakL_.store(left,std::memory_order_relaxed);
        driverBufferPeakR_.store(right,std::memory_order_relaxed);
    }

    struct VirtualPcmWork final {bool application,browser,soundPad;};
    struct VirtualPcmBlock final {
        static_assert(armix::mixer::maxVirtualPcmSources>=4);
        std::array<armix::mixer::DynamicPlayerPcmBlock,armix::mixer::maxVirtualPcmSources> views{};
        std::size_t count=0;
        std::span<const armix::mixer::DynamicPlayerPcmBlock> blocks() const noexcept {
            return {views.data(),count};
        }
    };
    // Requires the captured render-clock lease. No device queries, output
    // authorization, hardware receipt, or emission to a physical endpoint.
    VirtualPcmWork pullVirtualPcmIngress(int samples) noexcept {
        if(samples<=0||samples>maxFrames)return {};
        const bool application=applicationIngress_.pull(
            applicationScratch_[0].data(),applicationScratch_[1].data(),samples);
        const bool browser=browserIngress_.pull(
            browserScratch_[0].data(),browserScratch_[1].data(),samples);
        const bool soundPad=soundPad_.hasWork();
        if(soundPad)soundPad_.render(soundPadScratch_[0].data(),soundPadScratch_[1].data(),samples);
        return {application,browser,soundPad};
    }
    // Read each admitted virtual source once, independently of how many
    // ChannelIds reference it. Lifecycle must prepare these sources for the
    // active clock rate before calling from any additional clock context.
    VirtualPcmBlock collectVirtualPcm(int samples,bool graphAccepted,
                                      VirtualPcmWork work) noexcept {
        VirtualPcmBlock pcm;
        if(!graphAccepted)return pcm;
        if(samples<=maxFrames&&playerDeck_.isPlayingRequested()){
            playerDeck_.pull(playerScratch_[0].data(),playerScratch_[1].data(),samples);
            playerTrim_.process(playerScratch_[0].data(),playerScratch_[1].data(),samples);
            pcm.views[pcm.count++]={1,playerScratch_[0].data(),playerScratch_[1].data()};
        }
        if(work.soundPad)
            pcm.views[pcm.count++]={soundPadDeckId,soundPadScratch_[0].data(),soundPadScratch_[1].data()};
        if(work.browser)
            pcm.views[pcm.count++]={armix::browser::sourceId,browserScratch_[0].data(),browserScratch_[1].data()};
        if(work.application)
            pcm.views[pcm.count++]={armix::device::applicationSourceId,applicationScratch_[0].data(),applicationScratch_[1].data()};
        return pcm;
    }

    void audioDeviceIOCallbackWithContext (
        const float* const* inputs, int inputChannels, float* const* outputs,
        int outputChannels, int samples, const juce::AudioIODeviceCallbackContext&) override
    {
        if (samples <= 0) {renderPressure_.breakSequence();cadence_.breakSequence();return;}
        const std::uint64_t beginUs = clockMicros(); // actual host callback entry
        // Scope denormal handling across Browser SRC, shared guide and mixer DSP,
        // not just individual inserts. JUCE restores the calling thread's FP state.
        juce::ScopedNoDenormals noDenormals;
        // Hold the primary callback lease through the post-render MAIN
        // scratch tap and FIFO publication, not just the graph render.
        armix::rt::PrimaryRenderClock::Lease primaryLease(primaryRenderClock_);
        if(!primaryLease){
            for(int c=0;c<outputChannels;++c)
                if(outputs&&outputs[c])juce::FloatVectorOperations::clear(outputs[c],samples);
            return;
        }
        // Scope receipt covers normal and intentionally silent blocks. A
        // callback stuck in DSP/driver code cannot publish completion.
        const CompletedCallback completed{callbackCompletedCount_};
        const auto recorderTicket=audioEditorRecorder_.ticket();
        struct RecorderBlockReceipt {
            armix::editor::RecorderService* recorder;
            std::uint64_t ticket;
            bool delivered=false;
            ~RecorderBlockReceipt(){if(recorder&&ticket&&!delivered)recorder->unavailable(ticket);}
        } recorderReceipt{&audioEditorRecorder_,recorderTicket};
        auto* padRecorder=soundPadRecorderRt_.load(std::memory_order_acquire);
        const auto padTicket=padRecorder?padRecorder->ticket():0;
        RecorderBlockReceipt padReceipt{padRecorder,padTicket};
        // Fail closed if JUCE silently rerouted ASIO/WASAPI after hotplug or
        // while the user is changing devices. Atomic gate only: no name hash,
        // allocations, OS calls or device restart on the realtime callback.
        // An independent WASAPI bridge has its own verified endpoint guard.
        const auto activeDiagnosticRoute = diagnosticRoute_.load (std::memory_order_acquire);
        std::optional<armix::rt::RealtimeRenderPermit> probePermit;
        if (loopback_.state() == Loopback::State::capturing) {
            probePermit.emplace(loopbackRendering_);
            if (!*probePermit) {
                for (int c=0; c<outputChannels; ++c)
                    if (outputs && outputs[c])
                        juce::FloatVectorOperations::clear(outputs[c],samples);
                renderPressure_.breakSequence();cadence_.breakSequence();
                return;
            }
            if (independent_.active() || !directFence_.permitted() ||
                activeDiagnosticRoute != armix::diagnostics::Route::normal || !dryRoutingLab_.active())
                loopback_.interrupted();
        }
        // DRY_THROUGH still routes a live microphone to the hardware output:
        // it MUST use the same DIRECT authorization fence as NORMAL. Only
        // genuinely isolated OUTPUT_ONLY_TONE / CAPTURE_ONLY tests may bypass
        // the full-duplex route fence while the driver is one-sided.
        if (!independent_.active()
            && activeDiagnosticRoute != armix::diagnostics::Route::outputOnlyTone
            && activeDiagnosticRoute != armix::diagnostics::Route::captureOnly
            && !directFence_.permitted())
        {
            for (int c=0; c<outputChannels; ++c)
                if (outputs[c]) juce::FloatVectorOperations::clear (outputs[c], samples);
            publishDriverBufferPeaks(0.f,0.f);
            directSuppressedFrames_.fetch_add (static_cast<std::uint64_t> (samples),
                                               std::memory_order_relaxed);
            // Liveness is not output authorization. A returned exact device
            // can be delivering silent callbacks while DIRECT is still
            // fenced; offline recovery needs that independent progress proof.
            callbackCount_.fetch_add(1,std::memory_order_relaxed);
            renderPressure_.breakSequence();cadence_.breakSequence();
            return;
        }
        // ONE explicit owner for the whole device callback. The GUI cannot
        // select an experimental ChannelId renderer or revive stereo CH1.
        // Cutover to universal will replace this authority transaction only
        // after the full VST3/Show/epoch proof, never add a parallel callback.
        const auto renderOwner=armix::mixer::NativeRenderAuthority::select(
            activeDiagnosticRoute==armix::diagnostics::Route::normal,
            dryRoutingLab_.active());
        // Preparation receipts must progress even while the mixer is
        // fail-silent/unpatched. PCM is exposed ONLY to an admitted graph.
        const auto virtualWork=pullVirtualPcmIngress(samples);
        const auto cycle=handoff_.beginCycle(
            [this](const Graph& candidate) noexcept {return matchesGraphStage(candidate);});
        // R0B B3: production NORMAL audio has a single native routing owner.
        // Until a device-epoch-validated 10CH/4AUX route is published, output
        // stays silent. Never fall back to legacy CH1 after STOP/hotplug or on
        // first boot; that could feed an unrelated speaker without a patch.
        // Diagnostic isolation is explicitly exempt so zero-FX hardware FAT
        // still supports OUTPUT_ONLY_TONE/CAPTURE_ONLY/DRY_THROUGH.
        // Keep the existing FX graph handoff progressing even when unpatched:
        // a staged ADD/REMOVE must ACK and retire on the callback thread.
        // Only atomic reads and deterministic output writes; no RT heap or I/O.
        if (renderOwner ==
            armix::mixer::NativeRenderOwner::failSilentUnpatched)
        {
            // P0: SILENT output must not mean blind capture diagnostics.
            // A verified ASIO/WASAPI callback can carry PCM before any
            // mixer route is accepted. Reuse the existing single native
            // capture-evidence pass here; never run VST/routing or allocate.
            const float observedPeak=captureBoundary_.observe(inputs,
                juce::jmin(inputChannels,armix::rt::CaptureBoundaryEvidence::maxObservedPorts),samples);
            captureObservationBlocks_.fetch_add(1,std::memory_order_relaxed);
            callbackInputs_.store(inputChannels,std::memory_order_relaxed);
            callbackOutputs_.store(outputChannels,std::memory_order_relaxed);
            callbackCount_.fetch_add(1,std::memory_order_relaxed);
            if(observedPeak>armix::rt::CaptureBoundaryEvidence::tailSignalThreshold)
                captureSignalBlocks_.fetch_add(1,std::memory_order_relaxed);
            for (int c = 0; c < outputChannels; ++c)
                if (outputs && outputs[c])
                    juce::FloatVectorOperations::clear(outputs[c], samples);
            inputPeak_.store(juce::jmin(1.f,observedPeak),std::memory_order_relaxed);
            postFxPeak_.store(0.f, std::memory_order_relaxed);
            outputPeak_.store(0.f, std::memory_order_relaxed);
            outputPeakL_.store(0.f, std::memory_order_relaxed);
            outputPeakR_.store(0.f, std::memory_order_relaxed);
            publishDriverBufferPeaks(0.f,0.f);
            handoff_.endCycle(cycle); // ACK prepared FX graph even in silence
            renderPressure_.breakSequence();cadence_.breakSequence();
            return;
        }

        const double periodUs = 1000000.0 * static_cast<double> (samples) / sampleRateHz_;
        // Scheduling gaps are NOT driver-confirmed xruns. Critically the
        // expected START-to-START period comes from the PREVIOUS callback's
        // number of frames, not the current block (JUCE can vary quantum).
        // O(1), single audio producer; lifecycle resets before stream begins.
        const auto cadence = cadence_.observe (beginUs, samples);
        if (cadence.comparable())
        {
            cadenceComparedIntervals_.fetch_add (1, std::memory_order_relaxed);
            cadenceLastExpectedUs_.store (
                static_cast<std::uint64_t> (cadence.expectedIntervalUs + 0.5),
                std::memory_order_relaxed);
            publishMax (worstCallbackGapUs_, cadence.actualIntervalUs);
            if (cadence.kind == armix::rt::CallbackCadenceEvidence::Kind::late ||
                cadence.kind == armix::rt::CallbackCadenceEvidence::Kind::veryLate)
                lateCallbackIntervals_.fetch_add (1, std::memory_order_relaxed);
            if (cadence.kind == armix::rt::CallbackCadenceEvidence::Kind::veryLate)
                callbackGaps_.fetch_add (1, std::memory_order_relaxed);
        }
        else if (cadence.kind == armix::rt::CallbackCadenceEvidence::Kind::clockRegression)
            cadenceClockRegressions_.fetch_add (1, std::memory_order_relaxed);
        callbackInputs_.store (inputChannels, std::memory_order_relaxed);
        callbackOutputs_.store (outputChannels, std::memory_order_relaxed);
        callbackCount_.fetch_add (1, std::memory_order_relaxed);
        // P1E: the LIVE dry-routed 10-strip path is an explicit operator
        // action, with an immutable preallocated P1D graph. Its own zero-VST
        // callback path NEVER falls through to CH1 on stale/hotplug routes.
        // DirectFence was already checked above; no output to unknown device.
        if (renderOwner ==
            armix::mixer::NativeRenderOwner::acceptedM4Session)
        {
            // Pin the phase BEFORE the map: a fade-in released after
            // publication can never be used with the old physical pair.
            const auto mainPatch=mainPatchEnvelope_.capture();
            const auto monitorPatch=monitorPatchEnvelope_.capture();
            const auto outputLease=dryRoutingLab_.captureNativeOutputLease();
            const bool nativePcm=dryRoutingLab_.channelIdPhysicalPcmActive();
            const bool separateMainCopy=nativePcm&&samples<=LiveDryRoutingLab::Block::hardFrameLimit&&
                armix::mixer::BusPatchEnvelope::active(mainPatch);
            armix::rt::PerformanceObservation::CallbackScope performanceScope(nativePcm&&!probePermit,static_cast<std::uint64_t>(samples));
            const bool mainOnlyMuted=nativePcm &&
                masterMute_.load(std::memory_order_relaxed);
            // Capture secondary permission BEFORE processing any PCM. A
            // later stop/re-arm/reopen cannot accept this older block.
            const auto secondaryTicket=secondaryOutput_.captureProducerTicket();
            const auto outputGate=armix::mixer::LiveOutputRouteGate::evaluate(
                dryRoutingLab_.active(),
                directFence_.permitted() && !independent_.active(),
                activeDiagnosticRoute == armix::diagnostics::Route::normal,
                !routeReconfiguring_.load(std::memory_order_acquire),
                !masterMute_.load(std::memory_order_relaxed),
                monitor_.load(std::memory_order_relaxed) &&
                    !topologyPublicationMute_.load(std::memory_order_acquire),
                secondaryTicket!=0,nativePcm);
            const bool outputPermitted=outputGate.renderMain;
            const auto extWorkspace=extWasapiWorkspace_.load(std::memory_order_acquire);
            const auto extEpoch=extWorkspace&&extWorkspace==dryRoutingLab_.programmeWorkspace()?outputLease.epoch:0;
            auto extBlock=extWasapi_.begin(extEpoch,samples);
            std::array<float*,ExtWasapiBank::Mix::maxSpeakerLanes> dlmsAux{};
            if(extBlock.hasSpeakers()&&outputGate.hardware&&!probePermit&&samples>0&&
               samples<=LiveDryRoutingLab::Block::hardFrameLimit)for(std::size_t side=0;side<dlmsAux.size();++side){
                if(extBlock.laneStamp(static_cast<unsigned>(side)))dlmsAux[side]=dlmsWasapiScratch_[side].data();
            }
            const auto programmeId=secondaryProgrammeSource_.load(std::memory_order_acquire);
            const auto programmeWorkspace=secondaryProgrammeWorkspace_.load(std::memory_order_acquire);
            const bool captureProgramme=outputGate.secondary&&programmeId&&nativePcm&&
                secondaryProgrammeEpoch_.load(std::memory_order_acquire)==outputLease.epoch&&
                programmeWorkspace==dryRoutingLab_.programmeWorkspace();
            if(captureProgramme)secondaryProgrammePcm_.requested=armix::mixer::ChannelId{programmeId};
            // Native input PCM must remain observable even with safe output MUTE.
            // Scan bounded verified callback channels, no allocation or lock.
            const float rawCapturePeak=captureBoundary_.observe(
                inputs,juce::jmin(inputChannels,armix::device::LiveInputPortRegistry::limit),samples);
            captureObservationBlocks_.fetch_add(1,std::memory_order_relaxed);
            if(rawCapturePeak>0.0005f)
                captureSignalBlocks_.fetch_add(1,std::memory_order_relaxed);
            // Both native 10CH routing and the existing CH1 vendor FX chain
            // execute in ONE stereo output render pass. Never mix a parallel
            // CH1 output on top or copy vendor processors into another graph.
            LegacyChannelOneLease ch1Lease{cycle.graph};
            std::array<int,2> nativeMainPair{{-1,-1}};
            std::array<int,2> nativeMonitorPair{{-1,-1}};
            std::array<float*,2> secondaryMainTap{{nullptr,nullptr}};
            std::array<float*,2> secondaryPflTap{{nullptr,nullptr}};
            const auto virtualPcm=collectVirtualPcm(samples,nativePcm,virtualWork);
            const bool probing = probePermit && loopback_.captureInput(inputs,inputChannels,samples);
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
            armix::dsp::NativeInsertAnalysisScope limiterAnalysisScope(
                independent_.active()?nullptr:masterLoudness_.insertAnalysisRaw());
#endif
            // Bind the envelope to the exact original rack owner for this
            // whole callback, not to every physical/stream output.
            const int routedFxMove=fxMovePhase_.load(std::memory_order_acquire);
            if(cycle.graph)cycle.graph->routedMoveRamp.begin(routedFxMove,samples);
            armix::editor::LogicalMainTap recorderTap;
            bool editorMainReady=false;
            const bool editorAudition=audioEditorPreview_.requested()||editorMainMix_.active();
            const bool requestRecorderMain=(recorderTicket||padTicket)&&nativePcm&&!probePermit&&
                activeDiagnosticRoute==armix::diagnostics::Route::normal&&
                !routeReconfiguring_.load(std::memory_order_acquire)&&
                !topologyPublicationMute_.load(std::memory_order_acquire);
            bool extGraphComplete=false;
            const bool routed=dryRoutingLab_.process(inputs,inputChannels,outputs,
                     outputChannels,samples,
                     masterGain_.load(std::memory_order_relaxed),
                     !outputPermitted,&ch1Lease,&processLegacyChannelOne,
                     masterMono_.load(std::memory_order_relaxed),
                     &nativeMainPair,&nativeMonitorPair,
                     activeDiagnosticRoute==armix::diagnostics::Route::normal &&
                     !routeReconfiguring_.load(std::memory_order_acquire) &&
                     !topologyPublicationMute_.load(std::memory_order_acquire),
                     virtualPcm.blocks(),mainOnlyMuted,&outputLease,
                     outputGate.hardware&&!cycle.fadeOut&&!cycle.fadeIn&&pflOutputAllowed(),
                     &secondaryMainTap,captureProgramme?&secondaryProgrammePcm_:nullptr,separateMainCopy,
                     outputGate.secondary&&!cycle.fadeOut&&!cycle.fadeIn&&
                         !secondaryProtectedMonitor_.load(std::memory_order_acquire)&&pflRenderAuthorized()&&
                         !armix::mixer::BusPatchEnvelope::active(busPatchEnvelope_.capture())?secondaryTicket:0,
                     &secondaryPflTap,programmeId!=0,outputGate.hardware&&
                         activeDiagnosticRoute==armix::diagnostics::Route::normal,
                     requestRecorderMain?&recorderTap:nullptr,editorAudition?&editorMainReady:nullptr,dlmsAux,
                     outputGate.hardware&&!probePermit?&extBlock:nullptr,&extGraphComplete,
                     outputGate.secondary&&!cycle.fadeOut&&!cycle.fadeIn&&
                         !armix::mixer::BusPatchEnvelope::active(busPatchEnvelope_.capture())
                             ?secondaryTicket:0,
                     [](const void* output,std::uint64_t wanted)noexcept{
                         return static_cast<const armix::device::LiveSecondaryOutputDevice*>(output)
                             ->captureProducerTicket()==wanted;
                     },&secondaryOutput_);
            if(routed&&recorderTap.valid()&&recorderTap.frames==samples&&
               recorderTap.epoch==dryRoutingLab_.epoch()&&
               sampleRateHz_>=1.0&&sampleRateHz_<=384000.0){
                const auto rate=static_cast<unsigned>(sampleRateHz_+0.5);
                const auto frames=static_cast<unsigned>(samples);
                if(recorderTicket)recorderReceipt.delivered=audioEditorRecorder_.publish(recorderTicket,
                    recorderTap.epoch,rate,recorderTap.left,recorderTap.right,frames);
                if(padTicket)padReceipt.delivered=padRecorder->publish(padTicket,
                    recorderTap.epoch,rate,recorderTap.left,recorderTap.right,frames);
            }
            if(cycle.graph){
                cycle.graph->routedMoveRamp.begin(0,0);
                // All slices of the old rack are complete before publication.
                if(routedFxMove==1){
                    cycle.graph->orderPacked.store(
                        fxMovePendingOrder_.load(std::memory_order_acquire),
                        std::memory_order_release);
                    fxMovePhase_.store(2,std::memory_order_release);
                }else if(routedFxMove==2)
                    fxMovePhase_.store(0,std::memory_order_release);
            }
            // Never use MAIN as a fallback when a custom source is missing.
            auto programmePcm=captureProgramme&&
                programmeWorkspace==dryRoutingLab_.programmeWorkspace()&&
                secondaryProgrammePcm_.frames()==samples?
                secondaryProgrammePcm_.pcm():std::array<float*,2>{nullptr,nullptr};
            // Constant-time, callback-local physical PCM tap. Nothing is
            // reconfigured or acquired from another graph generation.
            const bool internalMain=secondaryMainTap[0]&&secondaryMainTap[1];
            const auto physicalMain=armix::mixer::NativeOutputPairTap::select(
                outputs,outputChannels,nativeMainPair);
            const auto nativeMain=internalMain?secondaryMainTap:physicalMain;
            const auto nativeMonitor=armix::mixer::NativeOutputPairTap::select(
                outputs,outputChannels,nativeMonitorPair);
            // STOP can race after the outer active() check. Never leave a
            // callback's output untouched, and NEVER fall through into CH1.
            if(!routed) {
                for(int c=0;c<outputChannels;++c)
                    if(outputs && outputs[c])
                        juce::FloatVectorOperations::clear(outputs[c],samples);
            }
            float movedPeakL=0.f,movedPeakR=0.f;
            // Only a real graph handoff owns a whole-output de-click.
            if(cycle.fadeOut || cycle.fadeIn) {
                armix::mixer::NativeOutputTransition::apply(
                    outputs,outputChannels,samples,cycle.fadeOut,cycle.fadeIn,
                    nativeMain[0],nativeMain[1],movedPeakL,movedPeakR);
                if(internalMain)armix::mixer::NativeOutputTransition::apply(
                    secondaryMainTap.data(),2,samples,cycle.fadeOut,cycle.fadeIn,
                    nativeMain[0],nativeMain[1],movedPeakL,movedPeakR);
                if(programmePcm[0]&&programmePcm[1]){
                    float ignoredL=0.f,ignoredR=0.f;
                    armix::mixer::NativeOutputTransition::apply(programmePcm.data(),2,samples,
                        cycle.fadeOut,cycle.fadeIn,nullptr,nullptr,ignoredL,ignoredR);
                }
            }
            // Scratch remains the unfaded logical MAIN used by STREAM.
            // Unsafe/oversized MAIN blocks cannot grant a fade receipt.
            const auto mainPatchFade=separateMainCopy&&internalMain?
                mainPatchEnvelope_.processCapturedPair(mainPatch,physicalMain,samples,
                    sampleRateHz_,routed,outputGate.hardware):
                armix::mixer::BusPatchEnvelope::Block{};
            const auto monitorPatchFade=monitorPatchEnvelope_.processCapturedPair(monitorPatch,
                nativeMonitor,samples,sampleRateHz_,routed&&nativePcm,outputGate.hardware);
            const auto patchFade=busPatchEnvelope_.process(outputs,outputChannels,
                internalMain?secondaryMainTap[0]:nullptr,internalMain?secondaryMainTap[1]:nullptr,
                samples,sampleRateHz_,routed&&nativePcm,outputGate.hardware||outputGate.secondary,
                programmePcm[0],programmePcm[1]);
            if(patchFade.phase!=armix::mixer::BusPatchEnvelope::idle){
                movedPeakL=movedPeakR=0.f;
                for(int i=0;i<samples;++i){
                    if(nativeMain[0])movedPeakL=std::max(movedPeakL,std::abs(nativeMain[0][i]));
                    if(nativeMain[1])movedPeakR=std::max(movedPeakR,std::abs(nativeMain[1][i]));
                }
            }
            if(cycle.fadeOut)handoff_.endCycle(cycle); // RT pointer publish only
            // Replace the physical outputs only for the explicitly initiated
            // wired probe, after the accepted render, and before any sink copy.
            // Recheck volatile authority before emitting PCM on any block.
            if (probing &&
                loopback_.emitProbe(outputs,outputChannels,samples,
                    dryRoutingLab_.epoch(),routed && nativePcm && outputGate.hardware &&
                    !outputGate.secondary && !secondaryOutput_.armed() &&
                    !cycle.fadeOut && !cycle.fadeIn && routedFxMove==0 &&
                    patchFade.phase==armix::mixer::BusPatchEnvelope::idle &&
                    mainPatchFade.phase==armix::mixer::BusPatchEnvelope::idle &&
                    monitorPatchFade.phase==armix::mixer::BusPatchEnvelope::idle &&
                    monitor_.load(std::memory_order_acquire) && directFence_.permitted() &&
                    !masterMute_.load(std::memory_order_acquire) &&
                    !routeReconfiguring_.load(std::memory_order_acquire) &&
                    !topologyPublicationMute_.load(std::memory_order_acquire),nativeMainPair))
            {
                extWasapi_.finish(extBlock,false);
                publishDriverBufferPeaks(0.f,0.f);
                renderPressure_.breakSequence();cadence_.breakSequence();
                return; // exclude calibration blocks from production timing evidence
            }
            // OUTPUT1: publish the SAME post-FX, post-fader, de-clicked MAIN
            // PCM once. The virtual endpoint never invokes MIX/VST3 again.
            // Hardware monitor mute remains INDEPENDENT: streaming may run
            // while every physical output on the current device is silent.
            const bool extScopeCurrent=extGraphComplete&&!probePermit&&extWorkspace==dryRoutingLab_.programmeWorkspace()&&
                outputLease.epoch==dryRoutingLab_.epoch();
            bool sharedMonitorQueued=false;
            if(outputGate.secondary) {
                const auto publishSecondary=[&](const float* l,const float* r) noexcept{
                    if(!secondaryOutput_.shared()){
                        secondaryOutput_.publish(secondaryTicket,l,r,samples);
                        return true;
                    }
                    if(extBlock.usesProtectedMonitor(secondaryTicket))
                        return extScopeCurrent&&secondaryTicket==secondaryOutput_.captureProducerTicket()&&
                            extBlock.protectedMonitorRendered(secondaryTicket);
                    sharedMonitorQueued=extScopeCurrent&&secondaryTicket==secondaryOutput_.captureProducerTicket()&&
                        extBlock.monitor(secondaryTicket,l,r);
                    return sharedMonitorQueued;
                };
                bool valid=false,admitted=false;
                // Only the currently selected Windows MON gets the PFL tap.
                // Otherwise retain the existing normal-source and clocked
                // silence paths, including custom programme invalidation.
                const bool audition=routed&&secondaryPflTap[0]&&secondaryPflTap[1]&&
                    patchFade.phase==armix::mixer::BusPatchEnvelope::idle;
                if(audition){
                    valid=programmeId?
                        programmePcm[0]&&programmePcm[1]&&programmeWorkspace==dryRoutingLab_.programmeWorkspace():
                        nativeMain[0]&&nativeMain[1];
                    admitted=publishSecondary(secondaryPflTap[0],secondaryPflTap[1]);
                }else if(programmeId) {
                    valid=routed&&programmePcm[0]&&programmePcm[1]&&
                        programmeWorkspace==dryRoutingLab_.programmeWorkspace();
                    if(valid)
                        admitted=publishSecondary(programmePcm[0],programmePcm[1]);
                    else
                        (void)publishSecondary(nullptr,nullptr);
                }else if(routed&&nativeMain[0]&&nativeMain[1]) {
                    admitted=publishSecondary(nativeMain[0],nativeMain[1]);
                    valid=true;
                }else
                    (void)publishSecondary(nullptr,nullptr);
                secondaryProgrammeAppliedTicket_.store(valid&&admitted?secondaryTicket:0,std::memory_order_release);
            }
            // Exactly one write to the endpoint; MON is mixed only after its
            // PFL/source/fade arbitration, never as a second endpoint writer.
            if((sharedMonitorQueued||extBlock.usesProtectedMonitor(secondaryTicket))&&
               secondaryTicket!=secondaryOutput_.captureProducerTicket()){
                extBlock.cancelMonitor();
                secondaryProgrammeAppliedTicket_.store(0,std::memory_order_release);
            }
            extWasapi_.finish(extBlock,routed&&outputGate.hardware&&extScopeCurrent);
            // MS3A2: loudness/dBTP measure the same selected hardware
            // destination as the actual MAIN render and FX move fade.
            const float* measured[2] = {nativeMain[0],nativeMain[1]};
            if(!independent_.active())masterLoudness_.publish(measured,2,samples);
            // Only actually routed audio can produce a live output meter.
            const float left=routed?dryRoutingLab_.peakLeft():0.f;
            const float right=routed?dryRoutingLab_.peakRight():0.f;
            const bool transitioning=cycle.fadeOut||cycle.fadeIn||
                patchFade.phase!=armix::mixer::BusPatchEnvelope::idle;
            const float audibleLeft=transitioning?movedPeakL:left;
            const float audibleRight=transitioning?movedPeakR:right;
            inputPeak_.store(juce::jmin(1.f,rawCapturePeak),std::memory_order_relaxed);
            postFxPeak_.store(juce::jmin(1.f,juce::jmax(left,right)),std::memory_order_relaxed);
            outputPeakL_.store(juce::jmin(1.f,audibleLeft),std::memory_order_relaxed);
            outputPeakR_.store(juce::jmin(1.f,audibleRight),std::memory_order_relaxed);
            outputPeak_.store(juce::jmin(1.f,juce::jmax(audibleLeft,audibleRight)),std::memory_order_relaxed);
            // ADD/REMOVE still need the R0B prepared shared-owner lifecycle;
            // only CH1 MOVE is now safe inside the routed render callback.
            // Secondary PCM is already copied; preserve logical MAIN meter
            // evidence before disarming the physical MAIN/MONITOR pins.
            if(!outputGate.hardware)
                for(int channel=0;channel<outputChannels;++channel)
                    if(outputs && outputs[channel])
                        juce::FloatVectorOperations::clear(outputs[channel],samples);
            // Audition is local to the existing MAIN driver pair. By this
            // point recording, DLMS, MON, EXTERNAL and STREAM already consumed
            // programme PCM. No Route Apply, MON prerequisite, or FX wait.
            if(editorAudition){
                const bool allowed=editorMainReady&&outputGate.hardware&&
                    physicalMain[0]&&physicalMain[1]&&physicalMain[0]!=physicalMain[1]&&
                    !probePermit&&!cycle.fadeOut&&mainPatchFade.phase==armix::mixer::BusPatchEnvelope::idle&&
                    samples<=maxFrames&&outputLease.epoch==dryRoutingLab_.epoch();
                if(allowed){
                    const auto key=(static_cast<std::uint64_t>(nativeMainPair[0]+1)<<32)|
                        static_cast<std::uint32_t>(nativeMainPair[1]+1);
                    const auto n=audioEditorPreview_.pull(editorPreviewScratch_[0].data(),
                        editorPreviewScratch_[1].data(),samples,static_cast<unsigned>(sampleRateHz_+.5),true);
                    editorMainMix_.apply(outputLease.epoch,key,physicalMain[0],physicalMain[1],samples,
                        editorPreviewScratch_[0].data(),editorPreviewScratch_[1].data(),static_cast<int>(n));
                }else{editorMainMix_.reset();audioEditorPreview_.unavailable();}
            }
            // Reuse the exact post-DSP/fade peaks rather than re-scanning PCM.
            const bool wroteMain=outputGate.hardware&&routed&&physicalMain[0]&&physicalMain[1];
            const bool wroteMonitor=internalMain&&outputGate.hardware&&routed&&nativeMonitor[0]&&nativeMonitor[1];
            if((internalMain||editorAudition)&&(wroteMain||wroteMonitor)){
                // Do not report the stream scratch as driver PCM. Prefer
                // restored MAIN; otherwise report the surviving MONITOR.
                const auto& pair=wroteMain?physicalMain:nativeMonitor;
                float l=0.f,r=0.f;
                for(int i=0;i<samples;++i){l=std::max(l,std::abs(pair[0][i]));
                    r=std::max(r,std::abs(pair[1][i]));}
                publishDriverBufferPeaks(l,r);
            }else publishDriverBufferPeaks(wroteMain?audibleLeft:0.f,wroteMain?audibleRight:0.f);
            const auto pressureRevision=nativePcm&&(wroteMain||wroteMonitor)&&!cycle.fadeIn&&!cycle.fadeOut&&
                routedFxMove==0&&!probePermit&&patchFade.phase==armix::mixer::BusPatchEnvelope::idle?
                dryRoutingLab_.renderedNativeRevision():0;
            // Fade-out receipt is visible only after hardware/tap PCM is processed.
            busPatchEnvelope_.acknowledge(patchFade);
            mainPatchEnvelope_.acknowledge(mainPatchFade);
            monitorPatchEnvelope_.acknowledge(monitorPatchFade);
            recordRenderTiming(beginUs,periodUs,outputLease.epoch,pressureRevision,nativePcm&&routed&&!probePermit);
            if(nativePcm&&routed&&!probePermit)performanceScope.complete();
            return;
        }
        // The only remaining stereo renderer is DIAGNOSTIC. It may emit
        // a bounded test tone or test capture but never host channel VST3
        // or become a fallback production mixer.
        jassert(armix::mixer::NativeRenderAuthority::mayRunDiagnostic(
            renderOwner));
        const bool enabled = monitor_.load (std::memory_order_relaxed)
                          && !topologyPublicationMute_.load (std::memory_order_acquire)
                          && !routeReconfiguring_.load (std::memory_order_acquire);
        const auto route = activeDiagnosticRoute;
        const bool toneTest = route == armix::diagnostics::Route::outputOnlyTone ||
                              route == armix::diagnostics::Route::mainOutputTone;
        std::array<int,2> outputPair{{0,1}};
        if(route==armix::diagnostics::Route::mainOutputTone) {
            const auto packed=mainTestPair_.load(std::memory_order_relaxed);
            outputPair={{static_cast<int>(packed&0xffffu),static_cast<int>(packed>>16)}};
            if(!dryRoutingLab_.ready() ||
               mainTestEpoch_.load(std::memory_order_relaxed)!=dryRoutingLab_.epoch())
                outputPair={{-1,-1}};
        }
        const auto testPair=armix::mixer::NativeOutputPairTap::select(outputs,outputChannels,outputPair);
        const bool captureTest = route == armix::diagnostics::Route::captureOnly;
        if (toneTest && testPair[0])
            testOutputFrames_.fetch_add (static_cast<std::uint64_t> (samples), std::memory_order_relaxed);
        if (captureTest && inputChannels > 0)
            testCaptureFrames_.fetch_add (static_cast<std::uint64_t> (samples), std::memory_order_relaxed);
        const bool muted = channelMute_.load (std::memory_order_relaxed)
                        || masterMute_.load (std::memory_order_relaxed);
        const float gain = masterGain_.load (std::memory_order_relaxed)
                         * channelGain_.load (std::memory_order_relaxed);
        const float pan = channelPan_.load (std::memory_order_relaxed);
        // Precomputed stereo pan matrix; no trigonometry, locks or allocations
        // in the realtime sample loop. 0 = transparent identity matrix.
        const auto matrix = armix::dsp::StereoPanMatrix::fromNormalized (pan);
        const bool mono = masterMono_.load (std::memory_order_relaxed);
        // Collapse POST-pan L/R with a 0.5 + 0.5 sum; keep equal outputs.
        // Coefficients are computed once per block outside the per-sample loop.
        const float monoL = 0.5f * (matrix.ll + matrix.rl);
        const float monoR = 0.5f * (matrix.lr + matrix.rr);
        const float rampStep = samples > 1 ? 1.f / static_cast<float> (samples - 1) : 0.f;
        const int fxMovePhase = fxMovePhase_.load (std::memory_order_acquire);
        // The same envelope applies to every output channel and sample.
        // Old graph reaches zero before the callback publishes new order.
        const bool fxFadeOut = fxMovePhase == 1;
        const bool fxFadeIn = fxMovePhase == 2;
        float inPeak = 0.f, postFxPeak = 0.f, outPeak = 0.f;
        float outPeakL = 0.f, outPeakR = 0.f;
        for (int offset = 0; offset < samples; offset += maxFrames)
        {
            const int frames = juce::jmin (maxFrames, samples - offset);
            // Preallocated backing store: no resizing/capacity bookkeeping in RT.
            // Test-only stereo buffers are preallocated. There is no VST
            // buffer view or plugin dispatch in the diagnostic-only path.
            if (toneTest)
            {
                auto* left = scratch_.getWritePointer (0);
                auto* right = scratch_.getWritePointer (1);
                const bool audible = testPair[0] && enabled && !masterMute_.load (std::memory_order_relaxed);
                for (int i = 0; i < frames; ++i)
                    left[i] = right[i] = diagnosticTone_.next (audible);
            }
            for (int c = 0; c < 2; ++c)
            {
                float* dst = scratch_.getWritePointer (c);
                const float* src = inputChannels > c ? inputs[c]
                                  : inputChannels > 0 ? inputs[0] : nullptr;
                if (!toneTest)
                {
                    if (src)
                        juce::FloatVectorOperations::copy (dst, src + offset, frames);
                    else
                        juce::FloatVectorOperations::clear (dst, frames);
                }
                for (int i = 0; i < frames; ++i)
                    if (!toneTest) inPeak = juce::jmax (inPeak, std::abs (dst[i]));
            }
            // This is a 0-FX diagnostic route. The old stereo VST dispatch
            // was unreachable after explicit M4 routing became mandatory;
            // do not resurrect it as a second engine.
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* processed = scratch_.getReadPointer (ch);
                for (int i = 0; i < frames; ++i)
                    postFxPeak = juce::jmax (postFxPeak, std::abs (processed[i]));
            }
            for (int c = 0; c < outputChannels; ++c)
            {
                if (!outputs[c]) continue;
                const float* left = scratch_.getReadPointer (0);
                const float* right = scratch_.getReadPointer (1);
                float* dst = outputs[c] + offset;
                if(toneTest && (!testPair[0] || (c!=outputPair[0] && c!=outputPair[1]))) {
                    juce::FloatVectorOperations::clear(dst,frames);
                    continue;
                }
                const float fromL = mono ? monoL : (c == 0 ? matrix.ll : matrix.rl);
                const float fromR = mono ? monoR : (c == 0 ? matrix.lr : matrix.rr);
                float channelPeak = 0.f;
                for (int i = 0; i < frames; ++i)
                {
                    const float mapped = toneTest ? left[i] : fromL * left[i] + fromR * right[i];
                    const auto phase = (offset + i) * rampStep;
                    const float graphRamp = cycle.fadeOut ? 1.f - phase
                                          : cycle.fadeIn ? phase : 1.f;
                    const float fxRamp = armix::dsp::FxMoveRamp::gain (
                        fxMovePhase, offset + i, samples);
                    const float ramp = graphRamp * fxRamp;
                    const float value = captureTest ? 0.f
                        : toneTest ? mapped * ramp
                        : (enabled && !muted) ? mapped * gain * ramp : 0.f;
                    dst[i] = value;
                    channelPeak = juce::jmax (channelPeak, std::abs (value));
                }
                outPeak = juce::jmax (outPeak, channelPeak);
                if (c == outputPair[0]) outPeakL = juce::jmax (outPeakL, channelPeak);
                if (c == outputPair[1]) outPeakR = juce::jmax (outPeakR, channelPeak);
            }
        }
        if (!independent_.active())
        {
            const float* measured[2] = {
                outputs && outputChannels>0 ? outputs[0] : nullptr,
                outputs && outputChannels>1 ? outputs[1] : nullptr
            };
            masterLoudness_.publish(measured,juce::jmin(outputChannels,2),samples);
        }
        inputPeak_.store (juce::jmin (1.f, inPeak), std::memory_order_relaxed);
        postFxPeak_.store (juce::jmin (1.f, postFxPeak), std::memory_order_relaxed);
        publishDriverBufferPeaks(outPeakL,outPeakR);
        if(route==armix::diagnostics::Route::mainOutputTone)
            mainTestPeak_.store(juce::jmax(mainTestPeak_.load(std::memory_order_relaxed),outPeak),
                                std::memory_order_relaxed);
        outputPeak_.store (juce::jmin (1.f, outPeak), std::memory_order_relaxed);
        outputPeakL_.store (juce::jmin (1.f, outPeakL), std::memory_order_relaxed);
        outputPeakR_.store (juce::jmin (1.f, outPeakR), std::memory_order_relaxed);
        if (fxFadeOut)
        {
            // The last emitted sample of this block is exactly zero.
            // Switch order only after all outputs were rendered. Next block
            // starts at zero under the NEW order, so there is no step edge.
            cycle.graph->orderPacked.store (
                fxMovePendingOrder_.load (std::memory_order_acquire),
                std::memory_order_release);
            fxMovePhase_.store (2, std::memory_order_release);
        }
        else if (fxFadeIn)
            fxMovePhase_.store (0, std::memory_order_release);

        if (cycle.fadeOut)
        {
            // Ownership remains with stagedOwner_ until message thread ack.
            handoff_.endCycle (cycle);
            const auto* switched = handoff_.current();
            if (switched && switched->hasRecallState)
            {
                channelGain_.store (switched->channelLinear, std::memory_order_relaxed);
                masterGain_.store (switched->masterLinear, std::memory_order_relaxed);
                setChannelPan (switched->pan);
                setChannelMuted (switched->channelMute);
                setMasterMuted (switched->masterMute);
                totalLatency_.store (switched->latency, std::memory_order_relaxed);
            }
        }
        recordRenderTiming(beginUs,periodUs);
    }

    // Same two timestamps and atomic updates, but account for the final
    // physical clearing and meter publication in every measured render.
    void recordRenderTiming(std::uint64_t beginUs,double periodUs,
            std::uint64_t epoch=0,std::uint64_t revision=0,bool profileNative=false) noexcept {
        const auto endUs=clockMicros();
        if(endUs<beginUs){renderPressure_.breakSequence();cadence_.breakSequence();return;}
        const auto elapsedUs = endUs - beginUs;
        renderPressure_.finish(epoch,revision,beginUs,elapsedUs,periodUs);
        lastCallbackUs_.store (elapsedUs, std::memory_order_relaxed);
        publishMax (worstCallbackUs_, elapsedUs);
        realtimeHistogram_.observe (elapsedUs, periodUs);
        if(profileNative){
            const auto token=armix::rt::PerformanceObservation::current();
            if(token&&std::isfinite(periodUs)&&periodUs>0.)
                performanceCallback_.observe(token,elapsedUs*1000,static_cast<std::uint64_t>(periodUs*1000.),armix::rt::PerformanceObservation::currentFrames());
        }
        if (static_cast<double> (elapsedUs) > periodUs * 0.80)
            slowCallbacks_.fetch_add (1, std::memory_order_relaxed);
        if (static_cast<double> (elapsedUs) > periodUs)
            overBudgetCallbacks_.fetch_add (1, std::memory_order_relaxed);
    }
};
