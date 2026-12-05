/* SPDX-License-Identifier: AGPL-3.0-only */
// Appended to the exact V6.1 master. The original hardware face and spring
// animation are untouched. Only accepted native state drives numeric readback.
(()=>{
"use strict";
if(parent===window)return;
const origin=location.origin;
const send=(type,data={})=>parent.postMessage({keycontrol:true,type,...data},origin);
let accepted=null,available=false,applying=false;
let intentSequence=0;
const originalGo=go,originalReport=report;
function paintAccepted(){
 const value=accepted===null?"—":fmt(accepted);
 if(readout.textContent!==value)readout.textContent=value;
 if(accepted===null){
  wheel.removeAttribute("aria-valuenow");
  wheel.setAttribute("aria-valuetext","Waiting for mixer state");
  return;
 }
 const spoken=value+" semitones";
 if(wheel.getAttribute("aria-valuenow")!==String(accepted))wheel.setAttribute("aria-valuenow",accepted);
 if(wheel.getAttribute("aria-valuetext")!==spoken)wheel.setAttribute("aria-valuetext",spoken);
}
report=function(){originalReport();paintAccepted();};
go=function(n,queued=true,kick=0){
 if(!available&&!applying)return;
 originalGo(n,queued,kick);
 if(!applying&&!drag)send("key",{semitones:command,intentSequence:++intentSequence});
};
function sync(n,correct){
 accepted=n;paintAccepted();
 // A receipt for an earlier edit may arrive during a NEW pointer gesture.
 // It updates accepted readback but must not steal the current pointer capture.
 // The new release will submit its own intent against the latest revision.
 if(correct&&!drag&&command!==n){
  applying=true;
  originalGo(n,true);
  applying=false;
 }
}
const power=document.querySelector("#bypass");
for(const item of panel.querySelectorAll("[title]"))item.removeAttribute("title");
document.addEventListener("contextmenu",event=>event.preventDefault(),true);
function setAvailable(value){
 available=value;
 for(const id of ["flat","sharp","reset"])document.getElementById(id).disabled=!available;
 wheel.setAttribute("aria-disabled",String(!available));
 wheel.tabIndex=available?0:-1;
 picker.style.pointerEvents=available?"":"none";
}
setAvailable(false);
power.disabled=true;
panel.setAttribute("aria-busy","true");
paintAccepted();
power.onclick=()=>{if(available)send("power");};
document.querySelector("#close").onclick=()=>send("close");
panel.addEventListener("keydown",e=>{if(e.key==="Escape")send("close");},true);
window.addEventListener("message",e=>{
 if(e.source!==parent||e.origin!==origin||e.data?.keycontrol!==true)return;
 const m=e.data;
 if(m.type==="state"&&Number.isInteger(m.semitones)&&m.semitones>=lo&&m.semitones<=hi){
  if(accepted===null||available!==(m.available===true))setAvailable(m.available===true);
  panel.removeAttribute("aria-busy");
  // A correction may cross an editor intent in transit. Always update
  // accepted readback, but only reconcile a command the host has observed.
  sync(m.semitones,m.correct===true&&m.intentSequence===intentSequence);
  const state=m.power==="ON"?"on":"off";
  power.dataset.fxState=state;
  power.setAttribute("aria-pressed",String(m.power==="ON"));
  power.setAttribute("aria-label",({ON:"Bypass KeyControl",SLOT:"Enable KeyControl",RACK:"FX Rack bypassed",GLOBAL:"Global FX bypassed",UNAVAILABLE:"KeyControl unavailable"})[m.power]||"KeyControl unavailable");
  power.disabled=!available||m.powerPending===true||!["ON","SLOT"].includes(m.power);
  panel.classList.toggle("bypassed",m.power!=="ON");
 }
});
document.body.style.background="transparent";
document.body.style.overflow="hidden";
let moving=null;
const header=panel.querySelector(".titlebar");
header.addEventListener("pointerdown",e=>{
 if(e.button!==0||e.target.closest("button"))return;
 moving={id:e.pointerId,x:e.screenX,y:e.screenY};
 header.setPointerCapture(e.pointerId);send("raise");
});
header.addEventListener("pointermove",e=>{
 if(moving?.id!==e.pointerId)return;
 send("move",{dx:e.screenX-moving.x,dy:e.screenY-moving.y});
 moving.x=e.screenX;moving.y=e.screenY;
});
for(const name of ["pointerup","pointercancel","lostpointercapture"])header.addEventListener(name,()=>moving=null);
document.addEventListener("pointerdown",e=>{if(e.button===0)send("raise");},true);
send("ready");
})();
