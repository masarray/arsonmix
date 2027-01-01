// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync,mkdtempSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {fileURLToPath} from 'node:url';
import {execFileSync} from 'node:child_process';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const main=read('src/Main.cpp');
const engine=read('src/LiveAudioEngine.h');
const policy=read('engine/device/AudioContinuityPolicy.h');
const coordinator=read('src/NativeDeviceApplyCoordinator.h');
const sessionRecovery=read('src/NativeMixerSessionRecovery.h');
const cmake=read('CMakeLists.txt');

test('display sleep never changes logical mixer intent or device configuration',()=>{
  assert.match(main,/WM_POWERBROADCAST/);
  assert.match(main,/PBT_APMSUSPEND/);
  assert.match(main,/PBT_APMRESUMEAUTOMATIC/);
  assert.match(main,/Screen\/monitor power events are NOT a system suspend/);
  assert.match(policy,/displayOff, displayOn, systemSuspend, systemResume/);
  assert.match(policy,/changeMixerIntent\(NativePowerEvent\)/);
  assert.match(engine,/mainOutputIntent_\.operatorRequested\(value\)/);
  assert.match(engine,/mainOutputIntent_\.deviceInterrupted\(\)/);
  const listener=main.split('void changeListenerCallback (juce::ChangeBroadcaster*) override')[1]
    .split('void timerCallback() override')[0];
  assert.doesNotMatch(listener,/deviceSettingsDirty_\s*=\s*true/);
});

test('reconnect is to the exact previously selected endpoint without silent fallback',()=>{
  assert.match(main,/rememberSavedWasapiProfile\(saved.get\(\)\)/);
  assert.match(main,/verifiedWasapiSetup_/);
  assert.match(main,/serviceWasapiDeviceContinuity\(\)/);
  assert.match(main,/finishAudioSetupAndRecoverMixer\(\)/);
  assert.match(main,/!device \|\| !device->isOpen\(\) \|\| directCallbackStalled_/);
  assert.match(main,/actual\.outputDeviceName!=wanted\.outputDeviceName/);
  assert.match(main,/actual\.inputDeviceName!=wanted\.inputDeviceName/);
  assert.match(coordinator,/wasapiRecovery/);
  assert.match(coordinator,/setup\.inputDeviceName\.isEmpty\(\)\?0:2/);
  assert.match(main,/if\(powerNoticeHwnd_\)/);
  assert.doesNotMatch(main,/new juce::AudioDeviceManager/);
});

test('feedback protection gates the unsafe primary endpoint without modifying authored controls or STREAM',()=>{
  const protector=main.split('void protectKnownFeedbackLoop(const juce::String& fault)')[1]
    .split('void changeListenerCallback')[0];
  assert.match(protector,/VB-Cable capture\/playback self-loop/);
  assert.match(protector,/if\(engine_\.isMonitorEnabled\(\)\)engine_\.setOutputMuted\(true\)/);
  assert.doesNotMatch(protector,/setMasterMuted|setMonitorEnabled|disarmSecondaryOutput|setOutputHoldReason/);
  const gate=engine.split('void setOutputMuted (bool mute) noexcept')[1].split('bool isOutputMuted()')[0];
  assert.match(gate,/monitor_\.store/);
  assert.doesNotMatch(gate,/mainOutputIntent_|masterMute_|secondaryOutput_/);
  assert.match(main,/feedbackOutputTripNotified_=false;\s*engine_\.setMonitorEnabled\(true\)/);
  const stopped=engine.split('void audioDeviceStopped() override')[1]
    .split('static void renderOriginalChannelOneGraph')[0];
  assert.doesNotMatch(stopped,/setMasterMuted/);
  assert.match(engine,/mainOutputIntent_\.deviceInterrupted\(\)/);
});


test('WASAPI recovery fails closed against substituted endpoint names or pin masks',()=>{
  const comparison=main.split('static bool matchesPinnedWasapiReadback(')[1]
      .split('void rememberVerifiedWasapiSetup()')[0];
  assert.match(comparison,/actual\.inputDeviceName==wanted\.inputDeviceName/);
  assert.match(comparison,/actual\.outputDeviceName==wanted\.outputDeviceName/);
  assert.match(comparison,/getActiveInputChannels\(\)==wanted\.inputChannels/);
  assert.match(comparison,/getActiveOutputChannels\(\)==wanted\.outputChannels/);
  const reconnect=main.split('void serviceWasapiDeviceContinuity()')[1]
      .split('void protectKnownFeedbackLoop(')[0];
  assert.match(reconnect,/matchesPinnedWasapiReadback\(\*verifiedWasapiSetup_,live,device\)/);
  assert.match(reconnect,/matchesPinnedWasapiReadback\(wanted,actual,opened\)/);
  const remember=main.split('void rememberVerifiedWasapiSetup()')[1]
      .split('void observeNativeCallbackHeartbeat()')[0];
  assert.match(remember,/pinned\.useDefaultOutputChannels=false/);
  assert.match(remember,/pinned\.useDefaultInputChannels=false/);
});

test('session capture and shutdown keep requested MAIN through a device STOP',()=>{
  const capture=main.split('juce::String saveMixerSession(bool resumeMain')[1]
      .split('const auto pendingId=doc.id;')[0];
  assert.match(capture,/if\(monitoring\)engine_\.setOutputMuted\(true\)/);
  assert.match(capture,/engine_\.setOutputMuted\(false\)/);
  assert.doesNotMatch(capture,/engine_\.setMonitorEnabled\(/);
  const shutdown=main.split('~ConsoleWindow() override')[1]
      .split('engine_.stop();')[0];
  assert.match(shutdown,/engine_\.wantsMainContinuation\(\) && !operatorOutputMuted_/);
  assert.match(shutdown,/saveMixerSession\(resumeMain,\{\},true\)/);
});

test('automatic checkpoints cannot overwrite saved MAIN and device binding during STOP',()=>{
  const save=main.split('juce::String saveMixerSession(bool resumeMain')[1]
      .split('void openMixerFile(')[0];
  // Recovery is the single SAVE admission owner; Main provides physical
  // readback evidence. STOP must never be an implicit checkpoint success.
  const admit=sessionRecovery.split('static SavePlan planSave(')[1]
      .split('enum class OpenAction')[0];
  assert.match(save,/audio!=nullptr && audio->isOpen\(\)/);
  assert.match(save,/engine_\.mainInterruptedByDevice\(\)/);
  assert.match(save,/Recovery::planSave\(/);
  assert.match(admit,/c\.automatic && !c\.shutdownCheckpoint/);
  assert.match(admit,/!c\.physicalOpen \|\| !c\.directAuthorized \|\| c\.mainInterrupted/);
  assert.match(admit,/SaveAction::reject/);
  assert.match(save,/doc\.resumeMain=checkpointMainIntent\(resumeMain \|\| engine_\.wantsMainContinuation\(\)\)/);
  assert.match(main,/doc\.resumeMain=checkpointMainIntent\(engine_\.wantsMainContinuation\(\)\)/);
  const intent=main.split('std::optional<bool> checkpointMainIntent(bool continuing) const')[1]
      .split('autoMainCheckedRevision_')[0];
  assert.match(intent,/if\(operatorOutputMuted_\)[\s\S]*?outputHoldReason_=="OPERATOR_STOP" \|\| outputHoldReason_=="SAVED_MUTED" \|\|[\s\S]*?outputHoldReason_=="CHECKPOINT_RECOVERY"\)return false;[\s\S]*?return std::nullopt;/);
  assert.match(intent,/if\(continuing\)return true;\s*return std::nullopt;/);
  for(const transient of ['SHOW_RECALL','IO_RESET','NEW_SESSION','SESSION_ARCHIVED','FX_PLAYBACK_UNVERIFIED'])
    assert.doesNotMatch(intent,new RegExp(transient));
  assert.match(main,/pending\.capture\.usedRecoveryCheckpoint\|\|pending\.capture\.hasUnavailableState\)\s*\?std::optional<bool>\{false\}:checkpointMainIntent\(pending\.resumeMain\)/);
  assert.match(sessionRecovery,/context\.source==Source::head && !doc\.outputs\.secondaryMain\(\) && doc\.resumeMain\.value_or\(true\)/);
  const persistence=main.split('void persistApprovedAudioSettings(bool shutdown)')[1]
      .split('void timerCallback()')[0];
  assert.match(persistence,/if \(deviceSettingsDirty_\|\|saveVerifiedFirstRun\)/);
  assert.match(persistence,/activeDevice != nullptr && activeDevice->isOpen\(\)/);
  assert.match(persistence,/deviceSettingsDirty_ = false/);
  assert.ok(persistence.indexOf('deviceSettingsDirty_ = false')>
            persistence.indexOf('activeDevice->isOpen()'),
            'Do not consume a pending device profile while its driver is absent');
});

test('bounded retry + callback watchdog cannot spin in realtime PCM',()=>{
  assert.match(policy,/30000ull/);
  assert.match(main,/CallbackProgressWatch callbackProgressWatch_/);
  assert.match(policy,/now-progressMs_>=3500/);
  assert.match(policy,/now-tickMs_>1500/);
  const watch=policy.split('class CallbackProgressWatch final')[1].split('// A device epoch is disposable')[0];
  assert.match(watch,/else if\(!stalled_\)/);
  assert.doesNotMatch(watch,/\b(?:while|for)\s*\(/);
  assert.match(main,/AudioContinuityRetry wasapiRecovery_/);
  assert.match(cmake,/P0DisplayIdlePreservesAudioAndDeviceRecoveryIntent/);
});

test('approved machine profile remains pending on IO failure and flushes on normal exit',()=>{
  const persistence=main.split('void persistApprovedAudioSettings(bool shutdown)')[1]
    .split('void timerCallback() override')[0];
  assert.match(persistence,/if\(!shutdown&&now<deviceSettingsRetryAt_\)return/);
  assert.match(persistence,/deviceSettingsRetryAt_=now\+5000/);
  assert.ok(persistence.indexOf('return; // keep dirty')<persistence.indexOf('deviceSettingsDirty_ = false'));
  assert.ok(persistence.indexOf('lastAudioXml_=text')<persistence.indexOf('deviceSettingsDirty_ = false'));
  assert.match(main,/if\(!updaterProbeMode_\)persistApprovedAudioSettings\(true\)/);
  assert.match(main,/mixerSessionWorker_\.finishForShutdown\(true\);\s*engine_\.stop\(\)/);
});

test('cold MON resumes saved playback intent only after verified restored MAIN',()=>{
 const s=main.split('void serviceStartupSecondaryPreparation()')[1].split('// Same-session, same-graph recovery only')[0];
 assert.match(s,/mixerSessionRecoveryPending_\|\|startupIsolatedRestorePending_/);
 assert.match(s,/vendorSafeRecoveryActive\(\)/);
 assert.doesNotMatch(s,/startupFxGuard_/);
 // Keep crash journaling for FX independently of MON eligibility.
 assert.match(main,/if\(startupFxGuard_ && !startupIsolatedRestorePending_[\s\S]*?>=15000u\)/);
 assert.match(s,/!engine_\.secondaryResumeReady\(\)/);
 assert.match(s,/!engine_\.hasBoundMixerRoute\(\)/);
 assert.match(s,/current.selection.id!=wanted.id/);
 assert.match(s,/engine_\.connectSecondaryOutput\(wanted.name,wanted.id,shared\)/);
 assert.match(s,/coldMonitorAction\(wanted\.autoResume,operatorOutputMuted_,\s*engine_\.isMonitorEnabled\(\),engine_\.verifiedMainPlaybackObserved\(\)\)/);
 assert.match(s,/if\(action==ColdMonitorAction::wait\)return/);
 assert.match(s,/attempt\.poll\(engine_\.secondaryPlaybackTicket\(\),engine_\.dryRoutingLabEpoch\(\),/);
 assert.match(s,/engine_\.secondaryPlaybackObserved\(attempt.ticket\)/);
 assert.match(s,/receipt==ColdMonitorReceipt::playing[\s\S]*?SECONDARY_STARTUP_RESUMED/);
 assert.match(s,/startupSecondaryAttempt_=armix::device::ColdMonitorAttempt/);
 assert.match(s,/resume\?engine_\.enableSecondaryOutput\(wanted.name,wanted.id,shared\)/);
 assert.doesNotMatch(s,/setMonitorEnabled/);
 assert.match(s,/generation!=startupSecondaryRetry_\.generation\(\)/);
 assert.match(s,/epoch!=engine_\.dryRoutingLabEpoch\(\)/);
 assert.match(s,/startupSecondaryRetry_\.failed\(now\)/);
 assert.match(main,/cancelSecondaryContinuity\(\);\s*cancelStartupSecondaryPreparation\(\)/);
 assert.match(main,/serviceSecondaryContinuity\(\);\s*serviceStartupSecondaryPreparation\(\)/);
});

test('an unopened MON is not a primary-start fault and substituted PCM is not a receipt',()=>{
 const sink=read('engine/device/LiveSecondaryOutputDevice.h');
 const invalidation=sink.split('void invalidateSource()')[1].split('bool ready()')[0];
 assert.match(invalidation,/if\(!expectedRunning_\.load\(std::memory_order_acquire\)\)return;\s*markFault/);
 const close=sink.split('void stop()')[1].split('bool arm(')[0];
 assert.ok(close.indexOf('expectedRunning_.store(false')<close.indexOf('admission_.revoke()'));
 const receipt=engine.split('bool secondaryPlaybackObserved(')[1].split('bool secondaryFaulted()')[0];
 assert.match(receipt,/secondaryProgrammeAppliedTicket_\.load\(std::memory_order_acquire\)!=ticket\)return false/);
 assert.match(receipt,/secondaryOutput_\.playbackObserved\(ticket\)/);
 assert.match(receipt,/extWasapi_\.playbackReceipt\(secondaryExtChoice_\)\.observed/);
 assert.match(main,/MON startup: pending=/);
});

test('saved ASIO cold-open retries are bounded, exact-registration and single-callback',()=>{
 const s=main.split('void serviceStartupAsioRetry()')[1].split('void rememberSavedWasapiProfile(')[0];
 assert.match(s,/engine_\.start\(&settings,true\)/);
 assert.match(s,/startupAsioRetry_\.attempts\(\)>=3/);
 assert.match(s,/generation!=startupAsioRetry_\.generation\(\)/);
 assert.match(s,/!engine_\.savedAsioStartupRetryAvailable\(\)/);
 assert.match(engine,/if\(!attached_\)\s*\{\s*deviceManager_\.addAudioCallback \(this\)/);
 assert.match(engine,/startupAsioRetryIdentity_->sameDriverClass\(\*savedAsioPreflight\)/);
 assert.match(main,/!mixerSessionStartupInspected_ && !pendingStartupAsioSettings_/);
});
test('last saved MAIN mute and previous-generation recovery remain muted after restore',()=>{
 const s=main.split('juce::String restoreSavedMixerSession(')[1].split('juce::String saveMixerSession(')[0];
 assert.match(s,/const bool holdMain=usedPrevious\|\|\(doc.resumeMain.has_value\(\)&&!doc.resumeMain.value\(\)\)/);
 assert.match(s,/if\(holdMain\)\s*\{\s*setOutputHoldReason\(usedPrevious\?"CHECKPOINT_RECOVERY":"SAVED_MUTED"\);\s*autoMainEpoch_=0;\s*engine_\.setMonitorEnabled\(false\)/);
 assert.match(main,/if\(mixerSessionRecoveryPending_&&!startupMedia&&!vendorSafePlaybackCurrent\(\)\)return;/);
 assert.match(main,/checkpoint.source==Recovery::Source::head&&!operatorOutputMuted_&&[\s\S]*?!doc.masterMute&&doc.resumeMain.value_or\(true\)/);
});

test('smart checkpoint debounces and captures armed audio only with live-safe capability',()=>{
 const h=read('src/SessionCheckpointCadence.h');
 const roster=read('engine/core/DynamicChannelRoster.h');
 assert.match(h,/if\(!disarmed\) \{wasDisarmed_=false;return false;\}/);
 assert.match(h,/quietMs=2000, retryMs=5000, refreshMs=60000/);
 assert.match(h,/stamp!=stamp_/);
 assert.match(h,/now-lastAttempt_<refreshMs/);
 assert.match(roster,/if\(row.faderLinear!=gain\|\|row.pan!=pan\)\+\+liveStateRevision_/);
 assert.match(engine,/dryRoutingLab_\.sessionLiveControlRevision\(\)/);
 assert.match(main,/sessionCheckpointCadence_\.observe\(checkpointNow,engine_\.allOutputsDisarmed\(\)\|\|liveFullCheckpoint/);
 assert.match(main,/sessionCheckpointCadence_\.failed\(monotonicMilliseconds\(\)\)/);
 assert.doesNotMatch(main,/timerTicks_%720==0/);
});
test('recovered checkpoint is durably muted before atomic HEAD publication',()=>{
 const s=read('src/NativeMixerSessionStore.h');
 const recover=s.split('juce::String recoverPrevious(MixerSessionDocument& out')[1].split('private:')[0];
 assert.ok(recover.indexOf('writePointer(marker,pointer)')<recover.indexOf('writePointer(head,pointer)'));
 assert.match(recover,/verified.resumeMain=false/);
 assert.match(s,/if\(recovered.isEmpty\(\)\|\|recovered==pointer\)doc.resumeMain=false/);
});

test('late WASAPI cold startup binds the device before one guarded FX restore',()=>{
 const s=main.split('void serviceWasapiDeviceContinuity()')[1].split('void protectKnownFeedbackLoop(')[0];
 assert.match(s,/else if\(pendingStartupWasapi_\)\s*\{[\s\S]*?if\(!engine_\.finishManualAudioSetup\(\)\)/);
 assert.match(s,/pendingStartupWasapi_=false;\s*startupError_\.clear\(\)/);
 assert.match(main,/!pendingStartupAsioSettings_ && !pendingStartupWasapi_ && !catalog_\.factoryPending\(\)\s*&&\s*!catalog_\.mutating\(\)/);
 assert.match(main,/pendingStartupWasapi_=saved&&startupError_\.isNotEmpty\(\)/);
});
test('MON persistence retries newest accepted intent without reusing stale preference',()=>{
 const p=main.split('bool persistSecondaryPreference(')[1].split('bool forgetSecondaryStartupSelection(')[0];
 assert.match(p,/if\(!immediate&&now<secondaryPreferenceRetryAt_\)return false/);
 assert.match(p,/secondaryPreferenceRetryAt_=now\+5000/);
 assert.ok(p.indexOf('secondaryPreference_=std::move(next)')<p.indexOf('secondaryPreferenceDirty_=true'));
 assert.match(p,/return persistSecondaryPreference\(true\)/);
 assert.match(main,/if\(!updaterProbeMode_\)\(void\)persistSecondaryPreference\(true\)/);
 assert.match(main,/serviceSecondaryInventory\(\);\s*\(void\)persistSecondaryPreference\(\)/);
});

test('live checkpoint uses accepted metadata and immutable FX identity without muting or vendor capture',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const capture=lab.split('juce::String captureLiveMixerControls(')[1].split('static bool supportsSessionLiveCapture(')[0];
 assert.match(capture,/nativeAccepted_\.matches\(nativePublisher_,ep,rev\)/);
 assert.match(capture,/\(\*owner\)->instanceId/);
 assert.doesNotMatch(capture,/tryCaptureState|RealtimeRenderPermit|Thread::sleep|getStateInformation/);
 const host=main.split('juce::String saveLiveMixerControls()')[1].split('juce::String saveMixerSession(')[0];
 assert.doesNotMatch(host,/setOutputMuted|setMonitorEnabled|captureNativeMixerSession/);
 assert.match(host,/engine_\.captureLiveMixerControls\(doc\)/);
 assert.match(host,/lastMixerSessionFingerprint_\.clear\(\)/);
 assert.match(main,/liveCheckpointCadence_\.observeLive\(checkpointNow,!engine_\.allOutputsDisarmed\(\)/);
 const worker=read('src/NativeMixerSessionSaveWorker.h');
 assert.match(worker,/store\.commitLiveControls\(std::move\(doc_\)\)/);
 const store=read('src/NativeMixerSessionStore.h');
 assert.match(store,/if\(bound!=generation\)return OverlayResult::absent/);
 assert.match(store,/if\(base.logicalOnly\|\|draft.logicalOnly\|\|base.id!=draft.id\)return false/);
 assert.match(store,/old.catalogId!=fx.catalogId\|\|old.path!=fx.path\|\|old.uid!=fx.uid/);
 assert.match(store,/staging.overwriteTargetFileWithTemporary\(\)/);
});

test('ASIO vendor panel preserves operator desire and only resumes the same verified driver',()=>{
 const p=main.split('void showAsioControlPanel(')[1].split('void chooseStudioBackup()')[0];
 assert.match(p,/const bool resume=engine_\.wantsMainContinuation\(\)&&!operatorOutputMuted_/);
 assert.match(p,/engine_\.beginManualAudioSetup\(true\)/);
 assert.match(p,/returned->getName\(\)==driverName/);
 assert.match(p,/sameDriver && finishAudioSetupAndRecoverMixer\(\)/);
 assert.match(p,/resume&&!operatorOutputMuted_&&engine_\.wantsMainContinuation\(\)\)requestAutomaticMain\(false\)/);
 assert.match(p,/ASIO_PANEL_BEGIN/);
 assert.doesNotMatch(p,/setOutputHoldReason|operatorOutputMuted_\s*=|setMonitorEnabled\(true\)/);
 const restore=main.split('juce::String restoreSavedMixerSession(')[1].split('juce::String saveMixerSession(')[0];
 assert.match(restore,/retainedDoc\.resumeMain=checkpointMainIntent\(engine_\.wantsMainContinuation\(\)\)/);
 assert.doesNotMatch(restore,/retainedDoc\.resumeMain=false/);
 assert.match(restore,/const bool holdMain=usedPrevious/);
});
test('nested device transaction permits explicit STOP but rejects ARM with native ACK',()=>{
 const a=main.split('void onAction (const juce::var& args)')[1];
 assert.match(a,/const bool outputIntent=action=="monitor"&&args\.getProperty\("value",\{\}\)\.isBool\(\)/);
 assert.match(a,/action!="audioDeviceApply" && !outputIntent/);
 const monitor=a.split('else if (action == "monitor" && value.isBool())')[1].split('else if (action == "dryTest"')[0];
 assert.match(monitor,/if \(arm && deviceApply_\.busy\(\)\)/);
 assert.match(monitor,/if \(fault.isEmpty\(\)\) \{\s*setOutputHoldReason\(arm\?nullptr:"OPERATOR_STOP"\)/);
 assert.match(monitor,/arMixAudioArmAck/);
});

test('Same-device MAIN and MONITOR remaps use only their exact physical pair',()=>{
 const bus=main.split('void handlePhysicalBusOutput(')[1].split('std::optional<SecondaryContinuity> retainedSecondaryContinuity')[0];
 assert.match(bus,/error=patch\(true\);/);
 assert.match(bus,/beginPhysicalBusPatchFade\(scope\)/);
 assert.match(bus,/finishPhysicalBusPatchFade\(engine_\.isMonitorEnabled\(\),scope\)/);
 assert.match(bus,/previousRevision==engine_\.outputArmRevision\(\)/);
 assert.doesNotMatch(bus,/setOutputMuted|disarmSecondaryOutput|cancelSecondaryContinuity|requestAutomaticMain/);
 const ack=main.split('void emitPhysicalBusOutputAck(')[1].split('static LiveAudioEngine::OutputFadeScope')[0];
 assert.match(ack,/if\(error.isEmpty\(\)&&!deviceApply_\.busy\(\)&&!directCallbackStalled_\)\s*emitApprovedNativeSnapshot\(\)/);
 assert.doesNotMatch(ack,/emitNotice/);
 const audio=engine.split('const auto mainPatch=mainPatchEnvelope_.capture();')[1];
 assert.match(audio,/monitorPatchEnvelope_\.capture\(\)[\s\S]*?captureNativeOutputLease\(\)/);
 assert.match(audio,/mainPatchEnvelope_\.processCapturedPair\(mainPatch,physicalMain/);
 assert.match(audio,/const auto nativeMain=internalMain\?secondaryMainTap:physicalMain/);
 const panic=main.split('if(mapping.operation=="PANIC_MUTE")')[1].split('// Existing control-thread guards')[0];
 assert.match(panic,/pendingVendorStream_\.reset\(\)/);
 assert.match(panic,/cancelStartupSecondaryPreparation\(\)/);
 assert.match(panic,/engine_\.disarmSecondaryOutput\(\)/);
 assert.ok(panic.indexOf('engine_.disarmSecondaryOutput()')<panic.indexOf('rememberSecondaryPreference('));
 assert.match(panic,/secondaryPreference_->prepare,false/);
});

test('physical bus remap waits for AUDIO fade receipt with bounded CONTROL lease',()=>{
 const p=main.split('void servicePendingPhysicalBusPatch()')[1].split('void serviceSecondaryContinuity()')[0];
 assert.match(p,/monotonicMilliseconds\(\)\)>=p.deadline/);
 assert.match(p,/if\(!engine_\.physicalBusPatchFadeReady\(physicalBusFadeScope\(p.args\)\)\)return/);
 assert.match(p,/handlePhysicalBusOutput\(args,true\)/);
 assert.match(p,/engine_\.beginPhysicalBusPatchFade\(scope\)/);
 assert.match(p,/Purpose::busOutputPatch/);
 assert.match(engine,/busPatchEnvelope_\.process\(outputs,outputChannels/);
 assert.match(engine,/monitorPatchEnvelope_\.processCapturedPair\(monitorPatch,\s*nativeMonitor,samples,sampleRateHz_,routed&&nativePcm,outputGate.hardware\)/);
 assert.ok(engine.indexOf('busPatchEnvelope_.process(outputs,outputChannels')<engine.indexOf('publishSecondary(nativeMain[0],nativeMain[1])'));
 assert.ok(engine.indexOf('publishSecondary(nativeMain[0],nativeMain[1])')<engine.indexOf('busPatchEnvelope_.acknowledge(patchFade)'));
 // Service both transitions before the busy-lease return.
 assert.match(main,/servicePendingPhysicalBusPatch\(\);\s*serviceRackTransition\(\);\s*if\(deviceApply_\.busy\(\)\)\s*\{\s*observeNativeCallbackHeartbeat\(\);[^\n]*\n\s*return;/);
});

test('integrated FIELD serializes physical bus remap with FX rack file operations',()=>{
 const rack=main.split('bool rackFileOperationBusy() const')[1].split('void chooseNamedIoProfile(')[0];
 assert.match(rack,/deviceApply_\.busy\(\)/);
 assert.match(rack,/if\(!current\(\)\)return finish\("FAILED"/);
 assert.match(rack,/safe->engine_\.rackFileTargetAvailable\(ep,rev,roster,channel\)/);
 const bus=main.split('void handlePhysicalBusOutput(')[1].split('void serviceSecondaryContinuity()')[0];
 assert.match(bus,/Purpose::busOutputPatch/);
 assert.match(bus,/if\(!\*lease\|\|!id.startsWith/);
 const actions=main.split('void onAction (const juce::var& args)')[1];
 assert.match(actions,/if\(action=="fxRackFileReadback"\)return readFxRackFileResult\(args\)/);
 assert.match(actions,/cancelPendingPhysicalBusPatch\("BUS OUTPUT: superseded by operator action"\)/);
});

test('FX file transition preserves the operator gates and the callback verifies committed PCM',()=>{
 const t=main.split('void finishRackTransition(')[1].split('void chooseFxRackFile(')[0];
 assert.match(t,/nativeTopologyMatches\(job.epoch,job.revision\)/);
 assert.match(t,/monotonicMilliseconds\(\)\)>=job.deadline/);
 assert.ok(t.indexOf('if(!engine_.physicalBusPatchFadeReady())return;')<t.indexOf('error=job.operation();'));
 assert.match(t,/rackOutputRevisionObserved\(job.epoch,job.revision\)/);
 assert.match(t,/finishPhysicalBusPatchFade\(!engine_.allOutputsDisarmed\(\)\)/);
 const capture=engine.split('juce::String captureRackFile(')[1].split('struct PreparedRackFile')[0];
 assert.match(capture,/rackSupportsLiveSnapshot/);
 assert.match(capture,/\(!live&&!rackFileAllowed/);
 const choose=main.split('void chooseFxRackFile(')[1].split('void chooseNamedIoProfile(')[0];
 assert.doesNotMatch(choose,/setOutputHoldReason|operatorOutputMuted_\s*=|setMonitorEnabled\(/);
 assert.match(choose,/rackArchive\(\[file,rack,track,manifest\]\{\s*return track\?armix::storage::NativeTrackExport::save\(file,\*manifest,\*rack\):Archive::save\(file,\*rack\)/);
});


test('live rack archive verifies callback revision without muting or rearming any sink',()=>{
 const local=main.split('if(job.local){')[1].split('if(!engine_.nativeTopologyMatches(job.epoch,job.revision)||')[0];
 assert.match(local,/rackOutputRevisionObserved/);
 assert.doesNotMatch(local,/setOutputMuted|disarmSecondaryOutput|finishPhysicalBusPatchFade|requestAutomaticMain/);
 const run=main.split('if(local&&!engine_.allOutputsDisarmed()){')[1].split('if(!quietRequired')[0];
 assert.match(run,/Purpose::fxRackFile/);
 assert.match(run,/if\(error.isNotEmpty\(\)\)return complete\(error\)/);
 assert.doesNotMatch(run,/beginPhysicalBusPatchFade|disarmSecondaryOutput/);
 const rack=read('src/LiveDryRoutingLab.h').split('NativeBusResult replaceRackFile(')[1].split('bool serviceRuntimeLatencyReplacement(')[0];
 assert.match(rack,/if\(live\)fx.rackJoin=target/);
 assert.match(rack,/outputsDisarmed,std::move\(fx\),false,live,nullptr,nullptr,live/);
 assert.match(rack,/current rack retained/);
});

test('session capture cannot reopen MAIN after a newer operator STOP or device/graph change',()=>{
 const s=main.split('juce::String saveMixerSession(bool resumeMain')[1].split('const auto pendingId=doc.id;')[0];
 assert.match(s,/Purpose::mixerSessionCapture/);
 assert.ok(s.indexOf('Purpose::mixerSessionCapture')<s.indexOf('engine_.captureNativeMixerSession(doc,states)'));
 assert.match(s,/const auto revision=engine_\.outputArmRevision\(\)/);
 assert.match(s,/mayResumeCapturedMain\(monitoring,epoch,revision,operatorOutputMuted_\)/);
 assert.match(s,/if\(mayResume\(\) && engine_\.liveOutputArmFault\(false\)\.isEmpty\(\) && mayResume\(\)\)/);
 assert.match(policy,/return wasArmed && sameRoute && !operatorMuted && desired\(\) && !interrupted\(\)/);
 const capture=engine.split('juce::String captureNativeMixerSession(')[1].split('struct MixerBindingInspection')[0];
 assert.match(capture,/captureEpoch!=dryRoutingLabEpoch\(\)/);
 assert.match(capture,/current=deviceManager_\.getCurrentAudioDevice\(\)/);
 assert.match(capture,/current!=device \|\| !current->isOpen\(\)/);
 assert.match(capture,/document\.binding=readMixerBinding\(\*current\)/);
 assert.doesNotMatch(capture,/readMixerBinding\(\*device\)/);
});


test('authorized MAIN rollback and saved explicit resume do not depend on capture pins',()=>{
 const rollback=main.split('case Apply::Outcome::recoveryRequired: {')[1].split('// A Windows native Explorer picker')[0];
 assert.match(rollback,/if\(restored&&previousMonitor\)requestAutomaticMain\(false\)/);
 assert.match(rollback,/if\(restored\)resumeStream\(true\)/);
 const start=main.indexOf('const bool holdMain=usedPrevious');
 const end=main.indexOf('juce::String saveLiveMixerControls()',start);
 const restore=main.slice(start,end);
 assert.match(restore,/const bool savedMainRequested=doc\.resumeMain\.value_or\(false\)/);
 assert.ok(restore.indexOf('savedMainRequested=')<restore.indexOf('std::move(doc)'));
 // Named vendor ASIO can use restart recovery without changing the
 // legacy first-sound policy. Only explicit saved MAIN intent (or the
 // existing ASIO4ALL exception) permits arming without capture.
 assert.match(restore,/const bool legacyAggregate=armix::session::MixerDeviceBindingPolicy::isAsio4All\(doc.binding\)/);
 assert.ok(restore.indexOf('legacyAggregate=')<restore.indexOf('std::move(doc)'));
 // The shared completion must apply saved MAIN intent only after accepted
 // publication, whether the synchronous or isolated path supplies the result.
 assert.match(restore,/const auto finish=\[this,acceptSessionIdentity,holdMain,usedPrevious,plan,/);
 assert.match(restore,/if\(error.isNotEmpty\(\)\)\s*\{[\s\S]*?return error;\s*\}(?:\s*\/\/[^\n]*\n)*\s*mixerSessionStartupInspected_=true;\s*mixerSessionRecoveryPending_=false;/);
 assert.match(restore,/failure=safe->restoreDeviceMixerSession\([\s\S]*?&factory,allowFxHold\);\s*\}\s*const auto result=finish\(failure\)/);
 assert.match(restore,/error=restoreDeviceMixerSession\(std::move\(doc\),states,\s*plan\.replacePristineStartup,plan\.bindingMode,nullptr,allowFxHold\);\s*return finish\(error\)/);
 assert.match(restore,/if\(plan.resumeMain\)\s*requestAutomaticMain\(!savedMainRequested && !selectedOutputOnlyStartup &&\s*!\(legacyAggregate&&plan.bindingMode==MixerBindingMode::verifiedAsioRestart\)\)/);
 assert.match(restore,/if\(holdMain\)\s*\{[\s\S]*?engine_\.setMonitorEnabled\(false\)/);
 const auto=main.split('void serviceAutomaticMain()')[1].split('void requestAutomaticMain')[0];
 assert.match(auto,/if\(operatorOutputMuted_\)\{autoMainEpoch_=0;return;\}/);
 assert.match(auto,/autoMainEpoch_!=engine_\.dryRoutingLabEpoch\(\)/);
 assert.match(auto,/engine_\.liveOutputArmFault\(requireInput\)/);
});

test('retained ASIO pin correction never blocks verified MAIN reattach or reopens a vendor on the GUI timer',()=>{
 const recovery=main.split('void serviceAsioMixerRestart()')[1].split('// Load only the previously committed device XML')[0];
 const correction=recovery.slice(recovery.indexOf('if(engine_.asioRestartPinCorrection())'),
   recovery.indexOf('const auto error=engine_.reattachRetainedAsioMixer()'));
 assert.match(correction,/ASIO_PIN_CORRECTION_DEFERRED/);
 assert.doesNotMatch(correction,/return;|bindFailed\(|openSelectedAudioDevice\(|driverTransaction\(/);
 assert.match(recovery,/if\(retained && \(missingDevice \|\| directCallbackStalled_\)\)return/);
 const reattach=engine.split('bool reattachRetainedAsioMixer(')[1].split('bool hasPristineSilentMixerAwaitingAsio()')[0];
 assert.match(reattach,/Policy::apply\(document,inspected.live,inspected.outputs,inspected.callbackInputs,mode\).isNotEmpty\(\)/);
 assert.match(reattach,/dryRoutingLab_\.rebindRetainedAsioSession/);
});

test('offline edited mixer recovery uses verified active pins rather than stale retained mask suggestions',()=>{
 const recovery=main.split('void serviceRetainedOfflineRecovery()')[1].split('void serviceAsioMixerRestart()')[0];
 assert.match(recovery,/if\(!engine_\.authorizeRetainedAsioRestart\(\)\)return;/);
 assert.doesNotMatch(recovery,/asioRestartPinCorrection\(|openSelectedAudioDevice\(|driverTransaction\(/);
 assert.match(recovery,/mode=MixerBindingMode::verifiedAsioRestart/);
 assert.match(recovery,/finishAudioSetupAndRecoverMixer\(mode,true\)/);
 const restore=main.split('bool finishAudioSetupAndRecoverMixer(')[1].split('const bool bound=engine_.finishManualAudioSetup')[0];
 assert.match(restore,/auto doc=logicalMixer_\.workspace\(\)\.document\(\)/);
 assert.match(restore,/restoreDeviceMixerSession\(std::move\(doc\),states,false,bindingMode,nullptr,allowFxHold\)/);
 assert.match(restore,/return finishOfflineMixerRebind\(error,id,resume\)/);
 const accept=main.split('bool finishOfflineMixerRebind(')[1].split('bool finishAudioSetupAndRecoverMixer(')[0];
 assert.ok(accept.indexOf('return false;')<accept.indexOf('retainedOfflineFxActive_=false'));
 assert.match(accept,/if\(resume && !operatorOutputMuted_\)requestAutomaticMain\(false\)/);
 assert.match(recovery,/safe->finishOfflineMixerRebind\(failure,id,resume\)/);
});

test('silent track and standalone AUX creation keep both output gates and existing secondary recovery lease',()=>{
 const wrapper=main.split('LiveDryRoutingLab::NativeBusResult withNativeTopologyContinuity(')[1].split('struct PendingPhysicalBusPatch')[0];
 const silent=wrapper.split('if(silentAddition){')[1].split('return result;')[0];
 assert.match(silent,/result=edit\(\)/);
 assert.match(silent,/pendingVendorStream_->revision=after/);
 assert.match(silent,/secondaryContinuity_->revision=after/);
 assert.doesNotMatch(silent,/disarmSecondaryOutput|setOutputMuted|setMonitorEnabled|requestAutomaticMain|cancelSecondaryContinuity/);
 const track=engine.split('LiveDryRoutingLab::NativeBusResult createNativeInputChannel(')[1].split('LiveDryRoutingLab::NativeBusResult removeNativeInputChannel(')[0];
 assert.match(track,/if\(silentAddition&&!allOutputsDisarmed\(\)\)/);
 assert.match(track,/dormantAdditionReady\(epoch,pcmRevision\)/);
 assert.match(track,/name,format,false,\{\},0,false,true/);
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 assert.match(core,/renderOrder_\.size\(\)!=old\.renderOrder_\.size\(\)/);
 assert.match(core,/renderOrder_\[k\]=controlIndex_\.at\(id\.value\)/);
 assert.match(core,/channelScheduled\(n\.id\)\|\|n\.inputL>=0\|\|n\.playerDeckId/);
});

test('secondary PCM uses a render-start generation and reset waits for SC reader reservations',()=>{
 const device=read('engine/device/LiveSecondaryOutputDevice.h');
 const start=engine.indexOf('const auto secondaryTicket=secondaryOutput_.captureProducerTicket()');
 const render=engine.indexOf('const bool routed=dryRoutingLab_.process(',start);
 const publish=engine.indexOf('publishSecondary(nativeMain[0],nativeMain[1])',render);
 assert.ok(start>=0&&render>start&&publish>render);
 const arm=device.split('bool arm(bool requested) {')[1].split('void disarm()')[0];
 assert.match(arm,/if\(!requested\) \{disarm\(\);return true;\}/);
 assert.ok(arm.indexOf('if(!ready() || faulted())return false;')<arm.indexOf('if(captureProducerTicket())return true;'));
 assert.ok(arm.indexOf('if(captureProducerTicket())return true;')<arm.indexOf('admission_.beginRearm()'));
 assert.match(device,/const auto ticket=admission_\.beginRearm\(\)/);
 assert.match(device,/while\(publishers_\.load\(\)!=0 \|\| consumers_\.load\(\)!=0\)/);
 assert.match(device,/publishers_\.fetch_add\(1\);\s*if\(ticketValid\(ticket\)\)/);
 assert.match(device,/consumers_\.fetch_add\(1\);\s*if\(owner\.ticketValid\(ticket\)\)/);
 assert.match(device,/owner\.bridge_\.pull\(output,2,frames\);\s*[\s\S]*?if\(!owner\.ticketValid\(ticket\)\)/);
 assert.match(device,/if\(owner\.expectedRunning_\.load/);
 assert.match(policy,/authorized_\.load\(\)==ticket&&generation_\.load\(\)==ticket/);
});


test('silent removal is native-verified before avoiding secondary disarm; active deletion retains ordinary path',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 const publisher=read('engine/core/DynamicNativeSessionPublisher.h');
 assert.match(core,/old\.channelScheduled\(removed\)\|\|retired\.inputL>=0/);
 assert.match(publisher,/!dormantRosterEdit&&retiring\.value&&previous/);
 assert.match(lab,/nativePublisher_\.externalOutputDormant\(ep,rev,id\)/);
 assert.match(engine,/if\(silentRemoval&&!allOutputsDisarmed\(\)\)/);
 assert.match(main,/engine_\.removeNativeInputChannel\(ep,rev,roster,target,true\)/);
 assert.match(main,/target,true,false,true\)/);
 assert.match(main,/SILENT_REMOVE_CONTINUITY_NOT_VERIFIED/);
});

test('authorized secondary callback without a complete native tap emits clocked silence, not stale PCM',()=>{
 const device=read('engine/device/LiveSecondaryOutputDevice.h');
 const lab=read('src/LiveDryRoutingLab.h');
 const bridge=read('engine/device/AdaptiveClockBridge.h');
 assert.match(engine,/if\(outputGate\.secondary\)\s*\{[\s\S]*?if\(routed&&nativeMain\[0\]&&nativeMain\[1\]\)[\s\S]*?publishSecondary\(nullptr,nullptr\)/);
 assert.match(device,/if\(ticketValid\(ticket\)\)\s*\{\s*if\(left&&right\)/);
 assert.match(device,/bridge_\.pushSilence\(frames\);\s*substitutedFrames_\.fetch_add/);
 assert.match(device,/bridge_\.resetStopped\(\);[^\n]*\n\s*substitutedFrames_\.store\(0/);
 assert.match(bridge,/int pushSilence\(int frames\)[\s\S]*?return push\(zero,1,frames\)/);
 assert.match(lab,/const auto silence=\[&\]\(\) noexcept \{[\s\S]*?if\(actualOutputPair\)\*actualOutputPair=\{\{-1,-1\}\};[\s\S]*?if\(secondaryMainTap\)\*secondaryMainTap=\{\{nullptr,nullptr\}\};/);
 assert.match(engine,/"secondaryOutputSubstitutedFrames"/);
 const stop=device.split('void stop() {')[1].split('bool arm(bool requested)')[0];
 assert.match(stop,/admission_\.revoke\(\);[\s\S]*?while\(publishers_\.load\(\)!=0\)[\s\S]*?substitutedFrames_\.store\(0/);
 assert.match(main,/"secondaryOutputPriming", "secondaryOutputSubstitutedFrames"/);
});

test('same-format physical source retarget preserves output generation and requires callback receipt',()=>{
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 const lab=read('src/LiveDryRoutingLab.h');
 const vm=read('web/approved-channel-strip-view-model.js');
 assert.match(core,/target=\(sequence<<32\)\|pair/);
 assert.match(core,/sourceAppliedTargets_\[i\]\.store\(target,std::memory_order_release\)/);
 assert.match(lab,/nativePublisher_\.setPhysicalSource\(ep,rev,id,[\s\S]*?&reply.sourceTicket/);
 assert.match(lab,/rememberLiveSourceChange\(\)/);
 assert.match(main,/if\(liveSwitch\)return engine_\.switchNativePhysicalSource\([\s\S]*?\},liveEdit,\[&\]\(const auto& gate\)\{[\s\S]*?engine_\.patchNativeInputSource\([\s\S]*?sourceId,gate\);/);
 assert.match(main,/\(player\?\(deck=="1"\|\|deck=="2"\):deck\.isEmpty\(\)\)/);
 assert.match(main,/"sourceSwitchTicket"/);
 const handler=main.split('if(action=="routingNativeSourcePatch"){').at(-1)
    .split('if(action=="routingNativeBusCreate"')[0];
 assert.match(handler,/sourceSwitchTicket[\s\S]*?publishPhysicalPatchAck\("arMixNativeSourceAck",juce::var\(ack.release\(\)\)\)/);
 assert.doesNotMatch(handler,/browser_\.emitEventIfBrowserIsVisible/);
 const receipt=main.split('void publishPhysicalPatchAck(')[1].split('void publishAudioDeviceApplyAck(')[0];
 assert.match(receipt,/deliverMixerPilotAck\(ack\)/);
 assert.match(vm,/channel.source\?\.appliedSwitchTicket===pending.sourceSwitchTicket/);
});


test('R1 admits a local input source handoff only when the live candidate retains routing and PDC',()=>{
 const entry=engine.split('LiveDryRoutingLab::NativeBusResult patchNativeInputSource(')[1].split('bool nativeLogicalEditMatches(')[0];
 const live=entry.slice(entry.indexOf('if(!lateSecondaryGate&&!allOutputsDisarmed())'),entry.indexOf('const auto oldSfx='));
 assert.match(live,/captureProducerTicket/);
 assert.match(live,/channel,left,right,stereo,false,\{\},virtualDeckId,valid/);
 assert.doesNotMatch(live,/setOutputMuted|disarmSecondaryOutput|editNativeInputTopology/);
 const graph=read('engine/core/DynamicPreparedMixerBlock.h');
 assert.match(graph,/sourceTimelines_!=old.sourceTimelines_/);
 assert.match(graph,/changingSource&&\(n.role!=ChannelRole::input\|\|\s*\(!waking&&wasScheduled!=nowScheduled\)/);
 assert.match(graph,/!runtimeLatencyRetime&&latencySamples_!=old.latencySamples_/);
 assert.match(graph,/!delayEqual\(edgeDelays_,e,old.edgeDelays_,k\)/);
 const patch=read('src/LiveDryRoutingLab.h').split('NativeBusResult patchNativeInputSource(')[1].split('// Definitions are CONTROL metadata')[0];
 const occupied=patch.indexOf('p.id!=channel&&p.kind==DynamicSourceKind::playerDeck');
 assert.ok(occupied>=0&&occupied<patch.indexOf('inputs.erase('));
 assert.match(patch,/if\(live\)fx.sourceJoin=channel/);
 assert.match(graph,/changingSource&&\(n.role!=ChannelRole::input\|\|\s*\(!waking&&wasScheduled!=nowScheduled\)\)/);
 assert.match(graph,/!changingSource&&\(n.monoPan!=o.monoPan\|\|n.inputStereo!=o.inputStereo\|\|n.playerDeckId!=o.playerDeckId/);
 assert.match(graph,/if\(changingSource\|\|\(plan.rackJoin.value&&lanes_\[i\].id==plan.rackJoin\)\|\|/);
 assert.match(main,/const bool liveEdit=!engine_\.allOutputsDisarmed\(\)\|\|liveSwitch/);
});

test('custom secondary programme preserves generation, whole callback, and independent MAIN',()=>{
 const start=engine.indexOf('const auto secondaryTicket=secondaryOutput_.captureProducerTicket()');
 const render=engine.indexOf('const bool routed=dryRoutingLab_.process(',start);
 const envelope=engine.indexOf('busPatchEnvelope_.process(outputs,outputChannels',render);
 const publish=engine.indexOf('publishSecondary(programmePcm[0],programmePcm[1])',envelope);
 const acknowledge=engine.indexOf('busPatchEnvelope_.acknowledge(patchFade)',publish);
 assert.ok(start>=0&&render>start&&envelope>render&&publish>envelope&&acknowledge>publish);
 const selection=engine.split('juce::String selectSecondaryProgramme(')[1].split('juce::String armSecondaryOutput(')[0];
 assert.ok(selection.indexOf('secondaryOutput_.disarm()')<selection.indexOf('secondaryProgrammeSource_.store'));
 assert.match(selection,/if\(armed\)return armSecondaryOutput\(true\)/);
 const callback=engine.split('if(outputGate.secondary) {').at(-1).split('secondaryProgrammeAppliedTicket_.store')[0];
 assert.match(callback,/if\(programmeId\)[\s\S]*?if\(valid\)[\s\S]*?publishSecondary\(programmePcm\[0\],programmePcm\[1\]\)[\s\S]*?else[\s\S]*?publishSecondary\(nullptr,nullptr\)/);
 assert.match(callback,/else if\(routed&&nativeMain\[0\]&&nativeMain\[1\]\)/);
 assert.match(main,/if\(engine_\.hasSecondaryProgrammeSource\(\)\)autoResume=false/);
});


test('physical source validation precedes secondary continuity and requested receipt is explicit',()=>{
 const source=main.split('if(action=="routingNativeSourcePatch"){').at(-1).split('if(action=="routingNativeBusCreate"')[0];
 assert.ok(source.indexOf('const bool validPins=')>=0&&source.indexOf('validPins&&')<source.indexOf('withNativeTopologyContinuity('));
 assert.ok(source.indexOf('engine_.nativeInputPatchAdmitted(')>=0&&
   source.indexOf('engine_.nativeInputPatchAdmitted(')<source.indexOf('withNativeTopologyContinuity('));
 assert.doesNotMatch(source,/approvedNativeSnapshot\(|engine_\.status\(/);
 const resolved=read('src/LiveDryRoutingLab.h').split('nativeInputPatchPins(')[1].split('// Same-shape retarget')[0];
 assert.match(resolved,/nativeTopologyMatches\(ep,rev\)/);
 assert.match(resolved,/if\(pin==left\)l=i/);
 assert.match(resolved,/if\(pin==right\)r=i/);
 assert.match(resolved,/if\(l<0\|\|\(stereo&&\(r<0\|\|l==r\)\)/);
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 const lab=read('src/LiveDryRoutingLab.h');
 assert.match(core,/if\(!\(target>>32\)\|\|static_cast<std::uint32_t>\(target\)!=pair\)/);
 assert.match(core,/if\(ticket\)\*ticket=updates\[0\]\.second>>32/);
 assert.match(lab,/"requestedSwitchTicket"/);
});


test('active track retirement attempts channel-local continuity before secondary disarm',()=>{
 const source=main.split('if(action=="routingNativeTrackDelete") {').at(-1).split('auto ack=')[0];
 assert.match(source,/removeNativeInputChannelLive\(ep,rev,roster,target,armix::mixer::RetirementCommitMode::begin\)/);
 assert.match(source,/\},targets\.size\(\)==1,\[&\]\(const auto& gate\)\{[\s\S]*?removeNativeInputChannelGated\(ep,rev,roster,target,gate\)/);
 const attempt=engine.split('LiveDryRoutingLab::NativeBusResult removeNativeInputChannelLive(')[1].split('LiveDryRoutingLab::NativeBusResult removeNativeInputChannel(')[0];
 assert.match(attempt,/secondaryOutput_\.captureProducerTicket\(\)==ticket/);
 assert.doesNotMatch(attempt,/disarmSecondaryOutput|secondaryOutput_\.disarm|topologyPublicationMute_\.store/);
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 assert.match(core,/dormantRosterEdit\|\|activeRemoval/);
 assert.match(core,/if\(id==removed\)continue/);
});


test('BUS and FX return removal first attempts proved local retirement',()=>{
 const source=main.split('if(action=="routingNativeBusDelete") {').at(-1).split('auto ack=')[0];
 assert.match(source,/removeNativeBusLive\(ep,rev,roster,role,target,armix::mixer::RetirementCommitMode::begin\)/);
 assert.match(source,/\},true,\[&\]\(const auto& gate\)\{[\s\S]*?target,true,false,false,gate\)/);
 const attempt=engine.split('LiveDryRoutingLab::NativeBusResult removeNativeBusLive(')[1].split('// Processing M/ST')[0];
 assert.match(attempt,/secondaryOutput_\.captureProducerTicket\(\)==ticket/);
 assert.doesNotMatch(attempt,/disarmSecondaryOutput|secondaryOutput_\.disarm|topologyPublicationMute_\.store/);
 const lab=read('src/LiveDryRoutingLab.h');
 assert.match(lab,/\(dormantRemoval\|\|liveRemoval\)\?remove:ChannelId\{\},liveFadeFrames/);
 assert.match(lab,/"ACTIVE_REMOVE_CONTINUITY_NOT_VERIFIED"/);
});


test('parallel WIRE additions attempt state adoption before ordinary publication',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 const publisher=read('engine/core/DynamicNativeSessionPublisher.h');
 assert.match(lab,/w.kind==WireChange::Kind::connect/);
 assert.match(lab,/false,\{\},0,valid,false,true/);
 assert.match(core,/sendTargets_\[e\]\.applied\.reset\(0.f\)/);
 assert.match(core,/wireAddition&&matchedEdges!=survivingEdges/);
 assert.match(publisher,/continuousFx\|\|retiring.value!=0\|\|dormantRosterEdit\|\|wireAddition/);
});


test('parallel WIRE retirement waits for exact edge receipt without changing persisted SEND targets',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 const publisher=read('engine/core/DynamicNativeSessionPublisher.h');
 assert.match(lab,/w.kind==WireChange::Kind::remove/);
 assert.match(lab,/NATIVE_WIRE_FADE_NOT_CONFIRMED/);
 assert.match(core,/retireReceipt.store\(ticket,std::memory_order_release\)/);
 assert.match(core,/if\(prior.primary\)return false/);
 assert.match(publisher,/p.graph->wireRetirementComplete\(p.edges,p.ticket\)/);
 assert.doesNotMatch(publisher,/sleep_for/);
 assert.match(publisher,/wireFading->cancelWireRetirement\(retired\)/);
});


test('stopped native WIRE edits do not wait for a fade; active edits retain the device ticket',()=>{
 const entry=engine.split('LiveDryRoutingLab::NativeBusResult applyNativeWireTransaction(')[1].split('bool setNativeWireGain(')[0];
 assert.match(entry,/const bool stopped=allOutputsDisarmed\(\)&&!wantsMainContinuation\(\)/);
 assert.match(entry,/secondaryOutput_\.captureProducerTicket\(\)==ticket/);
 assert.match(entry,/changes,stopped,valid,retirementMode/);
 const lab=read('src/LiveDryRoutingLab.h');
 assert.match(lab,/auto published=outputsDisarmed\?nativePublisher_\.commit\([\s\S]*?ep,epoch\(\),true,fx,true/);
 assert.match(lab,/NATIVE_WIRE_LIVE_CONTINUITY_UNAVAILABLE/);
});


test('approved live WIRE removal defers only pre-publication receipt and sends one terminal ACK',()=>{
 const host=read('src/Main.cpp');
 const core=read('engine/core/DynamicNativeSessionPublisher.h');
 const lab=read('src/LiveDryRoutingLab.h');
 const begin=host.split('void handleApprovedNativeControl(')[1].split('void serviceDeferredRetirementControl(')[0];
 const service=host.split('void serviceDeferredRetirementControl(')[1].split('void finishApprovedNativeControl(')[0];
 const deferred=core.split('else if(wireFading&&retirementMode==RetirementCommitMode::begin)')[1].split('else if(wireFading)')[0];
 assert.match(begin,/pendingRetirementControl_->request.getProperty\("requestId",\{\}\)\)return/);
 assert.match(begin,/RetirementCommitMode::begin[\s\S]*?NATIVE_WIRE_RETIREMENT_PENDING[\s\S]*?pendingRetirementControl_\.emplace[\s\S]*?return;/);
 assert.match(service,/pollDeferredRetirement\(\)[\s\S]*?Fault::retirementPending\)return/);
 assert.match(service,/receipt.ok\(\)[\s\S]*?RetirementCommitMode::resume/);
 assert.match(service,/if\(!applied\)engine_\.cancelDeferredRetirement\(\);[\s\S]*?pendingRetirementControl_\.reset\(\);[\s\S]*?finishApprovedNativeControl/);
 assert.doesNotMatch(deferred,/sleep_for|while\s*\(/);
 assert.match(deferred,/beginWireRetirement\(retired\)[\s\S]*?Fault::retirementPending;return report/);
 assert.match(host,/serviceDeferredRetirementControl\(\); \/\/ existing 12 Hz CONTROL tick/);
 assert.match(lab,/auto roster=nativeAccepted_\.graph\.roster;[\s\S]*?roster\.wireTransaction\(expectedRosterRev,changes\)/);
 assert.doesNotMatch(lab,/retirementMode!=RetirementCommitMode::resume&&!outputsDisarmed/);
 assert.match(core,/void unpublish\(bool retainLogicalPfl=false\) noexcept \{\s*cancelDeferredRetirement\(\)/);
});


test('channel removal uses the same bounded deferred retirement slot with exact audio generation',()=>{
 const core=read('engine/core/DynamicPreparedMixerBlock.h');
 const pub=read('engine/core/DynamicNativeSessionPublisher.h');
 assert.match(core,/retireReceipt.store\(t.retireObserved,std::memory_order_release\)/);
 assert.match(core,/retireObserved=retirement.retireRequest.load/);
 assert.match(pub,/if\(fading&&retirementMode==RetirementCommitMode::begin\)/);
 const host=read('src/Main.cpp');
 assert.match(host,/if\(pending.deletion\)[\s\S]*?RetirementCommitMode::resume[\s\S]*?\},true\); \/\/ NO gated fallback/);
 assert.match(host,/pendingRetirementControl_.emplace\(PendingRetirementControl\{args,\{\},PendingDeleteControl/);
 assert.match(host,/finishNativeDeleteControl\(pending.request/);
});


test('structural source and active BUS preserve secondary through rejected preparation',()=>{
 const owner=main.split('NativeBusResult withNativeTopologyContinuity(')[1].split('struct PendingPhysicalBusPatch')[0];
 const gate=owner.split('const auto gate=[&]{')[1].split('if(!lateEdit)return result;')[0];
 assert.match(gate,/generation!=secondaryRetry_\.generation\(\)/);
 assert.match(gate,/engine_\.outputArmRevision\(\)!=beforeControlRevision/);
 assert.match(gate,/current->endpointId!=stream->endpointId/);
 assert.ok(gate.indexOf('return false;')<gate.indexOf('cancelSecondaryContinuity();'));
 assert.ok(gate.indexOf('cancelSecondaryContinuity();')<gate.indexOf('engine_.disarmSecondaryOutput();'));
 assert.match(owner,/result=lateEdit\(gate\);[\s\S]*?if\(!gated\)\{[\s\S]*?return result;/);
 assert.doesNotMatch(owner,/gatedFallback|if\(!gate\(\)\)/);
 const pub=read('engine/core/DynamicNativeSessionPublisher.h');
 assert.ok(pub.indexOf('prepareLatency(')<pub.indexOf('if(beforePublish&&!beforePublish())'));
 assert.ok(pub.indexOf('if(beforePublish&&!beforePublish())')<pub.indexOf('const auto status=continuous?'));
 assert.match(engine,/lateSecondaryGate&&!lateSecondaryGate\(\)\)\|\|secondaryOutput_\.armed\(\)\)return false/);
});


test('gated deletion fallback never waits for a second retirement and logical input shares the late owner',()=>{
 const remove=engine.split('NativeBusResult removeNativeInputChannelGated(')[1].split('bool nativeInputPatchAdmitted(')[0];
 assert.match(remove,/dormantAdditionReady\(ep,rev\)/);
 assert.match(remove,/true,beforePublish,0,valid/);
 assert.doesNotMatch(remove,/sleep_for|RetirementCommitMode::begin|removeNativeInputChannelLive/);
 const host=main.split('if(action=="routingNativeTrackDelete")').at(-1);
 assert.match(host,/RetirementCommitMode::begin[\s\S]*?removeNativeInputChannelGated\(ep,rev,roster,target,gate\)/);
 assert.match(host,/RetirementCommitMode::begin[\s\S]*?target,true,false,false,gate/);
 const logical=main.split('if(action=="routingLogicalInputEdit")').at(-1).split('if(action=="routingLogicalOutputEdit")')[0];
 assert.match(logical,/withNativeTopologyContinuity\(ep,rev,false,[\s\S]*?std::move\(edit\),gate\)/);
 const lab=read('src/LiveDryRoutingLab.h').split('NativeBusResult editNativeLogicalInput(')[1].split('std::uint64_t logicalInputRevision()')[0];
 assert.match(lab,/nativePublisher_\.setPhysicalSources\(ep,rev,changedSources\)[\s\S]*?if\(graphChanged&&!liveRetarget\)\{[\s\S]*?beforePublish,sameEpochExternalCount\(ep\)/);
 assert.match(lab,/else if\(liveRetarget\)\{[\s\S]*?nativeAccepted_\.graph\.request\.sources=std::move\(candidate\.request\.sources\)/);
});

test('verified MAIN authorization survives temporary publication mute but not STOP or new device epoch',()=>{
 const a=main.split('void serviceAutomaticMain()')[1].split('void requestAutomaticMain')[0];
 assert.match(a,/engine_\.mayResumeVerifiedMainEpoch\(mainAuthorizedEpoch_,operatorOutputMuted_\)/);
 assert.match(a,/if\(autoMainEpoch_==0 && continuing && !engine_\.isMonitorEnabled\(\)\)/);
 assert.match(a,/!engine_\.secondaryResumeReady\(\)/);
 assert.match(a,/!engine_\.verifiedMainPlaybackObserved\(\)/);
 assert.match(engine,/return !dryRoutingLab_\.channelIdPhysicalPcmActive\(\)\|\|dryRoutingLab_\.nativeBusOutputObserved\(\)/);
 assert.match(a,/!engine_\.wantsMainContinuation\(\)/);
 assert.match(a,/engine_\.setMonitorEnabled\(true\);\s*mainAuthorizedEpoch_=engine_\.dryRoutingLabEpoch\(\)/);
 assert.match(main,/if\(reason!=nullptr\)mainAuthorizedEpoch_=0/);
 assert.match(policy,/authorizedEpoch!=0 && authorizedEpoch==currentEpoch &&\s*!operatorMuted && desired\(\) && !interrupted\(\)/);
 const d=main.split('if(action=="secondaryOutputSplit")')[1].split('if(action=="secondaryOutputEnable"')[0];
 assert.match(d,/engine_\.setOutputMuted\(true\);\s*engine_\.disarmSecondaryOutput\(\)/);
 assert.doesNotMatch(d,/setMonitorEnabled\(false\)/);
});

test('late committed rack callback waits for exact native readback without clearing RUNNING',()=>{
 const s=main.split('void serviceRackTransition()')[1].split('void runRackFileOperation(')[0];
 const late=s.slice(s.indexOf('if(engine_.nativeTopologyMatches(job.epoch,job.revision)&&'),s.indexOf('// A real topology/driver fault may suspend hardware'));
 assert.match(late,/!vendorSafeRecoveryActive\(\)/);
 assert.doesNotMatch(late,/hasRuntimeFxFault\(\)/);
 assert.match(s,/\(!job\.committed&&engine_\.hasRuntimeFxFault\(\)\)/);
 assert.match(late,/engine_\.setOutputMuted\(true\)/);
 assert.match(late,/if\(resume\)requestAutomaticMain\(false\)/);
 assert.match(late,/engine_\.finishPhysicalBusPatchFade\(resume\|\|stream.has_value\(\)\)/);
 assert.doesNotMatch(s,/setMonitorEnabled\(false\)|setOutputHoldReason/);
 assert.match(late,/verifiedMainPlaybackObserved\(\)&&engine_\.liveOutputArmFault\(false\)\.isEmpty\(\)[\s\S]*?Verified output retained/);
 assert.match(s,/cancelSecondaryContinuity\(\);\s*engine_\.setOutputMuted\(true\);\s*engine_\.disarmSecondaryOutput\(\);/);
 const vendor=main.split('void serviceVendorStreamRecovery()')[1].split('void ')[0];
 assert.match(vendor,/!engine_\.verifiedMainPlaybackObserved\(\)/);
});

test('delayed STREAM recovery cannot bypass the initial native PCM readback gate',()=>{
 const retry=main.split('void serviceSecondaryContinuity()')[1].split('void serviceVendorStreamRecovery()')[0];
 const initial=main.split('void serviceVendorStreamRecovery()')[1].split('void showAsioControlPanel(')[0];
 for(const stage of [retry,initial]) {
  const gate=stage.indexOf('!engine_.verifiedMainPlaybackObserved()');
  assert.ok(gate>=0&&gate<stage.indexOf('engine_.restoreSecondaryOutput(intent)'));
  assert.match(stage,/!engine_\.secondaryResumeReady\(\)/);
  assert.match(stage,/directCallbackStalled_/);
  assert.match(stage,/engine_\.outputArmRevision\(\)!=revision/);
  assert.match(stage,/generation!=secondaryRetry_\.generation\(\)/);
 }
 assert.match(initial,/secondaryContinuity_=SecondaryContinuity\{p.intent,p.epoch,p.revision,p.waitForMain\}/);
 assert.match(retry,/secondaryContinuity_->waitForMain&&!engine_\.isMonitorEnabled\(\)/);
});

test('retained WASAPI exact original endpoint can recover after an intermediate fallback fence',()=>{
 const inspect=engine.split('std::optional<WasapiBinding> inspectWasapiBinding(')[1].split('bool authorizeRetainedWasapiReturn()')[0];
 assert.match(inspect,/bool requireAuthorized=true/);
 assert.match(inspect,/requireAuthorized&&!directFence_\.permitted\(\)/);
 const auth=engine.split('bool authorizeRetainedWasapiReturn()')[1].split('bool rebindRetainedWasapiSession')[0];
 assert.match(auth,/hasRetainedNativeSession\(\)/);
 assert.match(auth,/allOutputsDisarmed\(\)/);
 assert.match(auth,/inspectWasapiBinding\(false\)/);
 assert.match(auth,/acceptedWasapiBinding_->sameEndpoints\(\*current\)/);
 assert.match(auth,/acceptedWasapiBinding_->samePinLayout\(\*current\)/);
 assert.match(auth,/current->epoch<=acceptedWasapiBinding_->epoch/);
 assert.match(auth,/dryRoutingLab_\.matchesSessionDevice\(pins\)/);
 assert.match(auth,/return resumeVerifiedDirectRoute\(\)/);
 assert.doesNotMatch(auth,/approveDirectRoute\(|openAudioDevice\(|setMonitorEnabled\(/);
 const service=main.split('void serviceWasapiDeviceContinuity()')[1].split('juce::AudioDeviceManager::AudioDeviceSetup live;')[0];
 assert.match(service,/engine_\.recoverSameWasapiMixer\(\)/);
 assert.doesNotMatch(service,/engine_\.directRouteAuthorized\(\) && engine_\.recoverSameWasapiMixer/);
});
test('pristine ASIO mixer restart preserves previously accepted MAIN even without capture',()=>{
 const s=main.split('if(silent) {')[1].split('if(!engine_.authorizeRetainedAsioRestart())')[0];
 assert.match(s,/engine_\.rebuildPristineSilentAsioMixer\(\)/);
 assert.match(s,/engine_\.takeAsioResetMonitorIntent\(\)/);
 assert.match(s,/if\(\(previousMain \|\| engine_\.wantsMainContinuation\(\)\) && !operatorOutputMuted_\)\s*requestAutomaticMain\(false\)/);
 assert.doesNotMatch(s,/setMonitorEnabled\(true\)/);
});

test('fenced callbacks publish liveness without PCM or bypassing endpoint authorization',()=>{
 const callback=engine.split('void audioDeviceIOCallbackWithContext (')[1];
 const suppressed=callback.slice(callback.indexOf('&& !directFence_.permitted())'),callback.indexOf('// ONE explicit owner for the whole device callback.'));
 assert.match(suppressed,/FloatVectorOperations::clear/);
 assert.match(suppressed,/directSuppressedFrames_\.fetch_add/);
 assert.match(suppressed,/callbackCount_\.fetch_add\(1,std::memory_order_relaxed\)/);
 assert.doesNotMatch(suppressed,/dryRoutingLab_\.process|resumeVerifiedDirectRoute\(|setMonitorEnabled\(/);
 const offline=main.split('void serviceRetainedOfflineRecovery()')[1].split('void serviceAsioMixerRestart()')[0];
 assert.match(offline,/engine_\.directCallbackCount\(\)/);
 assert.match(offline,/!engine_\.verifiedRetainedWasapiReturn\(true\)/);
});

test('spontaneous ASIO epoch loss parks STREAM only for the exact retained workspace/source and rekeys after verified reattach',()=>{
 const proof=engine.split('bool retainedSecondaryIntentMatches(')[1].split('bool retokenReattachedSecondaryIntent(')[0];
 assert.match(proof,/secondaryOutput_\.faulted\(\).*?!secondaryOutput_\.armed\(\)/s);
 assert.match(proof,/acceptedMixerBinding_->playback==intent.driver/);
 assert.match(proof,/mayCarrySecondaryAcrossDeviceEpoch\(capturedEpoch,retainedNativeEpoch\(\)/);
 const reattach=engine.split('bool reattachRetainedAsioMixer(')[1].split('bool hasPristineSilentMixerAwaitingAsio()')[0];
 assert.match(reattach,/secondaryProgrammeWorkspace_\.load\(std::memory_order_acquire\)==oldWorkspace/);
 assert.ok(reattach.indexOf('rebindRetainedAsioSession')<reattach.indexOf('secondaryProgrammeEpoch_.store'));
 assert.match(reattach,/keepProgramme && dryRoutingLab_\.programmeSourceEligible/);
 const parked=main.split('std::optional<SecondaryContinuity> retainedSecondaryContinuity()')[1].split('void serviceSecondaryContinuity()')[0];
 assert.match(parked,/pendingSecondaryStop_/);
 assert.match(parked,/retainedOfflineFxActive_/);
 assert.match(parked,/engine_\.retainedSecondaryIntentMatches\(p.intent,p.epoch\)/);
 const recovery=main.split('void serviceAsioMixerRestart()')[1].split('// Load only the previously committed device XML')[0];
 assert.ok(recovery.indexOf('auto stream=retainedSecondaryContinuity()')<recovery.indexOf('engine_.reattachRetainedAsioMixer()'));
 assert.ok(recovery.indexOf('engine_.reattachRetainedAsioMixer()')<recovery.indexOf('engine_.retokenReattachedSecondaryIntent'));
 assert.match(recovery,/streamGeneration==secondaryRetry_\.generation\(\)&&!pendingSecondaryStop_/);
 assert.match(recovery,/retokenReattachedSecondaryIntent\(stream->intent,epoch\)/);
 assert.match(recovery,/stream->epoch=epoch/);
 const retoken=engine.split('bool retokenReattachedSecondaryIntent(')[1].split('bool verifiedMainPlaybackObserved()')[0];
 assert.match(retoken,/epoch!=dryRoutingLabEpoch\(\)/);
 assert.match(retoken,/!directRouteAuthorized\(\)\|\|!hasBoundMixerRoute\(\)/);
 assert.match(retoken,/return epoch==dryRoutingLabEpoch\(\)/);
 assert.doesNotMatch(recovery,/restoreSecondaryOutput\(|enableSecondaryOutput\(/);
 const retry=main.split('void serviceSecondaryContinuity()')[1].split('void serviceVendorStreamRecovery()')[0];
 assert.ok(retry.indexOf('if(retainedSecondaryContinuity())')<retry.indexOf('cancelSecondaryContinuity();',retry.indexOf('if(!secondaryContinuity_)return;')));
 assert.match(retry,/!engine_\.verifiedMainPlaybackObserved\(\)/);
});

test('same durable offline workspace retains STREAM through edits, but replacement or deleted source cannot',()=>{
 const capture=main.split('void finishRetainedWorkspaceCapture(')[1].split('void openRetainedFxOffline(')[0];
 assert.ok(capture.indexOf('retainedSecondaryContinuity()')<capture.indexOf('retainedOfflineFxActive_=true'));
 assert.match(capture,/parked->offlineWorkspace=logicalMixer_\.workspace\(\)\.workspaceToken\(\)/);
 assert.doesNotMatch(capture,/parked->offlineRevision/);
 const parked=main.split('std::optional<SecondaryContinuity> retainedSecondaryContinuity()')[1].split('void serviceSecondaryContinuity()')[0];
 assert.match(parked,/parked\.offlineWorkspace==workspace\.workspaceToken\(\)/);
 assert.match(parked,/parked\.epoch,retainedOfflineOwnerEpoch_,parked\.intent\.source/);
 assert.match(parked,/workspace\.document\(\)\.roster\.find/);
 assert.match(parked,/source&&armix::mixer::DynamicProgrammeTap::eligible\(source->role\)/);
 assert.doesNotMatch(parked,/offlineRevision|workspace\.revision\(\)/);
 assert.match(policy,/sameWorkspace && capturedEpoch!=0 && capturedEpoch==retainedEpoch/);
 assert.match(policy,/source==0 \|\| sourceEligible/);
 const offline=main.split('void serviceRetainedOfflineRecovery()')[1].split('void serviceAsioMixerRestart()')[0];
 assert.ok(offline.indexOf('auto stream=retainedSecondaryContinuity()')<offline.indexOf('auto finish='));
 const finish=offline.slice(offline.indexOf('auto finish='),offline.indexOf('if(vendor){'));
 assert.ok(finish.indexOf('if(restored)')<finish.indexOf('resumeRecoveredOfflineStream'));
 const resume=main.split('void resumeRecoveredOfflineStream(')[1].split('void serviceRetainedOfflineRecovery()')[0];
 assert.match(resume,/engine_\.retokenOfflineSecondaryIntent\(stream->intent,stream->epoch,epoch\)/);
 assert.match(resume,/streamGeneration==secondaryRetry_\.generation\(\)&&!pendingSecondaryStop_/);
 assert.match(offline,/finish\(finishAudioSetupAndRecoverMixer\(mode,true\)\)/);
 assert.ok(offline.indexOf('safe->restoreDeviceMixerSession(std::move(job->doc)')<offline.indexOf('safe->finishOfflineMixerRebind(failure,id,resume)'));
 assert.match(offline,/const bool restored=safe->finishOfflineMixerRebind\(failure,id,resume\);[\s\S]*?finish\(restored,failure\)/);
 assert.doesNotMatch(offline,/restoreSecondaryOutput\(|enableSecondaryOutput\(/);
 const retoken=engine.split('bool retokenOfflineSecondaryIntent(')[1].split('bool verifiedMainPlaybackObserved()')[0];
 assert.match(retoken,/!sameRetainedAsioDriver\(\)/);
 assert.match(retoken,/secondaryProgrammeWorkspace_\.load\(std::memory_order_acquire\)!=intent.workspace/);
 assert.match(retoken,/!dryRoutingLab_\.programmeSourceEligible/);
 assert.match(retoken,/return retokenReattachedSecondaryIntent\(intent,epoch\)/);
});

test('primary stall detection uses completion receipts and preserves fault containment across GUI pauses',()=>{
 const count=engine.split('std::uint64_t directCallbackCount() const noexcept')[1].split('// Emergency output mute')[0];
 assert.match(count,/callbackCompletedCount_\.load\(std::memory_order_acquire\)/);
 const receipt=engine.split('struct CompletedCallback final')[1].split('};')[0];
 assert.match(receipt,/~CompletedCallback\(\) noexcept \{count\.fetch_add\(1,std::memory_order_release\);\}/);
 const callback=engine.split('void audioDeviceIOCallbackWithContext (')[1];
 assert.match(callback,/PrimaryRenderClock::Lease primaryLease\(primaryRenderClock_\)/);
 assert.ok(callback.indexOf('if(!primaryLease)')<callback.indexOf('const CompletedCallback completed'));
 assert.ok(callback.indexOf('const CompletedCallback completed')<callback.indexOf('directSuppressedFrames_.fetch_add'));
 const watch=main.split('void observeNativeCallbackHeartbeat()')[1].split('void serviceWasapiDeviceContinuity()')[0];
 assert.match(watch,/callbackProgressWatch_\.observe\(now,count,eligible,inFlight\)/);
 assert.match(watch,/engine_\.directCallbackInFlight\(\)/);
 assert.match(count,/primaryRenderClock_\.hardwareInFlight\(\)/);
 assert.match(watch,/directCallbackStalled_&&!deviceApply_\.busy\(\)&&engine_\.secondaryArmed\(\)/);
 assert.ok(watch.indexOf('engine_.captureSecondaryResumeIntent()')<watch.indexOf('engine_.disarmSecondaryOutput()'));
 assert.match(watch,/epoch==engine_\.dryRoutingLabEpoch\(\)&&revision==engine_\.outputArmRevision\(\)/);
 assert.match(watch,/secondaryRetry_\.fault/);
 assert.doesNotMatch(watch,/openSelectedAudioDevice\(|disconnectSecondaryOutput\(|setMonitorEnabled\(/);
 const save=main.split('const bool checkpointReady=')[1].split('const auto checkpointNow')[0];
 assert.match(save,/!directCallbackStalled_/);
});


test('automatic driver reopen never synchronously stops a confirmed hung render owner',()=>{
 const guard=main.split('bool automaticDriverLifecycleBlocked() const noexcept')[1].split('void observeNativeCallbackHeartbeat()')[0];
 assert.match(guard,/callbackProgressWatch_\.blocksDriverLifecycle\(engine_\.directCallbackInFlight\(\)\)/);
 assert.match(policy,/if\(!eligible && !inFlight\)/);
 assert.match(policy,/return stalled_ && inFlight/);
 const wasapi=main.split('void serviceWasapiDeviceContinuity()')[1].split('void protectKnownFeedbackLoop(')[0];
 assert.ok(wasapi.indexOf('if(automaticDriverLifecycleBlocked())return;')>=0);
 assert.ok(wasapi.indexOf('if(automaticDriverLifecycleBlocked())return;')<wasapi.indexOf('engine_.beginManualAudioSetup(true)'));
 const asio=main.split('void serviceAsioMixerRestart()')[1].split('void cancelStartupAsioRetry()')[0];
 assert.ok(asio.indexOf('if(automaticDriverLifecycleBlocked())return;')>=0);
 assert.ok(asio.indexOf('if(automaticDriverLifecycleBlocked())return;')<asio.indexOf('asioRecoveryGate_.driverTransaction(now)'));
 const startup=main.split('void serviceStartupAsioRetry()')[1].split('void rememberSavedWasapiProfile(')[0];
 assert.ok(startup.indexOf('if(automaticDriverLifecycleBlocked())return;')>=0);
 assert.ok(startup.indexOf('if(automaticDriverLifecycleBlocked())return;')<startup.indexOf('engine_.start(&settings,true)'));
});


test('a newly committed offline FX state can recover after a prior failed auto-bind without a roster edit',()=>{
 const saved=main.split('armix::session::NativeLogicalMixerControl logicalMixer_')[1].split('struct LogicalVendorEditor')[0];
 assert.match(saved,/if\(retainedOfflineFxActive_\)[\s\S]*?invalidateOfflineAutoAttempt\(\)/);
 const invalidate=main.split('void invalidateOfflineAutoAttempt()')[1].split('void serviceRetainedOfflineRecovery()')[0];
 assert.match(invalidate,/offlineAutoAttemptEpoch_=offlineAutoAttemptRevision_=0/);
 assert.match(invalidate,/offlineAutoAttemptWorkspace_\.clear\(\)/);
 const requested=main.split('void handleLogicalMixerIntent(')[1].split('bool canCreateOfflineSession()')[0];
 assert.doesNotMatch(requested,/invalidateOfflineAutoAttempt/);
 const offline=main.split('void serviceRetainedOfflineRecovery()')[1].split('void serviceAsioMixerRestart()')[0];
 assert.ok(offline.indexOf('offlineAutoAttemptWorkspace_==token)return;')<offline.indexOf('finishAudioSetupAndRecoverMixer(mode,true)'));
 assert.match(offline,/mixerSessionWorker_\.busy\(\)/);
 assert.match(offline,/now-retainedOfflineLastActivityMs_<1500/);
});


test('interrupted automatic device open cannot replay hardware or VST3 restore on next startup',()=>{
 const start=main.split('if (!audioEngineStarted_)')[1].split('// Factory entries are published')[0];
 assert.ok(start.indexOf('if(armStartupDeviceOpen())')<start.indexOf('engine_.start (saved.get())'));
 assert.ok(start.indexOf('engine_.start (saved.get())')<start.indexOf('completeStartupDeviceOpen()'));
 assert.match(start,/engine_\.start\(nullptr,false,true\)/);
 const host=engine.split('juce::String start (')[1].split('bool savedAsioStartupRetryAvailable()')[0];
 assert.ok(host.indexOf('deviceManager_.addAudioCallback (this)')<host.indexOf('if(deferPhysicalOpen)return'));
 assert.ok(host.indexOf('if(deferPhysicalOpen)return')<host.indexOf('deviceManager_.initialise'));
 const startup=main.split('mixerSessionStartupInspected_=true;').at(-1);
 assert.ok(startup.indexOf('if(startupDeviceQuarantined_&&!engine_.directRouteAuthorized())')<startup.indexOf('restoreSavedMixerSession('));
 const retry=main.split('void serviceStartupAsioRetry()')[1].split('void rememberSavedWasapiProfile(')[0];
 assert.ok(retry.indexOf('if(!armStartupDeviceOpen())')<retry.indexOf('engine_.start(&settings,true)'));
 assert.ok(retry.indexOf('engine_.start(&settings,true)')<retry.indexOf('completeStartupDeviceOpen()'));
 const wasapi=main.split('void serviceWasapiDeviceContinuity()')[1].split('void protectKnownFeedbackLoop(')[0];
 assert.ok(wasapi.indexOf('if(!armStartupDeviceOpen())')<wasapi.indexOf('engine_.beginManualAudioSetup(true)'));
 assert.match(wasapi,/completeStartupDeviceOpen\(\)/);
 const save=main.split('void persistApprovedAudioSettings(')[1].split('void timerCallback() override')[0];
 assert.ok(save.indexOf('replaceWithText(text)')<save.indexOf('startupDeviceGuard_.complete()'));
 assert.match(save,/if\(startupDeviceRecoveryClearing_\)/);
});


test('returned FX faults never revoke verified topology; only actual callback/route failure denies gated transition',()=>{
 const wrapper=main.split('LiveDryRoutingLab::NativeBusResult withNativeTopologyContinuity(')[1].split('struct PendingPhysicalBusPatch')[0];
 const preflight=wrapper.split('if(silentAddition){')[0];
 assert.doesNotMatch(wrapper,/hasRuntimeFxFault\(\)/);
 assert.match(preflight,/directCallbackStalled_\|\|ep!=engine_\.dryRoutingLabEpoch\(\)/);
 assert.match(preflight,/!engine_\.nativeTopologyMatches\(ep,rev\)/);
 // A local success is final. Only an explicit continuity-proof rejection
 // may enter the existing gated transaction; a stalled callback never may.
 assert.match(wrapper,/if\(result.accepted\|\|!lateEdit\|\|!continuityRejected\|\|\s*directCallbackStalled_\|\|engine_\.dryRoutingLabEpoch\(\)!=ep\|\|\s*engine_\.outputArmRevision\(\)!=beforeControlRevision\|\|\s*!engine_\.nativeTopologyMatches\(ep,rev\)\)return result;/);
 assert.match(wrapper,/reason=="SILENT_REMOVE_CONTINUITY_NOT_VERIFIED"\|\|\s*reason=="DELETE_REQUIRES_MUTED_OUTPUTS_PDC_OR_ROUTING"\|\|\s*reason=="ACTIVE_REMOVE_CONTINUITY_NOT_VERIFIED"/);
 const gate=wrapper.split('const auto gate=[&]{')[1].split('result=lateEdit(gate)')[0];
 assert.match(gate,/if\(gated\|\|generation!=secondaryRetry_\.generation\(\)\|\|pendingSecondaryStop_\|\|\s*directCallbackStalled_/);
 assert.ok(gate.indexOf('directCallbackStalled_')<gate.indexOf('cancelSecondaryContinuity()'));
 assert.match(gate,/engine_\.outputArmRevision\(\)!=beforeControlRevision/);
 assert.match(gate,/!engine_\.nativeTopologyMatches\(ep,rev\)/);
 assert.match(gate,/current->endpointId!=stream->endpointId/);
 assert.match(gate,/!engine_\.secondarySourceMatches\(\*stream\)/);
 const deferred=main.split('void serviceDeferredRetirementControl()')[1].split('void finishNativeDeleteControl(')[0];
 assert.match(deferred,/removeNativeInputChannelLive[\s\S]*?\},true\);/);
});


test('explicit MAIN remap reuses the same-format retained ASIO processor owners before full restore',()=>{
 const finish=engine.split('bool finishManualAudioSetup(')[1].split('bool stageRetainedWasapiPortMapping()')[0];
 assert.match(finish,/mode==Mode::verifiedMainPinApply\?\s*mode:Mode::verifiedAsioRestart/);
 assert.match(finish,/reattachRetainedAsioMixer\(retainedMode\)/);
 const reattach=engine.split('bool reattachRetainedAsioMixer(')[1].split('bool hasPristineSilentMixerAwaitingAsio()')[0];
 assert.match(reattach,/mode!=Policy::Mode::verifiedAsioRestart\s*&&\s*mode!=Policy::Mode::verifiedMainPinApply/);
 assert.match(reattach,/sameRetainedAsioDriver\(\)/);
 assert.match(reattach,/inspected.live.rate!=document.binding.rate/);
 assert.match(reattach,/rebindRetainedAsioSession\(std::move\(document\)/);
 assert.doesNotMatch(reattach,/captureNativeMixerSession\(|NativeMixerSessionFxRestore::prepare/);
 const outer=main.split('bool finishAudioSetupAndRecoverMixer(')[1].split('std::uint64_t asioRecoveryEpoch_')[0];
 const setup=outer.indexOf('engine_.finishManualAudioSetup(bindingMode)');
 const restore=outer.indexOf('restoreSavedMixerSession(false,bindingMode,false,');
 assert.ok(setup>=0&&restore>setup);
 assert.match(outer,/finishManualAudioSetup\(bindingMode,true\)/);
});

test('explicit device operations cannot synchronously stop a confirmed stalled callback',()=>{
 const apply=main.split('void applyCustomAudioDevice(')[1].split('const auto oldGeneration=')[0];
 assert.match(apply,/if\(automaticDriverLifecycleBlocked\(\)\)/);
 assert.match(apply,/RECOVERY_REQUIRED/);
 assert.doesNotMatch(apply,/currentDeviceSnapshot\(\)/);
 const panel=main.split('void showAsioControlPanel(')[1].split('const bool sameDriver=')[0];
 assert.ok(panel.indexOf('if(automaticDriverLifecycleBlocked())')<panel.indexOf('currentDeviceSnapshot()'));
 const afterModal=panel.split('device->showControlPanel()')[1];
 assert.ok(afterModal.indexOf('if(automaticDriverLifecycleBlocked())')<afterModal.indexOf('manager.closeAudioDevice()'));
 assert.match(main,/const bool readbackBlocked=automaticDriverLifecycleBlocked\(\);\s*const bool scanSafe=engine_\.allOutputsDisarmed\(\)\s*&& !readbackBlocked/);
});


test('explicit Apply retains the latest request while the render owner is held and resumes within its bounded handoff',()=>{
 const apply=main.split('void applyCustomAudioDevice(')[1].split('const auto oldGeneration=')[0];
 assert.match(apply,/if\(!resumed&&\(deviceApply_\.busy\(\)\|\|pendingDeviceApply_\|\|\s*automaticDriverLifecycleBlocked\(\)\|\|explicitApplyTransitionPending\(\)\)\)/);
 assert.match(apply,/pendingDeviceApply_=PendingDeviceApply\{args,monotonicMilliseconds\(\)\}/);
 assert.ok(apply.indexOf('pendingDeviceApply_=PendingDeviceApply')<apply.indexOf('if(automaticDriverLifecycleBlocked())'));
 assert.doesNotMatch(apply,/currentDeviceSnapshot\(\)/);
 const service=main.split('void servicePendingDeviceApply()')[1].split('std::uint64_t explicitAsioPanelEpoch_')[0];
 assert.match(service,/monotonicMilliseconds\(\)-pendingDeviceApply_->queuedAt>=24'000/);
 assert.match(service,/if\(deviceApply_\.busy\(\)\|\|automaticDriverLifecycleBlocked\(\)\)return;/);
 assert.ok(service.indexOf('if(deviceApply_.busy()||automaticDriverLifecycleBlocked())return;')<service.indexOf('applyCustomAudioDevice(request,true)'));
 assert.match(service,/sendDeviceApplyStatus\(request,"RECOVERY_REQUIRED",automaticDriverLifecycleBlocked\(\)\?/);
});

test('Save and graceful Close defer held driver readback instead of blocking the message thread',()=>{
 const capture=main.split('juce::String saveMixerSession(bool resumeMain')[1].split('void serviceGracefulMixerClose()')[0];
 const held=capture.indexOf('if(automaticDriverLifecycleBlocked())return "RUNTIME_VST3_STATE_PENDING";');
 assert.ok(held>=0&&held<capture.indexOf('startupFallbackCheckpointReady()'));
 assert.ok(held<capture.indexOf('engine_.devices().getCurrentAudioDevice()'));
 const manual=main.split('void servicePendingPortableMixerSave()')[1].split('void serviceDeferredRetirementControl()')[0];
 assert.match(manual,/deviceApply_\.busy\(\)\|\|\s*\(pendingDeviceApply_&&!automaticDriverLifecycleBlocked\(\)\)\|\|pendingSecondaryStop_/);
 assert.match(manual,/error=="RUNTIME_VST3_STATE_PENDING"&&expired\)\s*error=savePortableLiveSnapshot\(job.file\)/);
 const close=main.split('void serviceGracefulMixerClose()')[1].split('struct QueuedMixerOpen')[0];
 assert.match(close,/close.lifecycle.pending\(\);[\s\S]*?error=="RUNTIME_VST3_STATE_PENDING"/);
});

test('unchanged verified live ASIO Apply never interrupts MAIN or STREAM',()=>{
 const apply=main.split('void applyCustomAudioDevice(')[1].split('void chooseImport')[0];
 const start=apply.indexOf('if(Apply::isUnchangedLiveSelection(prepared)');
 const end=apply.indexOf('const bool previousMixerBound=',start);
 assert.ok(start>=0&&end>start);
 const unchanged=apply.slice(start,end);
 assert.match(unchanged,/!directCallbackStalled_/);
 assert.match(unchanged,/!mixerSessionRecoveryPending_/);
 assert.match(unchanged,/!retainedOfflineFxActive_/);
 assert.match(unchanged,/!engine_\.hasPendingDirectRestore\(\)/);
 assert.match(unchanged,/!vendorSafeRecoveryActive\(\)/);
 assert.doesNotMatch(unchanged,/hasRuntimeFxFault\(\)/);
 assert.match(unchanged,/verifiedUnchangedLiveAsioBinding\(\)/);
 assert.match(unchanged,/Apply::verifyUnchangedLiveSelection/);
 const verify=coordinator.split('static bool verifyUnchangedLiveSelection(')[1].split('enum class Outcome')[0];
 assert.match(verify,/isUnchangedLiveSelection\(plan\)/);
 assert.match(verify,/matchesRollback\(plan.before,plan.previousBackend,\s*plan.originalInputNames,plan.originalOutputNames,inspectRollback\(manager\)\)/);
 assert.match(unchanged,/send\(true,/);
 assert.doesNotMatch(unchanged,/beginManualAudioSetup|setOutputMuted|disarmSecondaryOutput|requestAutomaticMain|resumeStream|openSelected/);
 const proof=engine.split('bool verifiedUnchangedLiveAsioBinding()')[1].split('bool selectedRetainedAsioDriverForReopen()')[0];
 assert.match(proof,/nativeBusOutputObserved\(\)/);
 assert.match(proof,/sameRetainedAsioDriver\(\)/);
 assert.match(proof,/accepted\.inputNames==live\.inputNames && accepted\.outputNames==live\.outputNames/);
 assert.match(proof,/accepted\.frames==live\.frames/);
 assert.match(proof,/matchesSessionDevice\(pins\)/);
 assert.match(proof,/dryRoutingLab_\.epoch\(\)==ep/);
});

test('SoundPad transport survives no-op or rejected Audio I/O requests',()=>{
 const dispatch=main.split('void onAction (const juce::var& args)')[1].split('#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)')[0];
 assert.doesNotMatch(dispatch,/action=="audioSetup"|action=="audioDeviceApply"|action=="audioDriverPanel"/);
 assert.doesNotMatch(dispatch,/action=="nativeMixerNewLive"|action=="nativeMixerNewOffline"/);
 const swap=main.split("void archiveLiveNewSession(")[1].split("void createOfflineSession(")[0];
 assert.ok(swap.indexOf("startBlankWorkspaceWithVerifiedMain(")<swap.indexOf("soundPad_.recallBank("));
 assert.ok(swap.indexOf("if(error.isNotEmpty())return self.rejectLiveNewSession(error);",swap.indexOf("startBlankWorkspaceWithVerifiedMain("))<
   swap.indexOf("soundPad_.recallBank("));
 const pad=read('src/NativeSoundPadController.h');
 assert.match(pad,/if\(routed!=routed_\)\{routed_=routed;changed\(\);\}/);
 assert.match(pad,/if\(fader_\.channel&&fader\.channel!=fader_\.channel\)engine_\.soundPadStopAll\(\)/);
 const stopped=engine.split('void audioDeviceStopped() override')[1].split('static void renderOriginalChannelOneGraph')[0];
 assert.match(stopped,/soundPad_\.invalidate\(\)/);
 const panic=main.split('void fireNativeHotkey(')[1].split('pendingVendorStream_.reset()')[0];
 assert.match(panic,/PANIC_MUTE[\s\S]*engine_\.soundPadStopAll\(\)/);
});

test('nested vendor modal loop observes held render owner without reentering the driver',()=>{
 const watch=main.split('void observeNativeCallbackHeartbeat()')[1].split('void serviceWasapiDeviceContinuity()')[0];
 const busy=watch.split('if(deviceApply_.busy()) {')[1].split('const auto wasStalled=')[0];
 assert.match(busy,/callbackProgressWatch_\.observe\(now,count,false,engine_\.directCallbackInFlight\(\)\)/);
 assert.match(busy,/return;/);
 assert.doesNotMatch(busy,/devices\(|isOpen\(|secondary|diagnostics_|directCallbackStalled_/);
 assert.ok(watch.indexOf('if(deviceApply_.busy())')<watch.indexOf('engine_.devices()'));
 assert.match(main,/if\(deviceApply_\.busy\(\)\)\s*\{\s*observeNativeCallbackHeartbeat\(\);[^\n]*\n\s*return;/);
});

test('automatic runtime device reopen preserves crash evidence without suppressing ordinary returned failures',()=>{
 const asio=main.split('void serviceAsioMixerRestart()')[1].split('// Load only the previously committed device XML')[0];
 const wasapi=main.split('void serviceWasapiDeviceContinuity()')[1].split('void protectKnownFeedbackLoop(')[0];
 for(const [body,call] of [[asio,'openSelectedAudioDevice("ASIO",setup,true)'],[wasapi,'openSelectedAudioDevice("Windows Audio",wanted,']]){
  const quarantine=body.indexOf('if(startupDeviceQuarantined_)return;');
  const arm=body.indexOf('if(!armStartupDeviceOpen())');
  const reopen=body.indexOf(call);
  const complete=body.indexOf('completeStartupDeviceOpen();',reopen);
  assert.ok(quarantine>=0&&arm>quarantine&&reopen>arm&&complete>reopen);
  assert.ok(body.indexOf('if(automaticDriverLifecycleBlocked())')<arm);
 }
 assert.ok(asio.indexOf('completeStartupDeviceOpen();')<asio.indexOf('ASIO_REOPEN_FAILED'));
 const complete=wasapi.indexOf('completeStartupDeviceOpen();');
 assert.ok(complete>=0&&wasapi.indexOf('wasapiRecovery_.failed(now)',complete)>complete);
 const reject=wasapi.split('if(!armStartupDeviceOpen())')[1].split('engine_.beginManualAudioSetup(true)')[0];
 assert.doesNotMatch(reject,/verifiedWasapiSetup_\.reset\(/);
});

test('independent recovery uses the same primary render and serialized device transaction',()=>{
 const service=main.split('void serviceDirectRestore()')[1].split('void emitNotice')[0];
 assert.match(service,/startupDeviceQuarantined_ \|\| automaticDriverLifecycleBlocked\(\)/);
 assert.match(service,/deviceApply_\.tryBegin/);
 assert.ok(service.indexOf('engine_.directCallbackInFlight()')<service.indexOf('armStartupDeviceOpen()'));
 assert.ok(service.indexOf('armStartupDeviceOpen()')<service.indexOf('engine_.setIndependentClockEnabled(false)'));
 assert.ok(service.indexOf('engine_.setIndependentClockEnabled(false)')<service.indexOf('completeStartupDeviceOpen()'));
 const watch=main.split('void observeNativeCallbackHeartbeat()')[1].split('void serviceWasapiDeviceContinuity()')[0];
 assert.match(watch,/const bool inFlight=engine_\.directCallbackInFlight\(\);/);
 const clock=main.split('if (action == "smartClock")')[1].split('else if (action == "copyDiagnosticReport")')[0];
 assert.ok(clock.indexOf('engine_.directCallbackInFlight()')<clock.indexOf('engine_.setIndependentClockEnabled'));
 assert.ok(clock.indexOf('deviceApply_.tryBegin')<clock.indexOf('engine_.setIndependentClockEnabled'));
});

test('a contained FX exception never revokes verified MAIN or STREAM continuation',()=>{
 const automatic=main.split('void serviceAutomaticMain()')[1].split('using MixerBindingMode=')[0];
 assert.doesNotMatch(automatic,/hasRuntimeFxFault\(\)/);
 assert.match(automatic,/vendorSafeRecoveryActive\(\)/);
 assert.match(automatic,/operatorOutputMuted_/);
 assert.match(automatic,/directCallbackStalled_/);
 assert.match(automatic,/verifiedMainPlaybackObserved\(\)/);
 const secondary=main.split('std::optional<SecondaryContinuity> retainedSecondaryContinuity()')[1].split('void showAsioControlPanel(')[0];
 assert.doesNotMatch(secondary,/hasRuntimeFxFault\(\)/);
 assert.match(secondary,/vendorSafeRecoveryActive\(\)/);
 assert.match(secondary,/secondaryResumeReady\(\)/);
 assert.match(secondary,/verifiedMainPlaybackObserved\(\)/);
 assert.match(secondary,/secondaryRetry_\.generation\(\)/);
 assert.match(secondary,/current\.selection\.id!=intent\.endpointId/);
 const notice=main.split('if(faulted&&!runtimeFxFaultNoticeSent_)')[1].split('runtimeFxFaultNoticeSent_=faulted')[0];
 assert.doesNotMatch(notice,/autoMainEpoch_|setMonitorEnabled|disarmSecondaryOutput/);
 const save=main.split('juce::String saveMixerSession(bool resumeMain')[1].split('const auto pendingId=doc.id;')[0];
 assert.ok(save.indexOf('if(engine_.hasRuntimeFxFault())return')<save.indexOf('if(monitoring)engine_.setOutputMuted(true)'));
 const resume=save.split('const auto mayResume=[&]{')[1].split('};')[0];
 assert.doesNotMatch(resume,/hasRuntimeFxFault\(\)/);
 assert.match(resume,/mayResumeCapturedMain\(monitoring,epoch,revision,operatorOutputMuted_\)/);
});

test('formerly-live format Apply retains the selected driver and stages isolated owners with one terminal receipt',()=>{
 const apply=main.split('void applyCustomAudioDevice(')[1].split('void chooseImport')[0];
 assert.match(apply,/previousMixerBound&&mode!=MixerBindingMode::exact&&\s*!Apply::isMappingOnly\(prepared\)/);
 assert.match(apply,/mode!=MixerBindingMode::exact&&mixerSessionRecoveryPending_&&!engine_\.hasRetainedNativeSession\(\)/);
 assert.match(apply,/pendingLiveApplyLease_\.emplace\(std::move\(applying\)\)/);
 assert.match(apply,/finishAudioSetupAndRecoverMixer\(mode,false,/);
 const completion=apply.split('const auto finishLiveApply=')[1].split('bool liveApplyDeferred=')[0];
 assert.match(completion,/const bool canRead=ownsBinding&&!automaticDriverLifecycleBlocked\(\)/);
 assert.doesNotMatch(completion,/rollbackVerified|openSelectedAudioDevice/);
 assert.match(completion,/canRead\?Apply::Outcome::deviceReadyUnbound:Apply::Outcome::recoveryRequired/);
 assert.ok(completion.indexOf('pendingLiveApplyLease_.reset()')<completion.indexOf('finishApply({Apply::Outcome::accepted'));
 assert.match(completion,/mixerSessionStatus_="RESTORE_REJECTED"/);
 const stage=main.split('if(liveApplyCompletion&&liveApplyDeferred&&checkpoint.source==Recovery::Source::retained')[1]
    .split('const bool explicitDiskApply=')[0];
 assert.match(stage,/Binding::apply\(preflight,inspection.live/);
 assert.match(stage,/mixerSessionWorker_\.rackArchive\(/);
 assert.match(stage,/job->batch.stageForDeviceApply\(job->doc,job->states,executable,rate,frames/);
 assert.match(stage,/currentStamp.resumeMain=stamp.resumeMain/);
 assert.match(stage,/liveApplyCompletion\("Audio binding changed during isolated Apply",false\)/);
 assert.ok(stage.indexOf('if(!ownsBinding)')<stage.indexOf('safe->restoreDeviceMixerSession'));
 assert.match(stage,/safe->restoreDeviceMixerSession\(std::move\(job->doc\),job->states,\s*plan.replacePristineStartup,plan.bindingMode,&factory,allowFxHold\)/);
 assert.match(stage,/\*liveApplyDeferred=true/);
 assert.match(coordinator,/return rollbackVerified\(manager,plan,hooks\)/);
 assert.match(coordinator,/activePurpose\(\)!=Purpose::explicitApply \|\| isMappingOnly\(plan\)/);
});

test('live Apply obtains fresh retained FX receipts cooperatively before isolated staging',()=>{
 const start=main.split('juce::String beginLiveApplyCapture(')[1].split('bool finishAudioSetupAndRecoverMixer(')[0];
 assert.match(start,/engine_\.beginRetainedMixerCapture\(job->capture\)/);
 assert.match(start,/scheduleLiveApplyCapture\(std::move\(job\)\)/);
 const step=main.split('void serviceLiveApplyCapture(')[1].split('juce::String beginLiveApplyCapture(')[0];
 assert.match(step,/if\(!pendingLiveApplyLease_\)return/);
 assert.ok(step.indexOf('liveApplyCaptureCurrent(*job)')<step.indexOf('engine_.stepRetainedMixerCapture'));
 const poll=main.split('bool liveApplyCaptureCurrent(')[1].split('bool ownsLiveApplyCapture(')[0];
 assert.doesNotMatch(poll,/inspectNativeMixerSessionBinding|devices\(\)|getCurrentAudioDevice/);
 assert.match(step,/if\(!done\)\{scheduleLiveApplyCapture\(job\);return;\}\s*if\(!ownsLiveApplyCapture\(\*job\)\)/);
 assert.match(step,/monotonicMilliseconds\(\)-job->startedMs>=8000/);
 assert.match(step,/if\(!done\)\{scheduleLiveApplyCapture\(job\);return;\}/);
 assert.match(step,/restoreSavedMixerSession\(false,job->mode,false,job->complete,\s*&deferred,&job->capture,true\)/);
 assert.match(step,/if\(!deferred\)job->complete\(result,true\)/);
 const read=main.split('doc,states,[this,capturedRetained]')[1].split('if(checkpoint.source')[0];
 assert.match(read,/retainedDoc=std::move\(capturedRetained->document\)/);
 assert.match(read,/retainedStates=std::move\(capturedRetained->states\)/);
 assert.match(read,/retainedDoc.hotkeys=hotkeys_.sessionEntries\(\)/);
 const outer=main.split('bool finishAudioSetupAndRecoverMixer(')[1].split('std::uint64_t asioRecoveryEpoch_')[0];
 assert.match(outer,/beginLiveApplyCapture\(bindingMode,std::move\(liveApplyCompletion\)\)/);
 assert.doesNotMatch(step,/Thread::sleep|sleep_for/);
});

test('ChannelId Show uses canonical mixer document, exact binding and existing FX worker',()=>{
 const worker=read('src/NativeShowSaveWorker.h'),store=read('src/NativeMixerSessionStore.h');
 assert.match(worker,/launchChannel\(juce::File studio,session::MixerSessionDocument document/);
 assert.match(worker,/store\.commit\(\*channelDocument_,blobs_,&result\.snapshotId\)/);
 assert.match(worker,/canonical\.load\(doc,result\.loadedStates,&result\.snapshotId\)/);
 assert.match(worker,/canonical\.recoverPrevious\(doc,result\.loadedStates\)/);
 assert.match(store,/readGeneration\(root_\.getChildFile\("versions"\)\.getChildFile\(pointer\),doc,unused,false\)/);
 const save=main.split('void captureChannelShow(')[1].split('void recallChannelShow(')[0];
 assert.match(save,/engine_\.prepareQualifiedRuntimeStateCapture\(\)/);
 assert.match(save,/engine_\.captureNativeMixerSession\(doc,states\)/);
 assert.doesNotMatch(save,/closeAllPluginEditors\(/);
 assert.match(main,/closeAllPluginEditors\(\);\s*stopOrbit\(\);\s*captureChannelShow\(/);
 assert.match(save,/doc\.resumeMain=false/);
 assert.match(save,/nativeShowWorker_\.launchChannel/);
 const recall=main.split('void recallChannelShow(')[1].split('// File paths never authorize')[0];
 assert.match(recall,/job->batch\.stage/);
 assert.match(recall,/Binding::sameOutputs\(current\.outputs,binding\.outputs\)/);
 assert.match(recall,/finishPhysicalMixerOpen\(error,std::move\(doc\),states/);
 assert.match(main,/setOutputHoldReason\("SHOW_RECALL"\)/);
 assert.match(main,/if\(result\.ok\(\)&&result\.channelDocument\)/);
});

test('explicit device mutation journals before driver code and clears only after verified profile readback',()=>{
 const guard=read('src/StartupVst3RecoveryGuard.h');
 assert.match(guard,/bool armExplicitRetry\(\) \{\s*if\(!safePaths\(\)\)return false;\s*if\(interrupted\(\)\)return marker_\.existsAsFile\(\);/);
 const apply=main.split('void applyCustomAudioDevice(')[1].split('// A Windows native Explorer picker')[0];
 assert.ok(apply.indexOf('if(journaled&&!armExplicitDeviceTransaction())')<apply.indexOf('deviceApply_.execute(engine_.devices(),prepared'));
 assert.match(apply,/const bool journaled=!Apply::isMappingOnly\(prepared\)/);
 assert.match(apply,/finishExplicitDeviceTransaction\(result.state==Apply::Outcome::accepted\|\|\s*result.state==Apply::Outcome::restored,priorDeviceQuarantine\|\|!readDevice\)/);
 const finish=main.split('void finishExplicitDeviceTransaction(')[1].split('bool armStartupDeviceOpen()')[0];
 assert.ok(finish.indexOf('if(preservePrior||automaticDriverLifecycleBlocked())return;')<finish.indexOf('startupDeviceGuard_.complete()'));
 assert.match(finish,/if\(verified\)\{[\s\S]*?startupDeviceRecoveryClearing_=true;\s*return;/);
 assert.match(main,/if\(!armExplicitDeviceTransaction\(\)\)return emitNotice\(startupError_,true\);/);
 const save=main.split('void persistApprovedAudioSettings(')[1].split('void timerCallback() override')[0];
 assert.match(save,/profile\.loadFileAsString\(\)!=text\|\|!startupDeviceGuard_\.complete\(\)/);
});
test('canonical session manifest validates each owner once and commit verifies without retaining redundant blob copies',()=>{
 const doc=read('src/NativeMixerSessionDocument.h'),store=read('src/NativeMixerSessionStore.h');
 assert.match(doc,/for\(const auto& fxRow:doc\.inserts\)\{\s*const auto\* ch=doc\.roster\.find\(fxRow\.channel\)/);
 assert.match(doc,/auto& slot=slotCounts\[fxRow\.channel\.value\]/);
 assert.match(store,/readGeneration\(stage,reread,copies,true,false\)/);
 assert.match(store,/readGeneration\(versions\.getChildFile\(previous\),older,oldStates,true,false\)/);
 assert.match(store,/if\(retainBlobs\)binaries\.push_back\(std::move\(blob\)\)/);
});

test('rolling mixer checkpoints retire only an exact, superseded app-owned generation after commit',()=>{
 const store=read('src/NativeMixerSessionStore.h'),worker=read('src/NativeMixerSessionSaveWorker.h');
 const commit=store.split('juce::String commit(const MixerSessionDocument& doc,')[1].split('enum class ArchiveMode')[0];
 assert.match(commit,/Retention retention=Retention::preserve/);
 assert.match(commit,/retention==Retention::rollingCheckpoint&&[\s\S]*?ROLLING_CHECKPOINT/);
 assert.ok(commit.indexOf('writePointer(previousPointer,previous)')<commit.indexOf('writePointer(head,id)'));
 assert.ok(commit.indexOf('writePointer(head,id)')<commit.indexOf('retireRollingGeneration(retired,id,previous)'));
 const retire=store.split('void retireRollingGeneration(')[1].split('enum class OverlayResult')[0];
 assert.match(retire,/retired==current\|\|retired==previous/);
 assert.match(retire,/readPointer\(head\)==current&&readPointer\(prev\)==previous/);
 assert.match(retire,/readPointer\(owned\)!=retired/);
 assert.match(retire,/validChildren\(generation,generationNames\)\|\|!validChildren\(blobs,blobNames\)/);
 assert.match(retire,/Input::managedPath\(root_,file\)&&file\.deleteFile\(\)/);
 assert.doesNotMatch(retire,/deleteRecursively\(/);
 assert.match(worker,/store\.commit\(doc_,states_,nullptr,\s*NativeMixerSessionStore::Retention::rollingCheckpoint\)/);
 assert.match(worker,/NativeMixerSessionStore::writeFile\(exportFile_,doc_,states_\)/);
});

test('deep Windows Show roots retain full SHA verification with bounded compact blob paths',()=>{
 const store=read('src/NativeMixerSessionStore.h');
 assert.match(store,/getNumBytesAsUTF8\(\)\+1u\+68u\+32u>=260u/);
 assert.match(store,/stage\.getChildFile\("blob-layout"\)\.replaceWithText\("ordinal-v1\\n"\)/);
 assert.match(store,/return a->sha256<b->sha256/);
 assert.match(store,/blobFileName\(state.sha256,i,compact\)/);
 assert.match(store,/blobFileName\(hash,ordinal\+\+,compact\)/);
 assert.match(store,/mode.trim\(\)!="ordinal-v1"\)return "Invalid mixer blob layout"/);
 assert.match(store,/juce::SHA256\(blob.bytes\).toHexString\(\)!=hash/);
});

test('logical external NONE uses one existing PCM target and never requires global STOP or inventory',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const clear=lab.split('NativeBusResult clearExternalLogicalOutput(')[1].split('NativeBusResult unbindLocalLogicalOutput(')[0];
 assert.match(clear,/!confirmed\|\|!nativeLogicalEditMatches\(ep,rev,roster,logical,true\)/);
 assert.match(clear,/ref\.channel==channel&&ref\.role==Role::external/);
 assert.ok(clear.indexOf('registry.clear(channel)')<clear.indexOf('nativePublisher_.setExternalOutput'));
 assert.match(clear,/nativePublisher_\.setExternalOutput\(ep,rev,id,-1,-1,nativeAccepted_\.hardware\.activeOutputChannels\)/);
 assert.ok(clear.indexOf('nativePublisher_.setExternalOutput')<clear.indexOf('++logicalOutputRevision_'));
 assert.doesNotMatch(clear,/nativePublisher_\.commit|JuceActivePortSnapshot|setOutputMuted|disarmSecondary|allOutputsDisarmed\(/);
 const host=engine.split('NativeBusResult editNativeLogicalOutput(')[1].split('NativeBusResult editNativeLogicalInput(')[0];
 assert.doesNotMatch(host,/LOGICAL_OUTPUT_MUTE_MAIN_AND_STREAM|if\(!disarmed&&!local\)/);
 assert.match(host,/edit\.operation==Op::clear&&dryRoutingLab_\.externalLogicalOutputChannel/);
 assert.ok(host.indexOf('clearExternalLogicalOutput(')<host.indexOf('JuceActivePortSnapshot'));
 for(const [action,next,output] of [['routingLogicalInputEdit','routingLogicalOutputEdit',false],['routingLogicalOutputEdit','routingNativeSourcePatch',true]]){
   const route=main.split('if(action=="'+action+'")').at(-1).split('if(action=="'+next+'")')[0];
   assert.doesNotMatch(route,/approvedNativeSnapshot\(|engine_\.status\(/);
   assert.ok(route.includes('engine_.nativeLogicalEditMatches(ep,rev,roster,logical,'+output+')'));
   assert.match(route,/!deviceApply_\.busy\(\)&&!retainedOfflineFxActive_/);
 }
});

test('logical output UI exposes live definitions and external clear; physical edits revalidate confirmation',()=>{
 const ui=read('web/approved-native-bridge.js').split('function renderLogicalOutputs(')[1].split('function settleIoDefaults(')[0];
 assert.match(ui,/operation==="CLEAR"&&[\s\S]*?r\.role==="EXTERNAL"/);
 assert.match(ui,/channel\.disabled=pending/);
 assert.match(ui,/buttons\.CLEAR\.disabled=pending\|\|\s*!data\.references\.some/);
 assert.doesNotMatch(ui,/!muted\(|muted\(hardware\)|MAIN and STREAM must remain muted/);
 assert.match(ui,/hardware\.raw\?\.logicalOutputRegistry\?\.revision===data\.revision/);
 assert.match(ui,/buttons\.RENAME\.disabled=pending\|\|!p/);
 assert.match(ui,/buttons\.BIND\.disabled=locked\("BIND"\)/);
 assert.match(ui,/if\(before!==draft\(\)\|\|!current\(\)\)return/);
 assert.match(ui,/disconnect\?"Clear output":"Apply output"/);
});

test('detached isolated latency state capture does not weaken live Show gate',()=>{
 const proxy=read('src/RuntimeVst3GraphProcessor.h');
 const detached=proxy.split('FreshState captureDetachedState(')[1].split('bool needsReprepare()')[0];
 assert.match(detached,/if\(reprepare_\.load\(std::memory_order_acquire\)\)return FreshState::rejected/);
 assert.match(detached,/if\(latencyFromCheckpoint_\|\|!active_->ready\(\)\)return FreshState::rejected/);
 assert.match(detached,/if\(pending_\)discardLatencyCandidate\(\)/);
 assert.match(detached,/serviceLatencyStateCapture\(\)/);
 assert.match(detached,/if\(!latencySourceCurrent\(\)\|\|Clock::now\(\)>=latencyStateExpires_/);
 assert.doesNotMatch(detached,/candidate->start|processBlock\(/);
 const live=proxy.split('bool stateSnapshotQuiescent()')[1].split('enum class FreshState')[0];
 assert.match(live,/!needsReprepare\(\)&&fault\(\)==Host::Fault::none/);
 const step=read('src/LiveDryRoutingLab.h').split('juce::String stepRetainedMixerCapture(')[1].split('juce::String captureLiveMixerControls(')[0];
 assert.ok(step.indexOf('RealtimeRenderPermit permit(rendering_)')<step.indexOf('captureDetachedState(bytes)'));
 assert.ok(step.indexOf('RealtimeRenderPermit processorPermit')<step.indexOf('captureDetachedState(bytes)'));
 assert.ok(step.lastIndexOf('retainedCaptureCurrent(c)')>step.indexOf('captureDetachedState(bytes)'));
});


test('callback liveness precedes vendor queries and stalled render blocks automatic device inspection',()=>{
 const watch=main.split('void observeNativeCallbackHeartbeat()')[1].split('void serviceWasapiDeviceContinuity()')[0];
 assert.doesNotMatch(watch,/getCurrentAudioDevice\(\)|->isOpen\(/);
 assert.match(watch,/const bool eligible=engine_\.directRouteAuthorized\(\)/);
 assert.match(main,/if\(!deviceApply_\.busy\(\)\)observeNativeCallbackHeartbeat\(\);\s*servicePendingPhysicalBusPatch\(\);/);
 for(const fn of ['serviceAsioMixerRestart','serviceWasapiDeviceContinuity','rememberVerifiedWasapiSetup']){
  const body=main.split('void '+fn+'() {')[1];
  assert.ok(body.indexOf('if(automaticDriverLifecycleBlocked())return;')<body.indexOf('getCurrentAudioDevice()'),fn);
 }
});


test('stalled driver ownership fences profile persistence and loopback inspection without consuming intent',()=>{
 const save=main.split('void persistApprovedAudioSettings(')[1].split('void timerCallback() override')[0];
 assert.ok(save.indexOf('if(automaticDriverLifecycleBlocked())return;')>=0);
 assert.ok(save.indexOf('if(automaticDriverLifecycleBlocked())return;')<save.indexOf('getCurrentAudioDevice()'));
 assert.ok(save.indexOf('if(automaticDriverLifecycleBlocked())return;')<save.indexOf('createStateXml()'));
 assert.ok(save.indexOf('deviceSettingsDirty_ = false;')>save.indexOf('profile.replaceWithText(text)'));
 const request=main.split('void requestPhysicalLoopback(')[1].split('void servicePhysicalLoopback()')[0];
 assert.match(request,/if\(automaticDriverLifecycleBlocked\(\)\)\s*return emitLoopback\(id,"UNKNOWN"/);
 assert.ok(request.indexOf('automaticDriverLifecycleBlocked()')<request.indexOf('engine_.inspectLoopback('));
 const service=main.split('void servicePhysicalLoopback()')[1].split('juce::var currentDeviceSnapshot()')[0];
 assert.match(service,/if\(job.cancelled\|\|automaticDriverLifecycleBlocked\(\)\)\s*return finish\("UNKNOWN"/);
 assert.ok(service.indexOf('loopbackAnalysis_.get()')<service.indexOf('automaticDriverLifecycleBlocked()'));
 assert.ok(service.indexOf('automaticDriverLifecycleBlocked()')<service.indexOf('engine_.inspectLoopback('));
 assert.ok(service.indexOf('engine_.inspectLoopback(')<service.indexOf('file.replaceWithText('));
});


test('stalled driver readback never calls vendor telemetry and cached identity cannot authorize edits',()=>{
 const status=engine.split('juce::var status()')[1].split('armix::session::HardwareBinding readMixerBinding')[0];
 assert.match(status,/auto\* d = blocked \? nullptr/);
 assert.match(status,/auto\* capture = blocked \? nullptr/);
 assert.match(status,/standbyCurrent\(standbyTicket\)&&\s*standbyMeters_\.read\(standbyTicket,standbyMeter\)&&\s*primaryRenderClock_\.standbyCurrent\(standbyTicket\)\?&standbyMeter:nullptr;\s*auto nativeRoutingStatus = dryRoutingLab_\.status\(capture,meter\)/);
 assert.match(status,/if\(!blocked\)deviceManager_\.getAudioDeviceSetup/);
 assert.match(status,/driverReadbackStart_==startGeneration&&driverReadbackStop_==stopGeneration&&\s*driverReadbackEpoch_==routeEpoch/);
 assert.match(status,/if\(cached\)\{\s*for\(const auto\* key:hardwareKeys\)/);
 const keys=status.split('hardwareKeys[]={')[1].split('};')[0];
 assert.doesNotMatch(keys,/Xrun|Latency|authorized|monitor/);
 const snapshot=main.split('juce::var currentDeviceSnapshot()')[1].split('// One-shot on a verified setup')[0];
 assert.ok(snapshot.indexOf('if(automaticDriverLifecycleBlocked())')<snapshot.indexOf('engine_.devices()'));
 assert.match(snapshot,/snapshot->setProperty\("authorized",false\)/);
 assert.match(snapshot,/snapshot->setProperty\("driverReadbackStale",true\)/);
 assert.match(main,/engine_\.setDriverReadbackBlocked\(automaticDriverLifecycleBlocked\(\)\)/);
 const named=read('src/NativeNamedPatchStore.h');
 assert.match(named,/return !bool\(active.getProperty\("driverReadbackStale",false\)\)/);
 assert.match(named,/if\(bool\(active.getProperty\("driverReadbackStale",false\)\)\|\|/);
});


test('driver stall fences inventory and diagnostic report while retaining host health evidence',()=>{
 const inventory=main.split('juce::var collectDeviceInventory(bool')[1].split('void emitDeviceInventory(bool')[0];
 assert.ok(inventory.indexOf('if(!readbackBlocked)')<inventory.indexOf('manager.getAvailableDeviceTypes()'));
 assert.match(inventory,/scanState="BLOCKED_DRIVER_STALL"/);
 assert.match(inventory,/inventory->setProperty\("driverReadbackStale",readbackBlocked\)/);
 const report=main.split('juce::String makeAudioReport()')[1].split('void emitNativeEqSnapshot(')[0];
 assert.match(report,/readbackBlocked\?nullptr:engine_\.diagnosticRenderDevice\(\)/);
 assert.match(report,/readbackBlocked\?nullptr:engine_\.diagnosticCaptureDevice\(\)/);
 assert.match(report,/if\(!readbackBlocked\)result << armix::device::WasapiCapabilityProbe::report\(\)/);
 const snapshot=main.split('juce::var currentDeviceSnapshot()')[1].split('// One-shot on a verified setup')[0];
 assert.match(snapshot,/lastDeviceSnapshot_\.getProperty\("readbackStopCount",\{\}\)==live\.getProperty\("deviceStopCount",\{\}\)/);
 assert.match(main,/"driverReadbackStale", "driverReadbackCached"/);
});


test('native console projection does not query a held driver',()=>{
 const transport=read('src/ApprovedConsoleNativeTransportV6.h');
 assert.match(transport,/auto\* active = readbackBlocked\?nullptr:manager\.getCurrentAudioDevice\(\)/);
 assert.match(transport,/root->setProperty\("driverReadbackStale",readbackBlocked\)/);
 assert.match(transport,/realDevicePorts\(labels\("cachedDriverOutputNames"\)/);
 for(const name of ['canCreateOfflineSession','canCreateLiveSession'])
  assert.match(main.split('bool '+name+'()')[1],/^\s*\{\s*if\(automaticDriverLifecycleBlocked\(\)\)return false;/);
});


test('detached isolated Apply settles a proven same-instance park or fresh generation under both render permits',()=>{
 const proxy=read('src/RuntimeVst3GraphProcessor.h');
 const detached=proxy.split('FreshState captureDetachedState(')[1].split('bool needsReprepare()')[0];
 assert.match(detached,/if\(ordinaryRecovery\|\|latencyFromCheckpoint_\|\|!active_->ready\(\)\)/);
 assert.match(detached,/serviceRecovery\(\);[\s\S]*?\(void\)host_\.resumeParkedTimeline\(\);\s*if\(offeredToAudio_&&\(!latencyReprepare_\.load\(std::memory_order_acquire\)\|\|\s*latencyFromCheckpoint_\|\|!active_->ready\(\)\)\)\{\s*adoptOfferedAtExclusiveBoundary\(\);\s*serviceRecovery\(\);/);
 const mailbox=read('engine/core/RuntimeFxMailbox.h');
 const resume=mailbox.split('bool resumeParkedTimeline()')[1].split('bool interruptTimeline()')[0];
 assert.match(resume,/fault\(\)!=Fault::missedDeadline/);
 assert.match(resume,/Mailbox::phaseOf\(ticket\)!=Mailbox::parked\|\|mailbox_->revoked\(\)/);
 assert.match(resume,/state==Mailbox::failed\|\|state==Mailbox::processing/);
 assert.match(resume,/finiteStereo/);
 assert.match(resume,/sequence_=1;warmupRemaining_=warmupBlocks\(\)/);
 assert.doesNotMatch(resume,/historyValid_=false|vendorDryDelay_\.prepare|workerCursor=/);
 assert.match(resume,/Mailbox::withPhase\(ticket,Mailbox::synchronized\)/);
 assert.match(detached,/if\(latencyFromCheckpoint_\|\|!active_->ready\(\)\)\s*return captureDetachedCandidate\(out\)/);
 const candidate=proxy.split('FreshState captureDetachedCandidate(')[1].split('void discardLatencyCandidate()')[0];
 assert.match(candidate,/latencyReplacementRequired\(\)/);
 assert.match(candidate,/if\(candidateStateCurrent\(\)\)\{\s*out=candidateState_;\s*if\(!candidateStateCurrent\(\)\)/);
 assert.match(candidate,/pending_->beginControl\(RuntimeVst3Shared::captureState\)/);
 assert.doesNotMatch(candidate,/host_\.|processBlock\(|offered_\.store/);
 const retime=proxy.split('takeLatencyReplacement(bool')[1].split('void prepareRecoveryRetimeHold(')[0];
 assert.match(retime,/candidateCapturePending_/);
 const supervise=proxy.split('void serviceLatencyCandidate()')[1].split('void serviceLatencyStateCapture()')[0];
 assert.match(supervise,/if\(candidateCapturePending_\)\{[\s\S]*?pending_->pollControl\(\)/);
 assert.match(supervise,/receipt\.result==Result::expired\)\{discardLatencyCandidate\(\);return;\}/);
 assert.match(supervise,/receipt\.stateRevision==pending_->shared\(\)->parameterRevision\.load/);
 assert.match(detached,/if\(status==FreshState::ready\)\{[\s\S]*?try\{getStateInformation\(out\);\}/);
 assert.match(detached,/catch\(const std::runtime_error&\)\{out\.reset\(\);return FreshState::pending;\}/);
 const adopt=proxy.split('void adoptOfferedAtExclusiveBoundary()')[1].split('void renderQuantum(')[0];
 assert.match(adopt,/host_\.replaceFaultedMailbox\(next->pcm,vendorLatency_\)/);
 assert.match(adopt,/receipt_\.store\(replaced\?1:2,std::memory_order_release\)/);
 assert.doesNotMatch(adopt,/host_\.render\(|processBlock\(/);
 const lab=read('src/LiveDryRoutingLab.h');
 assert.match(lab,/includeRetained&&hasRetainedNativeSession\(\)/);
 const engine=read('src/LiveAudioEngine.h');
 assert.match(engine,/superviseRetained&&retainedCaptureAllowed\(\)/);
 assert.match(engine,/if\(latencyPending&&!hasRetainedNativeSession\(\)/);
 assert.match(main,/serviceQualifiedRuntimeProcessors\(!retainedOfflineFxActive_\)/);
});


test('offline and STREAM restore never enter a held driver or spend its retry admission',()=>{
 const offline=main.split('void serviceRetainedOfflineRecovery()')[1].split('void serviceAsioMixerRestart()')[0];
 const query=offline.indexOf('getCurrentAudioDevice()');
 assert.ok(query>offline.indexOf('if(now<offlineAutoNextVerifyMs_||automaticDriverLifecycleBlocked())return;'));
 assert.ok(query>offline.indexOf('if(!applying||automaticDriverLifecycleBlocked())return;'));
 assert.ok(query>offline.indexOf('offlineAutoNextVerifyMs_=now+750;'));
 assert.match(offline,/!freshCallback\|\|safe->directCallbackStalled_\|\|safe->automaticDriverLifecycleBlocked\(\)/);
 assert.match(offline,/safe->automaticDriverLifecycleBlocked\(\)\|\|safe->operatorOutputMuted_!=operatorMuted/);
 const retry=main.split('void serviceSecondaryContinuity()')[1].split('void serviceVendorStreamRecovery()')[0];
 const initial=main.split('void serviceVendorStreamRecovery()')[1].split('void showAsioControlPanel(')[0];
 for(const body of [retry,initial]){
  assert.ok(body.indexOf('automaticDriverLifecycleBlocked()')>=0&&body.indexOf('automaticDriverLifecycleBlocked()')<body.indexOf('engine_.restoreSecondaryOutput(intent)'));
 }
 for(const name of ['secondarySourceMatches','sameRetainedAsioDriver','authorizeRetainedAsioRestart','inspectNativeMixerSessionBinding','inspectWasapiBinding']){
  // Use definition anchor rather than arbitrary call site.
  const start=engine.search(new RegExp('(?:bool|juce::String|std::optional<WasapiBinding>) '+name+'\\('));
  assert.ok(start>=0,name);
  const source=engine.slice(start);
  assert.ok(source.indexOf('driverReadbackBlocked_')>=0&&source.indexOf('driverReadbackBlocked_')<source.indexOf('getCurrentAudioDevice()'),name);
 }
});


test('unattended detached receipt timeout can recover without replaying a rejected capture',()=>{
 const poll=main.split('void serviceRetainedFxCapture()')[1].split('void finishRetainedWorkspaceCapture(')[0];
 assert.match(poll,/if\(pending\.committing\)return/);
 assert.match(poll,/finishRetainedWorkspaceCapture\("Offline FX capture timed out; retry the rack",true\)/);
 const finish=main.split('void finishRetainedWorkspaceCapture(')[1].split('void openRetainedFxOffline(')[0];
 assert.match(finish,/if\(receiptDeadline&&requestId\.isVoid\(\)&&[\s\S]*?pending\.epoch==offlineCaptureAttemptEpoch_&&pending\.ownerEpoch==offlineCaptureAttemptOwner_&&[\s\S]*?engine_\.dryRoutingLabEpoch\(\)==pending\.epoch&&engine_\.retainedNativeEpoch\(\)==pending\.ownerEpoch\)\s*offlineCaptureNextRetryMs_=monotonicMilliseconds\(\)\+3000/);
 const auto=main.split('void serviceDetachedMixerWorkspace()')[1].split('void rekeyFloatingLogicalPower(')[0];
 assert.match(auto,/attempted&&\(!offlineCaptureNextRetryMs_\|\|now<offlineCaptureNextRetryMs_\)/);
 assert.ok(auto.indexOf('offlineCaptureNextRetryMs_=0;',auto.indexOf('offlineCaptureAttemptEpoch_=epoch'))<auto.indexOf('startRetainedWorkspaceCapture(epoch,revision,{})'));
 assert.ok(auto.indexOf('retainedFxSafeForAutomaticCapture()')<auto.indexOf('startRetainedWorkspaceCapture(epoch,revision,{})'));
});

test('same verified device format change stages retained FX through existing owner and never reopens on failed preparation',()=>{
 const stage=main.split('juce::String beginLiveApplyCapture(')[1].split('bool finishAudioSetupAndRecoverMixer(')[0];
 assert.match(stage,/requireChangedFormat&&job->capture.document.binding.rate==job->binding.live.rate&&\s*job->capture.document.binding.frames==job->binding.live.frames/);
 assert.ok(stage.indexOf('MixerDeviceBindingPolicy::apply(preflight')<stage.indexOf('scheduleLiveApplyCapture(std::move(job))'));
 const asio=main.split('void serviceAsioMixerRestart()')[1].split('// Load only the previously committed device XML')[0];
 const change=asio.split('const auto error=engine_.reattachRetainedAsioMixer()')[1].split('// A native graph/FX lease may become ready')[0];
 assert.match(change,/engine_\.retainedFxSafeForAutomaticCapture\(\)/);
 assert.match(change,/beginLiveApplyCapture\(MixerBindingMode::verifiedAsioRestart/);
 assert.match(change,/pendingLiveApplyLease_\.emplace\(std::move\(applying\)\)/);
 assert.match(change,/if\(failure.isNotEmpty\(\)\|\|!ownsBinding\)/);
 assert.match(change,/resumeRecoveredOfflineStream\(stream,streamGeneration,asioRecoveryEpoch_\)/);
 assert.match(change,/!operatorOutputMuted_/);
 assert.doesNotMatch(change,/openSelectedAudioDevice|restartLastAudioDevice|closeAudioDevice|createPluginInstance/);
 const wasapi=main.split('void serviceWasapiDeviceContinuity()')[1].split('juce::AudioDeviceManager::AudioDeviceSetup live;')[0];
 assert.ok(wasapi.indexOf('engine_.verifiedRetainedWasapiReturn(true)')<wasapi.indexOf('beginLiveApplyCapture(MixerBindingMode::verifiedDeviceApply'));
 assert.match(wasapi,/pendingLiveApplyLease_\.emplace\(std::move\(applying\)\)/);
 assert.doesNotMatch(wasapi,/openSelectedAudioDevice|closeAudioDevice|createPluginInstance/);
 const panel=main.split('void showAsioControlPanel(')[1].split('void chooseStudioBackup()')[0];
 assert.match(panel,/if\(sameDriver&&LiveAudioEngine::runtimeVst3IsolationRequired\(\)\)/);
 assert.match(panel,/finishPanel\(failure.isEmpty\(\)&&ownsBinding,ownsBinding\)/);
 assert.match(panel,/pendingLiveApplyLease_\.emplace\(std::move\(lease\)\)/);
 assert.match(panel,/retokenOfflineSecondaryIntent\(intent,streamEpoch,epoch\)/);
});


test('contained VST3 fault fences full binary capture but not verified live control persistence',()=>{
 const gate=main.split('const bool checkpointReady=')[1].split('if (engine_.finalizeGraphSwitch())')[0];
 const common=gate.split('const auto checkpointNow')[0];
 assert.doesNotMatch(common,/hasRuntimeFxFault\(\)/);
 assert.match(common,/!directCallbackStalled_/);
 assert.match(common,/!vendorSafeRecoveryActive\(\)/);
 assert.match(common,/engine_\.directRouteAuthorized\(\)/);
 assert.match(gate,/sessionCheckpointCadence_\.observe\(checkpointNow,engine_\.allOutputsDisarmed\(\)\|\|liveFullCheckpoint,\s*checkpointReady&&!engine_\.hasRuntimeFxFault\(\)/);
 assert.match(gate,/liveCheckpointCadence_\.observeLive\(checkpointNow,!engine_\.allOutputsDisarmed\(\),\s*checkpointReady&&!mixerSessionRecoveryPending_&&!fullCheckpointSubmitted&&\s*!mixerSessionWorker_\.busy\(\),engine_\.sessionCheckpointStamp\(\)/);
 const live=main.split('juce::String saveLiveMixerControls()')[1].split('juce::String saveMixerSession(')[0];
 assert.match(live,/engine_\.captureLiveMixerControls\(doc\)/);
 assert.match(live,/ArchiveMode::none,false,true/);
 assert.doesNotMatch(live,/captureNativeMixerSession|getStateInformation|setOutputMuted|setMonitorEnabled/);
 const store=read('src/NativeMixerSessionStore.h');
 const attach=store.split('static bool attachLiveHashes(')[1].split('OverlayResult readLiveControls')[0];
 assert.match(attach,/byId\.find\(fx\.instanceId\)/);
 assert.match(attach,/old\.catalogId!=fx\.catalogId\|\|old\.path!=fx\.path\|\|old\.uid!=fx\.uid/);
 assert.match(attach,/fx\.sha256=old\.sha256/);
});


test('persistent endpoint loss offers existing setup without automatic output or driver changes',()=>{
 const offer=main.split('const bool recoveryEligible=')[1].split('browser_.emitEventIfBrowserIsVisible ("arMixStatus"')[0];
 // UI presentation is safe while driver lifecycle is blocked: the
 // cached inventory and explicit Apply have their own strict guards.
 assert.match(main,/const bool callbackFault=directCallbackStalled_\|\|automaticDriverLifecycleBlocked\(\)/);
 assert.match(main,/directRestore_\.snapshot\(\)\.state==armix::device::DirectRestoreBackoff::State::exhausted/);
 assert.match(offer,/outputChannels|deviceOutputChannels/);
 assert.match(offer,/callbackFault,directRecoveryExhausted/);
 assert.match(offer,/!deviceApply_\.busy\(\)/);
 assert.match(offer,/pendingStartupWasapi_&&wasapiRecovery_\.attempts\(\)>=2/);
 assert.match(offer,/audioRecoveryOffer_\.observe\(/);
 assert.match(offer,/engine_\.wantsMainContinuation\(\)/);
 assert.match(offer,/engine_\.hasVerifiedMixerSource\(\)/);
 assert.match(offer,/audioRecoveryNeedsSetup\(endpointLost,mainExpected,\s*engine_\.isMonitorEnabled\(\),operatorOutputMuted_/);
 assert.match(offer,/setProperty\("audioRecoverySetupRequired",\s*recoveryEpisode!=0&&!startupAudioSetupPresented_\)/);
 assert.match(offer,/!vendorSafeRecoveryActive\(\)/);
 assert.doesNotMatch(offer,/setOutputMuted|setMonitorEnabled|openSelectedAudioDevice|disarmSecondaryOutput/);
 const bridge=read('web/approved-native-bridge.js');
 const ui=bridge.split('function observeAudioRecoveryOffer(live)')[1].split('function closeNativeAudioIO()')[0];
 assert.match(ui,/passiveRecoveryNeeded=true/);
 assert.match(bridge,/function openNativeAudioIO\(trigger=null,startup=false,recovery=passiveRecoveryNeeded\)/);
 assert.doesNotMatch(ui,/openNativeAudioIO|audioDeviceApply|emitEvent/);
});


test('live-safe complete session snapshot does not mute or take a render permit',()=>{
 const save=main.split('juce::String saveMixerSession(bool resumeMain')[1].split('void openMixerFile(')[0];
 assert.match(save,/save\.liveCapture=\(!shutdownCheckpoint\|\|closeCompletion\)&&\s*engine_\.canCaptureLiveMixerSession\(!automatic\)/);
 const live=save.split('if(save.liveCapture){')[1].split('}else{')[0];
 assert.match(live,/captureNativeMixerSession\(doc,states,false,true,!automatic,&fxSnapshot\)/);
 assert.doesNotMatch(live,/setOutputMuted|setMonitorEnabled|disarmSecondaryOutput/);
 const dry=read('src/LiveDryRoutingLab.h');
 const cap=dry.split('juce::String captureNativeMixerSession(')[1].split('// O1 CONTROL:')[0];
 assert.match(cap,/if\(!live\)\{[\s\S]*?renderPermit\.emplace\(rendering_\)/);
 assert.match(cap,/live\?captureAcceptedLiveFxState\(\*\*owner,bytes,explicitPortable\):\s*\(\*owner\)->tryCaptureState\(bytes\)/);
 const capture=dry.split('static bool captureAcceptedLiveFxState(')[1].split('juce::String captureNativeMixerSession(')[0];
 assert.match(capture,/proxy->captureQualifiedSessionState\(bytes\)&&!fx\.processFaulted\(\)/);
 assert.doesNotMatch(capture,/RealtimeRenderPermit|tryCaptureState|Thread::sleep/);
 const proxy=read('src/RuntimeVst3GraphProcessor.h');
 const qualified=proxy.split('bool captureQualifiedSessionState(')[1].split('void setStateInformation(')[0];
 assert.match(qualified,/if\(!stateSnapshotQuiescent\(\)\)return false;[\s\S]*?getStateInformation\(out\)/);
 const capability=dry.split('static bool supportsSessionLiveCapture(')[1].split('static bool captureAcceptedLiveFxState(')[0];
 assert.match(capability,/if\(fx\.processFaulted\(\)\)return false;[\s\S]*?if\(fx\.supportsLiveStateSnapshot\(\)\)return true;[\s\S]*?return dynamic_cast<const armix::vst::RuntimeVst3GraphProcessor\*>/);
 assert.doesNotMatch(capability,/return explicitPortable&&/);
 assert.match(save,/!shutdownCheckpoint&&!engine_\.allOutputsDisarmed\(\)&&!save\.liveCapture/);
 assert.match(main,/const bool liveFullCheckpoint=checkpointReady&&!engine_\.allOutputsDisarmed\(\)&&\s*engine_\.canCaptureLiveMixerSession\(\)/);
});

test('isolated state is automatically checkpointed and normal exit drains fresh receipts before engine teardown',()=>{
 const cadence=read('src/SessionCheckpointCadence.h');
 assert.match(cadence,/void pending\(std::uint64_t now\)[\s\S]*?pollMs=250/);
 assert.match(main,/if\(error=="RUNTIME_VST3_STATE_PENDING"\)\{\s*sessionCheckpointCadence_\.pending\(checkpointNow\);/);
 assert.match(main,/checkpointReady&&!engine_\.hasRuntimeFxFault\(\),engine_\.automaticSessionCheckpointStamp\(\),10000\)/);
 assert.match(engine,/stateChanged\|=isolated->consumeSessionCheckpointChange\(\)/);
 assert.match(engine,/if\(stateChanged\)\+\+runtimeStateCheckpointRevision_/);
 const runtime=read('src/RuntimeVst3GraphProcessor.h');
 const hint=runtime.split('bool consumeSessionCheckpointChange()')[1].split('enum class FreshState')[0];
 assert.match(hint,/if\(!shared\)return false;[\s\S]*?parameterRevision\.load\(std::memory_order_acquire\)/);
 assert.match(hint,/generation==checkpointObservedGeneration_&&revision==checkpointObservedRevision_/);
 const save=main.split('juce::String saveMixerSession(bool resumeMain')[1].split('void openMixerFile(')[0];
 assert.match(save,/shutdownCheckpoint&&!closeCompletion\?\s*engine_\.prepareQualifiedRuntimeStateCapture\(true\):\s*engine_\.prepareQualifiedRuntimeStateCapture\(\)/);
 assert.doesNotMatch(engine,/completeQualifiedRuntimeStateCaptureAtShutdown/);
 const prepare=engine.split('juce::String prepareQualifiedRuntimeStateCapture(')[1].split('juce::String prepareQualifiedRuntimeRackStateCapture')[0];
 assert.match(prepare,/shutdownDrain\?isolated->serviceShutdownStateCapture\(\):\s*isolated->requestFreshState\(\)/);
 const close=runtime.split('FreshState serviceShutdownStateCapture()')[1].split('// CONTROL-only stable-ID')[0];
 assert.match(close,/runtimeUnavailableForControl\(\)[\s\S]*?controllerStalled\(\)[\s\S]*?serviceEditorControl\(\);[\s\S]*?requestFreshState\(\)/);
 assert.doesNotMatch(close,/serviceRecovery\(|start\(|requestTermination\(/);
 const lifecycle=main.split('void serviceGracefulMixerClose()')[1].split('struct QueuedMixerOpen')[0];
 assert.match(lifecycle,/close\.lifecycle\.observe\(now,blocked,stamp,workspaceGeneration_\)/);
 assert.match(lifecycle,/if\(action==Action::finish\)\{finishGracefulMixerClose\(\)/);
 assert.match(lifecycle,/saveMixerSession\(engine_\.wantsMainContinuation\(\)&&!operatorOutputMuted_,\{\},true,[\s\S]*?lifecycle\.complete\(failure\.isEmpty\(\)\)/);
 const closeState=cadence.split('class GracefulCheckpointLifecycle')[1];
 assert.match(closeState,/if\(completed_\)\{[\s\S]*?if\(!accepted_\)return Action::fail;[\s\S]*?current==savedStamp_&&workspace==savedWorkspace_\)return Action::finish/);
 assert.match(closeState,/if\(submitted_\)return Action::idle/);
 assert.doesNotMatch(closeState,/sleep|waitForThread|runDispatchLoop/);
 assert.match(lifecycle,/RUNTIME_VST3_STATE_PENDING/);
 assert.doesNotMatch(lifecycle,/Thread::sleep|sleep_for|runDispatchLoop|waitForThreadToExit|finishForShutdown/);
 const destructor=main.split('~ConsoleWindow() override')[1].split('void closeButtonPressed()')[0];
 assert.match(destructor,/!updaterProbeMode_ && !closeCheckpointHandled_/);
 const closeEditor=main.split('void saveClosedLogicalVendorEditor(bool shutdown=false)')[1].split('template<class Processor>')[0];
 assert.doesNotMatch(closeEditor,/sleep_for|Thread::sleep|while\(logicalVendorEditor_/);
 assert.match(main,/void systemRequestedQuit\(\) override[\s\S]*?window_->requestGracefulMixerClose\(\)/);
});

// The regular Linux FAST lane runs the exact pure C++ lifecycle used by
// the native mixer; Windows native session tests exercise the same header.
test('real close checkpoint policy: pending state and slow IO keep timer responsive', {skip:process.platform!=='linux'},()=>{
 const dir=mkdtempSync(join(tmpdir(),'arsonmix-close-'));
 try{
   const exe=join(dir,'close-checkpoint');
   execFileSync(process.env.CXX||'c++',['-std=c++20','-Wall','-Wextra','-Werror','-I',fileURLToPath(new URL('../',import.meta.url)),'-x','c++','-','-o',exe],{
     input:'#include "tests/graceful_checkpoint_lifecycle_test.h"\nint main(){checkGracefulCheckpointLifecycle();}\n',
     encoding:'utf8',timeout:20000
   });
   execFileSync(exe,[],{encoding:'utf8',timeout:2000});
 }finally{rmSync(dir,{recursive:true,force:true});}
});

test('portable Save waits for an occupied IO worker but never commits to another workspace',()=>{
 const manual=main.split('void servicePendingPortableMixerSave()')[1].split('void serviceDeferredRetirementControl()')[0];
 assert.match(manual,/!job\.binding\.matchesWorkspace\(workspaceGeneration_\)/);
 assert.doesNotMatch(manual,/job\.epoch!=engine_\.dryRoutingLabEpoch/);
 assert.match(manual,/deviceApply_\.busy\(\)\|\|\s*\(pendingDeviceApply_&&!automaticDriverLifecycleBlocked\(\)\)\|\|pendingSecondaryStop_/);
 assert.match(manual,/binding\.observe\(engine_\.dryRoutingLabEpoch\(\),[\s\S]*?ProjectSaveBinding::Change::rebind\)\s*manualFxSnapshot_\.clear\(\);[\s\S]*?saveMixerSession\(false,job\.file\)/);
 assert.match(manual,/const bool expired=now>=job\.deadline/);
 assert.match(manual,/logicalEditorSaveFailure_\.isNotEmpty\(\)/);
 assert.match(manual,/expired\?juce::String\("Offline FX settings not ready; previous mixer preserved"\)/);
 assert.match(manual,/else if\(logicalVendorEditor_\)\{\s*serviceLogicalEditorForSave\(\);/);
 assert.match(manual,/else if\(busy\|\|catalog_\.mutating\(\)\|\|engine_\.isGraphSwitchPending\(\)\)[\s\S]*?juce::String\("RUNTIME_VST3_STATE_PENDING"\)/);
 assert.match(manual,/error=saveMixerSession\(false,job\.file\);[\s\S]*?expired\)\s*error=savePortableLiveSnapshot\(job\.file\)/);
 const chooser=main.split('void chooseMixerFile(')[1].split('// Versioned setlist')[0];
 assert.match(chooser,/emitMixerSessionAck\("SAVE",\{\},file,true\)/);
 assert.match(chooser,/if\(logicalVendorEditor_&&!save\)return emitMixerSessionAck\("OPEN"/);
 assert.doesNotMatch(chooser,/if\(logicalVendorEditor_\)return emitMixerSessionAck/);
 const start=chooser.split('void startPortableMixerSave(')[1];
 assert.match(start,/pendingRuntimeSave_\.emplace\(PendingRuntimeSave/);
 assert.doesNotMatch(start,/saveMixerSession\(/);
 assert.match(main,/servicePendingPortableMixerSave\(\);\s*serviceGracefulMixerClose\(\)/);
 assert.doesNotMatch(chooser,/lastMixerFile_=file/);
 const finish=main.split('void finishMixerFileSave(')[1].split('juce::String resolveMixerSessionCatalog')[0];
 assert.match(finish,/if\(error\.isEmpty\(\)\)lastMixerFile_=file/);
 assert.match(main,/if\(portableMixerSaveTarget_\)\{portableQuitAfterSave_=true;return;\}/);
 assert.match(finish,/portableMixerSaveTarget_\.reset\(\)/);
 assert.match(finish,/if\(requestedClose&&error\.isEmpty\(\)&&!sessionLifecycleShuttingDown_\)/);
 assert.match(main,/checkpointReady=!gracefulClose_&&!queuedMixerOpen_&&!assistantApplying&&!liveNewSessionPreparing_&&!manualSavePreparing&&/);
 assert.match(main,/save\.catalogBusy=catalog_\.mutating\(\)/);
 const checkpoint=main.split('const bool checkpointReady=')[1].split('const auto checkpointNow')[0];
 assert.match(checkpoint,/!catalog_\.mutating\(\)/);
 assert.doesNotMatch(checkpoint,/!catalog_\.busy\(\)/);
 const store=read('src/NativeMixerSessionStore.h');
 assert.match(store,/createOutputStream\(\)[\s\S]*?output->write\(payload\.toRawUTF8\(\),bytes\)[\s\S]*?output->flush\(\)[\s\S]*?output\.reset\(\)[\s\S]*?juce::SHA256\(staging\.getFile\(\)\)!=expected[\s\S]*?overwriteTargetFileWithTemporary/);
 assert.match(chooser,/file\.withFileExtension\("\.smix"\)[\s\S]*?if\(suggested!=juce::File\{\}\)[\s\S]*?emitMixerSessionAck[\s\S]*?chooseMixerFile\(true,false,file\)/);
});

test('accepted deletion retires only missing legacy aliases before durable Save capture',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const legacy=read('engine/core/LegacyLiveGraphMigration.h');
 const aliases=legacy.split('void forgetRetiredStrips(')[1].split('int legacyFxIndex')[0];
 assert.match(aliases,/for\(auto& id:inputs\)if\(id.value&&!roster.find\(id\)\)id=\{\}/);
 assert.match(aliases,/for\(auto& id:aux\)if\(id.value&&!roster.find\(id\)\)id=\{\}/);
 assert.doesNotMatch(aliases,/main\s*=|monitor\s*=/);
 const remove=lab.split('NativeBusResult removeNativeInputChannels(')[1].split('nativeInputPatchPins(')[0];
 assert.ok(remove.indexOf('if(!published.ok())')<remove.indexOf('nativeAccepted_.graph.ids.forgetRetiredStrips'));
 assert.match(remove,/nativeAccepted_\.graph\.roster=std::move\(roster\);[\s\S]*?nativeAccepted_\.graph\.ids\.forgetRetiredStrips\(nativeAccepted_\.graph\.roster\)/);
 const bus=lab.split('NativeBusResult editNativeBus(')[1].split('NativeBusResult editNativeProcessingFormat(')[0];
 assert.match(bus,/nativeAccepted_\.graph\.roster=std::move\(next\);\s*if\(remove.value\)\s*nativeAccepted_\.graph\.ids\.forgetRetiredStrips\(nativeAccepted_\.graph\.roster\)/);
 assert.equal((lab.match(/(doc|draft|document)\.legacyIds\.forgetRetiredStrips\(\1\.roster\)/g)||[]).length,4);
 const codec=read('src/NativeMixerSessionDocument.h');
 assert.match(codec,/for\(auto id:doc\.legacyIds\.inputs\)if\(id.value&&!seek\(id,ChannelRole::input\)\)return false/);
 assert.match(codec,/for\(auto id:doc\.legacyIds\.aux\)if\(id.value&&!seek\(id,ChannelRole::fxReturn\)\)return false/);
});

test('Save uses pending and a filename-qualified terminal notice, never success on request alone',()=>{
 const source=read('web/approved-native-bridge.js').split('    backend.addEventListener("arMixNativeSessionAck",ack=>{')[1].split('    const newSessionButtons=')[0];
 const status=[], toasts=[];
 const handler=new Function('status','nativeToast','controller','return ack=>{'+source.slice(0,source.lastIndexOf('});'))+'};')(s=>status.push(s),s=>toasts.push(s),null);
 handler({operation:'SAVE',pending:true,ok:false,fileName:'Karaoke.smix'});
 assert.deepEqual(status,['Saving Karaoke.smix…']);
 assert.deepEqual(toasts,[]);
 handler({operation:'SAVE',ok:false,fileName:'Karaoke.smix',error:'prior file preserved'});
 assert.equal(toasts.pop(),'Not saved (Karaoke.smix): prior file preserved');
 handler({operation:'SAVE',ok:true,fileName:'Karaoke.smix'});
 assert.equal(toasts.pop(),'Saved Karaoke.smix');
 handler({operation:'SAVE',ok:false,fileName:'Karaoke recovery.smix',recoveryCopy:true,detail:' · previous FX settings, not current FX'});
 assert.equal(toasts.pop(),'Recovery copy: Karaoke recovery.smix · previous FX settings, not current FX');
});


test('legacy CH1 and native external FX reject nonfinite PCM locally',()=>{
 const legacy=engine.split('static void renderOriginalChannelOneGraph')[1].split('struct LegacyChannelOneLease')[0];
 assert.match(legacy,/dspOk=armix::rt::finiteStereo\(left,right,frames\)/);
 assert.match(legacy,/if\(!dspOk\)[\s\S]*?slot\.processFault->store\(true/);
 assert.match(legacy,/if\(faultDry\)[\s\S]*?continue; \/\/ remaining healthy serial FX still run/);
 const native=read('engine/core/LiveChannelFxGraph.h');
 assert.match(native,/!armix::rt::finiteStereo\(left,right,samples\)/);
 assert.doesNotMatch(legacy,/setOutputMuted|setMonitorEnabled|Thread::sleep/);
});

test('isolated worker restart circuit and UI fault evidence stay owner-local',()=>{
 const proxy=read('src/RuntimeVst3GraphProcessor.h');
 const recovery=proxy.split('void serviceRecovery()')[1].split('bool latencyReplacementRequired()')[0];
 assert.match(recovery,/proven==workerGeneration_\.load\(std::memory_order_acquire\)/);
 assert.match(recovery,/recoveryBudget_\.verifiedWet\(\)/);
 assert.match(proxy,/unprovenGeneration_&&rendered\.result==Host::Result::wet/);
 assert.doesNotMatch(recovery,/recoveryBudget_\.adopted/);
 assert.match(recovery,/!recoveryBudget_\.tryLaunch\(\)/);
 assert.match(proxy,/latencyFromCheckpoint_&&!recoveryBudget_\.tryLaunch\(\)/);
 const lab=read('src/LiveDryRoutingLab.h');
 assert.doesNotMatch(lab,/runtimeFaulted\|\|isolated->runtimeUnavailableForControl\(\)/);
 assert.match(lab,/runtimeFaulted\|\|fault==Fault::workerFailure\|\|fault==Fault::invalidPcm\|\|exhausted/);
 assert.match(lab,/"runtimeRecovering",isolated->runtimeUnavailableForControl\(\)&&!runtimeFaulted/);
 assert.match(lab,/"editorFaulted",isolated->editorFaultedForControl\(\)/);
 assert.match(lab,/workerRecoveryExhausted/);
 assert.doesNotMatch(recovery,/setOutputMuted|setMonitorEnabled|Thread::sleep/);
});

// Definition edits must not enter hardware or render admission.
test('logical output definitions precede mute and device inventory and preserve graph',()=>{
 const engine=read('src/LiveAudioEngine.h');
 const lab=read('src/LiveDryRoutingLab.h');
 const host=engine.split('NativeBusResult editNativeLogicalOutput(')[1].split('NativeBusResult editNativeLogicalInput(')[0];
 const definition=host.indexOf('editNativeLogicalOutputDefinition(');
 assert.ok(definition>=0&&definition<host.indexOf('JuceActivePortSnapshot'));
 assert.doesNotMatch(host,/if\(!disarmed&&!local\)/);
 const path=lab.split('NativeBusResult editNativeLogicalOutputDefinition(')[1].split('NativeBusResult clearExternalLogicalOutput(')[0];
 assert.match(path,/P\.editDefinition|P::editDefinition/);
 assert.match(path,/\+\+logicalOutputRevision_/);
 assert.doesNotMatch(path,/nativePublisher_\.commit|setExternalOutput\(|setOutputMuted\(|JuceActivePortSnapshot|RealtimeRenderPermit|sleep\(/);
});

test('external logical target batches reuse existing PCM without reauthorizing unrelated routes',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const method=lab.split('NativeBusResult editNativeLogicalOutput(')[1].split('NativeBusResult setNativePrimaryOutput(')[0];
 const local=method.split('std::vector<ChannelId> affected;')[1];
 assert.match(local,/auto amended=externalOutputAssignments_/);
 assert.match(local,/std::erase\(verified,target.value\)/);
 assert.match(local,/canRestoreExternalOutput/);
 assert.match(local,/nativePublisher_\.setExternalOutputs\(ep,rev,targets,pins.outputCount\)/);
 assert.doesNotMatch(local,/nativePublisher_\.commit|reuseRevision|setOutputMuted|sleep\(/);
 assert.doesNotMatch(method,/!outputsDisarmed|nativePublisher_\.commit/);
 assert.match(method,/ref\.port==edit\.port&&ref\.role==R::Role::external/);
 assert.match(method,/externalLogicalOutputChannel\(\{edit\.channel\}\)/);
 assert.ok(method.indexOf('P::edit(candidate,edit,live,graphChanged)')<method.indexOf('nativePublisher_.setExternalOutputs'));
 assert.ok(method.indexOf('nativePublisher_.setExternalOutputs')<method.indexOf('logicalOutputs_=std::move(candidate.logicalOutputs)'));
 const eligible=lab.split('bool localLogicalOutputEdit(')[1].split('NativeBusResult editNativeLogicalOutput(')[0];
 assert.match(eligible,/ref.port==edit.port&&ref.role!=Role::external/);
 const host=engine.split('NativeBusResult editNativeLogicalOutput(')[1].split('NativeBusResult editNativeLogicalInput(')[0];
 assert.match(host,/if\(driverReadbackBlocked_\|\|deviceManager_/);
 assert.match(host,/nativeBusPatchAwaitingCallback\(\)/);
});

test('input definitions and external local unbind never depend on driver or render admission',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const definition=lab.split('NativeBusResult editNativeLogicalInputDefinition(')[1].split('NativeBusResult editNativeLogicalInput(')[0];
 const unbind=lab.split('NativeBusResult unbindLocalLogicalOutput(')[1].split('bool localLogicalOutputEdit(')[0];
 assert.match(definition,/P::editDefinition\(registry,edit\)/);
 assert.match(unbind,/targets.push_back\(\{target,-1,-1\}\)/);
 assert.match(unbind,/nativePublisher_\.setExternalOutputs\(ep,rev,targets/);
 for(const body of [definition,unbind])assert.doesNotMatch(body,/JuceActivePortSnapshot|nativePublisher_\.commit|setOutputMuted|RealtimeRenderPermit|sleep\(/);
 const input=main.split('if(action=="routingLogicalInputEdit")').at(-1).split('if(action=="routingLogicalOutputEdit")')[0];
 assert.match(input,/if\(P::definitionOnly\(edit.operation\)\)[\s\S]*?editNativeLogicalInputDefinition[\s\S]*?else result=withNativeTopologyContinuity/);
 const output=engine.split('NativeBusResult editNativeLogicalOutput(')[1].split('NativeBusResult editNativeLogicalInputDefinition(')[0];
 assert.ok(output.indexOf('unbindLocalLogicalOutput(')<output.indexOf('JuceActivePortSnapshot'));
 const direct=engine.split('juce::String setPhysicalExternalOutput(')[1].split('juce::String repatchDryRoutingLabChannel(')[0];
 assert.ok(direct.indexOf('confirmed,nullptr')<direct.indexOf('driverReadbackBlocked_'));
});

test('external batch writer validates all targets and audio adopts only a complete generation without waiting',()=>{
 const block=read('engine/core/DynamicPreparedMixerBlock.h');
 const writer=block.split('bool setExternalOutputs(')[1].split('void snapshotExternalTargets(')[0];
 assert.ok(writer.indexOf('indices[count++]=it->second')<writer.indexOf('externalSequence_->store(sequence+1'));
 assert.ok(writer.indexOf('externalSequence_->store(sequence+1')<writer.indexOf('externalTargets_[indices[i]].store'));
 assert.ok(writer.indexOf('externalTargets_[indices[i]].store')<writer.indexOf('externalSequence_->store(sequence+2'));
 const audio=block.split('void snapshotExternalTargets()')[1].split('std::pair<int,int> externalOutput(')[0];
 assert.match(audio,/if\(\(first&1u\)\|\|first==externalBlockSequence_\)return/);
 assert.match(audio,/if\(first!=externalSequence_->load\(std::memory_order_acquire\)\)return/);
 assert.match(audio,/externalBlockTargets_\.swap\(externalStagedTargets_\)/);
 assert.doesNotMatch(audio,/while\s*\(|sleep\(|lock_guard|new\s|resize\(/);
 assert.match(block,/externalBlockTargets_\[i\]=old.externalBlockTargets_\[j\]/);
 assert.match(block,/snapshotExternalTargets\(\); \/\/ also supplies coherent retirement evidence/);
});

test('physical Unassign parks the feeder before considering topology/PDC replacement',()=>{
 const patch=engine.split('NativeBusResult patchNativeInputSource(')[1].split('bool nativeLogicalEditMatches(')[0];
 assert.match(patch,/left===?-1&&right===?-1&&!stereo[\s\S]*?return switchNativePhysicalSource/);
 assert.ok(patch.indexOf('return switchNativePhysicalSource')<patch.indexOf('patchNativeInputSource(epoch,pcmRevision'));
 const lab=read('src/LiveDryRoutingLab.h').split('NativeBusResult switchNativePhysicalSource(')[1]
   .split('// Wire a verified physical capture')[0];
 assert.match(lab,/setPhysicalSource[\s\S]*?if\(detach\)[\s\S]*?sources\.erase\(found\)/);
});

test('detached FX mailbox settlement is processor-owned and an explicit delete never reads its removed FX state',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const settlement=lab.split('static DetachedMailbox settleDetachedNativeFx(')[1].split('juce::String stepRetainedMixerCapture(')[0];
 assert.match(settlement,/RealtimeRenderPermit processorPermit\(fx.processing\)/);
 assert.match(settlement,/fx\.nativeControl->settleDetachedStateStep\(\)/);
 assert.doesNotMatch(settlement,/settleDetachedMailbox<|dynamic_cast<Channel/);
 const registry=read('src/NativeBuiltInFx.h');
 assert.match(registry,/p\.template bindDetachedReceiptAdapter<Processor>\(\)/);
 assert.match(read('engine/core/RealtimeNativeFxControl.h'),/if\(detachedReceiptStep_\)detachedReceiptStep_\(\*this\)/);
 const step=lab.split('juce::String stepRetainedMixerCapture(')[1].split('juce::String captureLiveMixerControls(')[0];
 assert.ok(step.indexOf('removeTarget->instanceId!=(*owner)->instanceId')<step.indexOf('captureDetachedState(bytes)'));
 assert.match(step,/nativeSettlementAttempts<64/);
 assert.match(main,/NativeLogicalMixerWorkspace::removeCapturedFx/);
 assert.match(main,/i\.instanceId==instance&&i\.catalogId==catalog/);
 assert.match(main,/juce::SHA256\(state->bytes\)\.toHexString\(\)!=state->sha256/);
 const bridge=read('web/approved-native-bridge.js');
 assert.match(bridge,/removeOnly:action==="removeFx"/);
 assert.match(bridge,/held\.workspaceOnly\|\|held\.removedDuringCapture/);
 const rapp=read('engine/builtin_fx/RappSonProcessor.h');
 assert.match(rapp,/consumeRealtimeEdits\(\)noexcept override\{core_\.consume\(\);\}/);
});


test('detached unavailable owner keeps its identity without inventing a blob or admitting PCM',()=>{
 const lab=read('src/LiveDryRoutingLab.h'),codec=read('src/NativeMixerSessionDocument.h');
 const step=lab.split('juce::String stepRetainedMixerCapture(')[1].split('juce::String captureLiveMixerControls(')[0];
 assert.match(step,/if\(!c\.allowRecoveryCheckpoint\|\|\(\*owner\)->instanceId\.isEmpty\(\)\)return false/);
 assert.match(step,/instanceId,unavailable\}/);
 assert.match(step,/if\(!unavailable&&c\.hashes\.insert\(hash\)\.second\)/);
 assert.match(codec,/p\.sha256\.isNotEmpty\(\)\|\|doc\.resumeMain\.value_or\(false\)/);
 assert.match(read('src/NativeMixerSessionFxRestore.h'),/if\(insert\.stateUnavailable\)return/);
 assert.match(main,/if\(saved&&saved->stateUnavailable\)return/);
 assert.match(read('src/NativeMixerSessionStore.h'),/if\(!insert\.stateUnavailable\)referenced\.insert\(insert\.sha256\)/);
});


test('live WIRE proof decline reuses late publication gate without operator STOP',()=>{
 const host=read('src/Main.cpp'),lab=read('src/LiveDryRoutingLab.h');
 const entry=engine.split('LiveDryRoutingLab::NativeBusResult applyNativeWireTransaction(')[1].split('bool setNativeWireGain(')[0];
 assert.match(host,/reason=="NATIVE_WIRE_LIVE_CONTINUITY_UNAVAILABLE"/);
 assert.match(host,/withNativeTopologyContinuity\(ep,rev,false,\s*\[&\]\{return executeWire\(\{\}\);\},true,executeWire\)/);
 assert.match(entry,/if\(lateSecondaryGate\)[\s\S]*?RetirementCommitMode::resume\)return fail[\s\S]*?editNativeInputTopology[\s\S]*?true,valid,RetirementCommitMode::synchronous,beforePublish/);
 assert.match(lab,/RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount\(ep\)\):\s*addition\?/);
});
test('OS arrival restores an exact retained endpoint without trusting a progressing fallback',()=>{
 const arrival=main.split('void serviceRetainedDeviceArrival()')[1].split('void invalidateOfflineAutoAttempt()')[0];
 assert.match(main,/WM_DEVICECHANGE[\s\S]*?DBT_DEVICEARRIVAL/);
 assert.match(main,/renderInterface\|\|armix::device::mayStartGenericEndpointArrival\([\s\S]*?refreshEndpointArrival\(self->deviceArrivalAt_/);
 assert.match(arrival,/arrivalReopenAttempts_>=2/);
 assert.match(arrival,/device&&device->isOpen\(\)&&\s*engine_\.directCallbackCount\(\)!=deviceArrivalCallback_/);
 assert.match(arrival,/automaticDriverLifecycleBlocked\(\)\|\|engine_\.directCallbackInFlight\(\)/);
 assert.match(arrival,/if\(deviceArrivalOwner_!=owner\|\|freshRender\|\|\s*armix::device::retainedReopenWindowExpired\(now,lastArrivalReopenAt_\)\)\{[\s\S]*?nextWasapiArrivalReadbackAt_=0;\s*\}/);
 assert.match(arrival,/if\(now<nextWasapiArrivalReadbackAt_\)return;\s*nextWasapiArrivalReadbackAt_=now\+500;/);
 assert.match(arrival,/retainedAsioSetupForReopen\(\)[\s\S]*?wanted=\*retained/);
 assert.match(arrival,/if\(error.isEmpty\(\)\|\|arrivalReopenAttempts_>=2\)deviceArrivalAt_=0;/);
 assert.match(main,/deviceArrivalAt_=now;\s*deviceArrivalCallback_=engine_\.directCallbackCount\(\)/);
 assert.match(arrival,/if\(!reopenDue&&!progressing\)return;[\s\S]*?progressing&&\(engine_\.directRouteAuthorized\(\)\|\|engine_\.retainedWasapiCallbackMatches\(\)\)\)\{[\s\S]*?consumeArrival\(\);return;[\s\S]*?if\(!reopenDue\)return;[\s\S]*?tryBegin/);
 assert.match(arrival,/openStarted=monotonicMilliseconds\(\);[\s\S]*?openSelectedAudioDevice\(backend,wanted,true\);[\s\S]*?driverReopenMs=monotonicMilliseconds\(\)-openStarted[\s\S]*?"RETAINED_DEVICE_DRIVER_REOPEN_MS"/);
 assert.match(arrival,/wanted=\*verifiedWasapiSetup_;[\s\S]*?retainedWasapiReopenTargetAvailable\(wanted,backend\)/);
 // A single ACTIVE notification while Apply is busy must not be consumed.
 assert.match(main,/if\(!pendingDeviceApply_&&!deviceApply_\.busy\(\)&&audioEndpointArrival_\.take\(\)\)\{[\s\S]*?refreshEndpointArrival\(deviceArrivalAt_,deviceArrivalCallback_,\s*now,engine_\.directCallbackCount\(\)\)/);
 // Recheck an explicit Apply after endpoint readback, before reopening.
 assert.match(arrival,/retainedWasapiReopenTargetAvailable\(wanted,backend\)\)return;\s*if\(pendingDeviceApply_\|\|engine_\.retainedNativeEpoch\(\)!=owner/);
 assert.match(read('engine/device/WindowsEndpointArrival.h'),/state==DEVICE_STATE_ACTIVE\) arrived_\.store/);
 assert.match(arrival,/armStartupDeviceOpen\(\)[\s\S]*?openSelectedAudioDevice\(backend,wanted,true\)[\s\S]*?completeStartupDeviceOpen\(\)/);
 assert.doesNotMatch(arrival,/requestAutomaticMain\(|restoreNativeMixerSession\(|setMonitorEnabled\(/);
});


test('valid live IN changes use the common late publication gate when PDC or source timeline changes',()=>{
 const lab=read('src/LiveDryRoutingLab.h').split('NativeBusResult patchNativeInputSource(')[1].split('// Definitions are CONTROL metadata')[0];
 const owner=main.split('NativeBusResult withNativeTopologyContinuity(')[1].split('void serviceSecondaryContinuity()')[0];
 assert.ok(lab.indexOf('if(!pins)')<lab.indexOf('nativePublisher_.commit'));
 assert.doesNotMatch(lab,/if\(!outputsDisarmed&&musicPlayer\)\{\s*reply.error="NATIVE_SOURCE_LIVE_CONTINUITY_UNAVAILABLE"/);
 assert.match(lab,/if\(live\)fx.sourceJoin=channel/);
 assert.match(lab,/live&&\(published.fault==Fault::continuityUnavailable\|\|\s*published.fault==Fault::outputArmed\)\?\s*"NATIVE_SOURCE_LIVE_CONTINUITY_UNAVAILABLE":"NATIVE_INPUT_PCM_COMMIT_REJECTED"/);
 assert.match(owner,/reason=="NATIVE_SOURCE_LIVE_CONTINUITY_UNAVAILABLE"/);
 assert.match(owner,/if\(result.accepted\|\|!lateEdit\|\|!continuityRejected\|\|[\s\S]*?return result;/);
 assert.match(owner,/result=lateEdit\(gate\)/);
});


test('MON timing uses the existing prepared publication gate without requiring manual STOP',()=>{
 const lab=read('src/LiveDryRoutingLab.h').split('juce::String setMonitorTimingPolicy(')[1].split('bool nativeBusPatchAwaitingCallback()')[0];
 const host=read('src/LiveAudioEngine.h').split('juce::String setMonitorTimingPolicy(')[1].split('juce::String setPhysicalExternalOutput(')[0];
 const route=main.split('if(action=="routingMonitorTiming")')[1].split('if(action=="routingPhysicalBusOutput")')[0];
 assert.match(lab,/\(!disarmed&&!beforePublish\)/);
 assert.match(lab,/MonitorTimingEdit::allowed\(disarmed\|\|static_cast<bool>\(beforePublish\),nativeBusOutputObserved\(\),hw.monitorEnabled/);
 assert.ok(lab.indexOf('uniqueNamedPin')<lab.indexOf('nativePublisher_.commit'));
 assert.match(lab,/RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount\(ep\)/);
 assert.match(host,/editNativeInputTopology\(ep,[\s\S]*?false,beforePublish\);[\s\S]*?lateSecondaryGate\);/);
 assert.match(route,/withNativeTopologyContinuity\(epoch,revision,false/);
 assert.doesNotMatch(route,/id.length\(\)<=64&&operatorOutputMuted_/);
 assert.match(route,/if\(operatorOutputMuted_\)\{autoMainEpoch_=0/);
 const view=read('web/approved-native-contract.js').split('function monitorTimingView(')[1].split('function nativePflView(')[0];
 assert.match(view,/editable:raw.physicalBusOutputObserved===true,/);
 assert.doesNotMatch(view,/operatorOutputMuted/);
});

test('P0 explicit device Apply isolates authenticated rejected slots and retains their state',()=>{
 const restore=read('src/NativeMixerSessionFxRestore.h'),field=read('engine/builtin_fx/bender/FieldQualification.h');
 assert.ok(restore.indexOf('juce::SHA256(state.bytes).toHexString()!=insert.sha256')<restore.indexOf('std::make_unique<SavedBuiltInFxHold>'));
 assert.match(restore,/const bool canHold=localName&&\(omitted\|\|heldBuiltIns\|\|insert.catalogId==portableFluxId\)/);
 assert.match(restore,/SavedBuiltInFxHold>\(original,wet,protective\)/);
 assert.match(restore,/ch.role==armix::mixer::ChannelRole::fxReturn/);
 assert.match(restore,/const bool protective=isolatedHold\|\|insert.catalogId=="armix.builtin.limiter.v1"/);
 assert.match(restore,/silence_\(wet\|\|protective\)/);
 assert.match(restore,/processBlock\(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi\) override \{if\(silence_\)pcm.clear\(\);midi.clear\(\);\}/);
 assert.match(field,/ordinary restore isolates authenticated rejected FLUX/);
 assert.match(field,/ordinary restore retains healthy FLUX and isolates only rejected slot/);
 assert.match(field,/ordinary restore preserves rejected bytes/);
 assert.match(field,/ordinary restore rejects corrupt hash without replacing bank/);
 assert.doesNotMatch(field,/strict restore rejects invalid state/);
 assert.match(field,/active failed serial slot preserves PCM/);
 assert.match(field,/wet return or protective limiter stays silent/);
 assert.match(main,/&liveApplyDeferred,true,true\)/);
 assert.match(main,/allowFxHold\?&held:nullptr/);
 assert.match(main,/false,mode,&factory,true\)/);
 assert.match(field,/DEVICE_APPLY_FLUX_STATE_ISOLATION_PASS/);
});

test('P0 successful device restore consumes startup checkpoint authority before automatic MAIN',()=>{
 const restore=main.split('const auto finish=[this,acceptSessionIdentity,holdMain,usedPrevious,plan,')[1].split('if(editionFxHeld)')[0];
 assert.ok(restore.indexOf('if(error.isNotEmpty())')<restore.indexOf('mixerSessionStartupInspected_=true;'));
 assert.match(restore,/mixerSessionStartupInspected_=true;\s*mixerSessionRecoveryPending_=false;\s*acceptSessionIdentity\(\)/);
 const offline=main.split('bool finishOfflineMixerRebind(')[1].split('#if defined(_WIN32)')[0];
 assert.ok(offline.indexOf('return false;')<offline.indexOf('mixerSessionStartupInspected_=true;'));
 assert.match(offline,/mixerSessionStartupInspected_=true;[^\n]*\n\s*mixerSessionRecoveryPending_=false;/);
 const startup=main.split('if(!mixerSessionStartupInspected_ && !pendingStartupAsioSettings_')[1];
 assert.ok(startup.indexOf('mixerSessionStartupInspected_=true;')<startup.indexOf('mixerSessionRecoveryPending_=true;'));
 const apply=main.split('case Apply::Outcome::accepted:')[1].split('case Apply::Outcome::topologyChanged:')[0];
 assert.match(apply,/if\(!preserveOutputIntent\|\|previousMonitor\)requestAutomaticMain\(false\);\s*else autoMainEpoch_=0;\s*resumeStream\(false\);/);
 const service=main.split('void serviceAutomaticMain()')[1].split('void requestAutomaticMain(')[0];
 assert.match(service,/startupBrowserFallbackCurrent\(\)&&engine_\.browserInputChannel\(\).value;\s*if\(mixerSessionRecoveryPending_&&!startupMedia&&!vendorSafePlaybackCurrent\(\)\)return;/); // preserve pending work, permit only the verified fallback
 assert.match(service,/if\(operatorOutputMuted_\)\{autoMainEpoch_=0;return;\}/);
 assert.ok(service.indexOf('engine_.liveOutputArmFault(requireInput)')<service.indexOf('engine_.setMonitorEnabled(true)'));
});

// The MASTER MON selector is the Windows secondary endpoint, not another
// primary soundcard pin pair. PFL must use the same render-start ticket and
// leave the normal programme/split MAIN path in its original ownership.
test('PFL admits Windows MON independently of primary MON pins',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const cue=read('engine/core/NativePflMonitor.h');
 const pub=read('engine/core/DynamicNativeSessionPublisher.h');
 const renderStart=engine.indexOf('const auto secondaryTicket=secondaryOutput_.captureProducerTicket()');
 const render=engine.indexOf('const bool routed=dryRoutingLab_.process(',renderStart);
 const publish=engine.indexOf('publishSecondary(secondaryPflTap[0],secondaryPflTap[1])',render);
 const sharedFinish=engine.indexOf('extWasapi_.finish(extBlock,routed&&outputGate.hardware&&extScopeCurrent)',publish);
 assert.ok(renderStart>=0&&render>renderStart&&publish>render&&sharedFinish>publish);
 assert.match(engine.slice(render,sharedFinish),/extBlock\.monitor\(secondaryTicket,l,r\)/);
 assert.match(engine.slice(render,sharedFinish),/secondaryOutput_\.publish\(secondaryTicket,l,r,samples\)/);
 assert.match(lab,/secondaryRoute\(\s*secondaryTicket,nativeAccepted_\.hardware\.secondaryMain\(\)\)/);
 assert.match(lab,/secondaryRoute\(secondaryPflTicket,splitMain\)/);
 assert.match(cue,/ticket&&[^\n]*!secondaryMain\?tag\|ticket:0/);
 assert.match(pub,/callback->deferredPfl_\?nullptr:pflMonitor_\.begin/);
 assert.match(lab,/secondaryPflValid=nativePublisher_\.appendSecondaryPfl/);
 assert.match(lab,/if\(secondaryPflTap\)\*secondaryPflTap=\{\{nullptr,nullptr\}\}/);
 assert.match(lab,/finishSecondaryPfl\(\*nativeCallback,\s*secondaryPflValid&&!mixedNativeRevisions/);
});

test('explicit Apply holds a faulted isolated owner from its own checkpoint without retrying it',()=>{
 const lab=readFileSync('src/LiveDryRoutingLab.h','utf8');
 const batch=readFileSync('src/RuntimeVst3SessionRestoreBatch.h','utf8');
 const capture=lab.split('juce::String stepRetainedMixerCapture')[1];
 assert.match(capture,/processorPermit&&c\.holdFaultedIsolatedForApply&&[\s\S]*?isolated->copyDetachedRecoveryCheckpoint\(bytes\)[\s\S]*?c\.heldApplyInstances.insert\(\(\*owner\)->instanceId\)/);
 assert.match(main,/vendorSafeRecoveryActive\(\)\|\|\(engine_\.hasRuntimeFxFault\(\)&&!verifiedHeldApply\)/);
 assert.match(main,/if\(pendingDeviceApply_\) \{[\s\S]*?superseded FX capture",false/);
 assert.ok(batch.indexOf('Duplicate isolated VST3 slot or instance identity')<batch.indexOf('alreadyHeld->contains(insert.instanceId)'));
 assert.match(batch,/if\(alreadyHeld&&alreadyHeld->contains\(insert.instanceId\)\)continue/);
});

test('explicit live Save falls back to a read-only portable copy without muting MAIN or STREAM',()=>{
  const portable=main.split('juce::String savePortableLiveSnapshot(')[1]
      .split('juce::String saveMixerSession(')[0];
  assert.match(portable,/captureLiveMixerControls\(doc\)/);
  assert.doesNotMatch(portable,/getNonexistentChildFile| - live snapshot/);
  assert.match(portable,/exportLiveSnapshot\(requestedFile,std::move\(doc\),\*receipt\)/);
  assert.match(portable,/finishMixerFileSave\(requestedFile,\{\}\)/);
  assert.doesNotMatch(portable,/lastMixerFile_=requestedFile/);
  assert.match(portable,/emitMixerSessionAck\("SAVE",\{\},requestedFile,false,detail\)/);
  assert.match(portable,/mixer controls only, FX not included/);
  assert.doesNotMatch(portable,/setOutputMuted|setMonitorEnabled|disarmSecondaryOutput|stopAudio|tryBegin/);
  const store=read('src/NativeMixerSessionStore.h');
  const exportBody=store.split('juce::String exportLiveSnapshot(')[1].split('// Read normal HEAD')[0];
  assert.match(exportBody,/if\(count\)\{[\s\S]*?if\(file\.exists\(\)\)[\s\S]*?Previous mixer preserved[\s\S]*?attachLiveHashes/);
  assert.match(exportBody,/attachLiveHashes\(verified,candidate\)/);
  assert.match(exportBody,/bool allowOmittedFx=false[\s\S]*?if\(!allowOmittedFx\)return[\s\S]*?draft.inserts.clear\(\)[\s\S]*?insertCatalogIds.clear\(\)/);
  assert.doesNotMatch(exportBody,/\bcommit\(/);
});

test('copy, rack files and full mixer Save share a fresh VST3 receipt while editor is open',()=>{
 const graph=read('src/RuntimeVst3GraphProcessor.h');
 const fresh=graph.split('FreshState requestFreshState()')[1].split('// CONTROL-only stable-ID')[0];
 assert.doesNotMatch(fresh,/editorOpen\.load/);
 assert.match(fresh,/beginFreshStateCapture\(\)/);
 assert.match(graph,/if\(open!=editorWasOpen_\)invalidateFreshState\(\)/);
 const worker=read('src/RuntimeVst3Process.h').split('void serviceControl() noexcept')[1].split('else if(kind==RuntimeVst3Shared::orbitCommand)')[0];
 assert.match(worker,/kind==RuntimeVst3Shared::captureState\)\{/);
 assert.match(worker,/parameterRevision\.load[\s\S]*?plugin_->getStateInformation\(state\)[\s\S]*?revision==shared_->parameterRevision\.load/);
 const rack=read('src/LiveDryRoutingLab.h').split('juce::String captureRackFile(')[1].split('// One native graph publication')[0];
 assert.match(rack,/live\?captureAcceptedLiveFxState\(\*\*owner,fx.binary,explicitPortable\)/);
 const clipboard=main.split('void chooseFxRackFile(')[1].split('void publishNamedPresetReceipt')[0];
 assert.match(clipboard,/if\(paste\)\{[\s\S]*?\*rack=\*safe->copiedFxSettings_[\s\S]*?return restore\(\)/);
 assert.match(clipboard,/if\(copy\)\{[\s\S]*?copiedFxSettings_=std::move\(\*rack\)/);
 assert.doesNotMatch(clipboard,/SystemClipboard|setOutputMuted|setMonitorEnabled|disarmSecondaryOutput/);
});

test('MMDevice detach invalidates stale MON scans without touching the render graph', () => {
 const notification=read('engine/device/WindowsEndpointArrival.h');
 assert.match(notification,/OnDeviceRemoved\(LPCWSTR\) override \{\s*topologyChanged\(\);\s*return S_OK;/);
 assert.match(notification,/OnDeviceStateChanged\(LPCWSTR, DWORD state\) override \{\s*topologyChanged\(\);/);
 assert.match(notification,/void topologyChanged\(\) noexcept \{revision_\.fetch_add\(1,std::memory_order_release\);\}/);
 const inventory=main.slice(main.indexOf('void requestSecondaryInventory'),main.indexOf('void serviceStartupSecondaryPreparation'));
 assert.match(inventory,/secondaryInventoryRevision_==revision&&secondaryInventoryCache_/);
 assert.match(inventory,/if\(secondaryInventoryFlight_\.valid\(\)\)return;/);
 assert.match(inventory,/if\(secondaryInventoryRevision_!=revision\) \{[\s\S]*?secondaryInventoryCache_\.reset\(\);[\s\S]*?startSecondaryInventory\(revision\);\s*return;/);
 assert.doesNotMatch(inventory,/setOutputMuted|openSelectedAudioDevice|beginManualAudioSetup/);
});

test('virtual PCM source pulls stay inside the sole hardware render lease', () => {
 const helper=engine.slice(engine.indexOf('struct VirtualPcmWork'),engine.indexOf('void audioDeviceIOCallbackWithContext ('));
 const callback=engine.slice(engine.indexOf('void audioDeviceIOCallbackWithContext ('));
 for(const call of ['applicationIngress_.pull(', 'browserIngress_.pull(', 'soundPad_.render(', 'playerDeck_.pull(']){
   assert.ok(helper.includes(call),call);
   assert.ok(!callback.includes(call),call);
 }
 assert.ok(callback.indexOf('if(!primaryLease)')<callback.indexOf('pullVirtualPcmIngress(samples)'));
 assert.ok(callback.indexOf('pullVirtualPcmIngress(samples)')<callback.indexOf('handoff_.beginCycle('));
 assert.match(callback,/collectVirtualPcm\(samples,nativePcm,virtualWork\)/);
 assert.match(callback,/virtualPcm\.blocks\(\),mainOnlyMuted/);
 assert.doesNotMatch(helper,/devices\(|CallbackCount_|requestAutomaticMain\(|setOutputMuted\(/);
});

test('drain clock takes only a confirmed STOP and never impersonates hardware',()=>{
 const service=engine.split('void serviceDiscardClock()')[1].split('bool independentClockActive()')[0];
 const start=engine.split('void audioDeviceAboutToStart (juce::AudioIODevice* d) override')[1].split('void audioDeviceStopped()')[0];
 const stop=engine.split('void audioDeviceStopped() override')[1].split('static void renderOriginalChannelOneGraph')[0];
 const lab=read('src/LiveDryRoutingLab.h').split('bool renderDiscard(DiscardSession')[1].split('bool hasRetainedNativeSession()')[0];
 assert.match(start,/^\s*\{\s*primaryRenderClock_\.hardwareStarting\(\)/);
 assert.match(stop,/dryRoutingLab_\.deviceStopped\(\)[\s\S]*?primaryRenderClock_\.hardwareStopped\(\)/);
 assert.match(service,/!independent_\.active\(\)&&!secondaryOutput_\.armed\(\)/);
 assert.match(service,/stoppedProof\(\)[\s\S]*tryStandby\(proof\)/);
 assert.match(service,/renderDiscard\(session,n,discardScratch_,/);
 assert.doesNotMatch(service,/setOutputMuted|setAudioDeviceSetup|audioDeviceIOCallback|publishDriverBufferPeaks|callbackCompletedCount_/);
 assert.match(lab,/renderDiscardOnly\(session\.epoch,session\.revision,frames,scratch,padPcm/);
 const tick=main.split('const auto faultNow=juce::Time::getMillisecondCounter();')[1].split('// Full FX autosave')[0];
 const drain=tick.indexOf('engine_.serviceDiscardClock();');
 const standby=tick.indexOf('engine_.serviceStandbyOutput(');
 assert.ok(drain>=0&&standby>drain);
 assert.equal(tick.match(/engine_\.serviceDiscardClock\(\);/g)?.length,1);
 assert.match(tick.slice(0,drain),/if\(!updaterProbeMode_&&!pendingDeviceApply_&&!deviceApply_\.busy\(\)\)\s*$/);
 for(const step of ['serviceRetainedDeviceArrival();','serviceWasapiDeviceContinuity();','serviceDirectRestore();']){
  const recovery=tick.indexOf(step);
  assert.ok(recovery>drain&&recovery<standby,step);
 }
 assert.doesNotMatch(service.split('void serviceStandbyOutput(')[0],/callbackInputs_|getActiveInputChannels|openSelectedAudioDevice/);
});

test('backup playback requires explicit WASAPI inventory, never Windows default or hardware reapply',()=>{
 const select=main.split('void selectStandbyPreference(')[1].split('void requestSecondaryInventory(')[0];
 const run=engine.split('void serviceStandbyOutput(')[1].split('bool independentClockActive()')[0];
 const publish=engine.split('void publishStandbyOutput(')[1].split('standbyOutput_;')[0];
 const worker=engine.split('void serviceDiscardClock()')[1].split('void serviceStandbyOutput(')[0];
 const panel=read('src/native_mixer/NativeSecondaryOutputPanel.h');
 assert.match(select,/token!=secondaryPublishedInventory_/);
 assert.match(select,/secondaryInventoryRevision_!=playbackTopologyRevision\(\)/);
 assert.match(select,/it->second/);
 assert.match(select,/persisted\|\|disable/);
 assert.match(run,/!primaryRenderClock_\.standbyCurrent\(clock\)/);
 assert.match(run,/result->device\.id==selection\.id/);
 assert.match(run,/standbyOutput_\.connect\(selection,\{\},clock/);
 assert.doesNotMatch(run,/GetDefaultAudioEndpoint|setAudioDeviceSetup|openSelectedAudioDevice|setOutputMuted/);
 assert.match(publish,/standbyEnvelope_\.process\(clock,ticket/);
 assert.match(publish,/standbyOutputClock_\.load\(std::memory_order_acquire\)==clock/);
 assert.match(worker,/session\.padRouted&&padEpoch&&padEpoch==soundPad_\.epoch\(\)/);
 assert.doesNotMatch(worker,/browserIngress_\.pull|applicationIngress_\.pull|playerDeck_\.pull/);
 assert.match(panel,/MAIN backup on device loss/);
});

test('Assistant describes loss and verified ASIO or same-ID WASAPI return',()=>{
 const native=read('src/native_mixer/NativeMixerPilotWindow.h');
 const toast=read('src/native_mixer/NativeSmartIoToast.h');
 const receipt=main.split('const bool primaryLive=')[1].split('if(setupNeeded)')[0];
 assert.match(receipt,/backend=="ASIO"/);
 assert.match(receipt,/directCallbackCount\(\)!=assistantLossCallbacks_/);
 assert.match(receipt,/returningAsio\?engine_\.verifiedUnchangedLiveAsioBinding\(\):!liveWasapiId\.empty\(\)/);
 assert.match(receipt,/engine_\.verifiedLiveWasapiRenderId\(\)[\s\S]*?liveWasapiId==assistantLastLiveWasapiRenderId_/);
 assert.match(receipt,/\(endpointLost\|\|callbackFault\)&&\s*\(engine_\.mainInterruptedByDevice\(\)\|\|engine_\.hasRetainedUnboundMixer\(\)/);
 assert.match(receipt,/narrateAudioDevice\(assistantLastLiveOutput_,false\)\)\s*assistantLossSpeechUntil_=monotonicMilliseconds\(\)\+1800/);
 assert.match(main,/monotonicMilliseconds\(\)>=assistantLossSpeechUntil_/);
 const wasapiReceipt=engine.split('std::wstring_view verifiedLiveWasapiRenderId()')[1].split('bool recoverSameWasapiMixer()')[0];
 assert.match(wasapiReceipt,/acceptedWasapiBinding_->epoch!=dryRoutingLab_\.epoch\(\)[\s\S]*?nativeBusOutputObserved\(\)[\s\S]*?endpoints\.renderId/);
 assert.doesNotMatch(wasapiReceipt,/inspectWasapiBinding|resolveDirectWasapiEndpoints|openSelectedAudioDevice/);
 assert.doesNotMatch(receipt,/driverBufferPeak|std::abs/);
 assert.match(main,/SmartIoOutputPolicy::suggestRecoveryRender\(classified\.endpoints,recent,lost\)/);
 const choose=native.split('void useSmartIoRecoveryOutput(){')[1].split('bool showSmartIoToast')[0];
 assert.match(choose,/if\(outputs\[i\]\.toString\(\)==recommended\)\{select\(i\+1\);return;\}/);
 assert.match(choose,/setProperty\("inventoryId",token\)/);
 assert.match(choose,/setProperty\("expectedScope",scope\)/);
 assert.match(toast,/Pakai output ini\?/);
 assert.match(native,/clearStatus\(\); \/\/ decline this suggestion; never open Audio I\/O/);
});

test('passive Assistant uses existing render receipts, not new PCM work or actions',()=>{
 const probe=main.split('using NoticePolicy=armix::device::MixerAssistantNoticePolicy;')[1]
   .split('browser_.emitEventIfBrowserIsVisible ("arMixStatus", state);')[0];
 assert.match(probe,/!setupNeeded&&!recoveryNeeded/);
 assert.match(probe,/!operatorOutputMuted_/);
 assert.match(probe,/!bool\(state.getProperty\("masterMute",false\)\)/);
 assert.match(probe,/performanceRenderToken/);
 assert.match(probe,/renderPressureWindowValid/);
 assert.match(probe,/mixerAssistantNotice_\.observe\(now,observation\)/);
 assert.doesNotMatch(probe,/setMonitorEnabled|setOutputMuted|dispatch|readAudio|std::async|startTimer/);
 const native=read('src/native_mixer/NativeMixerPilotWindow.h');
 const copy=native.split('bool mixerHealthSpeech(')[1].split('bool vocalSetupCanSpeak')[0];
 assert.match(copy,/!smartIoToast\.canNarrateAudioWarning\(\)/);
 const toast=read('src/native_mixer/NativeSmartIoToast.h');
 const priority=toast.split('bool canNarrateAudioWarning()')[1].split('bool canOfferContextHelp()')[0];
 assert.match(priority,/canNarratePassive\(\)\|\|/);
 assert.match(priority,/isShowing\(\)&&!dismissed&&!languagePending/);
 assert.match(priority,/phase==Stage::standby&&browserAdOffer&&!inputOffer&&!quietMicOffer&&!soundPadOffer&&!vocalOffer/);
 const present=native.split('bool showSmartIoToast(')[1].split('dispatchFile;')[0];
 assert.match(present,/setBrowserAdFilterOffer\(false\);\s*clearMusicQuestion\(\);\s*const bool accepted=smartIoToast\.present/);
 assert.match(copy,/Stage::speech/);
 assert.doesNotMatch(copy,/dispatch|openAudioIo|showAssistant/);
});

test('Retained WASAPI arrival reopens the same approved Shared or Low Latency mode and stable endpoint',()=>{
 const arrival=main.split('void serviceRetainedDeviceArrival()')[1].split('void invalidateOfflineAutoAttempt()')[0];
 const cache=main.split('void rememberVerifiedWasapiSetup()')[1].split('bool automaticDriverLifecycleBlocked()')[0];
 const gate=engine.split('bool retainedWasapiReopenTargetAvailable(')[1].split('bool retainedWasapiCallbackMatches()')[0];
 const service=main.split('void serviceWasapiDeviceContinuity()')[1].split('void protectKnownFeedbackLoop(')[0];
 assert.match(arrival,/DirectWasapiRecoveryMode::supported\(backend\.toRawUTF8\(\)\)[\s\S]*?verifiedWasapiBackend_!=backend/);
 assert.match(cache,/verifiedWasapiSetup_=actual;\s*verifiedWasapiBackend_=backend;/);
 assert.match(gate,/DirectWasapiRecoveryMode::same\(\s*acceptedWasapiBinding_->backend\.toRawUTF8\(\),backend\.toRawUTF8\(\)\)[\s\S]*?sameDirectIdentity/);
 assert.match(service,/hasRetainedNativeSession\(\)[\s\S]*?getCurrentAudioDeviceType\(\)!=verifiedWasapiBackend_[\s\S]*?recoverSameWasapiMixer\(\)[\s\S]*?if\(verifiedWasapiBackend_!="Windows Audio"\)return;/);
});


test('standby meter readback remains separate from physical PCM and edited offline documents',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const status=lab.split('juce::var nativeBusStatus(')[1].split('std::size_t meterIndex')[0];
 assert.match(status,/const bool pcmMeterValid=!retained/);
 assert.match(status,/standbyMeterValid=retained&&standby&&[\s\S]*?standby->epoch==nativeAccepted_\.deviceEpoch&&[\s\S]*?standby->revision==nativeAccepted_\.pcmRevision&&[\s\S]*?standby->count==routing->channels.size\(\)/);
 const capture=main.split('setProperty("standbyMeterMatches",')[1].split('// Current callback')[0];
 assert.match(capture,/workspaceToken\(\)==retainedMeterWorkspace_&&[\s\S]*?revision\(\)==retainedMeterWorkspaceRevision_&&[\s\S]*?retainedOfflineRevision_/);
 const projection=read('src/native_mixer/CanonicalMixerProjection.h');
 assert.match(projection,/offline\?retainedOfflineCommitted&&[\s\S]*?standbyMeterMatches[\s\S]*?retainedGraphRevision[\s\S]*?!p\.admitted&&matchingStandby/);
});

test('temporary WASAPI preserves the prior ASIO intent and only offers it after independent PnP proof',()=>{
 const control=main.split('struct TemporaryAsioReturn')[1].split('void requestSecondaryInventory(')[0];
 const arrival=control.split('void serviceTemporaryAsioReturn()')[1].split('void selectTemporaryStandbyOutput')[0];
 const consent=control.split('void acceptReturningAsio(')[1].split('void serviceTemporaryAsioReturn()')[0];
 assert.match(control,/captureAsioReturnBinding\(\)[\s\S]*?temporaryAsioReturn_\.emplace[\s\S]*?onAction\(primaryRequest\)/);
 assert.match(control,/verifiedLiveWasapiRenderId\(\)==state\.endpointId/);
 assert.match(arrival,/result\.serial==state->serial&&result\.topology==topology&&result\.pnp==pnp/);
 assert.match(arrival,/state->scans<2[\s\S]*?std::async[\s\S]*?stillRegistered\(binding\)&&\s*armix::device::WindowsVendorAsioFirstRun::suggest/);
 assert.match(arrival,/!state->ready\|\|!state->present\|\|state->offered[\s\S]*?offerReturningAsio[\s\S]*?acceptReturningAsio\(id\)/);
 assert.doesNotMatch(arrival,/openSelectedAudioDevice|initialise\(|applyCustomAudioDevice\(/);
 assert.match(consent,/workspace!=workspaceGeneration_[\s\S]*?topology!=playbackTopologyRevision\(\)[\s\S]*?pnp!=asioReturnPnpRevision_[\s\S]*?temporaryAsioFallbackLive[\s\S]*?operatorOutputMuted_[\s\S]*?onAction/);
});
test('opt-in ASIO return verifies accepted pins before binding or rolls back instead of leaving Needs Remap',()=>{
 const apply=main.split('void applyCustomAudioDevice(')[1].split('void chooseImport(')[0];
 const transaction=read('src/NativeDeviceApplyCoordinator.h');
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 assert.match(apply,/returningAsio\)\{[\s\S]*?stillRegistered\(original\.binding\)[\s\S]*?prepared\.candidate=original\.binding\.setup[\s\S]*?prepared\.returningAsioPins\.emplace/);
 assert.match(transaction,/if\(plan\.returningAsioPins\)\{[\s\S]*?changedPins=false;[\s\S]*?matchesRollback\(candidate,"ASIO",inputs,outputs,inspectRollback\(manager\)\)/);
 assert.match(apply,/if\(!prepared\.returningAsioPins&&Apply::retainDeviceForRemap/);
 const use=host.split('smartIoToast.onUseDevice=[this]{')[1].split('smartIoToast.onManual=[this]{')[0];
 assert.match(use,/^\s*if\(asioRecoveryPanelAccept\)\{\s*auto open=std::exchange\(asioRecoveryPanelAccept,\{\}\);\s*clearAudioIoRecovery\(\);\s*open\(\);[^\n]*\n\s*return;\s*\}\s*if\(asioReturnAccept\)\{/);
 assert.match(use,/if\(asioReturnAccept\)\{\s*auto accept=std::move\(asioReturnAccept\);[\s\S]*?asioReturnApplying=id;[\s\S]*?accept\(\)/);
 const manual=host.split('smartIoToast.onManual=[this]{')[1].split('smartIoToast.onResumeOutput=')[0];
 assert.match(manual,/^\s*if\(asioRecoveryPanelAccept\)\{\s*asioRecoveryPanelAccept=\{\};[\s\S]*?requestAssistantStartupInventory\(true\);\s*return;\s*\}\s*if\(asioReturnAccept\)\{\s*clearReturningAsioOffer\(\);\s*return;/);
});

test('Assistant idle mixer copy distinguishes live render from mere connection, mute and standby',()=>{
 const part=main.split('using Copy=armix::native_mixer::NativeMixerHostSurface::MixerAudioStatus;')[1]
    .split('// Both startup and runtime prompts')[0];
 assert.match(part,/deviceApply_\.busy\(\)\|\|pendingDeviceApply_/);
 assert.match(part,/performanceRenderToken/);
 assert.match(part,/renderPressureWindowValid/);
 assert.match(part,/operatorOutputMuted_\?Copy::paused:masterMuted\?Copy::muted/);
 assert.match(part,/healthy\?Copy::working:running\?Copy::running:Copy::connected/);
 const toast=read('src/native_mixer/NativeSmartIoToast.h');
 assert.match(toast,/Perangkat audio/);
 assert.match(toast,/Mixer aktif dan bekerja dengan baik/);
 assert.match(toast,/else if\(idleDevice\)/);
});

test('a restored output hold offers verified Resume, never an automatic unmute',()=>{
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 const bubble=read('src/native_mixer/NativeSmartIoToast.h');
 const ready=main.split('bool restoredOutputHoldReady() const')[1].split('std::optional<bool> checkpointMainIntent')[0];
 assert.match(ready,/outputHoldReason_=="SAVED_MUTED"\|\|outputHoldReason_=="CHECKPOINT_RECOVERY"/);
 assert.match(ready,/directRouteAuthorized\(\)&&engine_\.hasBoundMixerRoute\(\)/);
 assert.doesNotMatch(ready,/requestAutomaticMain|setMonitorEnabled|setOutputHoldReason/);
 assert.match(main,/setProperty\("canResumeRestoredOutput",ok&&restoredOutputHoldReady\(\)\)/);
 assert.match(host,/if\(!live&&v\.getProperty\("canResumeRestoredOutput"/);
 assert.match(bubble,/useDevice\.onClick=\[this\]\{if\(phase==Stage::standby&&outputResumeOffer\)\{if\(onResumeOutput\)onResumeOutput\(\);/);
 assert.match(host,/smartIoToast\.onResumeOutput=\[this\]\{if\(onResumeAudio\)onResumeAudio\(\);\}/);
});

test('Assistant reports current output status instead of replaying an Apply snapshot',()=>{
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 const ack=host.split('void deviceApplyAck(const juce::var& v)')[1].split('using MixerAudioStatus=')[0];
 const toast=read('src/native_mixer/NativeSmartIoToast.h');
 const copy=toast.split('juce::String standbyMixerCopy() const')[1].split('void setOverlayAvailable')[0];
 assert.doesNotMatch(ack,/Stage::deviceReady|Stage::routeReady|Audio belum jalan/);
 assert.match(ack,/if\(live\)\{[\s\S]*setSmartIoPlaybackDevice\(output,MixerAudioStatus::running\)/);
 assert.match(copy,/MixerAudioStatus::connected:return local\("Audio device connected\.","Perangkat audio tersambung\."\)/);
 assert.match(copy,/MixerAudioStatus::paused/);
 const status=toast.split('void setPlaybackDeviceName(')[1].split('void setPlaybackAudioStatus')[0];
 assert.match(status,/if\(bubbleDismissed&&!deviceChanged\)return;/);
 assert.match(status,/refreshIdle\(false\)/);
});

test('Assistant supersedes only obsolete hot-plug narration, not other queued messages',()=>{
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 const bubble=read('src/native_mixer/NativeSmartIoToast.h');
 for(const name of ['narrateAudioDevice','narrateAutomaticStandby']){
  assert.match(host.split('bool '+name+'(')[1].split('\n    }')[0],/Stage::outputEvent/);
 }
 assert.match(bubble,/speechQueue\.discardIf\(\[\]\(const Speech& old\)\{return old\.stage==Stage::outputEvent;\}\)/);
 const replace=bubble.split('if(phase==stage&&!bubbleDismissed){')[1].split('return true;')[0];
 assert.match(replace,/hint=message\.detail/);
 assert.doesNotMatch(replace,/activateSpeech|prepareBubbleEntrance/);
});

test('An idle connected-only status has no bubble, while contextual actions remain available',()=>{
 const toast=read('src/native_mixer/NativeSmartIoToast.h');
 const narration=toast.split('void rebuildNarration()')[1].split('void drawNarrationSkin')[0];
 assert.match(narration,/phase==Stage::standby&&paintedAudioStatus==MixerAudioStatus::connected&&\s*!paintedPlaybackDevice.isEmpty\(\)&&!hasActions\(\)&&!choiceSelected&&hint.isEmpty\(\)/);
 assert.match(narration,/narrationBounds=\{\};\s*narrationTextBounds=\{\};\s*grip.setSurfaces\(art.toFloat\(\),\{\}\);\s*return;/);
 assert.match(toast,/close.setVisible\(!bubbleDismissed&&!narrationBounds.isEmpty\(\)\)/);
 assert.match(toast,/bubbleDismissed&&deviceChanged&&next.isNotEmpty\(\)&&status!=MixerAudioStatus::connected/);
});

test('signal recovery consumes only fresh native meters and driver receipts; protects deliberate routes',()=>{
 const stage=main.split('void serviceMixerSignalPathRecovery(')[1].split('// Executed only on JUCE message thread')[0];
 assert.match(stage,/nextSignalRecoverySample_=now\+250/);
 assert.match(stage,/callbackCompletedCount/);
 assert.match(stage,/meterGraphRevision.*graphRevision/);
 assert.match(stage,/!callbackFault&&engine_\.directRouteAuthorized\(\)&&[\s\S]*?engine_\.hasBoundMixerRoute\(\)/);
 assert.match(stage,/operatorOutputMuted_\|\|masterMuted/);
 assert.match(stage,/sourceFormat[\s\S]*?format=="NONE"/);
 assert.match(stage,/requested!=applied/);
 assert.match(stage,/mainHasFx/);
 assert.match(stage,/secondaryMainOnly/);
 assert.match(stage,/peak\(dry\)/);
 assert.match(stage,/driverPeak=static_cast<float>\(driverPeak\)/);
 assert.match(stage,/signalPathRecovery_\.observe/);
 assert.match(stage,/signalPathRecovery_\.acknowledge/);
 assert.match(stage,/Stage::outputNotArmed&&sample.callbackHealthy&&[\s\S]*?engine_\.wantsMainContinuation\(\)&&!autoMainEpoch_/);
 assert.match(stage,/deviceInputChannels",0\)\)==0&&[\s\S]*?verifiedMainPlaybackObserved\(\)&&[\s\S]*?takeOutputArmRepair\(stage\)[\s\S]*?requestAutomaticMain\(false\)/);
 assert.doesNotMatch(stage,/openSelectedAudioDevice|setMonitorEnabled|setOutputMuted|\.process\(/);
 assert.match(main,/deviceOutputChannels",0\)\)<2\|\|\(mainExpected&&physicalMainUnavailable\)/);
 assert.match(policy,/temporaryCheckpointMayAutosave[\s\S]*?cause==CheckpointMediaRescue::deviceRemap/);
 assert.match(policy,/now-since_<1800/);
});

// Browser SRC and shared tonal guides run outside individual FX processBlock.
test('primary native PCM callback suppresses denormal slowdowns across the whole graph',()=>{
  const entry=engine.split('void audioDeviceIOCallbackWithContext (')[1];
  assert.ok(entry,'primary callback source missing');
  const guard=entry.indexOf('juce::ScopedNoDenormals noDenormals;');
  const timestamp=entry.indexOf('const std::uint64_t beginUs = clockMicros();');
  const pull=entry.indexOf('pullVirtualPcmIngress(samples)');
  assert.ok(timestamp>=0&&guard>timestamp&&pull>guard,
     'guard must cover complete browser/mixer DSP and preserve measured callback budget');
});

test('driver output overrange evidence is cumulative and never changes the mix',()=>{
  const publish=engine.split('void publishDriverBufferPeaks(float left,float right) noexcept {')[1].split('struct VirtualPcmWork')[0];
  assert.match(publish,/if\(left>1\.f\|\|right>1\.f\)driverOverrangeBlocks_\.fetch_add\(1,std::memory_order_relaxed\);/);
  assert.match(engine,/std::atomic<std::uint64_t> driverOverrangeBlocks_\{0\};/);
  assert.match(engine,/"driverOverrangeBlocks"[^\n]*driverOverrangeBlocks_\.load/);
  assert.doesNotMatch(engine,/driverOverrangeBlocks_\.store\(/);
  assert.doesNotMatch(publish,/clamp|jmin|gain|clear|std::fill/);
});

test('project Save collects exact immutable per-slot state without an all-rack idle gate',()=>{
 const lab=read('src/LiveDryRoutingLab.h');
 const batch=lab.split('juce::String captureLiveSessionBatch(')[1].split('juce::String captureNativeMixerSession(')[0];
 assert.match(batch,/batch\.bind\(ep,rev,owners\.get\(\)\)/);
 assert.match(batch,/batch\.find\(key\)[\s\S]*?continue/);
 assert.match(batch,/captureProjectSnapshot\(batch\.ticket\(\),bytes\)/);
 assert.match(batch,/captureLiveSessionState\(bytes\)/);
 assert.match(batch,/if\(!captured\)\{pending=true;continue;\}/);
 assert.match(batch,/if\(pending\)return "RUNTIME_VST3_STATE_PENDING";[\s\S]*?batch\.take\(\)/);
 assert.doesNotMatch(batch,/RealtimeRenderPermit|tryCaptureState|Thread::sleep|setOutputMuted/);
 const proxy=read('src/RuntimeVst3GraphProcessor.h');
 const project=proxy.split('FreshState captureProjectSnapshot(')[1].split('// Graceful shutdown')[0];
 assert.match(project,/projectTicket_!=ticket\|\|projectGeneration_!=generation/);
 assert.match(project,/out=std::move\(projectState_\);return FreshState::ready/);
 assert.doesNotMatch(project,/getStateInformation\(|waitForThread|Thread::sleep/);
 assert.match(proxy,/if\(command==9\)[\s\S]*?projectInFlightTicket_==projectTicket_[\s\S]*?receipt\.result==Result::accepted[\s\S]*?projectState_=std::move\(receipt\.state\)/);
 const manual=main.split('void servicePendingPortableMixerSave()')[1].split('void serviceDeferredRetirementControl()')[0];
 assert.match(manual,/manualFxSnapshot_\.size\(\)>before[\s\S]*?deadline=now\+std::chrono::seconds\(12\)/);
});
test('exact project snapshot policy: persistent dirty state, independent slots, pending Vocal Delay', {skip:process.platform!=='linux'},()=>{
 const dir=mkdtempSync(join(tmpdir(),'arsonmix-project-save-'));
 try{
    const exe=join(dir,'project-snapshot');
    execFileSync(process.env.CXX||'c++',['-std=c++20','-Wall','-Wextra','-Werror','-I',fileURLToPath(new URL('../',import.meta.url)),fileURLToPath(new URL('./session_fx_capture_transaction_test.cpp',import.meta.url)),'-o',exe],{encoding:'utf8',timeout:20000});
    execFileSync(exe,[],{encoding:'utf8',timeout:2000});
 }finally{rmSync(dir,{recursive:true,force:true});}
});
