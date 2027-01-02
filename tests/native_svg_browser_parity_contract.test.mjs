import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
import { runInNewContext } from 'node:vm';
const read = name => readFileSync(new URL('../'+name, import.meta.url), 'utf8').replace(/\r\n/g, '\n');
const main=read('src/Main.cpp'), host=read('src/browser/WebViewBrowserHost.h'),
  native=read('src/native_mixer/NativeMixerPilotWindow.h'), cmake=read('CMakeLists.txt'),
  field=read('.github/workflows/native-mixer-hardware.yml');
test('Windows SVG FIELD compiles the independent Browser but no WebView mixer',()=>{
  assert.doesNotMatch(cmake,/if\(ARMIX_NATIVE_MIXER_PRIMARY AND ARMIX_BROWSER_WORKSPACE\)\s*message\(FATAL_ERROR/);
  assert.match(field,/-DARMIX_NATIVE_WEBVIEW_FREE=ON -DARMIX_BROWSER_WORKSPACE=ON/);
  assert.match(field,/-NativeSvgField -BrowserRuntimeStaging/);
  const verify=read('scripts/verify_native_mixer_primary_startup.ps1');
  for(const receipt of ['result','receipt']){
    assert.ok(main.includes(receipt+'->setProperty("separateBrowserWorkspaceBuilt",browserHost_!=nullptr);'));
    assert.ok(main.includes(receipt+'->setProperty("separateBrowserActionsAvailable",bool(nativeMixerHost_->onBrowser)&&'));
    assert.ok(main.includes(receipt+'->setProperty("separateBrowserRuntimeAvailable",armix::browser::WebViewBrowserHost::runtimeAvailable());'));
  }
  assert.match(verify,/separateBrowserWorkspaceBuilt"\]\.Value -ne \$true/);
  assert.match(verify,/browserRuntimeDelivery -eq "REQUIRED_PENDING_STAGE" -and[\s\S]*separateBrowserRuntimeAvailable -ne \$false[\s\S]*separateBrowserActionsAvailable -ne \$false/);
  assert.match(main,/const bool browserMixerReady=nativeGuiReady_/);
  assert.match(main,/browserHost_\.reset\(\);[^\n]*\n#endif\n        nativeMixerHost_\.reset\(\);/);
});
test('native CEF dock uses JUCE ownership and never enters the WebView peer path',()=>{
  const plan=host.split('const auto dock=dockedBody(g);')[1].split('juce::Component* pane=nullptr;')[0];
  assert.match(plan,/Presentation::nativeMixer[\s\S]*workspace_\.place\(area,g\)[\s\S]*onNativeMixerBody[\s\S]*return/);
  assert.doesNotMatch(plan,/SetWindowPos|evaluateJavascript/);
  assert.match(host,/if\(editor\)\{[\s\S]*?workspace_\.suspendDockPresentation\(\)/);
  assert.match(plan,/nativePaneBelowRibbon\(g\.mixer,ribbon\)/);
  assert.match(plan,/if\(!editor&&!tuning\)workspace_\.place\(area,g\)/);
  assert.match(plan,/mixer_\.addChildComponent\(bodyView\)/);
  assert.match(native,/setResponsiveBounds\(logicalMixerArea/);
  assert.match(native,/audioPanel\.toFront\(false\)/);
  assert.match(native,/menu\.addItem\(14,"YouTube",bool\(onBrowserShortcut\)\)/);
});

test('Record and DLMS bind the same session-owned workspace without creating a web surface',()=>{
  assert.match(main,/nativeMixerHost_->onBodyWorkspace=[\s\S]*setDlmsWorkspace\(true\);[\s\S]*setAudioEditorPlacement\(Placement::full\)/);
  assert.match(main,/clearContentComponent\(\);[\s\S]*browserHost_\.reset\(\);[^\n]*\n#endif\n        nativeMixerHost_\.reset\(\);/);
});

test('Browser startup is once per launch; manual intents still retry after a missing runtime',()=>{
  const host=read('src/browser/WebViewBrowserHost.h');
  const restore=host.slice(host.indexOf('void restoreStartup()'),host.indexOf('void openYouTube()'));
  assert.match(restore,/if\(startupRestoreRequested_\)return;\s*startupRestoreRequested_=true;/);
  assert.match(restore,/!workspace_\.wantsStartupVisible\(\)\|\|canUseRuntime\(\)/);
  assert.match(restore,/beginPreparation\(Intent::restore\)/);
  for(const [method,intent] of [['openYouTube','youtube'],['toggle','toggle']]){
    const begin=host.indexOf('void '+method+'()');
    const action=host.slice(begin,host.indexOf('\n    void ',begin+5));
    assert.match(action,/startupRestoreRequested_=true/);
    assert.ok(action.includes('beginPreparation(Intent::'+intent+')'));
    assert.match(action,/stopPreparation\(\);setPreparationStatus\(\{\}\);[\s\S]*workspace_\./);
  }
  assert.match(host,/void close\(\)\{\s*startupRestoreRequested_=true;/);
});

test('docked Browser shrinks only the strip bank, not the Mixer command lane',()=>{
  const bank=read('src/native_mixer/NativeMixerBank.h');
  const probe=read('tests/native_mixer_bank_probe.cpp');
  assert.match(native,/ribbon\.addChildComponent\(mixerBank\.mixerRibbonViewport\(\)\)/);
  assert.match(native,/layoutHostedMixerRibbon\(area\.getWidth\(\),ribbonInset\)/);
  assert.match(native,/setResponsiveBounds\(logicalMixerArea/);
  assert.match(bank,/hostedRibbonWidth\.value_or\(getWidth\(\)\)/);
  assert.match(probe,/DockSide::right,DockSide::left/);
  assert.match(probe,/getComponentAt\(soundPadPoint\)==soundPad/);
});

test('application menu matches the WebView text em and row scale without restyling routing',()=>{
  const web=read('scripts/clean_ribbon_v6.css');
  const menus=read('src/native_mixer/NativeSvgMenu.h');
  assert.match(web,/font:400 12px\/1\.2 "Segoe UI"/);
  assert.match(web,/min-height:28px!important;height:28px/);
  assert.match(menus,/cssSize\(application\?12\.f:14\.f\)/);
  assert.match(menus,/cssSize\(11\.f\)/);
  assert.match(menus,/flyout\?244:224/);
  assert.match(menus,/class StripRouteSvgMenuLook final/);
  assert.match(native,/auto menu=makeApplicationSvgMenu\(\);\s*if\(nativeActive\(\)&&dispatchFile\)\{\s*auto projectMenu=makeApplicationSvgMenu\(true\);/);
});

test('mixer device dropdown has a reserved glass rim and a readable accepted route',()=>{
  const menu=read('src/native_mixer/NativeSvgMenu.h').split('class StripRouteSvgMenuLook final')[1].split('inline juce::PopupMenu makeStripRouteSvgMenu')[0];
  const bank=read('src/native_mixer/NativeMixerBank.h');
  assert.match(menu,/gutter=6,rowHeight=26/);
  assert.match(menu,/drawRoundedRectangle\(shell\.reduced\(\.5f\)/);
  assert.match(menu,/if\(\(active&&hover\)\|\|ticked\)/);
  assert.match(menu,/if\(ticked\)[\s\S]*?Colour\(accent\)/);
  assert.match(menu,/drawPopupMenuUpDownArrow[\s\S]*?float\(gutter\),3.f,float\(w-2\*gutter\)/);
  assert.match(menu,/if\(!roundedPeer\)g.fillAll\(juce::Colour\(plateBottom\)\)/);
  assert.match(bank,/makeChildMenu=\[stripAnchor\]\{return stripAnchor\?makeStripRouteSvgMenu\(\):makeRoutingSvgMenu\(\)/);
});

test('quiet close keeps the CEF session and immediately gates only Browser PCM',()=>{
  const work=read('src/browser/NativeBrowserWorkspace.h');
  const ingress=read('engine/browser/BrowserEngineIngress.h');
  assert.match(work,/closeButton\.onClick=\[this\]\{if\(onQuietHide\)onQuietHide\(\);\}/);
  assert.match(host,/void toggle\(\)\{[\s\S]*?const bool requestAudio=presentation_!=Presentation::nativeMixer;[\s\S]*?workspace_\.toggle\(requestAudio\)/);
  assert.match(main,/if\(action==3\)browserHost_->hideAndMute\(\);/);
  assert.match(work,/void hideAndMute\(\)\{\s*panel_\.mutePresentation\(true\);\s*if\(onAudioCancelled\)onAudioCancelled\(\);\s*hide\(\);\s*\}/);
  assert.match(ingress,/if\(\(state&1u\)\|\|state!=preparedPresentation_\.load/);
  assert.match(ingress,/source_\.stop\(\);mailbox->discardQueued\(\);observed_=0;/);
  assert.match(host,/Presentation::nativeMixer&&workspace_\.hasRetainedPage\(\)\)workspace_\.showCurrentPage\(\);/);
  assert.match(work,/if\(!alreadyActive\)\s*session\.send\(Action::navigate,0,0,0,0,0,savedAddress\(\)\);/);
});
test('recent Browser pages are local, bounded, and saved in one debounced write',()=>{
  const work=read('src/browser/NativeBrowserWorkspace.h');
  assert.match(work,/if\(recent\.size\(\)>=12\)recent\.remove\(0\);/);
  assert.match(work,/panel_\.onPreferences=\[this\]\{startTimer\(450\);\};/);
  assert.match(work,/p->setProperty\("recent",recent\)/);
  assert.match(work,/getNumBytesAsUTF8\(\)<2048&&armix::browser::isHttpAddress/);
});

test('SVG Wire Connect respects the event pointer; SoF cannot teach channel fader MIDI',()=>{
  const bank=read('src/native_mixer/NativeMixerBank.h');
  assert.match(bank,/onWireMenu\(channel\.id,e\.getScreenPosition\(\)\)/);
  const connect=bank.split('void showConnectMenu(')[1].split('std::uint64_t selectedSendDestination')[0];
  assert.match(connect,/getLocalPoint\(nullptr,screenPoint\)/);
  assert.match(connect,/showMenuAsync\(pointerMenu\(screenPoint\)/);
  assert.doesNotMatch(connect,/getMousePosition/);
  assert.match(connect,/wireMatches\(context\)/);
  const control=bank.split('void showControlMenu(')[1].split('void showFxActions')[0];
  assert.match(control,/action=="SET_FADER"&&sof/);
  assert.match(control,/action!="SET_FADER"\|\|!safe->sof/);
});

test('SVG application input shares the asynchronous worker, never an optimistic source label',()=>{
 const bank=read('src/native_mixer/NativeMixerBank.h');
 assert.match(bank,/menu\.addItem\(appListId,"From Application/);
 assert.match(bank,/target\.strip->identity\(\)==target\.channel/);
 assert.match(bank,/request!=applicationInputRequest/);
 assert.match(bank,/applicationPickerCurrent\(target\)/);
 assert.match(bank,/setProperty\("lease",lease\);request->setProperty\("index",index\)/);
 assert.match(bank,/sendApplicationInput\(target,"applicationInputSelect",lease,choice-1\)/);
 const inputMenu=bank.split('void showPhysicalMenu(')[1].split('void showOutMenu(')[0];
 // Each menu which exposes From Application must dispatch it, including
 // the early logical-only and empty physical inventory paths.
 const logical=inputMenu.split('if(!ext&&anchor&&(stripAnchor||includeInternal)&&matrixInternalSourceEditable(id))')[1].split('auto choices=')[0];
 const empty=inputMenu.split('if(choices.empty()&&wasapi.empty()')[1].split('auto menu=stripAnchor?')[0];
 assert.match(logical,/addApplicationSource\(menu\)[\s\S]*?handleApplicationInputMenuChoice\(choice,[\s\S]*?if\(choice>3/);
 assert.match(empty,/addApplicationSource\(menu\)[\s\S]*?handleApplicationInputMenuChoice\(choice,/);
 assert.equal((inputMenu.match(/handleApplicationInputMenuChoice\(/g)||[]).length,3);
 assert.match(bank,/bool handleApplicationInputMenuChoice[\s\S]*?applicationPickerCurrent\(target\)[\s\S]*?sendApplicationInput\(target,choice==appListId/);

 assert.match(main,/routingBank\(\)\.receiveApplicationInput\(event,payload\)/);
 assert.match(main,/if\(action=="applicationInputList"\|\|action=="applicationInputSelect"\|\|action=="applicationInputStop"\)/);
 assert.doesNotMatch(bank,/source\s*=\s*labels/);
});

test('Browser ribbon is contextual and music sources reuse the existing runtime',()=>{
  const workspace=read('src/browser/NativeBrowserWorkspace.h');
  assert.match(native,/return \{&mixerTab,&browserTab,&ioTab,&fxTab,&routingTab,&scenesTab,&playerTab,&recordTab,&dlmsTab\}/);
  assert.match(native,/browserViewport\.setVisible\(show&&i==Workflow::browser\)/);
  assert.match(native,/browserToggle\.onClick=\[this\]\{[\s\S]*?onBrowser\(0\);/);
  assert.match(main,/browserHost_->openShortcut\(url\)/);
  assert.match(host,/pending_==Intent::shortcut\)workspace_\.openShortcut\(pendingShortcut_\)/);
  assert.match(workspace,/if\(currentUrl==url\)showSavedPage\(true\)/);
  assert.match(native,/quickPlayer\.onClick=\[this\]\{if\(nativeActive\(\)\)showMixerWorkflow\(Workflow::player\);/);
});

test('SoundPad keyboard shortcuts are native, pad-scoped, and use the existing registry',()=>{
  const strip=read('src/native_mixer/NativeSoundPadStrip.h');
  assert.match(strip,/Assign hotkey/);
  assert.match(strip,/view!=safe->presentation/);
  assert.match(strip,/now.getProperty\("generation",\{\}\)==gen/);
  assert.match(strip,/safe->pageIndex\(\)!=id\/10/);
  assert.match(main,/strip\.editShortcut=\[this\]\(int pad,const juce::String& title\)\{return nativeSoundPadShortcut\(pad,title\);/);
  const edit=main.split('std::unique_ptr<juce::Component> nativeSoundPadShortcut')[1].split('void bindNativeSoundPadStrip')[0];
  assert.match(edit,/scope="APP";mapping\.operation="TRIGGER_SOUND_PAD";mapping\.pad=pad/);
  assert.match(edit,/soundPad_\.bankRevision\(\)!=bankRevision/);
  assert.match(edit,/registerNativeHotkey\(Registry::encode\(next\)\)/);
  assert.doesNotMatch(edit,/browser_|hotkeyTriggerRequest|soundPadTrigger/);
});

test('Routing Matrix defaults to signal crosspoints and separates physical patching',()=>{
 const panel=read('src/native_mixer/NativeRoutingMatrix.h');
 const cross=read('src/native_mixer/NativeCrosspointMatrix.h');
 const pins=read('src/native_mixer/NativePhysicalPinMatrix.h');
 assert.match(panel,/setView\(1\)/);
 assert.match(panel,/Hardware patch/);
 assert.match(cross,/addColumn\("FROM \/ TO"/);
 assert.match(cross,/navigatorLinks\(row\.id\)/);
 assert.match(cross,/NavigatorLink::feedback\)\s*row\.cells\[i\]=CrosspointFace::feedback/);
 assert.match(cross,/source->out==destinations\[i\]\)\{row\.cells\[i\]=CrosspointFace::blocked/);
 assert.match(cross,/safe->bank\.crosspoint\(from,to,primary,ep,w,r,rr\)/);
 assert.match(pins,/inputSide\.onClick=\[this\]\{selectSide\(false\);\};outputSide\.onClick=\[this\]\{selectSide\(true\);\}/);
 assert.match(pins,/safe->bank\.openPinCrosspoint/);
 assert.doesNotMatch(panel,/openSelectedAudioDevice|setMonitorEnabled/);
});

test('Patch Matrix axes are presentation-only and share the approved gray chassis and close button',()=>{
 const shared=read('src/native_mixer/NativePatchAxisHighlight.h');
 const route=read('src/native_mixer/NativeRoutingMatrix.h');
 const cross=read('src/native_mixer/NativeCrosspointMatrix.h');
 const pins=read('src/native_mixer/NativePhysicalPinMatrix.h');
 assert.match(shared,/return pointer\.valid\(\)\?pointer:keyboard/);
 assert.match(shared,/rowLit\(cell\.row\)\|\|columnLit\(cell\.column\)/);
 assert.match(shared,/focusGained[\s\S]*?keyboardAt\(cell\)/);
 assert.doesNotMatch(shared,/engine_|onIntent|send\(/);
 assert.match(cross,/bindAxis\(axes,row,column\)/);
 assert.match(pins,/bindAxis\(axes,row,column\)/);
 assert.match(route,/bank\.routingArtwork\(\)\.drawUtilityMetal\(g,a\)/);
 assert.match(route,/armix::ui::FloatingCloseButton close/);
});

test('SVG hardware patch commits the exact selected input pin directly to the canonical source owner',()=>{
 const nativeBank=read('src/native_mixer/NativeMixerBank.h');
 assert.match(nativeBank,/if\(!output\)\{[\s\S]*?\(void\)commitMatrixInput\(id,pin,epoch,workspace,revision,roster,true\);\s*return;\s*\}\s*showPhysicalMenu\(id,true/);
 assert.match(nativeBank,/const bool stereo=!singlePhysicalPin&&/);
 assert.match(nativeBank,/c\.mode==\(stereo\?"STEREO":"MONO"\)/);
 assert.doesNotMatch(nativeBank,/uniquePhysicalPick/);
 assert.match(nativeBank,/physical\.begin\(projection,physicalSnapshot,id,false,choice,now\(\)\)/);
 assert.match(nativeBank,/if\(!output\|\|\(bus!="MAIN"&&bus!="MONITOR"\)\)return;/);
 assert.match(main,/engine_\.patchNativeInputSource\(/);
});

test('Player uses the existing native transport and compact tabs retain menu access',()=>{
  assert.doesNotMatch(native,/if\(workflow==Workflow::player\)dispatchAudioIo\("nativeAuxPlayer"\)/);
  assert.match(native,/playerTransportButtons\(\)\{return \{&playerPrevious,&playerToggle,&playerStop,&playerNext\}/);
  assert.match(native,/&showBrowse,&playerOpen,&playerQueue,&dlmsCrossover/);
  assert.match(native,/for\(auto\* key:playerTransportButtons\(\)\)key->setVisible\(show&&i==Workflow::player\)/);
  assert.match(native,/for\(auto\* button:ribbonButtons\(\)\)if\(currentWorkflow!=Workflow::fx&&currentWorkflow!=Workflow::scenes&&button->isVisible\(\)\)\{[\s\S]*?button->setBounds\(tools.removeFromLeft\(width\)\)/);
  assert.match(main,/if\(action=="nativeAuxPlayer"\)\{openNativePlayer\(\);return;\}/);
  assert.match(native,/compactWorkflows=!showWideWorkflows\(available\)/);
  assert.match(native,/!compactWorkflows\|\|workflow==Workflow::mixer\|\|workflow==Workflow::audioIo\|\|\s*workflow==Workflow::browser\|\|workflow==lastCompact/);
  for(const [id,label] of [[19,'Effects'],[20,'Routing'],[21,'Scenes']])
    assert.ok(native.includes('menu.addItem('+id+',"'+label+'"'));
  assert.match(native,/quickPlayer\.onClick=\[this\]\{if\(nativeActive\(\)\)showMixerWorkflow\(Workflow::player\);/);
});

test('Browser and Mixer status bars share a shell-space band independent of mixer zoom',()=>{
  const browser=read('src/browser/NativeBrowserWorkspace.h');
  const geometry=read('src/native_mixer/MixerRibbonGeometry.h');
  assert.match(geometry,/mixerStatusBarHeight=20/);
  assert.match(browser,/removeFromBottom\(mixerStatusBarHeight\)/);
  assert.match(browser,/getHeight\(\)-mixerStatusBarHeight/);
  assert.match(native,/mixerArea\.withTrimmedBottom\(std::min\(mixerArea\.getHeight\(\),mixerStatusBarHeight\)\)/);
  assert.match(native,/native\.routingBank\(\)\.drawStatusFooter\(g,mixerFooterBounds,buildVersion\(\)\)/);
  assert.match(native,/int\(std::floor\(bodyWithoutFooter\.getHeight\(\)\/scale\)\)/);
});

test('Titlebar shortcuts light their own glyph while pressed without changing their actions',()=>{
  const shortcut=native.split('class Shortcut final:public juce::TextButton')[1].split('juce::TextButton mode')[0];
  assert.match(shortcut,/const bool lit=down&&isEnabled\(\)/);
  assert.match(shortcut,/if\(lit\)\{[\s\S]*?accent\.withAlpha\(\.60f\)/);
  assert.match(shortcut,/g.setColour\(lit\?accent\.interpolatedWith\(juce::Colours::white,\.60f\)/);
  assert.match(native,/quickSoundPad\.setToggleable\(true\)/);
  assert.match(native,/for\(auto\* caption:captionButtons\(\)\)caption->useNeonPressedFace\(true\)/);
});

test('mixer context menus request a transparent peer, paint an opaque fallback and retain JUCE interactions',()=>{
  const look=read('src/native_mixer/NativeSvgMenu.h');
  const bank=read('src/native_mixer/NativeMixerBank.h');
  const pad=read('src/native_mixer/NativeSoundPadStrip.h');
  assert.match(look,/transparentContext\(contextWidth!=0&&juce::Desktop::canUseSemiTransparentWindows\(\)\)/);
  assert.match(look,/setColour\(juce::PopupMenu::backgroundColourId,\s*transparentContext\?juce::Colours::transparentBlack:juce::Colour\(body\)\)/);
  assert.match(look,/if\(!transparentContext\)g.fillAll\(juce::Colour\(0xff171f24\)\)/);
  assert.match(look,/if\(contextWidth\) return armix::ui::EmbeddedInterLookAndFeel::cssSize\(12\.f\)/);
  assert.match(look,/juce::DropShadow\(juce::Colours::black\.withAlpha\(\.36f\),7,\{0,5\}\)/);
  assert.match(look,/contextDown\?0xff203943:0xff27434f/);
  assert.match(look,/popup\.addMouseListener\(&feedback,true\)/);
  assert.match(look,/event\.eventComponent->repaint\(\)/);
  assert.match(bank,/void showControlMenu\([\s\S]*?auto menu=makeContextSvgMenu\(\)/);
  assert.match(bank,/void showConnectMenu\([\s\S]*?auto menu=makeContextSvgMenu\(true\)/);
  assert.match(bank,/withTargetScreenArea\(\{at.x,at.y,1,1\}\)/);
  assert.match(pad,/void showMoreMenu\([\s\S]*?auto menu=makeSoundPadContextMenu\(\)/);
});

test('SVG Performance Check carries the exact strip or FX instance to the existing monitor',()=>{
  const bank=read('src/native_mixer/NativeMixerBank.h');
  const scope=bank.split('void openScopedPerformance(')[1].split('void showControlMenu(')[0];
  assert.match(scope,/!projection\.admitted/);
  assert.match(scope,/setProperty\("channelId",decimalText\(id\)\)/);
  assert.match(scope,/setProperty\("instanceId",instance\)/);
  assert.match(scope,/setProperty\("workspaceGeneration",decimalText\(projection\.workspace\)\)/);
  assert.match(bank,/identity&&n==performanceItem\)\{safe->openScopedPerformance\(id\)/);
  assert.match(bank,/effects\[action\.slot\]\.instance!=action\.instance\)return;\s*if\(action\.op=="PERFORMANCE_SLOT"\)\{safe->openScopedPerformance\(c->id,action\.instance\)/);
  assert.match(main,/action=="nativeAuxPerformance"\)\{openPerformanceWindow\(request\)/);
  assert.match(main,/!nativePerformanceWindow_->panel\.busy\(\)\)\{\s*performanceWindowScope_=scope;\s*nativePerformanceWindow_->panel\.setScope\(scope\)/);
});

test('portable SVG mixer and channel file workflows report verified saves',()=>{
  const bank=read('src/native_mixer/NativeMixerBank.h');
  const chooser=main.split('void chooseMixerFile(')[1].split('// Versioned setlist')[0];
  const receipt=main.split('void emitMixerSessionAck(')[1].split('void finishMixerFileSave(')[0];
  assert.match(chooser,/start,"\*\.smix",true,false,this\)/);
  assert.match(chooser,/file\.withFileExtension\("\.smix"\);[\s\S]*?if\(file\.exists\(\)\)[\s\S]*?!file\.hasFileExtension\("\.smix"\)/);
  assert.match(receipt,/const auto message=pending\?[\s\S]*?Saving [\s\S]*?Saved /);
  assert.match(bank,/rackFileOptions\{\{[\s\S]*?"SAVE".*?"OPEN".*?"INSERT"/);
  const control=bank.split('void showControlMenu(')[1].split('void showFxActions')[0];
  assert.match(control,/rackReady\(\)&&FxRackFileIntent::allows\(projection,\*channel,op\)/);
  assert.match(control,/safe->matchesFxContext\(context\)\)\s*safe->startRackFile\(id,rackFileOptions\[i\]\.second,0,\{\}\)/);
});

test('Browser X pauses explicitly; ribbon Show/Hide preserves retained playback',()=>{
  const work=read('src/browser/NativeBrowserWorkspace.h');
  const runtime=read('tools/browser-source-probe/cef_workspace_win.cpp');
  assert.match(work,/if\(muted\)\{audioIntentSent_=false;session\.pausePageMedia\(\);\}/);
  const toggle=work.split('void toggle(bool requestAudio=true)')[1].split('bool hasRetainedPage()')[0];
  assert.match(toggle,/if\(model\.visible\)\{hide\(\);return;\}/);
  assert.match(toggle,/if\(requestAudio\)\{showCurrentPage\(\);return;\}/);
  assert.match(toggle,/if\(!retained\)\{\s*panel_\.showSavedPage\(false\)/);
  assert.doesNotMatch(toggle,/setPresentationMuted|hideAndMute|pausePageMedia|onAudioCancelled/);
  assert.match(work,/if\(requestAudio&&!audioIntentSent_\)\{[\s\S]*?session\.setPresentationMuted\(false\)/);
  assert.match(work,/if\(!\(ready&Mail::pauseMediaProtocol\)\)/);
  assert.match(work,/event\.op=Mail::Op::pauseMedia;\s*if\(m->push\(event\)\)pendingMediaPause_=false/);
  assert.doesNotMatch(work.match(/void suspendDockPresentation\(\).*\n/)[0],/pause|mute|cancelAudio/i);
  assert.match(runtime,/case O::pauseMedia:pausePageMedia\(b\);break;/);
  assert.match(runtime,/SetChromeColorScheme\(CEF_COLOR_VARIANT_DARK,0\)/);
  const script=runtime.match(/R"JS\(([\s\S]*?)\)JS"/)[1];
  const audio={paused:false,currentTime:42,pause(){this.paused=true;}};
  const video={paused:false,currentTime:7,pause(){this.paused=true;}};
  const alreadyPaused={paused:true,pause(){assert.fail('do not re-pause inactive media');}};
  runInNewContext(script,{document:{querySelectorAll(selector){
    assert.equal(selector,'video,audio');
    return [audio,video,alreadyPaused];
  }}});
  assert.equal(audio.paused,true);assert.equal(audio.currentTime,42);
  assert.equal(video.paused,true);assert.equal(video.currentTime,7);
});

test('DLMS tuning spans the full workspace without pausing or changing browser preference',()=>{
  const dlms=read('src/lms/NativeDlmsWorkspace.h');
  const work=read('src/browser/NativeBrowserWorkspace.h');
  assert.match(dlms,/focus_=!focus_;rebuild\(\);repaint\(\);if\(onTuningFocusChanged\)onTuningFocusChanged\(\)/);
  assert.match(main,/dlmsWorkspaceActive_&&dlmsWindow_&&dlmsWindow_->tuningFocused\(\)/);
  const tuning=host.split('workspace_.setTuningOcclusion(tuning);')[1].split('if(editor)')[0];
  assert.match(tuning,/g\.mixer=\{0,0,area\.getWidth\(\),area\.getHeight\(\)\};\s*workspace_\.suspendDockPresentation\(\)/);
  assert.doesNotMatch(tuning,/pause|mute|cancelAudio|workspace_\.close|workspace_\.hide/i);
  assert.match(work,/floating_&&\(foregroundOccluded_\|\|tuningOccluded_\)/);
});

test('SoundPad opens one editor with direct actions and the approved palettes',()=>{
  const strip=read('src/native_mixer/NativeSoundPadStrip.h');
  const pop=read('src/native_mixer/NativeSoundPadEditPopover.h');
  const vm=read('site/preview-v2/assets/soundpad-view-model.js');
  assert.match(strip,/openPadEditor\(page\*10\+i,at\)/);
  for(const label of ['Choose audio file','Record sound','Loop play','Pad volume','Icon','Color','Default color'])
    assert.ok(pop.includes('"'+label+'"'),label);
  for(const action of ['soundPadLoad','soundPadRecord','soundPadRename','soundPadIcon','soundPadColor','soundPadLoop','soundPadGain'])
    assert.ok(pop.includes('"'+action+'"'),action);
  assert.match(pop,/panelUtilityAction\(b\)/);
  assert.match(pop,/updateRecording\(int recordPad,bool saving\)/);
  for(const name of ['Latch','Pause','Replay','Play'])assert.ok(pop.includes('{"'+name+'"'));
  assert.match(pop,/dispatch\("soundPadPlaybackStyle",i\)/);
  assert.match(pop,/dispatch\("soundPadLoop",!loop.getToggleState\(\)\)/);
  assert.match(pop,/stop.onClick=\[this\]\{dispatch\("soundPadStop"\);/);
  assert.match(pop,/confirm.addItem\(1,"Clear this pad"\)[\s\S]*?dispatch\("soundPadClear"\)/);
  for(const [name,web] of [['soundPadDefaultColours','palette'],['soundPadSwatches','swatches']]){
    const quoted=pop.split(name+'{')[1].split('}')[0];
    const expected=vm.split(web+'=Object.freeze([')[1].split(']')[0];
    assert.deepEqual(quoted.match(/"#[0-9a-f]+"/g),expected.match(/"#[0-9a-f]+"/g));
  }
  assert.match(pop,/std::array<Tile,32> icons,colours/);
  assert.match(main,/files.size\(\)==1[\s\S]*?soundPad_\.load/);
});

test('SoundPad one-pad editor is visibly anchored to the actual cap',()=>{
  const strip=read('src/native_mixer/NativeSoundPadStrip.h');
  const pop=read('src/native_mixer/NativeSoundPadEditPopover.h');
  assert.match(strip,/openPadPopover\(std::move\(editor\),caps\[std::size_t\(id%10\)\].getScreenBounds\(\)\)/);
  assert.match(strip,/setArrowSize\(9.f\)/);
  assert.match(strip,/updatePosition\(padScreen,screen->userBounds.getLargestIntegerWithin\(\)\)/);
  assert.match(pop,/fillEllipse\(dot\)/);
  assert.match(pop,/setSize\(342,476\)/);
  assert.doesNotMatch(pop,/MAIN mix|Recording source:/);
  assert.match(pop,/clear.setBounds\(footer.removeFromRight\(28\)\)/);
});


test('SoundPad contour is filled and stroked as one JUCE bubble',()=>{
  const pop=read('src/native_mixer/NativeSoundPadEditPopover.h');
  assert.match(pop,/using SoundPadCalloutLook=NativeAnchoredCalloutLook;/);
  const face=read('src/native_mixer/NativeAnchoredCalloutLook.h');
  assert.match(face,/fillPath\(outline\)/);assert.match(face,/strokePath\(outline,/);
  assert.match(face,/if\(cachedShadow.isNull\(\)\)\{/);
  assert.match(face,/drawForPath\(underlay,outline\)/);
  assert.match(face,/drawImageAt\(cachedShadow,0,0\)/);
  assert.doesNotMatch(face,/drawPopupChassis|drawRect|drawLine/);
});

test('Suno shortcut uses the retained internal Browser and remains reachable at compact widths',()=>{
  const shell=read('src/native_mixer/NativeMixerPilotWindow.h');
  assert.match(shell,/BrowserServiceButton browserSuno\{"Suno",officialSunoShortcutIcon\(\)\}/);
  assert.match(shell,/https:\/\/cdn-o.suno.com\/favicon.ico/);
  assert.match(shell,/std::array<const char\*,5> browserShortcuts\{[\s\S]*?"https:\/\/suno.com\/"\}/);
  assert.match(shell,/return \{&browserToggle,&browserYouTube,&browserSpotify,&browserSoundCloud,&browserApple,&browserSuno,&browserPlayPause\}/);
  assert.match(shell,/std::array<int,7> widths\{132,mixerRibbonControlHeight,98,96,116,113,82\}/);
  assert.match(shell,/onBrowserShortcut\(browserShortcuts\[i\]\)/);
  assert.match(shell,/browserViewport.setScrollBarsShown\(false,true/);
});

test('Browser brand glyph and caption share a centered group on the original glass face',()=>{
  const shell=read('src/native_mixer/NativeMixerPilotWindow.h');
  const button=shell.split('class BrowserServiceButton')[1].split('BrowserServiceButton browserYouTube')[0];
  assert.match(button,/TextLayout::getStringWidth\(labelFont,getButtonText\(\)\)/);
  assert.match(button,/iconSize=16,gap=8/);
  assert.match(button,/withSizeKeepingCentre\(width,getHeight\(\)\).translated/);
  assert.match(button,/caption.removeFromLeft\(gap\)/);
  assert.doesNotMatch(button,/armixRibbonIconLeading|10\.f,y/);
});

test('SoundPad segments use the persisted mode and a dedicated horizontal volume row',()=>{
 const pop=read('src/native_mixer/NativeSoundPadEditPopover.h');
 const bank=read('src/NativeSoundPadBank.h'),controller=read('src/NativeSoundPadController.h');
 assert.match(pop,/styleKeys\(\).*return \{&latch,&pause,&replay,&play\}/);
 assert.match(pop,/gain.setBounds\(innerRow\(178,28\).withTrimmedLeft\(volumeLabelWidth\+gap\)\)/);
 assert.match(bank,/getProperty\("playbackStyle",int\(PlaybackStyle::replay\)\)/);
 assert.match(bank,/setProperty\("playbackStyle",int\(p.style\)\)/);
 assert.match(controller,/soundPadTrigger\(i,p.generation,p.gain,p.loop,p.style\)/);
});

test('native header shares one caption and right-click owner selection leaves routing authority alone',()=>{
  const tab=read('src/native_mixer/NativeWorkflowTab.h'),bank=read('src/native_mixer/NativeMixerBank.h');
  const look=read('src/native_mixer/NativePanelLook.h'),shell=read('src/native_mixer/NativeMixerPilotWindow.h');
  const pad=read('src/native_mixer/NativeSoundPadStrip.h');
  for(const source of [tab,bank,look,shell])assert.match(source,/EmbeddedInterLookAndFeel::mixerHeaderCaption\(\)/);
  assert.match(bank,/if\(e.mods.isPopupMenu\(\)&&onVisualSelect\)onVisualSelect\(channel.id\)/);
  assert.match(bank,/soundPad->setVisualSelected\(true\)/);
  assert.match(pad,/const auto c=p.getCentre\(\)/);
  assert.match(shell,/browserToggle.setTitle\(caption\)/);
});

test('Record is a native workflow tab sharing the existing Audio Editor body',()=>{
  const shell=read('src/native_mixer/NativeMixerPilotWindow.h');
  const tabs=read('src/native_mixer/NativeWorkflowTab.h');
  const main=read('src/Main.cpp');
  assert.match(tabs,/dlms, record/);
  assert.match(shell,/recordTab\{"Record",Workflow::record\}/);
  assert.match(shell,/&playerTab,&recordTab,&dlmsTab/);
  assert.match(shell,/selectWorkflow\(Workflow::record\);\s*onBodyWorkspace\(BodyWorkspace::record\)/);
  assert.match(main,/if\(panel==Panel::record\)\{\s*ensureAudioEditor\(\);\s*setAudioEditorPlacement\(Placement::full\)/);
  assert.match(main,/nativeMixerHost_->recordClosed\(\)/);
});

test('compiled Browser handles explicit clicks with missing runtime without polling disk on startup ticks',()=>{
  const nativeBrowserSetup=main.split('browserHost_->onAudioCancelled=[this]')[1]
    .split('setContentNonOwned(browserHost_.get(),false);')[0];
  assert.match(nativeBrowserSetup,
    /if\(armix::browser::WebViewBrowserHost::compiledIn\(\)\)\{[\s\S]*?nativeMixerHost_->browserMenuLabel=\[this\]\{return browserHost_->browserMenuLabel\(\);\};[\s\S]*?nativeMixerHost_->onBrowser=\[this\]/);
  assert.doesNotMatch(main,/browserHost_&&armix::browser::WebViewBrowserHost::featureAvailable\(\)&&browserMixerReady/);
  assert.match(host,/if\(startupRestoreRequested_\)return;\s*startupRestoreRequested_=true;\s*if\(!compiledIn\(\)\)return;/);
  assert.match(host,/if\(!featureAvailable\(\)\)\{[\s\S]*?if\(intent!=Intent::restore\)\{[\s\S]*?workspace_\.showLocalLanding\("BrowserRuntime is missing\./);
});

test('native IN preserves the Browser source capability after an explicit detach',()=>{
  const patch=read('src/native_mixer/NativePhysicalPatch.h');
  const choices=patch.split('mixerInputChoices(')[1].split('mixerMainOutLabel')[0];
  assert.ok(choices.includes('if(s.getProperty("browserSourceSupported",{})==juce::var(true))'));
  assert.ok(choices.includes('choices.push_back({"Browser Audio","BROWSER",-1,-1});'));
  assert.ok(patch.includes('decimalId(source.getProperty("sourceId",{}))!=armix::browser::sourceId'));
  assert.ok(main.includes('browserHost_&&armix::browser::WebViewBrowserHost::compiledIn());'));
  const automatic=main.split('void queueBrowserMedia(')[1].split('void requestAutomaticMain')[0];
  assert.ok(automatic.includes('if(browserManualDetachWorkspace_==workspaceGeneration_)return;'));
  const intent=main.split('if(action=="routingNativeSourcePatch")').at(-1).split('if(action=="routingNativeBusCreate"')[0];
  assert.ok(intent.includes('!browserSource&&engine_.browserInputChannel()==target'));
  assert.ok(intent.includes('if(result.accepted)observeManualBrowserPatch(browserSource,replacedBrowser);'));
});

test('Browser Assistant narrates only a newly assigned canonical rendered input',()=>{
  const router=read('src/LiveDryRoutingLab.h');
  const lookup=router.split('juce::String verifiedNativeMediaChannelName(')[1].split('struct ApplicationRestoreLease')[0];
  for(const contract of ['current<rev','nativeTopologyMatches(ep,current)','renderedNativeRevision()!=current','nativePlayerSource(deck)!=id','row->name'])
    assert.ok(lookup.includes(contract));
  const service=main.split('void serviceBrowserMediaIntent(){')[1].split('void requestAutomaticMain(')[0];
  assert.match(service,/!priorBrowserChannel\.value&&result\.created\.value&&result\.pcmRevision/);
  assert.match(service,/receipt\.workspace!=workspaceGeneration_/);
  assert.match(service,/browserManualDetachWorkspace_==workspaceGeneration_/);
  assert.match(service,/verifiedBrowserChannelName\(receipt\.channel,receipt\.epoch,receipt\.revision\)/);
  assert.match(service,/name\.isNotEmpty\(\)&&nativeMixerHost_->browserRouteSpeech\(name\)/);
  assert.match(native,/if\(!smartIoToast\.canNarratePassive\(\)\)return false/);
  const passive=read('src/native_mixer/NativeSmartIoToast.h')
    .split('bool canNarratePassive() const noexcept {')[1].split('\n    }')[0];
  // Passive narration must not cover a pending SoundPad, ad filter or vocal response.
  assert.match(passive,
    /return isVisible\(\)&&!dismissed&&!languagePending&&\s*\(\(phase==Stage::standby&&!hasActions\(\)\)\|\|isNarration\(phase\)\)/);
});

test('Browser has an immediate startup face and only presents copied READY frames',()=>{
  const browser=read('src/browser/NativeBrowserWorkspace.h');
  const face=browser.split('enum class Face { idle, loading, page, failed }')[1].split('class NativeBrowserWorkspace')[0];
  assert.match(browser,/!Mail::load\(m->ready\)\|\|!Mail::load\(m->heartbeat\)[\s\S]{0,80}tryFrame\(\)/);
  assert.match(face,/active&&image_\.isValid\(\)&&session_\.hasFirstWebsiteFrame\(\)\?Face::page/);
  assert.match(face,/active\|\|session_\.reopenPending\(\)\|\|status=="Preparing Browser"\?Face::loading/);
  assert.match(face,/retry_\.setVisible\(face_==Face::failed\)/);
  assert.match(browser,/viewport\.onRetry=\[this\]\{reloadPage\(\);\}/);
  assert.match(browser,/clipRegionIntersects\(startupRail\(\)\)/);
  assert.match(browser,/SPI_GETCLIENTAREAANIMATION/);
  assert.match(face,/loadAge\(\)>=6000u[\s\S]*?slowLoading_=true[\s\S]*?if\(motionEnabled_\)repaint\(startupRail\(\)\)/);
  assert.match(browser,/Taking longer than usual/);

});

test('Local landing is independent of BrowserRuntime and dissolves on copied content',()=>{
  const browser=read('src/browser/NativeBrowserWorkspace.h');
  const host=read('src/browser/WebViewBrowserHost.h');
  const paint=browser.split('void paint(juce::Graphics& g)override{')[1].split('void resized()')[0];
  const landing=read('src/browser/BrowserLandingView.h');
  const policy=read('src/browser/BrowserLandingPresentation.h');
  const cmake=read('CMakeLists.txt');
  assert.match(landing,/arsonmix256_png[\s\S]*?Your live sound\.[\s\S]*?Under your control\.[\s\S]*?consoleoverview960_jpg/);
  assert.match(cmake,/site\/media\/console-overview-960\.jpg/);
  assert.doesNotMatch(landing,/launchURL|WebBrowserComponent|startTimer|loadURL/);
  assert.match(browser,/if\(!firstWebsiteAt_&&\(!website\|\|!armix::browser::hasVisibleWebsiteContent\(m->pixels,w,h\)\)\)[\s\S]*?juce::Image nextImage/);
  assert.match(browser,/if\(!firstWebsiteAt_\)firstWebsiteAt_=observedAt/);
  assert.match(browser,/if\(!runtimeReadyAt_&&ready&&heartbeat\)runtimeReadyAt_=now/);
  assert.match(browser,/Copy Browser startup timing/);
  assert.match(browser,/else if\(face_!=Face::page&&motionEnabled_\)landingFadeSince_=/);
  assert.match(paint,/landingWebsiteOpacity[\s\S]*?paintBrowserLanding[\s\S]*?g\.setOpacity\(websiteAlpha\)/);
  assert.match(policy,/landingDissolveMs=1000/);
  assert.match(host,/workspace_\.showLocalLanding\("Preparing Browser"\)/);
  assert.match(host,/workspace_\.showPreparedPage\(presentation_!=Presentation::nativeMixer\)/);
});

test('Browser-only buffering and receiver scheduling leave the mixer callback free of IPC and waits',()=>{
  const pcm=read('engine/browser/BrowserPcmSource.h');
  const ingress=read('engine/browser/BrowserEngineIngress.h');
  assert.match(pcm,/ClockBridgeSizing::choose\(captureRate,renderRate,[\s\S]*?capacity,defaultTargetMs\)/);
  assert.match(ingress,/ReceiverSchedule schedule;[\s\S]*?if\(!schedule\.wait\(process_,packetReady,playing,backlog\)\)break/);
  assert.match(ingress,/if\(packetReady&&!backlog\)[\s\S]*?WaitForMultipleObjects/);
  assert.match(ingress,/return WaitForSingleObject\(process,5\)==WAIT_TIMEOUT/);
  const render=ingress.split('bool pull(float* l,float* r,int frames)')[1].split('struct Diagnostic')[0];
  assert.doesNotMatch(render,/WaitFor|lock_guard|mailbox|diagnostic\(/);
  const report=main.split('juce::String makeAudioReport()')[1].split('void emitNativeEqSnapshot(')[0];
  assert.match(report,/BROWSER PCM \/ SCHEDULING[\s\S]+IPC dropped[\s\S]+FIFO starvation entries[\s\S]+Longest receiver pump interval/);
});


test('assistant offers ad filtering from the saved OFF preference without opening Browser',()=>{
  const workspace=read('src/browser/NativeBrowserWorkspace.h');
  assert.doesNotMatch(workspace, /adFilterChoiceMade_/);
  assert.match(workspace,/if\(adFilterSnoozeUntil_>juce::Time::getCurrentTime/);
  assert.match(workspace,/panel_.session.running\(\)\?adFilterStatus\(\)==AdFilter::off:\s*!requestedAdFilter\(\)&&installedFilterHint/);
  assert.match(workspace,/adFilterManualOffSnoozeMs=90LL\*1000/);
  assert.match(workspace,/if\(!running\)panel_.session.restoreAdFilterPreference\(true\); \/\/ no CEF launch/);
  assert.match(workspace,/requestedAdFilter\(\)\?0:[\s\S]*?\+adFilterManualOffSnoozeMs/);
  const service=main.split('void serviceBrowserAdFilterAssistant()')[1].split('void serviceBrowserMediaIntent()')[0];
  assert.doesNotMatch(service,/audioSessionActive\(|browserHost_->visible\(|openYouTube|openShortcut/);
  assert.match(service,/!nativeMixerHost_->browserAdFilterOfferVisible\(\)[\s\S]*?if\(dismissed\)browserAdOfferShown_=true;[\s\S]*?browserAdNextCheck_=now\+\(expired\?90'000u:10'000u\)/);
  assert.match(service,/browserAdOfferPresentations_>=2\|\|!canOffer/);
  assert.match(service,/now-browserAdEligibleSince_<2000u/);
  const adOffer=native.split("bool offerBrowserAdFilter(){")[1].split("bool browserAdFilterOfferVisible")[0];
  assert.match(adOffer,/assistantOptionalSlot\(assistantHostShowing\(\)&&!guidedVocal_&&!starterWorkInFlight\(\)&&\s*!audioPanel.isVisible\(\)&&smartIoToast.canOfferBrowserAdFilter\(\)\)/);
  assert.doesNotMatch(adOffer,/nativeActive|assistantContextReady/);
  assert.match(native,/bool starterWorkInFlight\(\)const noexcept\{\s*return assistantMicSetup\|\|\(guidedVocal_&&guidedVocal_->goal\)\|\|karaokeStarter_;/);
  assert.match(read('src/native_mixer/NativeSmartIoToast.h'),/Mau saya bantu kurangi iklan yang mengganggu/);
  assert.match(read('src/native_mixer/NativeSmartIoToast.h'),/return browserAdOffer&&bubbleDismissed/);
});


test('an explicit vocal mode installs after verified routing without waiting for microphone activity',()=>{
  const result=native.split('void guidedVocalResult(')[1].split('juce::String assistantCopy')[0];
  assert.match(result,/!liveGuidedVocalTarget\(\)/);
  assert.match(result,/if\(!success\)\{[\s\S]*?\+\+guidedVocal_->unavailable;\s*advanceGuidedVocal\(\)/);
  assert.match(result,/if\(guidedVocal_->goal\)\{\s*guidedVocal_->phase=GuidePhase::chooseEffect;[\s\S]*?return;\s*\}\s*guidedVocal_->phase=GuidePhase::signal;/);
  const service=native.split('void serviceGuidedVocal(){')[1].split('void highlightAssistant(')[0];
  assert.match(service,/if\(goal\)\{\s*submitGuidedVocal\("insert",GuidePhase::installing\);\s*return;/);
  assert.match(native,/assistantUnpatchedVocalTarget\(p,bank.routingSnapshot\(\)\)/);
  assert.match(main,/unpatched\?assistantUnpatchedVocalTarget\(\*projection,snap\)/);
  assert.match(native,/Efek yang tersedia sudah saya siapkan\. Mic belum tersambung\./);
  const toast=read('src/native_mixer/NativeSmartIoToast.h');
  assert.match(toast,/if\(isNarration\(phase\)\|\|idleInfoCanExpire\(\)\)closeChatBubble\(\);[\s\S]*?phase=Stage::standby;/);
});


test('explicit vocal setup follows the prepared FX with a single verified mic patch',()=>{
  const done=native.split('if(guidedVocal_->step==GuidedVocalFx::done){').at(-1).split('if(!goal&&row->effects.size()')[0];
  assert.ok(done.includes('currentAssistantInput(true)'));
  assert.ok(done.indexOf('stopGuidedVocal(nullptr,nullptr)')<done.indexOf('applyAssistantInput(input,goal,true)'));
  const ack=native.split('void serviceAssistantMicSetup(){')[1].split('void requestAssistantVocal')[0];
  assert.ok(ack.indexOf('assistantMicRouteMatches(snapshot,setup.id,setup.pin)')<ack.indexOf('Input mic sudah saya arahkan'));
  assert.ok(ack.includes('assistantVocalTarget(p,snapshot,assistantMicRackReady_)'));
  const rack=read('src/native_mixer/AssistantVocalRack.h');
  assert.ok(rack.includes('assistantInputSuggestion(p,snapshot)!=strip->id'));
  assert.ok(rack.includes('armix::device::isPhysicalAsioMicOne(label)'));
});

test('Karaoke applies the portable source layout and factory-only levels without opening UI or device',()=>{
  const mode=native.split('void finishAssistantGoal')[1].split('enum class GuidePhase')[0];
  assert.match(mode,/goal==AssistantGoal::karaoke[\s\S]*?scheduleKaraokeStarter\(\)/);
  const service=native.split('void serviceKaraokeStarter(){')[1].split('void finishAssistantGoal')[0];
  assert.match(service,/job.epoch!=p.epoch\|\|job.workspace!=p.workspace/);
  assert.match(service,/assistantKaraokeMediaTarget\(p,state,2,browser\)/);
  assert.match(service,/assistantKaraokeMediaTarget\(p,state,3,pads\)/);
  assert.match(service,/physicalChoiceMatches\(state,row->id,false,browser\)[\s\S]*?SET_INPUT_GAIN",-10[\s\S]*?SET_FADER",0/);
  assert.doesNotMatch(service,/openAudioIo|openNativeSoundPad|triggerSoundPad|setOutputMuted/);
});

test('explicit YouTube shortcuts navigate to the SonKuPik channel, not a retained tab',()=>{
  const shell=read('src/native_mixer/NativeMixerPilotWindow.h');
  const host=read('src/browser/WebViewBrowserHost.h');
  const workspace=read('src/browser/NativeBrowserWorkspace.h');
  assert.match(shell,/browserShortcuts\{\s*"https:\/\/www\.youtube\.com\/@sonkupik"/);
  assert.match(shell,/quickYouTube\.onClick=\[this\]\{openYouTubeChannelShortcut\(\);\}/);
  assert.match(shell,/result==14\)safe->openYouTubeChannelShortcut\(\)/);
  assert.match(shell,/onBrowserShortcut\(browserShortcuts\[i\]\)/);
  const open=shell.split('void openYouTubeChannelShortcut()')[1].split('juce::Label browserTransportReadout')[0];
  assert.match(open,/showMixerWorkflow\(Workflow::mixer\);\s*onBrowserShortcut\(browserShortcuts\.front\(\)\)/);
  assert.doesNotMatch(open,/onBrowser\(1\)|toggleMediaPlayback/);
  assert.match(host,/workspace_\.openShortcut\(url\)/);
  assert.match(workspace,/void openShortcut\(const juce::String& url\)\{\s*if\(currentUrl==url\)showSavedPage\(true\);\s*else navigate\(url\);/);
});

test('Application IN remains discoverable on every source menu path without authorizing unsupported capture',()=>{
  const bank=read('src/native_mixer/NativeMixerBank.h');
  const cell=bank.split('void openRoutingCell(')[1].split('void receiveApplicationInput(')[0];
  assert.match(cell,/if\(column==2\)showPhysicalMenu\(id,false,&anchor,-1,true\)/);
  const menu=bank.split('void showPhysicalMenu(')[1].split('void showOutMenu(')[0];
  const capability=menu.split('const auto addApplicationSource=')[1].split('if(ext&&pin<0')[0];
  assert.match(capability,/support\.isBool\(\)/);
  assert.match(capability,/support!=juce::var\(true\)[\s\S]*?From Application\.\.\. \(requires Windows 11 \/ Server 2022 or later\)",false/);
  assert.match(capability,/!routingReady\(\)\|\|!physicalPatchAdmitted[\s\S]*?From Application\.\.\. \(set up audio output first\)",false/);
  assert.match(capability,/menu\.addItem\(appListId,"From Application\.\.\."\)/);
  assert.equal((menu.match(/addApplicationSource\(menu\)/g)||[]).length,3);
  const current=bank.split('bool applicationPickerCurrent(')[1].split('void showApplicationInputStatus(')[0];
  assert.match(current,/routingReady\(\)&&physicalPatchAdmitted\(projection,physicalSnapshot\)/);
  assert.match(current,/applicationInputAvailable",\{\}\)==juce::var\(true\)/);
});

test('Application IN coalesces overlapping list requests and rejects invalid selection with a receipt',()=>{
 const main=read('src/Main.cpp');
 const input=main.split('void handleApplicationInput(')[1].split('void onAction (')[0];
 const listing=input.split('if(action=="applicationInputList")')[1].split('if(applicationChoiceLease_.isEmpty()')[0];
 // A second picker carries a new frontend request ID. Keep the worker and
 // publish to that latest ID, not a busy failure followed by a stale receipt.
 assert.match(listing,/applicationListRequest_=ApplicationListRequest\{request,mixerSessionId_,target,epoch,revision,roster\};[\s\S]*?if\(applicationListPending_\)return;/);
 assert.match(listing,/std::exchange\(safe->applicationListRequest_,std::nullopt\)[\s\S]*?request=listing->requestId/);
 assert.match(listing,/listing->session!=safe->mixerSessionId_[\s\S]*?nativeTopologyMatches\(listing->epoch,listing->revision,listing->roster\)/);
 assert.match(listing,/applicationChoiceChannel_=listing->channel;[\s\S]*?applicationChoiceSession_=listing->session;[\s\S]*?reply->setProperty\("requestId",request\)/);
 assert.match(input,/applicationChoiceSession_!=mixerSessionId_/);
 assert.match(input,/if\(index<0\|\|static_cast<std::size_t>\(index\)>=applicationChoices_.size\(\)\)\{\s*applicationInputResult\(request,/);
 assert.match(input,/if\(action=="applicationInputStop"\)[\s\S]*?applicationListRequest_.reset\(\);[\s\S]*?applicationChoiceLease_.clear\(\);/);
 assert.doesNotMatch(listing,/Refreshing available applications/);
});


test('Browser PCM demand recovers a missing input independently of the first click',()=>{
  const service=main.split('void serviceBrowserMediaIntent(){')[1].split('void requestAutomaticMain(')[0];
  assert.match(service,/presentationAudioActive\(\)/);
  assert.match(service,/frames>browserMediaObservedFrames_&&!engine_\.browserInputChannel\(\)\.value&&[\s\S]*?browserManualDetachWorkspace_!=workspaceGeneration_&&!browserMediaPending_\)\{\s*queueBrowserMedia\(true\)/);
  assert.match(service,/browserMediaAttempts_=std::min\(browserMediaAttempts_\+1,4u\)/);
  assert.doesNotMatch(service,/Select Browser Audio under IN to retry/);
  assert.match(service,/BROWSER_ROUTE_DEFERRED/);
  assert.match(service,/BROWSER_ROUTE_ACCEPTED/);
});
test('all media sources share the dormant-first allocator; SoundPad hit waits for its exact route',()=>{
  const router=read('src/LiveDryRoutingLab.h');
  const allocator=router.split('NativeBusResult ensureSmartMediaSource')[1].split('NativeBusResult ensureNativePlayerA')[0];
  assert.match(allocator,/!nativeStripDormant\(ep,rev,id\)/);
  assert.match(allocator,/const auto staged=createNativeInputChannel\(ep,rev,rosterRev,name,\s*ProcessingFormat::stereo,false,\{\},0,false,true,valid\)/);
  assert.match(allocator,/if\(staged.accepted\)\{[\s\S]*?return reply;/);
  const hits=main.split('void serviceSoundPadHits()')[1].split('void serviceSoundPadRoute()')[0];
  assert.match(hits,/hit->workspace!=workspaceGeneration_/);
  assert.match(hits,/now>=hit->expires\|\|!soundPad_\.validTriggerRequest/);
  assert.match(hits,/!engine_\.soundPadCanTrigger\(\)/);
  assert.match(hits,/hit.reset\(\);[\s\S]*?soundPad_\.command\("soundPadTrigger",args,true\)/);
});
