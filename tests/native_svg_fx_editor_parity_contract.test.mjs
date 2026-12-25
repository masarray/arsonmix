import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=f=>readFileSync(new URL('../'+f, import.meta.url),'utf8').replace(/\r\n/g,'\n');
const main=read('src/Main.cpp');
test('only noninteractive faceplate background can start host drag',()=>{
  const window=main.split('class PluginEditorWindow final')[1].split('class BuiltinFxDesktopWindow')[0];
  assert.match(window,/event\.eventComponent==ownedEditor_\.get\(\)&&event\.y>=0&&event\.y<unhandledCaptionHeight\(\)/);
  assert.equal((window.match(/event\.source\.getScreenPosition\(\)\.roundToInt\(\)/g)||[]).length,2);
  for(const [name,height] of [['de_ezzer::NativeEditor',38],['AutoDuckerNativeEditor',39],['LimiterNativeEditor',39],['LegacyEnhancerNativeEditor',51]])
    assert.ok(window.includes(name+'*>(editor))return '+height));
  assert.match(window,/if\(enhancerFaceplate_&&editor\)return editor->getHeight\(\)/);
  assert.match(window,/if\(enhancerFaceplate_\)\{[\s\S]*?nativeCaptionDrag_\.end\(\);[\s\S]*?postPopupCaptionMove[\s\S]*?return;/);
  // V2's opaque native HWND now uses a cached artwork silhouette. A
  // move may coalesce a DPI/peer change, but must never synchronously
  // rebuild the PNG region or reset the window while dragging.
  const moved=window.match(/void moved\(\) override \{([^\n]*)\}/)?.[1];
  assert.ok(moved);
  assert.match(moved,/juce::DocumentWindow::moved\(\);/);
  assert.match(moved,/triggerAsyncUpdate\(\)/);
  assert.doesNotMatch(moved,/refreshHardwareFaceplateRegion|clipHardware|setBounds|setSize|repaint/);
  assert.match(window,/void handleAsyncUpdate\(\) override \{[\s\S]*?if\(enhancerFaceplate_&&isShowing\(\)\)refreshHardwareFaceplateRegion\(\)/);
  const face=read('src/NativeFxFaceplateWindow.h');
  assert.match(face,/if\(hwnd!=artworkPeer_\|\|pixels!=artworkPixels_\)\{\s*artworkRects_=hardwareArtworkRegion\(hardwareArtwork_,pixels.width,pixels.height\);\s*artworkPeer_=hwnd;artworkPixels_=pixels;artworkApplied_=false;\s*\}/);
  assert.match(face,/if\(!artworkApplied_&&!artworkRects_\.empty\(\)\)\s*artworkApplied_=win32::clipHardwareArtworkWindow/);
  assert.match(window,/mouseUp\(const juce::MouseEvent& event\) override \{\s*nativeCaptionDrag_\.end\(\)/);
  const eq=read('engine/builtin_fx/dynamic_eq/DynamicEqEditor.h');
  assert.match(eq,/rect\(9,9,942,36\)\.contains\(p\)&&!headerCommandAt\(p\)/);
  // JUCE child hit targets consume button clicks before parent caption drag.
  assert.match(eq,/addAndMakeVisible\(power_\);power_\.setComponentID\("dynamic-eq\.power"\)/);
  assert.match(eq,/addAndMakeVisible\(close_\);[^;]+;close_\.setComponentID\("dynamic-eq\.close"\)/);
  assert.match(eq,/power_\.onClick=\[this\]\{[\s\S]*?togglePower\(\);\s*\};/);
  assert.doesNotMatch(eq,/command==\d+\)togglePower\(\)/);
});
test('popup Power writes the same durable logical rack intent, not a detached processor setting',()=>{
  const writer=main.split('bool submitLogicalSlotPower(')[1].split('void bindLogicalEditorRackPower')[0];
  for(const token of ['SET_FX_SLOT_BYPASS','workspaceToken','insertId','baseRevision','handleLogicalMixerIntent'])
    assert.ok(writer.includes(token));
  assert.match(main,/bindLogicalEditorRackPower\(\*preparedView,logicalVendorEditor_->processor\.get\(\)\)/);
  assert.match(main,/h\.power=\[this,get\]\(bool bypass\)\{return setLogicalEditorFxPower\(get\(\),bypass\);\}/);
  assert.match(main,/p->canPower&&submitLogicalSlotPower\(state->insert,bypass\)/);
  const de=read('engine/builtin_fx/de_ezzer/DeEzzerNativeEditor.h');
  assert.match(de,/if\(writePower_\)\{[\s\S]*?state\.valid&&!state\.rack&&!state\.global\)\(void\)writePower_\(!state\.slot\)/);
});
test('native FIELD docs and diagnostic do not require WebView2 for a matching native executable',()=>{
  const s=read('installer/ArSonMixStartupDiagnostics.ps1');
  assert.match(s,/exeSha256 -ieq \$exeSha[\s\S]*?NO_WEBVIEW2_RUNTIME[\s\S]*?\$requiresWebView = \$false/);
  assert.match(s,/\$requiresWebView -and \(-not \$webViewHealthy/);
  assert.match(s,/\$SafeWebViewProfile -and \$exe -and \$requiresWebView/);
  assert.match(read('scripts/package_native_windows.ps1'),/if \(\$NativeSvgField\) \{"docs\/NATIVE_SVG_FIELD_README.md"\} else \{"README.md"\}/);
});

test('native splash waits for the real mixer workspace and PFL still paints without MON',()=>{
  const source=readFileSync('src/Main.cpp','utf8').replace(/\r\n/g,'\n');
  const bank=readFileSync('src/native_mixer/NativeMixerBank.h','utf8');
  assert.doesNotMatch(source,/NATIVE_STARTUP_SHELL_READY/);
  assert.match(source,/const bool ready = workspaceAvailable && nativeStartupWorkspaceStaged_ && !startupIsolatedRestorePending_/);
  assert.match(source,/const bool graceExpired = [^;]* >= 8000u/);
  assert.match(source,/if \(ready \|\| graceExpired\)\s*\{\s*startupPresentationReleased_ = true/);
  assert.match(source,/nativeStartupWorkspaceStaged_ = mixerSessionStartupInspected_[^;]*visibleStrips\(\) > 0/);
  assert.match(source,/nativeGuiReady_&&nativeMixerHost_&&mixerWindowPresented_/);
  assert.match(bank,/pfl\.setAcceptedFace\(p\.pflRequested==c\.id\?KeyFace::on:KeyFace::off\)/);
  assert.match(bank,/pfl\.setIntentAvailable\(p\.allows\(c,"SET_PFL"\),holdMissingPflFace&&sameChannel&&c\.known\)/);
  assert.match(bank,/holdMissingPflFaces=pending&&MixerIntentGate::sendFaceEdit\(pending->op\)&&\s*projection\.admitted&&p->admitted&&!p->pflSelectable/);
  assert.match(bank,/if\(op=="SET_PFL"\)\{\s*const auto\* c=projection\.find\(id\);\s*if\(!c\|\|!projection\.allows\(\*c,op\)\)return;/);
  assert.match(read('src/native_mixer/MixerHardwareArtwork.h'),/void setIntentAvailable\(bool available,bool holdRestingFace=false\)\s*\{[^}]*holdRestingFace_[^}]*\}[\s\S]*?setEnabled\(available\)/);
});

test('8D SonKu and default native FX captions use the same accepted Power face',()=>{
  const stem='engine/builtin_fx/';
  const painter=read('src/FxCaptionPower.h');
  const control=read('src/FxCaptionPowerControl.h');
  const sonku=read('src/SonKuFlagshipV2Skin.h');
  const close=read('src/ArSonFloatingCloseButton.h');
  assert.match(close,/iconExtent=22\.f/);
  assert.match(close,/const auto extent=juce::jmin\(iconExtent,juce::jmin\(hit\.getWidth\(\),hit\.getHeight\(\)\)-2\.f\)/);
  assert.match(close,/hit\.withSizeKeepingCentre\(extent,extent\)/);
  assert.match(sonku,/paintSonKuCaptionPower\(g,r,sharedPowerState\(state\)/);
  assert.match(control,/paintSonKuCaptionPower\(g,getLocalBounds\(\)\.toFloat\(\),state_,isEnabled\(\)/);
  assert.match(control,/state_==FxCaptionPower::active,juce::dontSendNotification/);
  assert.doesNotMatch(control,/setClickingTogglesState\(true\)/);
  const dynamicEq=read(stem+'dynamic_eq/DynamicEqEditor.h');
  assert.match(dynamicEq,/FxCaptionPowerControl power_\{"Dynamic EQ power"\}/);
  assert.match(dynamicEq,/power_\.setBounds\(rect\(892,15,24,24\)[^;]+;\s*close_\.setBounds\(rect\(922,15,24,24\)/);
  assert.match(dynamicEq,/power_\.present\(hostPower_==2\?Power::inheritedBypass:!available\?Power::unavailable:\s*bypassed\(\)\?Power::bypassed:Power::active,available\)/);
  assert.doesNotMatch(dynamicEq,/paintSonKuCaptionPower\(g,rect\(629,15,/);

  const overlay=read('src/NativeBuiltInFxBypassOverlay.h');
  assert.match(overlay,/builtInFxBypassAmber=0xffffa53cu/);
  assert.match(overlay,/g\.setColour\(juce::Colour\(builtInFxBypassAmber\)\)/);
  assert.match(painter,/fxCaptionOnGreen=0xff52ff78u/);
  assert.match(painter,/fxCaptionOffOrange=builtInFxBypassAmber/);
  assert.match(painter,/bypassed\?fxCaptionOffOrange:active\?fxCaptionOnGreen:0xff7d8b90u/);
  assert.match(painter,/if\(active\|\|bypassed\)[\s\S]*?light\.withAlpha\(active\?\.36f:\.23f\)/);
  const css=read('site/preview-v2/assets/mixer-contextual-buttons.css');
  assert.match(css,/data-fx-state="on"\]\{--fx-power-ink:#52ff78/);
  assert.match(css,/data-fx-state="off"\]\{--fx-power-ink:#ffa53c/);
  assert.match(css,/data-fx-state="rack-off"\]\{--fx-power-ink:#ffa53c/);
  assert.match(close,/pressed\?0xffef3e50u:hover\?0xff633840u:0xff3e5866u/);
  assert.match(css,/:hover:not\(:disabled\)\{color:#fff!important;border-color:#b27078!important;background:linear-gradient\(#633840,#48292f\)/);
  assert.match(css,/:active:not\(:disabled\)\{color:#fff!important;border-color:#ee8b93!important;background:linear-gradient\(#ef3e50,#c52d40\)/);
  for(const name of ['KeyControl','Enhancer','Limiter','LegacyHarmony','AntiNoiz']){
    const editor=read(stem+name+'NativeEditor.h');
    assert.match(editor,/FxCaptionPowerControl power\{/);
    assert.match(editor,/power\.present\(armix::ui::captionPowerFromReadback\(/);
    assert.match(editor,/FloatingCloseButton close/);
  }
  assert.match(read('src/audio_editor/NativeAudioEditorWorkspace.h'),
    /setLookAndFeel\(&caption_\);\s*setUsingNativeTitleBar\(false\);\s*setTitleBarButtonsRequired\(allButtons,false\);/);
});

test("Windows Alosis size probe writes PNG through the JUCE format instance",()=>{
  const probe=readFileSync("src/Main.cpp","utf8");
  assert.match(probe,/juce::PNGImageFormat\{\}\.writeImageToStream\(raster,stream\)/);
  assert.doesNotMatch(probe,/juce::PNGImageFormat::writeImageToStream/);
});

test('Auto Ducker keeps an editable trigger draft until the authoritative routing transaction succeeds',()=>{
  const editor=read('engine/builtin_fx/AutoDuckerNativeEditor.h');
  const picker=editor.split('void openSourcePicker()')[1].split('static void box(')[0];
  const apply=picker.split('void applySourceDraft()')[1];
  assert.doesNotMatch(editor,/juce::PopupMenu/);
  assert.match(picker,/sourceDraft_\.assign\(state\.sources\.begin\(\),state\.sources\.begin\(\)\+state\.count\)/);
  assert.match(apply,/!access_\(\)\|\|!fx_\.stateSnapshotQuiescent\(\)[\s\S]*?Your selections are kept\.[\s\S]*?return;/);
  assert.match(apply,/const auto error=setSources_\(next\);\s*if\(error\.isNotEmpty\(\)\)\{[\s\S]*?return;\s*\}[\s\S]*?closeSourcePicker\(\);/);
  assert.match(editor,/now-lastMeterMs_<700u/);
  assert.match(editor,/No trigger selected/);
});

test('GEQ31 Bass & Air recalls the same 31 bands and unity output in JUCE and WebView',()=>{
  const native=read('engine/builtin_fx/GraphicEq31Processor.h');
  const web=read('site/preview-v2/assets/mixer-native-geq31.js');
  const numbers=str=>str.trim().split(/\s*,\s*/).map(v=>Number(v.replace(/f$/,'')));
  const nativeBands=numbers(native.match(/bassAirBands=std::array\{([^}]+)\}/)[1]);
  const webBands=numbers(web.match(/bassAirBands=Object\.freeze\(\[([^\]]+)\]/)[1]);
  assert.equal(nativeBands.length,31);
  assert.deepEqual(nativeBands,webBands);
  assert.ok(nativeBands.every(g=>Number.isFinite(g)&&Math.abs(g)<=12&&g*2===Math.round(g*2)));
  assert.equal(nativeBands[0],-12); // 20 Hz
  assert.equal(nativeBands[5],3);   // 63 Hz
  assert.equal(nativeBands[13],-4); // 400 Hz
  assert.equal(nativeBands[27],3);  // 10 kHz
  assert.match(native,/preset_\.addItem\("Bass & Air",bassAirPresetId\)/);
  assert.match(native,/preset<=bassAirPresetId[\s\S]*?presetGain\(preset,i\)/);
  assert.match(native,/gains\[i\]=presetGain\(choice,i\)[\s\S]*?setBandsFromPreset\(gains,0\.f\)/);
  assert.match(web,/\["BASS_AIR","Bass & Air"\]/);
  assert.match(web,/return \{bands:\[\.\.\.bassAirBands\],levelDb:0\}/);
});

test('native Ducker face keeps the cap static and lights only accepted meter data',()=>{
  const editor=read('engine/builtin_fx/AutoDuckerNativeEditor.h');
  assert.match(editor,/g\.drawImage\(cap,capArea,juce::RectanglePlacement::centred\)/);
  assert.match(editor,/fx_illumination::stroke\(g,acceptedArc,[\s\S]*?pigment,2\.35f\)/);
  assert.match(editor,/const bool lamp=available&&bypass_==[\s\S]*?lamp\?\(db\+72\.f\)\/72\.f:0\.f/);
  assert.match(editor,/const bool reducing=state_\.count>0&&meterFresh_&&gr>=\.1f/);
  assert.match(editor,/if\(!lit\)return;[\s\S]*?ColourGradient ramp/);
  assert.doesNotMatch(editor,/DropShadow|glowAnimation|createGraphicsContext/);
});

test('Titanium Compressor reuses the native emitter above a fixed cap without replacing PEQ artwork',()=>{
  const ti=read('src/NativeTitaniumFxControls.h');
  const comp=read('src/NativeTitaniumCompressorEditor.cpp');
  const eq=read('src/NativeTitaniumEqEditor.cpp');
  assert.match(ti,/if\(capUnderArc\|\|forward\)drawCap\(\)[\s\S]*?if\(forward\)fx_illumination::stroke\(g,arc,ink,2\.25f\)/);
  assert.match(ti,/if\(forward&&pointerHalo>0\.f\)[\s\S]*?fx_illumination::stroke\(g,ray,ink,1\.65f\)/);
  assert.match(comp,/0xffffb140:0xff36f7ca/);
  assert.match(comp,/fx_illumination::stroke\(g,curve,juce::Colour\(0xff36eac3\),1\.7f\)/);
  assert.match(eq,/s\.isEnabled\(\)\?KnobLamp::bright:KnobLamp::inactive/);
});
