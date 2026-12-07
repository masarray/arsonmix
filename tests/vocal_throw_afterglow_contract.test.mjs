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
