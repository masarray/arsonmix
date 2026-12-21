// SPDX-License-Identifier: AGPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';
const read=(path)=>readFileSync(new URL('../'+path,import.meta.url),'utf8');
const script=read('engine/browser/BrowserMediaToggleScript.h').split('R"JS(')[1].split(')JS"')[0];
const url='https://example.org/music';
class Media {
    paused=true; ended=false; isConnected=true; muted=false; volume=1;
    currentSrc='blob:https://example.org/object'; played={length:1}; currentTime=23;
    async play(){if(this.reject)throw new Error('Not allowed');this.paused=false;}
    pause(){this.paused=true;}
}
const run=(items,expected=url,location=url)=>vm.runInNewContext(script,{
    HTMLMediaElement:Media,document:{querySelectorAll:()=>items},location:new URL(location)
})(expected);
test('Browser pauses and resumes the same previously played media without seeking',async()=>{
    const media=new Media();media.paused=false;
    const preview=new Media();preview.paused=false;preview.muted=true;
    assert.equal(await run([media,preview]),2);assert.equal(media.paused,true);assert.equal(preview.paused,false);
    assert.equal(await run([media,preview]),1);assert.equal(media.paused,false);assert.equal(media.currentTime,23);
});
test('Browser never starts unknown media or reports autoplay rejections as playing',async()=>{
    const fresh=new Media();fresh.played.length=0;
    assert.equal(await run([fresh]),3);
    const a=new Media();const b=new Media();
    assert.equal(await run([a,b]),3);assert.ok(a.paused&&b.paused);
    a.reject=true;assert.equal(await run([a]),4);assert.equal(a.paused,true);
    assert.equal(await run([a],url,'https://example.org/other'),3);
    assert.equal(await run([a],'file:///home.html','file:///home.html'),3);
});
test('Ribbon targets only verified BrowserRuntime without opening or rerouting audio',()=>{
    const workspace=read('src/browser/NativeBrowserWorkspace.h');
    const command=workspace.split('bool toggleMediaPlayback(){')[1].split('juce::String mediaCommandStatus()')[0];
    assert.match(command,/mediaToggleProtocol[\s\S]*?Op::toggleMedia/);
    assert.doesNotMatch(command,/ensureStarted|setPresentationMuted|onAudioStarted/);
    const broker=read('tools/browser-source-probe/cef_workspace_win.cpp');
    assert.match(broker,/frame->GetURL\(\)\.ToString\(\)!=expected/);
    assert.match(broker,/OnDevToolsMethodResult[\s\S]*?MediaState::playing/);
    assert.doesNotMatch(broker,/SetBool\("userGesture"|remote-debugging-port/);
});

test('Browser host correlates playback feedback on its process timer, not its visible viewport',()=>{
    const workspace=read('src/browser/NativeBrowserWorkspace.h');
    assert.match(workspace,/pollMediaFeedback\(juce::Time::getMillisecondCounter\(\)\)/);
    assert.match(workspace,/if\(token==mediaToken_\)/);
    assert.match(workspace,/mediaPending_=false;showMediaFeedback\(result,now\)/);
    const shell=read('src/native_mixer/NativeMixerPilotWindow.h');
    const callback=shell.split('browserPlayPause.onClick=[this]{')[1].split('};')[0];
    assert.match(callback,/onBrowser\(4\)/);
    assert.doesNotMatch(callback,/browserVisible|browserToggle|isShowing/);
});

test('CEF ad-filter readiness updates preserve the complete browser media receipt',()=>{
    const broker=read('tools/browser-source-probe/cef_workspace_win.cpp');
    const sync=broker.split('void syncAdFilter()')[1].split('bool filterWanted_')[0];
    assert.match(sync,/Mail::load\(ui_\.ready\)&\(Mail::mediaStateMask\|Mail::mediaTokenMask\)/);
    const smoke=read('tools/browser-source-probe/browser_workspace_smoke_win.cpp');
    assert.match(smoke,/hidden-media-ack-retention[\s\S]*?transport\.a=41[\s\S]*?wait\(matches\)[\s\S]*?!matches\(\)/);
});
test('CEF publishes the address for the actual paint, not the address of the next document',()=>{
    const broker=read('tools/browser-source-probe/cef_workspace_win.cpp');
    assert.match(broker,/type==PET_VIEW\)\{viewW_=w;viewH_=h;paintedUrl_=url_;/);
    assert.match(broker,/std::memcpy\(ui_\.url,paintedUrl_\.data\(\),n\)/);
    const address=broker.split('void OnAddressChange(')[1].split('void OnPopupShow(')[0];
    assert.match(address,/if\(fragmentOnly\)\{paintedUrl_=url_;publishPending_=true;\}/);
    assert.equal((address.match(/publishPending_=true/g)??[]).length,1);
});

test('Filter-enabled CEF resolves the popup enum on the lifespan handler',()=>{
    const broker=read('tools/browser-source-probe/cef_workspace_win.cpp');
    assert.match(broker,/OnBeforePopup\([\s\S]*?CefLifeSpanHandler::WindowOpenDisposition,bool gesture/);
});

test('official Standard smoke cannot pass with EasyList fallback',()=>{
    const broker=read('tools/browser-source-probe/cef_workspace_win.cpp');
    const smoke=read('tools/browser-source-probe/browser_workspace_smoke_win.cpp');
    const lane=read('.github/workflows/browser-shields-upstream-evidence.yml');
    assert.match(lane,/ARMIX_BRAVE_REQUIRE_RUNTIME_STANDARD: '1'/);
    assert.match(smoke,/if\(needStandard\)cmd\+=L" --armix-qualify-brave-standard"/);
    assert.match(smoke,/if\(needStandard&&!hasAdFilter\)/);
    assert.match(smoke,/standard-runtime-toggle-live-pcm[\s\S]*?adFilterEnabled[\s\S]*?transferredFrames\(\)>framesBefore\+4800/);
    assert.match(broker,/requireStandard_\(fixture&&requireStandard\)/);
    assert.match(broker,/if\(filterWanted_&&requireStandard_&&!standard\)state=-1/);
    assert.match(broker,/standard>=0\?standard==1:\s*!requireStandard_&&armix_ad_filter_match/);
});
