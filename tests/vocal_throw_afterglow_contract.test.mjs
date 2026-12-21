// SPDX-License-Identifier: AGPL-3.0-only
import assert from 'node:assert/strict';
import {readFileSync,readdirSync} from 'node:fs';
import test from 'node:test';
import {inflateSync} from 'node:zlib';
const read=f=>readFileSync(new URL('../'+f,import.meta.url),'utf8');
const assets='assets/fx/vocal-throw-afterglow/';

test('Afterglow v1 dispatches to the owned alpha peer, never a WebView editor',()=>{
  for(const path of ['web/approved-fx-rack-view-model.js','web/approved-floating-fx-bridge.js'])
    assert.doesNotMatch(read(path),/"armix\.builtin\.vocal-throw\.v1"/);
  const host=read('src/Main.cpp');
  assert.match(host,/presentLiveAfterglow\([\s\S]*?retainsRoutedFxEditor\(epoch,held\)/);
  assert.match(host,/presentLogicalAfterglow\([\s\S]*?logicalMixer_\.saveFx\(/);
  assert.match(host,/dynamic_cast<ThrowProcessor\*>\(owner->processor\.get\(\)\)/);
  assert.match(host,/observedTailActive\(\)/);
  assert.match(host,/queueTrigger\(id\)/);
  const ui=read('src/VocalThrowAfterglowWindow.h');
  assert.match(ui,/VocalThrowAfterglowWindow final : public juce::Component/);
  assert.match(ui,/setOpaque\(false\)/);
  assert.match(ui,/addToDesktop\(juce::ComponentPeer::windowIsSemiTransparent\)/);
  assert.doesNotMatch(ui,/juce::DocumentWindow|juce::WebBrowserComponent|fillAll\(/);
  assert.match(ui,/if\(!shown\)hide\(\)/);
});

test('Afterglow alpha asset is never an opaque rectangle; all planes are embedded',()=>{
  const directory=new URL('../'+assets,import.meta.url);
  const cfg=JSON.parse(read(assets+'layout.json'));
  assert.equal(cfg.anchors.close.x+cfg.anchors.close.w,cfg.anchors.audio.x+cfg.anchors.audio.w);
  assert.equal(cfg.interaction.throw.ringMoves,false);
  assert.equal(cfg.interaction.mix.bodyMoves,false);
  const cmake=read('CMakeLists.txt');
  for(const file of readdirSync(directory).filter(f=>f.endsWith('.svg')||f.endsWith('.png')))
    assert.ok(cmake.includes(assets+file),file);
  const im=readFileSync(new URL('vt6-chassis.png',directory));
  assert.equal(im.readUInt8(24),8); // bit depth
  assert.equal(im.readUInt8(25),6); // RGBA
  assert.equal(im.readUInt8(28),0); // non-interlaced
  const w=im.readUInt32BE(16), h=im.readUInt32BE(20), data=[];
  for(let i=8;i<im.length;){
    const length=im.readUInt32BE(i);
    if(im.toString('utf8',i+4,i+8)==='IDAT')data.push(im.subarray(i+8,i+8+length));
    i+=length+12;
  }
  const raw=inflateSync(Buffer.concat(data)), stride=w*4+1;
  assert.equal(raw.length,stride*h);
  let prev=Buffer.alloc(stride-1), current=Buffer.alloc(stride-1);
  const corners=[];
  for(let y=0;y<h;y++) {
    const filter=raw[y*stride];
    for(let x=0;x<current.length;x++){
      const a=x>=4?current[x-4]:0,b=prev[x],c=x>=4?prev[x-4]:0;
      const p=a+b-c,pa=Math.abs(p-a),pb=Math.abs(p-b),pc=Math.abs(p-c);
      const prediction=[0,a,b,Math.floor((a+b)/2),pa<=pb&&pa<=pc?a:pb<=pc?b:c][filter];
      current[x]=(raw[y*stride+x+1]+prediction)&255;
    }
    if(y===0||y===h-1)corners.push(current[3],current[current.length-1]);
    if(y===Math.floor(h/2))assert.equal(current[Math.floor(w/2)*4+3],255);
    [prev,current]=[current,prev];
  }
  assert.deepEqual(corners,[0,0,0,0]);
});

test('native Afterglow keeps factory/user presets and source selection inside the faceplate',()=>{
  const ui=read('src/VocalThrowAfterglowWindow.h'), host=read('src/Main.cpp');
  const section=host.split('    Afterglow::Services makeAfterglowServices')[1]
    .split('    void openLogicalVendorEditor')[0];
  const store=section.split('    bool presentLiveAfterglow')[0];
  for(const op of ['enumerate','read','overwrite','saveNew','rename','remove'])
    assert.match(store,new RegExp('builtinFxUserPresets_\\.'+op+'\\('));
  assert.match(store,/if\(!now\|\|!now->canSet\|\|now->blocked\)/);
  assert.match(store,/Store::validateSettings\(catalog,item.settings\)/);
  assert.match(store,/reverb_ui::uiFont/); // carries embedded Inter from the existing app font
  for(const notPreset of ['musicSource','beatAnchor','captureBuffer','graphRevision'])
    assert.doesNotMatch(store,new RegExp('setProperty\\("'+notPreset+'"'));
  assert.match(section,/rows.push_back\(\{0,ep,rev,"Manual \/ TAP"\}\)/);
  assert.match(section,/role!="INPUT"&&role!="GROUP"&&role!="FX_RETURN"/);
  assert.match(section,/id==own/);
  assert.match(section,/source.id==wanted.id&&source.epoch==wanted.epoch&&source.revision==wanted.revision/);
  assert.match(section,/engine_\.selectNativeMusicTempoSource\(wanted.epoch,wanted.revision,\{wanted.id\}\)/);
  assert.match(ui,/entries_=\{\{"","Concert"\},\{"","Fast Echo"\},\{"","Ballad"\},\{"","Last Word"\}\}/);
  assert.match(ui,/if\(!s\|\|!submit_\(s\)\)/);
  assert.match(ui,/name_\.setPopupMenuEnabled\(false\)/);
  assert.doesNotMatch(ui,/juce::PopupMenu|juce::DialogWindow|juce::AlertWindow/);
});

test('Afterglow owns a single full-opacity faceplate and the frame is a drag surface',()=>{
  const ui=read('src/VocalThrowAfterglowWindow.h');
  assert.match(ui,/faceplate_ = juce::Image\(juce::Image::ARGB,[\s\S]*?juce::SoftwareImageType/);
  assert.match(ui,/pixels\(faceplate_,juce::Image::BitmapData::readOnly\)/);
  assert.match(ui,/g\.setOpacity\(1\.f\);\s*g\.drawImageAt\(faceplate_,0,0\)/);
  assert.match(ui,/indexOf\("Software Renderer"\);\s*if\(software>=0\)ownPeer->setCurrentRenderingEngine\(software\)/);
  assert.match(ui,/faceplate_\.getBounds\(\)\.contains\(x,y\)/);
  assert.match(ui,/!e.mods.isLeftButtonDown\(\)\|\|e.eventComponent!=this\|\|!captionSurface\(e.getPosition\(\)\)/);
  assert.match(ui,/p.y<64&&!closeBox.contains\(p\)&&!powerBox.contains\(p\)&&hitTest\(p.x,p.y\)/);
  const down=ui.split('    void mouseDown(')[1].split('    void mouseDrag(')[0];
  assert.match(down,/e\.getScreenPosition\(\)/);
  assert.doesNotMatch(ui,/e\.source\.getScreenPosition\(\)/);
  assert.doesNotMatch(down,/set(?:Bounds|TopLeftPosition)|placeFloatingEditor|toFront/);
  const drag=ui.split('    void mouseDrag(')[1].split('    void mouseUp(')[0];
  assert.match(drag,/e\.getScreenPosition\(\)/);
  assert.doesNotMatch(drag,/placeFloatingEditor|\bjlimit\b|\bjmax\b|toFront/);
  assert.match(ui,/captionDrag_.move\(\{pointer.x,pointer.y\}\)\)\s*setTopLeftPosition\(next->x,next->y\)/);
  assert.match(ui,/void mouseUp\(const juce::MouseEvent&\) override \{captionDrag_.end\(\);\}/);
});

test('Afterglow caption uses common adjacent Power and Close with readable series mark',()=>{
  const ui=read('src/VocalThrowAfterglowWindow.h');
  const [,cx,cy,cw,ch,px,py,pw,ph]=ui.match(/closeBox\{(\d+),(\d+),(\d+),(\d+)\},powerBox\{(\d+),(\d+),(\d+),(\d+)\}/).map(Number);
  assert.deepEqual([cy,cw,ch],[py,24,24]);
  assert.deepEqual([pw,ph,cx-px-pw],[24,24,6]);
  const [,engravingX,engravingW]=ui.match(/layer\(g,2,\{(\d+),19,(\d+),30\}\);/).map(Number);
  assert.equal(px-engravingX-engravingW,6);
  assert.match(ui,/FloatingCloseButton close_/);
  assert.match(ui,/FxCaptionPowerControl bypass_/);
});

test('Afterglow bypass extinguishes lamps without overlaying the faceplate or controls',()=>{
  const ui=read('src/VocalThrowAfterglowWindow.h');
  assert.doesNotMatch(ui,/paintOverChildren|paintBuiltInFxBypass/);
  assert.match(ui,/isBypassed\(\)\?"OFF":sending\?"SENDING"/);
  assert.match(ui,/const bool emitting=!isBypassed\(\)/);
  assert.match(ui,/if\(mix>0&&emitting\)arc\.addCentredArc/);
  assert.match(ui,/s\.bypass\?"BYPASSED"/);
  assert.match(ui,/return s\.bypass\?LightState::idle/);
  assert.match(ui,/trigger_\.setEnabled\(s\.canThrow&&!s\.bypass&&!s\.blocked\)/);
  assert.match(ui,/range_\.setEnabled\(s\.canSet\)/);
});

test('Afterglow mix sends a changed drag once and reconciles on accepted readback',()=>{
  const ui=read('src/VocalThrowAfterglowWindow.h');
  assert.match(ui,/if\(dragging_\)mixChangedDuringDrag_=true;else sendMix\(\)/);
  assert.match(ui,/if\(std::exchange\(mixChangedDuringDrag_,false\)\)sendMix\(\)/);
  assert.match(ui,/preview_&&!dragging_&&std::abs\(\*preview_-s.settings.wet\)<\.0005f\)preview_\.reset\(\)/);
});

test('Afterglow HIT indicators follow audio-owner readback and keep echo tail distinct',()=>{
  const host=read('src/Main.cpp');
  const ui=read('src/VocalThrowAfterglowWindow.h');
  const fx=read('engine/builtin_fx/VocalThrowProcessor.h');
  assert.match(host,/state.sending=fx->observedHitActive\(\)/);
  assert.match(ui,/const bool lit=state_&&!state_->bypass&&\(sending\|\|tail\|\|trigger_\.isDown\(\)\)/);
  assert.match(ui,/sending\?"SENDING":tail\?"ECHO TAIL":"READY"/);
  assert.match(ui,/Settings s\{\};s.mode=Settings::hitMode/);
  assert.match(fx,/observedHit_\.store\(core_\.hitSending\(\)/);
  assert.doesNotMatch(fx.split('void getStateInformation')[1].split('bool restoreUnpublishedState')[0],/observedHit|observedTail/);
});

test('saved ASIO/WASAPI binding metadata cannot block the offline Afterglow editor',()=>{
  const host=read('src/Main.cpp');
  const section=host.split('juce::String presentLogicalAfterglow(')[1].split('void openLogicalVendorEditor')[0];
  assert.doesNotMatch(section,/isLogicalOnly\(/);
  assert.match(section,/matchesStoredFxOwner\(state->workspace,state->insert\)/);
  assert.match(section,/state->generation==workspaceGeneration_/);
  assert.match(section,/prepareUnboundMixerFx\(state->insert,storedState,48000\.,state->fx\)/);
  assert.match(section,/approvedNativeSnapshot\(\).getProperty\("logicalMixer",\{\}\).isObject\(\)/);
  const workspace=read('src/NativeLogicalMixerWorkspace.h').split('bool matchesStoredFxOwner(')[1].split('bool saveFx(')[0];
  assert.match(workspace,/workspace!=workspaceToken_/);
  assert.match(workspace,/current->sha256==owner.sha256/);
  assert.match(workspace,/current->instanceId==owner.instanceId/);
  assert.doesNotMatch(workspace,/logicalOnly|binding\.rate/);
});

test('Afterglow only animates accepted SEND/TAIL, preserves chrome position and leaves idle pixels alone',()=>{
  const ui=read('src/VocalThrowAfterglowWindow.h');
  const paint=ui.split('void paint(juce::Graphics& g) override')[1].split('using R=')[0];
  assert.match(paint,/layer\(g,3,\{56,81,128,128\}\)/);
  assert.match(paint,/layer\(g,7,\{67,92,106,106\},\.64f\+\.36f\*accent\)/);
  assert.match(ui,/return s.bypass\?LightState::idle:s.sending\?LightState::sending:s.tail\?LightState::tail:LightState::idle/);
  assert.match(ui,/if\(light_==LightState::idle\)return 0.f/);
  assert.match(paint,/drawImageAt\(triggerEmitter\(\),67,92\)/);
  assert.match(paint,/drawImage\(art_\[6\],cap,juce::RectanglePlacement::stretchToFit,true\)/);
  assert.match(ui,/getMillisecondCounterHiRes\(\)/);
  assert.match(ui,/sync\(false\)/);
  assert.match(ui,/if\(!changed&&!refreshControls\)return/);
  assert.doesNotMatch(ui,/\+\+step_|%9/);
});

test('native Mixer recovery notice never runs a caption or window move',()=>{
  const host=read('src/Main.cpp');
  const recovery=host.split('if(recoveryEpisode!=0&&recoveryEpisode!=nativeRecoveryEpisodeShown_&&nativeMixerHost_->nativeActive()){')[1]
    .split('#endif')[0];
  assert.match(recovery,/^\s*nativeRecoveryEpisodeShown_=recoveryEpisode;[\s\S]*?nativeMixerHost_->notice\("[^"]+",true\);\s*\}\s*\}\s*$/);
  assert.doesNotMatch(recovery,/openAudioIo\(|callAsync\(|placeFloatingEditor\(|\}\);/);
});


test('8D SonKu opens its native editor against a detached workspace without audio device admission',()=>{
  const host=read('src/Main.cpp');
  const dispatch=host.split('void openLogicalVendorEditor(')[1].split('const auto requestedInstance=')[0];
  assert.match(dispatch,/logicalFxTarget\(request,channel,slot\)[\s\S]*?SonKuSpatialProcessor::catalogIdentity[\s\S]*?presentLogicalSonKu\(request,channel,slot\)/);
  const detached=host.split('juce::String presentLogicalSonKu(')[1].split('void openNativeSonKuPilot(')[0];
  assert.match(detached,/prepareLogicalFx\(workspace,\{channel\},slot,state->insert,state->owner\)/);
  assert.match(detached,/state->generation==workspaceGeneration_[\s\S]*?matchesStoredFxOwner\(state->workspace,state->insert\)/);
  assert.match(detached,/view.valid=true;view.offline=true/);
  assert.match(detached,/consumeRealtimeEdits\(\)[\s\S]*?logicalMixer_.saveFx[\s\S]*?state->applied=requestId/);
  assert.doesNotMatch(detached,/leaseNativeVst3Editor|requestAutomaticMain|setMonitorEnabled|setOutputMuted|processBlock/);
  assert.match(read('src/SonKuNativeFaceplate.h'),/state_.offline\?"SETTINGS SAVED":"DSP APPLIED"/);
});
