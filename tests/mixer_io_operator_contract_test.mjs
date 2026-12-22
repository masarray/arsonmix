// G1/G2: reject UI-only hardware claims and controller duplication.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
import deviceVM from '../web/approved-device-view-model.js';
import stripVM from '../web/approved-channel-strip-view-model.js';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const gui=read('web/mixer-io.js'),monitor=read('web/monitor.js');
const main=read('src/Main.cpp'),cmake=read('CMakeLists.txt'),html=read('web/index.html');
test('single native controller stages MONO/STEREO through muted APPLY + revision ACK',()=>{
  assert.match(gui,/__arMixStageChannelInput/);
  assert.match(gui,/__arMixApplyAndActivate/);
  assert.match(monitor,/patchPreflight\(\)/);
  assert.match(monitor,/window\.__arMixApplyMixerDraft/);
  assert.match(monitor,/routingDryApply/);
  assert.match(monitor,/arMixRoutingLabAck/);
  assert.match(monitor,/draftEpoch!==epoch/);
  assert.match(monitor,/const active=new Set\(patchPorts\(\)/);
  assert.match(monitor,/if\(state\.monitor\)/);
});
test('FX rack stays mounted, mixer bank only changes presentation',()=>{
  assert.match(gui,/\.insertAdjacentElement\('afterend',bank\)/);
  assert.match(gui,/mixer\.dataset\.ioMode=mode/);
  assert.doesNotMatch(gui,/new AudioContext|AudioWorklet|createPluginInstance|processBlock/);
  assert.match(read('web/mixer-io.css'),/\.rack\{display:none!important\}/);
});
test('MS3A MAIN physical output patch stages through existing muted native route ACK; AUX is internal',()=>{
  assert.match(gui,/s\.outputPorts/);
  assert.match(gui,/__arMixStageMainOutputs/);
  assert.match(gui,/\.arIOMainOutput/);
  assert.match(gui,/Only native-ACKed MAIN\/MONITOR pairs can carry sound/);
  assert.match(gui,/internal stereo FX returns/);
  assert.match(monitor,/window\.__arMixStageMainOutputs/);
  assert.match(monitor,/mainOutputs:draftMainOutputs/);
  assert.match(monitor,/routingDryApply/);
  assert.doesNotMatch(gui,/audioSelectDevice|setCurrentAudioDeviceType/);
});
test('native device inventory remains available; retired I/O workbench is NOT the shipped UI',()=>{
  assert.match(main,/action == "audioDeviceInventory"/);
  assert.match(main,/getAvailableDeviceTypes\(\)/);
  assert.match(main,/arMixAudioDeviceInventory/);
  for(const f of ['mixer-io.js','mixer-io.css']){
    assert.ok(html.includes(f));
    assert.equal(cmake.includes('web/'+f),false,'legacy GUI must not be embedded');
    assert.equal(main.includes('"/'+f+'"'),false,'legacy UI must not be served');
  }
});

test('G3 inline AUX sends mutate only one native routing draft with bounded PRE/POST semantics',()=>{
  assert.match(gui,/__arMixStageAuxSendEdit/);
  assert.match(gui,/__arMixStageAuxReturnEdit/);
  assert.match(gui,/data-send-focus/);
  assert.match(gui,/data-send-gain/);
  assert.match(gui,/data-send-pan/);
  assert.match(gui,/data-send-enable/);
  assert.match(gui,/data-send-apply/);
  assert.match(gui,/data-send-revert/);
  assert.match(monitor,/window\.__arMixStageAuxSendEdit=/);
  assert.match(monitor,/window\.__arMixStageAuxReturnEdit=/);
  assert.match(monitor,/window\.__arMixRevertMixerDraft=/);
  assert.match(monitor,/if\(draftSends\.length>=32\)/);
  assert.match(monitor,/original\.gain=0|item\.gain=0/);
  assert.match(monitor,/drawAuxSendMatrix\(\);drawSends\(\)/);
  assert.match(monitor,/window\.dispatchEvent\(new Event\("arMixRoutingDraftChanged"\)\)/);
  assert.match(monitor,/if\(patchPending\)return/);
  assert.match(monitor,/if\(state\.monitor\)/);
  assert.match(monitor,/api\.emitEvent\("arMixAction",\{action:"routingDryApply"/);
  assert.doesNotMatch(gui,/createPluginInstance|AudioContext|AudioWorklet|processBlock/);
});
test('G3 is computed from authoritative PRE/POST native renderer, not a visual-only mixer',()=>{
  const native=read('tests/dedicated_aux_bus_test.cpp');
  assert.match(native,/SendTap::preFader/);
  assert.match(native,/SendTap::postFader/);
  assert.match(native,/Zero source fader: PRE-FADER send stays audible/);
  assert.match(native,/duplicateSend/);
  assert.match(native,/invalidCount/);
  const css=read('web/mixer-io.css');
  assert.match(css,/\.arSendEditor\[hidden\]/);
  assert.match(css,/max-height:calc\(100dvh - 16px\)/);
  assert.doesNotMatch(css,/backdrop-filter\s*:|filter\s*:\s*blur/);
});

test('M1 AUX MASTER and selected-channel workflow share one native graph and ACK',()=>{
  const native=read('engine/core/PreparedMixerBlock.h');
  const graph=read('engine/core/LiveChannelFxGraph.h');
  const lab=read('src/LiveDryRoutingLab.h');
  const engine=read('src/LiveAudioEngine.h');
  const css=read('web/mixer-io.css');
  assert.match(native,/bool setAuxBusGain\(int bus,float gain\)/);
  assert.match(native,/auxBusTarget_\[b\]\.load\(std::memory_order_acquire\)/);
  assert.match(graph,/block_->setAuxBusGain\(bus,gain\)/);
  assert.match(lab,/publisher_\.updateActiveControl\(expectedEpoch,expectedRevision/);
  assert.match(engine,/setDryRoutingLabAuxBusGain/);
  assert.match(main,/routingAuxBusGain/);
  assert.match(monitor,/arMixAuxBusGainAck/);
  assert.match(gui,/__arMixSetLiveAuxMasterGain/);
  assert.match(gui,/arChannelSignalFlow/);
  assert.match(gui,/refreshFocus\(s\)/);
  assert.match(gui,/data-focus-step="source"/);
  assert.match(gui,/data-focus-step="fx"/);
  assert.match(gui,/data-focus-step="sends"/);
  assert.match(gui,/data-focus-step="output"/);
  assert.match(css,/\.arChannelSignalFlow/);
  assert.doesNotMatch(css,/backdrop-filter\s*:|filter\s*:\s*blur/);
});
test('MS5/M1 Sends-on-Faders live POST gain uses native ACK; topology remains guarded',()=>{
  const css=read('web/mixer-io.css');
  assert.match(gui,/data-sof-bus/);
  assert.match(gui,/data-sof-toggle/);
  assert.match(gui,/function sofToggle\(\)/);
  assert.match(gui,/function sofStage\(channel,action,value\)/);
  assert.match(gui,/__arMixSetLiveAuxSendGain/);
  assert.match(monitor,/arMixAuxSendGainAck/);
  assert.match(monitor,/routingAuxSendGain/);
  assert.match(gui,/tap:'POST',action/);
  assert.match(gui,/s\.epoch!==sofEpoch/);
  assert.match(gui,/s\.pending/);
  assert.match(gui,/if\(next!=='SENDS'&&sofBus>=0\)leaveSof\(\)/);
  assert.match(gui,/function sofMove\(event\)/);
  assert.match(gui,/document\.addEventListener\('pointerup'/);
  assert.match(gui,/mixer\.dataset\.sofActive=String\(active\)/);
  assert.match(css,/\.arSofLayer\{/);
  assert.match(css,/\[data-sof-active="true"\]/);
  assert.doesNotMatch(css,/backdrop-filter\s*:|filter\s*:\s*blur/);
  assert.doesNotMatch(gui,/new AudioContext|AudioWorklet|requestAnimationFrame/);
});

test('MS1 typed native processing format stays independent of physical source and bounded to existing L2 bank',()=>{
  const decoder=read('engine/core/NativeDryRouteCommand.h');
  const lab=read('src/LiveDryRoutingLab.h');
  const css=read('web/mixer-io.css');
  assert.match(decoder,/schemaVersion/);
  assert.match(decoder,/sourceKind.*expectedKind/);
  assert.match(decoder,/sourceFormat.*expectedSourceFormat/);
  assert.match(decoder,/channelFormat.*"MONO"/);
  assert.match(monitor,/window\.__arMixStageChannelFormat=/);
  assert.match(monitor,/schemaVersion:2/);
  assert.match(monitor,/channels:draftRoutes\.map\(r=>\(\{\.\.\.typedSource\(r\),fxIds:laneIds\(r\)\}\)\)/);
  assert.match(monitor,/data-patch-channel-format/);
  assert.match(monitor,/draft\.channelFormat/);
  assert.match(gui,/class="arBankChannelFormat"/);
  assert.match(gui,/__arMixStageChannelFormat/);
  assert.match(css,/\.arBankFormatRow\{display:flex/);
  assert.match(lab,/strip\.source==armix::mixer::SourceMode::mono/);
});

test('IO-MATRIX uses only verified pins, dual-step stereo draft and native ACK without new DSP',()=>{
  const css=read('web/mixer-io.css');
  assert.match(gui,/matrixPorts\(s,kind\)/);
  assert.match(gui,/matrixPageSize=8/);
  assert.match(gui,/const matrixDraft=new Map\(\)/);
  assert.match(gui,/candidate\.left===candidate\.right/);
  assert.match(gui,/__arMixStageChannelInput\?\./);
  assert.match(gui,/__arMixStageMainOutputs\?\./);
  assert.match(gui,/!hardwareReady\(s\)/);
  assert.match(gui,/\.dataset\.ioMatrixKind/);
  assert.match(gui,/s\.mainOutputs/);
  assert.match(gui,/\.dataset\.ioRowMode/);
  assert.match(css,/\.arIOMatrixCell\[data-assigned="true"\]/);
  assert.doesNotMatch(css,/backdrop-filter\s*:|filter\s*:\s*blur/);
  // The old workbench icon belongs to historical source tests, not public Pages.
  assert.doesNotMatch(cmake,/web\/assets\/audio-interface\.svg/);
  assert.match(main,/resolveApprovedGuiResource \(path, data, size, mime\)/);
});

test('MS3B independent physical MONITOR publishes in existing native ACK transaction',()=>{
  const native=read('src/LiveDryRoutingLab.h');
  const graph=read('engine/core/LiveChannelFxGraph.h');
  const block=read('engine/core/PreparedMixerBlock.h');
  assert.match(gui,/matrixOutputPin\(row,pin\)/);
  assert.match(gui,/arIOMonitorSendGrid/);
  assert.match(gui,/__arMixStageMonitorPatch/);
  assert.match(gui,/__arMixStageMonitorSend/);
  assert.match(monitor,/window\.__arMixStageMonitorPatch/);
  assert.match(monitor,/window\.__arMixStageMonitorSend/);
  assert.match(monitor,/monitorOutputs:draftMonitorOutputs\.slice\(\)/);
  assert.match(native,/setMonitorOutputBus/);
  assert.match(native,/monitorPeakL_/);
  assert.match(graph,/monitorEnabled_/);
  assert.match(block,/monitorGains/);
  assert.doesNotMatch(gui,/AudioContext|AudioWorklet|createPluginInstance|processBlock/);
});


test('PATCH1 operator-first mono and nonadjacent stereo stage into ONE native transaction',()=>{
  const css=read('web/mixer-io.css');
  assert.match(gui,/function makeQuickInputs\(s\)/);
  assert.match(gui,/function stageQuickInput\(button\)/);
  assert.match(gui,/__arMixStageChannelInput\?\.\(channel,mode/);
  assert.match(gui,/mode==='STEREO'.*left===right/);
  assert.match(gui,/window\.__arMixOpenAudioIO=openIO/);
  assert.match(gui,/if\(b\.dataset\.mixPatch==='input'\)openIO\('inputs',channel\)/);
  assert.match(gui,/matrixPorts\(s,'inputs'\)/);
  assert.match(gui,/SAME NATIVE ROUTING/);
  assert.match(gui,/A separate Windows capture endpoints cannot be silently combined|Separate Windows capture endpoints cannot be silently combined/);
  assert.match(css,/\.arIOQuickPatch\{/);
  assert.match(css,/\.arIOQuickRow\[data-state="draft"\]/);
  assert.match(css,/\.arIOQuickRow\[data-state="live"\]/);
  assert.doesNotMatch(css,/backdrop-filter\s*:|filter\s*:\s*blur/);
});

test('DEVICE1 existing matrix drives real JUCE manager with gated native readback, no selector popup',()=>{
 const io=read('web/mixer-io.js'),native=read('src/Main.cpp'),cm=read('CMakeLists.txt');
 for(const flag of ['JUCE_ASIO=1','JUCE_WASAPI=1','JUCE_DIRECTSOUND=1'])assert.ok(cm.includes(flag));
 assert.doesNotMatch(native,/AudioDeviceSelectorComponent|AudioSetupWindow|showDeviceSetup\(/);
 assert.match(native,/arMixOpenAudioIO/);
 assert.match(native,/action == "audioDeviceApply"/);
 const open=native.slice(native.indexOf('juce::String openSelectedAudioDevice('),
   native.indexOf('void applyCustomAudioDevice('));
 const coordinator=read('src/NativeDeviceApplyCoordinator.h');
 assert.match(open,/NativeDeviceApplyCoordinator::openSelected/);
 assert.match(native,/deviceApply_\.execute\(engine_\.devices\(\),prepared/);
 assert.match(coordinator,/openSelected\(manager,r.backend,candidate,false,phase\)/);
 assert.match(coordinator,/openSelected\(manager,plan.previousBackend,plan.before,false,phase\)/);
 assert.match(coordinator,/setAudioDeviceSetup\(setup,true\)/);
  // OUTPUT ONLY has no physical microphone; do not invent input pins.
  assert.ok(coordinator.includes('manager.initialise(setup.inputDeviceName.isEmpty()?0:2,'));
 assert.match(coordinator,/manager\.closeAudioDevice\(\);[\s\S]*manager\.initialise/);
 assert.doesNotMatch(coordinator,/manager\.setCurrentAudioDeviceType\(/);
 assert.match(native,/beginManualAudioSetup\(\)/);
 assert.match(native,/finishManualAudioSetup\(bindingMode\)/);
 assert.match(native,/RESTORED_MUTED/);
 assert.match(native,/RECOVERY_REQUIRED/);
 assert.match(native,/arMixAudioDeviceApplyAck/);
 assert.match(io,/function openIO\(tab='device',channel=null\)/);
 for(const name of ['arIODeviceBackend','arIODeviceCapture','arIODevicePlayback',
                    'arIODeviceRate','arIODeviceBuffer','arIODevicePin','arIODeviceApply'])
   assert.ok(io.includes(name));
 assert.match(io,/backend\.emitEvent\('arMixAction',\{action:'audioDeviceApply'/);
 assert.doesNotMatch(io,/backend\.emitEvent\('arMixAction',\{action:'audioSetup'\}\)/);
 assert.doesNotMatch(io,/audioSelectDevice|setCurrentAudioDeviceType/);
});

test('explicit device Apply restores the authored mixer; only driver rejection can roll back',()=>{
 const main=read('src/Main.cpp');
 const apply=main.slice(main.indexOf('void applyCustomAudioDevice('),main.indexOf('// A Windows native Explorer picker'));
 const owner=read('src/NativeDeviceApplyCoordinator.h');
 assert.match(apply,/finishAudioSetupAndRecoverMixer\(mode,false,\s*stageLive\?DeferredLiveApply\(finishLiveApply\):DeferredLiveApply\{\},\s*&liveApplyDeferred,true,true\)/);
 const completion=apply.split('const auto finishLiveApply=')[1].split('bool liveApplyDeferred=')[0];
 assert.match(completion,/Apply::Outcome::deviceReadyUnbound/);
 assert.doesNotMatch(completion,/rollbackVerified|openSelectedAudioDevice/);
 assert.match(owner,/return \{Outcome::deviceReadyUnbound,bound.error\}/);
 assert.match(apply,/Apply::retainDeviceForRemap\(mode,engine_\.directRouteAuthorized\(\),\s*engine_\.hasRetainedUnboundMixer\(\) \|\| mixerSessionRecoveryPending_,\s*previousMixerBound,mixerSessionError_\)/);
 assert.match(owner,/if\(mode==BindingMode::exact \|\| !authorized \|\| !retained\)return false/);
 assert.match(owner,/error=="NEEDS_REMAP: saved MAIN pair unavailable on the active playback pins"/);
 const remap=apply.split('case Apply::Outcome::needsRemap:')[1].split('case Apply::Outcome::accepted:')[0];
 assert.match(remap,/directRestore_\.cancel\(\)/);
 assert.match(remap,/verifiedWasapiSetup_\.reset\(\)/);
 assert.match(remap,/wasapiRecovery_\.cancel\(\)/);
 assert.doesNotMatch(remap,/requestAutomaticMain\(|deviceSettingsDirty_=true/);
 assert.doesNotMatch(apply,/getCurrentAudioDevice\(|closeAudioDevice\(|inspectRollback\(/);
 assert.match(owner,/explicitPairStillIdentified\?BindingMode::verifiedMainPinApply/);
 assert.match(owner,/output.getArray\(\)->size\(\)!=2/);
 assert.match(main,/restoreSavedMixerSession\(false,bindingMode,false,\s*std::move\(liveApplyCompletion\),liveApplyDeferred,nullptr,allowFxHold\)/);
 assert.match(owner,/if\(refreshAsio4All\) \{[\s\S]*?openSelected\(manager,r.backend,candidate,true,phase\)/);
 assert.match(owner,/matchesRollback\(plan.before,[\s\S]*?inspectRollback\(manager\)\) &&\s*\[&\]\{\s*const auto bound=hooks.bind\(BindingMode::exact\);\s*return bound.error.isEmpty\(\)&&!bound.needsRemap&&!bound.deferred;/);
 assert.match(main,/epoch==asioRecoveryEpoch_/);
 assert.match(main,/authorizeRetainedAsioRestart\(\)[\s\S]*?reattachRetainedAsioMixer\(\)/);
 const auto=main.slice(main.indexOf('void serviceAsioMixerRestart()'),main.indexOf('void rememberSavedWasapiProfile('));
 assert.doesNotMatch(auto,/restoreSavedMixerSession\(/);
});

test('SETUP1 honest bus patch has real AUX/MAIN/MONITOR navigation, no fake GROUP DCA',()=>{
 const patch=read('web/monitor.js');
 assert.match(patch,/AUX \/ BUSSING/);
 assert.match(patch,/arBusJumpSends/);
 assert.match(patch,/arBusJumpReturns/);
 assert.match(patch,/arBusJumpOutputs/);
 assert.match(patch,/NOT IMPLEMENTED: AUDIO GROUP · DCA · MATRIX · CUE/);
 assert.match(patch,/window\.__arMixOpenAudioIO\?\.\("outputs"\)/);
 assert.match(patch,/drawAuxSendMatrix\(\)/);
});


test('SOURCE quick switch is live only for verified same format; structural fallback remains muted',()=>{
 const io=read('web/mixer-io.js'),monitor=read('web/monitor.js');
 assert.match(io,/__arMixCommitSelectedSource\?\.\(channel,mode,left,right\)/);
 assert.match(io,/quickSourcePending/);
 assert.match(io,/PENDING · NATIVE ACK/);
 assert.match(monitor,/window\.__arMixCommitMutedSource=/);
 assert.match(monitor,/if\(state\.monitor\)/);
 assert.match(monitor,/window\.__arMixApplyMixerDraft\(\)/);
 assert.match(monitor,/window\.__arMixRevertMixerDraft\(\)/);
 assert.doesNotMatch(io,/new AudioContext\(/);
});


test('P0 FIRST SOUND raw capture has per-pin native callback truth BEFORE route and output ARM',()=>{
  const native=read('src/LiveAudioEngine.h');
  const pcm=read('engine/core/CaptureBoundaryEvidence.h');
  const ui=read('web/mixer-io.js');
  const html=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
  const css=read('web/mixer-io.css');
  const start=native.indexOf('// P0: SILENT output must not mean blind capture diagnostics.');
  assert.ok(start>0,'unpatched native callback must retain actual PCM observation');
  // Callback entry timing now includes preflight; budget calculation still
  // begins AFTER the fail-silent unpatched branch and is the correct boundary.
  const end=native.indexOf('const double periodUs =',start);
  assert.ok(end>start,'early mute-only callback path must precede full DSP renderer');
  const early=native.slice(start,end);
  assert.match(early,/captureBoundary_\.observe\(inputs/);
  assert.match(early,/captureObservationBlocks_\.fetch_add\(1/);
  assert.match(early,/callbackInputs_\.store\(inputChannels/);
  assert.match(early,/inputPeak_\.store\(juce::jmin\(1\.f,observedPeak\)/);
  assert.doesNotMatch(early,/processLegacyChannelOne|processBlock\(/);
  assert.match(native,/captureCallbackPeaks/);
  assert.match(native,/captureCallbackSignalBlocks/);
  assert.match(native,/capturePortProvenance/);
  assert.match(native,/captureObservationBlocks/);
  assert.match(native,/captureBoundary_\.reset\(\); \/\/ no stale pin peaks after disconnect/);
  assert.match(pcm,/maxObservedPorts = 64/);
  assert.match(pcm,/float portPeak\(int callbackPort\) const noexcept/);
  assert.match(pcm,/portSignalBlocks\(int callbackPort\) const noexcept/);
  assert.match(pcm,/perPortPeak_\[port\]\.store\(channelPeak/);
  assert.match(ui,/const capturePinSummary=\(\)=>/);
  assert.match(ui,/a\.deviceGeneration\)!==Number\(d\.deviceGeneration\)/);
  assert.match(ui,/a\.inputNames\?\.\[port\]/);
  assert.match(ui,/RAW INPUTS SILENT/);
  assert.match(ui,/RAW PCM NOW/);
  assert.match(ui,/arIODeviceCaptureEvidence/);
  const jsTag='<script id="arsonmix-mixer-io-js">';
  const cssTag='<style id="arsonmix-mixer-io-css">';
  assert.equal(html.slice(html.indexOf(jsTag)+jsTag.length,html.indexOf('</script>',html.indexOf(jsTag))),
               ui,'WebView + standalone exact raw PCM UI parity');
  assert.equal(html.slice(html.indexOf(cssTag)+cssTag.length,html.indexOf('</style>',html.indexOf(cssTag))),
               css,'WebView + standalone exact raw PCM style parity');
});
test('P0 MAONO: one APPLY MUTE-ACKs before switching and native ARM',()=>{
  const js=read('web/mixer-io.js');
  const main=read('src/Main.cpp');
  const applyOwner=read('src/NativeDeviceApplyCoordinator.h');
  const engine=read('src/LiveAudioEngine.h');
  const start=js.indexOf('const deviceSwitchBlocker=s=>');
  const end=js.indexOf('function deviceApply()',start);
  assert.ok(start>0&&end>start,'device safety decision must be shared by render and action');
  const guard=js.slice(start,end);
  assert.match(guard,/lastStatus\.secondaryOutputArmed/);
  assert.match(js,/applyMutePending=true/);
  assert.match(js,/action:'monitor',value:false/);
  assert.match(guard,/s\?\.pending/);
  assert.match(guard,/MAONO MIC\/VC IN pins and channel source/);
  assert.match(js,/ASIO DEVICE SELECTED · NOT ACTIVE · current engine still uses/);
  assert.match(js,/const blocked=deviceSwitchBlocker\(route\(\)\)/);
  assert.match(js,/const deviceBlocker=deviceSwitchBlocker\(s\)/);
  assert.match(js,/disabled=!!deviceBlocker\|\|deviceBusy\|\|applyMutePending/);
  assert.match(js,/deviceNote=ack\?\.ok\?'DEVICE ACCEPTED · OUTPUT MUTED · '\+devicePinNextStep\(\)/);
  assert.match(main,/!engine_\.allOutputsDisarmed\(\)/);
  assert.match(main,/deviceApply_\.execute/);
  assert.match(applyOwner,/!matchesApplied\(r,candidate,actual,false\)/);
  assert.match(applyOwner,/evidence\.activeInputs=device->getActiveInputChannels\(\)/);
  assert.match(applyOwner,/live\.deviceName==requested\.playback/);
  assert.match(applyOwner,/live\.activeInputs==a\.inputChannels/);
  assert.match(applyOwner,/std::abs\(live\.deviceRate-a\.sampleRate\)/);
  assert.match(engine,/return isOutputMuted\(\) && !secondaryOutput_\.armed\(\)/);
  const standalone=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
  const jsTag='<script id="arsonmix-mixer-io-js">';
  const cssTag='<style id="arsonmix-mixer-io-css">';
  const inlineJs=standalone.slice(standalone.indexOf(jsTag)+jsTag.length,
                                  standalone.indexOf('</script>',standalone.indexOf(jsTag)));
  const inlineCss=standalone.slice(standalone.indexOf(cssTag)+cssTag.length,
                                   standalone.indexOf('</style>',standalone.indexOf(cssTag)));
  assert.equal(inlineJs,js,'standalone and native mixer I/O must ship identical device gates');
  assert.equal(inlineCss,read('web/mixer-io.css'),'standalone and native device layout must match');
  assert.doesNotMatch(guard,/emitEvent\(/,'guard must never secretly switch or rearm hardware');
});

test('DEVICE2 native device list is cached on overlay open; explicit scan is fail-closed',()=>{
 const native=read('src/Main.cpp'),gui=read('web/mixer-io.js');
 const applyOwner=read('src/NativeDeviceApplyCoordinator.h');
 const section=native.slice(native.indexOf('else if (action == "audioDeviceInventory")'),
                            native.indexOf('else if (action == "audioDeviceApply")'));
 assert.match(section,/emitDeviceInventory\(false\)/);
 assert.match(section,/action == "audioDeviceRefresh"/);
 assert.match(section,/emitDeviceInventory\(true\)/);
 assert.doesNotMatch(section,/scanForDevices/);
 const inventory=native.slice(native.indexOf('juce::var collectDeviceInventory('),
                              native.indexOf('void emitDeviceInventory('));
 assert.match(inventory,/bool explicitRescan,\s*bool assistantPlaybackScan\s*=\s*false/);
 assert.match(inventory,/const bool scanSafe\s*=\s*engine_\.allOutputsDisarmed\(\)\s*&&\s*!readbackBlocked\s*&&\s*!engine_\.independentClockActive\(\)\s*&&\s*!engine_\.hasTemporaryDiagnosticDevice\(\)\s*&&\s*!engine_\.isGraphSwitchPending\(\)/);
 // The Assistant may refresh only WASAPI, and neither path may scan while unsafe.
 assert.match(inventory,/if\s*\(\s*scanSafe\s*&&\s*\(\s*explicitRescan\s*\|\|\s*\(\s*assistantPlaybackScan\s*&&\s*armix::device::DirectWasapiRecoveryMode::supported\(type->getTypeName\(\)\.toRawUTF8\(\)\)\s*\)\s*\)\s*\)\s*\{\s*try\s*\{\s*type->scanForDevices\(\);/);
 assert.equal((inventory.match(/type->scanForDevices\(\)/g)||[]).length,1);
 assert.match(inventory,/scanDurationMs/);
 assert.match(gui,/rescan\?'audioDeviceRefresh':'audioDeviceInventory'/);
 assert.match(gui,/SCAN_ERROR|BLOCKED_ARMED/);
 const apply=native.slice(native.indexOf('void applyCustomAudioDevice('),
                          native.indexOf('// A Windows native Explorer picker',native.indexOf('void applyCustomAudioDevice(')));
 assert.match(apply,/deviceApply_\.execute/);
 assert.match(applyOwner,/!matchesApplied\(r,candidate,actual,false\)/);
 assert.match(applyOwner,/evidence\.activeInputs=device->getActiveInputChannels\(\)/);
 assert.match(applyOwner,/evidence\.activeOutputs=device->getActiveOutputChannels\(\)/);
 assert.match(applyOwner,/evidence\.deviceBuffer=device->getCurrentBufferSizeSamples\(\)/);
 assert.match(applyOwner,/inspectRollback\(manager\)/);
 assert.match(applyOwner,/live\.deviceName==before\.outputDeviceName/);
 assert.match(applyOwner,/live\.activeInputs==a\.inputChannels/);
 assert.match(applyOwner,/live\.activeOutputs==a\.outputChannels/);
 assert.match(applyOwner,/live\.deviceBuffer==a\.bufferSize/);
});

test('SOURCE2 selected-channel popover selects verified physical ports without a second router',()=>{
 const js=read('web/mixer-io.js');
 assert.match(js,/function refreshFocus\(s\)/);
 assert.match(js,/const openSourceChooser=channel=>/);
 assert.match(js,/window\.__arMixCommitSelectedSource\?\.\(/);
 assert.match(js,/sourceNote\.textContent/);
 assert.match(js,/sourceChooser\.addEventListener\('click'/);
 assert.match(js,/portsFor\(s,r\|\|/);
 assert.match(js,/NONADJACENT L\/R/);
 assert.doesNotMatch(js,/new AudioContext\(/);
});


test('M1 faders send continuous coalesced ACK-backed params without structural APPLY',()=>{
 const gui=read('web/mixer-io.js'),monitor=read('web/monitor.js'),html=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
 assert.match(gui,/sofControls\.addEventListener\('input',sendAuxMaster\)/);
 assert.match(gui,/const now=performance\.now\(\)/);
 assert.match(gui,/Math\.abs\(d\.db-d\.lastSentDb\)>=\.25/);
 assert.match(gui,/window\.__arMixSetLiveAuxSendGain\?\.\(/);
 assert.match(monitor,/const liveSendLatest=new Map\(\)/);
 assert.match(monitor,/const auxMasterLatest=new Map\(\)/);
 assert.match(monitor,/LIVE SEND COALESCED/);
 assert.match(monitor,/AUX MASTER COALESCED/);
 assert.match(monitor,/if\(matched&&latest!==undefined/);
 assert.match(monitor,/if\(ok&&latest!==undefined/);
 assert.match(html,/Math\.abs\(d\.db-d\.lastSentDb\)>=\.25/);
});


test('M1 named input sources are persisted only for native device and enabled pin identity',()=>{
 const ui=read('web/mixer-io.js');
 const html=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
 for(const src of [ui,html]){
  assert.match(src,/const sourceIdentity=s=>/);
  assert.match(src,/d\.backend,d\.captureDevice,pins\.map/);
  assert.match(src,/const validAlias=\(a,pins\)=>/);
  assert.match(src,/localStorage\.setItem\(key,JSON\.stringify\(items\)\)/);
  assert.match(src,/const aliasValue=a=>/);
  assert.match(src,/window\.__arMixCommitSelectedSource\?\.\(/);
  assert.match(src,/data-source-alias-save/);
  assert.match(src,/if\(!sourceIdentity\(route\(\)\)\)deviceRefresh\(\)/);
 }
});


test('M1 SOURCE safe unmuted handoff uses native input crossfade with immutable FX graph',()=>{
 const ui=read('web/mixer-io.js'),monitor=read('web/monitor.js');
 const main=read('src/Main.cpp'),engine=read('src/LiveAudioEngine.h');
 const lab=read('src/LiveDryRoutingLab.h'),block=read('engine/core/PreparedMixerBlock.h');
 assert.match(ui,/window\.__arMixCommitSelectedSource\?\.\(/);
 assert.match(ui,/arMixSourceSwitchResult/);
 assert.match(monitor,/window\.__arMixCommitSelectedSource=/);
 assert.match(monitor,/action:"routingSourceSwitch"/);
 assert.match(monitor,/arMixSourceSwitchAck/);
 assert.match(main,/action=="routingSourceSwitch"/);
 assert.match(engine,/switchDryRoutingLabSource\(/);
 assert.match(lab,/switchPhysicalSource\(/);
 assert.match(block,/physicalTarget_\[strip\]\.store/);
 assert.match(block,/fade\.remaining=64/);
 assert.doesNotMatch(ui,/new AudioContext\(/);
});

test('M1 focused SEND editor uses native live gain for accepted POST and AUX RETURN without structural APPLY',()=>{
 const gui=read('web/mixer-io.js'),html=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
 for(const src of [gui,html]){
  assert.match(src,/function sendEditorLiveReady\(focus\)/);
  assert.match(src,/__arMixSetLiveAuxMasterGain\?\.\(/);
  assert.match(src,/__arMixSetLiveAuxSendGain\?\.\(/);
  assert.match(src,/field==='gain'&&tap==='POST'&&sendEditorLiveReady/);
  assert.match(src,/x\.tap==='POST'/);
  assert.match(src,/__arMixStageAuxSendEdit\?\.\(/);
  assert.match(src,/__arMixStageAuxReturnEdit\?\.\(/);
  assert.match(src,/PRE and structural edits: MUTE \+ APPLY/);
 }
});


test('DEVICE3 studio toggle opens only verified hardware crosspoints and preserves active endpoint truth',()=>{
 const io=read('web/mixer-io.js'),css=read('web/mixer-io.css');
 assert.match(io,/function selectDeviceBackend\(name\)/);
 assert.match(io,/data\.?ioBackendSelect|dataset\.ioBackendSelect/);
 assert.match(io,/arIODeviceDriverToggle/);
 assert.match(io,/arIODevicePatchMatrix/);
 assert.match(io,/makeMatrix\(s,deviceMatrixView\)/);
 assert.match(io,/if\(!live\)/);
 assert.match(io,/CURRENT AUDIO DEVICE · NATIVE READBACK/);
 assert.match(io,/const playback=hasActive\?active\.playbackDevice/);
 assert.match(io,/const capture=hasActive\?active\.captureDevice/);
 assert.match(css,/\.arIODeviceDriverButton\[aria-pressed="true"\]/);
 assert.doesNotMatch(css,/backdrop-filter\s*:/);
});


test('DEVICE4 Studio matrix names map actual JUCE pins, reuse SOURCE2/native ACK, never create fake buses',()=>{
 const io=read('web/mixer-io.js'),style=read('web/mixer-io.css');
 const standalone=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
 assert.match(io,/function makeSoftwareInputs\(s\)/);
 assert.match(io,/function saveSoftwareInput\(\)/);
 assert.match(io,/saveSourceAliases\(s,next\)/);
 assert.match(io,/sourceIdentity\(s\)/);
 assert.match(io,/__arMixCommitSelectedSource\?\.\(/);
 assert.match(io,/DIRECT MIXER CHANNEL PATCH · CH01–10/);
 assert.match(io,/directMatrixOpen=direct.open/);
 assert.match(io,/previousDirect.open/);
 assert.match(io,/dataset\.ioSoftwarePin/);
 assert.doesNotMatch(io,/new AudioContext\(/);
 assert.match(style,/\.arIOSoftwareGrid/);
 assert.doesNotMatch(style,/backdrop-filter\s*:/);
 assert.ok(standalone.includes(io),'Standalone embeds same JS');
 assert.ok(standalone.includes(style),'Standalone embeds same CSS');
});


test('FAST2 one APPLY uses native ACK and emergency MUTE',()=>{
 const io=read('web/mixer-io.js'),control=read('web/monitor.js');
 const native=read('src/Main.cpp'),engine=read('src/LiveAudioEngine.h');
 const html=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
 assert.doesNotMatch(io,/data-io-start-audio disabled/);
 assert.match(io,/dataset\.ioStartAudio/);
 assert.match(io,/LIVE ON /);
 assert.match(io,/ASSIGN CH/);
 assert.match(io,/applyMutePending/);
 assert.match(io,/function sendDeviceRequest\(\)/);
 assert.match(control,/window\.__arMixStartLiveAudio=/);
 assert.match(control,/fastAudioPending=\{phase:"patch"/);
 assert.match(control,/if\(verified\)fastAudioArm\(result\)/);
 assert.match(control,/expectedEpoch:Number\(d.epoch\)/);
 assert.match(control,/arMixAudioArmAck/);
 assert.match(control,/const output=!d.monitor\?"OUTPUT SAFE-MUTED"/);
 assert.match(control,/window\.__arMixAudioPathView=/);
 assert.match(native,/engine_\.liveOutputArmFault\(\)/);
 assert.match(native,/arMixAudioArmAck/);
 assert.match(engine,/juce::String liveOutputArmFault\(\)/);
 assert.match(engine,/dryRoutingLab_\.hasExplicitRoute\(\)/);
 assert.doesNotMatch(control,/new AudioContext\(/);
 assert.ok(html.includes(io),'Standalone JS must be identical');
});

test('P0 actual raw PCM before MUTE and native route/output state remain independent',()=>{
 const cpp=read('src/LiveAudioEngine.h'),ui=read('web/monitor.js'),io=read('web/mixer-io.js');
 const standalone=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
 assert.match(cpp,/const float rawCapturePeak=captureBoundary_\.observe\(/);
 assert.match(cpp,/captureZeroHeadProvenance/);
 assert.match(cpp,/captureSignalBlocks_\.fetch_add/);
 assert.match(cpp,/RAW_PCM_BEFORE_HARDWARE_MUTE/);
 assert.match(cpp,/inputPeak_\.store\(juce::jmin\(1\.f,rawCapturePeak\)/);
 assert.match(ui,/window\.__arMixAudioPathView=/);
 assert.match(ui,/CABLE Input/);
 assert.match(ui,/arInputBar"\)\.style\.width=percent\(d\.inputPeak\)/);
 for(const f of [io,standalone]){
  assert.match(f,/data-io-signal-check/);
  assert.match(f,/refreshAudioPath\(\)/);
  assert.match(f,/OPEN SIGNAL CHECK/);
 }
 assert.doesNotMatch(io,/new AudioContext\(/);
});


test('FAST2 APPLY is the single operator action; native MUTE/route/ARM ACKs remain separate',()=>{
  const io=read('web/mixer-io.js'),m=read('web/monitor.js');
  const html=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
  const native=read('src/Main.cpp');
  const core=read('engine/core/PreparedMixerBlock.h');
  assert.match(core,/observed->channelPeakL\[strip\]=peakL/);
  assert.match(core,/observed->channelPeakR\[strip\]=peakR/);
  assert.match(io,/capturePinSummary/);
  assert.match(io,/applyMutePending/);
  assert.match(io,/applyAfterDevice/);
  assert.match(io,/deviceApply\(\)/);
  assert.match(io,/function sendDeviceRequest\(\)/);
  assert.match(io,/if\(lastStatus.monitor\)activeLine.appendChild\(start\)/);
  assert.match(io,/window.__arMixApplyAndActivate\?\.\(\)/);
  assert.match(m,/window.__arMixApplyAndActivate=/);
  assert.match(m,/phase:"mute-custom"/);
  assert.match(m,/phase:"custom-patch"/);
  assert.match(m,/if\(verified\)fastAudioArm\(result\)/);
  assert.match(m,/expectedEpoch:Number\(d.epoch\)/);
  assert.match(native,/arMixAudioArmAck/);
  assert.ok(html.includes(io),'WebView and standalone must share exact FAST2 UI');
});

test('FAST3 single APPLY stays enabled while output ARMED; safe route ACK and hardware arm remain separate native fences',()=>{
 const io=read('web/mixer-io.js'),html=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
 const controller=read('web/monitor.js');
 assert.match(io,/\(!deviceDirty\(\)&&!hardwareReady\(s\)\)/);
 assert.doesNotMatch(io,/\(!deviceDirty\(\)&&\(!hardwareReady\(s\)\|\|!!lastStatus.monitor\)\)/);
 assert.match(io,/window\.__arMixApplyAndActivate\?\.\(\)/);
 assert.match(io,/if\(lastStatus.monitor\)\{\s*applyMutePending=true/);
 assert.match(controller,/phase:"mute-custom"/);
 assert.match(controller,/phase:"custom-patch"/);
 assert.match(controller,/arMixAudioArmAck/);
 assert.ok(html.includes(io),'Standalone mirrors the actual FAST3 operator controller');
});

// Real native format must select the strip meter shape, never a fixed CH range.
test('R7 accepted mono/stereo format controls meter topology on any input lane',()=>{
 const app=read('web/app.js'),io=read('web/mixer-io.js');
 assert.match(app,/function syncStripFormat\(i,format\)/);
 assert.match(app,/window\.__arMixSyncAcceptedChannelFormat=syncStripFormat/);
 assert.match(io,/__arMixSyncAcceptedChannelFormat\?\.\(i,channelFormat\(accepted\)\)/);
 assert.doesNotMatch(app,/c\.stereo=i>=6/);
 assert.match(app,/typeof src\.stereo==='boolean'/);
 assert.match(app,/data-channel-format-toggle/);
});
test('R7 one gesture uses existing native safety and real input names',()=>{
 const io=read('web/mixer-io.js'),app=read('web/app.js');
 assert.match(io,/function commitSourceInOneGesture\(/);
 assert.match(io,/__arMixCommitSelectedSource\?\.\(channel,mode,left,right\)/);
 assert.match(io,/__arMixApplyAndActivate\?\.\(\)/);
 assert.match(io,/USE INPUT/);
 assert.match(app,/__arMixApplyAndActivate\?\.\(\)/);
 assert.match(read('web/mixer-layout.js'),/arMixChannelPager/);
});

test('R7 FX Rack on unpatched CH2–10 opens native input selector, not CH1 VST lease',()=>{
 const bridge=read('web/bridge.js');
 assert.match(bridge,/data-fx-source/);
 assert.match(bridge,/__arMixOpenAudioIO\?\.\('inputs',Number\(button\.dataset\.fxSource\)\)/);
 assert.match(bridge,/__arMixOpenAudioIO\?\.\('inputs',idx\)/);
 assert.doesNotMatch(bridge,/CH "\+\(idx\+1\)\+" has no accepted native input\/BUS route\. Open ROUTING/);
});

test('R7 negative hardware ACK releases blocked source controls',()=>{
 const io=read('web/mixer-io.js');
 assert.match(io,/if\(\/REJECTED\|STOPPED\|CANCELLED\|FAILED\|ABORTED\/\.test\(deviceNote\)\)/);
 assert.match(io,/quickSourcePending=null/);
 assert.match(io,/matrixMessage=deviceNote/);
});

test('hardware input CH1/CH2/CH10 selectable on the mixer itself without an IO modal',()=>{
 const io=read('web/mixer-io.js'),css=read('web/mixer-io.css');
 assert.match(io,/head\.appendChild\(picker\)/);
 assert.match(io,/populate\(inline,choices,current\)/);
 assert.match(io,/\.arChannelQuickInput,\.arBankSource,\.arIOSource/);
 assert.match(io,/commitSourceInOneGesture\(channel,mode,left,right\)/);
 assert.match(io,/ENABLED capture pin\(s\)/);
 assert.match(css,/\.arChannelQuickInput\{/);
 assert.doesNotMatch(css,/backdrop-filter|filter:blur/);
});

// Recovery regression: a transient ASIO4ALL reopen must not consume the
// only opportunity to bind the retained ChannelId PCM graph.
test('ASIO4ALL automatic rebind has bounded retries, succeeds only after verified readback',()=>{
  const src=read('src/Main.cpp');
  const service=src.slice(src.indexOf('void serviceAsioMixerRestart()'),src.indexOf('void changeListenerCallback ('));
  assert.match(service,/asioRecoveryGate_\.observeEpoch\(epoch,now\)/);
  assert.match(service,/asioRecoveryGate_\.due\(now\)/);
  assert.match(service,/asioRecoveryGate_\.mayChangeDriver\(\)/);
  assert.match(service,/asioRecoveryGate_\.driverTransaction\(now\)/);
  assert.match(service,/asioRecoveryGate_\.carryInternalEpoch\(engine_\.dryRoutingLabEpoch\(\)\)/);
  assert.match(service,/asioRecoveryGate_\.bindFailed\(now\)/);
  assert.match(service,/deviceApply_\.busy\(\)/);
  assert.match(service,/deviceApply_\.tryBegin\([\s\S]*?Purpose::asioRecovery/);
  assert.doesNotMatch(service,/restoreSavedMixerSession\(false,MixerBindingMode::verifiedAsioRestart\)/);
  assert.match(service,/engine_\.reattachRetainedAsioMixer\(\)/);
  assert.match(service,/if\(retained && \(missingDevice \|\| directCallbackStalled_\)\)return/);
  assert.match(service,/asioRecoveryEpoch_=engine_\.dryRoutingLabEpoch\(\)/);
  assert.match(service,/setup\.useDefaultInputChannels=refreshWdm && !setup\.inputChannels\.isZero\(\)/);
  const apply=src.slice(src.indexOf('void applyCustomAudioDevice('),src.indexOf('// A Windows native Explorer picker'));
  assert.match(apply,/case Apply::Outcome::topologyChanged:[\s\S]*?return send\(false,"RECOVERY_REQUIRED",result.error\);/);
  assert.match(apply,/if\(restored\)asioRecoveryEpoch_=engine_\.dryRoutingLabEpoch\(\)/);
});

test('Missing ASIO device can reopen only the pinned registered user-selected driver',()=>{
  const main=read('src/Main.cpp'),engine=read('src/LiveAudioEngine.h');
  const service=main.slice(main.indexOf('void serviceAsioMixerRestart()'),
                           main.indexOf('void changeListenerCallback ('));
  assert.match(service,/else if\(!engine_\.selectedRetainedAsioDriverForReopen\(\)\)/);
  assert.match(service,/if\(!device \|\| !device->isOpen\(\)/);
  assert.match(service,/ASIO_DEVICE_MISSING/);
  const selected=engine.slice(engine.indexOf('retainedAsioSetupForReopen()'),
                              engine.indexOf('bool authorizeRetainedAsioRestart()'));
  assert.match(selected,/deviceManager_\.getCurrentAudioDevice\(\)/);
  assert.match(selected,/deviceManager_\.getCurrentAudioDeviceType\(\)!="ASIO"/);
  assert.match(selected,/acceptedMixerBinding_->backend!="ASIO"/);
  assert.match(selected,/setup\.outputDeviceName=accepted\.playback/);
  assert.match(selected,/setup\.inputDeviceName=accepted\.capture/);
  assert.match(selected,/setup\.inputChannels.parseString\(accepted.inputMask,16\)/);
  assert.match(selected,/setup\.outputChannels.parseString\(accepted.outputMask,16\)/);
  assert.doesNotMatch(selected,/getAudioDeviceSetup\(/);
  assert.match(selected,/asioPinnedRegistration_\.sameDriverClass\(registered\.registration\.identity\)/);
});

test('ASIO callback restart restores pristine SOURCE NONE without replacing authored mixer',()=>{
  const main=read('src/Main.cpp'),engine=read('src/LiveAudioEngine.h'),
    dry=read('src/LiveDryRoutingLab.h');
  const service=main.slice(main.indexOf('void serviceAsioMixerRestart()'),
                           main.indexOf('void changeListenerCallback ('));
  assert.match(service,/const bool silent=!mixerSessionRecoveryPending_ &&\s*engine_\.hasPristineSilentMixerAwaitingAsio\(\)/);
  assert.match(service,/if\(silent\)\s*\{/);
  assert.match(service,/engine_\.rebuildPristineSilentAsioMixer\(\)/);
  assert.match(engine,/current\.outputMask!=acceptedMixerBinding_->outputMask/);
  assert.match(engine,/current\.outputNames!=acceptedMixerBinding_->outputNames/);
  assert.match(engine,/sameRetainedAsioDriver\(\)/);
  assert.match(dry,/hasPristineSilentMixerAwaitingDevice\(\)/);
  assert.match(dry,/!hasAuthoredMixerContent\(\)/);
});

test('ASIO restart cannot strand MAIN off after temporary graph readiness faults',()=>{
  const main=read('src/Main.cpp'),engine=read('src/LiveAudioEngine.h');
  const arm=main.slice(main.indexOf('void serviceAutomaticMain()'),main.indexOf('void requestAutomaticMain('));
  assert.ok(arm.includes('liveOutputArmFault(requireInput)')&&
            arm.indexOf('liveOutputArmFault(requireInput)')<arm.indexOf('autoMainCheckedRevision_=revision;'),
            'only a verified ARM consumes the revision');
  const begin=engine.slice(engine.indexOf('void audioDeviceAboutToStart ('),engine.indexOf('void audioDeviceStopped()'));
  // Operator-approved MAIN intent survives callback STOP, even though the
  // hardware monitor bit is forcibly gated during a device restart.
  assert.ok(begin.includes('if(mainOutputIntent_.desired())'));
  assert.ok(begin.includes('mainOutputIntent_.deviceInterrupted()'));
  assert.match(begin,/resumeMainAfterAsioReset_\.store\(true/);
  assert.ok(begin.indexOf('resumeMainAfterAsioReset_.store(true')<begin.indexOf('setOutputMuted(true)'));
});

test('offline checkpoints stay protected until verified native restore',()=>{
  const edit=main.slice(main.indexOf('NativeLogicalMixerControl logicalMixer_'),
    main.indexOf('struct LogicalVendorEditor'));
  const open=main.slice(main.indexOf('logicalMixer_.open(std::move(doc),'),
    main.indexOf('if(error.isEmpty())error=safe->materializeLogicalFxForBinding(doc,states);'));
  const save=main.slice(main.indexOf('juce::String saveMixerSession('),
    main.indexOf('void openMixerFile('));
  assert.match(edit,/mixerSessionRecoveryPending_=true;\s*mixerSessionStatus_="LOGICAL_SESSION_SAVED_UNBOUND"/);
  assert.match(open,/if\(openError.isEmpty\(\)\)[\s\S]*?"LOGICAL_SESSION_OPENED_UNBOUND"/);
  const control=read('src/NativeLogicalMixerControl.h');
  assert.match(control,/workspace_=std::move\(\*candidate\);[\s\S]*?checkpointSaved_\(workspace_.document\(\).id\)/);
  // Admission is now the existing NativeMixerSessionRecovery owner, not
  // an inline ConsoleWindow conditional. The rejection must occur before PCM capture.
  const recovery=read('src/NativeMixerSessionRecovery.h');
  const policy=recovery.slice(recovery.indexOf('static SavePlan planSave('),
                              recovery.indexOf('enum class OpenAction'));
  assert.match(policy,/if\(c\.automatic && c\.recoveryPending\)[\s\S]*?SaveAction::reject/);
  assert.match(save,/save\.recoveryPending=mixerSessionRecoveryPending_/);
  assert.match(save,/Recovery::planSave\(save\)[\s\S]*?SaveAction::reject[\s\S]*?captureNativeMixerSession/);
});

// Custom I/O drafts do not open/mute a driver. The actual Apply and explicit
// vendor panel are serialized across their complete transaction and recovery.
test('M2b custom AUDIO I/O has one device lease and vendor-only modal recovery',()=>{
 const cpp=read('src/Main.cpp');
 const owner=read('src/NativeDeviceApplyCoordinator.h');
 const setup=cpp.slice(cpp.indexOf('else if (action == "audioSetup")'),cpp.indexOf('else if (action == "diagnosticRoute")'));
 const apply=cpp.slice(cpp.indexOf('void applyCustomAudioDevice('),cpp.indexOf('// A Windows native Explorer picker'));
 const vendor=cpp.slice(cpp.indexOf('void showAsioControlPanel('),cpp.indexOf('void chooseStudioBackup()'));
 assert.match(setup,/arMixOpenAudioIO/);
 assert.doesNotMatch(setup,/showDeviceSetup|AudioDeviceSelectorComponent|\.closeAudioDevice\(/);
 assert.match(apply,/deviceApply_\.tryBegin\([\s\S]*?Purpose::explicitApply/);
 assert.match(apply,/deviceApply_\.execute\(engine_\.devices\(\),prepared/);
 assert.match(apply,/finishAudioSetupAndRecoverMixer\(mode,false,\s*stageLive\?DeferredLiveApply\(finishLiveApply\):DeferredLiveApply\{\},\s*&liveApplyDeferred,true,true\)/);
 const completion=apply.split('const auto finishLiveApply=')[1].split('bool liveApplyDeferred=')[0];
 assert.match(completion,/Apply::Outcome::deviceReadyUnbound/);
 assert.doesNotMatch(completion,/rollbackVerified|openSelectedAudioDevice/);
 assert.match(owner,/return \{Outcome::deviceReadyUnbound,bound.error\}/);
 assert.match(vendor,/deviceApply_\.tryBegin\([\s\S]*?Purpose::setupDialog/);
 assert.ok(vendor.indexOf("auto lease=deviceApply_.tryBegin")<vendor.indexOf("device->showControlPanel()"));
 assert.match(vendor,/engine_\.beginManualAudioSetup\(true\)/);
 assert.match(vendor,/finishAudioSetupAndRecoverMixer\(\)/);
 assert.match(owner,/enum class Purpose : std::uint8_t/);
 assert.match(cpp,/Purpose::asioRecovery/);
 assert.match(cpp,/Purpose::explicitApply/);
 assert.doesNotMatch(cpp,/AudioDeviceSelectorComponent|AudioSetupWindow/);
});

test('P0 Audio Setup reports native driver latency ms, never fake measured loopback',()=>{
  assert.match(main,/setProperty\("driverInputLatencyFrames",latencyReady/);
  assert.match(main,/setProperty\("driverOutputLatencyFrames",latencyReady/);
  assert.match(main,/setProperty\("hostFxLatencyFrames",latencyReady/);
  assert.match(main,/JUCE_DRIVER_REPORTED_NOT_MEASURED_LOOPBACK_OR_ASIO_RTL/);
  const bridge=read('web/approved-native-bridge.js');
  assert.match(bridge,/deviceVM\.setupLatencyReadback\(active\)/);
  assert.match(bridge,/Input and output are driver-reported/);
  assert.match(bridge,/action:measure\?"audioLoopbackMeasure":"audioLoopbackRead"/);
  assert.match(main,/action=="audioLoopbackCancel"/);
});


test('EXT settles from independent readback regardless of ACK order',()=>{
  const source=read('web/approved-native-bridge.js');
  const begin=source.indexOf('  const paintExternalReadback=');
  const end=source.indexOf('  const inputChoicesFor=',begin);
  const ackBegin=source.indexOf('    backend.addEventListener("arMixExternalOutputAck"');
  const ackEnd=source.indexOf('    backend.addEventListener("arMixNativeSessionAck"',ackBegin);
  assert.ok(begin>=0&&end>begin&&ackBegin>=0&&ackEnd>ackBegin);
  const id='9007199254740993',epoch='17';
  const current=externalOutputs=>({
    admitted:true,
    device:{epoch,backend:'ASIO',outputArmed:true,enabledOutputs:[0,1,2,3],
      outputEndpoints:[0,1,2,3].map(port=>({port,active:true,label:'Out '+port}))},
    graph:{channels:[{id,name:'Vocal'}]},
    raw:{physicalMainOutputs:[0,1],physicalMonitorOutputs:[],externalOutputs},
  });
  const create=({left=2,right=3}={})=>{
    const pendingExternal=new Map([[id,{requestId:'ext-1',epoch,left,right,acked:false}]]);
    let ack,refreshes=0;
    const notices=[];
    const ctx={pendingExternal,deviceVM,stripVM,hardware:current([]),scope:null,
      hardwareOutputPairs:()=>[],stripNamedChoices:()=>[],fieldAttention:{retain(){}},
      status:text=>notices.push(text),nativeToast:text=>notices.push(text),
      backend:{addEventListener:(name,fn)=>{assert.equal(name,'arMixExternalOutputAck');ack=fn;}},
      paintPhysicalOutputs:()=>{++refreshes;},controller:{subscribe(){}},
    };
    const paint=runInNewContext(source.slice(begin,end)+source.slice(ackBegin,ackEnd)+';paintExternalReadback',ctx);
    return {ack:(requestId='ext-1')=>ack({requestId,ok:true}),pendingExternal,
      push:(rows)=>{ctx.hardware=current(rows);paint(ctx.hardware);},
      notices,refreshes:()=>refreshes};
  };
  const row={channelId:id,physicalLeft:2,physicalRight:3,status:'LIVE'};
  const late=create();late.push([row]);
  assert.equal(late.pendingExternal.size,1,'readback alone cannot claim completion');
  late.ack('obsolete');assert.equal(late.pendingExternal.size,1);
  late.ack();
  assert.equal(late.pendingExternal.size,0,'late matching ACK releases the row immediately');
  assert.equal(late.refreshes(),1,'refresh the matrix only when the command settled');
  assert.match(late.notices.at(-1),/verified/);
  const early=create();early.ack();assert.equal(early.pendingExternal.size,1);
  early.push([{...row,physicalLeft:4,physicalRight:5}]);assert.equal(early.pendingExternal.size,1);
  early.push([{...row,status:'PENDING'}]);assert.equal(early.pendingExternal.size,0);
  assert.match(early.notices.at(-1),/awaiting audio callback/);
  const clear=create({left:-1,right:-1});clear.push([row]);clear.ack();
  clear.push(undefined);assert.equal(clear.pendingExternal.size,1,
    'missing external inventory does not prove that an output was cleared');
  clear.push([]);assert.equal(clear.pendingExternal.size,0);
});


test('MAIN and MON disclose cached choices without granting stale device authority',()=>{
    const panel=readFileSync('src/native_mixer/NativeAudioIoPanel.h','utf8');
    const mon=readFileSync('src/native_mixer/NativeSecondaryOutputPanel.h','utf8');
    const main=panel.split('void showQuickMainOutput(')[1].split('const HardwareArtwork*')[0];
    assert.match(main,/routingBank&&routingBank->routingReady\(\)\?busPairs/);
    assert.match(main,/listed=v\.isObject\(\)\?v:inventory/);
    assert.match(main,/deviceChoicesLive&&!inUse,inUse/);
    assert.match(main,/const auto pinned=pinnedMainOutput\(retained,choices\)/);
    assert.match(main,/menu.addItem\(displayOnlyMain,[\s\S]*?false,verifiedOpen\)/);
    assert.match(main,/if\(!deviceChoicesLive\|\|n<1000/);
    assert.match(mon,/if\(readId\.isNotEmpty\(\)\|\|suspended\|\|pending\.id\.isNotEmpty\(\)\)\{showQuickMenu\(\);return;\}/);
    assert.match(mon,/if\(message\.isEmpty\(\)\)\{[\s\S]*?if\(const auto\* list=outputs\.getArray\(\)\)\{[\s\S]*?endpointNames\.clear\(\);/);
    assert.match(mon,/!endpointNames.contains\(selected\)/);
    assert.match(mon,/menu.addItem\(9999,displayName\(selected\)\+statusSuffix\(\),false,ready\)/);
    assert.match(mon,/if\(canChoose&&n>=2&&n<=names\.size\(\)\+1&&safe->token==expectedToken\)/);
});


test('EXT keeps the requested endpoint visible without making an absent endpoint selectable',()=>{
    const bank=readFileSync('src/native_mixer/NativeMixerBank.h','utf8');
    assert.match(bank,/std::none_of\(wasapi.begin\(\),wasapi.end\(\),\[&\]\(const auto& option\)\{return option.id==selectedExt;\}\)/);
    assert.match(bank,/menu.addItem\(45004,selectedExtName[\s\S]*?false,extState=="active"\)/);
    assert.match(bank,/wasapiStart\+int\(i\),label[\s\S]*?current&&extState=="active"\)/);
});

// Only explicit user device Apply can assign an unambiguous active pair.
test('Explicit Apply binds a sole enabled ASIO pair without a second MAIN action',()=>{
 const owner=read('src/NativeDeviceApplyCoordinator.h');
 assert.match(owner,/soleExplicitAsioMainPair\(r,candidate,actual,allowSoleAsioMainPair\)/);
 assert.match(owner,/!explicitPairStillIdentified&&!plan\.returningAsioPins&&/);
 assert.match(owner,/explicitPairStillIdentified=true;\s*phase\("SOLE_ACTIVE_ASIO_MAIN_PAIR"\)/);
 assert.match(owner,/explicitPairStillIdentified\?BindingMode::verifiedMainPinApply/);
 assert.match(main,/bindOpenWasapi,!preserveOutputIntent&&\(!previousMixerBound\|\|/);
});

test('Virtual ASIO notice uses the accepted MAIN pair, not the driver name or an invented speaker',()=>{
 const engine=read('src/LiveAudioEngine.h');
 const proof=engine.split('bool verifiedMainIsVirtualAsio() const')[1].split('// Cold restore')[0];
 assert.match(proof,/nativeBusOutputObserved\(\)/);
 assert.match(proof,/acceptedMainCallbackPair\(\)/);
 assert.match(proof,/isVirtual\(pair\[0\]\)&&isVirtual\(pair\[1\]\)/);
 assert.match(main,/assistantVirtualMainCheckedEpoch_=virtualEpoch/);
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 assert.match(host,/virtual cable, not a speaker/);
});

test('ASIO virtual reset permits one verified physical fallback even while DIRECT clock is authorized',()=>{
 const fallback=main.split('void tryRetainedAsioPhysicalFallback(')[1].split('bool mayOpenAutomaticStandby()')[0];
 assert.match(fallback,/automaticPrimaryFallbackAttempt_==attempt/);
 assert.match(fallback,/retainedAsioPhysicalMainLostToVirtual\(\)/);
 assert.match(fallback,/std::find\(recent.begin\(\),recent.end\(\),e.id\)!=recent.end\(\)/);
 assert.match(fallback,/nativeDeviceRequest\(devices,"Windows Audio",\{\},name/);
 assert.match(fallback,/automaticPrimaryFallbackAttempt_=attempt[\s\S]*?temporaryAsioReturn_\.emplace[\s\S]*?onAction\(request\)/);
 const eligibility=main.split('bool mayTryRetainedAsioPhysicalFallback() const')[1].split('void tryRetainedAsioPhysicalFallback(')[0];
 assert.match(eligibility,/directRouteAuthorized\(\)&&engine_\.hasRetainedUnboundMixer\(\)/);
 assert.match(eligibility,/!operatorOutputMuted_/);
 const picker=main.split('void selectTemporaryStandbyOutput(')[1].split('void requestSecondaryInventory(')[0];
 assert.match(picker,/!engine_\.directRouteAuthorized\(\)\|\|!engine_\.hasBoundMixerRoute\(\)/);
});

test('ASIO4ALL recovery exposes explicit vendor panel and preserves newer offline FX on return',()=>{
 const ready=main.split('bool retainedOfflineAsioPanelReady() const')[1].split('void showAsioControlPanel(')[0];
 assert.match(ready,/logicalMixer_\.loaded\(\)&&!logicalMixer_\.readOnly\(\)/);
 assert.match(ready,/engine_\.retainedNativeEpoch\(\)==retainedOfflineOwnerEpoch_/);
 const panel=main.split('void showAsioControlPanel(')[1].split('void chooseStudioBackup()')[0];
 assert.match(panel,/!retainedOfflineAsioPanelReady\(\)/);
 assert.match(panel,/args.getProperty\("deviceGeneration",\{\}\)!=active.getProperty\("deviceGeneration",\{\}\)/);
 assert.match(panel,/device->showControlPanel\(\)/);
 assert.match(panel,/startOfflineRuntimeRestore\(mode,false,[\s\S]*?pendingLiveApplyLease_\.emplace\(std::move\(lease\)\)/);
 assert.doesNotMatch(panel,/WM_CLOSE|PostMessage/);
 assert.match(main,/q->setProperty\("action","audioDriverPanel"\)[\s\S]*?openAsioPanel=\[safe,request\]/);
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 assert.match(host,/smartIoToast.onUseDevice=\[this\]\{\s*if\(asioRecoveryPanelAccept\)/);
 assert.match(host,/smartIoToast.onManual=\[this\]\{\s*if\(asioRecoveryPanelAccept\)/);
 const toast=read('src/native_mixer/NativeSmartIoToast.h');
 assert.match(toast,/Buka ASIO4ALL/);
 assert.match(toast,/Pilih speaker/);
});

test('Windows first run never treats sole ASIO4ALL or an unproved duplex name as a physical default',()=>{
 const ordering=read('engine/device/AsioPriorityDeviceManager.h');
 assert.doesNotMatch(ordering,/types\.move|scanForDevices/);
 const vendor=read('engine/device/WindowsVendorAsioFirstRun.h');
 assert.match(vendor,/!explicitReturn&&AsioStartupPolicy::isAggregateName/);
 assert.match(vendor,/DN_STARTED/);
 assert.match(vendor,/asioServerInDevicePackage\(package.inf,path\)/);
 const engine=read('src/LiveAudioEngine.h');
 assert.match(engine,/if\(!savedSettings&&!firstRunPlayback\)return "Choose a verified speaker or audio interface"/);
 assert.match(engine,/initialDedicatedAsioMainPhysicalPair\(setup.outputChannels,outs\)/);
 assert.match(engine,/firstRunVendorAsioEpoch_==dryRoutingLab_\.epoch\(\)/);
 const first=main.split('juce::String openFirstRunPlayback()')[1].split('struct LoopbackJob')[0];
 assert.match(first,/WindowsVendorAsioFirstRun::suggest\(duplex\)/);
 assert.match(first,/engine_\.start\(nullptr,false,false,&binding\)/);
 const panel=main.split('void openExplicitAsio4AllPanelAfterFailure(')[1].split('void applyCustomAudioDevice(')[0];
 assert.match(panel,/callAfterDelay\(checkVirtualAccepted\?350:2500/);
 assert.match(panel,/explicitAsioPanelEpoch_==epoch/);
 assert.match(panel,/automaticDriverLifecycleBlocked\(\)/);
 assert.match(panel,/verifiedMainIsVirtualAsio\(\)/);
 assert.match(panel,/safe->onAction\(juce::var\(request.release\(\)\)\)/);
 assert.doesNotMatch(panel,/WM_CLOSE|PostMessage/);
 assert.match(main,/!prepared.requested.assignMain&&prepared.requested.backend=="ASIO"/);
});
