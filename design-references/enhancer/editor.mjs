/* SPDX-License-Identifier: AGPL-3.0-only */
import {createEnhancerViewModel} from "./EnhancerViewModel.mjs";
const manifest=await fetch("./presets.json").then(r=>{if(!r.ok)throw Error("manifest unavailable");return r.json();});
const presets=manifest.presets;
let current=presets.findIndex(p=>p.id==="signature"), revision=0,vm,disposed=false;
const identity={instanceId:"design-preview",epoch:"1"};
const controller=new AbortController(), signal=controller.signal, timers=new Set();
const later=(fn,ms)=>{const t=setTimeout(()=>{timers.delete(t);if(!disposed)fn();},ms);timers.add(t);return t;};
const cancel=t=>{clearTimeout(t);timers.delete(t);};
const select=document.querySelector("#preset");
for(const p of presets){const option=document.createElement("option");option.value=p.id;option.textContent=p.name;select.append(option);}
const el=id=>document.getElementById(id), fields={amount:"ENHANCE",bass:"BASS",body:"BODY",detail:"DETAIL",width:"WIDTH",trimDb:"TRIM"};
const knobs=new Map();
let displayed=presets[current].params;
const fmt=(key,v)=>key==="trimDb"?(v>0?"+":"")+v.toFixed(1)+" dB":Math.round(v*100)+"%";
const set=(key,v,done)=>vm.edit({[key]:v},done);
for(const [key,label] of Object.entries(fields)){
 const root=el(key), isTrim=key==="trimDb", lo=isTrim?-12:0, hi=isTrim?6:1, step=isTrim?.1:.01;
 root.innerHTML='<button class="knob" role="slider"><span class="well"></span><span class="knob-body"><span class="cap"><img draggable="false" alt="" src="knob.png"></span></span><svg viewBox="0 0 100 100" aria-hidden="true"><path class="track" d="M 19.594 80.406 A 43 43 0 1 1 80.406 80.406" pathLength="100"/><g class="arc" stroke-dasharray="0 100"><path class="led-halo" d="M 19.594 80.406 A 43 43 0 1 1 80.406 80.406" pathLength="100"/><path class="led-body" d="M 19.594 80.406 A 43 43 0 1 1 80.406 80.406" pathLength="100"/><path class="led-core" d="M 19.594 80.406 A 43 43 0 1 1 80.406 80.406" pathLength="100"/></g></svg><span class="pointer"></span></button><span class="lcd-recess"><span class="lcd-glass"><output class="read"></output></span></span><span class="dial-label"></span>';
 const btn=root.querySelector("button"),arc=root.querySelector(".arc"),read=root.querySelector("output");
 root.querySelector(".dial-label").textContent=label;
 btn.setAttribute("aria-label",label);btn.setAttribute("aria-valuemin",isTrim?lo:0);btn.setAttribute("aria-valuemax",isTrim?hi:100);
 const clamp=v=>Math.min(hi,Math.max(lo,Math.round(v/step)*step));
 let drag=null;
 btn.addEventListener("pointerdown",e=>{if(e.button!==0)return;btn.setPointerCapture(e.pointerId);drag={id:e.pointerId,y:e.clientY,value:displayed[key],last:displayed[key]};e.preventDefault();btn.focus();},{signal});
 btn.addEventListener("pointermove",e=>{if(!drag||drag.id!==e.pointerId)return;const v=clamp(drag.value+(drag.y-e.clientY)*(hi-lo)/(e.shiftKey?840:155));if(v!==drag.last){drag.last=v;set(key,v,false);}},{signal});
 const end=e=>{if(!drag||drag.id!==e.pointerId)return;const last=drag.last;drag=null;set(key,last,true);};
 for(const type of ["pointerup","pointercancel","lostpointercapture"])btn.addEventListener(type,end,{signal});
 btn.addEventListener("keydown",e=>{let v=displayed[key];if(e.key==="ArrowUp"||e.key==="ArrowRight")v+=step*(e.shiftKey?1:5);else if(e.key==="ArrowDown"||e.key==="ArrowLeft")v-=step*(e.shiftKey?1:5);else if(e.key==="Home")v=lo;else if(e.key==="End")v=hi;else return;e.preventDefault();set(key,clamp(v),true);},{signal});
 btn.addEventListener("wheel",e=>{if(e.ctrlKey||e.metaKey||Math.abs(e.deltaX)>Math.abs(e.deltaY))return;e.preventDefault();set(key,clamp(displayed[key]-Math.sign(e.deltaY)*step*(e.shiftKey?1:3)),false);},{passive:false,signal});
 btn.addEventListener("dblclick",()=>set(key,presets[current].params[key],true),{signal});
 knobs.set(key,{btn,arc,read,lo,hi,last:null});
}
function draw(s){
 displayed=s.display;
 for(const [key,k] of knobs){const v=displayed[key];if(v===k.last)continue;k.last=v;const pct=(v-k.lo)/(k.hi-k.lo);
  k.btn.style.setProperty("--angle",(-135+270*pct)+"deg");k.arc.setAttribute("stroke-dasharray",(pct*100)+" 100");k.arc.style.opacity=pct>0?"1":"0";
  k.read.textContent=fmt(key,v);k.btn.setAttribute("aria-valuenow",key==="trimDb"?v:Math.round(v*100));k.btn.setAttribute("aria-valuetext",fmt(key,v));}
 // Decorative heater follows accepted preview parameters, never audio activity or Smart.
 const a=s.accepted, enabled=a.enabled===true, hot=enabled&&a.amount>0&&[a.bass,a.body,a.detail,a.width].some(v=>v>0);
 const tube=el("tube-module");if(tube.dataset.hot!==String(hot)){tube.dataset.hot=String(hot);el("tube-state").textContent=hot?"Heater active":"Heater idle";}
 const power=el("power");power.disabled=s.pending&&s.display.enabled!==enabled;power.dataset.fxState=enabled?"on":"off";power.setAttribute("aria-pressed",String(enabled));power.title=enabled?"Enhancer enabled (preview)":"Enhancer bypassed (preview)";document.querySelector(".unit").dataset.enabled=String(enabled);el("bypass-shade").classList.toggle("is-on",!enabled);
 el("smart").setAttribute("aria-pressed",String(displayed.smart));el("transaction-status").textContent=s.error?"Preview error":s.pending?"Applying preview edit":enabled?"Enhancer enabled":"Enhancer bypassed";
}
vm=createEnhancerViewModel({initial:{params:{...presets[current].params,enabled:true},revision:"0",identity},changed:draw,schedule:later,cancel,
 send:m=>{later(()=>vm.receive({identity,requestId:m.requestId,ok:true,revision:String(++revision),params:m.params}),16);return true;}});
function recall(index){current=(index+presets.length)%presets.length;select.value=presets[current].id;vm.edit(presets[current].params,true);}
select.addEventListener("change",()=>recall(presets.findIndex(p=>p.id===select.value)),{signal});
el("prev").addEventListener("click",()=>recall(current-1),{signal});el("next").addEventListener("click",()=>recall(current+1),{signal});
el("smart").addEventListener("click",()=>vm.edit({smart:!displayed.smart},true),{signal});
// Preview-only graph state, through the same accepted-state transaction seam.
// Native integration must use existing host rack/insert enabled readback, not this fixture.
el("power").addEventListener("click",()=>vm.edit({enabled:!vm.snapshot().accepted.enabled},true),{signal});
function paintIllustrativeMeter(){
 // Fixed illustrative dBFS values; no PCM source or animation loop.
 // Canonical optical travel: 140px = ten complete 14px cells.
 const step=db=>Math.max(0,Math.min(10,Math.round((db+60)/60*10)));
 for(const [id,db,peak] of [["l",-9.4,-3.0],["r",-15.2,-9.0]]){
  el("meter-"+id).style.setProperty("--lit",step(db)*10+"%");
  const hold=el("hold-"+id);hold.style.setProperty("--peak-extent",step(peak)*14+"px");hold.style.opacity="1";
 }
 el("meter-level").textContent="−9.4 dBFS";
}
paintIllustrativeMeter();
function dispose(){if(disposed)return;disposed=true;vm.dispose();controller.abort();for(const t of timers)clearTimeout(t);timers.clear();}
el("close").addEventListener("click",()=>{dispose();document.querySelector(".unit").hidden=true;el("closed-preview").hidden=false;el("reopen").focus();},{signal});
el("reopen").addEventListener("click",()=>location.reload(),{once:true});
select.value=presets[current].id;draw(vm.snapshot());
window.addEventListener("pagehide",dispose,{once:true});
