// SPDX-License-Identifier: AGPL-3.0-only
// Static wiring contracts supplement the 12k native handoff stress cycles.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const e=readFileSync('src/LiveAudioEngine.h','utf8');
const externalTransition=readFileSync('engine/core/NativeOutputTransition.h','utf8');
const h=readFileSync('src/LiveGraphHandoff.h','utf8');
const m=readFileSync('src/Main.cpp','utf8');
const b=readFileSync('web/bridge.js','utf8');
test('live recall stages complete VST state before pointer publication',()=>{
  const restore=e.slice(e.indexOf('juce::String restoreSnapshot'), e.indexOf('bool setBypass'));
  assert.match(restore,/prepareToPlay \(rate, buffer\)/);
  assert.match(restore,/setStateInformation/);
  assert.match(restore,/handoff_\.stage \(stagedOwner_\.get\(\)\)/);
  assert.doesNotMatch(restore,/\bdetach\s*\(/);
});
test('RT callback owns pointer switch and message thread owns third party destruction',()=>{
  assert.match(e,/handoff_\.beginCycle\([\s\S]*?matchesGraphStage\(candidate\)/);
  assert.match(e,/handoff_\.endCycle \(cycle\)/);
  assert.match(e,/handoff_\.takeRetired\(\)/);
  assert.match(e,/handoff_\.completeRetirement\(\)/);
  assert.match(h,/std::atomic<Graph\*> active_/);
  assert.match(h,/std::atomic<int> phase_/);
});
test('preset UI reflects callback-acknowledged state not queued state',()=>{
  assert.match(m,/if \(engine_\.finalizeGraphSwitch\(\)\)/);
  assert.match(m,/pendingPresetUI_/);
  assert.match(m,/arMixNativePresetLoaded/);
  assert.match(b,/RECALL LIVE/);
});
test('single engine production selection forbids old VST processing in diagnostic fallback',()=>{
  const authority=readFileSync(new URL('../engine/core/NativeRenderAuthority.h',import.meta.url),'utf8');
  assert.match(authority,/enum class NativeRenderOwner/);
  assert.match(authority,/failSilentUnpatched/);
  assert.match(authority,/acceptedM4Session/);
  assert.match(authority,/isolatedDiagnostic/);
  assert.match(e,/NativeRenderAuthority::select\(/);
  assert.match(e,/NativeRenderOwner::acceptedM4Session/);
  const start=e.indexOf('// The only remaining stereo renderer is DIAGNOSTIC');
  const end=e.indexOf('void recordRenderTiming(',start);
  assert.ok(start>0 && end>start,'explicit diagnostic-only tail must exist');
  const fallback=e.slice(start,end);
  assert.doesNotMatch(fallback,/processor->processBlock|MidiBuffer midi|make_unique|make_shared/,
    'no second legacy stereo FX chain may be executed from diagnostics');
});

test('ADD/REMOVE remain guarded while MOVE publishes physical-slot order',()=>{
  assert.match(e,/fxMovePhase_\.load/);
  assert.match(e,/FxOrderPlan::moved/);
  assert.match(e,/ADD\/REMOVE and preset recall use bounded graph handoff/);
  const move=e.slice(e.indexOf('bool moveSlot'),e.indexOf('juce::String applyDryRoutingLab'));
  assert.doesNotMatch(move,/detach\(|attach\(/);
});

test('bypass is sample-smoothed by one original CH1 DSP owner for M4 and native ChannelId',()=>{
 assert.match(e,/bypassEnvelope/);
 const start=e.indexOf('static void renderOriginalChannelOneGraph(');
 const legacy=e.indexOf('static void processLegacyChannelOne(',start);
 const native=e.indexOf('static void processOwnedChannelOne(',legacy);
 const end=e.indexOf('void audioDeviceIOCallbackWithContext',native);
 assert.ok(start>=0&&legacy>start&&native>legacy&&end>native,
   'native and M4 must share the original CH1 sample-accurate DSP owner');
 const originalDSP=e.slice(start,legacy);
 const adapters=e.slice(legacy,end);
 assert.match(originalDSP,/bypass\.request\(graph\.rackBypassed\.load/);
 assert.match(originalDSP,/graph\.bypassFlags\[physical\]\.load/);
 assert.match(originalDSP,/\|\|/, "rack override must OR with individual insert bypass");

 assert.match(originalDSP,/slot\.processor->processBlock\(buffer,midi\)/);
 assert.match(originalDSP,/bypass\.transitioning\(\)/);
 assert.match(originalDSP,/graph\.dryScratch\.getWritePointer\(0\)/);
 assert.match(originalDSP,/bypass\.next\(\)/);
 assert.match(originalDSP,/bypass\.shouldProcessWet\(\)/);
 assert.match(e,/Graph\(\) \{ dryScratch\.setSize\(2,maxFrames,false,true,false\); \}/);
 assert.match(adapters,/renderRoutedOriginalChannelOneGraph\(\*graph,left,right,frames\)/);
 assert.match(adapters,/renderRoutedOriginalChannelOneGraph\(\s*\*static_cast<Graph\*>\(token\)/);
 assert.match(adapters,/fx\.owner=std::static_pointer_cast<void>\(graphOwned_\)/);
 assert.doesNotMatch(e.slice(e.indexOf('bool setBypass'),e.indexOf('bool removeAt')),/detach\(|prepareToPlay|releaseResources/);
});

test('R0B CH1 MOVE inside routed 10CH graph uses the same callback-boundary de-click',()=>{
  const move=e.slice(e.indexOf('bool moveSlot'),e.indexOf('juce::String applyDryRoutingLab'));
  assert.doesNotMatch(move,/dryRoutingLab_\.active\(\)\s*\|\|/);
  assert.match(move,/FxOrderPlan::moved/);
  assert.match(move,/fxMovePendingOrder_\.store/);
  assert.doesNotMatch(move,/detach\(|attach\(|prepareToPlay|releaseResources/);
  const begin=e.indexOf('if (renderOwner ==',e.indexOf('callbackCount_.fetch_add'));
  const end=e.indexOf('const bool enabled = monitor_',begin);
  const routed=e.slice(begin,end);
  // MOVE is local to the exact CH1 lease and completes after the
  // callback's last slice. Whole-output fades are reserved for handoff.
  assert.match(e,/renderOriginalChannelOneGraph\(graph,left,right,frames\);[\s\S]*?graph\.routedMoveRamp\.apply\(left,right,frames\);/);
  const beginMove=routed.indexOf('routedMoveRamp.begin(routedFxMove,samples)');
  const renderMix=routed.indexOf('dryRoutingLab_.process(');
  const endMove=routed.indexOf('routedMoveRamp.begin(0,0)');
  assert.ok(beginMove>=0&&beginMove<renderMix&&renderMix<endMove);
  assert.match(routed,/if\(cycle\.fadeOut \|\| cycle\.fadeIn\) \{\s*armix::mixer::NativeOutputTransition::apply\(\s*outputs,outputChannels,samples,cycle\.fadeOut,cycle\.fadeIn/);
  assert.match(externalTransition,/for\(int c=0;c<count;\+\+c\)/);
  assert.doesNotMatch(externalTransition,/FxMoveRamp|moveStage/);
  assert.match(routed,/fxMovePhase_\.store\(2,std::memory_order_release\)/);
  assert.match(routed,/fxMovePhase_\.store\(0,std::memory_order_release\)/);
  assert.match(routed,/cycle\.graph->orderPacked\.store/);
  const analysis=routed.indexOf('masterLoudness_.publish(measured,2,samples)');
  const transition=routed.indexOf('NativeOutputTransition::apply');
  assert.ok(transition>=0&&analysis>transition);
  assert.match(routed,/const bool transitioning=cycle\.fadeOut\|\|cycle\.fadeIn\|\|\s*patchFade\.phase!=armix::mixer::BusPatchEnvelope::idle/);
  assert.match(routed,/audibleLeft=transitioning\?movedPeakL:left/);
  assert.match(routed,/audibleRight=transitioning\?movedPeakR:right/);
  assert.ok(routed.indexOf('busPatchEnvelope_.process')<analysis);
  assert.doesNotMatch(routed,/detach\(|attach\(|prepareToPlay|releaseResources/);
});

test('R0B major milestone: ADD and REMOVE are prepared control-thread transactions',()=>{
  const add=e.slice(e.indexOf('juce::String addVst3('),e.indexOf('// Capture VST3 vendor binary state'));
  const remove=e.slice(e.indexOf('bool removeAt('),e.indexOf('bool moveSlot'));
  for(const part of [add,remove]){
    assert.doesNotMatch(part,/detach\s*\(|attach\s*\(|removeAudioCallback|addAudioCallback/);
    assert.match(part,/publishFxEdit\(/);
  }
  assert.match(add,/prepareToPlay\(rate,frames\)/);
  assert.match(add,/latency!=0/);
  assert.match(e,/std::shared_ptr<juce::AudioPluginInstance> processor/);
  assert.match(e,/struct PluginRelease final/);
  assert.match(e,/processor->releaseResources\(\)/);
  assert.match(e,/ownPlugin\s*\(/);
  assert.match(e,/old\.reset\(\); \/\/ Vendor cleanup only on final CONTROL-owned reference/);
  assert.match(e,/handoff_\.stage\(stagedOwner_\.get\(\)\)/);
  const callback=e.slice(e.indexOf('if (renderOwner ==',e.indexOf('callbackCount_.fetch_add')),
                         e.indexOf('const bool enabled = monitor_',e.indexOf('callbackCount_.fetch_add')));
  assert.match(callback,/handoff_\.endCycle\(cycle\)/);
  assert.match(callback,/cycle\.fadeOut/);
  assert.match(callback,/cycle\.fadeIn/);
  const analysis=callback.indexOf('masterLoudness_.publish(measured,2,samples)');
  const handoff=callback.indexOf('handoff_.endCycle(cycle)');
  assert.ok(handoff>=0&&analysis>handoff);
  assert.doesNotMatch(callback,/prepareToPlay|releaseResources|make_shared|make_unique|detach\(/);
  const timer=m.slice(m.indexOf('if (engine_.finalizeGraphSwitch())'),
                     m.indexOf('if (timerTicks_ % 12',m.indexOf('if (engine_.finalizeGraphSwitch())')));
  assert.match(timer,/emitFxAddResult\(pendingFxAddRequestId_/);
  assert.match(timer,/FX_REMOVE_ACK/);
  assert.match(timer,/orbit_\.rebindSlot\(target\)/);
  assert.match(add,/auto prepared=ownPlugin\(std::move\(instance\)\)/);
  const addUi=m.slice(m.indexOf('if (action == "addCatalog")',m.indexOf('if (action == "addScanFolder")')),
                      m.indexOf('else if (action == "fxRemove")'));
  assert.match(addUi,/FX_ADD_STAGED/);
  assert.doesNotMatch(addUi,/\+\+fxGraphRevision_/);
});


test('R0B B3 NORMAL output is fail-silent while FX graph retirement still progresses',()=>{
  const beginning=e.indexOf('void audioDeviceIOCallbackWithContext');
  const fence=e.indexOf('if (!independent_.active()',beginning);
  const lease=e.indexOf('handoff_.beginCycle(',beginning);
  const failSilent=e.indexOf('if (renderOwner ==',lease);
  const entryTimestamp=e.indexOf('const std::uint64_t beginUs = clockMicros()',beginning);
  const callbackMetrics=e.indexOf('const double periodUs =',beginning);
  assert.ok(beginning>=0 && entryTimestamp>beginning && fence>entryTimestamp &&
    lease>fence && failSilent>lease && callbackMetrics>failSilent,
    'entry timestamp, DIRECT fence, FX cycle lease, fail-silent native gate, then measured render');
  assert.match(e.slice(entryTimestamp,fence),/clockMicros\(\)/);
  const gate=e.slice(failSilent,callbackMetrics);
  assert.match(e,/NativeRenderAuthority::select\(/);
  assert.match(gate,/NativeRenderOwner::failSilentUnpatched/);
  assert.match(gate,/FloatVectorOperations::clear\(outputs\[c\], samples\)/);
  assert.match(gate,/outputPeakL_\.store\(0\.f/);
  assert.match(gate,/handoff_\.endCycle\(cycle\)/,
    'FX ADD/REMOVE and recall must ACK even when the production route is unpatched');
  assert.match(gate,/renderPressure_\.breakSequence\(\);cadence_\.breakSequence\(\);\s*return;/,
    'excluded callbacks cannot join adjacent production pressure windows');
  assert.doesNotMatch(gate,/detach\(|attach\(|new |malloc\(|prepareToPlay|processBlock|AudioDeviceManager/);
  assert.match(e,/setProperty \("productionRoutingState",/);
  assert.match(e,/"UNPATCHED_SILENT"/);
  assert.match(e,/"NATIVE_ROUTE_STALE_FAIL_SILENT"/);
});


test('R0B B3 always-on native 10CH startup is verified, muted and unpatched',()=>{
  const initial=e.slice(e.indexOf('juce::String start ('),e.indexOf('void stop()'));
  assert.match(initial,/monitor_\.store \(false/);
  assert.match(initial,/approveDirectRoute/);
  assert.match(initial,/startUnpatchedProductionSession\(firstRunMain\)/);
  assert.ok(initial.indexOf('approveDirectRoute')<initial.lastIndexOf('startUnpatchedProductionSession(firstRunMain)'));
  const start=e.slice(e.indexOf('juce::String startUnpatchedProductionSession('),
                      e.indexOf('juce::String clearProductionRouting()'));
  assert.match(start,/setOutputMuted\(true\)/);
  assert.match(start,/!directFence_\.permitted\(\)/);
  assert.match(start,/startUnpatchedSession\(/);
  assert.match(start,/device->getCurrentSampleRate\(\)/);
  assert.doesNotMatch(start,/attach\(|detach\(|addAudioCallback|newGraph|startAudioDevice|openAudioDevice/);
  const lab=readFileSync('src/LiveDryRoutingLab.h','utf8');
  const factory=lab.slice(lab.indexOf('juce::String startUnpatchedSession'),
                          lab.indexOf('juce::String apply ('));
  assert.match(factory,/row->setProperty\("mode","NONE"\)/);
  assert.match(factory,/row->setProperty\("left",-1\)/);
  assert.match(factory,/row->setProperty\("right",-1\)/);
  assert.match(factory,/const FxSelections none\{\}/);
  assert.match(factory,/return apply\(/);
  assert.match(factory,/sampleRate,deviceFrames,false\)/);
  assert.doesNotMatch(factory,/autoMap|firstInput|callbackIndex|start\(|attach\(|detach\(/);
  assert.match(lab,/setProperty\("hasAcceptedRoute",hasExplicitRoute\(\)\)/);
  assert.match(e,/NATIVE_UNPATCHED_SILENT/);
  const clear=e.slice(e.indexOf('juce::String clearProductionRouting()'),
                      e.indexOf('// Explicit message-thread transaction.',e.indexOf('juce::String clearProductionRouting()')));
  assert.match(clear,/dryRoutingLab_\.disable\(\)/);
  assert.match(clear,/startUnpatchedProductionSession\(\)/);
  assert.doesNotMatch(clear,/monitor_\.store\(true\)|setOutputMuted\(false\)/);
});

test('R0B B3 preserves diagnostic isolation without exposing an accepted patch',()=>{
 const diagnostic=e.slice(e.indexOf('juce::String setDiagnosticRoute'),
                          e.indexOf('armix::diagnostics::Route diagnosticRoute()'));
 // Endpoint isolation is allowed for the unedited silent graph, but an
 // authored native WIRE/FX session must never be discarded on device change.
 assert.match(diagnostic,/dryRoutingLab_\.hasAuthoredMixerContent\(\)/);
 assert.match(diagnostic,/dryRoutingLab_\.disable\(\)/);
 assert.match(diagnostic,/startUnpatchedProductionSession\(\)/);
 assert.match(diagnostic,/resumeVerifiedDirectRoute\(\)/);
 const manual=e.slice(e.indexOf('void beginManualAudioSetup('),
                      e.indexOf('bool independentClockActive()'));
 assert.match(manual,/setOutputMuted\(true\)/);
 assert.match(manual,/secondaryOutput_\.disarm\(\)/);
 assert.doesNotMatch(manual,/dryRoutingLab_\.disable\(\)/);
 assert.match(manual,/decideDeviceSession\(/);
 assert.match(manual,/Decision::retainBoundMixer/);
 assert.match(manual,/Decision::retainUnboundMixer/);
 assert.match(manual,/startUnpatchedProductionSession\(\)/);
 assert.doesNotMatch(manual,/setOutputMuted\(false\)/);
});


test('R0B B3 unpatched session preserves CH1 presets and zero-PDC gates only on explicit patch',()=>{
  const capture=e.slice(e.indexOf('juce::String captureSnapshot'),
                        e.indexOf('juce::String restoreSnapshot'));
  const restore=e.slice(e.indexOf('juce::String restoreSnapshot'),
                        e.indexOf('bool setBypass'));
  assert.match(capture,/dryRoutingLab_\.hasExplicitRoute\(\)/);
  assert.match(restore,/dryRoutingLab_\.hasExplicitRoute\(\)/);
  assert.doesNotMatch(capture,/dryRoutingLab_\.active\(\)/);
  assert.doesNotMatch(restore,/dryRoutingLab_\.active\(\)/);
  assert.match(capture,/allOutputsDisarmed\(\)/);
  assert.match(restore,/handoff_\.stage/);
  assert.match(e,/if\(dryRoutingLab_\.hasExplicitRoute\(\) && latency!=0\)/);
  assert.match(e,/if\(dryRoutingLab_\.hasExplicitRoute\(\) && !value &&/);
  assert.match(e,/CH1 rack contains a latent VST3: zero-latency settings are required/);
});

test('R0B B3 never processes MASTER FX, strips or AUX until explicit ACK',()=>{
  const lab=readFileSync('src/LiveDryRoutingLab.h','utf8');
  const body=lab.slice(lab.indexOf('bool process(const float* const* inputs'),
                       lab.indexOf('juce::var status('));
  const zero=body.indexOf('FloatVectorOperations::clear(outputs[c],frames)');
  const guard=body.indexOf('!userPatched_.load(std::memory_order_acquire)');
  const lease=body.indexOf('publisher_.acquire(channelIdRender)');
  const dsp=body.indexOf('snapshot->prepared->process(');
  assert.ok(zero>=0&&guard>zero&&lease>guard&&dsp>lease);
  assert.match(body,/if\(!userPatched_\.load\(std::memory_order_acquire\)\)/);
  assert.match(body,/inputCount!=callbackInputCount_\.load/);
  assert.match(body.slice(guard,lease),/return true/);
  const apply=lab.slice(lab.indexOf('juce::String apply ('),
                        lab.indexOf('bool setChannelParameter('));
  assert.match(apply,/bool explicitSelection=true/);
  assert.match(apply,/acceptedRoute_=explicitSelection\?command:juce::var\(\)/);
  assert.match(apply,/userPatched_\.store\(explicitSelection,std::memory_order_release\)/);
  const empty=lab.slice(lab.indexOf('juce::String startUnpatchedSession'),
                        lab.indexOf('juce::String apply ('));
  assert.match(empty,/sampleRate,deviceFrames,false/);
  assert.match(lab,/userPatched_\.store\(false,std::memory_order_release\)/);
  assert.match(lab,/std::atomic<bool> userPatched_\{false\}/);
});

test('OUTPUT1 secondary MAIN stays meter-visible before physically muted MAIN/MONITOR buffers are cleared',()=>{
  const source=readFileSync(new URL('../src/LiveAudioEngine.h',import.meta.url),'utf8');
  const controller=readFileSync(new URL('../web/monitor.js',import.meta.url),'utf8');
  // Direct endpoints publish through the helper; shared MON/EXT commits that
  // same transaction once at finish(). Check both routes before hardware mute.
  const a=source.indexOf('const auto publishSecondary=');
  const direct=source.indexOf('secondaryOutput_.publish(secondaryTicket,l,r,samples)',a);
  const shared=source.indexOf('extBlock.monitor(secondaryTicket,l,r)',a);
  const main=source.indexOf('admitted=publishSecondary(nativeMain[0],nativeMain[1])',a);
  const finish=source.indexOf('extWasapi_.finish(extBlock,routed&&outputGate.hardware&&extScopeCurrent)',main);
  const b=source.indexOf('masterLoudness_.publish(measured,2,samples)',finish);
  const c=source.indexOf('if(!outputGate.hardware)',b);
  assert.ok(a>=0&&direct>a&&shared>direct&&main>shared&&finish>main&&b>finish&&c>b,
    'direct/shared secondary MAIN publication → MAIN meter → physical output clear');
  assert.match(source.slice(c,c+300),/FloatVectorOperations::clear\(outputs\[channel\],samples\)/);
  assert.match(source,/nativeMonitorPair/);
  assert.match(controller,/if\(state\.secondaryOutputArmed\)[\s\S]{0,130}DISARM ADDITIONAL OUTPUT before APPLY routing/);
});


test('RTR master analysis producer is a bounded PCM copy, never inline meter DSP',()=>{
  const tap=readFileSync('engine/dsp/NativeMasterAnalysisTap.h','utf8');
  const producer=tap.slice(tap.indexOf('void publish('),tap.indexOf('Reading read() const'));
  assert.ok(producer.length>0);
  assert.match(producer,/queue_->push\(gen,pcm,count,n\)/);
  assert.match(producer,/gapGeneration_\.store\(gen,std::memory_order_release\)/);
  assert.doesNotMatch(producer,/meter\.process|std::mutex|lock_guard|\bnew\s+[A-Z]|make_unique|sleep_for|notify\(|join\(/);
  assert.match(tap,/meter\.process\(pcm,b\.channels,b\.frames\)/);
  assert.match(tap,/queue_=std::make_unique<Queue>\(\)/);
  assert.doesNotMatch(e,/masterLoudness_\.process/);
});

test('device lifecycle cancels a stale queued FX edit without acknowledging it',()=>{
  const withdraw=e.split('bool withdrawInterruptedGraphSwitch()')[1].split('bool finalizeGraphSwitch()')[0];
  assert.match(withdraw,/matchesGraphStage[\s\S]*?PrimaryRenderClock::Lease[\s\S]*?withdrawQueuedWhileQuiescent[\s\S]*?stagedOwner_\.reset/);
  assert.match(e,/g\.stagedStart==deviceStartCount_[\s\S]*?g\.stagedStop==deviceStopCount_/);
  const interrupted=m.split('if(engine_.withdrawInterruptedGraphSwitch())')[1].split('serviceApplicationCapture();')[0];
  assert.match(interrupted,/GRAPH_SWAP_INTERRUPTED[\s\S]*?pendingFxAddRequestId_=-1[\s\S]*?pendingFxRemoveSlot_=-1/);
  assert.doesNotMatch(interrupted,/GRAPH_SWAP_ACK|arMixNativePresetLoaded|setOutputMuted/);
});
