// SPDX-License-Identifier: AGPL-3.0-only
(()=>{"use strict";
 const vm=window.ArSonSoundPadVM;if(!vm)return;
 const backend=window.__JUCE__?.backend,native=!!(backend?.emitEvent&&backend?.addEventListener);
 const child=document.documentElement.dataset.soundpadWindow==="true";
 const body=document.querySelector(".console-body"),toolbar=document.querySelector(".command-bar");
 if(!child&&(!body||!toolbar))return;
 // The loader guarantees CSS before mounting. Production and the detached
 // native window use the shared content-addressed runtime stylesheet;
 // only the raw authoring harness loads the separate tail owner.
 const send=(action,extra={})=>{if(native)backend.emitEvent("arMixAction",{action,...extra});};
 // Match the approved idle mixer policy: no native hover tooltips, no
 // repeated accessibility attribute writes for unchanged readback.
 function describe(node,value){if(value){if(node.getAttribute("aria-description")!==value)node.setAttribute("aria-description",value);}else if(node.hasAttribute("aria-description"))node.removeAttribute("aria-description");}
 let model=vm.empty(),opened=child,menuPad=-1,pressed=new Set(),pointerIds=new Map(),keys=new Set();
 // Native dedup survives WebView reload; each view owns a unique request
 // namespace even if the docked/desktop page starts in the same millisecond.
 const pending=new Map(),viewId=Date.now().toString(36)+"-"+Math.random().toString(36).slice(2,10)+(child?"f":"d");let serial=0,pendingTimer=null;
 function expirePending(){if(pendingTimer!==null){clearTimeout(pendingTimer);pendingTimer=null;}const now=performance.now();for(const [i,p] of pending)if(p.deadline<=now)pending.delete(i);if(pending.size)pendingTimer=setTimeout(expirePending,Math.max(1,Math.min(...[...pending.values()].map(p=>p.deadline))-now));paint();}
 // A previous retrigger's readback must not settle a newer request.
 function settlePending(){for(const [i,p] of pending)if(p.epoch!==model.epoch||p.generation!==model.pads[i].generation||(p.sequence&&BigInt(model.applied)>=BigInt(p.sequence)))pending.delete(i);expirePending();}
 const shell=window.ArSonPadsStrip;if(!shell)return;
 const template=document.createElement("template");template.innerHTML=shell.create();
 const root=template.content.firstElementChild;root.classList.add("sp-bank");root.removeAttribute("data-id");root.setAttribute("aria-label","ArSon SoundPad");root.hidden=!child;
 const header=root.querySelector(".strip-identity-top");
 header.removeAttribute("draggable");header.removeAttribute("data-action");header.removeAttribute("title");header.setAttribute("aria-label","SoundPad channel");
 header.querySelector(".identity-number").textContent="SFX";
 const panel=root.querySelector(".sp-metal-panel"),grid=document.createElement("div");grid.className="sp-grid";
 const matrix=document.createElement("div");matrix.className="sp-pad-matrix";grid.append(matrix);
 const footer=root.querySelector(".footer-label .name");footer.removeAttribute("data-action");footer.removeAttribute("role");footer.removeAttribute("tabindex");footer.removeAttribute("title");
 const palette=vm.palette;
 const glyphs={wave:'<path d="M3 10v4m4-9v14m5-16v18m5-14v10m4-7v4"/>',laugh:'<circle cx="12" cy="12" r="9"/><path d="M7 13q5 8 10 0zM7 9l2-1m6 0 2 1"/>',clap:'<path d="m6 12-3-4m6 1-2-6m5 5V2m3 7 2-5m-1 8 4-3q4 3-3 10-5 5-11 0l-3-4q-1-3 2-2l4 3"/>',horn:'<path d="M3 9h5l9-5v16l-9-5H3zm17-1q4 4 0 8"/>',bell:'<path d="M4 17h16l-3-4V9a5 5 0 0 0-10 0v4zm6 3h4"/>',star:'<path d="m12 2 3 7 7 1-5 5 1 7-6-4-6 4 1-7-5-5 7-1z"/>',heart:'<path d="M12 21 3 12C-2 4 7 0 12 7 17 0 26 4 21 12z"/>',drum:'<ellipse cx="12" cy="7" rx="9" ry="4"/><path d="M3 7v10q9 8 18 0V7M4 10l4 10 4-9 4 9 4-10"/>'};
 const svg=n=>'<svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.55" stroke-linecap="round" stroke-linejoin="round">'+glyphs[n]+'</svg>';
 const pads=palette.map((color,i)=>{const b=document.createElement("button");b.type="button";b.className="sp-pad";b.dataset.pad=String(i);b.style.setProperty("--rgb",vm.rgb(color));b.innerHTML='<span class="sp-cap"><span class="sp-face"><span class="sp-emission"></span><span class="sp-glaze"></span><span class="sp-grain"></span><span class="sp-loop-mark" aria-hidden="true" hidden><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><path d="m17 2 4 4-4 4M3 11V9a3 3 0 0 1 3-3h15M7 22l-4-4 4-4m14-1v2a3 3 0 0 1-3 3H3"/></svg></span><span class="sp-caption"><span class="sp-icon">'+svg("wave")+'</span><span class="sp-label">Pad '+(i+1)+'</span></span></span></span>';matrix.append(b);return b;});
 // Each page owns five full rows of stable pad IDs.
 const pager=document.createElement("div");pager.className="sp-pager";pager.innerHTML='<button type="button" aria-label="Previous pad page">‹</button><span>1 / 2</span><button type="button" aria-label="Next pad page">›</button><button type="button" data-op="stop" aria-description="Stop all samples" aria-label="Stop all samples">■</button><button type="button" data-op="dock" aria-label="'+(child?'Dock SoundPad':'Detach SoundPad')+'">'+(child?'⇥':'↗')+'</button><button type="button" data-op="close" aria-label="Close SoundPad">×</button>';
 const [prevPad,nextPad]=pager.querySelectorAll("button"),pageLabel=pager.querySelector("span");
 let padPage=0;
 const padCapacity=vm.pageSize;
 function drawPadPage(){const count=Math.ceil(pads.length/padCapacity);padPage=Math.max(0,Math.min(count-1,padPage));pads.forEach((b,i)=>{b.hidden=i<padPage*padCapacity||i>=(padPage+1)*padCapacity;});prevPad.disabled=padPage===0;nextPad.disabled=padPage===count-1;pageLabel.textContent=(padPage+1)+" / "+count;}
 prevPad.onclick=()=>{releaseAll();padPage--;drawPadPage();};nextPad.onclick=()=>{releaseAll();padPage++;drawPadPage();};
 panel.append(grid,pager);drawPadPage();
 const lower=root.querySelector(".fader-section"),fader=lower.querySelector("input.fader"),readout=lower.querySelector(".fader-readout");
 fader.removeAttribute("data-field");fader.setAttribute("aria-label","SoundPad channel volume");fader.disabled=true;
 const switches=[...root.querySelectorAll(".switch-section .mx-hw-key")];
 for(const key of switches){
   key.removeAttribute("data-action");key.disabled=true;
   key.addEventListener("click",e=>{e.stopPropagation();const intent=vm.switchIntent(model,key.dataset.hwKind);if(intent){const {action,...payload}=intent;send(action,payload);}});
 }
 function paintSwitches(f){
   for(const key of switches){
     const kind=key.dataset.hwKind,isPfl=kind==="pfl";
     const disabled=f.channel==="0"||(isPfl&&(!f.pflAvailable||!f.pflSettled));
     if(key.disabled!==disabled)key.disabled=disabled;
     const pressed=String(isPfl?f.pflApplied:f[kind]);
     if(key.getAttribute("aria-pressed")!==pressed)key.setAttribute("aria-pressed",pressed);
     if(isPfl)describe(key,f.pflAvailable?"PFL · private pre-fader MONITOR audition":"PFL unavailable · independent MONITOR L/R not admitted");
   }
 }
 let dragging=false,levelTimer=null,settleTimer=null,queued=null,visual=null;
 const meter=lower.querySelector(".meter-box"),meterFills=[...meter.querySelectorAll(".meter-fill")],clip=lower.querySelector(".clip-indicator"),peakLamp=meter.querySelector(".peak");
 clip.removeAttribute("data-action");describe(clip,"Reset observed clip");clip.setAttribute("aria-label","Reset SoundPad clip indication");
 let meterLease="",clipped=false;
 clip.onclick=()=>{clipped=false;clip.classList.remove("clipping");peakLamp.classList.remove("clipping");};
 function paintMeter(f){
   const key=lease(f);
   const changedLease=meterLease!==key;
   if(changedLease){meterLease=key;clipped=false;}
   const measured=f.meterValid===true;
   if(!measured)clipped=false;
   const peaks=measured?[f.peakL,f.peakR]:[0,0];
   for(let i=0;i<2;i++){
     const k="soundpad:"+i;
     if(changedLease||!measured)shell.clearMeter(meterFills[i],k);
     if(measured)shell.meter(meterFills[i],peaks[i]>0?20*Math.log10(peaks[i]):-90,performance.now(),k);
   }
   if(measured&&peaks.some(p=>p>=1))clipped=true;
   clip.classList.toggle("clipping",clipped);peakLamp.classList.toggle("clipping",clipped);
   const meterLabel=measured?"SoundPad stereo post-fader dBFS meter":"SoundPad stereo post-fader meter unavailable";
   if(meter.getAttribute("aria-label")!==meterLabel)meter.setAttribute("aria-label",meterLabel);
   const identity=window.ArSonSoundPadChannelIdentity?.(f.channel);
   const number=header.querySelector(".identity-number"),name=header.querySelector(".identity-name");
   const label=identity?.name||"Sound FX",caption=identity?.number||(f.channel==="0"?"SFX":"ID "+f.channel);
   if(number.textContent!==caption)number.textContent=caption;
   if(name.textContent!==label)name.textContent=label;
   if(footer.textContent!==label)footer.textContent=label;
   const color=identity?.color&&/^#[0-9a-f]{6}$/i.test(identity.color)?identity.color:"#cf6b1e";
   const symbol=typeof identity?.icon==="string"&&["♩","♫","♬","🎙","🎸","🎹","🥁","🎧","▥","◉","◎","⊞"].includes(identity.icon)?identity.icon:"♬";
   const topIcon=header.querySelector(".identity-symbol"),bottomIcon=root.querySelector(".footer-icon");
   if(topIcon.textContent!==symbol)topIcon.textContent=symbol;
   if(bottomIcon.textContent!==symbol)bottomIcon.textContent=symbol;
   if(root.style.getPropertyValue("--track-color")!==color)root.style.setProperty("--track-color",color);
   if(root.style.getPropertyValue("--ch")!==color)root.style.setProperty("--ch",color);
 }
 const lease=f=>f.channel+"/"+f.deviceEpoch+"/"+f.graphRevision;
 function paintLevel(db){shell.level(root,db);fader.setAttribute("aria-valuetext",readout.textContent);}
 function flushLevel(){if(levelTimer!==null){clearTimeout(levelTimer);levelTimer=null;}const q=queued;queued=null;if(q&&q.lease===lease(model.fader)){const intent=vm.faderIntent(model,q.db);if(intent){const {action,...payload}=intent;send(action,payload);}}}
 function clearVisual(){visual=null;if(settleTimer!==null){clearTimeout(settleTimer);settleTimer=null;}}
 function settleLevel(){if(settleTimer!==null)clearTimeout(settleTimer);settleTimer=setTimeout(()=>{settleTimer=null;visual=null;syncLevel();},1500);}
 function finishLevel(){dragging=false;flushLevel();if(visual)settleLevel();}
 function cancelLevel(){const old=pointer;pointer=null;if(old!==null&&box.hasPointerCapture?.(old))box.releasePointerCapture(old);dragging=false;queued=null;if(levelTimer!==null){clearTimeout(levelTimer);levelTimer=null;}clearVisual();syncLevel();}
 // Canonical rail geometry and taper, independent of console gesture delegation.
 const box=lower.querySelector(".fader-box"),travel=box.querySelector(".fader-travel");
 let pointer=null,unity=false;
 function inputLevel(db){db=Math.round(db*10)/10;visual={db,lease:lease(model.fader)};paintLevel(db);queued=visual;if(levelTimer===null)levelTimer=setTimeout(flushLevel,50);}
 function fromPointer(e){const r=travel.getBoundingClientRect();if(r.height<=0)return;const y=e.clientY-r.top;let db=vm.fromTravel(100*(1-y/r.height));if(!e.altKey&&Math.abs(y-r.height*(1-vm.toTravel(0)/100))<=(unity?12:7)){db=0;unity=true;}else unity=false;inputLevel(db);}
 box.addEventListener("pointerdown",e=>{e.stopPropagation();if(e.button!==0||fader.disabled)return;e.preventDefault();fader.focus({preventScroll:true});pointer=e.pointerId;dragging=true;unity=false;box.setPointerCapture?.(pointer);fromPointer(e);});
 box.addEventListener("pointermove",e=>{if(pointer===e.pointerId){e.stopPropagation();fromPointer(e);}});
 box.addEventListener("pointerup",e=>{if(pointer===e.pointerId){e.stopPropagation();fromPointer(e);pointer=null;finishLevel();}});
 box.addEventListener("pointercancel",e=>{if(pointer===e.pointerId){pointer=null;cancelLevel();}});
 box.addEventListener("lostpointercapture",e=>{if(pointer===e.pointerId){pointer=null;cancelLevel();}});
 fader.addEventListener("input",e=>{e.stopPropagation();inputLevel(Number(fader.value));});
 fader.addEventListener("change",e=>{e.stopPropagation();finishLevel();});fader.addEventListener("blur",finishLevel);
 function syncLevel(){const f=model.fader,key=lease(f);if(visual&&visual.lease!==key){const old=pointer;pointer=null;if(old!==null&&box.hasPointerCapture?.(old))box.releasePointerCapture(old);clearVisual();queued=null;dragging=false;}if(visual&&!dragging&&Math.abs(visual.db-f.db)<.11)clearVisual();fader.disabled=f.channel==="0";if(!dragging&&!visual)paintLevel(f.db);}
 // No existing mixer action may interpret this projection as a separate track.
 for(const event of ["click","dblclick","keydown","keyup","contextmenu"])root.addEventListener(event,e=>e.stopPropagation());
 if(child){document.body.classList.add("sp-child");const console=document.createElement("div");console.className="console-body";console.dataset.density="comfort";console.append(root);document.body.append(console);}else{const master=document.getElementById("master");if(!master)return;master.before(root);}
 // Canonical fader may expand in collapsed layouts. Observe the actual adjacent
 // strip and match its section height; no independent height heuristic.
 let reference=null,alignmentObserver=null;
 function align(){if(child||root.hidden)return;const neighbor=body.querySelector("#tracks .strip .fader-section")||body.querySelector("#master .fader-section");if(!neighbor)return;if(reference!==neighbor){alignmentObserver?.disconnect();reference=neighbor;alignmentObserver?.observe(neighbor);}const h=neighbor.getBoundingClientRect().height;if(h>0)root.style.setProperty("--sp-aligned-fader-h",h+"px");}
 if(!child&&typeof ResizeObserver==="function"){alignmentObserver=new ResizeObserver(align);alignmentObserver.observe(body);new MutationObserver(align).observe(document.getElementById("tracks"),{childList:true});}
 const padPaint=Array.from({length:pads.length},()=>({pad:null,pending:false,down:false}));
 let toggle=null;if(!child){toggle=document.createElement("button");toggle.type="button";toggle.className="tool";toggle.textContent="SoundPad";toggle.setAttribute("aria-expanded","false");toolbar.append(toggle);}
 const menu=document.createElement("div");menu.className="sp-menu";menu.hidden=true;menu.setAttribute("role","dialog");menu.setAttribute("aria-label","SoundPad options");document.body.append(menu);
 function paint(){
   const hide=!opened||(!child&&model.detached);if(root.hidden!==hide){root.hidden=hide;if(hide){cancelLevel();}else requestAnimationFrame(align);if(!child){body.classList.toggle("soundpad-open",!hide);window.dispatchEvent(new Event("resize"));}}
   if(toggle)toggle.setAttribute("aria-expanded",String(opened));
   syncLevel();paintMeter(model.fader);paintSwitches(model.fader);
   pads.forEach((b,i)=>{const p=model.pads[i],isPending=pending.has(i),isDown=pressed.has(i),last=padPaint[i];
     // Identical accepted PCM telemetry does not redraw pad chrome. Local
     // gestures and pending ACK transitions are independent invalidators.
     if(last.pad===p&&last.pending===isPending&&last.down===isDown)return;
     last.pad=p;last.pending=isPending;last.down=isDown;
     const label=b.querySelector(".sp-label"),icon=b.querySelector(".sp-icon");
     if(label.textContent!==p.label)label.textContent=p.label;
     const color=vm.colorFor(p,i),rgb=vm.rgb(color);
     if(b.style.getPropertyValue("--rgb")!==rgb)b.style.setProperty("--rgb",rgb);
     const [r,g,blue]=rgb.split(" ").map(Number);const dark=String(.2126*r+.7152*g+.0722*blue<105);
     if(b.dataset.dark!==dark)b.dataset.dark=dark;
     if(icon.dataset.icon!==p.icon){icon.dataset.icon=p.icon;icon.innerHTML=svg(p.icon);}
     b.classList.toggle("sp-ready",p.ready);const lit=String(p.loaded),down=String(pressed.has(i));if(b.dataset.lit!==lit)b.dataset.lit=lit;if(b.dataset.down!==down)b.dataset.down=down;b.classList.toggle("sp-lit",p.active);b.classList.toggle("sp-pending",pending.has(i));b.classList.toggle("sp-down",pressed.has(i));b.classList.toggle("sp-loading",p.loading);
     b.querySelector(".sp-loop-mark").hidden=!p.loop;
     const title=p.label+(p.loop?" · Loop Play":"")+(p.active?" · playing":p.loading?" · preparing":p.ready?" · ready":p.loaded?" · waiting for audio device / sample preparation":" · right-click to load");
     describe(b,title);if(b.getAttribute("aria-label")!==title)b.setAttribute("aria-label",title);
     if(b.getAttribute("aria-pressed")!==String(p.active))b.setAttribute("aria-pressed",String(p.active));
   });
   // Diagnostic detail remains accessible without native hover chrome.
   describe(grid,model.error||"");
 }
 function releaseAll(){pressed.clear();pointerIds.clear();keys.clear();paint();}
 function hit(i){pressed.add(i);paint();const command=vm.trigger(model,i);
   if(command&&native){const requestId="soundpad-trigger-"+viewId+"-"+(++serial);pending.set(i,{id:requestId,epoch:model.epoch,generation:model.pads[i].generation,sequence:null,deadline:performance.now()+1500});expirePending();backend.emitEvent("arMixAction",{...command,requestId});}
   else if(native&&!model.pads[i].loaded&&!model.pads[i].loading)send("soundPadLoad",{pad:i});
   else describe(pads[i],model.pads[i].loading?"Preparing sample…":"Sample not ready");
 }
 function closeMenu(focus=false){const old=menuPad;menuPad=-1;menu.hidden=true;menu.replaceChildren();if(focus&&old>=0)pads[old].focus();}
 function menuButton(label,fn){const b=document.createElement("button");b.type="button";b.textContent=label;b.onclick=fn;menu.append(b);return b;}
 function showMenu(i,x,y){
   closeMenu();menuPad=i;const p=model.pads[i];menu.hidden=false;
   menuButton(p.loaded?"Replace sample…":"Load sample…",()=>{closeMenu(true);send("soundPadLoad",{pad:i});});
   if(native)menuButton("Assign hotkey…",()=>{closeMenu();send("soundPadAssignHotkey",{pad:i});});
   menuButton("Rename…",()=>{menu.replaceChildren();const input=document.createElement("input");input.maxLength=64;input.value=p.label;input.setAttribute("aria-label","Pad name");menu.append(input);const apply=()=>{const value=input.value.trim();if(value){send("soundPadRename",{pad:i,value});closeMenu(true);}};menuButton("Apply",apply);input.onkeydown=e=>{if(e.key==="Enter"){e.preventDefault();apply();}};input.focus();input.select();});
   menuButton("Change icon…",()=>{menu.replaceChildren();const icons=document.createElement("div");icons.className="sp-icons";for(const name of vm.icons){const b=document.createElement("button");b.type="button";b.setAttribute("aria-label",name);b.innerHTML=svg(name);b.onclick=()=>{send("soundPadIcon",{pad:i,value:name});closeMenu(true);};icons.append(b);}menu.append(icons);icons.firstChild?.focus();});
   menuButton("Change color…",()=>{
     menu.replaceChildren();
     const colors=document.createElement("div");colors.className="sp-colors";
     const current=vm.colorFor(p,i);
     const input=document.createElement("input");input.type="text";input.maxLength=7;input.value=current;input.setAttribute("aria-label","Pad color (hex)");
     const apply=value=>{if(!vm.validColor(value)||!value){input.setCustomValidity("Use #RRGGBB");input.reportValidity();return;}send("soundPadColor",{pad:i,value:value.toLowerCase()});closeMenu(true);};
     for(const color of vm.palette){const swatch=document.createElement("button");swatch.type="button";swatch.setAttribute("aria-label","Color "+color);swatch.setAttribute("aria-pressed",String(color.toLowerCase()===current.toLowerCase()));swatch.style.setProperty("--swatch",color);swatch.onclick=()=>apply(color);colors.append(swatch);}
     menu.append(colors,input);input.oninput=()=>input.setCustomValidity("");input.onkeydown=e=>{if(e.key==="Enter"){e.preventDefault();apply(input.value.trim());}};
     menuButton("Apply",()=>apply(input.value.trim()));
     menuButton("Default color",()=>{send("soundPadColor",{pad:i,value:""});closeMenu(true);});
     input.focus();input.select();
     menu.style.top=Math.max(4,Math.min(parseFloat(menu.style.top)||4,innerHeight-menu.offsetHeight-4))+"px";
   });
   const loopButton=menuButton("Loop Play",()=>{send("soundPadLoop",{pad:i,value:!p.loop});closeMenu(true);});
   loopButton.setAttribute("role","checkbox");loopButton.setAttribute("aria-checked",String(p.loop));
   loopButton.textContent=(p.loop?"✓  ":"    ")+"Loop Play";
   menuButton("Pad level…",()=>{menu.replaceChildren();const input=document.createElement("input");input.type="range";input.min="0";input.max="1";input.step=".01";input.value=String(p.gain);input.setAttribute("aria-label","Pad level");menu.append(input);menuButton("Apply",()=>{send("soundPadGain",{pad:i,value:Number(input.value)});closeMenu(true);});input.focus();});
   menuButton("Stop sample",()=>{send("soundPadStop",{pad:i});closeMenu(true);});
   menuButton("Clear pad",()=>{send("soundPadClear",{pad:i});closeMenu(true);});
   menu.style.left=Math.max(4,Math.min(x,innerWidth-menu.offsetWidth-4))+"px";menu.style.top=Math.max(4,Math.min(y,innerHeight-menu.offsetHeight-4))+"px";menu.firstChild?.focus();
 }
 const index=e=>{const b=e.target.closest?.(".sp-pad");return b&&grid.contains(b)?Number(b.dataset.pad):-1;};
 grid.addEventListener("pointerdown",e=>{const i=index(e);if(i<0||e.button!==0||pointerIds.has(e.pointerId))return;closeMenu();pads[i].setPointerCapture?.(e.pointerId);pointerIds.set(e.pointerId,i);hit(i);});
 for(const event of ["pointerup","pointercancel","lostpointercapture"])grid.addEventListener(event,e=>{const i=pointerIds.get(e.pointerId);if(i!==undefined){pointerIds.delete(e.pointerId);if(![...pointerIds.values()].includes(i)&&!keys.has(i))pressed.delete(i);paint();}});
 grid.addEventListener("contextmenu",e=>{const i=index(e);if(i<0)return;e.preventDefault();e.stopPropagation();showMenu(i,e.clientX,e.clientY);});
 // Native/assistive activation without pointer or key events. Normal mouse
 // clicks have detail>0; handled keyboard presses prevent synthesized clicks.
 grid.addEventListener("click",e=>{const i=index(e);if(i>=0&&e.detail===0&&!pressed.has(i)){hit(i);pressed.delete(i);paint();}});
 grid.addEventListener("keydown",e=>{const i=index(e);if(i<0)return;if(e.key==="ContextMenu"||e.shiftKey&&e.key==="F10"){e.preventDefault();const r=pads[i].getBoundingClientRect();showMenu(i,r.left,r.bottom);return;}if(e.key===" "||e.key==="Enter"){e.preventDefault();if(e.altKey||e.ctrlKey||e.shiftKey||e.metaKey)return;if(!e.repeat&&!keys.has(i)){keys.add(i);hit(i);}}});
 grid.addEventListener("keyup",e=>{const i=index(e);if(i>=0&&(e.key===" "||e.key==="Enter")){e.preventDefault();keys.delete(i);if(![...pointerIds.values()].includes(i))pressed.delete(i);paint();}});
 grid.addEventListener("focusout",e=>{const i=index(e);if(i>=0&&keys.delete(i)){if(![...pointerIds.values()].includes(i))pressed.delete(i);paint();}});
 window.addEventListener("blur",()=>{cancelLevel();releaseAll();closeMenu();});
 document.addEventListener("pointerdown",e=>{if(!menu.hidden&&!menu.contains(e.target))closeMenu();},true);
 document.addEventListener("keydown",e=>{if(e.key==="Escape"&&!menu.hidden){e.preventDefault();closeMenu(true);}});
 function open(value){opened=value;closeMenu();releaseAll();if(value)send("soundPadQuery");else {pending.clear();expirePending();send("soundPadUnsubscribe");}paint();}
 if(toggle)toggle.onclick=()=>{if(model.detached){send("soundPadDetach");return;}open(!opened);};
 if(child)header.addEventListener("pointerdown",e=>{if(e.button===0&&native)backend.emitEvent("arMixSoundPadWindowDrag",{});});
 pager.addEventListener("click",e=>{const op=e.target.closest("button")?.dataset.op;if(op==="stop")send("soundPadStopAll");if(op==="dock")send(child?"soundPadDock":"soundPadDetach");if(op==="close"){if(child)send("soundPadDock");else open(false);}});
 if(native){
   backend.addEventListener("arMixSoundPadState",raw=>{const next=vm.accept(model,raw);if(next!==model){model=next;if(model.error&&!dragging){clearVisual();queued=null;}settlePending();}});
   backend.addEventListener("arMixSoundPadAck",ack=>{for(const [i,p] of pending)if(p.id===ack?.requestId){if(ack.ok===true&&typeof ack.sequence==="string"&&/^[1-9][0-9]{0,19}$/.test(ack.sequence))p.sequence=ack.sequence;else pending.delete(i);settlePending();break;}});
   if(child){backend.emitEvent("arMixSoundPadWindowReady",{});send("soundPadQuery");}
 }
 window.addEventListener("arMixSoundPadIdentityChanged",()=>{if(!root.hidden)paintMeter(model.fader);});
 paint();requestAnimationFrame(align);
})();
