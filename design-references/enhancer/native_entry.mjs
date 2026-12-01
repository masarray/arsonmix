/* SPDX-License-Identifier: AGPL-3.0-only */
// Same V6 source mounted in the existing native WebView; no simulated transport.
const backend=window.__JUCE__?.backend;
if(!backend?.emitEvent||!backend?.addEventListener)return;
const catalog="armix.builtin.enhancer.v1";
const keys=["channelId","deviceEpoch","graphRevision","instanceId","slot"];
const same=(a,b)=>!!a&&!!b&&keys.every(k=>a[k]===b[k])&&(a.workspaceToken??"")===(b.workspaceToken??"");
const id=v=>typeof v==="string"&&/^[1-9][0-9]{0,19}$/.test(v)&&BigInt(v)<=18446744073709551615n;
const revision=v=>v==="0"||id(v);
const validParams=p=>p&&["amount","bass","body","detail","width"].every(k=>Number.isFinite(p[k])&&p[k]>=0&&p[k]<=1)&&Number.isFinite(p.trimDb)&&p.trimDb>=-12&&p.trimDb<=6&&typeof p.smart==="boolean";
function context(track,slot){
 const n=window.__ARMIX_NATIVE_M2__,view=n?.fxEditorState?.(),channelId=n?.nativeIdFor?.(track);
 if(!(view?.admitted||view?.logical)||view.retained||!id(channelId)||(view.logical?typeof view.workspaceToken!=="string"||!view.workspaceToken:!id(view.device?.epoch))||!id(view.graph?.revision)||!Number.isInteger(slot)||slot<0||slot>=8)return null;
 const row=view.graph.channels?.find(c=>c.id===channelId),fx=row?.inserts?.[slot];
 if(!fx||fx.catalogId!==catalog||typeof fx.id!=="string"||!fx.id||typeof fx.bypassed!=="boolean"||typeof row.fxRackBypassed!=="boolean"||(!view.logical&&typeof view.raw?.globalFxBypassed!=="boolean"))return null;
 const upstream=view.raw?.globalFxBypassed===true||row.fxRackBypassed;
 return {binding:{channelId,deviceEpoch:view.logical?"0":view.device.epoch,graphRevision:view.graph.revision,instanceId:fx.id,slot,...(view.logical?{workspaceToken:view.workspaceToken}:{})},enabled:!upstream&&!fx.bypassed,canToggle:!upstream};
}
const root=document.createElement("div");root.id="mxNativeEnhancerHost";root.hidden=true;
Object.assign(root.style,{position:"fixed",left:"0",top:"0",width:"min(924px,calc(100vw - 36px))",zIndex:"9000"});document.body.append(root);
const shadow=root.attachShadow({mode:"open"});
const font=document.createElement("style");font.textContent=enhancerFonts;document.head.append(font);
let active=null,serial=0;
function close(){const a=active;active=null;if(a){clearInterval(a.timer);a.editor?.dispose();}shadow.replaceChildren();root.hidden=true;}
function fault(a){if(active===a)close();}
function open(track,slot){
 const initial=context(track,slot);if(!initial)return false;
 close();const a={track,slot,binding:initial.binding,read:null,write:null,editor:null,identity:null,timer:null,powerPending:null,lastMeter:0};
 active=a;root.dataset.fxTrackId=String(track.id);root.dataset.fxSlot=String(slot);root.hidden=false;
 const style=document.createElement("style");style.textContent=enhancerStyle;
 const mount=document.createElement("div");mount.className="enhancer-shell";mount.innerHTML=enhancerMarkup;
 shadow.append(style,mount);shadow.querySelector(".unit").dataset.enabled="false";
 shadow.getElementById("bypass-shade").classList.add("is-on");
 shadow.getElementById("close").addEventListener("click",()=>{if(!a.editor)close();});
 function current(){
  const c=context(track,slot);if(!c)return null;
  return ["channelId","deviceEpoch","instanceId","slot","workspaceToken"].every(k=>c.binding[k]===a.binding[k])?c:null;
 }
 function request(action,extra={}){
  const c=current();if(!c)return null;
  const requestId="enh-"+(++serial).toString(36)+"-"+Date.now().toString(36);
  const binding=c.binding;
  try{backend.emitEvent("arMixAction",{...binding,requestId,action,...extra});}catch{return null;}
  return {requestId,binding,at:performance.now()};
 }
 a.current=current;
 const transport={
  native:true,powerState:()=>{
   const c=current();
   if(a.powerPending&&c&&(c.enabled===a.powerPending.expected||performance.now()-a.powerPending.at>8000))a.powerPending=null;
   return {enabled:!!c?.enabled,available:!!c,rackBypassed:!!c&&!c.canToggle,canToggle:!!c?.canToggle&&!a.powerPending};
  },
  togglePower:()=>{
   const c=current();if(!c?.canToggle||a.powerPending)return;
   a.powerPending={expected:!c.enabled,at:performance.now()};
   window.__ARMIX_NATIVE_M2__?.consumeAction?.(track,"slotPower",{dataset:{slot:String(slot)},closest:()=>({dataset:{insertId:c.binding.instanceId}})});
   a.editor?.refreshPower();
  },
  send:(m,receive)=>{
   if(active!==a||a.write||!current()||!validParams(m.params))return false;
   const req=request("nativeEnhancerSet",{command:{instance:m.identity.instanceId,epoch:m.identity.epoch,baseRevision:m.baseRevision,params:m.params,...(a.binding.workspaceToken?{stateHash:a.stateHash}:{})}});
   if(!req)return false;a.write={...req,local:m.requestId,receive};return true;
  }
 };
 a.transport=transport;
 function tick(){
  if(active!==a)return;
  if(root.hidden){close();return;}
  if(!current()||(a.write&&performance.now()-a.write.at>4000)||(a.read&&performance.now()-a.read.at>1500)){fault(a);return;}
  a.editor?.refreshPower();
  if(a.editor&&(!a.transport.powerState().enabled||performance.now()-a.lastMeter>350))a.editor.paintMeter(null);
  if(!a.read&&!a.write&&(!a.binding.workspaceToken||!a.editor)){a.read=request("nativeEnhancerSnapshot",{includePresets:!a.editor});if(!a.read)fault(a);}
 }
 a.timer=setInterval(tick,50);tick();return active===a;
}
function receive(kind,p){
 const a=active;if(!a)return;
 const pending=kind==="snapshot"?a.read:a.write;
 if(!pending||p?.requestId!==pending.requestId||!same(p,pending.binding))return;
 if(!a.current()){fault(a);return;}
 if(kind==="queue"){
  if(p.ok!==true){a.write=null;pending.receive({identity:a.identity,requestId:pending.local,ok:false,error:"Native queue rejected"});}
  return;
 }
 const s=p.snapshot;
 if(a.binding.workspaceToken&&p.ok===true){if(typeof s?.stateHash!=="string"||!/^[0-9a-f]{64}$/.test(s.stateHash)){fault(a);return;}a.stateHash=s.stateHash;}
 if(kind==="ack"){
  a.write=null;
  if(p.ok!==true||!s||s.instance!==a.identity.instanceId||s.epoch!==a.identity.epoch||!revision(s.revision)||!validParams(s.params)){fault(a);return;}
  if(!pending.receive({identity:a.identity,requestId:pending.local,ok:true,revision:s.revision,params:s.params})){fault(a);return;}
 }else{
  a.read=null;
  if(p.ok!==true||!s||!id(s.instance)||!id(s.epoch)||!revision(s.revision)||!validParams(s.params)){fault(a);return;}
  if(!a.editor){
   if(!Array.isArray(s.presets)||s.presets.length!==7||!s.presets.every(x=>typeof x.id==="string"&&typeof x.name==="string"&&validParams(x.params))||!s.presets.some(x=>x.id==="signature")){fault(a);return;}
   a.identity=Object.freeze({instanceId:s.instance,epoch:s.epoch});
   a.editor=mountEnhancer({scope:shadow,manifest:{presets:s.presets},initial:{params:s.params,identity:a.identity,revision:s.revision},transport:a.transport,onClose:close,assetPrefix:"assets/enhancer-"});
  }else{
   if(s.instance!==a.identity.instanceId||s.epoch!==a.identity.epoch){fault(a);return;}
   if(a.write||BigInt(s.revision)<BigInt(a.editor.snapshot().revision))return;
   if(s.revision!==a.editor.snapshot().revision){fault(a);return;}
  }
 }
 if(s.meter&&revision(s.meter.frames)){a.lastMeter=performance.now();a.editor?.paintMeter(s.meter);}
}
for(const [kind,event] of [["snapshot","arMixBuiltinEnhancerSnapshot"],["queue","arMixBuiltinEnhancerQueue"],["ack","arMixBuiltinEnhancerAck"]])backend.addEventListener(event,p=>receive(kind,p));
window.addEventListener("pagehide",close,{once:true});
window.ArSonMixNativeEnhancer=Object.freeze({open,close,refreshPower:()=>active?.editor?.refreshPower()});
