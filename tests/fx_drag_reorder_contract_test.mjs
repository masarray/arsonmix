// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';
const app=readFileSync('web/app.js','utf8');
const bridge=readFileSync('web/bridge.js','utf8');
const pluginUi=readFileSync('web/plugin-ui.js','utf8');
const css=readFileSync('web/styles-src/42-mixer-premium.css','utf8');
const native=readFileSync('src/Main.cpp','utf8');
function extractFunction(name){
 const start=app.indexOf('function '+name+'(');
 assert.ok(start>=0,'Missing '+name);
 const begin=app.indexOf('{',start);
 let depth=0;
 for(let i=begin;i<app.length;i++){
  if(app[i]==='{')depth++;else if(app[i]==='}'&&!--depth)return app.slice(start,i+1);
 }
 throw Error('Unterminated '+name);
}
test('DAW reorder preserves real chain identity, metadata, and bypass',()=>{
 const channels=[{inserts:['Gate','EQ','Reverb','Limiter']}];
 const meta={'0:0':{name:'gate'},'0:1':{name:'eq'},'0:2':{name:'reverb'},'0:3':{name:'limiter'}};
 const bypassed={'0:0':false,'0:1':true,'0:2':false,'0:3':true};
 let saved=0,sends=[];
 const state={channels,fxParams:meta,bypassed,currentChannel:0,pluginEditorIndex:0,
  persistSession:()=>{saved++;},send:(...v)=>sends.push(v),
  setChain:(ch,items)=>{ch.inserts=[...items];},
 };
 vm.createContext(state);
 vm.runInContext('function fxKey(ch,slot){return ch+":"+slot;}\nfunction normalChain(ch){return ch.inserts.filter(Boolean);}\n'.replaceAll('\\n','\n')+
 extractFunction('moveFxMeta')+'\n'+extractFunction('movePluginTo'),state);
 assert.equal(state.movePluginTo(0,0,3),true);
 assert.deepEqual([...channels[0].inserts],['EQ','Reverb','Limiter','Gate']);
 assert.deepEqual([...Array(4)].map((_,i)=>meta['0:'+i].name),['eq','reverb','limiter','gate']);
 assert.deepEqual([...Array(4)].map((_,i)=>bypassed['0:'+i]),[true,false,true,false]);
 assert.equal(saved,1);assert.equal(sends.length,1);
 assert.equal(state.movePluginTo(0,3,0),true);
 assert.deepEqual([...channels[0].inserts],['Gate','EQ','Reverb','Limiter']);
 assert.equal(state.movePluginTo(0,0,0),false);
 assert.equal(sends.length,2,'no redundant graph change when dropped in place');
});
test('native has six consistent empty inserts and one DSP reorder per drop',()=>{
 assert.match(bridge,/Array.from\(\{length:6\}/);
  assert.match(bridge,/Array\.from\(\{length:6\},\(_,slot\)=>fxSlotMarkup\(lane,slot,true\)\)/);
 assert.match(bridge,/fx-drag-ghost/);
 assert.match(bridge,/send\("fxMove",\{slot:from,value:to-from\}\)/);
 assert.doesNotMatch(bridge,/FX FULL/);
 assert.match(css,/width:min\(46px,100%\)/);
 assert.match(css,/background:#26343c/);
 assert.match(css,/top:0;bottom:0;left:50%/);
 assert.match(css,/#nativeFxSelector .native-dialog::before/);
 assert.match(css,/#app #mixer .native-insert-row.has-orbit/);
 assert.match(bridge,/fx-context-delete/);
 assert.match(bridge,/pickerAnchor/);
 assert.match(bridge,/data\.activeSlot/);
 // Unpatched channels must open a real input patch, not an inert FX picker.
 assert.match(bridge,/window\.__arMixOpenChannelPatch\?\.\(id,"input"\)/);
 assert.doesNotMatch(bridge,/openPicker\(el,id,Math.max\(0,slot\)\)/);
 // Only narrowly identified runtime and discovery helper modes may coexist with the mixer.
 assert.match(native,/moreThanOneInstanceAllowed\(\) override \{[\s\S]*?return true;[\s\S]*?const auto args=getCommandLineParameterArray\(\);[\s\S]*?return armix::vst::ScanIsolation::isWorker\(args\)\|\|PluginCatalog::isWorker\(args\);/);
 assert.match(native,/juceAppLock_ArSonMix/);
 assert.match(native,/InterProcessLock/);
 const init=native.slice(native.indexOf('void initialise (const juce::String& commandLine) override'));
 const helper=init.indexOf('if (armix::vst::RuntimeVst3Worker::isWorker(args))');
 assert.ok(helper>=0&&helper<init.indexOf('if (armix::vst::ScanIsolation::isWorker(args)||PluginCatalog::isWorker(args))'));
 assert.ok(helper<init.indexOf('const bool supervised=')&&helper<init.indexOf('updateRunningMutex_ = ::CreateMutexW'));
 assert.match(init,/runtimeWorker_=armix::vst::RuntimeVst3Worker::start\(args\);/);
 assert.match(init,/if \(!runtimeWorker_\) \{\s*setApplicationReturnValue\(2\);\s*quit\(\);\s*\}\s*return;/);
 const shutdown=native.slice(native.indexOf('void shutdown() override'));
 assert.match(shutdown,/if \(runtimeWorkerMode_\) \{\s*runtimeWorker_\.reset\(\);[^\n]*\s*if \(SUCCEEDED\(runtimeWorkerCom_\)\) ::CoUninitialize\(\);\s*return;\s*\}/);
});


test('premium fold and per-slot popover avoid rectangle border and global backdrop',()=>{
 const b=readFileSync('web/bridge.js','utf8');
 const trough=css.slice(css.indexOf('/* P0 FADER BED RECOVERY'),css.indexOf('/* DAW insertion markers'));
 assert.match(trough,/background:linear-gradient\(90deg,#15232c/);
 assert.doesNotMatch(trough,/border:1px solid #fff|filter:blur\(/);
 assert.match(trough,/width:min\(46px,100%\)/);
 assert.match(trough,/border:0;border-radius:6px/);
 assert.doesNotMatch(trough,/filter:blur\(/);
 assert.match(b,/#nativeFxSelector\{position:fixed;inset:0;display:block;padding:0/);
 assert.match(b,/background:transparent!important;backdrop-filter:none!important/);
 assert.match(b,/pickerAnchor\?\.classList\.add\("fx-picker-target"\)/);
 assert.match(pluginUi,/state\.routedPickerMode\?channel<0:\(state\.chain\.length>=8\|\|channel!==0\)/);
 assert.match(b,/if\(pickerRouteMode\)/);
 assert.match(b,/data-routed-fx/);
 assert.match(b,/const pluginUi=window\.ArSonPluginUI/);
 assert.ok(b.includes('data-context-fx="delete"'));
 assert.match(b,/native-node\.has-orbit/);
});

test('required VST3 isolation uses the existing production transaction, not an alternate renderer',()=>{
 const engine=readFileSync('src/LiveAudioEngine.h','utf8');
 const proxy=readFileSync('src/RuntimeVst3GraphProcessor.h','utf8');
 assert.match(engine,/static constexpr bool runtimeVst3IsolationRequired\(\) noexcept \{return true;\}/);
 assert.doesNotMatch(engine,/ARSONMIX_QUALIFY_RUNTIME_VST3/);
 const start=engine.indexOf('beginQualifiedRuntimeInsert(');
 const stop=engine.indexOf('void serviceQualifiedRuntimeProcessors(',start);
 assert.ok(start>=0&&stop>start);
 const admission=engine.slice(start,stop);
 assert.match(admission,/DescriptionCache\{\}\.find\(path,uid,expectedName\)/);
 assert.doesNotMatch(admission,/createPluginInstance|DescriptionCache::resolve/);
 assert.match(admission,/outputArmRevision\(\)!=job\.outputRevision/);
 assert.match(admission,/if\(!job\.worker->initialStateReceiptCurrent\(receipt\)\)return fail;/);
 assert.ok(admission.indexOf('initialStateReceiptCurrent(receipt)')<admission.indexOf('Proxy::create('));
 const processSource=readFileSync('src/RuntimeVst3Process.h','utf8');
 const receiptFence=processSource.slice(processSource.indexOf('bool initialStateReceiptCurrent('),processSource.indexOf('// Startup metadata'));
 assert.match(receiptFence,/receipt\.result==ControlResult::accepted/);
 assert.match(receiptFence,/receipt\.sequence==controlSequence_/);
 assert.match(receiptFence,/receipt\.stateRevision==shared\(\)->parameterRevision\.load/);
 assert.match(receiptFence,/!controlPending_&&!receipt\.state\.isEmpty\(\)&&ready\(\)/);
 assert.match(admission,/dryRoutingLab_\.attachNativeInsert\(job\.epoch,job\.revision,job\.roster/);
 assert.match(native,/if\(externalCatalog&&LiveAudioEngine::runtimeVst3IsolationRequired\(\)\)/);
 assert.match(native,/return; \/\/ never fall back to in-process vendor loading/);
 const cold=native.slice(native.indexOf('if(nativeError=="RUNTIME_VST3_SCAN_CACHE_REQUIRED"'),native.indexOf('return; // never fall back to in-process vendor loading'));
 assert.match(cold,/mixerSessionWorker_\.rackArchive\(\[path,name,uid\]/);
 assert.match(cold,/safe->engine_\.outputArmRevision\(\)!=outputRevision/);
 assert.match(cold,/safe->workspaceGeneration_!=workspace/);
 assert.match(cold,/next->deadline=deadline/);
 assert.match(native,/if\(LiveAudioEngine::runtimeVst3IsolationRequired\(\)\)serviceQualifiedRuntimeVst3\(\)/);
 assert.match(proxy,/if\(!stateSnapshotQuiescent\(\)\)throw/);
 assert.match(proxy,/out=checkpoint_;[\s\S]*?if\(!stateSnapshotQuiescent\(\)\)\{\s*invalidateFreshState\(\);out\.reset\(\);/);
 assert.match(proxy,/parameterRevision\.load\(std::memory_order_acquire\)==freshStateRevision_/);
 assert.match(proxy,/void invalidateFreshState\(\) noexcept \{\s*freshStateReady_=false;\s*if\(active_\)active_->releaseOrbitCaptureHold\(\);/);
 assert.match(proxy,/active_->beginFreshStateCapture\(\)/);
 // A hotkey or absolute edit must retire MIDI ownership before invalidating the checkpoint.
 assert.match(proxy,/p\.desired=next;p\.dirty=true;p\.midiTicket=0;p\.midiFence\.reset\(\);p\.settledTicket=0;invalidateFreshState\(\);/);
 assert.match(proxy,/p\.desired=normalized;p\.dirty=true;p\.midiTicket=0;p\.midiFence\.reset\(\);p\.settledTicket=0;invalidateFreshState\(\);/);
 const midi=proxy.slice(proxy.indexOf('bool queueMidiParameterValue('));
 assert.match(midi,/fence->load\(std::memory_order_acquire\)!=generation/);
 assert.match(midi,/p\.midiTicket=\+\+midiSerial_;p\.midiFence=fence;p\.midiGeneration=generation;\s*invalidateFreshState\(\);return true;/);
 assert.match(native,/isolated->queueParameterOperation\(mapping\.paramId,mapping\.operation\)/);
 assert.match(native,/isolated->browseParameters\(\)/);
 assert.match(native,/binding\.observe\(engine_\.dryRoutingLabEpoch\(\),\s*engine_\.sessionCheckpointStamp\(\)\.graph,workspaceGeneration_\)==\s*armix::session::ProjectSaveBinding::Change::rebind\)\s*manualFxSnapshot_\.clear\(\)/);
 const process=readFileSync('src/RuntimeVst3Process.h','utf8');
 assert.match(process,/~RuntimeVst3Process\(\)\{ retireWithoutWait\(\); \}/);
 assert.match(proxy,/editorCommand_=4;/);
 assert.match(engine,/prepareQualifiedRuntimeStateCapture\(\)/);
 assert.match(native,/const auto preparation=engine_\.prepareQualifiedRuntimeStateCapture\(\);/);
});

test('Windows catalog and restore paths cannot publish an in-process VST3',()=>{
 const engine=readFileSync('src/LiveAudioEngine.h','utf8');
 const routing=readFileSync('src/LiveDryRoutingLab.h','utf8');
 const add=native.slice(native.indexOf('else if (action == "addCatalog")'),
                        native.indexOf('else if (action == "fxRemove")'));
 assert.ok(add.indexOf('return beginLegacyRuntimeFxAdd(')>0);
 assert.ok(add.indexOf('return beginLegacyRuntimeFxAdd(')<add.indexOf('engine_.addVst3'));
 assert.match(engine,/row->role!=armix::mixer::ChannelRole::fxReturn&&[\s\S]*?proxy->prepareSerialFaultFallback\(\)/);
 assert.match(engine,/dryRoutingLab_\.isSerialInsertTarget\(job.target\)[\s\S]*?proxy->prepareSerialFaultFallback\(\)/);
 const legacy=native.slice(native.indexOf('void beginLegacyRuntimeFxAdd('),
                           native.indexOf('void serviceQualifiedRuntimeVst3('));
 assert.match(legacy,/engine_\.beginRuntimeLegacyInsert\(selection,error\)/);
 assert.match(legacy,/safe->engine_\.sessionCheckpointStamp\(\)\.graph!=graph/);
 assert.match(native,/if\(legacy\)finishLegacyRuntimeFxAdd\(\*legacy,receipt->accepted/);
 const legacyTarget=engine.slice(engine.indexOf('beginRuntimeLegacyInsert('),
                                 engine.indexOf('startQualifiedRuntimeInsert(',engine.indexOf('beginRuntimeLegacyInsert(')));
 assert.match(legacyTarget,/beginQualifiedRuntimeInsert\(target->epoch,target->revision,target->roster/);
 assert.match(legacyTarget,/beginQualifiedM4RuntimeInsert\(0,slot,epoch,revision/);
 assert.match(engine,/if\(runtimeVst3IsolationRequired\(\)\)return "VST3 requires an isolated rack transaction"/);
 assert.match(engine,/if\(runtimeVst3IsolationRequired\(\)\)\{\s*fail.error="RUNTIME_VST3_WORKER_REQUIRED"/);
 assert.match(routing,/#if defined\(_WIN32\) && JUCE_PLUGINHOST_VST3\s*return label\+": VST3 requires a prepared isolated worker";\s*#else/);
});

test('isolated physical mixer Open stages workers before the canonical graph transaction',()=>{
 const engine=readFileSync('src/LiveAudioEngine.h','utf8');
 const restore=readFileSync('src/RuntimeVst3SessionRestoreBatch.h','utf8');
 const factory=readFileSync('src/NativeMixerSessionFxRestore.h','utf8');
 assert.match(restore,/class RuntimeVst3SessionRestoreBatch final/);
 assert.match(factory,/using IsolatedBatch=armix::vst::RuntimeVst3SessionRestoreBatch;/);
 assert.match(restore,/cache\.findOrScanOnIo\(insert\.path,insert\.uid,insert\.name,/);
 assert.match(restore,/deadline-std::chrono::steady_clock::now\(\)/);
 const cache=readFileSync('src/Vst3DescriptionCache.h','utf8');
 const scan=cache.slice(cache.indexOf('findOrScanOnIo('),cache.indexOf('Descriptions read('));
 // A marker can be transient while an isolated catalog probe owns the
 // cross-process lease. Preserve quarantine for cache reads, but classify
 // it only under the probe lease on an IO cache miss.
 assert.match(cache.slice(cache.indexOf('Descriptions read(')),/ScanIsolation::blocked\(path\)/);
 const isolatedScan=readFileSync('src/Vst3ScanIsolation.h','utf8');
 const inspect=isolatedScan.slice(isolatedScan.indexOf('static Outcome inspect('),isolatedScan.indexOf('static bool isWorker('));
 assert.match(inspect,/processLease\.enter\(0\)/);
 assert.match(inspect,/previouslyBlocked=blocked\(path\)/);
 assert.ok(inspect.indexOf('processLease.enter(0)')<inspect.indexOf('previouslyBlocked=blocked(path)'));
 assert.match(inspect,/if \(!explicitRetry && previouslyBlocked\) return Outcome::quarantined/);
 assert.match(scan,/while\(outcome==ScanIsolation::Outcome::busy\)/);
 assert.match(scan,/if\(!known.isEmpty\(\)\)return choose\(known,uid,name\)/);
 assert.match(scan,/ScanIsolation::inspect\(path,discovered,false,\{\},budgetMs\)/);
 assert.doesNotMatch(scan,/createPluginInstance|findAllTypesForFile/);
 assert.match(restore,/worker->start\(executable,p.description,rate,frames,p.state->bytes\)/);
 assert.match(restore,/verifiedHashes.insert\(found->first\).second/);
 assert.match(restore,/constexpr std::size_t maxLaunching=4;/);
 assert.match(restore,/entries_=std::move\(staged\)/);
 assert.match(restore,/entries_\.erase\(found\)/);
 assert.match(native,/mixerSessionWorker_\.rackArchive\(\s*\[job,executable,rate,frames\]/);
 assert.match(native,/stamp!=live\.sessionCheckpointStamp\(\)/);
 assert.match(native,/job->batch\.take\(insert,state,out\)/);
 assert.match(engine,/runtimeVst3IsolationRequired\(\)&&!external&&/);
 assert.match(engine,/document,states,formats_,inspected\.live\.rate,document\.request\.maxFrames,ep,next,bank,checkedExternal/);
 assert.match(engine,/const auto failure=\(\*external\)\(insert,state,out\)/);
 assert.match(engine,/!proxy->preparedQuantumMatches\(inspected.live.frames\)/);
 assert.match(engine,/checkedExternal=&verifiedFactory/);
});

test('isolated cold startup restores only after worker preparation and never auto arms pending graph',()=>{
 const start=native.indexOf('juce::String restoreSavedMixerSession(');
 const end=native.indexOf('juce::String saveLiveMixerControls()',start);
 const restore=native.slice(start,end);
 assert.match(restore,/allowDeferredStartup&&startupFxGuard_&&LiveAudioEngine::runtimeVst3IsolationRequired\(\)/);
 assert.match(restore,/checkpoint\.source!=Recovery::Source::retained/);
 assert.match(restore,/job->batch\.stage\(job->doc,job->states,executable,rate,frames/);
 assert.match(restore,/auto currentStamp=live\.sessionCheckpointStamp\(\);/);
 assert.match(restore,/stamp==currentStamp&&workspace==safe->workspaceGeneration_/);
 assert.match(restore,/epoch==live\.dryRoutingLabEpoch\(\)&&safe->mixerSessionRecoveryPending_/);
 assert.match(restore,/epoch==live\.dryRoutingLabEpoch\(\)&&safe->mixerSessionRecoveryPending_&&\s*live\.allOutputsDisarmed\(\)&&/);
 assert.match(restore,/if\(failure.isEmpty\(\)&&\(!ownsBinding\|\|/);
 assert.match(restore,/safe->restoreDeviceMixerSession\(std::move\(job->doc\),job->states,\s*plan\.replacePristineStartup,plan\.bindingMode,&factory,allowFxHold\)/);
 assert.match(restore,/const auto result=finish\(failure\)/);
 assert.match(restore,/startupIsolatedRestorePending_=true;\s*mixerSessionRecoveryPending_=true;/);
 assert.match(native,/if\(startupFxGuard_ && !startupIsolatedRestorePending_ && mixerPresentationReady\(\) &&\s*juce::Time::getMillisecondCounter\(\)-startupFxGuardTick_>=15000u\) \{\s*if\(startupFxGuard_->complete\(\)\)startupFxGuard_\.reset\(\);/);
 const readiness=native.slice(native.indexOf('bool mixerPresentationReady()'),native.indexOf('void emitApprovedNativeSnapshot()'));
 assert.match(readiness,/#if defined\(ARMIX_NATIVE_MIXER_PRIMARY\)[\s\S]*?return nativeGuiReady_;\s*#else\s*return browser_\.loaded;\s*#endif/);
 assert.doesNotMatch(readiness,/nativeGuiReady_\s*\|\|\s*browser_\.loaded/);
 assert.match(native,/if\(!presentNativeMixerPrimary\(\)\)\{[\s\S]*?stopTimer\(\);engine_\.stop\(\);setEnabled\(false\);[\s\S]*?return;\s*\}\s*nativeGuiReady_=true;/);
 assert.match(native,/const bool startupMedia=startupBrowserFallbackCurrent\(\)&&engine_\.browserInputChannel\(\).value;\s*if\(mixerSessionRecoveryPending_&&!startupMedia&&!vendorSafePlaybackCurrent\(\)\)return;/);
});

test('canonical restore verifies each unique referenced state before constructing any owner',()=>{
 const factory=readFileSync('src/NativeMixerSessionFxRestore.h','utf8');
 const prepare=factory.slice(factory.indexOf('static juce::String prepare('));
 const hash=prepare.indexOf('juce::SHA256(state.bytes)');
 const construct=prepare.indexOf('(*external)(insert,state,processor)');
 assert.ok(hash>=0&&construct>hash);
 assert.match(prepare,/if\(!verified.insert\(found->first\).second\)continue;/);
 assert.equal((prepare.match(/juce::SHA256\(state.bytes\)/g)||[]).length,1);
 assert.match(readFileSync('tests/native_mixer_session_store_test.cpp','utf8'),/assert\(calls==0&&bank==prior\)/);
});


test('isolated logical FX preparation and editor reuse accepted durable workspace transaction',()=>{
 const logical=readFileSync('src/NativeLogicalMixerControl.h','utf8');
 const process=readFileSync('src/RuntimeVst3Process.h','utf8');
 assert.match(logical,/worker_\.rackArchive\(\[staged\]\{return staged->capture\(staged->bytes\);\}/);
 assert.match(logical,/token!=workspace_\.workspaceToken\(\)\|\|\s*revision!=workspace_\.revision\(\)/);
 assert.match(logical,/candidate->saveFx\(std::move\(staged->insert\),std::move\(staged->bytes\)\)/);
 assert.match(native,/if\(!builtin&&LiveAudioEngine::runtimeVst3IsolationRequired\(\)\)\s*return "Isolated offline VST3 requires a prepared worker"/);
 assert.match(native,/if\(openIsolatedLogicalEditor\(request,channel,slot,prepared\)\)return;/);
 const staged=native.slice(native.indexOf('staged.capture=[executable,insert=staged.insert,rate]'));
 assert.match(staged,/staged.capture=\[executable,insert=staged.insert,rate\]/);
 assert.match(staged,/DescriptionCache\{\}\.findOrScanOnIo\(/);
 assert.match(staged,/RuntimeVst3Process::captureInitialStateOnIo\(executable,\*description,rate,256,bytes\)/);
 const editor=native.slice(native.indexOf('bool openIsolatedLogicalEditor('),native.indexOf('void serviceIsolatedLogicalEditor('));
 assert.match(editor,/mixerSessionWorker_\.rackArchive\(\[job,discovered\]/);
 assert.match(editor,/logicalVendorSourceCurrent\(\*job\)/);
 assert.match(editor,/job->workspaceToken!=safe->logicalMixer_\.workspace\(\)\.workspaceToken\(\)/);
 assert.doesNotMatch(editor,/createPluginInstance/);
 assert.match(native,/logicalMixer_\.saveFx\(fx.insert,std::move\(receipt.state\)/);
 assert.match(process,/static juce::String captureInitialStateOnIo/);
});

test('isolated restore handles legacy empty identities and missing logical state without in-process fallback',()=>{
 const restore=readFileSync('src/RuntimeVst3SessionRestoreBatch.h','utf8');
 assert.match(restore,/return std::to_string\(insert.channel.value\)\+":"\+std::to_string\(insert.slot\)/);
 assert.match(restore,/e.insert.instanceId!=insert.instanceId\|\|e.insert.bypass!=insert.bypass/);
 assert.match(restore,/candidate->saveFx\(i->insert,std::move\(receipt.state\)\)/);
 assert.match(restore,/i->insert=\*accepted/);
 assert.match(native,/defaults.push_back\(std::move\(insert\)\)/);
 assert.match(native,/job->defaults=std::move\(missingDefaults\)/);
 assert.doesNotMatch(native,/\b(?:near|far)=args\.getProperty\("(?:nearDistance|farDistance)"/);
});

test('first disk Apply keeps the same deferred receipt and verified driver on isolated restore failure',()=>{
 assert.match(native,/const bool explicitDiskApply=liveApplyCompletion&&liveApplyDeferred/);
 assert.match(native,/if\(explicitDiskApply&&!ownsBinding\)\{\s*liveApplyCompletion\("Audio binding changed during isolated Apply",false\)/);
 assert.match(native,/if\(explicitDiskApply\)\{liveApplyCompletion\(result,ownsBinding\);return;\}/);
 const completion=native.split('const auto finishLiveApply=')[1].split('bool liveApplyDeferred=')[0];
 assert.match(completion,/canRead\?Apply::Outcome::deviceReadyUnbound:Apply::Outcome::recoveryRequired/);
 assert.doesNotMatch(completion,/rollbackVerified/);
 assert.match(native,/restoreSavedMixerSession\(false,bindingMode,false,\s*std::move\(liveApplyCompletion\),liveApplyDeferred,nullptr,allowFxHold\)/);
});

test('explicit routing APPLY prepares missing isolated FX on IO and publishes only canonical PDC',()=>{
 const lab=readFileSync('src/LiveDryRoutingLab.h','utf8');
 const engine=readFileSync('src/LiveAudioEngine.h','utf8');
 const routing=native.slice(native.indexOf('if (action == "routingDryApply")'),native.indexOf('// M1 BUS MASTER:'));
 assert.match(routing,/planQualifiedRoutingFx\(value,selected,frames,missing\)/);
 assert.match(routing,/mixerSessionWorker_\.rackArchive/);
 assert.match(routing,/stageRoutingDefaults\(missing,executable,rate,frames\)/);
 assert.match(routing,/live\.sessionCheckpointStamp\(\)!=stamp/);
 assert.match(routing,/return emitRoutingApplyResult\(error\); \/\/ no in-process fallback/);
 assert.match(engine,/Isolated routing requires prepared workers/);
 const apply=lab.slice(lab.indexOf('juce::String apply ('),lab.indexOf('juce::String fxInsertPreflight'));
 assert.ok(apply.indexOf('if(preparedFx)')<apply.indexOf('formats.createPluginInstance'));
 assert.ok(apply.indexOf('UnifiedLegacyProductionAdmission::compileAndCommit')<apply.indexOf('publisher_.publish('));
 assert.match(apply,/publisher_\.unpublish\(\);\s*return channelIdPhysicalPcmActive/);
});

test('legacy preset save and recall share isolated ChannelId rack and atomic candidate mix',()=>{
 const engine=readFileSync('src/LiveAudioEngine.h','utf8');
 const lab=readFileSync('src/LiveDryRoutingLab.h','utf8');
 const core=readFileSync('engine/core/NativeFxRackTransaction.h','utf8');
 const batch=readFileSync('src/RuntimeVst3SessionRestoreBatch.h','utf8');
 const legacy=native.slice(native.indexOf('void legacyIsolatedPreset('),native.indexOf('static bool matchesFxRackFileReceipt'));
 assert.match(legacy,/engine_\.legacyPresetTarget\(\)/);
 assert.match(legacy,/engine_\.prepareQualifiedRuntimeRackStateCapture/);
 assert.match(legacy,/engine_\.captureLegacyChannelPreset/);
 assert.match(legacy,/stageRack\(\*rack,t\.channel/);
 assert.match(legacy,/batch->takeRack\(insert,state,out\)/);
 assert.match(legacy,/runRackFileOperation\(t\.epoch,t\.revision,true,true/);
 assert.match(legacy,/engine_\.applyRackFile/);
 assert.match(native,/runtimeVst3IsolationRequired\(\)\)return legacyIsolatedPreset\(name,false\)/);
 assert.match(native,/runtimeVst3IsolationRequired\(\)\)return legacyIsolatedPreset\(name,true\)/);
 assert.match(lab,/target!=nativeAccepted_\.graph\.ids\.inputs\[0\]/);
 assert.match(core,/roster\.rememberLiveMix\(target,presetMix->gain,presetMix->pan\)/);
 assert.match(core,/roster\.rememberLiveMuteSolo\(target,presetMix->mute,row->solo\)/);
 assert.match(engine,/if\(result\.accepted&&preset\)/);
 assert.match(batch,/legacyDefaultState&&!skip\(insert.catalogId\)&&fx.binary.isEmpty\(\)/);
});
