// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=path=>readFileSync(new URL('../'+path,import.meta.url),'utf8').replace(/\r\n/g,'\n');
const main=read('src/Main.cpp');
const panel=read('src/native_mixer/NativeAudioIoPanel.h');
const layout=read('src/LiveDryRoutingLab.h');
const discovery=read('engine/device/WindowsFirstRunEndpointDiscovery.h');
const policy=read('engine/device/FirstRunEndpointPolicy.h');
test('Windows onboarding never replaces a saved profile or auto-patches an old mixer',()=>{
  assert.match(main,/if\(startupAudioSetupMissingProfile_\) \{\s*if\(!armix::session::NativeMixerSessionStore\(settingsDirectory\(\)\)\.exists\(\)\)\s*\{\s*startupError_=openFirstRunPlayback\(\);/);
  assert.match(main,/else\s*\{\s*\(void\)engine_\.start\(nullptr,false,true\);\s*startupError_="Choose an output to reconnect the saved mixer"/);
  assert.match(main,/startupError_ = engine_\.start \(saved\.get\(\)\)/);
  assert.match(policy,/if \(savedExplicitProfile\) return \{ Outcome::preserveSavedProfile \}/);
});
test('first sound pins physical Windows playback before and after opening, with no capture',()=>{
  assert.match(discovery,/GetDefaultAudioEndpoint/);
  assert.match(discovery,/EnumAudioEndpoints/);
  assert.match(discovery,/!juceCaptureNames\.empty\(\) &&\s*!scan \(enumerator\.Get\(\), eCapture/);
  assert.match(discovery,/PKEY_DeviceInterface_FriendlyName/);
  assert.match(discovery,/PKEY_AudioEngine_DeviceFormat/);
  assert.match(discovery,/uniqueNativeName = std::count/);
  assert.match(policy,/ep\.kind == Kind::physical/);
  const open=main.split('juce::String openFirstRunPlayback()')[1].split('struct LoopbackJob')[0];
  assert.match(open,/Discovery::inspect\(\{\},renders\)/);
  assert.match(open,/Guard::RenderSelection binding\{selected\.renderName,selected\.renderId\}/);
  assert.match(open,/engine_\.start\(nullptr,false,false,&binding\)/);
  const wasapi=open.split('std::vector<std::wstring> renders;')[1];
  assert.doesNotMatch(wasapi,/seedStartupMonoInputs|switchDryRoutingLabSource|setMonitorEnabled|deviceSettingsDirty_/);
  const engine=read('src/LiveAudioEngine.h');
  const start=engine.split('juce::String start (const juce::XmlElement* savedSettings')[1].split('bool savedAsioStartupRetryAvailable')[0];
  assert.match(start,/firstRunSetup\.setAttribute\("deviceType","Windows Audio"\)/);
  assert.match(start,/firstRunSetup\.setAttribute\("audioDeviceInChans","0"\)/);
  assert.match(start,/initialise \(firstRunPlayback \? 0 : 2, 2, savedSettings, !savedRoute\)/);
  const verify=[...start.matchAll(/WasapiEndpointIdentityGuard::verifyRender\(/g)].map(m=>m.index);
  const initialise=start.indexOf('auto error = deviceManager_.initialise');
  assert.equal(verify.length,2);
  assert.ok(verify[0]<initialise && initialise<verify[1] && verify[1]<start.indexOf('if (!approveDirectRoute'));
});
test('queued explicit Apply is serviced before passive recovery and persistence',()=>{
  for(const service of ['serviceAsioMixerRestart','serviceStartupAsioRetry','serviceWasapiDeviceContinuity'])
    assert.ok(main.includes('void '+service+'() {\n        if(pendingDeviceApply_)return;'));
  assert.match(main,/void serviceDirectRestore\(\) \{\s*#if[^\n]+\n\s*if\(awaitAsioReturnConsent\(\)\)return;\s*#endif\s*if\(pendingDeviceApply_\)return;[\s\S]*?deviceApply_.tryBegin/);
  assert.match(main,/void persistApprovedAudioSettings\(bool shutdown\)[\s\S]*?if\(pendingDeviceApply_&&!shutdown\)return;/);
});
test('starter routing is explicit, pristine-only and publishes both mono pins in one native graph revision',()=>{
  const engine=read('src/LiveAudioEngine.h'),lab=read('src/LiveDryRoutingLab.h');
  const gate=main.split('bool smartStarterInputsAllowed()')[1].split('void emitDeviceInventory')[0];
  assert.match(gate,/startupAudioSetupMissingProfile_/);
  assert.match(gate,/!armix::session::NativeMixerSessionStore\(settingsDirectory\(\)\)\.exists\(\)/);
  assert.match(gate,/engine_\.hasPristineStartupMixer\(\)/);
  assert.match(main,/if\(starterRequested&&smartStarterInputsAllowed\(\)&&engine_\.hasPristineStartupMixer\(\)\)/);
  assert.match(engine,/int seedStartupMonoInputs\(bool verifiedMicOneOnly=false\)[\s\S]*?!allOutputsDisarmed\(\)/);
  const seed=lab.split('int seedStartupMonoInputs(bool verifiedMicOneOnly=false)')[1].split('NativeBusResult patchNativeInputSource')[0];
  assert.match(seed,/enabledPorts_\[i\]/);
  assert.match(seed,/patchNativeInputSource\(epoch\(\)/);
  assert.match(lab,/second\.inputR=-1;second\.stereo=false;inputs\.push_back\(second\)/);
  assert.match(main,/if\(startupAudioSetupMissingProfile_&&!saveVerifiedFirstRun\)return;/);
  assert.doesNotMatch(main,/SetDefaultEndpoint|setDefaultAudioEndpoint/);
});
test('verified first-run playback needs no setup click and only narrates a verified MAIN arm',()=>{
  const gate=main.split('const bool setupNeeded=')[1].split('setProperty("startupAudioSetupRequired"')[0];
  assert.match(gate,/!firstOutputAlreadySelected\|\|savedMixerNeedsDevice/);
  assert.match(main,/firstOutputAlreadySelected=firstRunPlaybackReady_&&engine_\.directRouteAuthorized/);
  const firstOpen=main.split('juce::String openFirstRunPlayback()')[1].split('struct LoopbackJob')[0];
  assert.match(firstOpen,/if\(firstRunPlaybackReady_\)\s*\{[\s\S]*?requestAutomaticMain\(false\)/);
  const narration=main.split('void serviceFirstPlaybackToast()')[1].split('juce::String openFirstRunPlayback')[0];
  assert.match(narration,/isMonitorEnabled\(\)[\s\S]*?verifiedMainPlaybackObserved\(\)[\s\S]*?showFirstPlaybackDevice\(label,true\)/);
  assert.match(main,/if\(setupNeeded\)\{\s*startupAudioSetupPresented_=nativeMixerHost_->offerStartupAudioSetup\(\)/);
  assert.match(gate,/startupAudioSetupFailed_&&startupError_\.isNotEmpty\(\)&&!engine_\.directRouteAuthorized\(\)/);
});
test('cold WASAPI media-only checkpoint uses verified selected stereo and unresolved remap still gets help',()=>{
  const engine=read('src/LiveAudioEngine.h'),policy=read('src/NativeMixerSessionDocument.h');
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const startup=main.split('bool selectedOutputOnlyStartup=false;')[1].split('Cold saved ASIO session')[0];
  assert.match(startup,/startupOnSavedDevice&&allowDeferredStartup&&bindingMode==MixerBindingMode::exact/);
  assert.match(startup,/checkpoint\.source==Recovery::Source::head&&!firstBinding&&engine_\.hasPristineStartupMixer\(\)/);
  assert.match(startup,/current.callbackInputs==0&&verifiedColdMachineWasapiStereo\(\)[\s\S]*?projectColdWasapiMediaMain/);
  const machine=main.split('bool verifiedColdMachineWasapiStereo()')[1].split('juce::String restoreSavedMixerSession')[0];
  assert.match(machine,/verifiedWasapiSetup_[\s\S]*?verifiedColdWasapiMediaStarter\(\)[\s\S]*?matchesPinnedWasapiReadback/);
  assert.match(main,/error\.startsWith\("NEEDS_REMAP: "\)&&startupEpoch==engine_\.dryRoutingLabEpoch\(\)&&\s*startupWorkspace==workspaceGeneration_&&verifiedColdMachineWasapiStereo\(\)/);
  assert.match(main,/startupBrowserFallbackCurrent\(\)&&!startupBrowserFallback_->narrated&&\s*!operatorOutputMuted_&&!masterMuted&&engine_\.isMonitorEnabled\(\)&&outputSignal&&\s*nativeMixerHost_->startupMediaFallbackSpeech\(temporaryFx\)/);
  assert.match(main,/requestAutomaticMain\(!savedMainRequested && !selectedOutputOnlyStartup/);
  const verified=engine.split('bool verifiedColdWasapiMediaStarter()')[1].split('bool verifiedColdAsioMediaStarter()')[0];
  assert.match(verified,/current->sameEndpoints\(accepted\)[\s\S]*?current->samePinLayout\(accepted\)[\s\S]*?!current->inputs\.isZero\(\)/);
  assert.doesNotMatch(verified,/openSelected|startUnpatched|setMonitorEnabled/);
  const project=policy.split('static bool projectColdWasapiMediaMain')[1].split('static bool physicalMainLostToVirtualReset')[0];
  assert.match(project,/!selectedStereoVerified[\s\S]*?!mediaOnlyFallbackDocument\(doc,true\)/);
  assert.match(project,/doc\.binding=live;\s*doc\.request\.physicalInputs=0;\s*doc\.outputs=\{2,0,1,-1,-1,false\};/);
  assert.doesNotMatch(project,/doc\.resumeMain\s*=|doc\.masterMute\s*=|doc\.request\.sources\s*=/);
  assert.match(main,/mainExpected=\(savedMixerNeedsDevice&&!startupBrowserFallbackCurrent\(\)\)\|\|/);
  const offer=host.split('bool offerStartupAudioSetup()')[1].split('bool offerAudioIoRecovery')[0];
  assert.match(offer,/if\(!smartIoToast\.recoveryShowing\(\)\)return false;\s*smartIoStartup=true;/);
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
  assert.match(prepare,/\(!disarmed&&!verifiedMainPlaybackObserved\(\)\)/);
  assert.match(prepare,/\(!browserSource&&!disarmed&&liveOutputArmFault\(false\)\.isNotEmpty\(\)\)/);
  const arm=main.split('void serviceAutomaticMain()')[1].split('void serviceBrowserMediaIntent()')[0];
  assert.match(arm,/!engine_\.verifiedMainPlaybackObserved\(\)/);
  assert.match(arm,/const auto fault=engine_\.liveOutputArmFault\(requireInput\);[\s\S]*?if\(fault\.isNotEmpty\(\)\)\s*\{[\s\S]*?return;[\s\S]*?engine_\.setMonitorEnabled\(true\)/);
  assert.doesNotMatch(prepare,/openSelected|setMonitorEnabled|setOutputMuted/);
  const player=engine.split('juce::String loadPlayerMusic')[1].split('juce::String playerPlay')[0];
  assert.match(player,/prepareSmartMediaRoute\(1\)/);
  assert.doesNotMatch(player,/admitChannelIdFromAcceptedM4/);
  assert.match(main,/prepareSmartMediaRoute\(armix::browser::sourceId\)/);
});

test('first Play and CURRENT resume persist through transient route admission',()=>{
  const engine=read('src/LiveAudioEngine.h');
  const retry=main.split('void servicePlayerFirstSound()')[1].split('void playNextMusic')[0];
  const current=main.split('void playCurrentMusic(')[1].split('void playTransportMusic()')[0];
  const transport=main.split('void playTransportMusic()')[1].split('void servicePlayerFirstSound()')[0];
  assert.match(current,/engine_\.playerPlay\(\)[\s\S]*?else if\(deferFirstSound\)deferPlayerFirstSound\(playerCurrent_,true\)/);
  assert.match(transport,/resumeCurrentOnPlay[\s\S]*?playCurrentMusic\(\)/);
  for(const contract of [
    /pending\.deviceEpoch!=engine_\.dryRoutingLabEpoch\(\)/,
    /pending\.workspace!=workspaceGeneration_/,
    /now<pending\.nextTry/,
    /pending\.resumeCurrent\?playerCurrent_:playerSelected_/,
    /playerLibrary_\[static_cast<std::size_t>\(index\)\]!=pending\.file/,
    /operatorOutputMuted_/,
    /!engine_\.smartMediaRouteReadbackReady\(\)\)return;[\s\S]*?playerFirstSound_\.reset\(\);[\s\S]*?if\(retry\.resumeCurrent\)\{playCurrentMusic\(false\);[\s\S]*?else playSelectedMusic\(false\)/,
    /smartMediaRouteRetryable\(playerError_\.toStdString\(\)\)[\s\S]*?playerFirstSound_=retry;/,
    /deferFirstSound&&!hasCurrent\)deferPlayerFirstSound\(playerSelected_,false\)/,
  ])assert.match(retry,contract);
  const admit=engine.split('bool smartMediaRouteReadbackReady()')[1].split('LiveDryRoutingLab::NativeBusResult prepareSmartMediaRoute')[0];
  assert.match(admit,/!dryRoutingLab_\.channelIdPhysicalPcmActive\(\)\)return allOutputsDisarmed\(\)&&dryRoutingLab_\.ready\(\)/);
  assert.doesNotMatch(admit,/liveOutputArmFault|setMonitorEnabled|setOutputMuted/);
  const play=engine.split('juce::String playerPlay()')[1].split('bool setPlayerPitchTempo')[0];
  assert.match(play,/!smartMediaRouteReadbackReady\(\)\)return "MEDIA_ROUTE_NOT_READY"/);
  assert.match(play,/liveOutputArmFault\(false\)\.isNotEmpty\(\)/);
  for(const action of ['playerStop','playerPause'])
    assert.ok(main.includes('if(action=="'+action+'") {\n            playerFirstSound_.reset();'));
  assert.match(main,/if\(playerPendingIndex_>=0\|\|\(automatic&&playerFirstSound_\)\)return;\s*playerFirstSound_\.reset\(\)/);
  assert.match(main,/if\(playerFirstSound_&&!playerFirstSound_->resumeCurrent\)playerFirstSound_\.reset\(\)/);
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
  assert.match(native,/startupPresentationReleased_ = true[\s\S]*?onStartupStage_ \(2\)/);
  assert.doesNotMatch(native,/presentAudioIoRecovery|openAudioIo/);
  assert.doesNotMatch(native,/browser_\.|evaluateJavascript/);
  const webview=timer.split('#if !defined(ARMIX_NATIVE_MIXER_PRIMARY)\n        if (!browser_.loaded')[1];
  assert.ok(webview,'WebView-only startup gate must exist');
  const webGate=webview.split('#endif')[0];
  assert.match(webGate,/!updaterProbeMode_ && browser_\.loaded && !startupPresentationReleased_/);
  assert.match(webGate,/requestAnimationFrame\(\(\) => requestAnimationFrame\(\(\) =>[\s\S]*?arMixStartupFramePresented/);
  assert.match(webGate,/startupPresentationRequestTick_ >= 1000u[\s\S]*?STARTUP_GUI_REVEAL_WITHOUT_FRAME_RECEIPT/);
  assert.match(main,/withEventListener \("arMixStartupFramePresented"[\s\S]*?if \(!startupPresentationRequested_ \|\| startupPresentationReleased_[\s\S]*?STARTUP_FRAME_RECEIPT[\s\S]*?onStartupStage_ \(2\)/);
});


test('a device arriving after a failed pristine startup can recover only through the existing playback opener',()=>{
  const service=main.split('void serviceFirstRunPlaybackArrival()')[1].split('// A real OS arrival')[0];
  assert.match(service,/firstPlaybackArrival/);
  assert.match(service,/!engine_\.hasBoundMixerRoute\(\)/);
  assert.match(service,/!engine_\.hasRetainedNativeSession\(\)/);
  assert.match(service,/logicalMixer_\.loaded\(\)\|\|armix::session::NativeMixerSessionStore/);
  assert.match(service,/!operatorOutputMuted_/);
  assert.match(service,/deviceApply_\.tryBegin\(NativeDeviceApplyCoordinator::Purpose::wasapiRecovery\)/);
  assert.match(service,/deviceArrivalAt_=0;[\s\S]*armStartupDeviceOpen\(\)/);
  assert.match(service,/firstRunPlaybackArrivalAllowed_&&!pendingDeviceApply_/);
  assert.match(service,/startupError_=openFirstRunPlayback\(\)/);
  assert.doesNotMatch(service,/deviceSettingsDirty_|requestAutomaticMain|prepareSmartMediaRoute|restoreSavedMixerSession/);
  const apply=main.split('void applyCustomAudioDevice(')[1];
  assert.match(apply,/firstRunPlaybackArrivalAllowed_=false;\s*pendingDeviceApply_/);
  assert.match(apply,/firstRunPlaybackArrivalAllowed_=false;\s*const auto& typeName/);
});


test('Smart I/O toast is driven by exact output and UI Apply receipts, not a fake success timer',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const ack=host.split('void deviceApplyAck(')[1].split('void showFirstPlaybackDevice')[0];
  assert.match(ack,/requestId[\s\S]*?smartIoRequest/);
  assert.match(ack,/acceptedByPanel/);
  assert.match(ack,/ACCEPTED_LIVE[\s\S]*?driverReadbackStale[\s\S]*?authorized/);
  assert.match(ack,/mixerBound[\s\S]*?outputMuted[\s\S]*?if\(live\)\{[\s\S]*?setSmartIoPlaybackDevice\(output,MixerAudioStatus::running\)/);
  assert.doesNotMatch(ack,/Stage::routeReady|Stage::deviceReady|Audio belum jalan/);
  const timer=toast.split('void timerCallback() override {')[1].split('void visibilityChanged()')[0];
  assert.doesNotMatch(timer,/phase\s*=\s*Stage::(?!standby)|present\(/);
  assert.match(toast,/setInterceptsMouseClicks\(false,true\)/);
  const panelBounds=toast.split('panelBounds() const noexcept')[1].split('artworkBounds() const noexcept')[0];
  assert.doesNotMatch(panelBounds,/visibility|pose|elapsed/);
  assert.match(timer,/repaint\(robotRepaintBounds\(\)\)/);

  assert.match(toast,/smart_io_audio_interface_pngSize/);
  assert.match(toast,/smart_io_robo_pet_pngSize/);
  assert.match(toast,/smart_io_robo_pet_front_pngSize/);
  assert.match(toast,/if\(blend.mirror\)[\s\S]*?AffineTransform::scale\(-1.f,1.f\)/);
  assert.match(toast,/paintFace\(g,sideBox,stage,mirroredPose,false\);[\s\S]*?g.drawImage\(product/);
  assert.doesNotMatch(toast,/Maono|PS22|verifiedPs22/i);
  const motion=read("src/native_mixer/SmartIoRobotMotion.h");
  assert.match(motion,/blinkWidth[\s\S]*?gazeWidth[\s\S]*?moodWidth[\s\S]*?headCycle/);
  assert.match(toast,/g.drawImage\(front,headBox\)[\s\S]*?reduceClipRegion\(headBox[\s\S]*?sideBox=headBox.withHeight/);
  assert.doesNotMatch(toast,/AffineTransform::rotation/);
  assert.match(toast,/reduceClipRegion\(front\?frontGlass:sideGlass\)[\s\S]*?fillEllipse[\s\S]*?strokePath\(smile[\s\S]*?fillPath\(outer\)/);
  const first=main.split('void serviceFirstPlaybackToast()')[1].split('juce::String openFirstRunPlayback')[0];
  assert.match(first,/dryRoutingLabEpoch[\s\S]*?directRouteAuthorized[\s\S]*?showFirstPlaybackDevice/);
});

test('physical ASIO recommendation is a fresh-inventory draft only',()=>{
  const evidence=read('engine/device/WindowsVendorAsioFirstRun.h');
  assert.match(evidence,/DIGCF_PRESENT/);
  assert.match(evidence,/DN_STARTED/);
  assert.match(evidence,/DEVPKEY_Device_ContainerId/);
  assert.match(evidence,/SetupGetInfDriverStoreLocationW/);
  assert.match(evidence,/asioServerInDevicePackage/);
  assert.doesNotMatch(evidence,/CoCreateInstance|LoadLibrary/);
  assert.match(panel,/suggestion==firstSetupAsioCandidate\(inventory\)/);
  assert.match(panel,/preserveEndpoint[\s\S]*?endpoints\(false,&draft\)/);
});

test('Smart I/O recovery suggests but does not open a different physical output',()=>{
  const collect=main.split('juce::var collectDeviceInventory(')[1].split('void emitDeviceInventory(')[0];
  assert.match(collect,/!engine_\.directRouteAuthorized\(\)[\s\S]*?suggestRecoveryRender[\s\S]*?recoveryOutputSuggestion/);
  assert.doesNotMatch(collect,/openSelectedAudioDevice|requestAutomaticMain|deviceSettingsDirty_/);
  assert.match(panel,/recoveryPanel\?recoveryOutputCandidate/);
  assert.match(panel,/Use this output/);
  assert.match(panel,/suggestedRenderId[\s\S]*?onApply\(request\)/);
  const apply=main.split('void applyCustomAudioDevice(')[1].split('void chooseImport')[0];
  assert.match(apply,/Apply::verifySuggestedRender\(prepared.requested\)[\s\S]*?armExplicitDeviceTransaction/);
  assert.match(apply,/if\(ok&&\(id.startsWith\("native-io-"\)\|\|id.startsWith\("recover-pick-"\)\)[\s\S]*?rememberSmartIoOutput/);
  const coordinator=read('src/NativeDeviceApplyCoordinator.h');
  assert.match(coordinator,/VERIFY_READBACK[\s\S]*?verifySuggestedRender\(r\)[\s\S]*?BIND_MIXER/);
  assert.match(main,/void serviceRetainedDeviceArrival\(\)\s*\{\s*if\(!deviceArrivalAt_\|\|pendingDeviceApply_\)return/);
});

test('floating assistant has an idle state, drag-and-close hit targets and a manual reopen',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  assert.match(host,/smartIoToast.setOverlayAvailable\(nativeSelected/);
  assert.match(host,/const auto safeBody=area\.withTrimmedTop/);
  assert.match(host,/getLocalArea\(&bank,bank\.pinnedMainColumn\(\)\)/);
  assert.match(host,/leftDock:leftOfMain/);
  assert.doesNotMatch(toast,/idleDelayMs|idleFadeMs|surfaceAlpha/);
  const speechPaint=toast.split('void paintFrame(')[1].split('bool systemAllowsNarrationMotion')[0];
  assert.match(speechPaint,/smartIoBubblePose\(age,narrationMotionEnabled\)[\s\S]*?bubbleTailY\(\)[\s\S]*?AffineTransform::scale/);
  assert.match(speechPaint,/drawNarrationSkin[\s\S]*?narrationLayout\.draw/);
  assert.doesNotMatch(speechPaint,/TransparencyLayer|pose\.alpha|setOpacity/);
  assert.match(toast,/ColourGradient\(juce::Colour\(0xff182f42\),x,y,\s*juce::Colour\(0xff0a1521\)/);
  assert.match(toast,/SPI_GETCLIENTAREAANIMATION/);
  assert.match(toast,/if\(needsNarrationEntranceRepaint\(elapsed\)\)\s*repaint\(narrationRepaintBounds\(\)\)/);
  assert.match(toast,/if\(narrationBounds.isEmpty\(\)\|\|narrationEntranceSettled\)return false;[\s\S]*?narrationEntranceSettled=elapsed>=speechEntranceMs;[\s\S]*?setBubbleControlAlpha\(1.f\);\s*return true;/);
  assert.match(toast,/ColourGradient\(juce::Colour\(0xff182f42\)/);
  assert.match(host,/smartIoToast\.placeIn\(petArea,toastWidth\)/);
  assert.match(toast,/relative\{1\.f,1\.f\}/);
  assert.match(toast,/positionFile\.replaceWithText/);
  assert.match(main,/!endpointLost[\s\S]*?state\.getProperty\("outputDevice"/);
  assert.match(toast,/g.setOpacity\(1.f\);\s*g.drawImage\(product/);
  assert.match(host,/menu.addItem\(22,"Show Audio Asistant"\)/);
  assert.match(host,/result==22\)\{\s*safe->resized\(\);[^\n]*\s*safe->smartIoToast.showAssistant\(true\);/);
  assert.match(host,/preferredPetArea.getWidth\(\)>=NativeSmartIoToast::minimumWidth[\s\S]*?preferredPetArea:safeBody/);
  const availability=toast.split('void setOverlayAvailable(bool available)')[1].split('void showAssistant(')[0];
  assert.doesNotMatch(availability,/clearStatus|speechQueue.clear/);
  assert.match(toast,/if\(!hasPresented\)\{hasPresented=true;clearStatus\(\);\}/);
  assert.match(toast,/if\(overlayAvailable&&!dismissed&&desktopOwner&&isOnDesktop\(\)\)startTimer\(500\)/);
  assert.match(toast,/if\(recoverPosition\)\{[\s\S]*?if\(isOnDesktop\(\)&&fallbackParent\)restoreEmbeddedAssistant\(\)/);
  assert.match(toast,/void restoreEmbeddedAssistant\(\)[\s\S]*?removeFromDesktop\(\)[\s\S]*?parent->addChildComponent\(\*this\)/);
  assert.match(toast,/close.onClick=\[this\]\{closeChatBubble\(\);\}/);
  const dismiss=toast.split('void closeChatBubble()')[1].split('void resized()')[0];
  assert.match(dismiss,/bubbleDismissed=true;/);
  assert.doesNotMatch(dismiss,/dismissed=true|setVisible|syncVisibility|stopTimer|clearStatus/);
  assert.match(toast,/drawCurrentRobot\(g\);\s*if\(bubbleDismissed\)return;/);
  assert.match(toast,/close.setVisible\(!bubbleDismissed&&!narrationBounds.isEmpty\(\)\)[\s\S]*?grip.setSurfaces\(artworkBounds\(\).toFloat\(\),\{\}\)/);
  assert.match(toast,/void activateSpeech\([\s\S]*?bubbleDismissed=false;dismissedHint.clear\(\)/);
  assert.match(toast,/overlayAvailable&&!dismissed/);
  assert.match(toast,/phase=Stage::standby/);
  assert.match(toast,/elapsed>=life\)\{\s*if\(isNarration\(phase\)\|\|idleInfoCanExpire\(\)\)closeChatBubble\(\);[\s\S]*?phase=Stage::standby;[\s\S]*?speechQueue.pop\(now\)/);
  assert.match(toast,/return dx\*dx\+dy\*dy<=144.f/);
  assert.doesNotMatch(toast,/dispatchAudioIo|dispatchFile|onApply|beginManualAudioSetup/);
});

test('runtime disconnect offers explicit robot actions without opening full Audio I/O',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const branch=main.split('else if(recoveryEpisode!=0&&recoveryEpisode!=nativeSetupRecoveryEpisode_')[1].split('// Observe only a live')[0];
  assert.match(branch,/const bool openedUnbound=engine_\.directRouteAuthorized\(\)&&!engine_\.hasBoundMixerRoute\(\)&&!callbackFault;/);
  assert.match(branch,/if\(openedUnbound&&retainedOfflineAsioPanelReady\(\)&&[\s\S]*?startsWithIgnoreCase\("ASIO4ALL"\)\)[\s\S]*?setProperty\("action","audioDriverPanel"\)[\s\S]*?setProperty\("deviceGeneration",active\.getProperty\("deviceGeneration",\{\}\)\)[\s\S]*?openAsioPanel=\[safe,request\]\{if\(safe!=nullptr\)safe->onAction\(request\);\};/);
  assert.match(branch,/if\(nativeMixerHost_->offerAudioIoRecovery\(recoveryEpisode,openedUnbound,std::move\(openAsioPanel\)\)\)\s*nativeSetupRecoveryEpisode_=recoveryEpisode;/);
  assert.doesNotMatch(branch,/presentAudioIoRecovery|applyCustomAudioDevice/);
  const present=host.split('bool offerAudioIoRecovery(')[1].split('void clearAudioIoRecovery')[0];
  assert.match(present,/!assistantHostShowing\(\)[\s\S]*?!smartIoToast.isShowing\(\)\)return false;[\s\S]*?smartIoRecoveryEpisode=episode;/);
  assert.match(present,/if\(primaryOpenedUnbound\)\{\s*if\(openAsioPanel\)\{\s*asioRecoveryPanelAccept=std::move\(openAsioPanel\);\s*smartIoToast\.offerAsioRecoveryPanel\(\);\s*\}else\s*\{\s*smartIoSwitchAwaitingConsent=true;\s*smartIoToast\.offerDeviceSwitch\(\);\s*\}\s*\}else requestRecoveryStandbyOutputs\(\);/);
  assert.doesNotMatch(present,/nativeActive\(|showAssistant\(|openAudioIo|presentAudioIoRecovery|audioDeviceApply/);
  const use=host.split('void useSmartIoRecoveryOutput(')[1].split('bool showSmartIoToast')[0];
  assert.match(use,/const auto select=\[safe,episode,outputs,token,scope\][\s\S]*?standbyRecoverySelect[\s\S]*?dispatchFile/);
  assert.match(use,/outputs\[i\]\.toString\(\)==recommended\)\{select\(i\+1\);return;\}/);
  assert.match(use,/smartIoToast.showChoices\([\s\S]*?,select\)/);
  assert.doesNotMatch(use,/nativeDeviceRequest|audioDeviceApply|presentAudioIoRecovery/);
  const apply=main.split('void selectTemporaryStandbyOutput(')[1].split('void requestSecondaryInventory(')[0];
  assert.match(apply,/secondaryInventoryRevision_==playbackTopologyRevision[\s\S]*?tryTemporaryStandbyEndpoint/);
  assert.match(apply,/if\(exact&&!accepted&&!automaticDriverLifecycleBlocked\(\)\)[\s\S]*?nativeDeviceRequest[\s\S]*?suggestedRenderId[\s\S]*?if\(primaryRequest.isObject\(\)\)onAction\(primaryRequest\)/);
  assert.doesNotMatch(apply,/openSelectedAudioDevice|standbyPreferenceFile/);
  assert.match(host,/smartIoToast\.onManual=\[this\][\s\S]*?presentAudioIoRecovery\(\)/);
  assert.match(toast,/mixer\.smartIo\.useDevice[\s\S]*?mixer\.smartIo\.manual/);
});

test('Assistant refreshes output discovery after topology changes without opening Audio I/O',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const service=main.split('void serviceAssistantPlaybackInventory()')[1].split('// No-profile Windows startup')[0];
  assert.match(service,/playbackTopologyRevision[\s\S]*?now-assistantPlaybackChangedAt_<550u/);
  assert.match(service,/collectDeviceInventory\(false,true\)[\s\S]*?playbackTopologyRevision\(\)!=revision/);
  assert.match(host,/requestAssistantStartupInventory\(true\)/);
  assert.match(host,/topology!=inventory.getProperty\("playbackTopology",\{\}\)/);
  assert.match(host,/refreshAssistantRecoveryPlayback[\s\S]*?requestRecoveryStandbyOutputs\(\)/);
  assert.doesNotMatch(service,/openSelectedAudioDevice|\.start\(|presentAudioIoRecovery/);
});

test('Automatic standby only reuses a previously accepted endpoint ID and preserves primary intent',()=>{
  const standby=main.split('bool mayOpenAutomaticStandby()')[1].split('void serviceStartupSecondaryPreparation()')[0];
  assert.match(standby,/!operatorOutputMuted_[\s\S]*?!engine_\.directRouteAuthorized\(\)&&engine_\.wantsMainContinuation\(\)[\s\S]*?engine_\.discardPlaybackSupported\(\)/);
  assert.match(standby,/now-automaticStandbyEligibleAt_<1800u/);
  assert.match(standby,/std::find\(recent\.begin\(\),recent\.end\(\),inventory.recommendedRecoveryId\)==recent.end\(\)[\s\S]*?tryTemporaryStandbyEndpoint/);
  assert.doesNotMatch(standby,/applyCustomAudioDevice|standbyPreferenceFile|setOutputMuted/);
  assert.match(main,/standbyOutputStatus\(\)=="Connected"[\s\S]*?narrateAutomaticStandby\(automaticStandbyEndpoint_\)/);
});

test('Assistant uses the same Apply with starter capture consent, without opening the full pane',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const use=host.split('void chooseStartupAudioDevice(')[1].split('void useSmartIoRecoveryOutput()')[0];
  assert.match(use,/generation!=inventory[\s\S]*?nativeDeviceRequest\(inventory,choice.backend,choice.capture,choice.playback,0.,0,id,safe->smartIoStartup\)/);
  assert.doesNotMatch(use,/presentAudioIoRecovery|openAudioIo/);
  const input=host.split('std::uint64_t assistantInputTarget()')[1].split('void showStartupAudioChoices')[0];
  assert.match(input,/assistantInputSuggestion/);
  assert.match(input,/approved!=currentAssistantInput\(rackReady\)[\s\S]*?assignNewlyOpenedInput\(approved->id,approved->workspace,approved->pin,approved->label\)/);
  assert.match(input,/verifiedPhysicalPins[\s\S]*?current.epoch,current.workspace,pin,label/);
  assert.doesNotMatch(input,/PopupMenu|showMenuAsync/);
  assert.match(host,/onDeferInput=\[this\][\s\S]*?deferredAssistantInput=offeredAssistantInput/);
  assert.doesNotMatch(input,/requestAutomaticMain|setMonitorEnabled|audioDeviceApply/);
  const offer=read('src/native_mixer/NativePhysicalPatch.h').split('std::uint64_t assistantInputSuggestion')[1].split('// Construct only')[0];
  assert.match(offer,/logicalInputRegistry[\s\S]*?requestedSwitchTicket[\s\S]*?format!="BROWSER"&&format!="PLAYER"&&format!="APPLICATION"/);
  assert.match(offer,/e.enabled&&e.primary[\s\S]*?verifiedPhysicalPins/);
  assert.doesNotMatch(offer,/peak|meter|fader/);
  assert.match(offer,/c->displayOrdinal==1/);
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  assert.match(toast,/local\("OK","Oke"\)[\s\S]*?local\("Not now","Nanti"\)/);
  assert.match(toast,/Mau saya sambungkan [\s\S]*?inputOfferName[\s\S]*? sebagai mic di CH 1\?/);
});

test('Windows render-interface arrival replenishes only the retained ASIO reopen episode',()=>{
  const wnd=main.split('static LRESULT CALLBACK audioPowerWndProc')[1].split('bool unexpectedRouteNoticeSent_')[0];
  assert.match(wnd,/RegisterDeviceNotificationW\(hwnd,&filter,DEVICE_NOTIFY_WINDOW_HANDLE\)/);
  assert.match(wnd,/DBT_DEVTYP_DEVICEINTERFACE[\s\S]*?IsEqualGUID\(iface->dbcc_classguid,audioRenderInterface_\)/);
  assert.match(wnd,/UnregisterDeviceNotification\(audioRenderNotice_\)/);
  const proc=wnd.split('void detachAudioPowerNotifications')[0];
  assert.doesNotMatch(proc,/openSelectedAudioDevice|setMonitorEnabled|restoreSavedMixerSession/);
  const reopen=main.split('void serviceRetainedDeviceArrival()')[1].split('void invalidateOfflineAutoAttempt()')[0];
  assert.match(reopen,/std::exchange\(renderInterfaceArrivalAt_,0\)[\s\S]*?freshRender[\s\S]*?arrivalReopenAttempts_=0/);
  assert.match(reopen,/directCallbackCount\(\)!=deviceArrivalCallback_[\s\S]*?retainedAsioSetupForReopen/);
  assert.doesNotMatch(reopen,/setMaster|setOutputMuted|requestAutomaticMain/);
});

test('Windows Assistant owns a nonmodal native peer, no system-wide topmost or mixer-engine changes',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const owner=read('src/NativeFxWin32Owner.cpp');
  assert.match(toast,/setAlwaysOnTop\(false\)[\s\S]*?addToDesktop\(juce::ComponentPeer::windowIsTemporary/);
  assert.match(toast,/attachOwnedPopup[\s\S]*?installPassivePopupInput/);
  assert.match(toast,/audio-assistant-desktop-v1\.txt/);
  assert.match(toast,/desktopPosition=\*position/);
  assert.match(toast,/desktopSafeInOwner.translated\(desktopOwnerBounds.getX\(\),desktopOwnerBounds.getY\(\)\)/);
  assert.match(toast,/anchored\?armix::ui::popup::fit\(work,desired,\{anchor.getRight\(\)-desired.w,anchor.getBottom\(\)-desired.h\}\)/);
  assert.match(toast,/popup::firstPlacement\(work,desired\)/);
  assert.match(toast,/logicalBounds\.contains\(desktopPosition->toFloat\(\)\)/);
  assert.match(read('src/NativePopupPlacement.h'),/tray and its controls/);
  assert.doesNotMatch(toast,/enterModalState|setMasterGain|setOutputMuted/);
  assert.match(owner,/HTCLIENT:HTTRANSPARENT/);
  assert.match(owner,/WM_MOUSEACTIVATE\)return MA_NOACTIVATE/);
  assert.match(owner,/WM_NCDESTROY[\s\S]*?delete input/);
});

test('Assistant drag selects the pointer monitor, clamps on motion and saves native readback',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const script=read('scripts/verify_native_mixer_normal_launch.ps1');
  assert.match(toast,/grip\.setBounds\(getLocalBounds\(\)\)[\s\S]*?grip\.setSurfaces\(art.toFloat\(\),narrationBounds.toFloat\(\)\)/);
  assert.match(toast,/nativePointer=desktopPointer&&desktopPointer\(point\)[\s\S]*?pointerDown=lastSample=point[\s\S]*?point-pointerDown/);
  const dragGrip=toast.split('class DragGrip final')[1].split('} grip;')[0];
  assert.match(dragGrip,/if\(nativePointer\)startTimer\(16\)/);
  assert.match(dragGrip,/isPopupPrimaryButtonDown\(\)[\s\S]*?desktopPointer\(point\)[\s\S]*?sample\(point\)[\s\S]*?else\{[\s\S]*?finish\(\)/);
  const owner=read('src/NativeFxWin32Owner.cpp');
  assert.match(owner,/getPopupWindowPosition[\s\S]*?GetWindowRect[\s\S]*?getPopupCursorPosition[\s\S]*?GetCursorPos[\s\S]*?movePopupDuringDrag[\s\S]*?SWP_NOACTIVATE/);
  assert.match(owner,/MonitorFromPoint\(\{cursor.x,cursor.y\},MONITOR_DEFAULTTONEAREST\)[\s\S]*?GetMonitorInfoW[\s\S]*?rcWork[\s\S]*?popup::underCursor/);
  assert.doesNotMatch(toast,/getMouseDownScreenPosition/);
  assert.match(toast,/movePopupDuringDrag[\s\S]*?grip\.onEnd=[\s\S]*?readDesktopPosition\(\)/);
  assert.match(toast,/getPopupWindowPosition[\s\S]*?getDisplayForPoint\(physical,true\)[\s\S]*?physicalToLogical\(physical,display\)/);
  assert.match(toast,/if\(dragHeld\|\|desktopOwnerMoving\)return/);
  assert.match(script,/SetWindowPos\(owner[\s\S]*?SameRect\(candidate,start\)/);
  assert.match(script,/AssistantDefaultWorkArea\(\$assistant,\$h\)/);
  assert.doesNotMatch(toast,/peer->setVisible\(false\)/);
  assert.match(script,/AssistantHit\(\$assistant,0\)[\s\S]*?AssistantHit\(\$assistant,1\)[\s\S]*?\$corner -ne -1[\s\S]*?\$body -ne 1[\s\S]*?AssistantStationaryDuringOwnerMove\(\$h,\$assistant\)/);
});

test('assistant applies vocal setup only from a verified explicit action and speaks after rack readback',()=>{
  const eligibility=read('src/native_mixer/AssistantVocalRack.h');
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const apply=main.split('void prepareAssistantVocal(')[1].split('void chooseFxRackFile(')[0];
  assert.match(eligibility,/first->displayOrdinal|c.displayOrdinal==1/);
  assert.match(eligibility,/!first->effects.empty\(\)/);
  assert.match(eligibility,/requestedSwitchTicket[\s\S]*?appliedSwitchTicket/);
  assert.match(host,/smartIoToast.onPrepareVocal=[\s\S]*?if\(!later\)showAssistantGoalMenu\(\)/);
  assert.match(apply,/secondaryArmed\(\)[\s\S]*?captureRequested\(\)/);
  assert.match(apply,/applyRackFile[\s\S]*?nativeTopologyMatches\(ep,rev\+1\)[\s\S]*?Stage::vocalReady/);
  assert.doesNotMatch(apply,/setMonitorEnabled|setMaster|setOutputMute|assignNewlyOpenedInput/);
});
test('startup autosave notice requires a completed disk restore and preserves MAIN hold',()=>{
  const restore=main.split('const bool showStartupCheckpoint=')[1].split('// No mute, render permit')[0];
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  assert.match(restore,/Recovery::Source::head\|\|checkpoint.source==Recovery::Source::previous/);
  assert.match(restore,/if\(error.isNotEmpty\(\)\)[\s\S]*?requestAutomaticMain[\s\S]*?showStartupSessionRestored\(usedPrevious,holdMain\)/);
  assert.match(toast,/showRestoredSessionIfIdle\(\)[\s\S]*?phase!=Stage::standby/);
});

test('double-click asks first; only an accepted device choice requests an explicit switch',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  assert.match(toast,/mouseDoubleClick[\s\S]*?mouseWasDraggedSinceMouseDown[\s\S]*?onDoubleClick/);
  assert.match(toast,/local\("Change audio device\?","Ganti perangkat audio\?"\)/);
  assert.match(toast,/getUserLanguage\(\),juce::SystemStats::getUserRegion\(\)/);
  const ask=host.split('smartIoToast.onDeviceShortcut=')[1].split('smartIoToast.onConnectInput')[0];
  assert.match(ask,/smartIoSwitchAwaitingConsent=true[\s\S]*?offerDeviceSwitch\(\)/);
  assert.doesNotMatch(ask,/dispatchAudioIo\(|dispatchFile\(/);
  assert.match(host,/smartIoSwitchAwaitingConsent\)[\s\S]*?dispatchAudioIo\("nativeAudioIoInventory"\)/);
  assert.match(host,/expectedDeviceGeneration|generation!=inventory\.getProperty/);
});

test('native Player ribbon uses the canonical transport without opening its window',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  assert.match(host,/nativePlayerRibbonToggle[\s\S]*?nativePlayerRibbonStop[\s\S]*?nativePlayerRibbonNext[\s\S]*?nativePlayerRibbonPrevious/);
  assert.match(main,/const auto\* command=action=="nativePlayerRibbonStop"[\s\S]*?onAction\(request\)/);
  assert.match(main,/action=="playerPrevious"\)[\s\S]*?playerPendingIndex_>=0[\s\S]*?playerSelected_=index-1[\s\S]*?playSelectedMusic\(\)/);
});

test('Legacy rack presets stay mic-local; the Assistant opens its purpose menu',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const apply=main.split('void prepareAssistantVocal(')[1].split('void chooseFxRackFile(')[0];
  assert.match(toast,/local\("Start","Mulai"\)[\s\S]*?local\("Not now","Nanti"\)/);
  assert.match(toast,/Mau saya bantu siapkan mic, kompresor, dan limiter/);
  assert.match(toast,/onPrepareVocal\(false\)[\s\S]*?onPrepareVocal\(true\)/);
  assert.match(host,/setProperty\("profile",broadcast\?"broadcast":"singing"\)/);
  assert.match(apply,/profile!="singing"&&profile!="broadcast"/);
  assert.match(apply,/if\(broadcast&&juce::String\(id\)==VocalReverbProcessor::alosisIdentity\)continue/);
  assert.match(apply,/thresholdDb=broadcast\?-21.f:-18.f[\s\S]*?makeupDb=broadcast\?1.5f:0.f/);
  assert.doesNotMatch(apply,/LimiterProcessor|EnhancerProcessor/);
});

test('the first Assistant prompt picks a persistent language without gating or changing audio',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  assert.match(toast,/audio-assistant-language-v1.txt[\s\S]*?languagePending=saved!="id"&&saved!="en"/);
  assert.match(toast,/languageId\{"Bahasa Indonesia",true\},languageEn\{"English",false\}/);
  assert.match(toast,/audioActions.setVisible\(!languagePending&&!choiceSelected\)/);
  const choice=toast.split('void chooseLanguage(bool useId)')[1].split('bool hasActions')[0];
  assert.match(choice,/languagePending=false;indonesian=useId[\s\S]*?replaceWithText\(useId\?"id":"en"\)/);
  assert.doesNotMatch(choice,/assignNewlyOpenedInput|onUseDevice\(|onManual\(|clearStatus\(/);
});


test('Assistant chains a still-exact mic route into naming and signal verification without a rack-wide apply',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const bank=read('src/native_mixer/NativeMixerBank.h');
  const vocal=read('src/native_mixer/AssistantVocalRack.h');
  const route=host.split('void chooseAssistantInput()')[1].split('void showStartupAudioChoices')[0];
  assert.match(route,/assistantMicSetup=approved[\s\S]*?Stage::inputPreparing[\s\S]*?assignNewlyOpenedInput/);
  const service=host.split('void serviceAssistantMicSetup()')[1].split('void requestAssistantVocal')[0];
  assert.match(service,/p.epoch!=setup.epoch\|\|p.workspace!=setup.workspace[\s\S]*?assistantVocalTarget[\s\S]*?assistantMicRouteMatches[\s\S]*?assistantMicSetup.reset\(\)[\s\S]*?std::exchange\(assistantMicGoal_,\{\}\)[\s\S]*?beginGuidedVocal\(approved,goal\)/);
  assert.doesNotMatch(service,/requestAssistantVocal\(/);
  assert.match(host,/observeGuidedMicSignal[\s\S]*?channelMeterGraphRevision[\s\S]*?enabledInputs[\s\S]*?captureCallbackPeaks[\s\S]*?meter.observe[\s\S]*?Suara mic sudah masuk ke mixer/);
  assert.match(vocal,/assistantMicRouteMatches[\s\S]*?portId[\s\S]*?requestedSwitchTicket[\s\S]*?appliedSwitchTicket/);
  assert.match(bank,/assistantSpotlightId[\s\S]*?assistantSpotlightBounds/);
  assert.doesNotMatch(service,/audioDeviceApply|setMonitorEnabled|requestAutomaticMain|setOutputMute/);
});

test('Assistant SoundPad starter has explicit consent, additive bank writes and no autoplay',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const ctrl=read('src/NativeSoundPadController.h');
  const offer=main.split('void startAssistantSoundPad(bool accepted)')[1].split('std::unique_ptr<juce::Component> nativeSoundPadShortcut')[0];
  assert.match(toast,/soundPadHasStarterEffects\?[\s\S]*?Saya sudah siapkan empat efek suara\. Mau mencobanya\?/);
  assert.doesNotMatch(toast,/surfaceAlpha|idleSurfaceAlpha/);
  assert.match(toast,/Mau saya bukakan SoundPad\?/);
  assert.match(offer,/if\(!starterSoundPadOfferHasPack_\|\|!canInstallAssistantSoundPadPack\(\)\)\{\s*openNativeSoundPad\(\);[\s\S]*?starterSoundPadPackAvailable_[\s\S]*?return;/);
  assert.doesNotMatch(offer.match(/const bool available=[\s\S]*?;/)[0],/PackAvailable|starterSlotCapacity|PackInstalled/);
  assert.match(offer,/if\(!accepted\)return/);
  assert.match(offer,/std::launch::async[\s\S]*?StarterSoundPad::prepare/);
  assert.match(offer,/starterSoundPadWorkspace_!=workspaceGeneration_[\s\S]*?installStarterPack[\s\S]*?openNativeSoundPad\(\)/);
  assert.match(offer,/starterPackReadyCount[\s\S]*?Empat efek siap/);
  assert.doesNotMatch(offer,/soundPadTrigger|soundPadStart|setMonitorEnabled|setOutputMute|audioDeviceApply/);
  const add=ctrl.split('bool installStarterPack(')[1].split('bool sampleLoadReady')[0];
  assert.match(add,/expectedBank!=bankRevision_[\s\S]*?starterSlotCapacity/);
  assert.match(add,/if\(pad.file==sample.file\)return false/);
  assert.match(add,/StarterPack::pristine\(pads_\[i\]\)[\s\S]*?dirty\(\)/);
});

test('Native SoundPad does not silently light a pad whose saved media failed to load',()=>{
  const ctrl=read('src/NativeSoundPadController.h');
  const strip=read('src/native_mixer/NativeSoundPadStrip.h');
  const starter=read('src/NativeSoundPadStarterPack.h');
  assert.match(ctrl,/if\(!jobManual_\)\{p\.loadError=r\.error;p\.needsFile=r\.needsFile/);
  assert.match(ctrl,/p\.generation=receipt\.sequence;p\.preparedEpoch=jobEpoch_;p\.loadError=juce::String/);
  assert.match(ctrl,/setProperty\("loadError",p\.loadError\)/);
  assert.match(strip,/down&&ready&&!playbackSeenSincePress/);
  const trigger=strip.split('void trigger(int id)')[1].split('padEditor;')[0];
  assert.match(trigger,/loadError[\s\S]*?padAction\("soundPadLoad",id\);[\s\S]*?return;[\s\S]*?soundPadTriggerRequest/);
  assert.match(main,/engine_\.soundPadCanTrigger\(\)&&\s*soundPad_\.starterPackReadyCount/);
  assert.match(starter,/firstPagePads=static_cast<int>\(BankCodec::padCount\/2\)/);
});

test('Only the licensed SoundPad starter reaches FIELD and native Setup',()=>{
  const workflow=read('.github/workflows/native-mixer-hardware.yml');
  const pack=read('scripts/package_native_windows.ps1');
  const setup=read('scripts/build_verify_windows_installer.ps1');
  const iss=read('installer/ArSonMix.iss');
  const notice=read('assets/soundpad-starter/SOURCE-NOTICE.txt');
  for (const text of [workflow,pack,setup,iss]) assert.doesNotMatch(text,/sfx-field|akh\.wav|faaah\.wav|ketawa\.wav/);
  assert.match(pack,/ARMIX_NATIVE_MIXER_PRIMARY:BOOL=ON[\s\S]*?assets\/soundpad-starter[\s\S]*?gasp\.wav[\s\S]*?wah-wah\.wav[\s\S]*?laugh\.wav[\s\S]*?cartoon-punch\.wav/);
  assert.match(notice,/creativecommons\.org\/publicdomain\/zero\/1\.0/);
  assert.match(setup,/SoundPad starter differs from source provenance[\s\S]*?Installed SoundPad starter differs/);
  assert.match(iss,/SoundPad Starter\\\*[\s\S]*?DestDir: "\{app\}\\SoundPad Starter"/);
});

test('every visible Assistant receipt and offer uses one opaque animated speech bubble',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const renderer=toast.split('void paintFrame(')[1].split('void relayoutPlacement(')[0];
  assert.match(renderer,/smartIoBubblePose[\s\S]*drawNarrationSkin[\s\S]*narrationLayout.draw/);
  assert.match(renderer,/languagePending\?[\s\S]*choiceSelected\?[\s\S]*:hint/);
  assert.match(renderer,/ColourGradient\(juce::Colour\(0xff182f42\)/);
  assert.doesNotMatch(renderer,/idleAlpha|surfaceAlpha|withAlpha\(opacity\)/);
  assert.match(toast,/ensureOwnedPopupVisible/);
  assert.match(toast,/scene.getWidth\(\)\*\.815f/);
  assert.match(renderer,/grip.setSurfaces\(art.toFloat\(\),narrationBounds.toFloat\(\)\)/);
  assert.match(toast,/if\(animate&&hint.isNotEmpty\(\)&&hint!=previous\)beginBubbleEntrance\(\)/);
  assert.doesNotMatch(renderer,/shortRecovery|drawFittedText/);
});

test('Assistant offers grouped device modes and temporary output inside its own bubble',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const io=read('src/native_mixer/NativeAudioIoPanel.h');
  const picker=host.split('void chooseStartupAudioDevice(bool automatic=false){')[1].split('bool showSmartIoToast(')[0];
  assert.match(picker,/alternate.backend!=option.backend\|\|alternate.playback!=option.playback/);
  assert.match(picker,/modes.push_back\(\{int\(j\+1\),mode\(alternate\)/);
  assert.equal((picker.match(/smartIoToast.showChoices\(/g)||[]).length,2);
  assert.doesNotMatch(picker,/PopupMenu|showMenuAsync/);
  assert.match(io,/return count==1;/);
  assert.match(io,/pair.offeredBy\(types\)&&unambiguous\(pair\)/);
});

test('Quiet-mic help requires live scoped dry-strip evidence; advice never changes gain by itself',()=>{
  const ui=read('src/native_mixer/NativeMixerPilotWindow.h');
  const mixer=read('src/native_mixer/NativeMixerBank.h');
  const candidate=ui.split('std::optional<MicGainCandidate> assistantMicGainCandidate()')[1].split('void refreshAssistantInputOffer')[0];
  assert.match(candidate,/assistantVocalTarget\(p,snapshot\)[\s\S]+c->stereo[\s\S]+channelMeterGraphRevision/);
  assert.match(candidate,/if\(!accepted\|\|!offer[\s\S]+offer!=assistantMicGainCandidate\(\)\)return;/);
  assert.match(mixer,/dispatch\(id,"SET_INPUT_GAIN",juce::var\(before\+2\.\),0\)/);
  assert.match(main,/starterSoundPadNextCheck_=now\+1000[\s\S]+!nativeMixerHost_->soundPadShowing\(\)[\s\S]+starterSoundPadOfferShown_=true/);
});

test('Audio Assistant highlights only a current ranked device and never applies on arrival',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const picker=host.split('void chooseStartupAudioDevice(bool automatic=false){')[1].split('void requestRecoveryStandbyOutputs(){')[0];
  assert.match(picker,/assistantRecommendedDevice[\s\S]*?Recommended[\s\S]*?true,\{\}\}[\s\S]*?smartIoToast.showChoices/);
  const consent=picker.split('auto apply=')[1].split('if(automatic)')[0];
  assert.match(consent,/generation!=inventory[\s\S]*?assistantRecommendedDevice\(inventory,current\)!=recommended[\s\S]*?suggestedRenderId[\s\S]*?dispatchFile/);
  assert.doesNotMatch(toast,/surfaceAlpha|idleSurfaceAlpha/);
});

test('each guided vocal mutation is a fresh exact-scope, opt-in channel action',()=>{
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 const policy=read('src/native_mixer/AssistantVocalGuide.h');
 const handler=main.split('void applyGuidedVocal(')[1].split('void prepareAssistantVocal(')[0];
 assert.match(policy,/anti-noiz.v1[\s\S]*?channel-compressor.v1[\s\S]*?channel-eq.v1[\s\S]*?alosis-reverb.v2[\s\S]*?vocal-delay.v2/);
 assert.match(host,/if\(yes\)[\s\S]*?submitGuidedVocal\("insert",GuidePhase::installing\)/);
 assert.match(handler,/assistantMicRouteMatches[\s\S]*?exact\("channelId"[\s\S]*?exact\("deviceEpoch"[\s\S]*?exact\("workspaceGeneration"[\s\S]*?exact\("graphRevision"/);
 assert.match(handler,/installNativeBuiltInFx[\s\S]*?row->effects.size\(\)!=size\+1[\s\S]*?row->effects.back\(\).instance/);
 assert.match(handler,/auto prepared=\*factory;[\s\S]*?assistant_recipe::localState\(step,mic->id,musicId\)[\s\S]*?if\(!explicitGoal&&step==GuidedVocalFx::reverb\)preset="Default";/);
 assert.doesNotMatch(handler,/Live Ballad|reverb->queueSettings/);
 assert.match(handler,/MIC VOCAL[\s\S]*?queueSettings[\s\S]*?desktopAntiNoiz_.push_back/);
 assert.doesNotMatch(handler,/setMonitorEnabled|setOutputMute|applyRackFile|requestAutomaticMain/);
});

test('fresh vendor ASIO preserves all pins and patches only uniquely identified MAIN and mic',()=>{
  const open=main.split('juce::String openFirstRunPlayback()')[1].split('std::vector<std::wstring> renders;')[0];
  const engine=read('src/LiveAudioEngine.h'),session=read('src/NativeMixerSessionDocument.h');
  assert.match(open,/smartStarterInputsAllowed\(\)&&!operatorOutputMuted_&&engine_\.allOutputsDisarmed\(\)/);
  assert.match(open,/WindowsVendorAsioFirstRun::suggest\(duplex\)[\s\S]*?engine_\.start\(&trial,false,false,nullptr,true\)/);
  assert.match(open,/micOne&&engine_\.seedStartupMonoInputs\(true\)==1/);
  assert.doesNotMatch(open,/deviceSettingsDirty_|startupAudioSetupMissingProfile_\s*=/);
  assert.match(engine,/setup\.outputChannels\.setRange\(0,outs\.size\(\),true\);[\s\S]*?initialDedicatedAsioMainPhysicalPair\(setup\.outputChannels,outs\)/);
  const dedicated=session.split('initialDedicatedAsioMainPhysicalPair(')[1].split('static bool isVirtualAsioOutputLabel')[0];
  assert.match(dedicated,/firstRunAsioMainPhysicalPair\(pins,names\)/);
  assert.match(dedicated,/uniquePin\(names,names\[0\]\)!=0\|\|uniquePin\(names,names\[1\]\)!=1/);
  assert.match(dedicated,/nonMainOutput\(names\[0\]\)\|\|nonMainOutput\(names\[1\]\)/);
  assert.match(dedicated,/!stem\.contains\("main"\)&&!stem\.contains\("hp out"\)/);
  assert.match(engine,/active->getActiveOutputChannels\(\)!=setup\.outputChannels\)return fail\(\)/);
  assert.match(session,/firstRunAsioMainPhysicalPair\([\s\S]*?uniqueNamedSpeakerPair\(pins,names,true\)/);
  assert.match(layout,/mainPhysical\)request->setProperty\("mainOutputs"/);
  assert.match(layout,/verifiedMicOneOnly&&first!=0/);
  assert.match(layout,/pair=!verifiedMicOneOnly/);
});

test('cold saved vendor ASIO reuses verified MAIN recovery without an Apply click',()=>{
  const restore=main.split('juce::String restoreSavedMixerSession')[1].split('std::vector<armix::session::StoredInsert> missingDefaults;')[0];
  assert.match(restore,/checkpoint.source==Recovery::Source::head&&!startupAudioSetupMissingProfile_&&\s*!operatorOutputMuted_&&engine_\.hasPristineStartupMixer\(\)/);
  assert.match(restore,/matchesPinnedAsioDriver\(doc.binding.playback\)/);
  assert.match(restore,/verifiedAsioRestart[\s\S]*inspectNativeMixerSessionBinding\(doc,current,mode\)[\s\S]*Policy::projectColdAsioMain\(draft,current.live,current.pins.outputCount\)[\s\S]*Policy::proposedOutputs[\s\S]*Policy::apply\(verified,current.live,recovered[\s\S]*STARTUP_ASIO_MAIN_REBIND_ADMITTED/);
  assert.doesNotMatch(restore.split('Cold saved ASIO session')[1],/setMonitorEnabled|engine_\.start\(|openSelectedAudioDevice/);
});


test('failed startup MAIN restore permits only verified Browser playback and keeps recovery pending',()=>{
  const engine=readFileSync(new URL('../src/LiveAudioEngine.h',import.meta.url),'utf8');
  const proof=engine.split('bool verifiedColdAsioMediaStarter()')[1].split('// CONTROL only, after accepted explicit Audio Setup')[0];
  assert.match(proof,/hasPristineStartupMixer\(\)[\s\S]*?allOutputsDisarmed\(\)[\s\S]*?matchesPinnedAsioDriver[\s\S]*?inspectNativeMixerSessionBinding[\s\S]*?acceptedMainCallbackPair[\s\S]*?sameVerifiedPhysicalAsioMain/);
  assert.doesNotMatch(proof,/setMonitorEnabled|setOutputMuted|openSelectedAudioDevice/);
  const startup=main.split('const bool mayKeepBrowserPlayable=')[1].split('// Explicit Apply can restore')[0];
  assert.match(startup,/Recovery::Source::head&&!operatorOutputMuted_[\s\S]*?!doc.masterMute&&doc.resumeMain.value_or\(true\)/);
  assert.match(startup,/NEEDS_REMAP: saved MAIN pair unavailable[\s\S]*?verifiedColdAsioMediaStarter\(\)[\s\S]*?StartupBrowserFallback\{engine_.dryRoutingLabEpoch\(\),workspaceGeneration_,\s*engine_.sessionCheckpointStamp\(\)\}/);
  assert.doesNotMatch(startup,/mixerSessionRecoveryPending_=false|acceptSessionIdentity\(\)|setMonitorEnabled/);
  assert.match(main,/startupBrowserFallback_->epoch!=engine_.dryRoutingLabEpoch\(\)\|\|\s*startupBrowserFallback_->workspace!=workspaceGeneration_\)return false;[\s\S]*?startupFallbackWorkspaceCurrent\(\)&&browserManualDetachWorkspace_!=workspaceGeneration_/);
  assert.match(main,/const bool startupMedia=startupBrowserFallbackCurrent\(\)&&engine_.browserInputChannel\(\).value;\s*if\(mixerSessionRecoveryPending_&&!startupMedia&&!vendorSafePlaybackCurrent\(\)\)return;/);
  assert.match(main,/prepareSmartMediaRoute\(armix::browser::sourceId\)[\s\S]*?if\(std::exchange\(browserMediaPlaybackRequested_,false\)\|\|startupBrowserFallbackCurrent\(\)\|\|vendorSafePlaybackCurrent\(\)\)/);
});


test('failed saved FX startup offers temporary media without replacing its checkpoint',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const rescue=main.split('bool admitColdSavedFxMediaRescue')[1].split('juce::String restoreSavedMixerSession')[0];
  assert.match(rescue,/!coldHeadIntent\|\|operatorOutputMuted_/);
  assert.match(rescue,/epoch!=engine_.dryRoutingLabEpoch\(\)\|\|workspace!=workspaceGeneration_/);
  assert.match(rescue,/vendorSafeRecoveryActive\(\)\|\|engine_\.hasRuntimeFxFault\(\)/);
  assert.match(rescue,/hasPristineStartupMixer\(\)&&engine_\.allOutputsDisarmed\(\)&&\s*!engine_\.hasRetainedNativeSession\(\)/);
  assert.match(rescue,/verifiedColdMachineWasapiStereo\(\)\|\|engine_\.verifiedColdAsioMediaStarter\(\)/);
  assert.match(rescue,/coldCheckpointMediaRescue[\s\S]*?CheckpointMediaRescue::savedFx/);
  assert.doesNotMatch(rescue,/openSelectedAudioDevice|setMonitorEnabled|setOutputMuted|restoreCheckpoint\(/);
  assert.match(main,/DYNAMIC_MIXER_FX_COMPATIBILITY_REQUIRED[\s\S]*?admitColdSavedFxMediaRescue\(mayKeepBrowserPlayable&&!firstBinding,startupEpoch,startupWorkspace\)/);
  assert.match(main,/DYNAMIC_MIXER_FX_PREPARATION_REJECTED[\s\S]*?admitColdSavedFxMediaRescue\(mayKeepBrowserPlayable&&!firstBinding,startupEpoch,startupWorkspace\)/);
  assert.match(main,/else if\(mixerSessionStatus_=="RESTORE_REJECTED"\)\{\s*\(void\)admitColdSavedFxMediaRescue/);
  const gate=main.split('bool startupFallbackCheckpointReady()')[1].split('void serviceAutomaticMain')[0];
  assert.match(gate,/temporaryCheckpointMayAutosave\(startupBrowserFallback_->cause\)/);
  assert.match(main,/savedRecoverySpeech_.*workspace!=workspaceGeneration_/);
  assert.match(host,/bool savedMixerRecoverySpeech\(bool damaged,bool temporaryReady\)/);
});
test('music Assistant offers MAIN effects without mic and only removes its own Browser trial on consent',()=>{
  const span=main.split('enum class MusicFxAction')[1].split('void applyGuidedVocal')[0];
  assert.doesNotMatch(span,/assistantMicRouteMatches|assistantVocalTarget|p\.mainAvailable/);
  assert.match(span,/return row->id==p.main\?row:nullptr/);
  assert.match(span,/row->id==engine_.browserInputChannel\(\).value/);
  assert.match(span,/offer.action==MusicFxAction::review\)\{\s*musicTrial_.reset\(\);\s*if\(accept\)return/);
  assert.match(span,/fx.catalog==cat&&fx.instance==offer.instance[\s\S]*?editNativeFxRack[\s\S]*?now->effects!=remaining/);
  assert.match(span,/offer.instance=now->effects.back\(\).instance/);
  assert.match(span,/verifiedBrowserChannelName[\s\S]*?musicTrialAudibleMs_\+=span[\s\S]*?musicTrialAudibleMs_>=180000u/);
  assert.match(span,/engine_.installNativeBuiltInFx[\s\S]*?std::equal\(old.begin\(\),old.end\(\),now->effects.begin\(\)\)/);
});


test('MAIN music tuning uses native rack authority and measured loudness with peak margin',()=>{
  const span=main.split('enum class MusicFxAction')[1].split('void applyGuidedVocal')[0];
  assert.match(span,/vivid\{1.f,1.f,1.f,1.f,1.f,-2.f,true\}/);
  assert.match(span,/values.amount=values.bass=values.body=values.detail=values.width=1.f/);
  assert.match(span,/delivery.customLufs=-14.f;delivery.customDbtp=-2.f/);
  assert.match(span,/std::min\(\{3.,-14.-\*p.mainIntegratedLufs,[\s\S]*?double\(ceiling\)-.5-\*p.mainTruePeakDbtp/);
  assert.match(span,/musicQuietMs_>=12000u/);
  assert.match(span,/limiter->submit\(next,false\)!=LimiterProcessor::Submit::queued/);
  assert.match(span,/!owner->pending\(\)&&owner->accepted\(\).settings.gainDb==job.gain/);
  assert.match(span,/musicFxAttempts_\[idx\]>=2/);
});

test('MAIN setup runs without a question or narration dependency; taste and gain remain optional',()=>{
  const span=main.split('enum class MusicFxAction')[1].split('void applyGuidedVocal')[0];
  assert.match(span,/if\(canEnhance\)\{\s*musicFxOffered_\[0\]=true;\s*nativeMixerHost_->musicFxSpeech\([\s\S]*?;\s*applyAssistantMusicFx\(enhance,true\);/);
  assert.match(span,/if\(!musicFxOffered_\[1\]&&eligible\(limit\)\)\{[\s\S]*?applyAssistantMusicFx\(limit,true\);/);
  assert.doesNotMatch(span,/ask\((enhance|limit),/);
  assert.match(span,/ask\([\s\S]*?\{MusicFxAction::loudness,p->epoch/);
  assert.match(span,/audible&&eligible\(try8D\)\)ask\(try8D,/);
  assert.match(span,/finishAutomaticEnhancer\(ok\)/);
  assert.match(span,/Saya setel Enhancer supaya musiknya lebih jelas dan terasa penuh\./);
});

test('healthy informational status auto-closes only the bubble; choices remain visible',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  assert.match(toast,/return phase==Stage::standby&&!bubbleDismissed&&!hasActions\(\)&&!choiceSelected&&\s*!paintedPlaybackDevice.isEmpty\(\)&&\(paintedAudioStatus==MixerAudioStatus::working/);
  assert.match(toast,/if\(life\)return;[^\n]*\n\s*started=[^\n]*\n\s*life=5000u;/);
  assert.match(toast,/if\(isNarration\(phase\)\|\|idleInfoCanExpire\(\)\)closeChatBubble\(\);/);
  const playbackStatus=toast.split('void setPlaybackDeviceName(')[1].split('void setPlaybackAudioStatus(')[0];
  assert.match(playbackStatus,/if\(bubbleDismissed&&!deviceChanged\)return;\s*refreshIdle\(false\)/);
  assert.doesNotMatch(playbackStatus,/if\(\(life&&!hasActions/);
});

test('robot painter waits for next motion cue without delaying bubble expiry',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const frame=toast.split('void scheduleNextFrame(')[1].split('bool needsNarrationEntranceRepaint(')[0];
  assert.match(frame,/remaining=life\?\(elapsed>=life\?1u:life-elapsed\):pose.nextFrame/);
  assert.match(frame,/\?16u:pose.nextFrame/);
  assert.match(frame,/jlimit\(1u,1500u,juce::jmin\(remaining,frame\)\)/);
  assert.doesNotMatch(frame,/jmin\(120u/);
  assert.match(toast,/repaint\(robotRepaintBounds\(\)\)/);
});

test('a clean robot click opens a goal menu; drag and device recovery retain priority',()=>{
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  assert.match(toast,/clickArmed=artHit.contains\(e.position\)&&e.getNumberOfClicks\(\)==1/);
  assert.match(toast,/clicked=clickArmed&&!moving;[\s\S]*?if\(clicked&&onClick\)onClick\(\)/);
  assert.match(toast,/showGoalChoices[\s\S]*?hasPriorityDevicePrompt\(\)[\s\S]*?life=0u/);
  assert.match(host,/onGoalShortcut=\[this\]\{showAssistantGoalMenu\(\);\}/);
  const intent=host.split('void showAssistantGoalMenu(')[1].split('enum class GuidePhase')[0];
  assert.match(intent,/smartIoStartup\|\|smartIoRecoveryEpisode/);
  assert.match(intent,/Karaoke[\s\S]*?Setel musik[\s\S]*?Siaran radio/);
  assert.match(intent,/if\(outputHeld\)[\s\S]*?if\(!assistantMainReady_&&!assistantSecondaryReady_\)[\s\S]*?offerStartupAudioSetup\(\)/);
  const music=intent.split('if(goal==AssistantGoal::music)')[1].split('if(beginGuidedVocalFromCurrentInput')[0];
  assert.doesNotMatch(music,/applyAssistantInput|onResumeAudio|beginGuidedVocal|onBrowser\(4\)/);
  assert.match(intent,/applyAssistantInput\(input,goal\)/);
});

test('chosen goal claims a fresh device recommendation and stages voice FX through existing readback',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  assert.match(host,/freshAssistantScan&&assistantGoalWaiting\(\)&&!assistantGoalAutoAttempted_/);
  assert.match(host,/if\(automatic&&\(!recommended[\s\S]*?AssistantGoal::music&&recommended->endpoints.capture.isNotEmpty\(\)/);
  assert.match(host,/expectedPlaybackTopology[\s\S]*?if\(automatic\)\{[\s\S]*?apply\(int\(found-choices.begin\(\)\)\+1\)/);
  const recipe=read('src/native_mixer/AssistantVocalGuide.h');
  assert.match(host,/guidedGoalVocalEffect\(goal==AssistantGoal::karaoke,source,fx\)/);
  assert.match(main,/!guidedGoalVocalEffect\(mode=="karaoke",source,step\)/);
  assert.match(recipe,/source==GuidedVocalSource::stereo&&\(fx==GuidedVocalFx::noise\|\|fx==GuidedVocalFx::pitch\)/);
  assert.match(recipe,/if\(karaoke\)return true/);
  assert.match(host,/if\(goal\)\{\s*submitGuidedVocal\("insert",GuidePhase::installing\)/);
  assert.match(host,/if\(guidedVocal_->goal\)\{guidedEffectAppliedSpeech\(fx\);return;\}/);
  assert.match(host,/if\(goal==AssistantGoal::karaoke&&karaokeStarter_\)return/);
  assert.match(host,/Efek vokal yang tersedia sudah saya siapkan\. Coba mic sebelum siaran/);
});

test('Assistant keeps main effects out of MIC and advertises filters outside Mixer bank',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const mode=host.split('static bool assistantGoalUsesEffect(')[1].split('void advanceGuidedVocal')[0];
  const guide=main.split('void applyGuidedVocal(')[1].split('void prepareAssistantVocal(')[0];
  const legacy=main.split('constexpr std::array<const char*,3> fxIds{')[1].split('};')[0];
  const ad=host.split('bool offerBrowserAdFilter(){')[1].split('bool browserAdFilterOfferVisible')[0];
  assert.doesNotMatch(mode,/enhancer|limiter/);
  assert.match(guide,/assistantRecipeTarget\(p,snap,\*mic,step\)[\s\S]*?exact\("targetChannelId",target->id\)/);
   const recipe=read('src/native_mixer/AssistantVocalGuide.h');
   assert.match(recipe,/fx>=GuidedVocalFx::mainDynamicEq\?GuidedFxTarget::main/);
   const rack=read('src/native_mixer/AssistantVocalRack.h');
   assert.match(rack,/GuidedFxTarget::main\?p.find\(p.main\):assistantRecipeMusicTarget/);
  assert.doesNotMatch(legacy,/Enhancer|Limiter/);
  assert.match(main,/MusicFxAction::loudness\)\s*return row->id==p.main\?row:nullptr/);
  assert.doesNotMatch(host,/^\s*refreshAssistantInputOffer\(\);/m);
  assert.match(ad,/assistantOptionalSlot\(assistantHostShowing\(\)/);
  assert.doesNotMatch(ad,/nativeActive|assistantContextReady/);
  assert.match(toast,/reduceClipRegion\(narrationTextBounds\)/);
  assert.match(toast,/byChar[\s\S]*?\.trimEnd\(\)\+"\.\.\."/);
});


test('verified first-run playback has durable exact hardware for mixer reopen without an Apply click',()=>{
  const open=main.split('juce::String openFirstRunPlayback()')[1].split('struct LoopbackJob')[0];
  assert.match(open,/prepareFirstRunAudioCheckpoint\("ASIO",name\)/);
  assert.match(open,/prepareFirstRunAudioCheckpoint\("Windows Audio",juce::String\(selected.renderName.c_str\(\)\)\)/);
  const save=main.split('void persistApprovedAudioSettings(bool shutdown)')[1].split('void timerCallback()')[0];
  assert.match(save,/firstRunAudioCheckpoint_->epoch!=engine_\.dryRoutingLabEpoch\(\)[\s\S]*?firstRunAudioCheckpoint_\.reset\(\)/);
  assert.match(save,/engine_\.directCallbackCount\(\)>firstRunAudioCheckpoint_->callbacks&&\s*engine_\.verifiedMainPlaybackObserved\(\)/);
  assert.match(save,/setup\.outputDeviceName!=expected\.playback[\s\S]*?expected\.epoch!=engine_\.dryRoutingLabEpoch\(\)/);
  assert.match(save,/audioDeviceInChans",inputs\.toString\(2\)[\s\S]*?audioDeviceOutChans",outputs\.toString\(2\)/);
  assert.match(save,/profile\.replaceWithText\(text\)[\s\S]*?return; \/\/ keep dirty[\s\S]*?startupAudioSetupMissingProfile_=false/);
  assert.doesNotMatch(save,/setAudioDeviceSetup|requestAutomaticMain|setMonitorEnabled|openFirstRunPlayback/);
  assert.match(main,/persistApprovedAudioSettings\(false\);\s*serviceQueuedMixerOpen\(\);[\s\S]*?const bool checkpointReady=/);
  assert.match(main,/persistApprovedAudioSettings\(true\);[\s\S]*?saveMixerSession\(resumeMain,\{\},true\)/);
  const engine=read('src/LiveAudioEngine.h');
  assert.match(engine,/if\(firstRunVendorAsio\)[\s\S]*?setAudioDeviceSetup\(setup,true\)[\s\S]*?getActiveOutputChannels\(\)!=setup\.outputChannels/);
});

test('orphaned native HEAD only reopens an independently nominated exact physical route',()=>{
  const open=main.split('std::optional<juce::String> reopenVerifiedOrphanMixerPlayback()')[1]
    .split('juce::String openFirstRunPlayback()')[0];
  assert.match(open,/inspectGeneration\(false,saved\)[\s\S]*?saved\.logicalOnly/);
  assert.match(open,/WindowsVendorAsioFirstRun::suggest\(duplex\)[\s\S]*?nominated\.empty\(\)\|\|juce::String\(nominated.c_str\(\)\)!=binding.playback[\s\S]*?engine_\.start\(&exact\)/);
  assert.match(open,/Discovery::inspect\(\{\},renders\)[\s\S]*?found\.decision\.renderName\.c_str\(\)\)!=binding\.playback[\s\S]*?engine_\.start\(nullptr,false,false,&endorsed\)/);
  assert.match(open,/inspectNativeMixerSessionBinding\(saved,current,MixerBindingMode::exact\)[\s\S]*?Policy::apply\(saved,current\.live,current\.outputs,current\.callbackInputs,MixerBindingMode::exact\)/);
  assert.doesNotMatch(open,/requestAutomaticMain|setMonitorEnabled|seedStartupMonoInputs|restoreNativeMixerSession/);
  assert.match(main,/else if\(const auto verified=reopenVerifiedOrphanMixerPlayback\(\)\)\s*\{\s*startupError_=\*verified;/);
});

test('verified authored fallback checkpoints archive the original session before adopting the active mix',()=>{
  const ready=main.split('bool startupFallbackCheckpointReady()')[1].split('void serviceAutomaticMain')[0];
  assert.match(ready,/startupFallbackWorkspaceCurrent[\s\S]*?directRouteAuthorized[\s\S]*?now.live!=initial.live/);
  const save=main.split('juce::String saveMixerSession(')[1].split('void openMixerFile')[0];
  assert.match(save,/automatic&&startupFallbackCheckpointReady/);
  assert.match(save,/save.recoveryPending=mixerSessionRecoveryPending_&&!fallback/);
  assert.match(save,/sameVerifiedPhysicalAsioMain[\s\S]*?Archive::verifiedFallback/);
  assert.match(save,/if\(failure.isEmpty\(\)\) \{[\s\S]*?mixerSessionRecoveryPending_=false/);
  const store=read('src/NativeMixerSessionStore.h').split('juce::String commitNewSession')[1].split('static juce::String writeFile')[0];
  assert.match(store,/sameVerifiedPhysicalAsioMain[\s\S]*?writeFile\(file,old,oldStates\)[\s\S]*?readFile\(file,checked,checkedStates\)[\s\S]*?return commit\(doc,states\)/);
});

test('starter keeps verified MAIN, mic and racks; Browser help yields to active setup, then pads',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  const start=host.split('void serviceStarterMixer(bool verifiedMain)')[1].split('onBrowserAdFilterChoice')[0];
  const mic=host.split('void serviceAssistantMicSetup()')[1].split('void requestAssistantVocal')[0];
  assert.match(main,/serviceStarterMixer\(engine_\.verifiedMainPlaybackObserved\(\)\)/);
  assert.match(start,/!verifiedMain[\s\S]*?starterMixerNeedsGoal\(\)[\s\S]*?currentAssistantInput\(true\)[\s\S]*?applyAssistantInput\(pin,\{\},true\)\)return[\s\S]*?showAssistantGoalMenu\(\)/);
  assert.match(start,/starterMicAttempt_!=std::pair\{p.epoch,p.workspace\}/);
  assert.match(mic,/assistantMicRouteMatches[\s\S]*?if\(!goal\)\{showAssistantGoalMenu\(true\);return;\}/);
  assert.match(toast,/if\(!isShowing\(\)\|\|dismissed[\s\S]*?\(phase==Stage::inputPreparing&&!micReady\)/);
  assert.match(host,/starterWorkInFlight\(\)[\s\S]*?assistantMicSetup[\s\S]*?guidedVocal_->goal[\s\S]*?karaokeStarter_[\s\S]*?starterMixerPending\(\)/);
  const fx=main.split('void serviceAssistantMusicFx(')[1].split('void applyGuidedVocal')[0];
  assert.match(fx,/starterMixerPending\(\)[\s\S]*?if\(canEnhance\)[\s\S]*?eligible\(limit\)[\s\S]*?starterMainFxPassDone_=main!=nullptr/);
  const ads=main.split('bool browserAdTurnSettled()')[1].split('void serviceBrowserMediaIntent')[0];
  assert.match(ads,/browserAdDeadline_\|\|browserAdReceipt_\|\|browserAdOfferShowing_/);
  assert.doesNotMatch(ads,/!starterMainFxPassDone_|nativeMixerHost_->starterMixerPending\(/);
  assert.match(ads,/\!canOffer\)return;[\s\S]*?offerBrowserAdFilter\(\)/);
  const offer=host.split('bool offerBrowserAdFilter(){')[1].split('bool browserAdFilterOfferVisible')[0];
  assert.match(offer,/assistantOptionalSlot\([\s\S]*?!guidedVocal_&&!starterWorkInFlight\(\)/);
  const speech=host.split('bool browserAdFilterSpeech(')[1].split('bool offerMusicFx')[0];
  assert.match(speech,/guidedVocal_\|\|starterWorkInFlight\(\)\|\|audioPanel.isVisible\(\)/);
  assert.match(main,/const bool available=starterMainFxPassDone_&&!nativeMixerHost_->starterMixerPending\(\)[\s\S]*?browserAdTurnSettled\(\)&&[\s\S]*?!starterSoundPadResolved_/);
});

test('a running autosave neither aborts initial vocal setup nor starts a competing checkpoint',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const start=host.split('void beginGuidedVocal(')[1].split('void submitGuidedVocal')[0];
  const drive=host.split('void serviceGuidedVocal(){')[1].split('std::uint64_t assistantFocusSerial')[0];
  assert.match(start,/guidedVocal_->started=[\s\S]*?canSubmitVocalSetup\(\)[\s\S]*?submitGuidedVocal\("name"/);
  assert.match(drive,/!canSubmitVocalSetup\(\)\)return;[\s\S]*?token.isEmpty\(\)[\s\S]*?submitGuidedVocal\("name"/);
  assert.match(main,/serviceQueuedMixerOpen\(\);[\s\S]*?assistantApplying=nativeMixerHost_&&nativeMixerHost_->starterWorkInFlight\(\);[\s\S]*?const bool checkpointReady=!gracefulClose_&&!queuedMixerOpen_&&!assistantApplying/);
});

test('explicit vocal goals retain an accepted CH 01 stereo pair instead of claiming the mic is missing',()=>{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const start=host.split('bool beginGuidedVocalFromCurrentInput(')[1].split('void submitGuidedVocal(')[0];
  const handler=main.split('void applyGuidedVocal(')[1].split('void prepareAssistantVocal(')[0];
  assert.match(start,/if\(goal\)\s*if\(const auto pins=assistantRoutedVocalPins[\s\S]*?pins->second>=0/);
  assert.match(start,/if\(goal&&scope.rightPin>=0\)[\s\S]*?GuidePhase::chooseEffect[\s\S]*?return;[\s\S]*?submitGuidedVocal\("name"/);
  assert.match(handler,/if\(stereo&&\(!explicitGoal\|\|int\(pin\)<0\|\|operation!="insert"\)\)return finish\(false\)/);
  assert.match(handler,/if\(stereo\)return assistantRoutedVocalPins\(state,id\)==std::pair\{int\(pin\),int\(rightPin\)\}/);
  assert.doesNotMatch(host,/Saya belum menemukan mic yang bisa dipakai/);
});
