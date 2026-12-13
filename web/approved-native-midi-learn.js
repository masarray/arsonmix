// SPDX-License-Identifier: AGPL-3.0-only
// One object-first MIDI presentation owner, installed by the existing native
// context menu. No browser MIDI, fake mapping, PCM intent or target ordinal.
// Until a real host advertises a valid projection, this surface stays hidden.
(function(root){
 "use strict";
 const ops=Object.freeze({SET_FADER:".fader-box",SET_PAN:".pan-control",SET_MUTE:'.mx-hw-key[data-action="mute"]',SET_SOLO:'.mx-hw-key[data-action="solo"]',SET_FX_RACK_BYPASS:'[data-action="fxOn"]',SET_FX_SLOT_BYPASS:'[data-action="slotPower"]',SET_GLOBAL_FX_BYPASS:'#globalFxToggle'});
 const selector=Object.values(ops).join(",");
 const decimal=v=>typeof v==="string"&&/^[1-9]\d{0,19}$/.test(v)&&BigInt(v)<=18446744073709551615n;
 function mount({backend,hooks,scope}){
   const vm=root.ArSonMidiVM;if(!vm)return null;
   let model=vm.empty(),advertised=false,serial=0n,pending=null,uncertain=false;
   let globalLearn=false,anchor=null,chosen=null,resume=null,manager=null,managerHost=null,desktopVisible=false,desktopTarget="",desktopGeneration=0;
   const observers=new Set(),marked=new Set();
   let watch=null,frame=0;
   const abort=new AbortController(),signal=abort.signal;
   const make=(tag,cls,label)=>{const e=document.createElement(tag);if(cls)e.className=cls;if(label!==undefined)e.textContent=label;return e;};
   const card=make("section","am-midi-quick");card.id="armixMidiLearn";card.hidden=true;
   card.setAttribute("role","dialog");card.setAttribute("aria-label","MIDI Learn");
   const title=make("header","am-midi-quick-head","MIDI LEARN"),close=make("button","am-midi-quick-close armix-floating-close");close.type="button";close.setAttribute("aria-label","Cancel MIDI Learn");title.append(close);
   const target=make("div","am-midi-quick-target"),status=make("div","am-midi-quick-status");
   status.setAttribute("role","status");status.setAttribute("aria-live","polite");
   const chooseDevice=make("select","am-midi-quick-device");chooseDevice.setAttribute("aria-label","Select MIDI controller");
   const enable=make("button","am-midi-quick-enable","Enable controller");
   const replace=make("button","am-midi-quick-enable","Replace mapping");replace.hidden=true;
   card.append(title,target,status,chooseDevice,enable,replace);document.body.append(card);
   const more=document.querySelector("#moreTools"),tools=more?.querySelector(".more-tools-panel");
   const midiCaption=make("span","more-tools-caption","MIDI CONTROLLERS");midiCaption.id="armixMidiMenuCaption";midiCaption.hidden=true;
   const toggle=make("button","tool","MIDI Learn");toggle.id="armixMidiLearnMode";toggle.setAttribute("aria-pressed","false");toggle.hidden=true;toggle.setAttribute("aria-description","Enable global MIDI Learn mode");
   const open=make("button","tool","MIDI Manager…");open.id="armixMidiManagerOpen";open.hidden=true;open.setAttribute("aria-description","Connected MIDI controllers and assignments");
   for(const item of [midiCaption,open,toggle])item.dataset.armixMenuPage="settings";
   // Keep related commands together in the existing application menu.
   tools?.append(midiCaption,open,toggle);
   // Native-only, compact status/access affordance; no second mapping owner.
   const direct=make("button","tool am-midi-direct","MIDI");direct.id="armixMidiDirect";direct.type="button";direct.hidden=true;
   direct.setAttribute("aria-label","Open MIDI Manager");direct.setAttribute("aria-expanded","false");
   const dot=make("span","am-midi-direct-dot");dot.setAttribute("aria-hidden","true");direct.prepend(dot);
   document.querySelector(".command-bar")?.append(direct);
   const style=make("style");style.textContent=
     "#armixMidiLearn[hidden],#armixMidiLearn [hidden], #armixMidiMenuCaption[hidden],#armixMidiLearnMode[hidden],#armixMidiManagerOpen[hidden],#armixMidiDirect[hidden]{display:none!important}"+
     "#armixMidiLearn{position:fixed;z-index:10029;width:278px;max-width:calc(100vw - 16px);box-sizing:border-box;background:repeating-linear-gradient(0deg,#ffffff04 0px,#ffffff04 1px,transparent 1px,transparent 3px),#282b2e;border:1px solid #767e82;border-radius:5px;box-shadow:0 7px 20px #0008;color:#dce7eb;font:11px/1.35 'Segoe UI',Arial,sans-serif;overflow:hidden}"+
     "#armixMidiLearn .am-midi-quick-head{height:30px;padding:0 8px;display:flex;align-items:center;justify-content:space-between;background:linear-gradient(#393e41,#1e2327);border-bottom:1px solid #090c0e;font-size:10px;letter-spacing:.6px}"+
     "#armixMidiLearn .am-midi-quick-target{padding:7px 9px 0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;color:#dce7eb}"+
     "#armixMidiLearn .am-midi-quick-status{margin:7px 8px;padding:7px 8px;min-height:27px;background:#0b1a22;border:1px solid #46606e;border-radius:2px;box-shadow:inset 0 2px 4px #0008;color:#a6edf0}"+
     "#armixMidiLearn .am-midi-quick-device{margin:0 8px 7px;width:calc(100% - 16px);height:25px;background:#101c24;border:1px solid #4b6675;color:#d5e7ef;font:inherit}"+
     "#armixMidiLearn .am-midi-quick-enable{margin:0 8px 8px;width:calc(100% - 16px);height:27px;font:500 11px 'Segoe UI',Arial,sans-serif;cursor:pointer;border:1px solid #0b0d0f!important;border-radius:6px!important;background:linear-gradient(145deg,#777e83 0%,#4c5257 5%,#30363b 50%,#252a2f 95%)!important;box-shadow:inset 0 1px #d4d8db66,inset 1px 0 #ffffff22,inset -1px 0 #0007,inset 0 -3px #181c20,0 2px 3px #0008!important;color:#d9efeb!important;text-shadow:0 1px #000!important}"+
     ".am-midi-eligible{outline:1px solid #71b7c7!important;outline-offset:1px}"+
     ".am-midi-selected{outline:2px solid #a4f3ff!important;outline-offset:1px}"+
     /* Shared .tool owns all material, shape, font, height and interaction. */
     "#armixMidiDirect{gap:4px;flex:none}"+
     ".am-midi-direct-dot{display:block;flex:0 0 5px;width:5px;height:5px;border-radius:50%;background:#74848c}#armixMidiDirect[data-ready=true] .am-midi-direct-dot{background:#70c99a}"+
     "#armixMidiManagerHost{position:fixed;z-index:10028;right:12px;top:90px;width:min(608px,calc(100vw - 24px));max-height:calc(100dvh - 16px)}";
   document.head.append(style);
   // The same hardware/select material is available before the first quick Learn.
   if(!document.getElementById("armixMidiManagerStyle")){const css=make("link");css.id="armixMidiManagerStyle";css.rel="stylesheet";css.href="assets/midi-manager.css";document.head.append(css);}
   function ready(){return model.devices.some(d=>d.connected&&d.enabled);}
   function descriptor(id){return model.targets.find(t=>t.id===id&&t.admitted);}
   function resolve(el){
     if(!advertised||uncertain||!(el instanceof Element))return null;
     const control=el.closest(selector);if(!control||control.matches(":disabled")||control.querySelector("input:disabled"))return null;
     const operation=Object.keys(ops).find(op=>control.matches(ops[op]));
     const track=scope.findTrack(control),current=hooks.state?.()?.current;
     if(!current?.admitted||current.retained)return null;
     const global=operation==="SET_GLOBAL_FX_BYPASS",slotPower=operation==="SET_FX_SLOT_BYPASS";
     if(!global&&(!track||track.padsVariant||(operation==="SET_FADER"&&scope.sofEnabled)))return null;
     const master=track?.kind==="master"&&(operation==="SET_FADER"||operation==="SET_MUTE");
     const channelId=global||master?current.graph?.mainChannelId:hooks.nativeIdFor?.(track);
     const row=current.graph?.channels?.find(c=>c.id===channelId);
     if(!decimal(channelId)||!row||!(global||slotPower||master?["INPUT","GROUP","FX_RETURN","MAIN"]:["INPUT","GROUP","FX_RETURN"]).includes(row.role))return null;
     let insertId;
     if(global){if(row.role!=="MAIN"||typeof current.raw?.globalFxBypassed!=="boolean")return null;}
     else if(slotPower){
       const slot=Number(control.dataset.slot??control.closest(".fxslot-row")?.dataset.slot);
       const insert=Number.isInteger(slot)&&slot>=0?row.inserts?.[slot]:null;
       if(typeof insert?.id!=="string"||!/^g5c-[1-9][0-9]{0,17}$/.test(insert.id)||typeof insert.bypassed!=="boolean")return null;
       insertId=insert.id;
     }else if(!master&&(operation==="SET_FX_RACK_BYPASS"?typeof row.fxRackBypassed!=="boolean":!current.graph?.capabilities?.supportedOps?.includes(operation)))return null;
     const d=model.targets.find(t=>t.admitted&&t.channelId===channelId&&t.operation===operation&&t.insertId===insertId&&t.bankSlot===undefined&&!t.selectedScope&&!t.focusedScope);
     if(!d)return null;
     return {id:d.id,channelId,operation,insertId,control,label:d.label,session:model.session,context:model.context};
   }
   function currentTarget(t){
     if(!t||t.session!==model.session||t.context!==model.context||!t.control.isConnected)return null;
     const now=resolve(t.control);return now?.id===t.id&&now.channelId===t.channelId&&now.operation===t.operation&&now.insertId===t.insertId?now:null;
   }
   function menuItems(t){
     if(!currentTarget(t))return [];
     const mapped=model.mappings.find(m=>m.target===t.id);
     return mapped?[{action:"midi-relearn",label:"Relearn MIDI…"},{action:"midi-edit",label:"Edit MIDI Mapping…"},{action:"midi-remove",label:"Remove MIDI Mapping"}]:
       [{action:"midi-learn",label:"MIDI Learn…"}];
   }
   function place(){
     if(card.hidden)return;
     const r=anchor?.isConnected?anchor.getBoundingClientRect():null;
     const x=r?r.right+6:Math.max(8,(innerWidth-card.offsetWidth)/2);
     const y=r?r.top:Math.max(8,(innerHeight-card.offsetHeight)/2);
     card.style.left=Math.max(8,Math.min(x,innerWidth-card.offsetWidth-8))+"px";
     card.style.top=Math.max(8,Math.min(y,innerHeight-card.offsetHeight-8))+"px";
   }
   function mark(){
     frame=0;for(const el of marked){el.classList.remove("am-midi-eligible","am-midi-selected");}marked.clear();
     if(globalLearn)for(const el of document.querySelectorAll(selector)){
       const t=resolve(el);if(t){el.classList.add("am-midi-eligible");marked.add(el);}
     }
     if(chosen?.control.isConnected&&!card.hidden){chosen.control.classList.add("am-midi-selected");marked.add(chosen.control);}
   }
   function refreshMarks(){if(!frame&&(globalLearn||marked.size||!card.hidden))frame=requestAnimationFrame(mark);}
   function setMode(on){
     globalLearn=!!on&&advertised&&!uncertain;toggle.setAttribute("aria-pressed",String(globalLearn));toggle.classList.toggle("active",globalLearn);
     toggle.textContent=globalLearn?"MIDI Learn · ON":"MIDI Learn";
     if(globalLearn&&!watch){watch=new MutationObserver(refreshMarks);const tracks=document.querySelector("#tracks");if(tracks)watch.observe(tracks,{childList:true});}
     else if(!globalLearn&&watch){watch.disconnect();watch=null;}
     refreshMarks();
   }
   function paint(){
     midiCaption.hidden=toggle.hidden=open.hidden=direct.hidden=!advertised;
     if(!advertised)return;
     toggle.disabled=uncertain;open.disabled=direct.disabled=uncertain;
     direct.dataset.ready=String(ready());
     const connected=model.devices.filter(d=>d.connected).length, enabled=model.devices.filter(d=>d.connected&&d.enabled).length;
     direct.setAttribute("aria-label","Open MIDI Manager · "+enabled+" ready, "+connected+" connected");
     if(!card.hidden){
       target.textContent=chosen?.label||"MIDI controller";
       const available=model.devices.filter(d=>d.connected&&!d.enabled);
       const need=!!resume&&!ready()&&!uncertain;
       const sig=JSON.stringify(available.map(d=>[d.id,d.label]));
       if(chooseDevice.dataset.sig!==sig){chooseDevice.dataset.sig=sig;chooseDevice.replaceChildren();for(const d of available){const o=make("option","",d.label);o.value=d.id;chooseDevice.append(o);}}
       chooseDevice.hidden=!need||available.length<2;enable.hidden=!need||!available.length;
       replace.hidden=model.phase!=="candidate";replace.disabled=!!pending;
       enable.disabled=!!pending;close.disabled=!!pending||model.phase==="pending";
       status.textContent=uncertain?"Host response uncertain. Waiting for fresh state…":pending?"Waiting for host…":need?(available.length?"Enable your MIDI controller first.":"Connect a MIDI controller to continue."):
          model.phase==="armed"?"Move a fader, knob or button · Esc to cancel":model.message||"Choose a mixer control.";
       place();
     }
     refreshMarks();
   }
   function show(t){chosen=t;anchor=t.control;card.hidden=false;paint();}
   function hide(){card.hidden=true;chosen=null;anchor=null;resume=null;refreshMarks();}
   // One request owner for contextual, global and manager entry points.
   // ACK alone is not a durable mapping result: only projection renders it.
   function send(action,payload={}){
     if(pending||uncertain||!advertised)return Promise.resolve({ok:false,message:"MIDI host busy"});
     const cmd=vm.command(model,String(++serial),action,payload);
     if(!cmd)return Promise.resolve({ok:false,message:"Target or device unavailable"});
     return new Promise(resolveResult=>{
       const timeout=setTimeout(()=>{
         if(pending?.id!==cmd.requestId)return;
         pending=null;uncertain=true;resume=null;setMode(false);paint();
         backend.emitEvent("arMixMidiIntent",{schemaVersion:1,action:"list",requestId:String(++serial)});
         resolveResult({ok:false,message:"MIDI host did not acknowledge the request"});
       },5000);
       pending={id:cmd.requestId,action,resolve:resolveResult,timeout,session:model.session,context:model.context};
       paint();backend.emitEvent("arMixMidiIntent",cmd);
     });
   }
   function arm(t,action="learn",mapping=""){
     const now=currentTarget(t);if(!now||pending||uncertain||model.phase!=="idle")return;
     show(now);
     if(!ready()){resume={target:now,action,mapping};paint();return;}
     resume=null;send(action,action==="relearn"?{mapping}:{target:now.id}).then(r=>{if(!r.ok&&!card.hidden)status.textContent=r.message||"Learn was rejected.";});
   }
   function selectedChannel(){const selected=(scope.tracks||[]).filter(t=>t.selected);if(selected.length!==1)return null;const id=hooks.nativeIdFor?.(selected[0]);return model.surfaceChannels?.some(c=>c.id===id)?id:null;}
   let followed="";
   function syncSelection(){
     if(!model.followSelection){followed="";return;}
     const channel=selectedChannel()||"0",stamp=[model.session,model.followToken,channel].join(":");
     if(stamp===followed)return;
     followed=stamp;
     backend.emitEvent("arMixMidiIntent",{schemaVersion:1,action:"selectionChanged",requestId:String(++serial),
       expectedSessionId:model.session,payload:{channel,followToken:model.followToken}});
   }
   function desktopState(){
     if(desktopVisible)backend.emitEvent("arMixMidiWindowState",{model,selectedChannel:selectedChannel()||"0",target:desktopTarget,generation:desktopGeneration});
   }
   root.addEventListener("armix-mixer-selection-changed",()=>{syncSelection();desktopState();},{signal});
   backend.addEventListener("arMixMidiWindowVisibility",value=>{
     const wasVisible=desktopVisible;
     desktopVisible=value?.visible===true;
     if(desktopVisible&&!wasVisible)desktopGeneration++;
     direct.setAttribute("aria-expanded",String(desktopVisible));direct.classList.toggle("active",desktopVisible);
     if(desktopVisible)desktopState();else desktopTarget="";
   });
   backend.addEventListener("arMixMidiWindowReady",()=>desktopState());
   backend.addEventListener("arMixMidiWindowIntent",cmd=>{
     if(!desktopVisible||!decimal(cmd?.requestId))return;
     const valid=cmd.expectedSessionId===model.session&&cmd.expectedMappingRevision===model.revision&&cmd.expectedContextEpoch===model.context;
     (valid?send(cmd.action,cmd.payload):Promise.resolve({ok:false,message:"MIDI state changed; retry."})).then(result=>{
       backend.emitEvent("arMixMidiWindowResult",{requestId:cmd.requestId,...result});
     });
   });
   function openManager(t){
     if(model.desktopManager===true){
       desktopTarget=t?.id||"";
       backend.emitEvent("arMixMidiWindowOpen",{});desktopState();return;
     }
     if(manager){if(t)manager.selectTarget?.(t.id);else managerHost?.querySelector(".am-midi-close")?.focus({preventScroll:true});return;}
     if(!root.ArSonMidiView)return;
     if(!document.getElementById("armixMidiManagerStyle")){const css=make("link");css.id="armixMidiManagerStyle";css.rel="stylesheet";css.href="assets/midi-manager.css";document.head.append(css);}
     managerHost=make("div");managerHost.id="armixMidiManagerHost";document.body.append(managerHost);
     manager=root.ArSonMidiView.mount(managerHost,{selectedChannel,subscribe(fn){observers.add(fn);fn(model);return()=>observers.delete(fn);},send(cmd){return send(cmd.action,cmd.payload);},onClose(){root.ArSonMixFloatingWindows?.detach(managerHost);managerHost?.remove();managerHost=null;manager=null;direct.setAttribute("aria-expanded","false");direct.classList.remove("active");}});
     root.ArSonMixFloatingWindows?.attach(managerHost);
     managerHost.querySelector(".am-midi-panel")?.focus({preventScroll:true});
     direct.setAttribute("aria-expanded","true");direct.classList.add("active");
     if(t)manager.selectTarget?.(t.id);
   }
   function choose(action,t){
     const now=currentTarget(t);if(!now)return;
     const mapped=model.mappings.find(m=>m.target===now.id);
     if(action==="midi-learn")arm(now);
     else if(action==="midi-relearn"&&mapped)arm(now,"relearn",mapped.id);
     else if(action==="midi-edit")openManager(now);
     else if(action==="midi-remove"&&mapped)send("remove",{mapping:mapped.id});
   }
   function cancel(){
     if(pending||model.phase==="pending")return;
     if(model.phase==="armed"||model.phase==="candidate"){
       send("cancel").then(r=>{if(r.ok)hide();});
     }else hide();
     setMode(false);
   }
   backend.addEventListener("arMixMidiProjection",raw=>{
     if(raw?.schema!=="arsonmix.midi-projection.v1"||!Array.isArray(raw.targets)||!raw.targets.every(t=>t&&decimal(t.channelId)&&(Object.hasOwn(ops,t.operation)||["SET_PFL","SET_INPUT_GAIN","SET_WIRE_SUM_GAIN","SET_WIRE_GAIN","SET_SEND_ENABLED","SET_FX_PARAMETER","SET_FX_PARAMETER_TOGGLE","TRIGGER_SOUND_PAD","PLAYER_PLAY","PLAYER_PAUSE","PLAYER_STOP","PLAYER_NEXT","PANIC_MUTE","STREAM_ARM","STREAM_DISARM","SHOW_RECALL"].includes(t.operation))&&(["SET_FX_SLOT_BYPASS","SET_FX_PARAMETER","SET_FX_PARAMETER_TOGGLE"].includes(t.operation)?(t.focusedScope===true&&t.operation!=="SET_FX_SLOT_BYPASS"?t.insertId===undefined:typeof t.insertId==="string"&&/^g5c-[1-9][0-9]{0,17}$/.test(t.insertId)):t.insertId===undefined)))return;
     const next=vm.accept(model,raw);if(next===model)return;
     const old=model;model=next;advertised=true;uncertain=false;
     if(old.session!=="0"&&(old.session!==model.session||old.context!==model.context)){
       resume=null;setMode(false);hide();
     }
     if(chosen&&!currentTarget(chosen)&&!resume){
       // Strip DOM may be rebuilt on a bank/layout refresh. Do not hide an
       // armed host capture: keep its label and cancel accessible.
       if(model.phase==="idle")hide();else anchor=null;
     }
     if(old.phase!=="idle"&&model.phase==="idle"&&!resume){
       // A successful durable native readback ends the capture without Apply.
       if(!model.message.startsWith("Mapping not saved")&&!model.message.startsWith("MIDI Learn timed out"))hide();
     }
     for(const fn of observers)fn(model);
     syncSelection();desktopState();
     if(resume&&!pending&&ready()&&!uncertain){const r=resume;resume=null;arm(r.target,r.action,r.mapping);}
     else paint();
   });
   backend.addEventListener("arMixMidiAck",ack=>{
     if(!pending||ack?.requestId!==pending.id)return;
     const p=pending;pending=null;clearTimeout(p.timeout);
     const ok=ack.ok===true&&p.session===model.session&&(p.context===model.context||["bank","selectChannel","focusFx","followSelection","profileLoad"].includes(p.action));
     p.resolve({ok,message:typeof ack.message==="string"?ack.message.slice(0,128):""});
     if(p.action==="enable"&&!ok)resume=null;
     if(p.action==="enable"&&resume&&ok&&ready()){
       const r=resume;resume=null;arm(r.target,r.action,r.mapping);
     }else paint();
   });
   replace.addEventListener("click",()=>send("replace"),{signal});
   close.addEventListener("click",cancel,{signal});enable.addEventListener("click",()=>{
     if(resume&&chooseDevice.value)send("enable",{device:chooseDevice.value});
   },{signal});
   toggle.addEventListener("click",()=>{if(more)more.open=false;if(globalLearn)cancel();else setMode(true);},{signal});
   open.addEventListener("click",()=>{if(more)more.open=false;openManager(null);},{signal});
   direct.addEventListener("click",()=>{if(more)more.open=false;openManager(null);},{signal});
   // Capture before document-level mixer gesture owners ONLY while Learn
   // mode is active. Other controls/menus keep normal behaviour.
   function globalGesture(e){
     if(!globalLearn||e.button!==0)return;
     if(!e.target.closest?.(selector))return;
     const t=resolve(e.target);
     e.preventDefault();e.stopImmediatePropagation();
     if(e.type==="click"&&!pending&&model.phase==="idle"){
       if(t){const mapped=model.mappings.find(m=>m.target===t.id);arm(t,mapped?"relearn":"learn",mapped?.id||"");}
       else {chosen=null;anchor=e.target;card.hidden=false;paint();status.textContent="MIDI Learn unavailable for this control in the current mixer view.";}
     }
   }
   for(const name of ["pointerdown","pointerup","mousedown","mouseup","click","dblclick"])
     root.addEventListener(name,globalGesture,{capture:true,signal});
   root.addEventListener("keydown",e=>{
     if(e.key==="Escape"&&(globalLearn||!card.hidden)&&!pending&&model.phase!=="pending"){e.preventDefault();e.stopImmediatePropagation();cancel();return;}
     if(globalLearn&&["Enter"," ","ArrowLeft","ArrowRight","ArrowUp","ArrowDown","Home","End","PageUp","PageDown"].includes(e.key)){
       if(e.target.closest?.(selector)){
         const t=resolve(e.target);e.preventDefault();e.stopImmediatePropagation();
         if(t&&["Enter"," "].includes(e.key)&&model.phase==="idle"){
           const mapped=model.mappings.find(m=>m.target===t.id);arm(t,mapped?"relearn":"learn",mapped?.id||"");
         }
       }
     }
   },{capture:true,signal});
   root.addEventListener("resize",place,{signal});root.addEventListener("scroll",place,{capture:true,signal});
   root.addEventListener("pagehide",()=>{abort.abort();watch?.disconnect();if(frame)cancelAnimationFrame(frame);if(pending)clearTimeout(pending.timeout);if(managerHost)root.ArSonMixFloatingWindows?.detach(managerHost);manager?.dispose();},{once:true});
   // Capability handshake, no GUI shown if host lacks MIDI implementation.
   backend.emitEvent("arMixMidiIntent",{schemaVersion:1,action:"list",requestId:String(++serial)});
   return Object.freeze({resolve,menuItems,choose});
 }
 root.ArSonMidiLearn=Object.freeze({mount});
})(globalThis);
