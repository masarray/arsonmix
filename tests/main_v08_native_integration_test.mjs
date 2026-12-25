// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(p,'utf8');
const app=read('web/app.js'), css=read('web/styles.css'), html=read('web/index.html');
const bridge=read('web/bridge.js'), src=read('src/LiveAudioEngine.h'), main=read('src/Main.cpp'), offline=read('AR-MIX-Live-FX-Host-Standalone-v0.3.html');
test('GUI v0.8 remains the canonical host, not an older v0.5 reset',()=>{
 assert.match(app,/function openChannelIdentity\(/);
 assert.match(app,/function masterFxRows\(/);
 assert.match(app,/class="master-analysis"/);
 assert.ok(app.includes('<span>LUFS</span>'));
 assert.match(app,/dBTP/);
 assert.match(html,/id="channelIdentity"/);
 assert.match(css,/rail-input-footer/);
 assert.match(css,/master-analysis/);
 assert.match(html,/src="bridge\.js"/);
 assert.match(html,/src="monitor\.js"/);
});
test('offline standalone is the byte-matched MAIN v0.8 demo',()=>{
 assert.ok(offline.includes('<script>'+app+'</script>'));
 assert.ok(offline.includes('<style>'+css+'</style>'));
});
test('no fake oscillating VUs inside native JUCE',()=>{
 const scheduler=app.indexOf('function scheduleDemoMeter()');
 const a=app.indexOf('function meters(t)');
 const guard=app.indexOf('if(window.__JUCE__?.backend?.emitEvent||document.hidden||',a);
 const firstSynth=app.indexOf('channels.forEach((ch,i)=>{const wave=',a);
 const schedulerGuard=app.indexOf('if(window.__JUCE__?.backend?.emitEvent||document.hidden||',scheduler);
 const scheduled=app.indexOf('meterTimer=setTimeout(',scheduler);
 assert.ok(a>scheduler && guard>a && guard<firstSynth);
 assert.ok(schedulerGuard>scheduler && schedulerGuard<scheduled);
 assert.match(bridge,/paintMeter\(document\.querySelector\('\[data-meter="masterL"\]'\)/);
 assert.match(bridge,/paintMeter\(document\.querySelector\('\[data-meter="masterR"\]'\)/);
 assert.ok(bridge.includes('percent(d.peakLeft)') && bridge.includes('percent(d.peakRight)'));
 assert.ok(!bridge.includes('liveOutputLeft-5'),'do not smooth on the 12Hz source callback');
});
test('native mixer always displays DSP gain, pan, and mute instead of stale demo session',()=>{
 assert.match(src,/setProperty \("channelDb", juce::Decibels::gainToDecibels/);
 assert.match(src,/setProperty \("masterDb", juce::Decibels::gainToDecibels/);
 assert.match(bridge,/function syncNativeMixerControls\(d\)/);
 assert.match(bridge,/syncNativeMixerControls\(d\);/);
 assert.match(bridge,/channel\.mute=d\.channelMute/);
 assert.match(bridge,/masterMute=d\.masterMute/);
 assert.match(bridge,/Math\.abs\(channel\.fader-channelDb\)/);
 assert.match(bridge,/const editing=Date\.now\(\)<controlEditUntil/);
 assert.match(bridge,/!editing && Math\.abs\(channel\.fader-channelDb\)/);
 assert.match(bridge,/controlEditUntil=Date\.now\(\)\+350/);
});
test('master native preview restrictions run before source channel rack lookup',()=>{
 const a=bridge.indexOf('if(track.classList.contains("master-strip"))');
 const b=bridge.indexOf('const rack=track.querySelector(".rack")',a);
 assert.ok(a>0 && b>a);
 assert.match(bridge,/pan\.style\.pointerEvents="none"/);
 assert.match(bridge,/observe\(mixer,\{childList:true,subtree:true\}\)/);
 assert.match(bridge,/marker\.textContent!=="NATIVE PEAKS"/);
});
test('editor opening cannot race with pending graph retirement',()=>{
 const a=main.indexOf('else if (action == "fxEditor")');
 const guard=main.indexOf('if (engine_.isGraphSwitchPending())',a);
 const open=main.indexOf('engine_.pluginAt (slot)',a);
 assert.ok(a>0 && guard>a && guard<open);
});
test('native plugin state and graph preserved',()=>{
 assert.match(src,/handoff_\.beginCycle\(/);
 assert.match(src,/handoff_\.stage \(/);
 assert.match(bridge,/arMixNativePresetLoaded/);
 assert.match(bridge,/Master PAN DSP not yet implemented/);
 assert.match(bridge,/data-fxpower/);
});

test('startup never opens an audio device before the WebView2 GUI handshake',()=>{
 const constructor=main.slice(main.indexOf('explicit ConsoleWindow ('),main.indexOf('~ConsoleWindow()'));
 const ready=constructor.indexOf('browser_.goToURL');
 assert.ok(ready>=0,'GUI navigation must be started from constructor');
 assert.ok(!constructor.includes('engine_.start ('),'synchronous audio startup must not block the first WebView frame');
 const timer=main.slice(main.indexOf('void timerCallback() override'));
 const readyGate=timer.indexOf('if (!audioEngineStarted_)');
 const startup=timer.indexOf('engine_.start (saved.get())');
 assert.ok(readyGate>=0&&startup>readyGate);
 assert.ok(timer.includes('browser_.loaded')&&timer.includes('guiReadyTick_ < 150u'));
});
test('native LUFS/true peak are shown only with qualified live measurement provenance',()=>{
 assert.match(app,/updateMasterAnalysisPreview\(-31\+/); // preview remains demo-only
 assert.match(bridge,/MEASURED_48K_BS1770_K_4X_FIR/);
 assert.match(bridge,/element\.classList\.toggle\("over-limit",measured&&value>limit\)/);
 // The former synchronous DSP is now analysis-only: exact render PCM is
 // published to a bounded queue and the unchanged meter runs on its worker.
 assert.match(src,/NativeMasterAnalysisTap masterLoudness_/);
 assert.match(src,/const float\* measured\[2\] = \{nativeMain\[0\],nativeMain\[1\]\};\s*if\(!independent_\.active\(\)\)masterLoudness_\.publish\(measured,2,samples\)/);
 assert.match(src,/masterLoudness_\.publish\(measured,juce::jmin\(outputChannels,2\),samples\)/);
 assert.doesNotMatch(src,/masterLoudness_\.process\(/);
 const tap=read('engine/dsp/NativeMasterAnalysisTap.h');
 const producer=tap.slice(tap.indexOf('void publish('),tap.indexOf('Reading read() const')).replace(/\/\/[^\r\n]*/g, ""); // inspect code, not explanatory comments
 assert.match(producer,/queue_->push\(gen,pcm,count,n\)/);
 assert.match(producer,/gapGeneration_\.store\(gen,std::memory_order_release\)/);
 assert.doesNotMatch(producer,/meter\.process|lock_guard|sleep_for|new |make_unique/);
 const worker=tap.slice(tap.indexOf('void run() noexcept'));
 assert.match(worker,/meter\.process\(pcm,b\.channels,b\.frames\)/);
 assert.match(tap,/State::gap/);
 assert.match(tap,/State::stale/);
 assert.match(src,/masterLoudness_\.prepare \(sampleRateHz_\)/);
 assert.match(src,/masterLoudness_\.prepare \(0\.0\)/);
 assert.match(src,/masterAnalysisProvenance/);
 assert.doesNotMatch(bridge,/lufs\.textContent="—"/);
 assert.doesNotMatch(app, /STREAM LEVELS <span>SIM<\/span>/);
});

test('startup uses splash before constructing WebView2 and native engine',()=>{
 const splash=read('src/ArSonMixStartupSplash.h');
 assert.match(splash,/class ArSonMixStartupSplash/);
 assert.match(splash,/WS_EX_LAYERED \| WS_EX_TOOLWINDOW \| WS_EX_TOPMOST/);
 assert.match(splash,/WS_EX_NOACTIVATE \| WS_EX_TRANSPARENT/);
 assert.doesNotMatch(splash,/WebBrowserComponent|AudioDeviceManager|repaintTimer/);
 const startup=main.slice(main.indexOf('class ConsoleApp final'));
 assert.ok(startup.indexOf('make_unique<ArSonMixStartupSplash>') <
           startup.indexOf('make_unique<ConsoleWindow>'));
 assert.match(startup,/startTimer \(1\)/);
 assert.match(startup,/if \(stage >= 2\)/);
 assert.match(main,/onStartupStage_ \(1\)/);
 assert.match(main,/onStartupStage_ \(2\)/);
});

test('startup handoff raises mixer once after splash, without permanent topmost or probe focus',()=>{
 const app=main.slice(main.indexOf('class ConsoleApp final'));
 const warm=main.slice(main.indexOf('if (!webViewPeerWarmed_)'),
                       main.indexOf('// Existing message-thread 12 Hz timer',main.indexOf('if (!webViewPeerWarmed_)')));
 assert.match(warm,/setStartupCompositorCloaked \(true\)/);
 assert.ok(warm.indexOf('setStartupCompositorCloaked (true)')<warm.indexOf('setVisible (true)'));
 assert.match(warm,/setVisible \(true\);/);
 assert.doesNotMatch(warm,/\btoBack\s*\(/,'warm compositor must not bury the mixer');
 assert.match(app,/else if \(stage == 2\)\s*\{\s*presentMixerOnStartup\(\);/);
 const handoff=app.slice(app.indexOf('void presentMixerOnStartup()'),
                         app.indexOf('void serviceSmartUpdateAcknowledgement()'));
 assert.match(handoff,/if \(startupMixerPresented_ \|\| !window_ \|\| isAutoUpdateHealthProbe\(\)\)/);
 assert.ok(handoff.indexOf('setStartupCompositorCloaked (false)')<handoff.indexOf('startupMixerPresented_ = true'));
 assert.match(handoff,/startupMixerPresented_ = true/);
 assert.match(handoff,/window_->setVisible \(true\);/);
 assert.match(handoff,/window_->setMinimised \(false\);/);
 assert.match(handoff,/window_->toFront \(true\);/);
 assert.match(handoff,/SetWindowPos \(hwnd, HWND_TOPMOST/);
 assert.match(handoff,/SetWindowPos \(hwnd, HWND_NOTOPMOST/);
 assert.match(handoff,/::SetForegroundWindow \(hwnd\)/);
 assert.match(handoff,/window_->grabKeyboardFocus\(\)/);
 assert.doesNotMatch(handoff,/startTimer|engine_\.start|setAlwaysOnTop\s*\(/);
 assert.match(app,/if \(isAutoUpdateHealthProbe\(\)\)\s*\{\s*if \(window_\) window_->setVisible \(false\);/);
});

test('Aurora V4 compact photographic chassis, chrome sweep, original fader and canonical LEDs',()=>{
 const splash=read('src/ArSonMixStartupSplash.h');
 const cmake=read('CMakeLists.txt');
 const svg=read('assets/startup/arsonmix-aurora-loading.svg');
 const chassis=readFileSync('assets/startup/aurora-v3-chassis.png');
 const brand=readFileSync('assets/startup/aurora-wordmark-chromium.png');
 const thumb=readFileSync('assets/startup/aurora-fader-silver.png');
 assert.deepEqual(thumb,readFileSync('web/assets/faders/FADER-ARI-SILVER.png'));
 for(const [png,w,h] of [[chassis,320,320],[brand,384,128]]){
   assert.equal(png.subarray(0,8).toString('hex'),'89504e470d0a1a0a');
   assert.equal(png.readUInt32BE(16),w);
   assert.equal(png.readUInt32BE(20),h);
   assert.equal(png[25],6);
   assert.ok(png.length<128*1024);
 }
 assert.ok(chassis.length+thumb.length<100*1024);
 assert.ok(brand.length<40*1024);
 {
   const safe=155-Math.hypot(84,120);
   assert.ok(safe>8);
 }
 assert.match(cmake,/assets\/startup\/aurora-v3-chassis\.png/);
 assert.match(cmake,/assets\/startup\/aurora-fader-silver\.png/);
 assert.equal((splash.match(/juce::ImageFileFormat::loadFrom/g)||[]).length,1);
 assert.match(splash,/chassis_ \(loadSoftwareImage/);
 assert.match(splash,/thumb_ \(loadSoftwareImage/);
 assert.match(splash,/juce::SoftwareImageType\(\)\.convert \(decoded\)/);
 assert.match(splash,/UpdateLayeredWindow \(hwnd, screen, &position, &extent, memory/);
 assert.match(splash,/AC_SRC_ALPHA/);
 assert.match(splash,/frame\.clear \(frame\.getBounds\(\)\)/);
 assert.match(splash,/meterPainter_\.prepare \(meterRows, true\)/);
 const images=[...svg.matchAll(/data:image\/png;base64,([A-Za-z0-9+/=]+)"/g)].map(m=>Buffer.from(m[1],'base64'));
 assert.deepEqual(images,[chassis,thumb]);
 assert.match(svg,/prefers-reduced-motion/);
 assert.doesNotMatch(splash,/LIVE DIGITAL MIXER|Loading mixer interface\.\.\.|Preparing audio device\.\.\.|Opening mixer\.\.\./);
 assert.match(splash,/PortraitLedPainter meterPainter_/);
 assert.match(splash,/LaneState lanes_\[2\]/);
 assert.match(splash,/lanes_\[lane\]\.update \(animationDb \(ms, lane\), ms, meterRows\)/);
 assert.match(splash,/meterPainter_\.paint \(g, 0\.0f, 0\.0f, lanes_\[lane\]\)/);
 assert.match(splash,/4800\.0/);
 assert.match(splash,/static constexpr int splashSize = 320/);
 assert.match(splash,/rimShine_ \(makeRimShine\(\)\)/);
 assert.match(splash,/std::fmod \(ms, 3200\.0\)/);
 assert.match(splash,/rimCacheWidth = 200, rimCacheHeight = 48/);
 assert.match(splash,/juce::Image image \(juce::Image::ARGB, rimCacheWidth, rimCacheHeight, true, juce::SoftwareImageType\{\}\)/);
 assert.match(splash,/drawImageTransformed \(rimShine_,\s*juce::AffineTransform::translation \(rimCacheX, rimCacheY\)\.followedBy \(\s*juce::AffineTransform::rotation/);
 assert.match(splash,/const auto y = static_cast<float> \(125\.0 \+ 35\.0 \* std::sin \(phase\)\)/);
 assert.match(splash,/g\.drawImage \(thumb_, juce::Rectangle<float> \(206\.0f, y, 42\.0f, 84\.0f\)/);
 assert.match(svg,/animation:shine 3\.2s linear infinite/);
 assert.match(svg,/width="320" height="320" viewBox="0 0 360 360"/);
 assert.match(splash,/std::thread \(\[this\] \{ run\(\); \}\)/);
 assert.match(splash,/MsgWaitForMultipleObjectsEx/);
 assert.match(splash,/worker_\.join\(\)/);
 assert.match(splash,/firstPaintMs_\.store \(elapsedMs\(\)\)/);
 assert.match(splash,/std::chrono::microseconds \(16667\)/);
 assert.doesNotMatch(splash,/opaqueCover_|beginPeerWarmup|mixerBounds|setBounds \(/);
 assert.match(main,/DwmSetWindowAttribute \(hwnd, DWMWA_CLOAK/);
 assert.doesNotMatch(main,/splash_->beginPeerWarmup|window_->setAlpha \(masked/);
 assert.match(main,/withEventListener \("arMixStartupFramePresented"/);
 assert.match(main,/startupPresentationRequested_ = true;\s*browser_\.evaluateJavascript/);
 assert.match(main,/requestAnimationFrame\(\(\) => requestAnimationFrame\(\(\) =>\s*window\.__JUCE__\.backend\.emitEvent\("arMixStartupFramePresented"/);
 const presentation=main.slice(main.indexOf('// The authenticated embedded UI can be presented'),main.indexOf('// Health probes verify WebView/native readiness'));
 assert.match(presentation,/!updaterProbeMode_ && browser_\.loaded && !startupPresentationReleased_/);
 assert.match(presentation,/STARTUP_GUI_REVEAL_WITHOUT_FRAME_RECEIPT/);
 assert.doesNotMatch(presentation,/engine_\.stop|stopTimer|startupIsolatedRestorePending_|mixerSessionStartupInspected_|consoleSubscribed_/);
 assert.ok(main.indexOf('// The authenticated embedded UI can be presented')<main.indexOf('if (!audioEngineStarted_)'));
 assert.match(main,/\(!updaterProbeMode_ && !mixerWindowPresented_\)/);
 assert.match(main,/if \(stage != 2 \|\| isAutoUpdateHealthProbe\(\)\)\s*splash_\.reset\(\);/);
 assert.match(main,/presentMixerOnStartup\(\);\s*if \(splash_ && \(!startupMixerPresented_ \|\| !splash_->beginDissolve\(\)\)\)\s*splash_\.reset\(\);/);
 assert.match(main,/if \(splash_ && splash_->finished\(\)\) splash_\.reset\(\);/);
 assert.doesNotMatch(splash,/ImageConvolutionKernel|GaussianBlur|MessageManagerLock/);
});

test('Aurora native presenter is independent, per-pixel alpha and bounded',()=>{
 const splash=read('src/ArSonMixStartupSplash.h');
 const model=read('src/StartupSplashProgress.h');
 const windows=splash.slice(splash.indexOf('class ArSonMixStartupSplash final'),splash.indexOf('// Portable fallback'));
 assert.match(windows,/std::atomic<double> firstPaintMs_/);
 assert.match(windows,/dissolveStartedMs_\.store \(armix::startup::splashDissolveStartMs/);
 assert.match(windows,/splashDissolveAlpha \(now - start\)/);
 assert.match(windows,/if \(alpha <= 0\.0f\) break/);
 assert.match(windows,/::DestroyWindow \(hwnd\)/);
 assert.match(windows,/::SetEvent \(stop_\)/);
 assert.match(windows,/worker_\.join\(\)/);
 assert.match(windows,/if \(deadline < wall\) deadline = wall \+ period/);
 assert.match(windows,/WS_EX_NOACTIVATE \| WS_EX_TRANSPARENT/);
 assert.match(model,/splashMinimumVisibleMs = 1000\.0/);
 assert.match(model,/splashDissolveMs = 240\.0/);
 assert.doesNotMatch(windows,/juce::Component|MessageManager|setAlpha \(|SetLayeredWindowAttributes/);
 assert.match(main,/if \(!setStartupCompositorCloaked \(true\)\)[\s\S]*?onStartupStage_ \(3\)/);
 assert.doesNotMatch(main,/Startup preparation did not finish/);
 assert.match(main,/WEBVIEW2_GUI_READY_TIMEOUT/);
});

test('splash phase profiling reuses the existing diagnostic without new disk writes',()=>{
 const splash=read('src/ArSonMixStartupSplash.h');
 const model=read('src/StartupSplashProgress.h');
 assert.ok(splash.indexOf('const double startedMs_')<splash.indexOf('AuroraArtwork art_;'));
 assert.match(splash,/progress_\.markAssetsDecoded \(elapsedMs\(\)\);/);
 assert.match(splash,/firstPaintMs_\.store \(elapsedMs\(\)\)/);
 assert.match(splash,/maxFrameGapMs_\.store/);
 assert.match(splash,/getMillisecondCounterHiRes\(\) - startedMs_/);
 assert.match(model,/if \(firstPaintMs_ < 0\.0\)/);
 assert.match(model,/if \(assetsDecodedMs_ < 0\.0\)/);
 assert.match(model,/guiHandshakeMs_ = elapsedMs;/);
 assert.match(model,/handoffMs_ = elapsedMs;/);
 assert.match(main,/writeStartupDiagnostic\("GUI_READY",\s*splash_ \? splash_->timingSummary\(\) : juce::String\{\}\);/);
 assert.doesNotMatch(splash,/juce::File|replaceWithText|callAsync/);
 assert.doesNotMatch(model,/juce::|#include|std::thread/);
 assert.match(read('CMakeLists.txt'),/add_test\(NAME StartupSplashCheckpointTiming COMMAND ARMixStartupSplashProgressTests\)/);
});

test("dedicated native FIELD starts without constructing or negotiating a WebView",()=>{
 const source=readFileSync('src/Main.cpp','utf8');
 const relay=source.slice(source.indexOf('class NativeMixerEventRelay'),source.indexOf('class PluginEditorWindow'));
 assert.match(relay,/static constexpr bool created\(\) noexcept \{ return false; \}/);
 assert.match(relay,/if\(onNativeEvent\)onNativeEvent\(event,payload\)/);
 assert.doesNotMatch(relay,/WebBrowserComponent|make_unique<Browser>|goToURL|openCompatibility/);
 assert.doesNotMatch(source,/browser_\.openCompatibility\(/);
 assert.match(source,/make_unique<armix::native_mixer::NativeMixerHostSurface>\(\s*\[this\]\(juce::var request\)\{dispatchNativeMixerIntent/);
 assert.match(source,/#if !defined\(ARMIX_NATIVE_MIXER_PRIMARY\)\s*, browser_ \(\s*webViewOptions/);
 assert.match(source,/#if !defined\(ARMIX_NATIVE_MIXER_PRIMARY\)\s*browser_\.goToURL/);
 // Windows always mounts the dock shell for Record/DLMS, even without CEF.
 // Compiled Browser controls can report missing runtime. Neither path creates the legacy WebView.
 const nativeAttach=source.slice(source.indexOf('nativeMixerHost_->showNative(true);'),
                                source.indexOf('setName("ArSonMix - Native SVG / JUCE FIELD")'));
 assert.match(nativeAttach,/^nativeMixerHost_->showNative\(true\);/);
 assert.match(nativeAttach,/#if defined\(_WIN32\)\s*browserHost_=std::make_unique<armix::browser::WebViewBrowserHost>\(\*nativeMixerHost_,\s*engine_\.browserInput\(\),settingsDirectory\(\),armix::browser::WebViewBrowserHost::Presentation::nativeMixer\);/);
 assert.match(nativeAttach,/setContentNonOwned\(browserHost_\.get\(\),false\);\s*#else\s*setContentNonOwned\(nativeMixerHost_\.get\(\),false\);\s*#endif/);
 assert.doesNotMatch(nativeAttach,/browser_\.goToURL|webViewOptions|JUCE_WEB_BROWSER/);
 const featureGate=nativeAttach.slice(nativeAttach.indexOf('if(armix::browser::WebViewBrowserHost::compiledIn())'));
 assert.match(featureGate,/^if\(armix::browser::WebViewBrowserHost::compiledIn\(\)\)\{[\s\S]*?nativeMixerHost_->onBrowser=\[this\]/);
 assert.match(featureGate,/\};\s*\}\s*setContentNonOwned\(browserHost_\.get\(\),false\);/);
 assert.doesNotMatch(nativeAttach.slice(0,nativeAttach.length-featureGate.length),/nativeMixerHost_->onBrowser=/);
 const host=readFileSync('src/browser/WebViewBrowserHost.h','utf8');
 assert.match(host,/#if !defined\(ARMIX_BROWSER_WORKSPACE\)\s*return false; \/\/ Dock shell remains available in non-CEF builds\./);
 assert.match(source,/#if defined\(ARMIX_NATIVE_MIXER_PRIMARY\)\s*writeStartupDiagnostic\("NATIVE_JUCE_STARTUP"\);\s*#else\s*writeStartupDiagnostic\("WEBVIEW_PROFILE_PREFLIGHT"\)/);
 assert.match(source,/return nativeGuiReady_;\s*#else\s*return browser_\.loaded;/);
 assert.doesNotMatch(source,/return nativeGuiReady_ \|\| browser_\.loaded/);
 assert.match(source,/if \(!mixerPresentationReady\(\) \|\|\s*#if !defined\(ARMIX_NATIVE_MIXER_PRIMARY\)\s*\(!updaterProbeMode_ && !mixerWindowPresented_\) \|\|\s*#endif\s*mixerSessionWorker_/);
 assert.match(source,/bool launchSmartUpdater \(bool applyStaged,bool checkNow=false\)\s*\{\s*#if defined\(ARMIX_NATIVE_MIXER_PRIMARY\)\s*juce::ignoreUnused\(applyStaged,checkNow\);return false;/);
 assert.match(source,/browser_\.isShowing\(\)\|\|browser_\.created\(\)/);
 assert.match(source,/result->setProperty\("visibleStrips",static_cast<int>\(strips\)\)/);
});

test("native modal siblings keep precedence across Record, DLMS, and explicit YouTube navigation",()=>{
 const shell=read('src/native_mixer/NativeMixerPilotWindow.h');
 assert.match(shell,/std::array<juce::Component\*,4>\{&audioPanel,&project,&groupConfirm,&showLibrary\}\)\s*overlay->setAlwaysOnTop\(true\);/);
 assert.match(shell,/if\(result==14\)safe->openYouTubeChannelShortcut\(\);\s*else if\(safe->onBrowser\)safe->onBrowser\(result-13\);/);
 assert.match(shell,/quickYouTube\.onClick=\[this\]\{openYouTubeChannelShortcut\(\);\}/);
 const dock=read('src/browser/WebViewBrowserHost.h');
 assert.match(dock,/if\(editor\)\{[\s\S]*?workspace_\.suspendDockPresentation\(\)/);
 assert.match(dock,/nativePaneBelowRibbon\(g\.mixer,ribbon\)[\s\S]*?if\(!editor&&!tuning&&!remote\)workspace_\.place\(area,g\)/);
 assert.match(dock,/if\(bodyView->getParentComponent\(\)!=&mixer_\)mixer_\.addChildComponent\(bodyView\);/);
});

test("selecting a native ribbon workflow restores the mixer body under that ribbon",()=>{
 const shell=read('src/native_mixer/NativeMixerPilotWindow.h');
 assert.match(shell,/tabs\[i\]->onClick=\[this,i\]\{\s*const auto workflow=workflowTabs\(\)\[i\]->workflow\(\);\s*if\(workflow==Workflow::audioIo&&nativeActive\(\)\)\{showMixerWorkflow\(workflow\);openAudioIo\(\);return;\}\s*if\(workflow==Workflow::dlms\)\{openDlms\(\);return;\}\s*if\(workflow==Workflow::record\)\{openRecord\(\);return;\}\s*showMixerWorkflow\(workflow\);/);
 assert.match(shell,/void showMixerWorkflow\(Workflow i\)\{[\s\S]*?if\(nativeActive\(\)&&onBodyWorkspace\)onBodyWorkspace\(BodyWorkspace::mixer\);\s*selectWorkflow\(i\);/);
 assert.match(shell,/audioPanel\.onInspect=\[this\]\{audioPanel\.hide\(\);showMixerWorkflow\(Workflow::routing\);native\.toggleRoutesNavigator\(true\);\};/);
 assert.match(main,/if\(editorPlacement_\.desired!=Placement::hidden&&editorPlacement_\.desired!=Placement::floating\)\s*setAudioEditorPlacement\(Placement::hidden\);/);
});

test("native primary explicitly retains the pinned shared mixer lock after worker dispatch",()=>{
 const source=readFileSync('src/Main.cpp','utf8');
 const start=source.indexOf('void initialise (const juce::String& commandLine) override');
 const init=source.slice(start,source.indexOf('void timerCallback() override',start));
 const lock=init.indexOf('nativeMixerInstanceLock_=std::make_unique<juce::InterProcessLock>("juceAppLock_ArSonMix")');
 assert.ok(lock>init.indexOf('armix::vst::ScanIsolation::isWorker(args)'));
 assert.ok(lock<init.indexOf('updateRunningMutex_ = ::CreateMutexW'));
 assert.ok(lock<init.indexOf('splash_ = std::make_unique<ArSonMixStartupSplash>'));
 assert.match(init,/if\(!nativeMixerInstanceLock_->enter\(0\)\)\{[\s\S]*?setApplicationReturnValue\(2\);[\s\S]*?showRecoveryNotice\("ArSonMix already running"[\s\S]*?return;\s*\}/);
 assert.match(source,/std::unique_ptr<juce::InterProcessLock> nativeMixerInstanceLock_/);
});
test("normal native startup observes the real canonical surface and no-argument launch",()=>{
 const source=readFileSync('src/Main.cpp','utf8');
 assert.match(source,/!nativePrimaryStartupRecorded_&&!updaterProbeMode_&&\s*mixerSessionStartupInspected_&&nativeGuiReady_/);
 assert.match(source,/receipt->setProperty\("noArguments",juce::JUCEApplication::getCommandLineParameterArray\(\).isEmpty\(\)\)/);
 assert.match(source,/receipt->setProperty\("outputsDisarmed",engine_\.allOutputsDisarmed\(\)\)/);
 const script=readFileSync('scripts/verify_native_mixer_normal_launch.ps1','utf8');
 assert.match(script,/Start-Process -FilePath \$probeExe -WorkingDirectory \$copy -PassThru/);
 assert.doesNotMatch(script,/-ArgumentList/);
 assert.match(script,/startup-device-open\.pending/);
 assert.match(script,/NATIVE_NORMAL_LAUNCH_COLLISION_FAILED/);
});
test("native file menu reuses canonical session operations",()=>{
 const host=readFileSync('src/native_mixer/NativeMixerPilotWindow.h','utf8');
 const source=readFileSync('src/Main.cpp','utf8');
 assert.match(host,/menu\.showMenuAsync[\s\S]*?safe->nativeActive\(\)[\s\S]*?"nativeMixerFileOpen":"nativeMixerFileSave"[\s\S]*?safe->dispatchFile/);
 assert.match(source,/if\(action=="nativeMixerFileSave"\|\|action=="nativeMixerFileOpen"\) \{\s*chooseMixerFile\(action=="nativeMixerFileSave"\)/);
});

test("native DLMS tab uses the canonical workspace and top shortcuts remain real controls",()=>{
 const shell=read("src/native_mixer/NativeMixerPilotWindow.h");
 assert.match(shell,/selectWorkflow\(Workflow::dlms\);onBodyWorkspace\(BodyWorkspace::dlms\);/);
 assert.match(shell,/quickSoundPad\.setToggleState\(true,juce::dontSendNotification\)/);
 assert.match(shell,/quickSoundPad\.setToggleState\(false,juce::dontSendNotification\)/);
 assert.match(shell,/void openYouTubeChannelShortcut\(\)[\s\S]*?showMixerWorkflow\(Workflow::mixer\);\s*onBrowserShortcut\(browserShortcuts\.front\(\)\);/);
 assert.match(shell,/attachOwnedFloatingWindow\(window,\*owner\)/);
});

test('native context menu keeps the click coordinate and MIDI Learn uses authoritative target identity',()=>{
 const bank=read('src/native_mixer/NativeMixerBank.h');
 const midi=read('src/native_mixer/NativeMidiPanel.h');
 assert.match(bank,/onFxSlot\(id,i,instance,true,e\.getScreenPosition\(\)\)/);
 assert.match(bank,/onFxRack\(channel\.id,e\.getScreenPosition\(\)\)/);
 assert.match(bank,/withTargetScreenArea\(\{at\.x,at\.y,1,1\}\)/);
 assert.match(bank,/showMenuAsync\(pointerMenu\(at\),/);
 assert.match(bank,/action\.slot>=c->effects\.size\(\)\|\|c->effects\[action\.slot\]\.instance!=action\.instance/);
 assert.match(bank,/openMidiLearn\(c->id,"SET_FX_SLOT_BYPASS",action\.instance\)/);
 assert.match(main,/if\(action=="nativeAuxMidi"\)\{openNativeMidi\(request\);return;\}/);
 assert.match(midi,/row\.getProperty\("channelId",\{\}\)==id&&row\.getProperty\("operation",\{\}\)==op&&\s*row\.getProperty\("insertId",\{\}\)\.toString\(\)==insert&&row\.getProperty\("admitted",\{\}\)==juce::var\(true\)/);
});

test("native ribbon cannot stop audio and explicitly restores verified MAIN from a held session",()=>{
 const host=read('src/native_mixer/NativeMixerPilotWindow.h');
 const bank=read('src/native_mixer/NativeMixerBank.h');
 assert.doesNotMatch(host,/stop\{"!"\}|onPanic|Emergency stop audio/);
 assert.match(host,/resumeAudio\.setVisible\(nativeSelected&&outputHeld\)/);
 assert.match(host,/if\(outputHeld&&onResumeAudio\)onResumeAudio\(\)/);
 assert.match(main,/onResumeAudio=\[this\]\{[\s\S]*?if\([^\n]*!operatorOutputMuted_\)return;[\s\S]*?setProperty\("action","monitor"\);\s*request->setProperty\("value",true\);\s*onAction/);
 assert.match(main,/driverBufferPeakLeft[\s\S]{0,105}driverBufferPeakRight[\s\S]{0,230}callbackFault,operatorOutputMuted_,outputSignal/);
 assert.match(host,/held\?"MAIN paused"[\s\S]{0,125}recentSignal\?"Audio output active"/);
 assert.match(bank,/message=="Unavailable"\|\|message=="Accepted"/);
 assert.match(bank,/append\(rackGate\.status,"FX action: "\)/);
});
