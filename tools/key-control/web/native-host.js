/* SPDX-License-Identifier: AGPL-3.0-only */
(()=>{
"use strict";
const backend=window.__JUCE__?.backend;
if(!backend?.emitEvent||!backend?.addEventListener)return;
const catalog="armix.builtin.key-control.v1";
const fields=["channelId","deviceEpoch","graphRevision","instanceId","slot","workspaceToken"];
const stable=fields.filter(k=>k!=="graphRevision");
const same=(a,b,keys=fields)=>!!a&&!!b&&keys.every(k=>a[k]===b[k]);
const validKey=n=>Number.isInteger(n)&&n>=-6&&n<=6;
const validSnapshot=s=>s&&validKey(s.semitones)&&typeof s.revision==="string"&&/^(0|[1-9][0-9]{0,19})$/.test(s.revision)&&typeof s.busy==="boolean";
function context(track,slot){
 const n=window.__ARMIX_NATIVE_M2__,view=n?.fxEditorState?.(),channelId=n?.nativeIdFor?.(track);
 if(!(view?.admitted||view?.logical)||view.retained||(view.logical&&!view.workspaceToken)||typeof channelId!=="string"||(!view.logical&&typeof view.device?.epoch!=="string")||typeof view.graph?.revision!=="string"||!Number.isInteger(slot)||slot<0||slot>=8)return null;
 const row=view.graph.channels?.find(c=>c.id===channelId),fx=row?.inserts?.[slot];
 if(fx?.catalogId!==catalog||typeof fx.id!=="string"||!fx.id||typeof fx.bypassed!=="boolean"||typeof row.fxRackBypassed!=="boolean"||typeof view.raw?.globalFxBypassed!=="boolean")return null;
 return {binding:{channelId,deviceEpoch:view.logical?"0":view.device.epoch,graphRevision:view.graph.revision,instanceId:fx.id,slot,...(view.logical?{workspaceToken:view.workspaceToken}:{})},
 power:view.raw.globalFxBypassed?"GLOBAL":row.fxRackBypassed?"RACK":fx.bypassed?"SLOT":"ON"};
}
const root=document.createElement("div");root.id="mxNativeKeyControlHost";root.hidden=true;
Object.assign(root.style,{position:"fixed",left:"0",top:"0",width:"716px",height:"302px",zIndex:"9000"});
root.addEventListener("contextmenu",event=>event.preventDefault());
document.body.append(root);
let active=null,serial=0;
function close(){const a=active;active=null;if(a)clearInterval(a.timer);root.replaceChildren();root.hidden=true;}
function current(a){const c=context(a.track,a.slot);return same(c?.binding,a.binding,stable)?c:null;}
function request(a,action,extra={}){
 const c=current(a);if(!c)return null;
 const p={requestId:"key-"+String(++serial),binding:c.binding,at:performance.now()};
 try{backend.emitEvent("arMixAction",{...p.binding,requestId:p.requestId,action,...extra});}catch{return null;}
 return p;
}
function paint(a,correct=false){
 if(active!==a||!a.frameReady||!a.snapshot)return;
 const c=current(a);
 const fingerprint=JSON.stringify([a.snapshot.semitones,c?.power,!!c,!!a.powerPending]);
 if(!correct&&a.lastPaint===fingerprint)return;
 a.lastPaint=fingerprint;
 a.frame.contentWindow?.postMessage({keycontrol:true,type:"state",semitones:a.snapshot.semitones,
 available:!!c,power:c?.power||"UNAVAILABLE",powerPending:!!a.powerPending,correct,intentSequence:a.intentSequence},location.origin);
}
function read(a){if(!a.read&&!a.write){a.read=request(a,"nativeKeyControlSnapshot");if(!a.read)close();}}
function pump(a){
 if(active!==a||a.read||a.write||!a.snapshot||a.snapshot.busy||a.desired===null)return;
 const k=a.desired;
 if(k===a.snapshot.semitones){a.desired=null;return;}
 a.write=request(a,"nativeKeyControlSet",{semitones:k,baseRevision:a.snapshot.revision,...(a.binding.workspaceToken?{stateHash:a.snapshot.stateHash}:{})});
 if(!a.write)close();else a.write.key=k;
}
function tick(a){
 if(active!==a)return;
 if(root.hidden||!current(a)||(!a.frameReady&&performance.now()-a.opened>3000)||
    (a.read&&performance.now()-a.read.at>(a.binding.workspaceToken?4500:2000))||(a.write&&performance.now()-a.write.at>(a.binding.workspaceToken?8000:4000))){close();return;}
 const c=current(a);
 // Do not wait for a stale graph request to time out. Re-read the new
 // exact revision; the native mailbox still fences any unconsumed edit.
 if((a.read&&!same(a.read.binding,c.binding))||(a.write&&!same(a.write.binding,c.binding))){
  a.read=a.write=null;a.snapshot=null;a.desired=null;read(a);return;
 }
 if(a.powerPending&&(c.power===a.powerPending.expected||performance.now()-a.powerPending.at>8000))a.powerPending=null;
 if(a.binding.workspaceToken&&a.snapshot&&!same(a.snapshotBinding,c.binding)){
  a.snapshot=null;read(a);return;
 }
 paint(a);pump(a);
 if(!a.read&&!a.write&&(!a.snapshot||a.snapshot.busy||(!a.binding.workspaceToken&&performance.now()-a.lastRead>500)))read(a);
}
function open(track,slot){
 const c=context(track,slot);if(!c)return false;
 close();
 const frame=document.createElement("iframe");
 frame.setAttribute("aria-label","KeyControl");frame.src="assets/keycontrol-native.html";
 Object.assign(frame.style,{width:"100%",height:"100%",border:"0",display:"block",visibility:"hidden"});
 const a={track,slot,binding:c.binding,frame,frameReady:false,snapshot:null,desired:null,intentSequence:0,
 read:null,write:null,powerPending:null,lastRead:0,opened:performance.now(),timer:null};
 active=a;root.dataset.fxTrackId=String(track.id);root.dataset.fxSlot=String(slot);
 root.append(frame);root.hidden=false;
 a.timer=setInterval(()=>tick(a),100);read(a);return active===a;
}
function receive(kind,p){
 const a=active;if(!a)return;
 const pending=kind==="snapshot"?a.read:a.write;
 if(!pending||p?.requestId!==pending.requestId||!same(p,pending.binding))return;
 const c=current(a);if(!c){close();return;}
 if(!same(c.binding,pending.binding)){
  a.read=a.write=null;a.snapshot=null;a.desired=null;read(a);return;
 }
 // Reject only the submitted intent, never a newer coalesced command.
 // Refresh authoritative state before submitting a distinct newer intent;
 // the rejected command itself is not automatically replayed.
 function reconcileRejected(){
  if(a.desired===pending.key)a.desired=null;
  a.write=null;a.snapshot=null;read(a);
 }
 if(kind==="queue"){
  if(p.ok!==true)reconcileRejected();
  return;
 }
 if(kind==="snapshot")a.read=null;else a.write=null;
 if(p.ok!==true||!validSnapshot(p.snapshot)||(a.binding.workspaceToken&&!/^[0-9a-f]{64}$/.test(p.snapshot?.stateHash||""))){
  if(kind==="ack"){reconcileRejected();return;}
  close();return;
 }
 a.snapshot=p.snapshot;a.snapshotBinding=pending.binding;a.lastRead=performance.now();
 if(a.desired===a.snapshot.semitones)a.desired=null;
 paint(a,a.desired===null);
 pump(a);
}
for(const [kind,event] of [["snapshot","arMixBuiltinKeyControlSnapshot"],["queue","arMixBuiltinKeyControlQueue"],["ack","arMixBuiltinKeyControlAck"]])backend.addEventListener(event,p=>receive(kind,p));
window.addEventListener("message",e=>{
 const a=active;if(!a||e.source!==a.frame.contentWindow||e.origin!==location.origin||e.data?.keycontrol!==true)return;
 const m=e.data,c=current(a);
 if(!c){close();return;}
 if(m.type==="ready"){
  // Show the hardware face as soon as it can render. The frame independently
  // gates edits and numeric readback on the first accepted mixer snapshot.
  a.frameReady=true;a.frame.style.visibility="visible";paint(a,true);return;
 }
 if(m.type==="close"){close();return;}
 if(m.type==="raise"){window.ArSonMixFxWorkspace?.raise(root);return;}
 if(m.type==="move"&&Number.isFinite(m.dx)&&Number.isFinite(m.dy)){window.__ARMIX_NATIVE_INLINE_FX_CLIP__?.move(root,m.dx,m.dy);return;}
 // The visible frame can finish a gesture while a reconciliation read
 // is in flight. Retain the latest intent, but pump only after snapshot.
 if(!a.frameReady||a.frame.style.visibility!=="visible")return;
 if(m.type==="key"&&validKey(m.semitones)&&Number.isSafeInteger(m.intentSequence)&&m.intentSequence>a.intentSequence){
  a.intentSequence=m.intentSequence;a.desired=m.semitones;pump(a);
 }
 if(!a.snapshot)return;
 if(m.type==="power"&&!a.powerPending&&["ON","SLOT"].includes(c.power)){
  a.powerPending={expected:c.power==="ON"?"SLOT":"ON",at:performance.now()};
  window.__ARMIX_NATIVE_M2__?.consumeAction?.(a.track,"slotPower",{dataset:{slot:String(a.slot)},closest:()=>({dataset:{insertId:c.binding.instanceId}})});
  paint(a);
 }
});
window.addEventListener("pagehide",close,{once:true});
window.ArSonMixNativeKeyControl=Object.freeze({open,close,refreshPower:()=>{if(active)paint(active);}});
})();
