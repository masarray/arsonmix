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
 root.innerHTML='<button class="knob" role="slider"><span class="well"></span><span class="knob-body"><span class="cap"><img draggable="false" alt="" src="knob.png"></span></span><svg viewBox="0 0 100 100" aria-hidden="true"><g class="arc"><line class="led-segment" x1="21.291" y1="82.103" x2="17.897" y2="78.709"/><line class="led-segment" x1="14.590" y1="74.514" x2="12.082" y2="70.421"/><line class="led-segment" x1="9.846" y1="65.570" x2="8.363" y2="61.005"/><line class="led-segment" x1="7.321" y1="55.766" x2="6.944" y2="50.981"/><line class="led-segment" x1="7.154" y1="45.644" x2="7.905" y2="40.903"/><line class="led-segment" x1="9.355" y1="35.762" x2="11.192" y2="31.327"/><line class="led-segment" x1="13.802" y1="26.667" x2="16.623" y2="22.784"/><line class="led-segment" x1="20.249" y1="18.861" x2="23.899" y2="15.744"/><line class="led-segment" x1="28.340" y1="12.776" x2="32.617" y2="10.597"/><line class="led-segment" x1="37.628" y1="8.748" x2="42.296" y2="7.628"/><line class="led-segment" x1="47.600" y1="7.000" x2="52.400" y2="7.000"/><line class="led-segment" x1="57.704" y1="7.628" x2="62.372" y2="8.748"/><line class="led-segment" x1="67.383" y1="10.597" x2="71.660" y2="12.776"/><line class="led-segment" x1="76.101" y1="15.744" x2="79.751" y2="18.861"/><line class="led-segment" x1="83.377" y1="22.784" x2="86.198" y2="26.667"/><line class="led-segment" x1="88.808" y1="31.327" x2="90.645" y2="35.762"/><line class="led-segment" x1="92.095" y1="40.903" x2="92.846" y2="45.644"/><line class="led-segment" x1="93.056" y1="50.981" x2="92.679" y2="55.766"/><line class="led-segment" x1="91.637" y1="61.005" x2="90.154" y2="65.570"/><line class="led-segment" x1="87.918" y1="70.421" x2="85.410" y2="74.514"/><line class="led-segment" x1="82.103" y1="78.709" x2="78.709" y2="82.103"/></g></svg><span class="pointer"></span></button><span class="lcd-recess"><span class="lcd-display"><output class="read"></output></span></span><span class="dial-label"></span>';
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
 knobs.set(key,{btn,arc,segments:[...arc.querySelectorAll(".led-segment")],read,lo,hi,last:null});
}
function draw(s){
 displayed=s.display;
 for(const [key,k] of knobs){const v=displayed[key];if(v===k.last)continue;k.last=v;const pct=(v-k.lo)/(k.hi-k.lo);
  k.btn.style.setProperty("--angle",(-135+270*pct)+"deg");const count=pct===0?0:Math.min(21,Math.round(pct*20)+1);for(let j=0;j<k.segments.length;j++)k.segments[j].classList.toggle("lit",j<count);
  k.read.textContent=fmt(key,v);k.btn.setAttribute("aria-valuenow",key==="trimDb"?v:Math.round(v*100));k.btn.setAttribute("aria-valuetext",fmt(key,v));}
 // Decorative heater follows accepted preview parameters, never audio activity or Smart.
 const a=s.accepted, enabled=a.enabled===true;
 // Parameter-driven visualization only. No claim of measured audio or heater physics.
 const heat=enabled?Math.max(0,Math.min(1,a.amount*(.45*a.bass+.15*a.body+.40*a.detail))):0;
 const hot=enabled;
 const tubeModule=el("tube-module");const heatValue=heat.toFixed(3);
 // Physical heater stays mostly stable while powered. The small fluorescence change is a parameter preview, not audio telemetry.
 const heaterValue=(enabled?.22+.78*Math.sqrt(heat):0).toFixed(3), blueValue="0.000";
 if(tubeModule.dataset.heater!==heaterValue||tubeModule.dataset.fluorescence!==blueValue){tubeModule.dataset.heat=heatValue;tubeModule.dataset.heater=heaterValue;tubeModule.dataset.fluorescence=blueValue;tubeModule.style.setProperty("--heater",heaterValue);tubeModule.style.setProperty("--fluorescence",blueValue);}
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
