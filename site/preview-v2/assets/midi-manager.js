// SPDX-License-Identifier: AGPL-3.0-only
// Isolated view; host supplies native projection subscription and intent sender.
// No global listeners, timers, synthetic ACK, Web MIDI or mixer state mutation.
(function(root){
 "use strict";
 function mount(host,transport){
   const vm=root.ArSonMidiVM, abort=new AbortController(), signal=abort.signal;
   let model=vm.empty(),serial=0n,pending=null,selected="",query="",device="";
   const make=(tag,cls,txt)=>{const el=document.createElement(tag);if(cls)el.className=cls;if(txt!==undefined)el.textContent=txt;return el;};
   const panel=make("section","am-midi-panel");panel.id="armixMidiManagerPanel";panel.setAttribute("aria-label","MIDI & Control Surfaces");panel.tabIndex=-1;
   const bar=make("header","am-midi-head");bar.append(make("span","am-midi-accent"),make("span","am-midi-title","MIDI & Control Surfaces"),make("span","am-midi-caption-tag","REMOTE CONTROL"));
   const summary=bar.querySelector(".am-midi-caption-tag");
   const close=make("button","am-midi-close armix-floating-close");close.type="button";close.setAttribute("aria-label","Close MIDI manager");bar.append(close);
   const deviceRow=make("div","am-midi-device-row"), dev=make("select","am-midi-select");dev.setAttribute("aria-label","MIDI device");
   const status=make("span","am-midi-device-status"),enable=make("button","am-midi-btn","Enable");
   deviceRow.append(make("span","am-midi-legend","DEVICE"),dev,status,enable);
   const learn=make("div","am-midi-learn"), target=make("select","am-midi-select");target.setAttribute("aria-label","Mixer target");
   const arm=make("button","am-midi-btn am-midi-primary","Learn"),cancel=make("button","am-midi-btn","Cancel"),replace=make("button","am-midi-btn native-btn primary","Replace");replace.hidden=true;
   const encoder=make("select","am-midi-select");encoder.setAttribute("aria-label","Encoder mode");
   for(const [value,label] of [["0","Pickup"],["1","Relative · 2's comp"],["2","Relative · Offset"],["3","Relative · Sign/mag"],["4","14-bit CC"]]){
     const option=make("option","",label);option.value=value;encoder.append(option);
   }
   const fxBrowse=make("button","am-midi-btn native-btn","Params");fxBrowse.setAttribute("aria-label","Browse FX parameters");fxBrowse.hidden=true;
   const shows=make("button","am-midi-btn native-btn","Shows");shows.setAttribute("aria-label","Refresh saved Shows");shows.hidden=true;
   const pinFx=make("button","am-midi-btn native-btn","Pin FX");pinFx.hidden=true;pinFx.setAttribute("aria-label","Pin focused FX");
   learn.append(make("span","am-midi-legend","TARGET"),target,fxBrowse,pinFx,shows,arm,replace,cancel);
   const encoderRow=make("div","am-midi-device-row");encoderRow.append(make("span","am-midi-legend","MODE"),encoder);
   const bank=make("button","am-midi-btn native-btn","Bank"),prevBank=make("button","am-midi-btn native-btn"),nextBank=make("button","am-midi-btn native-btn"),bankText=make("span","am-midi-hint","Fixed");
   // Lucide chevron-left/right geometry, not font-dependent glyphs.
   for(const [button,d] of [[prevBank,"m15 18-6-6 6-6"],[nextBank,"m9 18 6-6-6-6"]]){
     const ns="http://www.w3.org/2000/svg",svg=document.createElementNS(ns,"svg"),path=document.createElementNS(ns,"path");
     for(const [k,v] of Object.entries({viewBox:"0 0 24 24",fill:"none",stroke:"currentColor","stroke-width":"2","stroke-linecap":"round","stroke-linejoin":"round","aria-hidden":"true"}))svg.setAttribute(k,v);
     path.setAttribute("d",d);svg.append(path);button.append(svg);
   }
   bank.setAttribute("aria-label","Banked surface");prevBank.setAttribute("aria-label","Previous bank");nextBank.setAttribute("aria-label","Next bank");
   const bankNav=make("div","am-midi-bank-nav");bankNav.append(bank,prevBank,bankText,nextBank);encoderRow.append(bankNav);
   const surfaceRow=make("div","am-midi-device-row am-midi-surface"),surface=make("select","am-midi-select"),useSelected=make("button","am-midi-btn native-btn","Use selected");
   surface.setAttribute("aria-label","Selected channel layer");useSelected.setAttribute("aria-label","Use current mixer selection");
   const unpinFx=make("button","am-midi-btn native-btn","Unpin FX");unpinFx.hidden=true;
   const follow=make("button","am-midi-btn native-btn","Follow");follow.hidden=true;follow.setAttribute("aria-label","Follow mixer selection");
   surfaceRow.append(make("span","am-midi-legend","LAYER"),surface,useSelected,follow,unpinFx);
   const feedbackRow=make("div","am-midi-device-row"),output=make("select","am-midi-select"),feedbackChannel=make("select","am-midi-select"),feedbackToggle=make("button","am-midi-btn native-btn","LED ON");
   const protocol=make("select","am-midi-select");protocol.setAttribute("aria-label","MIDI feedback protocol");
   for(const [v,label] of [["leds","LED"],["cc","LED + CC"],["mcu","MCU"]]){const o=make("option","",label);o.value=v;protocol.append(o);}
   output.setAttribute("aria-label","MIDI feedback output");feedbackChannel.setAttribute("aria-label","Feedback-only MIDI channel");feedbackToggle.setAttribute("aria-label","Enable LED feedback");
   for(let i=0;i<16;i++){const o=make("option","","Ch "+(i+1));o.value=String(i);feedbackChannel.append(o);}feedbackChannel.value="15";
   feedbackRow.append(make("span","am-midi-legend","MIDI OUT"),protocol,output,feedbackChannel,feedbackToggle);
   const notice=make("div","am-midi-notice");notice.setAttribute("role","status");notice.setAttribute("aria-live","polite");
   const tools=make("div","am-midi-tools"), search=make("input","am-midi-search");search.type="search";search.placeholder="Find mapping…";search.setAttribute("aria-label","Find mapping");
   const count=make("span","am-midi-count");tools.append(make("span","am-midi-section-label","ASSIGNMENTS"),search,count);
   const tableWrap=make("div","am-midi-table-wrap"),table=make("table","am-midi-table"),thead=make("thead"),hr=make("tr");
   for(const h of ["Hardware","Target","Response","Status"])hr.append(make("th","",h));
   thead.append(hr);const tbody=make("tbody");table.append(thead,tbody);tableWrap.append(table);
   const responseRow=make("div","am-midi-device-row am-midi-response"),lo=make("input","am-midi-select"),hi=make("input","am-midi-select"),invert=make("input",""),invLabel=make("label","am-midi-hint","Invert"),configure=make("button","am-midi-btn native-btn","Apply");
   for(const [el,name,value] of [[lo,"Minimum travel (%)","0"],[hi,"Maximum travel (%)","100"]]){el.type="number";el.min="0";el.max="100";el.step="1";el.value=value;el.setAttribute("aria-label",name);}
   invert.type="checkbox";invert.setAttribute("aria-label","Invert MIDI response");invLabel.prepend(invert);
   responseRow.append(make("span","am-midi-legend","RANGE %"),lo,make("span","am-midi-hint","–"),hi,invLabel,configure);
   const range=()=>({low:Number(lo.value),high:Number(hi.value),inverted:invert.checked});
   const rangeOK=()=>lo.value!==""&&hi.value!==""&&Number.isInteger(+lo.value)&&Number.isInteger(+hi.value)&&+lo.value>=0&&+hi.value<=100&&+lo.value<+hi.value;
   const setRange=m=>{lo.value=String(m?.low??0);hi.value=String(m?.high??100);invert.checked=!!m?.inverted;};
   const foot=make("footer","am-midi-foot"),relearn=make("button","am-midi-btn","Relearn"),remove=make("button","am-midi-btn","Remove");
   const hint=make("span","am-midi-hint","Select a mapping to edit");foot.append(hint,relearn,remove);
   const profileRow=make("div","am-midi-device-row"),profile=make("select","am-midi-select"),profileName=make("input","am-midi-select"),profileSave=make("button","am-midi-btn native-btn","Save"),profileLoad=make("button","am-midi-btn native-btn","Load");
   profile.setAttribute("aria-label","Controller profile");profileName.setAttribute("aria-label","New profile name");profileName.placeholder="New profile";profileName.maxLength=48;profileName.style.maxWidth="110px";
   profileRow.append(make("span","am-midi-legend","PROFILE"),profile,profileName,profileSave,profileLoad);
   const bay=make("div","am-midi-bay"), registry=make("div","am-midi-registry");bay.append(deviceRow,learn,encoderRow,surfaceRow,responseRow,feedbackRow,profileRow,notice);registry.append(tools,tableWrap);panel.append(bar,bay,registry,foot);host.append(panel);
   for(const button of [enable,arm,cancel,relearn,remove])button.classList.add("native-btn");
   const rows=new Map();
   const opts=(el,items,chosen,placeholder)=>{
     const signature=JSON.stringify(items.map(x=>[x.id,x.label,x.admitted]));if(el.dataset.signature!==signature){
       el.dataset.signature=signature;const p=make("option","",placeholder);p.value="";el.replaceChildren(p);
       for(const x of items){const o=make("option","",x.label);o.value=x.id;o.disabled=x.admitted===false;el.append(o);}
     }el.value=chosen;
   };
   function render(){
     const connected=model.devices.filter(x=>x.connected).length, ready=model.devices.filter(x=>x.connected&&x.enabled).length;
     summary.textContent=ready+" READY / "+connected+" CONNECTED";
     const d=model.devices.find(x=>x.id===device);
     if(!d&&model.devices.length===1)device=model.devices[0].id;
     else if(!d)device="";
     opts(dev,model.devices.map(x=>({...x,label:x.label+" · "+(!x.connected?"Disconnected":x.enabled?"Ready":"Detected")})),device,"Any enabled controller");
     const current=model.devices.find(x=>x.id===device);
     const mcuInput=model.feedback?.protocol==="mcu"?model.feedback.input:null;
     const captureReady=device?!!(current?.connected&&current.enabled&&device!==mcuInput):model.devices.some(x=>x.connected&&x.enabled&&x.id!==mcuInput);
     status.textContent=current?(current.connected?(current.enabled?"Ready":"Detected"):"Disconnected"):captureReady?"Any ready":"No device";
     status.dataset.ready=String(captureReady);
     enable.disabled=!!pending||!current?.connected||current.enabled;
     enable.textContent=current?.enabled?"Enabled":"Enable";
     profileRow.hidden=!Array.isArray(model.profileNames);
     const profileKey=JSON.stringify(model.profileNames??[]);
     if(profile.dataset.key!==profileKey){const previous=profile.value;profile.replaceChildren();const placeholder=make("option","","Select profile");placeholder.value="";profile.append(placeholder);
       for(const name of model.profileNames??[]){const o=make("option","",name);o.value=name;profile.append(o);}profile.value=previous;profile.dataset.key=profileKey;}
     const profileReady=!pending&&!model.profileBusy&&model.phase==="idle"&&!!current?.enabled;
     profileSave.disabled=!profileReady||!/^[A-Za-z0-9 _-]{1,48}$/.test(profileName.value)||profileName.value.trim()!==profileName.value||!model.mappings.some(m=>m.device===device&&model.targets.some(t=>t.id===m.target&&(t.bankSlot>0||t.selectedScope===true||t.focusedScope===true)));
     profileLoad.disabled=!profileReady||!profile.value||(model.feedback?.active&&model.feedback.protocol==="mcu");
     const fb=model.feedback;
     if(fb?.active&&fb.protocol)protocol.value=fb.protocol;
     protocol.disabled=!!pending||!!fb?.active;
     const mcuMode=protocol.value==="mcu";
     feedbackRow.hidden=!fb||(!fb.active&&!fb.outputs.length);
     const chosen=fb?.active?fb.output:output.value;opts(output,fb?.outputs??[],chosen,"Select MIDI output");
     output.disabled=!!pending||!!fb?.active;
     if(fb?.active&&fb.channel>=0)feedbackChannel.value=String(fb.channel);
     feedbackChannel.disabled=!!pending||!!fb?.active||mcuMode;feedbackChannel.hidden=mcuMode;
     feedbackToggle.disabled=!!pending||model.phase!=="idle"||(fb?.active?!fb.ready:(!output.value||!current?.enabled));
     feedbackToggle.textContent=fb?.active?(mcuMode?"MCU OFF":protocol.value==="cc"?"CC OFF":"LED OFF"):mcuMode?"MCU ON":protocol.value==="cc"?"CC ON":"LED ON";
     feedbackToggle.setAttribute("aria-label",fb?.active?(mcuMode?"Disable MCU feedback":protocol.value==="cc"?"Disable CC feedback":"Disable LED feedback"):mcuMode?"Enable MCU touch motors":protocol.value==="cc"?"Enable CC value feedback":"Enable LED feedback");
     feedbackToggle.classList.toggle("on",!!fb?.ready);
     feedbackRow.setAttribute("aria-label",mcuMode?"MCU touch motors · dedicated input · hands off on enable":"Feedback · reserve a channel with no input mappings");
     const remembered=target.value;opts(target,model.targets,remembered,"Select mixer control");
     const bankNavDisabled=!!pending||model.phase!=="idle"||!model.bankCount;
     bank.disabled=bankNavDisabled||!!(fb?.active&&mcuMode);
     bank.setAttribute("aria-pressed",String(!!model.bankEnabled));bank.classList.toggle("on",!!model.bankEnabled);
     prevBank.disabled=bankNavDisabled||!model.bankEnabled||!model.bankPage;
     nextBank.disabled=bankNavDisabled||!model.bankEnabled||(model.bankPage??0)+1>=model.bankCount;
     bankText.textContent=model.bankEnabled?String((model.bankPage??0)+1)+"/"+model.bankCount:model.selectedChannel&&model.selectedChannel!=="0"?"Sel":"Fixed";
     surfaceRow.hidden=!Array.isArray(model.surfaceChannels);
     const pinned=!!model.focusedFxLabel;
     opts(surface,[{id:"0",label:pinned?"FX · "+model.focusedFxLabel:"Fixed controls"},...(model.surfaceChannels??[])],model.selectedChannel??"0","Select channel");
     unpinFx.hidden=!pinned;unpinFx.disabled=!!pending||model.phase!=="idle";
     surface.disabled=!!pending||model.phase!=="idle"||!model.surfaceChannels?.length||(fb?.active&&fb.protocol==="mcu");
     useSelected.hidden=typeof transport.selectedChannel!=="function";
     useSelected.disabled=surface.disabled;
     follow.hidden=typeof model.followSelection!=="boolean"||typeof transport.selectedChannel!=="function";
     follow.disabled=surface.disabled;follow.classList.toggle("on",!!model.followSelection);
     follow.setAttribute("aria-pressed",String(!!model.followSelection));
     if(model.bankEnabled)surface.value="0";
     if(selected&&!vm.filter(model,query).some(m=>m.id===selected))selected="";
     const selectedTarget=model.targets.find(t=>t.id===target.value);
     const selectedMapping=model.mappings.find(m=>m.id===selected);
     const operation=selectedTarget?.operation||model.targets.find(t=>t.id===selectedMapping?.target)?.operation;
     fxBrowse.hidden=operation!=="SET_FX_SLOT_BYPASS";fxBrowse.disabled=!!pending||model.phase!=="idle"||!selectedTarget?.admitted;
     pinFx.hidden=model.focusFx!==true||operation!=="SET_FX_SLOT_BYPASS";pinFx.disabled=fxBrowse.disabled||(fb?.active&&fb.protocol==="mcu");
     shows.hidden=model.showBrowse!==true;shows.disabled=!!pending||model.phase!=="idle";
     const discrete=!!operation&&/(MUTE|SOLO|BYPASS|SEND_ENABLED|PARAMETER_TOGGLE|TRIGGER_SOUND_PAD|PLAYER_PLAY|PLAYER_PAUSE|PLAYER_STOP|PLAYER_NEXT|PANIC_MUTE|STREAM_ARM|STREAM_DISARM|SHOW_RECALL)$/.test(operation);
     encoder.disabled=!!pending||model.phase!=="idle"||discrete;
     if(discrete){encoder.value="0";setRange(null);}
     const responseDisabled=!!pending||model.phase!=="idle"||discrete;
     lo.disabled=hi.disabled=invert.disabled=responseDisabled;
     configure.disabled=responseDisabled||!rangeOK()||!selectedMapping||selectedMapping.target!==target.value;
     responseRow.hidden=!model.mappings.some(m=>m.low!==undefined)&&!model.profileNames;
     if(!rangeOK()&&!discrete)configure.disabled=true;
     arm.disabled=!!pending||model.phase!=="idle"||!model.targets.some(t=>t.id===target.value&&t.admitted)||!captureReady||!rangeOK();
     cancel.disabled=!!pending||model.phase==="idle"||model.phase==="pending";
     replace.hidden=model.phase!=="candidate";replace.disabled=!!pending;
     arm.textContent=model.phase==="armed"?"Listening…":model.phase==="pending"?"Saving…":"Learn";
     panel.dataset.phase=model.phase;arm.classList.toggle("on",model.phase==="armed");arm.classList.toggle("primary",model.phase==="idle"&&!arm.disabled);enable.classList.toggle("on",!!current?.enabled);
     const fallback=model.phase==="armed"?"Move a fader, knob or button":model.phase==="pending"?"Saving mapping…":"Select a control, then move your hardware.";
     notice.textContent=pending?"Waiting for host…":model.phase==="idle"&&model.feedback?.active&&model.feedback.message?model.feedback.message:model.phase==="idle"&&mcuMode&&!fb?.active?"Hands off faders. Select dedicated MCU input and output.":model.message||fallback;
     // Device selects Learn input, not registry visibility. Search may
     // include the controller name; disconnected assignments stay editable.
     const visible=vm.filter(model,query);
     const multi=new Set([...model.devices.map(d=>d.id),...model.mappings.map(m=>m.device)]).size>1;
     count.textContent=visible.length+" mapping"+(visible.length===1?"":"s");
     const wanted=new Set(visible.map(m=>m.id));
     for(const [id,row] of rows)if(!wanted.has(id)){row.remove();rows.delete(id);}
     let position=tbody.firstElementChild;
     for(const m of visible){
       let row=rows.get(m.id);if(!row){row=make("tr");row.dataset.id=m.id;row.tabIndex=0;for(let i=0;i<4;i++)row.append(make("td"));rows.set(m.id,row);}
       const source=vm.deviceName(model,m),hardware=multi?m.hardware+" · "+source:m.hardware;
       [hardware,m.label,m.mode,m.status].forEach((s,i)=>{if(row.cells[i].textContent!==s)row.cells[i].textContent=s;});
       row.cells[3].dataset.state=m.status;row.setAttribute("aria-label",[source,m.hardware,m.label,m.mode,m.status].join(" · "));row.dataset.selected=String(selected===m.id);row.setAttribute("aria-selected",String(selected===m.id));
       if(row!==position)tbody.insertBefore(row,position);position=row.nextElementSibling;
     }
     if(!wanted.has(selected))selected="";
     remove.disabled=!!pending||!selected||model.phase!=="idle";
     const entry=model.mappings.find(m=>m.id===selected);
     relearn.disabled=remove.disabled||!captureReady||!rangeOK()||!model.targets.some(t=>t.id===entry?.target&&t.admitted);
     hint.textContent=entry?vm.deviceName(model,entry)+" · "+entry.hardware+" → "+entry.label:"Select a mapping to edit";
   }
   function send(action,payload){
     if(pending)return;
     const cmd=vm.command(model,String(++serial),action,payload);if(!cmd)return;
     pending=cmd.requestId;render();
     // Contract: promise settles only on matching host result, not transport enqueue.
     Promise.resolve().then(()=>signal.aborted?null:transport.send(cmd)).then(result=>{
       if(signal.aborted||pending!==cmd.requestId)return;
       pending=null;render();
       if(!result||result.ok!==true)notice.textContent=result?.message||"Request not applied. Refresh and retry.";
     },()=>{if(!signal.aborted&&pending===cmd.requestId){pending=null;render();notice.textContent="Host unavailable. Reopen MIDI settings to retry.";}});
   }
   dev.addEventListener("change",()=>{device=dev.value;render();},{signal});
   target.addEventListener("change",()=>{const m=model.mappings.find(x=>x.id===selected&&x.target===target.value);if(!m)selected="";setRange(m);encoder.value=String(m?.encoderMode??0);render();},{signal});
   for(const el of [lo,hi,invert])el.addEventListener("input",render,{signal});
   configure.addEventListener("click",()=>send("configure",{mapping:selected,mode:Number(encoder.value),...range()}),{signal});
   search.addEventListener("input",()=>{query=search.value;render();},{signal});
   enable.addEventListener("click",()=>send("enable",{device}),{signal});
   const learnPayload=p=>device?{...p,device}:p;
   const newMode=()=>({...(Number(encoder.value)?{mode:Number(encoder.value)}:{}),...(+lo.value!==0||+hi.value!==100||invert.checked?range():{})});
   profile.addEventListener("change",render,{signal});profileName.addEventListener("input",render,{signal});
   profileSave.addEventListener("click",()=>send("profileSave",{device,name:profileName.value}),{signal});
   profileLoad.addEventListener("click",()=>send("profileLoad",{device,name:profile.value}),{signal});
   output.addEventListener("change",render,{signal});protocol.addEventListener("change",render,{signal});
   feedbackToggle.addEventListener("click",()=>send("feedback",model.feedback?.active?{enabled:false}:{enabled:true,device,output:output.value,channel:Number(feedbackChannel.value),...(protocol.value==="leds"?{}:{protocol:protocol.value})}),{signal});
   surface.addEventListener("change",()=>send("selectChannel",{channel:surface.value||"0"}),{signal});
   useSelected.addEventListener("click",()=>{const channel=transport.selectedChannel?.();if(!channel){notice.textContent="Select exactly one admitted mixer channel.";return;}send("selectChannel",{channel});},{signal});
   follow.addEventListener("click",()=>send("followSelection",{enabled:!model.followSelection,channel:model.followSelection?model.selectedChannel:(transport.selectedChannel?.()||"0")}),{signal});
   bank.addEventListener("click",()=>send("bank",{enabled:!model.bankEnabled,page:model.bankPage??0}),{signal});
   prevBank.addEventListener("click",()=>send("bank",{enabled:true,page:model.bankPage-1}),{signal});
   nextBank.addEventListener("click",()=>send("bank",{enabled:true,page:model.bankPage+1}),{signal});
   shows.addEventListener("click",()=>send("showBrowse",{}),{signal});
   pinFx.addEventListener("click",()=>send("focusFx",{target:target.value}),{signal});
   unpinFx.addEventListener("click",()=>send("focusFx",{target:"0"}),{signal});
   fxBrowse.addEventListener("click",()=>send("fxBrowse",{target:target.value}),{signal});
   arm.addEventListener("click",()=>send("learn",learnPayload({target:target.value,...newMode()})),{signal});
   cancel.addEventListener("click",()=>send("cancel",{}),{signal});
   replace.addEventListener("click",()=>send("replace",{}),{signal});
   relearn.addEventListener("click",()=>send("relearn",learnPayload({mapping:selected,mode:Number(encoder.value),...range()})),{signal});
   remove.addEventListener("click",()=>send("remove",{mapping:selected}),{signal});
   function selectRow(e){const row=e.target.closest("tr[data-id]");if(row){selected=row.dataset.id;const m=model.mappings.find(x=>x.id===selected);if(m){device=m.device;encoder.value=String(m.encoderMode??0);target.value=m.target;setRange(m);}render();}}
   tbody.addEventListener("click",selectRow,{signal});
   tbody.addEventListener("keydown",e=>{if(e.key==="Enter"||e.key===" "){e.preventDefault();selectRow(e);}},{signal});
   document.addEventListener("keydown",e=>{if(panel.contains(e.target)&&e.key==="Escape"&&!pending&&(model.phase==="armed"||model.phase==="candidate")){e.preventDefault();e.stopPropagation();send("cancel",{});}},{signal,capture:true});
   const unsub=transport.subscribe(raw=>{if(signal.aborted)return;const next=vm.accept(model,raw);if(next!==model){model=next;render();}});
   function dispose(){if(signal.aborted)return;abort.abort();if(typeof unsub==="function")unsub();rows.clear();panel.remove();}
   close.addEventListener("click",()=>{if(pending||model.phase==="pending"){notice.textContent="Wait for the current host transaction to finish.";return;}if(model.phase==="armed"||model.phase==="candidate"){send("cancel",{});return;}dispose();transport.onClose?.();},{signal});
   render();return {dispose,selectTarget(id){
     const entry=model.mappings.find(m=>m.target===id);
     if(entry){device=entry.device;selected=entry.id;target.value=entry.target;encoder.value=String(entry.encoderMode??0);setRange(entry);query="";search.value="";render();}
     else if(model.targets.some(t=>t.id===id)){selected="";target.value=id;setRange(null);encoder.value="0";render();}
   }};
 }
 root.ArSonMidiView=Object.freeze({mount});
})(globalThis);
