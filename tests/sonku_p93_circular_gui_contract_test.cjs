// SPDX-License-Identifier: AGPL-3.0-only
// Source-bound tests: exact browser geometry and native FX UI contract.
"use strict";
const assert=require("node:assert/strict"),fs=require("node:fs"),vm=require("node:vm");
const source=fs.readFileSync("site/preview-v2/assets/mixer-native-sonku.js","utf8");
const css=fs.readFileSync("site/preview-v2/assets/mixer-fx-rack.css","utf8");
const between=(a,b)=>{
 const i=source.indexOf(a),j=source.indexOf(b,i+a.length);
 assert(i>=0&&j>i,"Production SonKu code boundary missing: "+a);
 return source.slice(i,j);
};
const geometry=between("const sceneGeometry=Object.freeze","const root=document.createElement");
const g=vm.runInNewContext("(function(){const angle=v=>((v%360)+360)%360;"+geometry+"return {sceneGeometry,projectPair};})()",{});
const G=g.sceneGeometry;
assert.equal(G.w,560);assert.equal(G.h,315);
for(let spread=0;spread<=180;spread++){
 let last=g.projectPair(359,spread,0);
 for(let phase=0;phase<360;phase++){
  const pair=g.projectPair(phase,spread,0);
  for(const p of pair){
   assert(p.x-p.scale*G.sw/2>=0&&p.x+p.scale*G.sw/2<=G.w);
   assert(p.y-p.scale*G.sh/2>=0&&p.y+p.scale*G.sh/2<=G.h);
   assert(p.depth>=0?p.z<3:p.z>3);
   assert(Math.hypot(p.x-last[p.i].x,p.y-last[p.i].y)<5);
  }
  if(pair[0].depth>pair[1].depth)assert(pair[0].z<pair[1].z);
  if(pair[1].depth>pair[0].depth)assert(pair[1].z<pair[0].z);
  last=pair;
 }
}
assert.deepEqual(g.projectPair(60,35,45),g.projectPair(15,35,0));
assert.doesNotMatch(source,/id="skOrbitRail"|id="skFarSources"|id="skNearSources"/);
assert.match(source,/sonku-v12-room-3d\.png/);
assert.match(source,/sonku-v12-listener-preview\.png/);
assert.equal((source.match(/src="assets\/sonku-v12-speaker-approved\.png"/g)||[]).length,2);
assert.match(css,/sonku-v12-brushed-graphite\.jpg/);
assert.match(css,/sonku-v12-PAN-SLIDER\.png/);
assert.match(css,/aspect-ratio:16\/9/);
assert.match(source,/map\.getBoundingClientRect\(\)/);
const f=between("const factoryPresets=Object.freeze","const valid=s=>");
const p=vm.runInNewContext("(function(){"+f+
 "return {factoryPresets,matchFactoryPreset};})()",{});
// All five approved historic scenes remain present, and the sixth is
// genuinely gated to the P9.9 engine; P9.8 must never fake its existence.
assert.deepEqual(Object.keys(p.factoryPresets),
 ["orbitStage","music","studio","wide","deep","orbit"]);
for(const [id,scene] of Object.entries(p.factoryPresets)){
 assert.equal(scene.spatialMix,1);
 assert(scene.outputTrim>=1.5&&scene.outputTrim<=2.0); // User-selected powerful scene, bounded linked limiter.
 assert(scene.sourceDistanceMeters>=1.6);
 const max=[10,3.1,6.7,10][scene.spacePreset];
 assert(scene.sourceDistanceMeters<=max);
 assert(scene.stereoSpreadDegrees>=0&&scene.stereoSpreadDegrees<=180);
 assert(scene.roomAmount>=0&&scene.roomAmount<=1);
 assert(scene.ambience>=0&&scene.ambience<=1);
 if(id==="orbitStage"){
  assert.equal(p.matchFactoryPreset({...scene,renderMode:9},true),id);
  assert.equal(p.matchFactoryPreset({...scene,renderMode:9},false),"CUSTOM");
  assert.equal(p.matchFactoryPreset({...scene,renderMode:9,sceneVoicing:0},true),"CUSTOM");
 }else{
  assert.equal(p.matchFactoryPreset({...scene,renderMode:9}),id);
 }
 assert.equal(p.matchFactoryPreset({...scene,renderMode:8},true),"CUSTOM");
}
const modified={...p.factoryPresets.music,renderMode:9,outputTrim:2.238721};
assert.equal(p.matchFactoryPreset(modified),"CUSTOM");
const sync=between("function syncPower(){","const context=()=>{");
const state={graph:{channels:[{id:"ch-1",fxRackBypassed:false,
 inserts:[{id:"insert",catalogId:"armix.builtin.8d-sonku.v1",bypassed:false}]}]}};
const element={dataset:{},disabled:true,
 setAttribute(k,v){this[k]=v}};
const root={dataset:{},querySelector(){return {textContent:""};}},current={track:{},slot:0};
const power=vm.runInNewContext("(function(){let current=__current,draft={moving:true};"+
 "let root=__root;const ID=\"armix.builtin.8d-sonku.v1\";let $=()=>__element;let snapshot=()=>__state;"+
 "let native=()=>true;"+sync+"return syncPower;})()",{
 __current:current,__root:root,__element:element,__state:state,
 window:{__ARMIX_NATIVE_M2__:{nativeIdFor(){return "ch-1";}}},
 document:{querySelector(){return {classList:{contains(){return false}}};}}
});
power();assert.equal(element.dataset.fxState,"on");assert.equal(element.disabled,false);
state.graph.channels[0].inserts[0].bypassed=true;power();
assert.equal(element.dataset.fxState,"off");assert.equal(element.disabled,false);
state.graph.channels[0].fxRackBypassed=true;power();
assert.equal(element.dataset.fxState,"rack-off");assert.equal(element.disabled,true);
state.graph.channels[0].fxRackBypassed=false;
state.graph.channels[0].inserts[0].bypassed=false;
state.raw={globalFxBypassed:true};power();
assert.equal(element.dataset.fxState,"rack-off");assert.equal(element.disabled,true);
state.raw.globalFxBypassed=false;power();
assert.equal(element.dataset.fxState,"on");assert.equal(element.disabled,false);
state.graph.channels[0].inserts[0].catalogId="unrelated-fx";power();
assert.equal(element.dataset.fxState,"unknown");assert.equal(element.disabled,true);
assert.match(source,/consumeAction\?\.\(\s*current\.track,"slotPower"/);
assert(source.includes('class="skv12-deck sk-rotary-grid"'));
assert.match(source,/head\.setPointerCapture\(e\.pointerId\)/);
assert.match(source,/window\.addEventListener\("resize",constrainWindow\)/);
assert.match(source,/if\(!presetAvailable\(draft\)\|\|!preset\|\|pending\?\.holdOrbitPhase\|\|/);
assert.match(source,/const ACK_DEADLINE_MS=3000/);
assert.match(source,/if\(!pending\|\|pending\.ack\|\|pending\.timedOut\)requestSnapshot\(\)/);
assert.match(source,/if\(!pending\.ack\|\|appliedRequestId!==pending\.requestId\|\|/);
assert.match(source,/if\(pending\?\.timedOut\|\|pending\?\.holdOrbitPhase\)\{render\(\);return false;\}/);
assert.match(source,/if\(!recovered\)flushLatest\(\)/);
assert.match(source,/DSP TIMEOUT · WAITING FOR ACK/);
// Deterministic real publisher/readback test with controllable time. No
// parallel reimplementation, no browser sleep or scheduling lottery.
const publisher=between("const LIVE_INTERVAL_MS=40;","backend()?.addEventListener?.(\"arMixBuiltinSonKuQueue\"");
const readback=between("function acceptSettingsReadback(","backend()?.addEventListener?.(\"arMixBuiltinSonKuSnapshot\"");
const tx=vm.runInNewContext("(function(){"+
 "let now=100,seq=0,current={},root={hidden:false},accepted={gain:0},draft={gain:0},pending=null,latest=null,liveTimer=null,lastLiveAt=0,drag=null,dialDrag=null,rangeEdits=new Map(),gestureStart=new Map();"+
 "let xyzCapable=false,p88Capable=false,p98Capable=false,p83Capable=false,p84Capable=false;"+
 "const defaults=()=>({gain:0}),valid=()=>true,native=()=>true,render=()=>{},hint=()=>{},requestSnapshot=()=>{};"+
 "const ctx={channelId:'1',instanceId:'2',deviceEpoch:'3',graphRevision:'4'},context=()=>ctx;"+
 "let events=[],timer=null;const backend=()=>({emitEvent(_,v){events.push(v)}});"+
 "const performance={now:()=>now},setTimeout=f=>{timer=f;return 1},clearTimeout=()=>{timer=null};"+
 publisher+readback+
 "return {edit(v,t){now=t;liveInput({gain:v})},state(){return {accepted:accepted.gain,draft:draft.gain,latest:latest?.gain,events:events.length,pending:!!pending,timer:!!timer}},id(){return pending.requestId},ack(){pending.ack=true},timeout(){enterRecovery()},read(v,id,c=ctx){return acceptSettingsReadback({gain:v},id,c)},fire(t){now=t;const f=timer;timer=null;f()},events:()=>events,ctx};})()",{});
tx.edit(1,100);const first=tx.id();
tx.edit(2,110);tx.ack();assert(tx.read(1,first));
assert.equal(tx.state().draft,2);assert.equal(tx.state().events,1);
tx.fire(140);assert.equal(tx.events()[1].settings.gain,2);
const second=tx.id();
tx.edit(3,200); // coalesced pending
tx.edit(4,210); // newer throttled value supersedes coalesced value
tx.ack();assert(tx.read(2,second));assert.equal(tx.state().draft,4);
assert.equal(tx.state().events,2);tx.fire(240);
assert.equal(tx.events()[2].settings.gain,4);
const third=tx.id();tx.timeout();
assert.equal(tx.read(4,third),false);assert(tx.state().pending);
tx.ack();assert.equal(tx.read(4,third,{...tx.ctx,graphRevision:'5'}),false);
assert(tx.state().pending);assert(tx.read(4,third));assert.equal(tx.state().pending,false);
assert.equal(tx.state().events,3);

assert.match(source,/picker\.value==="orbitStage"&&!p99Capable/);
assert.match(source,/root\.dataset\.fxState==="on"/);
assert.match(source,/if\(previous!==state\)/);
assert(css.includes(".skv12-module{display:flex"));
assert.match(source,/current\.track\.slotBypass\[current\.slot\]/);
// Actual production draw function, not a duplicate geometry algorithm.
const draw=between("function paintAz(","// rAF is a VISUAL");
const paint=vm.runInNewContext("(function(){"+
 "let draft={moving:false,startAzimuthDegrees:0,stereoSpreadDegrees:127},visualPhase=0,lastSpeakerPhase=null,lastSpeakerSpread=null,lastSpeakerYaw=null,lastAzAt=-Infinity,previousAz='';"+
 "let writes=0,aria=0;const angle=v=>((v%360)+360)%360;const sceneGeometry=__g.sceneGeometry,projectPair=__g.projectPair;"+
 "function tracked(){return new Proxy({},{set(t,k,v){writes++;t[k]=v;return true}})};"+
 "function node(){return {dataset:tracked(),style:tracked(),attrs:{},setAttribute(k,v){writes++;if(k.startsWith('aria-'))aria++;this.attrs[k]=v}}};"+
 "const speakerNodes=[node(),node()],speakerCache=[{},{}],az=tracked(),$=()=>az;"+draw+
 "return {draw:drawSpeakers,counts:()=>[writes,aria],set(phase,spread){draft.startAzimuthDegrees=phase;draft.stereoSpreadDegrees=spread},pose:()=>speakerNodes.map(n=>[n.style.transform,n.style.zIndex])}})()",{__g:g});
paint.draw();const firstPaint=paint.counts();assert(firstPaint[0]>0);
for(let i=0;i<100;++i)paint.draw();
assert.deepEqual(paint.counts(),firstPaint,"Identical static snapshots must not mutate orbit");
paint.set(.01,127);paint.draw();const smallPaint=paint.counts();
assert(smallPaint[0]>firstPaint[0]);assert.equal(smallPaint[1],firstPaint[1]);
// The moving hot path publishes transform/depth each frame, but semantic
// metadata is bounded to UI cadence and static interactions remain exact.
paint.set(5,127);paint.draw(1000);const firstFrame=paint.counts();
paint.set(10,127);paint.draw(1016);const nextFrame=paint.counts();
assert(nextFrame[0]>firstFrame[0]);assert.equal(nextFrame[1],firstFrame[1]);
paint.set(15,127);paint.draw(1130);assert(paint.counts()[1]>nextFrame[1]);
const forward=[];
for(let phase=0;phase<360;phase++){paint.set(phase,35);paint.draw();forward.push(paint.pose());}
for(let phase=359;phase>=0;phase--){paint.set(phase,35);paint.draw();assert.deepEqual(paint.pose(),forward[phase]);}
const scheduler=between("function canAnimate(){","function hint(s)");
const visual=vm.runInNewContext("(function(){"+
 "let root={hidden:false,dataset:{fxState:'on'}},current={},draft={moving:true,revolutionSeconds:24,clockwise:true},drag=null,frame=null,visualAt=0,visualPhase=0,observedAt=0,pending=null,observed=0;"+
 "const window={};let document={hidden:false,addEventListener(){}};const visualReduce={matches:false,addEventListener(){}};let queue=new Map(),id=0,draws=0;"+ 
 "let compositorOrbit=null,compositorUnavailable=false,lastSpeakerPhase=null;const speakerNodes=[{},{}];"+
 "const angle=v=>((v%360)+360)%360;const drawSpeakers=()=>draws++;"+
 "const requestAnimationFrame=cb=>{queue.set(++id,cb);return id};const cancelAnimationFrame=n=>queue.delete(n);"+
 scheduler+
 "return {sync:syncVisualFrame,tick(t){const entry=queue.entries().next().value;if(entry){queue.delete(entry[0]);entry[1](t)}},state(){return [queue.size,draws,visualPhase,visualAt]},set(k,v){if(k==='power')root.dataset.fxState=v;else if(k==='moving')draft.moving=v;else if(k==='drag')drag=v;else if(k==='hidden')document.hidden=v;else if(k==='closed')root.hidden=v;else if(k==='clockwise')draft.clockwise=v;else if(k==='seconds')draft.revolutionSeconds=v;syncVisualFrame()},observe(v,t){observed=v;observedAt=t},phase(v){visualPhase=v}}})()",{});
visual.sync();visual.sync();assert.equal(visual.state()[0],1);
visual.tick(100);visual.tick(116);assert.equal(visual.state()[1],1);
const phaseBefore=visual.state()[2];assert(phaseBefore>0);
for(const [k,stop,resume] of [["moving",false,true],["power","off","on"],["drag",{},null],["hidden",true,false],["closed",true,false]]){
 visual.set(k,stop);assert.equal(visual.state()[0],0);assert.equal(visual.state()[3],0);
 visual.set(k,resume);assert.equal(visual.state()[0],1);
 visual.tick(10000);assert.equal(visual.state()[2],phaseBefore);
}
// Delayed native observations must never reverse or stall the selected
// direction, even for very slow orbits, 0/360 wrap and missed frames.
for(const clockwise of [true,false])for(const seconds of [0.5,12,120]){
 visual.set('clockwise',clockwise);visual.set('seconds',seconds);
 visual.set('moving',false);visual.set('moving',true);visual.phase(359);
 let t=20000;visual.tick(t);
 for(let i=0;i<240;i++){
  const prior=visual.state()[2],delta=i%17===0?70:1000/60;
  visual.observe((prior+(clockwise?-30:30)+360)%360,t);
  t+=delta;visual.tick(t);
  const advance=((visual.state()[2]-prior+540)%360)-180;
  const expected=(clockwise?1:-1)*360/seconds*delta/1000;
  assert(Math.sign(advance)===Math.sign(expected),"Delayed phase reversed orbit");
  assert(Math.abs(advance)>=Math.abs(expected)*.7999);
  assert(Math.abs(advance)<=Math.abs(expected)*1.2001);
 }
}
// Verify the same production transform keyframes, not a second animation model.
const orbitSource=between("function speakerTransform(p){","let lastMetadataAt=");
const orbit=vm.runInNewContext("(function(){const angle=v=>((v%360)+360)%360;"+
 "const sceneGeometry=__g.sceneGeometry,projectPair=__g.projectPair;"+orbitSource+
 "return orbitKeyframes;})()",{__g:g});
let maxError=0;
for(const spread of [0,1,35,60,127,179,180])for(const yaw of [-180,-45,0,73,180])for(const dir of [1,-1]){
 const frames=orbit(spread,yaw,dir);
 for(let i=0;i<2;i++){
  assert.equal(frames[i].length,721);assert.equal(frames[i][0].transform,frames[i][720].transform);
  for(let k=0;k<720;k++){
   const nums=x=>[...x.matchAll(/-?\d+(?:\.\d+)?/g)].map(m=>Number(m[0])).slice(1);
   const a=nums(frames[i][k].transform),b=nums(frames[i][k+1].transform);
   const p=g.projectPair(dir*(k*.5+.25),spread,yaw)[i];
   const x=((a[0]+b[0])/200+.5)*G.sw,y=((a[1]+b[1])/200+.5)*G.sh;
   maxError=Math.max(maxError,Math.hypot(x-p.x,y-p.y));
  }
 }
}
assert(maxError<1,"Subpixel compositor interpolation error: "+maxError);
assert(!css.includes("body:has(#fxWindowStatus)")&&!css.includes("body:not(:has(#fxWindowStatus))"));
assert(css.includes("width:900px")&&css.includes("width:720px"));
console.log("PASS SonKu P9.3: approved perspective orbit, inverse drag, native power readback, draggable window, five historic + gated new default Orbit presets, compact SPACE placement");
