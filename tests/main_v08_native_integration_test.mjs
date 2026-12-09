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
 assert.match(splash,/setOpaque \(opaqueCover_\)/);
 assert.match(splash,/transparentPeer_ = juce::Desktop::canUseSemiTransparentWindows\(\)/);
 assert.doesNotMatch(splash,/WebBrowserComponent|AudioDeviceManager|repaintTimer/);
 const startup=main.slice(main.indexOf('class ConsoleApp final'));
 assert.ok(startup.indexOf('make_unique<ArSonMixStartupSplash>') <
           startup.indexOf('make_unique<ConsoleWindow>'));
 assert.match(startup,/startTimer \(90\)/);
 assert.match(startup,/if \(stage >= 2\)/);
 assert.match(main,/onStartupStage_ \(1\)/);
 assert.match(main,/onStartupStage_ \(2\)/);
});

test('startup handoff raises mixer once after splash, without permanent topmost or probe focus',()=>{
 const app=main.slice(main.indexOf('class ConsoleApp final'));
 const warm=main.slice(main.indexOf('if (!webViewPeerWarmed_)'),
                       main.indexOf('// Existing message-thread 12 Hz timer',main.indexOf('if (!webViewPeerWarmed_)')));
 assert.match(warm,/setVisible \(true\);/);
 assert.doesNotMatch(warm,/\btoBack\s*\(/,'warm compositor must not bury the mixer');
 assert.match(app,/else if \(stage == 2\)\s*presentMixerOnStartup\(\);/);
 const handoff=app.slice(app.indexOf('void presentMixerOnStartup()'),
                         app.indexOf('void serviceSmartUpdateAcknowledgement()'));
 assert.match(handoff,/if \(startupMixerPresented_ \|\| !window_ \|\| isAutoUpdateHealthProbe\(\)\)/);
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

test('Aurora circular splash retains exact embedded brand, bounded geometry and transparent exterior',()=>{
 const splash=read('src/ArSonMixStartupSplash.h');
 const svg=read('assets/startup/arsonmix-aurora-loading.svg');
 const cmake=read('CMakeLists.txt');
 assert.match(cmake,/ARMIX_BRAND_DIR\}\/arsonmix-256\.png/);
 assert.match(splash,/BinaryData::arsonmix256_png,/);
 assert.match(splash,/BinaryData::arsonmix256_pngSize/);
 assert.equal((splash.match(/juce::ImageFileFormat::loadFrom/g)||[]).length,1);
 assert.match(splash,/g\.drawImageWithin \(brand_, 112, 61, 136, 136,\s*juce::RectanglePlacement::centred/);
 assert.match(splash,/centreWithSize \(360, 360\)/);
 assert.match(splash,/g\.fillAll \(opaqueCover_ \? juce::Colour \(0xff0b1823\)\s*: juce::Colours::transparentBlack\)/);
 assert.match(splash,/juce::jmin \(1\.0f, juce::jmin \(width, height\) \/ 360\.0f\)/);
 assert.match(splash,/\(width - 360\.0f \* scale\) \* 0\.5f,\s*\(height - 360\.0f \* scale\) \* 0\.5f/);
 assert.doesNotMatch(splash.slice(splash.indexOf('void paint'),splash.indexOf('private:')),/loadFrom|ImageCache|ImageConvolutionKernel|GaussianBlur/);
 const png=svg.match(/data:image\/png;base64,([A-Za-z0-9+/=]+)"/);
 assert.ok(png);
 assert.deepEqual(Buffer.from(png[1],'base64'),readFileSync('assets/icon/arsonmix-256.png'));
 assert.match(svg,/viewBox="0 0 360 360"/);
 assert.match(svg,/prefers-reduced-motion:reduce/);
 assert.doesNotMatch(svg,/<rect\b|https?:\/\/[^"]+\.(png|jpg)/);
 for(const [w,h] of [[360,360],[740,420],[1366,768],[1920,1080],[3440,1440],[320,200],[1,1]]){
   const s=Math.min(1,Math.min(w,h)/360);
   const x=(w-360*s)/2,y=(h-360*s)/2;
   assert.ok(s>0&&x>=-1e-7&&y>=-1e-7&&x+360*s<=w+1e-7&&y+360*s<=h+1e-7);
   assert.ok(Math.abs(x+180*s-w/2)<1e-7&&Math.abs(y+180*s-h/2)<1e-7);
 }
});

test('Aurora motion is indeterminate; actual checkpoint and bounded peer fallback own readiness',()=>{
 const splash=read('src/ArSonMixStartupSplash.h');
 const model=read('src/StartupSplashProgress.h');
 const setStage=splash.slice(splash.indexOf('void setStage'),splash.indexOf('juce::String timingSummary'));
 assert.match(model,/if \(stage <= stage_ \|\| stage > 2\)/);
 assert.match(setStage,/if \(progress_\.advance \(stage, elapsedMs\(\)\)\)\s*repaint\(\);/);
 assert.doesNotMatch(setStage,/jlimit|clamp/);
 assert.match(model,/int stage_ = 0;/);
 assert.match(splash,/const auto stage = progress_\.stage\(\)/);
 for(const status of ['Loading mixer interface...','Preparing audio device...','Opening mixer...']) assert.ok(splash.includes(status));
 assert.match(splash,/startTimerHz \(30\)/);
 assert.match(splash,/~ArSonMixStartupSplash\(\) override \{ stopTimer\(\); \}/);
 assert.match(splash,/drawAuroraRing \(g, elapsedMs\(\)\)/);
 assert.doesNotMatch(splash,/progress_\.fraction\(\)|Mixer interface ready|sleep|std::thread|ImageConvolutionKernel|GaussianBlur/);
 const timer=splash.slice(splash.indexOf('void timerCallback()'),splash.indexOf('void activateOpaqueFallback()'));
 assert.match(timer,/progress_\.stage\(\) == 0/);
 assert.match(timer,/elapsedMs\(\) - warmupStartedMs_ >= 2500\.0/);
 assert.match(timer,/activateOpaqueFallback\(\)/);
 assert.match(timer,/repaint \(getLocalBounds\(\)\.withSizeKeepingCentre/);
 const fallback=splash.slice(splash.indexOf('void activateOpaqueFallback()'),splash.indexOf('double elapsedMs()'));
 assert.ok(fallback.indexOf('opaqueCover_ = true')<fallback.indexOf('setBounds (mixerBounds_)'));
 assert.ok(fallback.indexOf('setBounds (mixerBounds_)')<fallback.indexOf('performAnyPendingRepaintsNow()'));
 assert.ok(fallback.indexOf('performAnyPendingRepaintsNow()')<fallback.indexOf('maskMixer_ (false)'));
 assert.match(splash,/if \(transparentPeer_\)\s*\{[\s\S]*?maskMixer_ \(true\);[\s\S]*?\}\s*else\s*activateOpaqueFallback\(\)/);
 assert.match(main,/splash_->beginPeerWarmup \(window_->getBounds\(\), \[this\] \(bool masked\)\s*\{\s*if \(window_\) window_->setAlpha \(masked \? 0\.0f : 1\.0f\);/);
 assert.match(main,/if \(onStartupStage_\) onStartupStage_ \(1\)/);
 assert.match(main,/if \(onStartupStage_\) onStartupStage_ \(3\)/);
 assert.match(main,/if \(splash_\) splash_->setStage \(stage\);\s*if \(stage >= 2\)/);
 assert.match(main,/if \(splash_ && window_\) window_->setAlpha \(1\.0f\);\s*splash_\.reset\(\); \/\/ no overlay over live mixer/);
 for(const colour of ['146775','20b3bd','59ded0','d9fff5']) assert.ok(splash.includes('0xff'+colour));
});

test('splash phase profiling reuses the existing diagnostic without new disk writes',()=>{
 const splash=read('src/ArSonMixStartupSplash.h');
 const model=read('src/StartupSplashProgress.h');
 assert.ok(splash.indexOf('const double startedMs_')<splash.indexOf('const juce::Image brand_'));
 assert.match(splash,/progress_\.markAssetsDecoded \(elapsedMs\(\)\);/);
 assert.match(splash,/if \(progress_\.firstPaintMs\(\) < 0\.0\)\s*progress_\.markFirstPaint \(elapsedMs\(\)\);/);
 assert.match(splash,/getMillisecondCounterHiRes\(\) - startedMs_/);
 assert.match(model,/if \(firstPaintMs_ < 0\.0\)/);
 assert.match(model,/if \(assetsDecodedMs_ < 0\.0\)/);
 assert.match(model,/guiHandshakeMs_ = elapsedMs;/);
 assert.match(model,/handoffMs_ = elapsedMs;/);
 assert.match(main,/writeStartupDiagnostic\("GUI_READY",\s*splash_ \? splash_->timingSummary\(\) : juce::String\{\}\);/);
 assert.doesNotMatch(splash,/juce::File|replaceWithText|callAsync|std::thread/);
 assert.doesNotMatch(model,/juce::|#include|std::thread/);
 assert.match(read('CMakeLists.txt'),/add_test\(NAME StartupSplashCheckpointTiming COMMAND ARMixStartupSplashProgressTests\)/);
});
