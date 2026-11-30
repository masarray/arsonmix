// SPDX-License-Identifier: AGPL-3.0-only
// Presentation only; native accepted PCM state is authoritative.
(function(root,factory){const api=factory();if(typeof module==="object"&&module.exports)module.exports=api;if(root)root.ArSonSoundPadVM=api;})(typeof globalThis==="object"?globalThis:undefined,function(){
 "use strict";
 const id=v=>typeof v==="string"&&/^(0|[1-9][0-9]{0,19})$/.test(v)&&BigInt(v)<=18446744073709551615n;
 const icons=Object.freeze(["wave","laugh","clap","horn","bell","star","heart","drum"]);
 const empty=()=>({revision:"0",epoch:"0",applied:"0",routed:false,detached:false,error:"",pads:Array.from({length:8},(_,i)=>({id:i,label:"Pad "+(i+1),icon:"wave",gain:.25,loaded:false,ready:false,loading:false,active:false,generation:"0",lastTrigger:"0"}))});
 function accept(old,raw){
   if(!raw||!id(raw.epoch)||!id(raw.revision)||!id(raw.applied)||!Array.isArray(raw.pads)||raw.pads.length!==8||BigInt(raw.epoch)<BigInt(old.epoch)||BigInt(raw.revision)<BigInt(old.revision))return old;
   if(!raw.pads.every((p,i)=>p&&p.id===i&&typeof p.label==="string"&&p.label.length<=64&&icons.includes(p.icon)&&id(p.generation)&&id(p.lastTrigger)&&Number.isFinite(p.gain)&&p.gain>=0&&p.gain<=1))return old;
   return {epoch:raw.epoch,revision:raw.revision,applied:raw.applied,routed:raw.routed===true,detached:raw.detached===true,error:typeof raw.error==="string"?raw.error.slice(0,256):"",pads:raw.pads.map(p=>({...p,loaded:p.loaded===true,ready:p.ready===true,loading:p.loading===true,active:p.active===true}))};
 }
 function trigger(model,i){const p=model.pads[i];return p?.ready&&model.routed?{action:"soundPadTrigger",pad:i,epoch:model.epoch,generation:p.generation}:null;}
 return Object.freeze({empty,accept,trigger,icons});
});
