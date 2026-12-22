// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const r=p=>readFileSync(p,'utf8');
const device=r('engine/device/JuceIndependentClockDevice.h');
const engine=r('src/LiveAudioEngine.h');
const host=r('src/Main.cpp');
const coordinator=r('src/NativeDirectRestoreCoordinator.h');
const sizing=r('engine/device/ClockBridgeSizing.h');
const watchdog=r('engine/device/IndependentStreamWatchdog.h');
const ui=r('web/monitor.js');

test('independent source/render means two actual JUCE managers and distinct callback owners',()=>{
  assert.match(device,/AudioDeviceManager captureManager_, renderManager_/);
  assert.match(device,/struct Capture final : juce::AudioIODeviceCallback/);
  assert.match(device,/struct Render final : juce::AudioIODeviceCallback/);
  assert.match(device,/captureManager_\.addAudioCallback \(&captureCallback_\)/);
  assert.match(device,/renderManager_\.addAudioCallback \(&renderCallback_\)/);
  assert.match(device,/captureManager_\.removeAudioCallback \(&captureCallback_\)/);
  assert.match(device,/renderManager_\.removeAudioCallback \(&renderCallback_\)/);
  assert.match(device,/bridge_\.push \(inputs, inputChannels, samples\)/);
  assert.match(device,/bridge_\.pull \(input, 2, frames\)/);
  assert.match(device,/downstream_->audioDeviceIOCallbackWithContext/);
  assert.match(device,/capture.*getCurrentSampleRate|captureRate_ = capture->getCurrentSampleRate/);
  assert.match(device,/renderRate_ = render->getCurrentSampleRate/);
  assert.match(device,/setup\.inputChannels = capture \? saved\.inputChannels/);
  assert.match(device,/setup\.outputChannels = capture \? juce::BigInteger\(\) : saved\.outputChannels/);
  assert.match(device,/Selected microphone channel mask was not preserved/);
  assert.match(device,/Selected hardware output channel mask was not preserved/);
  assert.match(device,/ClockBridgeSizing::choose/);
  assert.match(sizing,/renderSourceFrames/);
  assert.match(sizing,/d\.minFrames = d\.renderSourceFrames/);
});
test('P0 immutable independent stream format fence blocks silent device/period/map substitutions',()=>{
  const fence=r('engine/device/IndependentStreamFormatFence.h');
  const cmake=r('CMakeLists.txt');
  assert.match(fence,/class IndependentStreamFormatFence final/);
  assert.match(fence,/bool observeCallbackChannels/);
  assert.match(fence,/lifecyclePeriod/);
  assert.match(fence,/lifecycleChannelMap/);
  assert.match(device,/formatFence_\.prepare \(formatOf \(capture, true\), formatOf \(render, false\)\)/);
  assert.match(device,/formatFence_\.observeStart/);
  assert.match(device,/formatFence_\.observeCallbackChannels/);
  assert.match(device,/formatFence_\.resetStopped\(\)/);
  assert.match(engine,/bridgeNegotiationFault/);
  assert.match(coordinator,/getProperty\("bridgeNegotiationFault","NONE"\)/);
  assert.match(cmake,/add_test\(NAME IndependentStreamNegotiatedFormatFence COMMAND ARMixIndependentFormatTests\)/);
});

test('live deployment preserves direct ASIO and bounded rollback semantics',()=>{
  assert.match(engine,/setIndependentClockEnabled \(bool wanted\)/);
  assert.match(engine,/getCurrentAudioDeviceType\(\) != "Windows Audio"/);
  assert.match(engine,/savedDirectSetup_ = original/);
  assert.match(engine,/independent_\.open/);
  assert.match(engine,/const auto restore = deviceManager_\.setAudioDeviceSetup \(original, false\)/);
  assert.match(engine,/independent_\.close\(\)/);
  assert.match(engine,/bridgeOverflowFrames/);
  assert.match(engine,/bridgeUnderflowFrames/);
  assert.match(engine,/bridgeCorrectionPpm/);
  assert.match(engine,/WASAPI_CAPTURE_DISCONTINUITIES_ONLY/);
  assert.match(coordinator,/engine\.independentClockFaulted\(\)/);
  assert.match(host,/serviceDirectRestore\(\)/);
  assert.match(coordinator,/SMART_CLOCK_RECOVERY/);
  assert.match(host,/NativeDirectRestoreCoordinator::service/);
  assert.match(coordinator,/!engine\.independentClockActive\(\)/);
  assert.match(host,/editing VST3 graph/);
  assert.match(host,/emitFxAddResult \(requestId, name, error, 0\)/);
});
test('approved mixer visuals unchanged; only native signal-check opt-in',()=>{
  assert.match(ui,/arSmartClockToggle/);
  assert.match(ui,/SMART CLOCK: INDEPENDENT \(BETA\)/);
  assert.match(ui,/action:"smartClock"/);
  assert.match(ui,/bridgeOverflowFrames/);
  assert.match(ui,/bridgeUnderflowFrames/);
});

test('silent JUCE callback watchdog routes through control timer and DIRECT failback',()=>{
  assert.match(watchdog,/silenceThresholdMs = 3000/);
  assert.match(watchdog,/captureCount != captureCount_/);
  assert.match(watchdog,/renderCount != renderCount_/);
  assert.match(device,/streamWatchdog_\.observe/);
  assert.match(engine,/pollIndependentClockHealth/);
  assert.match(coordinator,/engine\.pollIndependentClockHealth\(nowMs\)/);
  assert.match(engine,/bridgeWatchdogFault/);
  assert.match(engine,/bridgeCaptureSilentMs/);
  assert.match(engine,/bridgeRenderSilentMs/);
});

test('watchdog fault cause precedes bounded diagnostics JSON on both recovery outcomes',()=>{
  assert.match(coordinator,/const auto watchdogSummary=/);
  assert.match(coordinator,/getProperty\("bridgeWatchdogFault","NONE"\)/);
  assert.match(coordinator,/getProperty\("bridgeCaptureSilentMs",0\)/);
  assert.match(coordinator,/getProperty\("bridgeRenderSilentMs",0\)/);
  assert.equal((coordinator.match(/watchdogSummary\s*\+\s*" \| "\s*\+\s*faultStatus/g)||[]).length,2);
});

test('sustained live FIFO loss feeds bounded DIRECT recovery without audio-callback policy work',()=>{
  const gate=r('engine/device/BridgeContinuityGate.h');
  assert.match(gate,/class BridgeContinuityGate final/);
  assert.match(gate,/requiredBadWindows = 3/);
  assert.match(gate,/warmupMs = 1500/);
  assert.match(device,/continuityGate_\.observe \(nowMs/);
  assert.match(device,/pcm\.underflowFrames/);
  assert.match(device,/pcm\.primingFrames/);
  assert.match(device,/pcm\.overflowFrames/);
  assert.match(engine,/bridgeContinuityFault/);
  assert.match(engine,/bridgeContinuityLossBp/);
  assert.match(coordinator,/getProperty\("bridgeContinuityFault","NONE"\)/);
  assert.match(coordinator,/getProperty\("bridgeContinuityLossBp",0\)/);
  assert.match(coordinator,/engine\.pollIndependentClockHealth\(nowMs\)/);
});

test('dual-WASAPI opening is guarded by unique native endpoint IDs without GUI or RT work',()=>{
  const native=r('engine/device/WasapiEndpointIdentityGuard.h');
  const pure=r('engine/device/EndpointIdentityPolicy.h');
  assert.match(pure,/captureAmbiguous, renderAmbiguous/);
  assert.match(native,/EnumAudioEndpoints \(flow, DEVICE_STATE_ACTIVE/);
  assert.match(native,/EndpointIdentityPolicy::sameIdentity/);
  assert.match(engine,/WasapiEndpointIdentityGuard::resolve/);
  assert.match(device,/WasapiEndpointIdentityGuard::verify/);
  assert.match(device,/captureSetup\.inputDeviceName != selected\.inputDeviceName/);
  assert.match(device,/renderSetup\.outputDeviceName != selected\.outputDeviceName/);
  assert.match(engine,/bridgeCaptureEndpointIdHash/);
  assert.match(engine,/bridgeRenderEndpointIdHash/);
});

test('First-run ASIO requires dedicated physical proof, not just one driver name; WASAPI remains the default',()=>{
  const policy=r('engine/device/AsioStartupPolicy.h');
  const manager=r('engine/device/AsioPriorityDeviceManager.h');
  const vendor=r('engine/device/WindowsVendorAsioFirstRun.h');
  assert.match(policy,/verifiedDedicated&&captures\.size\(\)==1&&renders\.size\(\)==1/);
  assert.match(policy,/captures\.front\(\)==renders\.front\(\)&&\s*!isAggregateName\(captures\.front\(\)\)/);
  assert.match(manager,/using AsioPriorityDeviceManager = juce::AudioDeviceManager/);
  assert.doesNotMatch(manager,/types\.move|scanForDevices/);
  assert.match(vendor,/!explicitReturn&&AsioStartupPolicy::isAggregateName/);
  assert.match(vendor,/asioServerInDevicePackage\(package.inf,path\)/);
  assert.match(engine,/if\(!savedSettings&&!firstRunPlayback\)return "Choose a verified speaker or audio interface"/);
  assert.match(engine,/savedSettings, !savedRoute/);
  assert.match(engine,/Saved audio route identity changed/);
  assert.match(engine,/ASIO_DIRECT_ZERO_EXTRA_FIFO/);
  assert.match(engine,/driverLatencyProvenance/);
  assert.match(engine,/DRIVER_HINT_NOT_MEASURED_ROUND_TRIP/);
});

test('saved ASIO startup failure keeps the host callback registered for manual AUDIO SETUP recovery',()=>{
  const registration=engine.indexOf('deviceManager_.addAudioCallback (this);');
  // Product default requests stereo IN 1+2; saved explicit masks remain authoritative.
  const initialise=engine.indexOf('auto error = deviceManager_.initialise (firstRunPlayback ? 0 : 2, 2, savedSettings, !savedRoute);');
  assert.ok(registration>=0 && registration<initialise);
  // Cold-start retry must not register the same callback twice.
  const guard=engine.indexOf('if(!attached_) {');
  const saved=engine.indexOf('const bool savedRoute',registration);
  assert.ok(guard>=0&&guard<registration&&registration<saved&&saved<initialise);
  // Recovery-only start registers once, then returns BEFORE any device
  // initialisation/preflight. The return must never remove the callback.
  const defer=engine.indexOf('if(deferPhysicalOpen)return',registration);
  assert.ok(registration<defer&&defer<saved);
  assert.match(engine.slice(guard,defer),/if\(!attached_\)\s*\{\s*deviceManager_\.addAudioCallback \(this\);\s*attached_ = true;\s*\}/);
  assert.match(engine.slice(defer,saved),/^if\(deferPhysicalOpen\)return "[^"]+";/);
  assert.ok(defer<engine.indexOf('if(firstRunPlayback)',defer));
  assert.doesNotMatch(engine.slice(guard,saved),/removeAudioCallback|deviceManager_\.initialise|deviceManager_\.closeAudioDevice/);
  const failure=engine.indexOf('if (error.isNotEmpty()) {',initialise);
  const success=engine.indexOf('startupAsioRetryIdentity_.reset();',failure);
  assert.ok(failure>initialise&&success>failure);
  const failurePath=engine.slice(failure,success);
  assert.match(failurePath,/if\(savedAsioPreflight\)\s*\{\s*startupAsioRetryIdentity_=\*savedAsioPreflight;\s*deviceManager_\.closeAudioDevice\(\);\s*\}\s*return error;/);
  assert.doesNotMatch(failurePath,/removeAudioCallback|\bdetach\s*\(/);
  // The legacy JUCE selector was replaced by the approved Audio I/O WebView.
  const setup=host.slice(host.indexOf('else if (action == "audioSetup")'),host.indexOf('else if (action == "diagnosticRoute")'));
  assert.match(setup,/emitDeviceInventory\(false\)/);
  assert.match(setup,/emitEventIfBrowserIsVisible\("arMixOpenAudioIO"/);
  assert.match(host,/else if \(action == "audioDeviceApply"\)\s*\{\s*applyCustomAudioDevice\(args\);/);
  assert.match(host,/\[this\] \{engine_\.beginManualAudioSetup\(\);\}/);
  const apply=host.slice(host.indexOf('void applyCustomAudioDevice('),host.indexOf('// A Windows native Explorer picker'));
  assert.match(apply,/finishAudioSetupAndRecoverMixer\(mode,false,\s*stageLive\?DeferredLiveApply\(finishLiveApply\):DeferredLiveApply\{\},\s*&liveApplyDeferred,true,true\)/);
  const workerDone=apply.split('const auto finishLiveApply=')[1].split('bool liveApplyDeferred=')[0];
  assert.match(workerDone,/Apply::Outcome::deviceReadyUnbound/);
  assert.doesNotMatch(workerDone,/rollbackVerified|openSelectedAudioDevice/);
});

test('P0 ASIO live direct route fence blocks hotplug substitution before DSP',()=>{
  const fence=r('engine/device/DirectRouteFence.h');
  assert.match(fence,/class DirectRouteFence final/);
  assert.match(fence,/void suspend\(\) noexcept/);
  assert.match(fence,/bool observeStart/);
  assert.match(fence,/bool resumeExpected/);
  assert.match(engine,/directFence_\.observeStart/);
  assert.match(engine,/directFence_\.permitted\(\)/);
  assert.match(engine,/directSuppressedFrames_\.fetch_add/);
  assert.match(engine,/directRouteProtection/);
  assert.match(host,/engine_\.beginManualAudioSetup\(\)/);
  assert.match(host,/engine_\.finishManualAudioSetup\(bindingMode\)/);
  assert.match(host,/engine_\.directRouteAuthorized\(\)/);
});

test('unexpected ASIO/WASAPI switch notifies user once from control thread',()=>{
  assert.match(engine,/unexpectedDirectRoute\(\) const noexcept/);
  const notice=host.split('const bool blocked = engine_.unexpectedDirectRoute()')[1]
    .split('serviceDirectRestore();')[0];
  assert.match(notice,/if \(blocked && !unexpectedRouteNoticeSent_\)[\s\S]*?unexpectedRouteNoticeSent_ = true;[\s\S]*?DIRECT_ROUTE_BLOCKED/);
  // A disconnected endpoint pauses physical output, not editing. Do not
  // tell the operator to open setup if the selected device can return.
  assert.match(notice,/emitNotice \("Audio output is waiting for the selected device\. Mixer and FX settings are retained offline\.", true\)/);
  assert.match(notice,/if \(!blocked\) unexpectedRouteNoticeSent_ = false;/);
});

test('P1: dry-through live microphone is NEVER exempted from DIRECT route fencing',()=>{
  const callback=engine.slice(engine.indexOf('void audioDeviceIOCallbackWithContext ('));
  const begin=callback.indexOf('const auto activeDiagnosticRoute =');
  const end=callback.indexOf('// R0B B3: production NORMAL audio');
  assert.ok(begin>=0 && end>begin);
  // Bound this test to the DIRECT fence. The separate B3 gate below only
  // controls unpatched NORMAL audio; it must not alter diagnostic exemptions.
  const gate=callback.slice(begin,end);
  assert.match(gate,/activeDiagnosticRoute != armix::diagnostics::Route::outputOnlyTone/);
  assert.match(gate,/activeDiagnosticRoute != armix::diagnostics::Route::captureOnly/);
  assert.doesNotMatch(gate,/activeDiagnosticRoute == armix::diagnostics::Route::normal/);
  assert.match(gate,/directFence_\.permitted\(\)/);
  assert.match(gate,/FloatVectorOperations::clear/);
  assert.match(host,/diagnosticRoute != armix::diagnostics::Route::outputOnlyTone/);
  assert.match(host,/diagnosticRoute != armix::diagnostics::Route::captureOnly/);
});
