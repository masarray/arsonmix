// SPDX-License-Identifier: AGPL-3.0-only
// Native/GUI contract: P1E exposes REAL channel routing only under explicit
// muted-output operator action and never falsely marks CH2-10 VST inserts live.
import { readFileSync } from "node:fs";
import assert from "node:assert/strict";
import test from "node:test";

const engine=readFileSync(new URL("../src/LiveAudioEngine.h",import.meta.url),"utf8");
const lab=readFileSync(new URL("../src/LiveDryRoutingLab.h",import.meta.url),"utf8");
const main=readFileSync(new URL("../src/Main.cpp",import.meta.url),"utf8");
const ui=readFileSync(new URL("../web/monitor.js",import.meta.url),"utf8");
const bridge=readFileSync(new URL("../web/bridge.js",import.meta.url),"utf8");

test("R0B unified native mixer keeps VST3/clock/diagnostic paths protected",()=>{
  assert.match(engine,/dryRoutingLab_\.active\(\)/);
  assert.match(engine,/!allOutputsDisarmed\(\).*DISARM STREAM/);
  assert.match(engine,/setOutputMuted\(true\); \/\/ never expose CH1 unexpectedly/);
  assert.match(engine,/dryRoutingLab_\.prepareDevice\(d\)/);
  assert.match(engine,/dryRoutingLab_\.deviceStopped\(\)/);
  assert.match(engine,/dryRoutingLab_\.process\(inputs,inputChannels,outputs/);
  assert.match(engine,/std::shared_ptr<juce::AudioPluginInstance> processor/);
  assert.match(engine,/if \(dryRoutingLab_\.hasExplicitRoute\(\)\) return "CLEAR PATCH before recalling CH1 native preset"/);
  assert.match(lab,/publisher_\.publish/);
  assert.match(lab,/deviceEpoch_/);
  assert.match(lab,/Block::hardFrameLimit/);
  assert.match(lab,/rampFrames=256/);
  assert.match(lab,/publishedEpoch_\.load/);
  assert.match(lab,/std::array<const float\*,armix::device::LiveInputPortRegistry::limit>/);
});
test("GUI exposes only truthful dry device routes and acknowledged commit",()=>{
  assert.match(ui,/ROUTING · 10 CH/);
  assert.match(ui,/routingDryApply/);
  assert.match(ui,/routingDryStop/);
  assert.match(ui,/arMixRoutingLabAck/);
  assert.match(ui,/data-route-left/);
  assert.match(ui,/data-route-right/);
  assert.match(ui,/status|DRY LAB STALE/);
  assert.match(ui,/No VST3|no VST3|no channel VST3|no VST3/i);
  assert.match(main,/action == "routingDryApply"/);
  assert.match(main,/action == "routingDryStop"/);
  assert.match(main,/arMixRoutingLabAck/);
  // Default 10 fake preview strips are intentionally not made into VST3
  // controls by the dry hardware test.
  assert.match(bridge,/const lane=fxLaneSnapshot\(i\)/);
  assert.match(bridge,/track\.dataset\.preview="1"/);
});

test("STOP-race is fail closed: all outputs are written to silence without CH1 fallback",()=>{
  const enter=engine.indexOf("if (renderOwner ==",engine.indexOf("callbackCount_.fetch_add"));
  // Bound the entire routed branch by the first statement of the legacy
  // fallback, not by an informational comment that can change at each R0B slice.
  const end=engine.indexOf("const bool enabled = monitor_",enter);
  assert.ok(enter>=0&&end>enter, "live audio callback LAB branch must exist");
  const branch=engine.slice(enter,end);
  assert.match(branch,/const bool routed=dryRoutingLab_\.process\(/);
  assert.match(branch,/if\(!routed\)\s*\{\s*for\(int c=0;c<outputChannels;\+\+c\)/);
  assert.match(branch,/juce::FloatVectorOperations::clear\(outputs\[c\],samples\)/);
  assert.match(branch,/const float left=routed\?dryRoutingLab_\.peakLeft\(\):0\.f/);
  assert.match(branch,/const float right=routed\?dryRoutingLab_\.peakRight\(\):0\.f/);
});
test("MUTE gate precedes processing and suppresses previous audible crossfade",()=>{
  const start=lab.indexOf("if(renderRevision!=audioRevision_");
  const beforeRender=lab.indexOf("snapshot->prepared->process(",start);
  const silent=lab.indexOf("if(masterMuted) {",start);
  assert.ok(start>=0&&silent>start&&beforeRender>silent);
  const gate=lab.slice(silent,beforeRender);
  assert.match(gate,/fadeRemaining_=rampFrames/);
  assert.match(gate,/fadeFromL_=fadeFromR_=0\.f/);
  assert.match(gate,/lastOutputL_=lastOutputR_=0\.f/);
  assert.match(gate,/if\(!meterOnly\)\s*\{\s*renderAudit_\.muted\(\);\s*silence\(\);return true;\s*\}/);
  assert.match(gate,/meterOnly\?mutedMain_\[0\]\.data\(\):mainL\+offset/);
  assert.match(lab,/if\(outputs\[c\] && \(meterOnly \|\|/);
  assert.ok(!lab.includes("masterMuted?0.f:std::clamp(masterGain"), "don't mute before fade and then reintroduce old samples");
});

test("P1G is real native BUS/send, not a cosmetic routing picker",()=>{
  assert.match(lab,/NativeDryRouteCommand::decode/);
  assert.match(lab,/const auto& sends=decoded\.sends/);
  assert.match(lab,/JuceActivePortSnapshot::capture/);
  assert.match(lab,/callbackOutputCount_\.load/);
  assert.match(lab,/level\.channelPeak\[ch\]/);
  assert.match(lab,/level\.channelPeakL\[ch\]/);
  assert.match(lab,/level\.channelPeakR\[ch\]/);
  assert.match(ui,/\['NONE','MONO','STEREO','BUS'\]/);
  assert.match(ui,/data-route-main/);
  assert.match(ui,/data-route-mute/);
  assert.match(ui,/data-route-solo/);
  assert.match(ui,/arAddSend/);
  assert.match(ui,/data-send-tap/);
  assert.match(ui,/sends:draftSends\.map/);
  assert.match(ui,/result\.auxSendCount/);
  assert.match(ui,/d\.sendCount/);
  assert.match(ui,/data-route-peak/);
});

test("P1H independently instantiates and processes real JUCE FX in 10 native lanes",()=>{
  const fx=readFileSync(new URL("../engine/core/LiveChannelFxGraph.h",import.meta.url),"utf8");
  assert.match(fx,/using FxRack=std::array<std::shared_ptr<FxInstance>,maxInsertsPerStrip>/);
  assert.match(fx,/using FxBank=std::array<FxRack,fxSlots>/);
  assert.match(fx,/static constexpr int maxInsertsPerStrip=8/);
  assert.match(fx,/int insertsOn\(int strip\)/);
  assert.match(fx,/for\(int slot=0;slot<count;\+\+slot\)/);
  assert.match(fx,/processor->processBlock\(buffer,midi\)/);
  assert.match(fx,/processor->releaseResources\(\)/);
  assert.match(lab,/std::make_unique<FxGraph>\(plan/);
  assert.match(lab,/formats\.createPluginInstance/);
  assert.match(lab,/prepareStereoEffectLayout/);
  assert.match(lab,/prepareToPlay/);
  assert.match(lab,/maxFramesPerPlugin/);
  assert.match(main,/catalog_\.find\(id\)/);
  assert.match(ui,/data-route-fx/);
  assert.match(ui,/arMixCatalog/);
  assert.match(ui,/fxButtonMarkup\("ch",i,v\.fxId\)/);
  assert.match(ui,/fxButtonMarkup\("aux",i,bus\.fxId\)/);
  assert.match(ui,/result\.fxCount/);
});

test("P1I binds premium 10CH console to REAL native RT graph without FX restart",()=>{
  const app=readFileSync(new URL("../web/app.js",import.meta.url),"utf8");
  const core=readFileSync(new URL("../engine/core/PreparedMixerBlock.h",import.meta.url),"utf8");
  const fx=readFileSync(new URL("../engine/core/LiveChannelFxGraph.h",import.meta.url),"utf8");
  const publisher=readFileSync(new URL("../engine/core/RealtimeRoutePublisher.h",import.meta.url),"utf8");
  assert.match(app,/routeEpoch=liveToken\.epoch/);
  assert.match(app,/routeRevision=liveToken\.revision/);
  assert.match(main,/setDryRoutingLabParameter/);
  assert.match(lab,/setChannelParameter/);
  assert.match(lab,/publisher_\.updateActiveControl/);
  assert.match(lab,/channelControls/);
  assert.match(lab,/channelFxNames/);
  assert.match(core,/class RealtimeStripControls/);
  assert.match(core,/graph\.sends\.upstreamOf/);
  assert.match(fx,/&controls_/);
  assert.match(publisher,/updateActiveControl/);
  assert.match(bridge,/window\.__armixRouteToken/);
  assert.match(bridge,/lab\.channelPeaks/);
  assert.match(bridge,/lab\.channelPeaksL/);
  assert.match(bridge,/lab\.channelPeaksR/);
  assert.doesNotMatch(bridge,/paintMeter\(document\.querySelector\('\[data-meter="'\+i\+'L"\]'\),lit,raw\)/);
  assert.doesNotMatch(bridge,/Native VST3 is currently available on Channel 1 only/);
  assert.match(bridge,/openPicker\(el,idx,slot,true\)/);
  assert.match(bridge,/const nativePatched=!master/);
  assert.match(bridge,/const routed=nativePatched&&!legacy/);
  assert.match(ui,/rackFxDraft\.channels\.includes\(channel\)/);
  assert.match(ui,/const channels=new Set\(/);
  assert.match(ui,/FX is a channel property, not a hardware-patch prerequisite/);
  assert.match(bridge,/window\.__arMixOpenChannelPatch\?\.\(id,"input"\)/);
  assert.match(bridge,/data-native-routing-lab/);
});

test("P1J keeps real per-strip VST3 identity and tails across routing-only APPLY",()=>{
  const fx=readFileSync(new URL("../engine/core/LiveChannelFxGraph.h",import.meta.url),"utf8");
  const publisher=readFileSync(new URL("../engine/core/RealtimeRoutePublisher.h",import.meta.url),"utf8");
  const app=readFileSync(new URL("../web/app.js",import.meta.url),"utf8");
  assert.match(fx,/struct FxInstance final/);
  assert.match(fx,/std::shared_ptr<FxInstance>/);
  assert.match(fx,/processing\.test_and_set/);
  assert.match(fx,/processing\.clear/);
  assert.match(fx,/bool reuse\(int strip,const LiveChannelFxGraph& previous/);
  assert.match(fx,/original->catalogId!=catalogId/);
  assert.match(fx,/previous.pluginQuantum_!=pluginQuantum_/);
  assert.match(fx,/processors_\[strip\]\[i\]==original/);
  assert.match(fx,/reuseAt\(strip,0,previous,0,catalogId\)/);
  assert.match(publisher,/controlPrepared\(std::uint64_t epoch/);
  assert.match(lab,/publisher_\.controlPrepared\(currentEpoch,expectedRevision\)/);
  assert.match(lab,/next->prepared->reuseAt\(lane,slot,\*prior,old,req\.id\)/);
  assert.match(lab,/next->prepared->installAt\(lane,slot,/);
  assert.match(lab,/if\(hole\)return label/);
  assert.match(lab,/std::array<bool,maxFxPerLane> consumed/);
  assert.match(lab,/if\(reused\)continue; \/\/ DO NOT restart/);
  assert.match(lab,/fxReused_\.store\(reusedCount/);
  assert.match(lab,/acceptedRoute_=explicitSelection\?command:juce::var\(\)/);
  assert.match(lab,/setProperty\("acceptedRoute",acceptedRoute_\)/);
  assert.match(ui,/hydrateAcceptedRoute/);
  assert.match(ui,/saved\.deviceEpoch/);
  assert.match(ui,/window\.__arMixOpenRoutingLab=openRoutingLab/);
  assert.match(app,/id="flowRoutingButton"/);
  assert.match(app,/Independent VST3/);
  assert.match(ui,/NATIVE ACK:.*preserved/);
});

test("P1K truly keeps ten physical INPUT strips and adds four independent native AUX/FX returns",()=>{
  const aux=readFileSync(new URL("../engine/core/AuxBusPlan.h",import.meta.url),"utf8");
  const block=readFileSync(new URL("../engine/core/PreparedMixerBlock.h",import.meta.url),"utf8");
  const fx=readFileSync(new URL("../engine/core/LiveChannelFxGraph.h",import.meta.url),"utf8");
  const command=readFileSync(new URL("../engine/core/NativeDryRouteCommand.h",import.meta.url),"utf8");
  const app=readFileSync(new URL("../web/monitor.js",import.meta.url),"utf8");
  assert.match(aux,/auxBusCount=4/);
  assert.match(aux,/source<0\|\|s\.source>=stripCount/);
  assert.match(aux,/destination<0\|\|s\.destination>=auxBusCount/);
  assert.match(block,/processFx\(stripCount\+b,l,r,frames\)/);
  assert.match(block,/graph\.aux\.dispatch\(strip,SendTap::preFader/);
  assert.match(block,/graph\.aux\.dispatch\(strip,SendTap::postFader/);
  assert.match(fx,/fxSlots=stripCount\+auxBusCount/);
  assert.match(lab,/decoded\.aux/);
  assert.match(lab,/auxSendCount_/);
  assert.match(main,/LiveDryRoutingLab::auxCount/);
  assert.match(command,/to>=stripCount/);
  assert.match(app,/data-aux-row/);
  assert.match(app,/auxes:draftAux\.map/);
  assert.match(app,/data-aux-fx/);
  const cmake=readFileSync(new URL("../CMakeLists.txt",import.meta.url),"utf8");
  assert.match(cmake,/add_test\(NAME P1KTenIndependentInputsAndFourDedicatedAuxReturns COMMAND ARMixDedicatedAuxBusTests\)/);
});


test("R1 matrix edits only device-bound draft and honors native revision ACK",()=>{
  assert.match(ui,/data-patch-tab="input"/);
  assert.match(ui,/patchPageSize=8/);
  assert.match(ui,/patchPorts\(\)/);
  assert.match(ui,/Number\.isInteger\(n\)/);
  assert.match(ui,/data-patch-state/);
  assert.match(ui,/patchPreflight\(\)/);
  assert.match(ui,/patchPending=true/);
  assert.match(ui,/hydrateAcceptedRoute/);
  assert.match(ui,/arMixRoutingLabAck/);
  // PATCH1 delegates ordinary physical input routing to native Audio I/O.
  assert.match(ui,/window\.__arMixOpenAudioIO\?\.\("inputs"\)/);
  assert.match(ui,/selectPatchTab\("internal"\)/);
  assert.match(ui,/window\.__arMixOpenRouting=openRoutingLab/);
  assert.doesNotMatch(ui,/filter\s*:\s*blur\(/);
  assert.match(ui,/document\.addEventListener\("click",event=>/);
});


test("R0 premium workspace is anchored to mixer chrome and lazily opens INTERNAL tab",()=>{
 assert.match(ui,/role="region" aria-label="ArSonMix routing workspace"/);
 assert.match(ui,/#arRoutingLabOverlay\{display:none;position:fixed;inset:62px 7px 30px 168px/);
 assert.match(ui,/patchTab==="internal"\)drawRoutes\(\)/);
 assert.match(ui,/if\(tab==="input"\)renderPatchMatrix\(\)/);
 assert.doesNotMatch(ui,/arPatchCell:hover|arPatchColHover|hoveredPort/);
 assert.doesNotMatch(ui,/backdrop-filter:|filter:blur\(/);
 assert.match(ui,/event\.key!=="Escape"/);
 assert.match(ui,/routingDryApply/);
 assert.match(ui,/hydrateAcceptedRoute/);
});
test("R1 upstream Studio-IO rejection always releases native APPLY pending state",()=>{
  const first=main.indexOf('if ((studioBackupBusy_ || nativeShowBusy_)');
  const next=main.indexOf('if (engine_.independentClockActive()',first);
  assert.ok(first>=0&&next>first);
  const gate=main.slice(first,next);
  assert.match(gate,/action=="routingDryApply"/);
  assert.match(gate,/arMixRoutingLabAck/);
  assert.match(gate,/setProperty\("ok",false\)/);
  assert.match(ui,/patchPending=false/);
  assert.match(ui,/if\(patchPending\)return/);
});



test("R2 shared VST3 picker is lazy, bounded and draft-only, not 14 catalog dropdowns",()=>{
  assert.match(ui,/id="arPatchFxPicker"/);
  assert.match(ui,/data-fx-picker-choice/);
  assert.match(ui,/total<=40/);
  assert.match(ui,/fxSearch\.addEventListener\("input",drawFxResults\)/);
  assert.match(ui,/catalogNames\.set\(p\.id,name\)/);
  assert.match(ui,/model\.fxId/);
  assert.match(ui,/button\.textContent=fxCaption\(selectedRoute\.fxId\)/);
  assert.match(ui,/selectedRoute\.fxIds=id\?\[id,\.\.\.previous\.slice\(1\)\]:previous\.slice\(1\)/);
  assert.doesNotMatch(ui,/fxChoices\(/);
  assert.doesNotMatch(ui,/<select data-route-fx/);
  assert.doesNotMatch(ui,/<select data-aux-fx/);
  assert.match(ui,/closeFxPicker\(true\)/);
  assert.match(ui,/if\(tab!=="internal"\)closeFxPicker\(\)/);
  assert.match(ui,/if\(fxPickerTarget\)\{closeFxPicker\(true\);return;\}/);
});

test("R2 AUX matrix is a bounded draft projection with PRE/POST and explicit native ACK",()=>{
  assert.match(ui,/id="arAuxSendGrid"/);
  assert.match(ui,/role="grid" aria-label="Channel to AUX send matrix"/);
  assert.match(ui,/for\(let from=0;from<10;\+\+from\)/);
  assert.match(ui,/for\(let bus=0;bus<4;\+\+bus\)/);
  assert.match(ui,/data-aux-matrix-from/);
  assert.match(ui,/data-aux-inspector-create/);
  assert.match(ui,/data-aux-inspector-level/);
  assert.match(ui,/data-aux-inspector-pan/);
  assert.match(ui,/draftSends\.push\(\{from,to,tap,gain:\.25,pan:0\}\)/);
  assert.match(ui,/draftSends\.map\(s=>\(\{\.\.\.s\}\)\)/);
  assert.match(ui,/pairs\.has\(key\)/);
  assert.match(ui,/Feedback loop in CH/);
  assert.match(ui,/if\(patchTab==="internal"\)drawRoutes\(\)/);
  assert.match(ui,/if\(patchPending\)return/);
  assert.doesNotMatch(ui,/arAuxMatrixCell:hover|backdrop-filter:|filter:blur\(/);
});

test("G5E native Shows browse and hash-verified FX recall are worker-backed and ACK-owned",()=>{
  const main=readFileSync(new URL("../src/Main.cpp",import.meta.url),"utf8");
  const worker=readFileSync(new URL("../src/NativeShowSaveWorker.h",import.meta.url),"utf8");
  const recall=readFileSync(new URL("../src/NativeDryShowRecall.h",import.meta.url),"utf8");
  const engine=readFileSync(new URL("../src/LiveAudioEngine.h",import.meta.url),"utf8");
  const lab=readFileSync(new URL("../src/LiveDryRoutingLab.h",import.meta.url),"utf8");
  assert.match(main,/action == "routingDryShowList"/);
  assert.match(main,/action == "routingDryShowRecall"/);
  assert.match(main,/arMixNativeShowListAck/);
  assert.match(main,/arMixNativeShowRecallAck/);
  assert.match(main,/nativeShowWorker_\.read\(/);
  assert.match(main,/result\.requestEpoch/);
  assert.match(main,/result\.requestRevision/);
  assert.match(main,/applyDryRoutingLab\(\s*command,selections,&restores\)/);
  assert.match(main,/result\.loadedStates/);
  assert.match(main,/entry->uid!=ref\.uid/);
  // Both the generic VST3 editor and the dedicated ImmerSIB editor must
  // retire before a restored native Show replaces its processor lease.
  assert.match(main,/safe->closeAllPluginEditors\(\)/);
  // The transparent Afterglow peer must retire before its DSP lease; the
  // native Limiter candidate and generic/ImmerSIB ownership order stay intact.
  assert.match(main,/void closeAfterglow\(\) noexcept \{\s*afterglowWindow_\.reset\(\);[^\n]*\n\s*afterglowOwner_\.reset\(\);/);
  assert.match(main,/void closeAllPluginEditors\(\) noexcept \{\s*closeAfterglow\(\);\s*#if defined\(ARMIX_NATIVE_LIMITER_CANDIDATE\)\s*closeLimiterWeb\(true\);\s*#endif\s*closePluginEditor\(\);\s*closeImmerSIBEditor\(\);/);
  assert.match(main,/setMasterGainLinear\(/);
  assert.match(main,/if \(arm && \(nativeShowBusy_ \|\| studioBackupBusy_\)\)/);
  assert.match(main,/engine_\.liveOutputArmFault\(\)/);
  assert.match(worker,/store\.loadWithStates\(requestedId_,show,saved,result\.loadedStates\)/);
  assert.match(worker,/store\.commit\(show,\{snapshot_\},blobs_\)/);
  assert.match(worker,/delivered=std::make_shared<Result>/);
  assert.match(worker,/if\(\+\+inspected>256\)/);
  assert.match(worker,/result\.items\.resize\(64\)/);
  assert.match(recall,/NativeDryRouteCommand::decode\(proposed,decoded,error\)/);
  assert.match(recall,/Remove CH1 vendor FX/);
  assert.match(recall,/!available\(ch\.inputA\)/);
  assert.match(recall,/command=std::move\(proposed\)/);
  assert.match(recall,/allowVerifiedFx/);
  assert.match(lab,/instance->setStateInformation\(saved\.binary->getData\(\)/);
  assert.match(lab,/if\(prior && !restores\)/);
  assert.match(lab,/Publisher::Result::applied/);
  assert.match(engine,/setMasterGainLinear\(float value\)/);
  assert.match(lab,/masterMonoPolicy_\.process\(masterMono,l,r\)/);
  assert.match(ui,/id="arRouteBrowseShows"/);
  assert.match(ui,/id="arNativeShowBrowser"/);
  assert.match(ui,/arMixNativeShowListAck/);
  assert.match(ui,/arMixNativeShowRecallAck/);
  assert.match(ui,/nativeShowUuid\.test\(nativeShowSelect\.value\)/);
  assert.match(ui,/if\(reply\?\.ok && reply\?\.state\)/);
});

test("R0B B3 routing GUI has one native engine, truthful UNPATCHED and safe CLEAR PATCH",()=>{
  assert.match(ui,/id="arRouteClear"/);
  assert.doesNotMatch(ui,/id="arRouteStop"/);
  assert.match(ui,/NATIVE MIXER READY · UNPATCHED \/ SILENT/);
  assert.match(ui,/NATIVE ACK: INPUT PATCH CLEARED/);
  assert.match(ui,/clear\.disabled=patchPending\|\|!d\.acceptedRoute\|\|!!state\.monitor/);
  assert.match(ui,/action:"routingDryStop"/); // backward compatible event name
  assert.match(ui,/if\(reply\?\.ok===true\)/);
  assert.match(ui,/invalidateDraftForNewDevice\(0\)/);
  assert.match(main,/const auto error=engine_\.clearProductionRouting\(\)/);
  assert.match(main,/NATIVE_INPUT_PATCH_CLEARED/);
  assert.match(main,/ack->setProperty\("ok",error\.isEmpty\(\)\)/);
  assert.doesNotMatch(main,/Native CH1 path restored/);
});


test("R3 routing shares approved BTN-180 cap material, has a clear console hierarchy and fail-safe output status",()=>{
  const controls=["arRouteClose","arPatchPrev","arPatchNext","arRouteApply","arRouteClear",
    "arPatchRevert","arRouteSaveDry","arRouteBrowseShows","arNativeShowRecall","arAddSend"];
  for(const id of controls)
    assert.match(ui,new RegExp('<button class="btn-180(?: [^"]+)?" id="'+id+'"'));
  assert.equal((ui.match(/class="btn-180" data-patch-tab=/g)||[]).length,3);
  assert.match(ui,/id="arRouteSafety" data-safety="muted"/);
  assert.match(ui,/safety\.dataset\.safety=mode/);
  assert.match(ui,/setTextIfChanged\(safety,state\.monitor\?"OUTPUT ARMED":"OUTPUT MUTED"\)/);
  assert.match(ui,/--b180-color:#91edac/);
  assert.match(ui,/#arRouteClear\.btn-180\{--b180-color:#f1b7b5/);
  assert.match(ui,/class="btn-180 arPatchFxTrigger"/);
  assert.match(ui,/class="btn-180" data-aux-inspector-create/);
  assert.match(ui,/class="btn-180" data-patch-side=/);
  assert.match(ui,/class="btn-180" data-send-remove/);
  assert.match(ui,/#arNativeShowBrowser\{order:3/);
  assert.match(ui,/#arRoutingLabPanel\{font-family:"ArSonMix Inter"/);
  assert.match(ui,/id="arPatchGrid"/);
  assert.doesNotMatch(ui,/arPatchCell:hover|arAuxMatrixCell:hover|filter:blur\(|backdrop-filter:/);
});

test("P0 manual VST3 Open fences vendor preparation and retains Hotkey session",()=>{
  const enter=main.indexOf("    void openMixerFile(");
  const exit=main.indexOf("    void chooseMixerFile(",enter);
  assert.ok(enter>=0&&exit>enter,"native session Open must have one owner");
  const open=main.slice(enter,exit);
  const arm=open.indexOf("armExplicitRetry()");
  const materialize=open.indexOf("materializeLogicalFxForBinding(");
  const instantiate=open.indexOf("engine.restoreNativeMixerSession(");
  assert.ok(arm>=0&&materialize>arm&&instantiate>materialize,
    "crash guard must arm BEFORE logical FX and vendor graph preparation");
  const stage=open.indexOf("job->batch.stage(");
  const completion=open.indexOf("safe->finishPhysicalMixerOpen(");
  assert.ok(stage>materialize&&completion>stage&&instantiate>completion,
    "isolated worker preparation and verified completion must precede the same physical Open commit");
  assert.match(open,/hadPreviousCrashEvidence=explicitRecovery->interrupted\(\)/);
  assert.match(open,/if\(error\.isNotEmpty\(\)&&explicitRecovery&&!hadPreviousCrashEvidence\)/);
  assert.match(open,/startupFxGuard_=std::move\(explicitRecovery\)/);
  assert.match(open,/hotkeys_\.activateSession\(id,&importedHotkeys\)/);
});

test('ZBSH09 vendor lifetime survives initial startup and protects automatic restore/MAIN/checkpoint',()=>{
  const read=path=>readFileSync(new URL('../'+path,import.meta.url),'utf8');
  const journal=read('src/RuntimeVendorCrashJournal.h');
  const app=read('src/Main.cpp');
  for(const path of ['src/LiveAudioEngine.h','src/LiveDryRoutingLab.h','src/NativeMixerSessionFxRestore.h']){
    const source=read(path);
    assert.equal((source.match(/RuntimeVendorCrashJournal::Operation vendorGuard/g)||[]).length,
                 (source.match(/formats_?\.createPluginInstance\s*\(/g)||[]).length);
  }
  assert.match(journal,/vendor-runtime\.pending/);
  assert.match(journal,/vendor-control\.pending/);
  assert.match(journal,/if\(active_\|\|recovery_\|\|ioFailure_\)return false/);
  assert.match(app,/if\(automatic && vendorSafeRecoveryActive\(\)\)return/);
  assert.match(app,/if\(vendorSafeRecoveryActive\(\)&&!vendorSafePlaybackCurrent\(\)\)\{autoMainEpoch_=0;return;\}/);
  assert.match(app,/acknowledgeExplicitRecovery\(\)/);
  const shutdown=app.slice(app.indexOf('    void shutdown() override'));
  assert.ok(shutdown.indexOf('window_.reset();')<shutdown.indexOf('finishCleanExit()'));
  assert.match(read('tests/runtime_vendor_crash_journal_test.cpp'),/std::_Exit\(77\)/);
});

test('ZBSH09 caught DSP exceptions permanently mute the faulty owner instead of retrying',()=>{
  const graph=readFileSync(new URL('../engine/core/LiveChannelFxGraph.h',import.meta.url),'utf8');
  assert.match(graph,/if\(processFaulted\(\)\)/);
  assert.match(graph,/exceptions\.fetch_add\(1,std::memory_order_release\)/);
  assert.match(engine,/slot\.processFault->store\(true,std::memory_order_release\)/);
  assert.match(engine,/if\(slot\.processFaulted\(\)\)/);
  assert.match(main,/VST3_RUNTIME_FAULT_LATCHED/);
  assert.match(main,/if\(automatic && engine_\.hasRuntimeFxFault\(\)\)/);
});

test("routing-only recompilation cannot instantiate a vendor DLL on lease loss",()=>{
  const apply=lab.slice(lab.indexOf("juce::String apply ("),lab.indexOf("juce::String fxInsertPreflight"));
  const reuse=apply.indexOf("if(reused)continue;");
  const fence=apply.indexOf("if(reuseOnly)return");
  const load=apply.indexOf("formats.createPluginInstance");
  assert.ok(reuse>=0&&fence>reuse&&load>fence);
  const topology=lab.slice(lab.indexOf("juce::String publishRevisedTopology("),
    lab.indexOf("// Native live control path."));
  assert.match(topology,/nullptr,beforePublish,true\);/);
});

test('native SVG removes the exact selected audio tracks without a confirmation dialog',()=>{
  const bank=readFileSync(new URL("../src/native_mixer/NativeMixerBank.h",import.meta.url),"utf8");
  const menu=bank.split('void showControlMenu(')[1].split('void showFxActions(')[0];
  const select=bank.split('void pickGroupMember(')[1].split('std::optional<GroupSelectionIntent>')[0];
  const deleteFlow=bank.split('bool canDeleteAudioTracks(')[1].split('void showControlMenu(')[0];
  assert.match(select,/isCommandDown[\s\S]*isShiftDown[\s\S]*groupMembers.push_back\(row->id\)/);
  assert.match(deleteFlow,/"Delete this Channel"[\s\S]*" selected Channels"/);
  assert.match(menu,/appendChannelDelete\(menu,id\)/);
  assert.match(menu,/n==deleteTrackItem\)\{safe->deleteAudioTracks\(deleteTargets,context\);return;\}/);
  assert.match(deleteFlow,/projection\.allows\(\*c,"DELETE_CHANNEL"\)[\s\S]*projection\.allows\(\*c,"REMOVE_BUS"\)/);
  assert.doesNotMatch(deleteFlow,/showOkCancelBox|ModalCallback/);
  assert.match(deleteFlow,/!wireMatches\(scope\)\|\|!canDeleteAudioTracks\(ids\)/);
  assert.match(deleteFlow,/projection\.logicalOnly[\s\S]*send\(id,bus\?"REMOVE_BUS":"DELETE_CHANNEL",batch,0\)/);
  const keys=bank.split('bool keyPressed(const juce::KeyPress& key)override{')[1].split('void focusLost')[0];
  assert.match(keys,/deleteKey&&!key.getModifiers\(\).isAnyModifierKeyDown\(\)[\s\S]*?hasKeyboardFocus\(false\)&&isDeletableChannelRole\(channel.role\)[\s\S]*?onDeleteTrack\(channel.id\)/);
  assert.match(bank,/deleteAudioTracks\(audioDeleteSelection\(id,true\),menuContext\(\)\)/);
  for(const key of ['channelId','deviceEpoch','graphRevision','rosterRevision'])
    assert.ok(deleteFlow.includes('setProperty("'+key+'",decimalText('));
  assert.match(deleteFlow,/setProperty\("action",bus\?"routingNativeBusDelete":"routingNativeTrackDelete"\)[\s\S]*setProperty\("channelIds",batch\)[\s\S]*dispatch\(juce::var\(q.release\(\)\)\)/);
  assert.match(main,/targets.size\(\)>1[\s\S]*removeNativeInputChannelsGated\(ep,rev,roster,targets,gate\)/);
  const role=bank.split('inline bool isDeletableChannelRole(')[1].split('class NativeMixerStrip')[0];
  assert.match(role,/role=="INPUT"\|\|role=="GROUP"\|\|role=="FX_RETURN"/);
  assert.doesNotMatch(role,/MAIN|MONITOR/);
  const child=bank.split('visualMouse.context=[this]')[1].split('addMouseListener')[0];
  assert.match(child,/eventComponent==this\)return/);
  assert.match(child,/action="EDIT_IDENTITY"/);
  const strip=bank.split('void mouseDown(const juce::MouseEvent& e)override{')[1].split('if(!e.mods.isLeftButtonDown())return;')[0];
  assert.match(strip,/isPopupMenu\(\)&&e.eventComponent==this\)\{[\s\S]*?"EDIT_IDENTITY"/);
  const fx=bank.split('void showFxActions(')[1].split('void showFxShortcut(')[0];
  const wire=bank.split('void showConnectMenu(')[1].split('bool hasSofWorkspace')[0];
  for(const context of [fx,wire]){
    assert.match(context,/appendChannelDelete\(menu,id\)/);
    assert.match(context,/n==deleteTrackItem\)\{safe->deleteAudioTracks\(deleteTargets,context\);return;\}/);
  }
  assert.match(main,/if\(action=="routingNativeBusDelete"\)[\s\S]*?removeNativeBusLive/);
  const snapshot=bank.split('void acceptSnapshot(const juce::var& s)')[1].split('bool acceptAck(')[0];
  assert.match(snapshot,/if\(workspaceChanged\)\{visualSelection=0;selection=0;page=0/);
  assert.match(snapshot,/if\(removedVisual\)\{[\s\S]*?channelAfterRemoval\(projection,\*p,removedVisual,page,capacity\(\)/);
  assert.match(snapshot,/if\(focusRemoved&&visualSelection\)[\s\S]*?grabKeyboardFocus\(\)/);
  const ack=main.split('void finishNativeDeleteControl(')[1].split('if(result.accepted&&orbit_')[0];
  assert.match(ack,/publishPhysicalPatchAck\("arMixNativeTrackDeleteAck"/);
  assert.match(bank,/trackDeleteRequest\.isNotEmpty\(\)&&a.getProperty\("requestId",\{\}\).toString\(\)==trackDeleteRequest/);
});

test("Open prepares the saved graph before automatically parking the live additional output",()=>{

  const plan=readFileSync(new URL("../src/NativeMixerSessionRecovery.h",import.meta.url),"utf8");
  const open=main.split("    void openMixerFile(")[1].split("    void chooseMixerFile(")[0];
  const restore=engine.split("juce::String restoreNativeMixerSession(")[1].split("juce::String startBlankWorkspaceWithVerifiedMain")[0];
  assert.doesNotMatch(plan,/Stop STREAM before opening/);
  assert.match(plan,/c.secondaryArmed && !c.channelIdInstalled && !c.m4Installed/);
  assert.doesNotMatch(open,/\|\|live.secondaryArmed\(\)/);
  assert.match(restore,/NativeMixerSessionFxRestore::prepare[\s\S]*?if\(error.isNotEmpty\(\)\)return[\s\S]*?matchesSessionDevice\(inspected.pins\)[\s\S]*?\(\*pauseSecondaryAtCommit\)\(\)[\s\S]*?dryRoutingLab_\.restoreNativeMixerSession/);
  assert.match(open,/captureSecondaryResumeIntent\(\)[\s\S]*?disarmSecondaryOutput\(\)[\s\S]*?showCompletion\?nullptr:&pauseSecondary/);
  assert.match(open,/sameRequest[\s\S]*?ownsSecondaryResumeWorkspace[\s\S]*?secondarySourceMatches[\s\S]*?retokenReattachedSecondaryIntent[\s\S]*?pendingVendorStream_/);
  assert.doesNotMatch(open,/disconnectSecondaryOutput\(|\.openShared\(|\.start\(/);
});

test("ordinary Open captures the latest selection while background checkpoint work drains",()=>{
  const queue=main.split("struct QueuedMixerOpen")[1].split("// Same physical Open")[0];
  assert.match(queue,/workspace!=workspaceGeneration_[\s\S]*?due[\s\S]*?if\(mixerOpenCommitBusy\(\)\)return;[\s\S]*?std::exchange\(queuedMixerOpen_,\{\}\)[\s\S]*?openMixerFile\(next->file\)/);
  assert.match(queue,/!archived&&mixerOpenCommitBusy\(\)[\s\S]*?queuedMixerOpen_=QueuedMixerOpen\{file,workspaceGeneration_,[\s\S]*?emitMixerSessionAck\("OPEN",\{\},file,true\)/);
  const chooser=main.split('void chooseMixerFile(')[1].split('// Versioned setlist')[0];
  assert.doesNotMatch(chooser,/!save&&mixerSessionWorker_\.busy\(\)/);
  assert.match(chooser,/if\(!save\)return safe->openMixerFile/);
});

test("Mute Solo and PFL keep a keyboard pilot mark without a persistent focus border",()=>{
  const key=readFileSync(new URL("../src/native_mixer/MixerHardwareArtwork.h",import.meta.url),"utf8").split("class HardwareKey final")[1];
  assert.match(key,/setWantsKeyboardFocus\(true\);[\s\S]*?if\(isStripToggle\(\)\)setMouseClickGrabsKeyboardFocus\(false\)/);
  const focus=key.split('if(hasKeyboardFocus(false))')[1].split('}else{')[0];
  assert.match(focus,/if\(isStripToggle\(\)\)[\s\S]*?fillRoundedRectangle\(mark,1.f\)/);
  assert.doesNotMatch(focus,/drawRoundedRectangle|drawRect/);
  assert.match(key,/return type==KeyKind::mute\|\|type==KeyKind::solo\|\|type==KeyKind::pfl/);
});

test('a healthy same-epoch WASAPI source does not make MON block ordinary mixer edits',()=>{
  const capture=engine.split('std::optional<SecondaryResumeIntent> captureSecondaryResumeIntent()')[1].split('bool ownsSecondaryResumeWorkspace')[0];
  const resume=engine.split('bool secondarySourceMatches(')[1].split('juce::String restoreSecondaryOutput(')[0];
  assert.match(capture,/acceptedWasapiBinding_->epoch!=epoch/);
  assert.match(capture,/wasapiId=acceptedWasapiBinding_->endpoints.renderId/);
  assert.match(resume,/driverReadbackBlocked_[\s\S]*?getCurrentAudioDevice\(\)/);
  assert.match(resume,/if\(backend=="ASIO"\)return intent.sourceBackend==backend/);
  assert.match(resume,/acceptedWasapiBinding_->epoch==dryRoutingLab_.epoch/);
  assert.match(resume,/sameWasapiMonitorSource\(intent.sourceBackend.toRawUTF8\(\),backend.toRawUTF8\(\),\s*intent.sourceEpoch,dryRoutingLab_.epoch\(\),intent.sourceWasapiRenderId/);
  assert.doesNotMatch(resume,/open\(|setAudioDeviceSetup|scanForDevices/);
});

test('previous vendor crash cannot strand verified source-none mixer or restore old FX',()=>{
  const app=main;
  const admit=app.split('bool admitVendorSafePlayback(bool explicitApply)')[1].split('bool startupFallbackWorkspaceCurrent()')[0];
  assert.match(admit,/engine_\.directRouteAuthorized\(\)/);
  assert.match(admit,/engine_\.allOutputsDisarmed\(\)/);
  assert.match(admit,/engine_\.hasRetainedNativeSession\(\)/);
  assert.match(admit,/engine_\.hasPristineStartupMixer\(\)/);
  assert.match(admit,/doc\.masterMute/);
  assert.match(admit,/setOutputHoldReason\("SAVED_MUTED"\)/);
  assert.match(admit,/mixerSessionRecoveryPending_=true/);
  assert.match(admit,/Binding::sameVerifiedAggregateSafePlayback/);
  assert.doesNotMatch(admit,/acknowledgeExplicitRecovery|restoreSavedMixerSession|restoreNativeMixerSession|seedStartupMonoInputs|setMonitorEnabled\(true\)/);
  const bind=app.split('bool finishAudioSetupAndRecoverMixer(')[1].split('std::uint64_t asioRecoveryEpoch_')[0];
  assert.ok(bind.indexOf('engine_.finishManualAudioSetup(bindingMode)')<bind.indexOf('admitVendorSafePlayback(true)'));
  assert.ok(bind.indexOf('admitVendorSafePlayback(true)')<bind.indexOf('restoreSavedMixerSession('));
  assert.match(bind,/explicitSafeRecovery&&bound&&admitVendorSafePlayback\(true\)/);
  assert.match(app,/vendorChoiceNeeded=vendorSafeRecoveryActive\(\)&&!vendorSafeWorkspaceCurrent\(\)/);
});

test("clean live workspace keeps edit authority after CH01 and FX, independently of MAIN arm",()=>{
 const lease=main.split('bool vendorSafeWorkspaceCurrent() const')[1].split('bool vendorSafePlaybackCurrent() const')[0];
 const arm=main.split('bool vendorSafePlaybackCurrent() const')[1].split('bool admitVendorSafePlayback(')[0];
 assert.match(lease,/vendorSafeWorkspaceCanEdit/);
 assert.doesNotMatch(lease,/stamp\.graph|hasRuntimeFxFault/);
 assert.match(arm,/vendorSafeAutoArmReceiptCurrent/);
 assert.match(arm,/now\.stamp\.graph==old\.stamp\.graph/);
 assert.match(arm,/!engine_\.hasRuntimeFxFault\(\)/);
 const browser=main.split('void serviceBrowserMediaIntent()')[1].split('void requestAutomaticMain(')[0];
 assert.match(browser,/mixerSessionRecoveryPending_&&!startupBrowserFallbackCurrent\(\)&&!vendorSafeWorkspaceCurrent\(\)/);
 assert.match(browser,/const bool safeBefore=vendorSafePlaybackCurrent\(\)/);
 assert.doesNotMatch(browser,/setMonitorEnabled\(true\)/);
 const automatic=main.split('void requestAutomaticMain(')[1].split('using MixerBindingMode=')[0];
 assert.match(automatic,/vendorSafeRecoveryActive\(\)&&!vendorSafePlaybackCurrent\(\)/);
 assert.match(main,/(!mixerSessionRecoveryPending_\|\|startupFallbackWorkspaceCurrent\(\)\|\|vendorSafeWorkspaceCurrent\(\))/);
});

test('vendor-safe portable Save As owns only the clean live workspace, not the quarantined HEAD',()=>{
  const app=main;
  const admit=app.split('bool admitVendorSafePlayback(bool explicitApply)')[1].split('bool startupFallbackWorkspaceCurrent()')[0];
  assert.match(admit,/vendorSafeWorkspaceExportId_=juce::Uuid\(\)\.toDashedString\(\)\.toLowerCase\(\)/);
  const portable=app.split('juce::String savePortableLiveSnapshot(')[1].split('juce::String saveMixerSession(')[0];
  assert.match(portable,/safeExport=vendorSafeWorkspaceCurrent\(\)&&vendorSafeWorkspaceExportId_\.isNotEmpty\(\)/);
  assert.match(portable,/doc\.id=safeExport\?vendorSafeWorkspaceExportId_/);
  assert.match(portable,/if\(safeExport\)\{doc\.hotkeys\.clear\(\);doc\.midiMappings=juce::var\{\};\}/);
  assert.match(portable,/exportLiveSnapshot\(requestedFile,std::move\(doc\),\*receipt\)/);
  const full=app.split('juce::String saveMixerSession(')[1].split('struct QueuedMixerOpen')[0];
  assert.match(full,/if\(automatic && vendorSafeRecoveryActive\(\)\)return/);
  assert.match(full,/safeExport=!automatic&&save\.channelIdInstalled&&vendorSafeWorkspaceCurrent\(\)/);
  assert.match(full,/save\.recoveryExportOfCurrentGraph=safeExport/);
  assert.match(full,/doc\.id=safeExport\?vendorSafeWorkspaceExportId_/);
  assert.match(full,/if\(safeExport\)\{doc\.hotkeys\.clear\(\);doc\.midiMappings=juce::var\{\};\}/);
  assert.match(full,/if\(!automatic\)\s*\{\s*safe->finishMixerFileSave\(exportFile,failure\);\s*return;/);
  assert.doesNotMatch(full,/acknowledgeExplicitRecovery\(\)/);
  const policy=readFileSync(new URL('../src/NativeMixerSessionRecovery.h',import.meta.url),'utf8');
  assert.match(policy,/isolatedExport=c\.recoveryExportOfCurrentGraph&&!c\.automatic&&\s*c\.channelIdInstalled&&c\.physicalOpen&&c\.directAuthorized&&!c\.retainedNative&&\s*!c\.retainedOfflinePending&&!c\.mainInterrupted/);
  assert.match(policy,/if\(c\.readOnly&&!isolatedExport\)/);
});
