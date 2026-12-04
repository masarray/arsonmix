// SPDX-License-Identifier: AGPL-3.0-only
// Native-only presentation. The mixer bridge owns command sequence and ACK.
(function(){
 "use strict";
 const backend=window.__JUCE__?.backend,host=document.getElementById("midiDesktopHost");
 if(!backend||!host||!window.ArSonMidiView)return;
 let view=null,model=null,selected="0",target="",lastTarget="",pending=null,serial=0n,generation=0,closedGeneration=0;
 const observers=new Set();
 function mount(){
   if(view)return;
   view=window.ArSonMidiView.mount(host,{
     selectedChannel:()=>selected==="0"?null:selected,
     subscribe(fn){observers.add(fn);if(model)fn(model);return()=>observers.delete(fn);},
     send(cmd){
       if(pending)return Promise.resolve({ok:false,message:"MIDI host busy"});
       return new Promise(resolve=>{
         const requestId=String(++serial);
         const timeout=setTimeout(()=>{if(pending?.requestId===requestId){pending=null;resolve({ok:false,message:"MIDI host unavailable"});}},6500);
         pending={requestId,resolve,timeout};backend.emitEvent("arMixMidiWindowIntent",{...cmd,requestId});
       });
     },
     onClose(){view=null;lastTarget="";closedGeneration=generation;backend.emitEvent("arMixMidiWindowHide",{});}
   });
 }
 backend.addEventListener("arMixMidiWindowState",state=>{
   if(!Number.isSafeInteger(state?.generation)||state.generation<=closedGeneration||state.generation<generation)return;
   generation=state.generation;
   const next=window.ArSonMidiVM.accept(model||window.ArSonMidiVM.empty(),state?.model);
   model=next;selected=state?.selectedChannel||"0";target=state?.target||"";
   mount();for(const fn of observers)fn(model);
   if(target&&target!==lastTarget){view.selectTarget(target);lastTarget=target;}
   if(!target)lastTarget="";
 });
 backend.addEventListener("arMixMidiWindowResult",result=>{
   if(!pending||result?.requestId!==pending.requestId)return;
   const p=pending;pending=null;clearTimeout(p.timeout);p.resolve(result);
 });
 backend.addEventListener("arMixMidiWindowCloseRequest",()=>host.querySelector(".am-midi-close")?.click());
 document.addEventListener("pointerdown",e=>{
   if(e.button===0&&e.target.closest(".am-midi-head")&&!e.target.closest("button,input,select,a")){
     e.preventDefault();backend.emitEvent("arMixMidiWindowDrag",{});
   }
 });
 backend.emitEvent("arMixMidiWindowReady",{});
})();
