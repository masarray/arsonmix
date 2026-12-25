// Zero-dependency structural regression: desktop caption owns native buttons;
// wire remains a geometry projection and never mutates the audio graph on resize.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const root = path.join(__dirname, '..');
const read = p => fs.readFileSync(path.join(root, p), 'utf8');
const main = read('src/Main.cpp'), chrome = read('src/ArSonWindowChrome.h');
const page = read('site/preview-v2/index.html');
const css = read('site/preview-v2/assets/mixer-chrome-material.css');
const bridge = read('web/approved-native-bridge.js');
assert.match(main, /setLookAndFeel \(&mixerCaption_\)/);

// Regression for a real WebView2-hosted desktop: JUCE DocumentWindow's
// activeWindowStatusChanged() disables caption buttons whenever its focus
// bookkeeping reports inactive. A WebView2 child HWND may own Windows focus,
// so these three real native controls must stay enabled and responsive to
// their existing over/down transitions even on focus handoff.
const nativeWindowConstructor=main.slice(main.indexOf('explicit ConsoleWindow ('),
                                          main.indexOf('~ConsoleWindow()'));
assert.match(nativeWindowConstructor,/setLookAndFeel \(&mixerCaption_\);[\s\S]*?setUsingNativeTitleBar \(false\);[\s\S]*?setTitleBarButtonsRequired \(allButtons, false\);/);
const activation=main.slice(main.indexOf('void activeWindowStatusChanged() override'),
                            main.indexOf('~ConsoleWindow()'));
assert.match(activation,/juce::DocumentWindow::activeWindowStatusChanged\(\);/);
assert.match(activation,/for \(auto\* control : \{ getMinimiseButton\(\), getMaximiseButton\(\), getCloseButton\(\) \}\)/);
assert.match(activation,/control->setEnabled \(true\)/);
assert.doesNotMatch(activation,/startTimer|setAlwaysOnTop|toFront|SetForegroundWindow|engine_/);
assert.match(chrome,/void paintButton \(juce::Graphics& g, bool over, bool down\) override/);
assert.match(chrome,/if \(over \|\| down\)/);

assert.match(main, /setUsingNativeTitleBar \(false\)/);
assert.match(main, /setTitleBarHeight \(31\)/); // fallback until ribbon handshake
const windowChrome=main.slice(main.indexOf('void publishRibbonWindowState()'),main.indexOf('void activeWindowStatusChanged() override'));
assert.match(windowChrome,/!ribbonChromeRequested_ \|\| !browser_\.loaded \|\| !browser_\.isShowing\(\)/);
assert.match(windowChrome,/setTitleBarHeight\(0\)/);
assert.doesNotMatch(windowChrome,/setTitleBarButtonsRequired\(0/); // preserve desktop style flags and Alt+F4
assert.match(windowChrome,/setMinimised\(true\)/);
assert.match(windowChrome,/operation=="TOGGLE_MAXIMISE"\)\s*\{\s*toggleMixerMaximise\(\);/);
const maximise=main.slice(main.indexOf('void toggleMixerMaximise()'),main.indexOf('void publishRibbonWindowState()'));
assert.match(maximise,/if\(operatorFullscreen_\)\s*\{\s*toggleOperatorFullscreen\(\);[^\n]*\n\s*return;/);
assert.match(maximise,/setFullScreen\(!isFullScreen\(\)\);\s*refreshVisibleFloatingOwners\(\);/);
assert.match(windowChrome,/safe->closeButtonPressed\(\)/);
assert.match(windowChrome,/arMixRibbonWindowState/);
assert.doesNotMatch(windowChrome,/engine_|quit\(\)/);
if (main.includes('integratedCaption')) {
 const fullscreen=main.slice(main.indexOf('bool integratedCaption=ribbonChromeActive_;'));
 assert.match(fullscreen,/integratedCaption=integratedCaption\|\|\(nativeMixerHost_&&nativeMixerHost_->nativeActive\(\)\);/);
 assert.match(fullscreen,/setTitleBarHeight\(integratedCaption \? 0 : 31\)/);
} else {
 assert.match(main,/setTitleBarHeight\(ribbonChromeActive_ \? 0 : 31\)/);
}
const ribbon=read('site/preview-v2/assets/clean-ribbon-v6.js');
assert.match(ribbon,/windowSend\('READY'\)/);
assert.match(ribbon,/windowAdmitted\)windowSend\(operation\)/);
assert.doesNotMatch(ribbon,/requestFullscreen|window\.close\(/);
assert.match(main, /setLookAndFeel \(nullptr\)/);
assert.match(chrome, /M6\.4,19L5,17\.6L10\.6,12/);
assert.match(chrome, /M6,21V19H18v2H6Z/);
assert.match(chrome, /M3,21V3H21V21H3Z/);
assert.match(chrome, /constexpr int buttonWidth = 34/);
// Preserve the existing 12px caption default while permitting the approved
// Dynamic EQ 16px glyph in the same 24px hit target.
assert.match(chrome, /MixerCaptionButton \(int kind, float glyphSize = 12\.0f\)/);
assert.match(chrome, /b\.getCentreX\(\) - size\*\.5f, b\.getCentreY\(\) - size\*\.5f, size, size/);
assert.match(chrome, /juce::jmin\(b\.getWidth\(\),b\.getHeight\(\)\)-4\.0f/);
const deq=read('engine/builtin_fx/dynamic_eq/DynamicEqEditor.h');
assert.match(deq,/FloatingCloseButton close_\{"Close Dynamic EQ"\}/);
assert.match(deq,/close_\.setBounds\(rect\(922,15,24,24\)/);
// Exact semantic hover/pressed palette of the REAL JUCE caption, not WebView.
const palette = chrome.slice(chrome.indexOf('static CaptionPalette paletteFor'),
                             chrome.indexOf('static std::unique_ptr<juce::Drawable> load'));
assert.ok(palette.length > 300, 'native caption must own one state palette');
assert.match(chrome, /const auto palette = paletteFor \(kind_\)/);
assert.match(chrome, /down \? palette\.pressedFace : palette\.hoverFace/);
assert.match(chrome, /down \? palette\.pressedEdge : palette\.hoverEdge/);
assert.match(palette, /closeButton[\s\S]*?0xff5c3039[\s\S]*?0xffab5864[\s\S]*?0xffef3e50[\s\S]*?0xffff8993/);
assert.match(palette, /minimiseButton[\s\S]*?0xff244e3a[\s\S]*?0xff4ead7a[\s\S]*?0xff1fb76b[\s\S]*?0xff8be2b4/);
assert.match(palette, /0xff584929[\s\S]*?0xffbc9544[\s\S]*?0xffe5ae2b[\s\S]*?0xffffdf81/);
assert.doesNotMatch(palette, /0xff50d4e7|0xff67b9ff|0xff168fa7|0xff287abd/);
assert.match(chrome, /drawRoundedRectangle/);
assert.match(chrome, /parent->isFullScreen\(\)/);

/* Dark-ink pressed glyphs are prebuilt once, not reparsed/recoloured when
   paintButton receives a hover or pointer-down transition. Maintain WCAG
   non-text graphic contrast against the luminous green/amber pressed faces. */
assert.match(chrome, /pressedIcon_ = load \(iconPath, kind == juce::DocumentWindow::minimiseButton/);
assert.match(chrome, /pressedRestoreIcon_ = load \(restorePath/);
assert.match(chrome, /const bool restoring = kind_ == juce::DocumentWindow::maximiseButton/);
assert.match(chrome, /down && pressedRestoreIcon_ != nullptr/);
assert.match(chrome, /down && pressedIcon_ != nullptr/);
assert.match(chrome, /static std::unique_ptr<juce::Drawable> load \(const char\* path, const char\* ink/);
const paint = chrome.slice(chrome.indexOf('void paintButton '), chrome.indexOf('private:\n    struct CaptionPalette'));
assert.doesNotMatch(paint, /Drawable::createFromSVG|XmlDocument::parse|std::make_unique|new juce::/);
const luminance = hex => {
  const rgb = hex.match(/[a-f0-9]{2}/gi).map(x=>parseInt(x,16)/255);
  return rgb.map(v=>v<=0.04045?v/12.92:((v+0.055)/1.055)**2.4)
    .reduce((sum,v,i)=>sum+v*[0.2126,0.7152,0.0722][i],0);
};
const contrast = (a,b) => {
  const [lighter,darker] = [luminance(a),luminance(b)].sort((x,y)=>y-x);
  return (lighter+0.05)/(darker+0.05);
};
assert.ok(contrast('1fb76b','103322')>=4.5,'green pressed minimise icon contrast');
assert.ok(contrast('e5ae2b','37280e')>=4.5,'amber pressed maximise/restore icon contrast');

assert.match(chrome, /GlyphArrangement::getStringWidthInt \(brandFont, word\)/);
assert.match(chrome, /paintPart \("Ar", juce::Colour/);
assert.match(chrome, /paintPart \("Son", juce::Colour/);
assert.match(chrome, /paintPart \("MiX", juce::Colour/);
assert.match(chrome, /Open Source Premium Digital Mixer/);
// The caption must expose the binary's actual version, not a copied release
// string or the historical fake 01.00. Narrow desktop widths keep the
// version ahead of the lower-priority description.
assert.match(chrome, /JUCE_APPLICATION_VERSION_STRING/);
assert.doesNotMatch(chrome, /Version 01\.00/);
assert.match(chrome, /0xffe8f6fc/);
assert.match(chrome, /getStringWidthInt \(subtitleFont, label\)/);
const cmake = read('CMakeLists.txt');
assert.match(cmake, /set\(ARMIX_RELEASE_TAG/);
assert.match(cmake, /ARMIX_EXACT_SOURCE_TAG/);
assert.match(cmake, /\$\{ARMIX_APP_VERSION\}/);
assert.doesNotMatch(cmake, /0\.5\.0-p2/);
assert.match(chrome, /charToString \(\(juce::juce_wchar\) 0x00a9\)/);
assert.match(chrome, /charToString \(\(juce::juce_wchar\) 0x00b7\)/);
assert.match(chrome, /const auto advance = juce::GlyphArrangement::getStringWidthInt/);
assert.match(chrome, /2026 SonKuPik/);
assert.doesNotMatch(chrome, /NATIVE SESSION/);
assert.ok(bridge.includes('classList?.add?.("armix-native-desktop")'));
const operatorCopy=require('../web/approved-native-contract.js').operatorMessage;
assert.match(bridge, /const operatorMessage=protocol\.operatorMessage/);
assert.match(bridge, /const NEEDS_REMAP="Audio connection lost"/);
assert.match(bridge, /MutationObserver\(sanitize\)/);
assert.match(bridge, /const nodes=\[transport,info,warning\]\.filter\(Boolean\)/);
assert.match(bridge, /const operatorTransport=operatorMessage\(transport\)/);
assert.match(bridge, /function paintAudioHealthFooter\(next\)/);
assert.match(bridge, /function paintFooterMetrics\(warning,health\)/);
assert.match(bridge, /warning\.replaceChildren\(nodes\.cpu,nodes\.rt,nodes\.ram\)/);
assert.match(bridge, /const displayWarning=telemetry\?/);
assert.match(bridge, /const healthSameEpoch=lastFooterHealth/);
assert.equal(operatorCopy('HARDWARE FAT PENDING'),'Mixer ready');
assert.doesNotMatch(bridge, /FAT PENDING/);
assert.doesNotMatch(bridge, /HARDWARE FAT PENDING/);
assert.match(bridge, /"OUTPUT ENABLED"/);
assert.match(bridge, /status\("Mixer settings updated"\)/);
assert.match(bridge, /element\.textContent=operatorMessage\(message\)/);
assert.match(bridge, /nativeToolbarGroup=name/);
assert.match(bridge, /toolbar\.insertBefore\(divider,element\)/);
assert.match(css, /html\.armix-native-desktop \.app \.command-bar\{\s*height:43px!important/);
assert.match(css, /\.armix-toolbar-divider\{display:none!important\}/);
assert.match(css, /html\.armix-native-desktop \.app > \.window-title\{display:none!important\}/);
assert.match(page, /function scheduleWireGeometryReflow\(\)/);
assert.match(page, /let wireFragmentGeometryDirty=false/);
assert.match(page, /wireMotion\.token;wireMotion\.key=null/);
assert.match(page, /if\(layer\?\.dataset\.edgeId===String\(edge\.id\)&&!wireFragmentGeometryDirty\)return/);
assert.match(page, /new ResizeObserver\(scheduleWireGeometryReflow\)/);
assert.match(page, /if\(drawn&&\(required!==drawn\|\|oldDock!==geometry\.dock\)\)\{/);
assert.match(page, /if\(wireGesture\)\{/);
assert.match(page, /wireGesture=null;wireSuppressClick=true/);
assert.match(page, /if\(faderGesture\)\{/);
assert.match(page, /render\(Math\.floor\(oldPage\*drawn\/required\)\); \/\/ structural bank change only/);
assert.match(page, /renderWireRouting\(\); \/\/ geometry-only/);
assert.match(page, /document\.addEventListener\('visibilitychange'/);
assert.doesNotMatch(page, /resizeQueued=false;render\(\)/);
// Reconciled main Player M3 controls must survive the native caption branch.
const playerHtml = read('site/preview-v2/assets/mixer-contextual-buttons.js');
// Player native metadata is now owned by the extracted pure archive codec.
const playerArchive = read('src/PlayerSetlistArchive.h');
assert.match(playerArchive, /struct PlayerTrackSettings/);
assert.match(playerArchive, /nextGeneratedName/);
const playerEditTransaction=read('src/PlayerSetlistEditTransaction.h');
assert.match(playerEditTransaction, /PlayerSetlistArchive::nextGeneratedName/);
assert.match(playerEditTransaction, /PlayerSetlistRepository::save/);
assert.match(main, /using Edit=armix::player::PlayerSetlistEditTransaction/);
assert.match(main, /auto outcome=Edit::apply/);
assert.match(playerEditTransaction, /replaceActiveTracks/);
assert.match(main, /commitPlayerTrackEdit/);
const libraryPlan=read('src/PlayerLibraryEditPlan.h');
assert.match(libraryPlan, /class PlayerLibraryEditPlan final/);
assert.match(libraryPlan, /static std::optional<Candidate> folder/);
assert.match(main, /PlayerLibraryEditPlan::append/);
assert.match(main, /PlayerLibraryEditPlan::folder/);
assert.match(main, /PlayerLibraryEditPlan::manualRelink/);
assert.match(main, /PlayerLibraryEditPlan::move/);
assert.match(main, /PlayerLibraryEditPlan::remove/);
assert.match(main, /PlayerLibraryEditPlan::undo/);
const playerProjection=read('src/PlayerStateProjection.h');
assert.match(playerProjection, /class PlayerStateProjection final/);
assert.match(playerProjection, /queueRevision/);
assert.match(playerProjection, /canUndoRemove/);
assert.match(main, /PlayerStateProjection/);
const playerProjectionHost=main.slice(main.indexOf('void emitPlayerState('),
  main.indexOf('void choosePlayerFiles()'));
assert.doesNotMatch(playerProjectionHost, /setProperty/);
assert.match(main, /Edit::replaceActiveTracks/);
assert.match(playerArchive, /static bool canUndoRemove/);
assert.match(main, /PlayerSetlistArchive::canUndoRemove/);
assert.match(main, /Setlist is full; remove a song before undoing/);
assert.doesNotMatch(main, /const int next=static_cast<int>\(playerSets_\.size\(\)\)\+1/);
assert.match(main, /using PlayerTrackSettings=armix::player::PlayerTrackSettings/);
const playerRepository=read('src/PlayerSetlistRepository.h');
assert.match(playerRepository, /class PlayerSetlistRepository final/);
assert.match(playerRepository, /juce::TemporaryFile staging\(target\)/);
assert.match(playerRepository, /overwriteTargetFileWithTemporary\(\)/);
assert.match(main, /PlayerSetlistRepository::load/);
assert.doesNotMatch(main, /PlayerSetlistRepository::save/);
assert.doesNotMatch(main, /void persistPlayerLibrary\(\)/);
assert.match(main, /commitPlayerMetadata/);
const playerLiveCommit=read('engine/player/PlayerLiveMetadataCommitPolicy.h');
assert.match(playerLiveCommit, /saveRejectedRollbackFailed/);
assert.match(main, /NativeMeta::run/);
assert.match(main, /stopPlayerAfterUnrecoveredMetadata/);
const persistence=main.slice(main.indexOf('void restorePlayerLibrary()'),
  main.indexOf('bool playerShowMaySwitchSet()'));
assert.doesNotMatch(persistence,
  /JSON::parse|JSON::toString|loadFileAsString|replaceWithText|juce::TemporaryFile/);

const cuePolicy=read('engine/player/PlayerCueEditPolicy.h');
assert.match(cuePolicy, /struct PlayerCueEditPolicy/);
assert.match(main, /CuePolicy::plan/);
const cueAction=main.slice(main.indexOf('if(action=="playerCueIn"'),
  main.indexOf('if(action=="playerPlay")'));
assert.ok(cueAction.indexOf('engine_.setPlayerCueRange(nextCue->in,nextCue->out)') >= 0);
assert.ok(cueAction.indexOf('commitPlayerTrackEdit(playerLibrary_,std::move(staged))') >
          cueAction.indexOf('engine_.setPlayerCueRange(nextCue->in,nextCue->out)'));
assert.match(cueAction, /engine_\.setPlayerCueRange\(cues\.cueIn,cues\.cueOut\)/);
assert.match(main, /action=="playerKeyStep" \|\| action=="playerTempoStep"/);
assert.match(main, /setPlayerPitchTempo\(next\.key,next\.tempo\)/);
assert.match(playerHtml, /id="playerKeyMinus"/);
assert.match(playerHtml, /id="playerTempoPlus"/);
assert.match(playerHtml, /armix-brand-mix/);
console.log('Native titlebar + supplied SVG + WIRE geometry contract PASS');

// Runtime scheduler test with fake DOM; no WebView2, no sound engine and no timer.
const vm = require('node:vm');
// User-visible status copy must never expose internal admission/QA or revision
// codes even if the preview or native error path emits one later.
assert.equal(typeof operatorCopy,'function','native presentation helper must be exported');
for(const raw of [
  'NATIVE PCM · HARDWARE FAT PENDING',
  'NATIVE PCM GRAPH ACCEPTED · FAT PENDING · device 3 · graph 3 · roster 94',
  'NATIVE PENDING_ACCEPTED_SNAPSHOT · awaiting authoritative readback',
  'WIRE not applied · native admission timed out; previous audio preserved',
  'NATIVE: STALE_NATIVE_WIRE_GRAPH · previous controls unchanged',
  'SIMULATED METERS · NO REAL AUDIO',
  'DEVICE_INIT_FAILED',
  'STALE_NATIVE_GRAPH_REVISION',
  'JUCE_CALLBACK_DIAGNOSTIC_FAT_PENDING',
  'HARDWARE FAT PENDING',
  'FAT PENDING',
  'NATIVE PCM GRAPH ACCEPTED · FAT PENDING · device 1',
  'MONITOR ON · OUT Headphones · NATIVE PCM · HARDWARE FAT PENDING'
]){
  const shown=operatorCopy(raw);
  assert.ok(shown.length>0);
  assert.doesNotMatch(shown,/\b(FAT|PCM|ACK|readback|graph|roster|epoch|revision|native|simulated|demo|admission)\b|NATIVE_/i);
}
assert.equal(operatorCopy('Mixer saved as .smix'),'Mixer saved as .smix');
assert.equal(operatorCopy('HARDWARE FAT PENDING'),'Mixer ready');
assert.equal(operatorCopy('MONITOR ON · NATIVE PCM · FAT PENDING'),'Output enabled');
console.log('Operator-facing footer and toast copy isolation PASS');
const begin=page.indexOf('// Desktop maximise, restore, DPI changes');
const end=page.indexOf('restorePluginPreferences();init();',begin);
assert.ok(begin>=0&&end>begin,'geometry scheduler source must exist');
let drawn=9, required=9, width=800, hidden=false;
let renderCount=0, wireCount=0;
const bankSelect={value:'2'},renderedPages=[];
const raf=[], events=new Map(), docEvents=new Map();
const node={clientWidth:width,clientHeight:600};
const geometryRoot={style:{getPropertyValue:()=>String(drawn)},addEventListener:(name,handler)=>docEvents.set(name,handler)};
const oldConnector={},newConnector={};let geometryTargets=[oldConnector];
const observed=new Set(),observeCalls=[],unobserveCalls=[];
const dom={
 get hidden(){return hidden;},
 getElementById:id=>{if(id==='bankSelect')return bankSelect;node.clientWidth=width;return node;},
 querySelector:()=>geometryRoot,
 querySelectorAll:()=>geometryTargets,
 addEventListener:(name,handler)=>docEvents.set(name,handler)
};
const browser={addEventListener:(name,handler)=>events.set(name,handler)};
const motion={token:7,key:'stale-edge',offset:3,geometry:[10,20,30,40,50],path:'M 10 20 L 30 40'};
const liveGeometry=new Map([['stale-edge',[10,20,30,40,50]]]);
const changed={graph:0,cancelled:0,captureReleased:0};
class FakeResizeObserver{
 constructor(handler){this.handler=handler}
 observe(el){assert.ok(!observed.has(el),'no redundant observation');observed.add(el);observeCalls.push(el);}
 unobserve(el){assert.ok(observed.delete(el),'only retire observed elements');unobserveCalls.push(el);}
}
const sandbox={
 document:dom,window:browser,ResizeObserver:FakeResizeObserver,
 wireGesture:null,faderGesture:null,wireSuppressClick:false,
 setWireSnapTarget:()=>changed.cancelled++,
 wireMotion:motion,wireMotionGeometry:liveGeometry,wireFragmentGeometryDirty:false,
 requestAnimationFrame:fn=>{raf.push(fn);return raf.length;},
 bankGeometry:()=>({capacity:required,dock:"none"}),applyBankGeometry:()=>{},render:page=>{renderCount++;renderedPages.push(page)},
 renderWireRouting:()=>{wireCount++;assert.equal(sandbox.wireFragmentGeometryDirty,true);sandbox.wireFragmentGeometryDirty=false;}
};
const springGuard=page.slice(page.indexOf('function sameWireSpringGeometry('),page.indexOf('function wireCableKey('));
vm.runInNewContext(springGuard+page.slice(begin,end),sandbox,{filename:'wire-reflow-runtime.js'});
assert.ok(observed.has(oldConnector),'rendered connectors must be observed');
const firstObserveCount=observeCalls.length;
sandbox.refreshWireGeometryTargets();
assert.equal(observeCalls.length,firstObserveCount,'stable layout must not rebind observers');
geometryTargets=[newConnector];sandbox.refreshWireGeometryTargets();
assert.ok(!observed.has(oldConnector)&&observed.has(newConnector),'bank remount replaces connector observation');
assert.deepEqual(unobserveCalls,[oldConnector],'detached connector released exactly once');
const frame=()=>{assert.equal(raf.length,1);raf.shift()();};
events.get('resize')();events.get('resize')();
frame();
assert.equal(wireCount,1,'two resize events need just one geometry pass');
assert.equal(motion.token,7,'same-geometry observer must not cancel accepted impact');
assert.equal(motion.key,'stale-edge');
assert.equal(motion.path,'M 10 20 L 30 40');
assert.equal(renderCount,0,'no full mixer rebuild within a bank');
liveGeometry.set('stale-edge',[10,20,31,40,50]);events.get('resize')();frame();
assert.equal(motion.token,8,'actual changed endpoints retire the animation once');
assert.equal(motion.key,null,'stale wire coordinates are retired');
assert.equal(motion.path,null);
required=8;events.get('resize')();frame();
assert.equal(renderCount,1,'bank boundary requires structural render');
assert.equal(motion.token,9,'structural resize must also cancel old WIRE motion');
assert.equal(changed.graph,0,'resize must never commit graph operations');
// A captured WIRE drag must be retired before a bank's DOM is replaced.
const oldRoot=dom.querySelector;
dom.querySelector=()=>({
 style:{getPropertyValue:()=>String(drawn)},
 classList:{remove:()=>{}},
 querySelectorAll:()=>[{classList:{remove:()=>{}}}],
 querySelector:()=>({hasPointerCapture:()=>true,releasePointerCapture:()=>changed.captureReleased++})
});
sandbox.wireGesture={pointerId:88,sourceId:5,originDestId:null,active:true};
bankSelect.value='4';
required=7;events.get('resize')();frame();
assert.equal(renderCount,2,'second bank change must still redraw');
assert.deepEqual(renderedPages,[2,5],'retain the first previously visible channel across capacity changes');
assert.equal(sandbox.wireGesture,null,'detached WIRE drag must be cancelled');
assert.equal(sandbox.wireSuppressClick,true,'late click must not create a route');
assert.equal(changed.cancelled,1,'snap outline must be cleared once');
assert.equal(changed.captureReleased,1,'native pointer capture must be released');
dom.querySelector=oldRoot;
drawn=7; // simulate the structural render committing its new bank geometry
hidden=true;events.get('resize')();
assert.equal(raf.length,0,'hidden window must not repaint');
hidden=false;docEvents.get('visibilitychange')();frame();
assert.equal(wireCount,3,'restore repaints live pin geometry');
width=0;events.get('focus')();frame();
assert.equal(wireCount,3,'zero viewport must not paint stale SVG');
width=800;events.get('pageshow')();frame();
assert.equal(wireCount,4,'recovered WebView viewport repaints');
console.log('Coalesced runtime WIRE resize / restore scheduler PASS');

// The actual bank budget preserves pre-dock channel and MAIN geometry.
const budgetStart=page.indexOf('const DENSITY_WIDTH=');
const budgetEnd=page.indexOf('function render(pageOverride)',budgetStart);
let panelWidth=1080, docked=false, density="comfort", native=false;
const bankRoot={get clientWidth(){return panelWidth},dataset:{get density(){return density}},querySelector:()=>docked?{}:null};
const bankCtx={document:{documentElement:{classList:{contains:()=>native}},querySelector:s=>s===".console-body"?bankRoot:s===".section-rail"?{clientWidth:28}:null}};
vm.runInNewContext(page.slice(budgetStart,budgetEnd),bankCtx);
for(const mode of ["comfort","standard","compact"]){density=mode;for(const w of [390,620,900,1080,1366,1920,3840]){panelWidth=w;docked=false;const before=bankCtx.bankGeometry();docked=true;const after=bankCtx.bankGeometry();assert.equal(after.unit,before.unit);assert.equal(after.capacity,before.capacity>1?before.capacity-1:before.capacity);assert.equal(after.dock,before.capacity>1?"docked":"overlay");assert.ok(Math.abs(after.usable-(after.capacity+1)*after.unit)<.00001);}}
native=true; panelWidth=568;
for(const mode of ["comfort","standard","compact"]){
 density=mode; docked=false;
 const compact=bankCtx.bankGeometry();
 assert.equal(compact.capacity,3,'native minimum fits three channels plus MAIN');
 assert.ok(compact.unit>=130,'strip width never falls below approved Compact');
}
console.log('Dock reserves one complete channel cell; native floor fits three + MAIN PASS');

// Source-bound matrix and viewBox contract: actual SVG projection, not rect origin.
const mapStart=page.indexOf('function wireClientMapper('),mapEnd=page.indexOf('/* One pair of short MAIN-colored stubs',mapStart);
assert.ok(mapStart>=0&&mapEnd>mapStart);
const mapping={};vm.runInNewContext(page.slice(mapStart,mapEnd),mapping);
const bounds={left:40,top:100,width:1200,height:700};
let viewBox='',viewWrites=0;
const surface={getAttribute:()=>viewBox,setAttribute:(k,v)=>{viewBox=v;viewWrites++;},getScreenCTM:()=>({inverse:()=>({a:1,b:0,c:0,d:1,e:-40,f:-70.275})})};
mapping.syncWireViewBox(surface,bounds);mapping.syncWireViewBox(surface,bounds);
assert.equal(viewWrites,1,'unchanged viewBox must not invalidate SVG');
const toUser=mapping.wireClientMapper(surface,bounds);
const point=mapping.wireJackPoint(toUser,{left:708.859375,top:460.203125,width:10,height:10});
assert.ok(Math.abs(point[0]+40-713.859375)<1e-8);
assert.ok(Math.abs(point[1]+70.275-465.203125)<1e-8);
assert.equal(mapping.wireClientMapper({getScreenCTM:()=>null},bounds),null);
assert.equal(mapping.wireClientMapper({getScreenCTM:()=>({inverse:()=>({a:NaN,b:0,c:0,d:1,e:0,f:0})})},bounds),null);
console.log('WIRE client-space matrix projection and dirty viewBox PASS');

// Native-primary replaces the outer DocumentWindow caption with tabs. Its
// version must be from the exact binary, not the current release feed.
{
  const host = read('src/native_mixer/NativeMixerPilotWindow.h');
  const bank = read('src/native_mixer/NativeMixerBank.h');
  assert.match(host, /static const juce::String value=juce::String\("v"\)\+JUCE_APPLICATION_VERSION_STRING/);
  assert.match(host, /drawStatusFooter\(g,mixerFooterBounds,buildVersion\(\)\)/);
  assert.match(host, /menu\.addItem\(25,"Copy build information"\)/);
  assert.match(host, /if\(result==25\)\{\s*juce::SystemClipboard::copyTextToClipboard\(buildInformation\(\)\)/);
  assert.match(host, /return juce::String\(ARMIX_BUILD_SOURCE_SHA\)/);
  assert.match(host, /Build source: "\+buildSource\(\)/);
  assert.match(bank, /auto identity=footer\.removeFromRight\(width\);[\s\S]*?g\.drawText\(buildIdentity,identity,juce::Justification::centredRight,false\)/);
  assert.ok(bank.indexOf('auto identity=footer.removeFromRight(width)')<bank.indexOf('auto health=footer.removeFromRight(268)'));
  console.log('Native primary executable identity and copy contract PASS');
}

{
  const host=read('src/native_mixer/NativeMixerPilotWindow.h');
  const about=read('src/native_mixer/NativeAboutPanel.h');
  assert.match(host,/menu\.addItem\(26,"About ArSonMix\.\.\."\)/);
  assert.match(host,/if\(result==26\)\{safe->openAbout\(\);return;\}/);
  assert.match(host,/std::make_unique<NativeAuxiliaryWindow<NativeAboutPanel>>/);
  assert.match(host,/native\.artwork\(\),buildVersion\(\),buildSource\(\),buildInformation\(\)/);
  assert.match(about,/NativeMixerArtworkBinary::arsonmix_128_png/);
  assert.match(about,/art\.drawUtilityMetal\(g,getLocalBounds\(\)\)/);
  assert.match(about,/juce::SystemClipboard::copyTextToClipboard\(buildInfo\)/);
  assert.doesNotMatch(about,/startTimer|enterModalState|runModalLoop|setAlwaysOnTop|AudioDeviceManager/);
  console.log('About native identity and modeless window contract PASS');
}
