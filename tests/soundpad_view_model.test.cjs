const assert=require("node:assert/strict");const vm=require("../site/preview-v2/assets/soundpad-view-model.js");
const empty=vm.empty();const state={...empty,epoch:"12",revision:"3",routed:true,pads:empty.pads.map((p,i)=>i===0?{...p,ready:true,loaded:true,active:true,generation:"9007199254740993",lastTrigger:"9007199254740994"}:p)};
const accepted=vm.accept(empty,state);assert.equal(accepted.pads[0].active,true);assert.deepEqual(vm.trigger(accepted,0),{action:"soundPadTrigger",pad:0,epoch:"12",generation:"9007199254740993"});assert.equal(vm.trigger(accepted,1),null);assert.equal(vm.accept(accepted,{...state,revision:"2"}),accepted);assert.equal(vm.accept(accepted,{...state,epoch:"11"}),accepted);assert.deepEqual(vm.trigger({...accepted,routed:false},0),vm.trigger(accepted,0));assert.equal(empty.pads.length,20);const end=vm.accept(accepted,{...state,revision:"4",pads:state.pads.map(p=>({...p,active:false}))});assert.equal(end.pads[0].active,false);

const fs=require("node:fs");const path=require("node:path");const mixer=fs.readFileSync(path.join(__dirname,"../site/preview-v2/index.html"),"utf8");const canonical=JSON.parse(mixer.match(/const FADER_TAPER=Object.freeze\((\[.*?\])\);/)[1]);assert.deepEqual(vm.taper,canonical);for(const [db,pct] of canonical){assert.equal(vm.toTravel(db),pct);assert.equal(vm.fromTravel(pct),db)}assert.equal(vm.faderIntent(empty,0),null);const live=vm.accept(empty,{...state,fader:{channel:"22",deviceEpoch:"9",graphRevision:"31",db:-12}});assert.deepEqual(vm.faderIntent(live,-12),{action:"soundPadFader",channel:"22",deviceEpoch:"9",graphRevision:"31",db:-12});assert.equal(vm.faderIntent(live,11),null);

const metered=vm.accept(live,{...state,revision:"5",fader:{...live.fader,meterValid:true,peakL:.25,peakR:.5}});
assert.equal(metered.fader.meterValid,true);assert.equal(metered.fader.peakR,.5);
const staleMeter=vm.accept(metered,{...state,revision:"6",fader:{...live.fader,meterValid:false,peakL:1,peakR:1}});
assert.equal(staleMeter.fader.peakL,0);assert.equal(staleMeter.fader.peakR,0);
const malformed=vm.accept(staleMeter,{...state,revision:"7",fader:{...live.fader,meterValid:true,peakL:-1,peakR:1}});
assert.equal(malformed.fader.meterValid,false);

const colored=vm.accept(malformed,{...state,revision:"8",pads:state.pads.map((p,i)=>i===0?{...p,color:"#3478ef"}:p)});
assert.equal(vm.colorFor(colored.pads[0],0),"#3478ef");assert.equal(vm.rgb("#3478ef"),"52 120 239");
assert.equal(vm.colorFor(empty.pads[0],0),vm.palette[0]);
assert.equal(vm.accept(colored,{...state,revision:"9",pads:state.pads.map((p,i)=>i===0?{...p,color:"url(evil)"}:p)}),colored);
assert.deepEqual(vm.switchIntent({...colored,fader:{...live.fader,mute:true}},"mute"),{action:"soundPadSwitch",channel:live.fader.channel,deviceEpoch:live.fader.deviceEpoch,graphRevision:live.fader.graphRevision,kind:"mute",enabled:false});
assert.equal(vm.switchIntent(colored,"pfl"),null);

assert.equal(vm.pageSize,10);assert.equal(empty.pads[19].id,19);

 // Meter-only accepted readback preserves pad identity, but an actual edit
 // or new trigger/PCM state gets a new projection, even at equal revision.
const unchanged=vm.accept(metered,{...state,revision:"5",fader:{...metered.fader,peakL:.3}});
assert.equal(unchanged.pads,metered.pads);
assert.equal(unchanged.fader.peakL,.3);
const edited=vm.accept(unchanged,{...state,revision:"5",pads:state.pads.map((p,i)=>i===19?{...p,label:"Hidden sample",ready:true,loaded:true,generation:"2"}:p)});
assert.equal(edited.pads[0],unchanged.pads[0]);assert.notEqual(edited.pads[19],unchanged.pads[19]);
assert.equal(edited.pads[19].label,"Hidden sample");
const retriggered=vm.accept(edited,{...edited,pads:edited.pads.map((p,i)=>i===0?{...p,lastTrigger:"9007199254740995"}:p)});
assert.notEqual(retriggered.pads[0],edited.pads[0]);assert.equal(retriggered.pads[19],edited.pads[19]);
const looped=vm.accept(retriggered,{...retriggered,pads:retriggered.pads.map((p,i)=>i===0?{...p,loop:true}:p)});
assert.equal(looped.pads[0].loop,true);assert.equal(looped.pads[1],retriggered.pads[1]);
assert.deepEqual(vm.trigger(looped,0),vm.trigger(retriggered,0));
assert.equal(vm.accept(looped,{...looped,pads:looped.pads.map((p,i)=>i===0?{...p,loop:"true"}:p)}),looped);

// The picker catalogue is independent of the fixed 20-pad layout/defaults.
assert.equal(vm.icons.length,32);assert.equal(new Set(vm.icons).size,32);
assert.equal(vm.swatches.length,32);assert.equal(new Set(vm.swatches).size,32);
assert.ok(vm.swatches.every(c=>vm.validColor(c)&&c!==""));assert.equal(vm.palette.length,20);
const native=fs.readFileSync(path.join(__dirname,"../src/NativeSoundPadController.h"),"utf8");
assert.deepEqual(JSON.parse("["+native.match(/static constexpr const char\* icons\[\]=\{([^}]+)\}/)[1]+"]"),vm.icons);
const renderer=fs.readFileSync(path.join(__dirname,"../site/preview-v2/assets/soundpad.js"),"utf8");
const glyphs=JSON.parse(renderer.match(/const glyphs=Object\.freeze\((\{[\s\S]*?\})\);/)[1]);
assert.deepEqual(Object.keys(glyphs),vm.icons);assert.equal(new Set(Object.values(glyphs)).size,32);
for(const name of vm.icons){const chosen=vm.accept(empty,{...state,pads:state.pads.map((p,i)=>i===0?{...p,icon:name}:p)});assert.equal(chosen.pads[0].icon,name);}
assert.equal(vm.accept(empty,{...state,pads:state.pads.map((p,i)=>i===0?{...p,icon:"invalid-icon"}:p)}),empty);

// Prevent near-duplicate swatches, not only identical hex. OKLab Euclidean
// distance is a perceptual spacing heuristic (not a color-vision guarantee).
const oklab=hex=>{
  const [r,g,b]=[1,3,5].map(i=>parseInt(hex.slice(i,i+2),16)/255).map(x=>x<=.04045?x/12.92:((x+.055)/1.055)**2.4);
  const l=Math.cbrt(.4122214708*r+.5363325363*g+.0514459929*b),m=Math.cbrt(.2119034982*r+.6806995451*g+.1073969566*b),s=Math.cbrt(.0883024619*r+.2817188376*g+.6299787005*b);
  return [.2104542553*l+.7936177850*m-.0040720468*s,1.9779984951*l-2.4285922050*m+.4505937099*s,.0259040371*l+.7827717662*m-.8086757660*s];
};
const labs=vm.swatches.map(oklab);
for(let i=0;i<labs.length;i++)for(let j=0;j<i;j++)assert.ok(Math.hypot(...labs[i].map((v,k)=>v-labs[j][k]))>=.075,vm.swatches[i]+" too close to "+vm.swatches[j]);
