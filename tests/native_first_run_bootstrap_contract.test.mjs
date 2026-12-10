// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=path=>readFileSync(new URL('../'+path,import.meta.url),'utf8').replace(/\r\n/g,'\n');
const main=read('src/Main.cpp');
const panel=read('src/native_mixer/NativeAudioIoPanel.h');
const layout=read('src/LiveDryRoutingLab.h');
const discovery=read('engine/device/WindowsFirstRunEndpointDiscovery.h');
const engine=read('src/LiveAudioEngine.h');

test('SVG setup opens for the unconfigured device and deduplicates distinct recovery episodes',()=>{
  assert.match(main,/startupAudioSetupMissingProfile_=!saved/);
  assert.match(main,/if\(setupNeeded\)\s*nativeMixerHost_->presentAudioIoRecovery\(startupAudioSetupMissingProfile_\)/);
  assert.match(main,/recoveryEpisode!=0&&recoveryEpisode!=nativeSetupRecoveryEpisode_/);
  const show=panel.split('void openForSetup(bool first)')[1].split('void openOutputs()')[0];
  assert.match(show,/open\(\);\s*showAttention\(first\?backend:playback\)/);
  assert.doesNotMatch(show,/onApply|setEnabled|setModal/);
  assert.match(panel,/Timer::callAfterDelay\(4000,[\s\S]*?attentionSerial!=token/);
});
test('suggested first-use device remains a draft and saved routes win',()=>{
  const inspect=main.split('void inspectFirstRunAudio()')[1].split(/\n    (?:void|bool) /)[0];
  assert.match(inspect,/WindowsFirstRunEndpointDiscovery::inspect/);
  assert.doesNotMatch(inspect,/applyCustomAudioDevice|requestAutomaticMain|switchDryRoutingLabSource/);
  assert.match(main,/startupAudioSetupMissingProfile_&&!mixerSessionRecoveryPending_&&[\s\S]*?!engine_\.hasRetainedNativeSession\(\)&&[\s\S]*?!armix::session::NativeMixerSessionStore\(settingsDirectory\(\)\)\.exists\(\)/);
  assert.match(panel,/firstSetupAsioCandidate\(value\)/);
  assert.match(panel,/starterInputs\.isVisible\(\)&&starterInputs\.getToggleState\(\)/);
});
test('explicit Setup Apply alone publishes one starter input transaction before MAIN resumes',()=>{
  assert.match(main,/seedStarterInputs",false[\s\S]*?!preserveOutputIntent[\s\S]*?id\.startsWith\("native-io-"\)\|\|id\.startsWith\("approved-io-"\)/);
  assert.match(main,/if\(starterRequested&&smartStarterInputsAllowed\(\)&&engine_\.hasPristineStartupMixer\(\)\)/);
  assert.match(engine,/if\(!hasPristineStartupMixer\(\)\|\|!allOutputsDisarmed\(\)/);
  assert.match(layout,/const bool pair=found==2&&second>=0;/);
  assert.match(layout,/pair\?ids\[1\]:ChannelId\{\},pair\?second:-1/);
  assert.match(layout,/if\(secondPins\)[\s\S]*?inputs\.push_back\(second\)/);
  assert.match(main,/if\(!preserveOutputIntent\|\|previousMonitor\)requestAutomaticMain\(false\)/);
});
test('CABLE input is proven from MMDevice identity and JUCE before native APPLY',()=>{
  assert.match(discovery,/GetDefaultAudioEndpoint/);
  assert.match(discovery,/EnumAudioEndpoints/);
  assert.match(discovery,/PKEY_DeviceInterface_FriendlyName/);
  assert.match(discovery,/PKEY_AudioEngine_DeviceFormat/);
  assert.match(discovery,/uniqueNativeName = std::count/);
  assert.match(discovery,/contains \(name, L"cable output"\)/);
  assert.match(main,/result\.inspected && d\.mayAttemptApply\(\)/);
  const inspect=main.split('void inspectFirstRunAudio()')[1].split('struct LoopbackJob')[0];
  assert.doesNotMatch(inspect,/applyCustomAudioDevice\s*\(|switchDryRoutingLabSource\s*\(|requestAutomaticMain\s*\(/);
});
test('starter routing is explicit, pristine-only and publishes both mono pins in one native graph revision',()=>{
  const engine=read('src/LiveAudioEngine.h'),lab=read('src/LiveDryRoutingLab.h');
  const gate=main.split('bool smartStarterInputsAllowed()')[1].split('void emitDeviceInventory')[0];
  assert.match(gate,/startupAudioSetupMissingProfile_/);
  assert.match(gate,/!armix::session::NativeMixerSessionStore\(settingsDirectory\(\)\)\.exists\(\)/);
  assert.match(gate,/engine_\.hasPristineStartupMixer\(\)/);
  assert.match(main,/if\(starterRequested&&smartStarterInputsAllowed\(\)&&engine_\.hasPristineStartupMixer\(\)\)/);
  assert.match(engine,/int seedStartupMonoInputs\(\)[\s\S]*?!allOutputsDisarmed\(\)/);
  const seed=lab.split('int seedStartupMonoInputs()')[1].split('NativeBusResult patchNativeInputSource')[0];
  assert.match(seed,/enabledPorts_\[i\]/);
  assert.match(seed,/patchNativeInputSource\(epoch\(\)/);
  assert.match(lab,/second\.inputR=-1;second\.stereo=false;inputs\.push_back\(second\)/);
  assert.match(main,/if\(startupAudioSetupMissingProfile_\)return;/);
  assert.doesNotMatch(main,/SetDefaultEndpoint|setDefaultAudioEndpoint/);
});
test('no-profile startup opens Audio I/O even on a healthy detected endpoint',()=>{
  const gate=main.split('const bool setupNeeded=')[1].split('setProperty("startupAudioSetupRequired"')[0];
  assert.match(gate,/startupAudioSetupMissingProfile_\|\|/);
  assert.match(gate,/startupAudioSetupFailed_&&startupError_\.isNotEmpty\(\)&&!engine_\.directRouteAuthorized\(\)/);
});
test('Browser and Player share silent graph admission before native callback readback',()=>{
  const engine=read('src/LiveAudioEngine.h');
  const prepare=engine.split('NativeBusResult prepareSmartMediaRoute')[1].split('bool soundPadCanTrigger')[0];
  assert.match(prepare,/!allOutputsDisarmed\(\)\|\|!dryRoutingLab_\.ready\(\)/);
  assert.match(prepare,/admitChannelIdFromAcceptedM4[\s\S]*?admitSilentUnpatched=\*\/true/);
  assert.match(prepare,/\bauto\* device=deviceManager_\.getCurrentAudioDevice\(\)/);
  assert.doesNotMatch(prepare,/const\s+auto\* device=/);
  assert.match(prepare,/const int frames=juce::jmax\(32,device->getCurrentBufferSizeSamples\(\)\)/);
  assert.match(prepare,/if\(!dryRoutingLab_\.admitChannelIdFromAcceptedM4\(\s*graphOwned_->count,frames,allOutputsDisarmed\(\),currentOriginalCh1Lease\(\),\s*\/\*admitSilentUnpatched=\*\/true\)\)\s*return rejected;/);
  assert.ok(prepare.indexOf('admitChannelIdFromAcceptedM4')<prepare.indexOf('renderedNativeRevision'));
  assert.match(prepare,/!verifiedMainPlaybackObserved\(\)\|\|\s*liveOutputArmFault\(false\)\.isNotEmpty\(\)/);
  assert.doesNotMatch(prepare,/openSelected|setMonitorEnabled|setOutputMuted/);
  const player=engine.split('juce::String loadPlayerMusic')[1].split('juce::String playerPlay')[0];
  assert.match(player,/prepareSmartMediaRoute\(1\)/);
  assert.doesNotMatch(player,/admitChannelIdFromAcceptedM4/);
  assert.match(main,/prepareSmartMediaRoute\(armix::browser::sourceId\)/);
});

test('first Play waits for the same hardware and song, only once',()=>{
  const retry=main.split('void servicePlayerFirstSound()')[1].split('void playNextMusic')[0];
  for(const contract of [
    /pending\.deviceEpoch!=engine_\.dryRoutingLabEpoch\(\)/,
    /pending\.expiresAt<=monotonicMilliseconds\(\)/,
    /playerLibrary_\[static_cast<std::size_t>\(playerSelected_\)\]!=pending\.file/,
    /operatorOutputMuted_/,
    /if\(!engine_\.smartMediaRouteReadbackReady\(\)\)return;\s*[\s\S]*?playerFirstSound_\.reset\(\);\s*playSelectedMusic\(false\)/,
    /deferFirstSound&&!hasCurrent&&!operatorOutputMuted_/,
  ])assert.match(retry,contract);
  for(const action of ['playerStop','playerPause'])
    assert.ok(main.includes('if(action=="'+action+'") {\n            playerFirstSound_.reset();'));
});

test("ASIO artwork is optional, registered locally and never opens a driver",()=>{
 const art=read('engine/device/RegisteredAsioArtworkWin.h');
 assert.match(art,/AsioRegistryIdentityProbe::resolve/);
 assert.match(art,/ExtractIconExW/);
 assert.match(art,/DRIVE_FIXED/);
 assert.doesNotMatch(art,/CoCreateInstance|LoadLibrary|https?:\/\//);
 assert.match(main,/asioArtworkCache_\.size\(\)<32/);
 const bridge=read('web/approved-native-bridge.js');
 assert.match(bridge,/arMixAsioArtworkResult/);
 assert.match(bridge,/identity\.dataset\.driverName===result\.name/);
});

test('startup reveal preserves the native workspace and WebView frame gates',()=>{
  const timer=main.split('void timerCallback() override\n    {\n#if defined(ARMIX_NATIVE_MIXER_PRIMARY)')[1];
  assert.ok(timer,'native timer entry must exist');
  const native=timer.split('#endif')[0];
  assert.match(native,/nativeMixerHost_->nativeSurface\(\)\.visibleStrips\(\) > 0/);
  assert.match(native,/workspaceAvailable && nativeStartupWorkspaceStaged_ && !startupIsolatedRestorePending_/);
  assert.match(native,/guiReadyTick_ >= 8000u[\s\S]*?if \(ready \|\| graceExpired\)/);
  assert.match(native,/presentAudioIoRecovery[\s\S]*?startupPresentationReleased_ = true[\s\S]*?onStartupStage_ \(2\)/);
  assert.doesNotMatch(native,/browser_\.|evaluateJavascript/);
  const webview=timer.split('#if !defined(ARMIX_NATIVE_MIXER_PRIMARY)\n        if (!browser_.loaded')[1];
  assert.ok(webview,'WebView-only startup gate must exist');
  const webGate=webview.split('#endif')[0];
  assert.match(webGate,/!updaterProbeMode_ && browser_\.loaded && !startupPresentationReleased_/);
  assert.match(webGate,/requestAnimationFrame\(\(\) => requestAnimationFrame\(\(\) =>[\s\S]*?arMixStartupFramePresented/);
  assert.match(webGate,/startupPresentationRequestTick_ >= 1000u[\s\S]*?STARTUP_GUI_REVEAL_WITHOUT_FRAME_RECEIPT/);
  assert.match(main,/withEventListener \("arMixStartupFramePresented"[\s\S]*?if \(!startupPresentationRequested_ \|\| startupPresentationReleased_[\s\S]*?STARTUP_FRAME_RECEIPT[\s\S]*?onStartupStage_ \(2\)/);
});
