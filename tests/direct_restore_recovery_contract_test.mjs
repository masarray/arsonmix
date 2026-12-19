// SPDX-License-Identifier: AGPL-3.0-only
// Glue contracts complement Release-active CTest for the pure recovery policy.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(p,'utf8');
const main=read('src/Main.cpp');
const engine=read('src/LiveAudioEngine.h');
const gate=read('engine/device/DirectRestoreBackoff.h');
const coordinator=read('src/NativeDirectRestoreCoordinator.h');
const cmake=read('CMakeLists.txt');
const workflow=read('.github/workflows/p1-windows.yml');

test('actual device recoveries occur on message thread, not inside audio callback',()=>{
  const timer=main.indexOf('void timerCallback() override');
  const runner=main.indexOf('void serviceDirectRestore()');
  assert.ok(timer>=0 && runner>0);
  // Extract the actual initial control-timer phase rather than relying on
  // a brittle 420-character prefix: safe notification / fault reporting may
  // precede recovery without moving a device restart to the audio thread.
  const graphAck=main.indexOf('if (engine_.finalizeGraphSwitch())', timer);
  assert.ok(graphAck>timer);
  assert.match(main.slice(timer,graphAck),/serviceDirectRestore\(\)/);
  assert.match(main.slice(runner,main.indexOf('void emitNotice',runner)),
    /NativeDirectRestoreCoordinator::service/);
  assert.match(main.slice(runner,main.indexOf('void emitNotice',runner)),/engine_\.setIndependentClockEnabled\(false\)/);
  assert.match(coordinator,/const auto attempted=restore\(\);[\s\S]*?if\(!attempted\)return;/);
  assert.match(coordinator,/engine\.independentClockFaulted\(\)/);
  assert.doesNotMatch(coordinator,/audioDeviceIOCallbackWithContext/);
  assert.match(engine,/hasPendingDirectRestore\(\) const noexcept/);
  assert.match(engine,/verifyRestoredDirectDevice \(\*savedDirectSetup_\)/);
  assert.match(engine,/verifyRestoredDirectDevice \(original\)/);
  assert.match(engine,/current\.inputDeviceName == expected\.inputDeviceName/);
  assert.match(engine,/current\.outputDeviceName == expected\.outputDeviceName/);
  assert.match(engine,/getActiveInputChannels\(\)\.isZero\(\)/);
  assert.match(engine,/getActiveOutputChannels\(\)\.isZero\(\)/);
  assert.match(gate,/class DirectRestoreBackoff final/);
  assert.match(gate,/static constexpr unsigned maxAttempts/);
  assert.match(gate,/generation == generation_/);
  assert.match(gate,/State::exhausted/);
});
test('output-only SAME-device WASAPI recovery never invents or requires microphone pins',()=>{
  const begin=engine.indexOf('bool verifyRestoredDirectDevice (');
  const end=engine.indexOf('void detach()',begin);
  assert.ok(begin>0&&end>begin);
  const restore=engine.slice(begin,end);
  assert.ok(restore.includes('active->getActiveOutputChannels().countNumberOfSetBits()<2'));
  assert.ok(!restore.includes('active->getActiveInputChannels().isZero()'),
    'zero actual capture pins must not make a valid output-only mixer unrecoverable');
  assert.ok(restore.includes('current.inputDeviceName == expected.inputDeviceName'));
  assert.ok(restore.includes('current.outputDeviceName == expected.outputDeviceName'));
  assert.match(engine,/resumeVerifiedDirectRoute\(\)/);
  const bind=main.slice(main.indexOf('bool finishAudioSetupAndRecoverMixer('),
    main.indexOf('std::uint64_t asioRecoveryEpoch_'));
  assert.match(bind,/if\(!engine_\.directRouteAuthorized\(\)\)\s*\{\s*engine_\.setOutputMuted\(true\);\s*mixerSessionError_="No verified stereo playback device; audio remains gated";[\s\S]*?return false;/);
  assert.match(main,/arMixOpenAudioIO/);
});
test('restore retry is bounded and disabled on success, explicit direct and setup paths',()=>{
  assert.match(coordinator,/gate\.failed\(snapshot\.generation,nowMs\)/);
  assert.match(coordinator,/gate\.recovered\(snapshot\.generation\)/);
  assert.match(main,/directRestore_\.cancel\(\)/);
  assert.match(coordinator,/engine\.independentClockActive\(\)/);
  assert.match(coordinator,/engine\.hasPendingDirectRestore\(\)/);
  assert.match(coordinator,/directRestoreAttempts/);
  assert.match(coordinator,/directRestoreNextMs/);
  assert.match(coordinator,/directRestoreError/);
  assert.match(coordinator,/DIRECT_RESTORE_BEGIN/);
  assert.match(coordinator,/SMART_CLOCK_RECOVERY/);
  assert.match(coordinator,/bridgeCaptureSilentMs/);
  assert.match(coordinator,/bridgeWatchdogFault/);
  assert.match(main,/annotateRecovery \(status\)/);
  assert.match(main,/annotateRecovery \(state\)/);
  assert.match(cmake,/add_test\(NAME BoundedDirectDeviceRecovery COMMAND ARMixRecoveryTests\)/);
  assert.match(cmake,/add_test\(NAME NativeDirectRestoreBoundedRetryAndFaultEvidence/);
  assert.match(main,/NativeDirectRestoreCoordinator::annotate/);
  assert.match(workflow,/direct_restore_recovery_contract_test.mjs/);
});
test('verified native FAT package preserves actual beta live-bridge provenance, not older offline-only claim',()=>{
  const fatGuide=read('docs/HARDWARE_FAT_GUI10_ENGINE_P012_20261027.md');
  const packaging=read('scripts/package_native_windows.ps1');
  // Authoritative backend facts live in C++ + a versioned FAT protocol, not
  // inside a brittle PowerShell free-text Out-File string.
  assert.match(engine,/JuceIndependentClockDevice independent_/);
  assert.match(fatGuide,/Do not enable beta independent clocks/);
  assert.match(fatGuide,/ASRC_INPUT_UNDERFLOW_FRAMES/);
  assert.ok(packaging.includes('HARDWARE_FAT_GUIDE.md'));
  assert.match(packaging,/SOFTWARE_VERIFIED_PREVIEW_CANDIDATE/);
  assert.doesNotMatch(packaging,/An offline adaptive dual-clock FIR bridge is tested in CI but NOT connected/);
});

test('healthy independent sessions never arm restoration; setup can replace missing devices',()=>{
  assert.match(coordinator,/!engine\.independentClockActive\(\) &&/);
  assert.match(coordinator,/engine\.hasPendingDirectRestore\(\)/);
  assert.doesNotMatch(coordinator,/setIndependentClockEnabled\(true\)/);
  assert.match(engine,/bool abandonPendingDirectRestoreForSetup\(\)/);
  assert.match(engine,/deviceManager_\.addAudioCallback \(this\)/);
  assert.match(main,/DIRECT_RESTORE_ABANDON/);
  // A selected JUCE device pointer can survive while its driver is CLOSED.
  // Persist only once a physical, authorized native device is actually open.
  const persistence=main.split('void persistApprovedAudioSettings(bool shutdown)')[1]
      .split('void timerCallback()')[0];
  assert.ok(persistence, 'device-profile persistence path must exist');
  assert.match(persistence, /activeDevice=engine_\.devices\(\)\.getCurrentAudioDevice\(\)/);
  assert.match(persistence, /engine_\.directRouteAuthorized\(\)/);
  assert.match(persistence, /!engine_\.hasRetainedUnboundMixer\(\)/);
  assert.match(persistence, /activeDevice != nullptr && activeDevice->isOpen\(\)/);
  assert.ok(persistence.indexOf('deviceSettingsDirty_ = false') >
            persistence.indexOf('activeDevice->isOpen()'),
    'pending user binding must survive a temporary closed driver');
  assert.match(main,/Choose a replacement in AUDIO SETUP/);
});

test('ASIO/WASAPI DIRECT authorizes the exact active input/output channel map',()=>{
  const fence=read('engine/device/DirectRouteFence.h');
  // Bind BOTH untruncated JUCE BigInteger masks at startup, manual selection,
  // and verified DIRECT restore, rather than only the friendly device name.
  // INT-1B reads the same two untruncated masks once more on CONTROL
  // for evidence-only status. Retain ALL three exact direct-fence checks
  // below: telemetry is not authorization to arm a different device.
  assert.equal(engine.split('getActiveInputChannels().toString (16)').length-1,4);
  assert.equal(engine.split('getActiveOutputChannels().toString (16)').length-1,4);
  assert.match(engine, /setProperty \("activeInputMaskHex"/);
  assert.match(engine, /setProperty \("activeOutputMaskHex"/);
  for (const operation of ['approve','resumeExpected','observeStart']) {
    // Match the verified native device/mask inputs independently of cosmetic
    // line wrapping introduced by the ASIO control-plane identity guard.
    const call = new RegExp('directFence_\\.' + operation +
      '\\s*\\(\\s*backend\\.toRawUTF8\\(\\),\\s*name\\.toRawUTF8\\(\\),');
    assert.match(engine, call);
  }
  assert.ok(engine.includes('EXACT_ACTIVE_INPUT_AND_OUTPUT_CHANNEL_BITMASKS'));
  assert.ok(fence.includes('UNEXPECTED_DIRECT_BACKEND_DEVICE_OR_CHANNEL_MASK'));
  // A real output-only playback session has the canonical zero input mask.
  // The exact device fingerprint must still reject absent physical outputs.
  assert.ok(fence.includes('!validMask(inputMask,true)'));
  assert.ok(fence.includes('!validMask(outputMask,false)'));
  const callback=engine.slice(engine.indexOf('void audioDeviceIOCallbackWithContext'));
  const fenceBranch = callback.match(
    /if\s*\(\s*!independent_\.active\(\)[^{}]*&&\s*!directFence_\.permitted\(\)\s*\)\s*\{([\s\S]*?)\n\s*\}/);
  const handoff = callback.indexOf('handoff_.beginCycle(');
  assert.ok(fenceBranch && handoff >= 0 && fenceBranch.index < handoff,
    'DIRECT render authorization must precede graph adoption');
  assert.match(fenceBranch[1], /FloatVectorOperations::clear\s*\(outputs\[c\],\s*samples\)/);
  assert.match(fenceBranch[1], /return;\s*$/);
  assert.ok(!callback.includes('fingerprint(') && !callback.includes('toString (16)'));
  assert.ok(cmake.includes('P0AsioLiveDirectRouteFence'));
});

test('offline recovery editor guard compiles with ImmerSIB feature disabled',()=>{
  const start=main.indexOf('void serviceRetainedOfflineRecovery()');
  const end=main.indexOf('const auto now=monotonicMilliseconds()',start);
  assert.ok(start>=0 && end>start);
  const guard=main.slice(start,end);
  assert.match(guard,/if\(editorWindow_&&editorWindow_->isVisible\(\)\)return;/);
  const feature=/#if defined\(ARMIX_IMMERSIB_RELEASE_CANDIDATE\) && ARMIX_IMMERSIB_RELEASE_CANDIDATE\s*if\(immersibEditorWindow_&&immersibEditorWindow_->isVisible\(\)\)return;\s*#endif/;
  assert.match(guard,feature);
  assert.doesNotMatch(guard.replace(feature,''),/immersibEditorWindow_/);
});

// The automatic detached workspace transition must precede operator FX edits,
// but cannot grant hardware admission or run arbitrary vendor code unattended.
test('retained workspace capture is bounded and independent of FX navigation',()=>{
  const start=main.indexOf('void serviceDetachedMixerWorkspace()');
  const end=main.indexOf('    // Once the logical',start);
  assert.ok(start>=0&&end>start);
  const service=main.slice(start,end);
  assert.match(service,/engine_\.hasRetainedNativeSession\(\)/);
  assert.match(service,/offlineCaptureAttemptEpoch_==epoch && offlineCaptureAttemptOwner_==owner/);
  assert.match(service,/retainedFxSafeForAutomaticCapture\(\)/);
  assert.match(engine,/allAcceptedOwnedFx\([\s\S]*?findNativeBuiltInFx[\s\S]*?dynamic_cast<armix::vst::RuntimeVst3GraphProcessor\*>/);
  assert.match(service,/startRetainedWorkspaceCapture\(epoch,revision,\{\}\)/);
  // Only the known native playback observers may sit between continuity and capture.
  assert.match(main,/serviceWasapiDeviceContinuity\(\);\s*(?:#if defined\(ARMIX_NATIVE_MIXER_PRIMARY\)\s*serviceFirstPlaybackToast\(\);\s*(?:#if defined\(_WIN32\)\s*serviceAssistantPlaybackInventory\(\);\s*#endif\s*)?#endif\s*)?serviceDetachedMixerWorkspace\(\);/);
  const capture=main.slice(main.indexOf('void serviceRetainedFxCapture()'),main.indexOf('void openRetainedFxOffline('));
  assert.ok(capture.indexOf('pending.startedMs>=8000')<capture.indexOf('deviceApply_.tryBegin('));
  assert.match(capture,/scheduleRetainedFxCaptureStep\(25\)/);
  const join=main.slice(main.indexOf('void openRetainedFxOffline('),start);
  assert.match(join,/pending.requestId.isVoid\(\) && pending.epoch==epoch/);
  assert.match(join,/engine_\.setOutputMuted\(true\);\s*engine_\.disarmSecondaryOutput\(\);/);
  assert.match(join,/engine_\.retainedCaptureAllowed\(\)/);
  assert.doesNotMatch(join,/requestAutomaticMain|setOutputMuted\(false\)/);
});

test('retained workspace authority is published only after durable HEAD commit',()=>{
  const capture=main.slice(main.indexOf('void serviceRetainedFxCapture()'),main.indexOf('void openRetainedFxOffline('));
  assert.match(capture,/pending.committing=true/);
  assert.match(capture,/logicalMixer_\.open\(std::move\(doc\),std::move\(pending.capture.states\)/);
  assert.doesNotMatch(capture,/logicalMixer_\.restoreCheckpoint/);
  const finish=capture.slice(capture.indexOf('void finishRetainedWorkspaceCapture'));
  assert.match(finish,/if\(error.isEmpty\(\)\)\s*\{\s*retainedOfflineFxActive_=true/);
  assert.ok(finish.indexOf('pendingRetainedFxCapture_.reset()')<finish.indexOf('emitRetainedFxOfflineAck('));
  assert.match(main,/pendingRetainedFxCapture_ && !pendingRetainedFxCapture_->committing/);
  assert.match(main,/finishForShutdown\(logicalVendorEditor_\.has_value\(\) \|\|/);
});

test('a held primary render defers even device and FX diagnostic readback',()=>{
  assert.ok(coordinator.indexOf('!canAttempt()')<coordinator.indexOf('engine.status()'));
  assert.ok(coordinator.indexOf('engine.status()')<coordinator.indexOf('const auto attempted=restore()'));
  const service=main.slice(main.indexOf('void serviceDirectRestore()'),main.indexOf('void emitNotice',main.indexOf('void serviceDirectRestore()')));
  assert.match(service,/return !automaticDriverLifecycleBlocked\(\)&&!engine_\.directCallbackInFlight\(\)/);
});

 test('isolated offline recovery stages workers before publication and retains newest workspace authority',()=>{
  const service=main.slice(main.indexOf('void serviceRetainedOfflineRecovery()'),main.indexOf('void serviceAsioMixerRestart()'));
  assert.match(service,/vendor&&\(!LiveAudioEngine::runtimeVst3IsolationRequired\(\)\|\|vendorSafeRecoveryActive\(\)\)/);
  assert.ok(service.indexOf('Binding::apply(preflight')<service.indexOf('mixerSessionWorker_.rackArchive('));
  assert.match(service,/job->batch.stage\(job->doc,job->states/);
  assert.match(service,/currentWorkspace.workspaceToken\(\)!=token\|\|currentWorkspace.revision\(\)!=revision/);
  assert.match(service,/safe->offlineAutoAttemptWorkspace_!=token/);
  assert.match(service,/safe->retainedOfflineLastActivityMs_!=activity/);
  assert.match(service,/stamp!=live.sessionCheckpointStamp\(\)/);
  assert.match(service,/live.directCallbackCount\(\)!=callbacks/);
  assert.match(service,/now-safe->offlineReturnProgressMs_<=500/);
  assert.match(service,/!Binding::sameBinding\(binding,current.live\)/);
  assert.ok(service.indexOf('job->batch.take(insert,state,out)')<service.indexOf('safe->restoreDeviceMixerSession(std::move(job->doc)'));
  assert.ok(service.indexOf('safe->restoreDeviceMixerSession(std::move(job->doc)')<service.indexOf('safe->finishOfflineMixerRebind(failure,id,resume)'));
  const finish=main.slice(main.indexOf('bool finishOfflineMixerRebind('),main.indexOf('bool finishAudioSetupAndRecoverMixer('));
  assert.ok(finish.indexOf('return false;')<finish.indexOf('retainedOfflineFxActive_=false'));
  assert.match(finish,/if\(resume && !operatorOutputMuted_\)requestAutomaticMain\(false\)/);
 });

test('fixed quantum isolated owners are never reused at incompatible device period',()=>{
  const lab=read('src/LiveDryRoutingLab.h');
  assert.match(lab,/proxy&&!proxy->preparedQuantumMatches\(frames\)/);
  assert.equal([...lab.matchAll(/if\(!acceptsRetainedRuntimeQuantum\(deviceFrames\)\)return false;/g)].length,2);
  assert.match(lab,/isolated->captureDetachedState\(bytes\)/);
  const proxy=read('src/RuntimeVst3GraphProcessor.h');
  const detached=proxy.split('FreshState captureDetachedState(')[1].split('bool needsReprepare()')[0];
  assert.match(detached,/const auto status=prepareDetachedStateCapture\(\)/);
  assert.match(detached,/if\(pending_\)discardLatencyCandidate\(\)/);
  assert.match(detached,/latencyFromCheckpoint_\|\|!active_->ready\(\)/);
  assert.match(main,/if\(!engine_\.retainedFxSafeForAutomaticCapture\(\)\)return;/);
});

test('explicit detached Apply defers its terminal receipt until the same isolated publication',()=>{
  const apply=main.slice(main.indexOf('void applyCustomAudioDevice('),main.indexOf('// A Windows native Explorer picker'));
  assert.match(apply,/mode!=MixerBindingMode::exact&&!previousMixerBound&&retainedOfflineFxActive_/);
  assert.match(apply,/startOfflineRuntimeRestore\(mode,false,/);
  assert.match(apply,/if\(restored\)\{[\s\S]*?send\(true,engine_\.isMonitorEnabled\(\)\?/);
  assert.match(apply,/if\(error.isEmpty\(\)\)return \{\{\},false,false,true\}/);
  const deferred=apply.slice(apply.indexOf('case Apply::Outcome::deferred:'),apply.indexOf('case Apply::Outcome::accepted:'));
  assert.doesNotMatch(deferred,/send\(|requestAutomaticMain\(|deviceSettingsDirty_/);
  const stage=main.slice(main.indexOf('juce::String startOfflineRuntimeRestore('),main.indexOf('void serviceAsioMixerRestart()'));
  assert.match(stage,/if\(!automatic\)finish\(false,"Offline mixer changed during preparation"\)/);
  assert.match(stage,/finish\(restored,failure\)/);
  assert.match(stage,/safe->operatorOutputMuted_!=operatorMuted/);
  assert.ok(stage.indexOf('if(failure.isEmpty()&&!applying)')<stage.indexOf('!live.verifiedRetainedWasapiReturn(true)'));
  assert.match(apply,/send\(false,"RECOVERY_REQUIRED",failure,false,false\)/);
  assert.match(engine,/samePinLayout\(\*current\) &&\s*\(allowFormatChange\|\|acceptedWasapiBinding_->rate==current->rate\)/);
});

test('isolated restore uses exact physical period, never rounded graph capacity',()=>{
  assert.equal([...main.matchAll(/const auto frames=inspection\.live\.frames;/g)].length,2);
  assert.match(main,/const auto frames=binding\.frames;/);
  assert.doesNotMatch(main,/juce::jmax\(32,(?:inspection|current)\.live\.frames\)/);
  assert.match(engine,/document.request.maxFrames=juce::jmax\(32,inspected.live.frames\)/);
  assert.match(engine,/!proxy->preparedQuantumMatches\(inspected.live.frames\)/);
  assert.match(engine,/!proxy->preparedQuantumMatches\(frames\)/);
  assert.match(engine,/device->getCurrentBufferSizeSamples\(\)!=prepared.frames/);
});

test('transient isolated quantum interruption replaces only the worker and never replays wet data',()=>{
  const proxy=read('src/RuntimeVst3GraphProcessor.h');
  const host=read('engine/core/RuntimeFxMailbox.h');
  assert.match(host,/bool interruptTimeline\(\) noexcept[\s\S]*?historyValid_=false;[\s\S]*?fault_.store\(Fault::interruptedQuantum/);
  // In-range partitions remain on the same worker. Oversized periods
  // revoke both the accumulated input and any queued old wet output.
  assert.match(proxy,/if\(count>frames_\|\|\(!variable_&&count!=frames_\)\)\{[\s\S]*?quantumMismatch_.exchange\(true[\s\S]*?variable_->reset\(\)[\s\S]*?host_.interruptTimeline\(\)/);
  assert.match(proxy,/variable_->render\(left,right,static_cast<std::uint32_t>\(count\)/);
  assert.match(proxy,/QuantumAdapter::preparedLatency\(static_cast<std::uint32_t>\(frames_\),vendorLatency_\)/);
  assert.match(host,/vendor<=Host::maxTotalLatency-2\*quantum\?2\*quantum\+vendor:0/);
  assert.match(proxy,/if\(active_->running\(\)\|\|quantumMismatch_.load\(std::memory_order_acquire\)\|\|/);
  assert.match(proxy,/quantumMismatch_.store\(false,std::memory_order_release\)/);
});

// Recovery bytes must never be confused with a live Apply/Save snapshot.
test('terminal isolated FX fault permits a review-required detached workspace only',()=>{
  const lab=read('src/LiveDryRoutingLab.h');
  const capture=main.slice(main.indexOf('void serviceRetainedFxCapture()'),main.indexOf('void openRetainedFxOffline('));
  assert.match(capture,/!pending\.capture\.usedRecoveryCheckpoint/);
  assert.match(capture,/retainedOfflineRecoveryReviewRequired_=pending\.capture\.usedRecoveryCheckpoint/);
  assert.match(capture,/cancelSecondaryContinuity\(\)/);
  const start=main.slice(main.indexOf('juce::String startRetainedWorkspaceCapture('),main.indexOf('void serviceDetachedMixerWorkspace()'));
  assert.match(start,/pending\.capture\.allowRecoveryCheckpoint=true/);
  const apply=main.slice(main.indexOf('juce::String beginLiveApplyCapture('),main.indexOf('bool finishAudioSetupAndRecoverMixer('));
  assert.doesNotMatch(apply,/allowRecoveryCheckpoint/);
  const service=main.slice(main.indexOf('void serviceRetainedOfflineRecovery()'),main.indexOf('void serviceAsioMixerRestart()'));
  assert.match(service,/retainedOfflineRecoveryReviewRequired_/);
  assert.match(lab,/!c\.allowRecoveryCheckpoint\|\|\s*\(!isolated->copyDetachedRecoveryCheckpoint\(bytes\)&&!recover\(\)\)/);
  const recovery=lab.slice(lab.indexOf('const auto recover=[&]'),lab.indexOf('using Fresh=armix::vst::RuntimeVst3GraphProcessor::FreshState',lab.indexOf('const auto recover=[&]')));
  assert.match(recovery,/!c\.allowRecoveryCheckpoint\|\|!c\.recoveryCheckpoint/);
  assert.match(recovery,/c\.usedRecoveryCheckpoint=true/);
});
