// SPDX-License-Identifier: AGPL-3.0-only
// Presentation only; native accepted PCM state is authoritative.
(function(root,factory){const api=factory();if(typeof module==="object"&&module.exports)module.exports=api;if(root)root.ArSonSoundPadVM=api;})(typeof globalThis==="object"?globalThis:undefined,function(){
 "use strict";
 const id=v=>typeof v==="string"&&/^(0|[1-9][0-9]{0,19})$/.test(v)&&BigInt(v)<=18446744073709551615n;
 const icons=Object.freeze(["wave","laugh","clap","horn","bell","star","heart","drum","music","music-2","mic","headphones","speaker","volume-2","radio","guitar","piano","disc-3","party-popper","sparkles","zap","flame","bomb","siren","trophy","smile","ghost","dog","cloud-lightning","timer","circle-alert","car"]);
 const pageSize=10;
 const palette=Object.freeze(["#00e1bc","#ffc420","#00dbb8","#ff793d","#ff7036","#ff6e41","#ff8035","#ff753a","#ffd314","#ff2b7f","#ff282d","#1cc1ff","#a270f2","#72d86d","#ffb718","#4a9eff","#ff66a3","#5cd6ff","#b4dd66","#db9cff"]);
 // Preserved per-slot defaults above; picker is an independent curated catalogue.
 const swatches=Object.freeze(["#ff303d","#ff8740","#ffd52b","#a9e538","#25d878","#00e1bc","#19bfff","#4c79ff","#df286e","#bf6330","#b6a11f","#65842a","#167c49","#00868c","#246fba","#5941bd","#ff9bae","#ffc697","#fff0a3","#30b090","#a4dff1","#aebaff","#b080e0","#a020f0","#f43be2","#a23c8b","#822c42","#2020f0","#908090","#f2f0eb","#a5aeb9","#535b65"]);
 const validColor=v=>typeof v==="string"&&(v===""||/^#[0-9a-f]{6}$/i.test(v));
 const colorFor=(p,i)=>validColor(p?.color)&&p.color?p.color:palette[i];
 const rgb=color=>[1,3,5].map(i=>parseInt(color.slice(i,i+2),16)).join(" ");
 const empty=()=>({revision:"0",epoch:"0",applied:"0",routed:false,detached:false,error:"",fader:{channel:"0",deviceEpoch:"0",graphRevision:"0",db:0,meterValid:false,peakL:0,peakR:0,mute:false,solo:false,pflAvailable:false,pflApplied:false,pflSettled:false,pflRequested:false},pads:Array.from({length:palette.length},(_,i)=>({id:i,label:"Pad "+(i+1),icon:"wave",color:"",gain:.25,loop:false,loaded:false,ready:false,loading:false,active:false,generation:"0",lastTrigger:"0"}))});
 function accept(old,raw){
   if(!raw||!id(raw.epoch)||!id(raw.revision)||!id(raw.applied)||!Array.isArray(raw.pads)||raw.pads.length!==palette.length||BigInt(raw.epoch)<BigInt(old.epoch)||BigInt(raw.revision)<BigInt(old.revision))return old;
   if(!raw.pads.every((p,i)=>p&&p.id===i&&typeof p.label==="string"&&p.label.length<=64&&icons.includes(p.icon)&&(p.color===undefined||validColor(p.color))&&(p.loop===undefined||typeof p.loop==="boolean")&&id(p.generation)&&id(p.lastTrigger)&&Number.isFinite(p.gain)&&p.gain>=0&&p.gain<=1))return old;
   const f=raw.fader;const fader=f&&id(f.channel)&&id(f.deviceEpoch)&&id(f.graphRevision)&&Number.isFinite(f.db)&&f.db>=-60&&f.db<=10?{...f}:empty().fader;
   fader.meterValid=fader.channel!=="0"&&fader.meterValid===true&&
      Number.isFinite(fader.peakL)&&fader.peakL>=0&&Number.isFinite(fader.peakR)&&fader.peakR>=0;
   if(!fader.meterValid)fader.peakL=fader.peakR=0;
   const explicitPfl=typeof fader.pflRequested==="boolean";
 for(const key of ['mute','solo','pflAvailable','pflApplied','pflSettled','pflRequested'])fader[key]=fader.channel!=="0"&&fader[key]===true;
 if(!explicitPfl)fader.pflRequested=fader.pflApplied;
   if(!fader.pflAvailable)fader.pflApplied=fader.pflSettled=fader.pflRequested=false;
   // Meter-only snapshots must not allocate twenty new pad objects or
   // invalidate their visual projections. All native pad fields are compared.
   const pads=raw.pads.map((p,i)=>{
     const before=old.pads[i],color=p.color||"",loaded=p.loaded===true,ready=p.ready===true,loading=p.loading===true,active=p.active===true,loop=p.loop===true;
     return before&&before.id===p.id&&before.label===p.label&&before.icon===p.icon&&before.color===color&&
       before.gain===p.gain&&before.loop===loop&&before.loaded===loaded&&before.ready===ready&&before.loading===loading&&
       before.active===active&&before.generation===p.generation&&before.lastTrigger===p.lastTrigger?
       before:{id:p.id,label:p.label,icon:p.icon,color,gain:p.gain,loop,loaded,ready,loading,active,generation:p.generation,lastTrigger:p.lastTrigger};
   });
   return {fader,epoch:raw.epoch,revision:raw.revision,applied:raw.applied,routed:raw.routed===true,detached:raw.detached===true,error:typeof raw.error==="string"?raw.error.slice(0,256):"",pads:pads.every((p,i)=>p===old.pads[i])?old.pads:pads};
 }
 function trigger(model,i){const p=model.pads[i];return p?.ready?{action:"soundPadTrigger",pad:i,epoch:model.epoch,generation:p.generation}:null;}
 // Same calibrated travel as the current canonical mixer (parity test below).
 const taper=Object.freeze([[-60,0],[-48,15],[-36,27],[-24,39],[-12,54],[-6,65],[0,77],[6,92],[10,100]]);
 function convert(v,from,to){v=Math.max(taper[0][from],Math.min(taper.at(-1)[from],Number(v)));for(let i=1;i<taper.length;i++){const a=taper[i-1],b=taper[i];if(v<=b[from])return a[to]+(v-a[from])*(b[to]-a[to])/(b[from]-a[from]);}return taper.at(-1)[to];}
 const toTravel=db=>convert(db,0,1),fromTravel=pct=>convert(pct,1,0);
 function faderIntent(model,db){const f=model.fader;return f.channel!=="0"&&Number.isFinite(db)&&db>=-60&&db<=10?{action:"soundPadFader",channel:f.channel,deviceEpoch:f.deviceEpoch,graphRevision:f.graphRevision,db}:null;}
 function switchIntent(model,kind){const f=model.fader;if(f.channel==="0"||!["mute","solo","pfl"].includes(kind)||kind==="pfl"&&!f.pflAvailable)return null;
   return {action:"soundPadSwitch",channel:f.channel,deviceEpoch:f.deviceEpoch,graphRevision:f.graphRevision,kind,enabled:!(kind==="pfl"?f.pflRequested:f[kind])};
 }
 return Object.freeze({empty,accept,trigger,icons,palette,swatches,validColor,colorFor,rgb,taper,toTravel,fromTravel,pageSize,faderIntent,switchIntent});
});
