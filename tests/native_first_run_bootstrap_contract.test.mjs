// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=path=>readFileSync(new URL('../'+path,import.meta.url),'utf8');
const main=read('src/Main.cpp');
const panel=read('src/native_mixer/NativeAudioIoPanel.h');
const layout=read('src/LiveDryRoutingLab.h');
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
  assert.match(main,/seedStarterInputs",false[\s\S]*?!preserveOutputIntent[\s\S]*?id\.startsWith\("native-io-"\)/);
  assert.match(main,/if\(starterRequested&&smartStarterInputsAllowed\(\)&&engine_\.hasPristineStartupMixer\(\)\)/);
  assert.match(engine,/if\(!hasPristineStartupMixer\(\)\|\|!allOutputsDisarmed\(\)/);
  assert.match(layout,/const bool pair=found==2&&second>=0;/);
  assert.match(layout,/pair\?ids\[1\]:ChannelId\{\},pair\?second:-1/);
  assert.match(layout,/if\(secondPins\)[\s\S]*?inputs\.push_back\(second\)/);
  assert.match(main,/if\(!preserveOutputIntent\|\|previousMonitor\)requestAutomaticMain\(false\)/);
});
