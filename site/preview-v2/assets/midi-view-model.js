// SPDX-License-Identifier: AGPL-3.0-only
// Presentation model only. No MIDI input, native state mutation or persistence.
(function(root,factory){const api=factory();if(typeof module==="object"&&module.exports)module.exports=api;else root.ArSonMidiVM=api;})(globalThis,function(){
 "use strict";
 const id=v=>typeof v==="string"&&/^(0|[1-9][0-9]{0,19})$/.test(v)&&BigInt(v)<=18446744073709551615n;
 const label=v=>typeof v==="string"&&v.length<=128;
 const validRange=(r)=>Number.isInteger(r.low)&&Number.isInteger(r.high)&&r.low>=0&&r.high<=100&&r.low<r.high&&typeof r.inverted==="boolean";
 const phases=["idle","armed","candidate","pending"];
 const modes=["Pickup","Toggle","Absolute","Relative","Trigger"];
 const states=["Active","Waiting for pickup","Disconnected","Target unavailable","Disabled"];
 const empty=()=>({sequence:"0",revision:"0",context:"0",session:"0",phase:"idle",target:"",message:"",devices:[],targets:[],mappings:[]});
 function accept(old,raw){
   if(!raw||!["sequence","revision","context","session"].every(k=>id(raw[k]))||
      BigInt(raw.sequence)<=BigInt(old.sequence)||
      (raw.session===old.session&&(BigInt(raw.revision)<BigInt(old.revision)||BigInt(raw.context)<BigInt(old.context)))||
      !phases.includes(raw.phase)||!label(raw.target)||!label(raw.message))return old;
   if(raw.profileNames!==undefined&&(!Array.isArray(raw.profileNames)||raw.profileNames.length>32||!raw.profileNames.every(n=>typeof n==="string"&&/^[A-Za-z0-9 _-]{1,48}$/.test(n)&&n.trim()===n)||typeof raw.profileBusy!=="boolean"))return old;
   if(raw.feedback!==undefined){const f=raw.feedback;if(!f||(f.protocol!==undefined&&!["leds","cc","mcu"].includes(f.protocol))||!Array.isArray(f.outputs)||f.outputs.length>32||!f.outputs.every(o=>o&&id(o.id)&&label(o.label))||!id(f.input)||!id(f.output)||!Number.isInteger(f.channel)||f.channel< -1||f.channel>15||typeof f.ready!=="boolean"||typeof f.active!=="boolean"||!label(f.message))return old;}
   if(raw.followSelection!==undefined&&(typeof raw.followSelection!=="boolean"||!id(raw.followToken)))return old;
   if(raw.surfaceChannels!==undefined&&(!Array.isArray(raw.surfaceChannels)||raw.surfaceChannels.length>2048||!id(raw.selectedChannel)||!raw.surfaceChannels.every(c=>c&&id(c.id)&&c.id!=="0"&&label(c.label))))return old;
   if(raw.bankEnabled!==undefined&&(typeof raw.bankEnabled!=="boolean"||!Number.isInteger(raw.bankPage)||!Number.isInteger(raw.bankCount)||raw.bankCount<0||raw.bankCount>2048||raw.bankPage<0||raw.bankPage>=Math.max(1,raw.bankCount)))return old;
   if(!Array.isArray(raw.devices)||raw.devices.length>16||!Array.isArray(raw.targets)||raw.targets.length>2048||!Array.isArray(raw.mappings)||raw.mappings.length>2048)return old;
   const unique=a=>new Set(a.map(x=>x.id)).size===a.length;
   if(!raw.devices.every(d=>d&&id(d.id)&&d.id!=="0"&&label(d.label)&&typeof d.connected==="boolean"&&typeof d.enabled==="boolean")||!unique(raw.devices))return old;
   if(!raw.targets.every(t=>t&&id(t.id)&&t.id!=="0"&&label(t.label)&&typeof t.admitted==="boolean")||!unique(raw.targets))return old;
   if(!raw.mappings.every(m=>m&&id(m.id)&&m.id!=="0"&&id(m.device)&&id(m.target)&&label(m.hardware)&&label(m.label)&&(m.deviceLabel===undefined||label(m.deviceLabel))&&(m.low===undefined||validRange(m))&&modes.includes(m.mode)&&states.includes(m.status))||!unique(raw.mappings))return old;
   return {...raw,devices:raw.devices.map(x=>({...x})),targets:raw.targets.map(x=>({...x})),mappings:raw.mappings.map(x=>({...x}))};
 }
 function command(model,requestId,action,payload={}){
   if(!id(requestId)||requestId==="0"||!["list","enable","learn","cancel","remove","relearn","replace","bank","feedback","profileSave","profileLoad","configure","fxBrowse","showBrowse","selectChannel","focusFx","followSelection"].includes(action))return null;
   if(["profileSave","profileLoad"].includes(action)&&(model.phase!=="idle"||model.profileBusy||!model.devices.some(d=>d.id===payload.device&&d.enabled&&d.connected)||typeof payload.name!=="string"||!/^[A-Za-z0-9 _-]{1,48}$/.test(payload.name)||payload.name.trim()!==payload.name||(action==="profileLoad"&&!model.profileNames?.includes(payload.name))))return null;
   if(action==="feedback"&&(model.phase!=="idle"||typeof payload.enabled!=="boolean"||!model.feedback||(payload.enabled?(!model.devices.some(d=>d.id===payload.device&&d.enabled&&d.connected)||!model.feedback.outputs.some(o=>o.id===payload.output)||(payload.protocol!==undefined&&!["leds","cc","mcu"].includes(payload.protocol))||(payload.protocol!=="mcu"&&(!Number.isInteger(payload.channel)||payload.channel<0||payload.channel>15))||model.feedback.active):!model.feedback.ready)))return null;
   if(action==="followSelection"&&(model.phase!=="idle"||typeof model.followSelection!=="boolean"||typeof payload.enabled!=="boolean"||!id(payload.channel)||(payload.channel!=="0"&&!model.surfaceChannels?.some(c=>c.id===payload.channel))))return null;
   if(action==="focusFx"&&(model.phase!=="idle"||model.focusFx!==true||!id(payload.target)||(payload.target!=="0"&&!model.targets.some(t=>t.id===payload.target&&t.admitted&&t.operation==="SET_FX_SLOT_BYPASS"))))return null;
   if(action==="selectChannel"&&(model.phase!=="idle"||!id(payload.channel)||!Array.isArray(model.surfaceChannels)||(payload.channel!=="0"&&!model.surfaceChannels.some(c=>c.id===payload.channel))))return null;
   if(action==="bank"&&(model.phase!=="idle"||typeof payload.enabled!=="boolean"||!Number.isInteger(payload.page)||payload.page<0||payload.page>=Math.max(1,model.bankCount??0)))return null;
   if(action==="enable"&&!model.devices.some(d=>d.id===payload.device&&d.connected))return null;
   if(action==="showBrowse"&&(model.phase!=="idle"||model.showBrowse!==true))return null;
   if(action==="fxBrowse"&&(model.phase!=="idle"||!model.targets.some(t=>t.id===payload.target&&t.admitted&&t.operation==="SET_FX_SLOT_BYPASS")))return null;
   const capturing=action==="learn"||action==="relearn";
   if((capturing||action==="configure")&&(payload.low!==undefined||payload.high!==undefined||payload.inverted!==undefined)&&!validRange(payload))return null;
   if(action==="configure"&&(model.phase!=="idle"||!model.mappings.some(m=>m.id===payload.mapping)||!validRange(payload)||!Number.isInteger(payload.mode)||payload.mode<0||payload.mode>4))return null;
   if(capturing&&payload.mode!==undefined&&(!Number.isInteger(payload.mode)||payload.mode<0||payload.mode>4))return null;
   if(capturing&&(model.phase!=="idle"||!model.devices.some(d=>d.connected&&d.enabled&&(payload.device===undefined||d.id===payload.device))))return null;
   if(action==="learn"&&!model.targets.some(t=>t.id===payload.target&&t.admitted))return null;
   if(["remove","relearn"].includes(action)&&(!model.mappings.some(m=>m.id===payload.mapping)||model.phase!=="idle"))return null;
   if(action==="relearn"&&!model.targets.some(t=>t.id===model.mappings.find(m=>m.id===payload.mapping)?.target&&t.admitted))return null;
   if(action==="cancel"&&model.phase==="pending")return null;
   if(action==="replace"&&model.phase!=="candidate")return null;
   return {schemaVersion:1,requestId,action,expectedSessionId:model.session,expectedMappingRevision:model.revision,expectedContextEpoch:model.context,payload};
 }
 const deviceName=(model,m)=>m.deviceLabel||model.devices.find(d=>d.id===m.device)?.label||"Unknown controller";
 const filter=(model,query,device="")=>{const q=query.trim().toLowerCase();return model.mappings.filter(m=>(!device||m.device===device)&&[m.hardware,m.label,m.mode,m.status,deviceName(model,m)].some(s=>s.toLowerCase().includes(q)));};
 return Object.freeze({empty,accept,command,filter,deviceName});
});
