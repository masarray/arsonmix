// SPDX-License-Identifier: AGPL-3.0-only
// First-run is native and one-shot; NEVER an HTML/VB-CABLE name-only fiction.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=path=>readFileSync(new URL('../'+path,import.meta.url),'utf8').replace(/\r\n/g,'\n');
const main=read('src/Main.cpp');
const discovery=read('engine/device/WindowsFirstRunEndpointDiscovery.h');
const policy=read('engine/device/FirstRunEndpointPolicy.h');
test('native first run does not overwrite explicit ASIO, old sessions or user routing',()=>{
  assert.match(main,/saved == nullptr &&[\s\S]*?NativeMixerSessionStore\(settingsDirectory\(\)\)\.exists\(\)/);
  assert.match(main,/startupError_\.isEmpty\(\)\)\s*inspectFirstRunAudio\(\)/);
  assert.match(main,/engine_\.hasPristineStartupMixer\(\)/);
  assert.match(policy,/if \(savedExplicitProfile\) return \{ Outcome::preserveSavedProfile \}/);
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
  // An audible join still requires hardware readback. A disarmed Browser
  // input can be prepared before MAIN arm preflight; Player still needs it.
  assert.match(prepare,/\(\(!browserSource\|\|!disarmed\)&&!verifiedMainPlaybackObserved\(\)\)/);
  assert.match(prepare,/\(!browserSource&&liveOutputArmFault\(false\)\.isNotEmpty\(\)\)/);
  const arm=main.split('void serviceAutomaticMain()')[1].split('void serviceBrowserMediaIntent()')[0];
  assert.match(arm,/!engine_\.verifiedMainPlaybackObserved\(\)/);
  assert.match(arm,/const auto fault=engine_\.liveOutputArmFault\(requireInput\);[\s\S]*?if\(fault\.isNotEmpty\(\)\)\s*\{[\s\S]*?return;[\s\S]*?engine_\.setMonitorEnabled\(true\)/);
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
