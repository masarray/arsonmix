// SPDX-License-Identifier: AGPL-3.0-only
(()=>{"use strict";
 const vm=window.ArSonSoundPadVM;if(!vm)return;
 const backend=window.__JUCE__?.backend,native=!!(backend?.emitEvent&&backend?.addEventListener);
 const child=document.documentElement.dataset.soundpadWindow==="true";
 const body=document.querySelector(".console-body"),toolbar=document.querySelector(".command-bar");
 if(!child&&(!body||!toolbar))return;
 const base=document.currentScript?.src||document.baseURI;
 const style=document.createElement("link");style.rel="stylesheet";style.href=new URL("soundpad.css",base).href;document.head.append(style);
 const send=(action,extra={})=>{if(native)backend.emitEvent("arMixAction",{action,...extra});};
 let model=vm.empty(),opened=child,menuPad=-1,pressed=new Set(),pointerIds=new Map(),keys=new Set();
 // Native dedup survives WebView reload; each view owns a unique request
 // namespace even if the docked/desktop page starts in the same millisecond.
 const pending=new Map(),viewId=Date.now().toString(36)+"-"+Math.random().toString(36).slice(2,10)+(child?"f":"d");let serial=0,pendingTimer=null;
 function expirePending(){if(pendingTimer!==null){clearTimeout(pendingTimer);pendingTimer=null;}const now=performance.now();for(const [i,p] of pending)if(p.deadline<=now)pending.delete(i);if(pending.size)pendingTimer=setTimeout(expirePending,Math.max(1,Math.min(...[...pending.values()].map(p=>p.deadline))-now));paint();}
 function settlePending(){for(const [i,p] of pending)if(p.epoch!==model.epoch||(p.sequence&&BigInt(model.applied)>=BigInt(p.sequence))||(!p.sequence&&model.pads[i].lastTrigger!==p.lastTrigger))pending.delete(i);expirePending();}
 const root=document.createElement("aside");root.className="sp-bank";root.setAttribute("aria-label","ArSon SoundPad");root.hidden=!child;
 const header=document.createElement("div");header.className="sp-header";header.innerHTML='<span class="sp-channel-number" title="Native ChannelId">SFX</span><span class="sp-channel-name">Sound FX</span><button type="button" data-op="stop" title="Stop all samples" aria-label="Stop all samples">■</button><button type="button" data-op="dock" aria-label="'+(child?'Dock SoundPad':'Detach SoundPad')+'">'+(child?'⇥':'↗')+'</button><button type="button" data-op="close" aria-label="Close SoundPad">×</button>';
 const grid=document.createElement("div");grid.className="sp-grid";
 const palette=["0 225 188","255 196 32","0 219 184","255 121 61","255 112 54","255 110 65","255 128 53","255 117 58","255 211 20","255 43 127","255 40 45","28 193 255","162 112 242","114 216 109","255 183 24","74 158 255"];
 const glyphs={wave:'<path d="M3 10v4m4-9v14m5-16v18m5-14v10m4-7v4"/>',laugh:'<circle cx="12" cy="12" r="9"/><path d="M7 13q5 8 10 0zM7 9l2-1m6 0 2 1"/>',clap:'<path d="m6 12-3-4m6 1-2-6m5 5V2m3 7 2-5m-1 8 4-3q4 3-3 10-5 5-11 0l-3-4q-1-3 2-2l4 3"/>',horn:'<path d="M3 9h5l9-5v16l-9-5H3zm17-1q4 4 0 8"/>',bell:'<path d="M4 17h16l-3-4V9a5 5 0 0 0-10 0v4zm6 3h4"/>',star:'<path d="m12 2 3 7 7 1-5 5 1 7-6-4-6 4 1-7-5-5 7-1z"/>',heart:'<path d="M12 21 3 12C-2 4 7 0 12 7 17 0 26 4 21 12z"/>',drum:'<ellipse cx="12" cy="7" rx="9" ry="4"/><path d="M3 7v10q9 8 18 0V7M4 10l4 10 4-9 4 9 4-10"/>'};
 const svg=n=>'<svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.55" stroke-linecap="round" stroke-linejoin="round">'+glyphs[n]+'</svg>';
 const pads=palette.map((color,i)=>{const b=document.createElement("button");b.type="button";b.className="sp-pad";b.dataset.pad=String(i);b.style.setProperty("--rgb",color);b.innerHTML='<span class="sp-cap"><span class="sp-face"><span class="sp-emission"></span><span class="sp-glaze"></span><span class="sp-grain"></span><span class="sp-caption"><span class="sp-icon">'+svg("wave")+'</span><span class="sp-label">Pad '+(i+1)+'</span></span></span></span>';grid.append(b);return b;});
 const status=document.createElement("div");status.className="sp-status";status.setAttribute("role","status");
 // Performance area uses real available dimensions, not a hard-coded row count.
 const panel=document.createElement("div");panel.className="sp-metal-panel";
 const pager=document.createElement("div");pager.className="sp-pager";pager.innerHTML='<button type="button" aria-label="Previous pad page">‹</button><span>1 / 1</span><button type="button" aria-label="Next pad page">›</button>';
 const [prevPad,nextPad]=pager.querySelectorAll("button");const pageLabel=pager.querySelector("span");
 let padPage=0,padCapacity=16,padFrame=0;
 function drawPadPage(){const count=Math.ceil(pads.length/padCapacity);padPage=Math.max(0,Math.min(count-1,padPage));pads.forEach((b,i)=>{const hide=i<padPage*padCapacity||i>=(padPage+1)*padCapacity;if(b.hidden!==hide)b.hidden=hide;});prevPad.disabled=padPage===0;nextPad.disabled=padPage===count-1;pageLabel.textContent=(padPage+1)+" / "+count;}
 function sizePads(){padFrame=0;if(root.hidden||grid.clientWidth<=8||grid.clientHeight<=8)return;const g=vm.geometry(grid.clientWidth-8,grid.clientHeight-8,pads.length);const first=padPage*padCapacity;padCapacity=g.capacity;padPage=Math.floor(first/padCapacity);grid.style.setProperty("--sp-cols",String(g.cols));drawPadPage();}
 function queueSize(){if(!padFrame)padFrame=requestAnimationFrame(sizePads);}
 prevPad.onclick=()=>{padPage--;drawPadPage();};nextPad.onclick=()=>{padPage++;drawPadPage();};
 panel.append(grid,pager,status);
 // Actual SFX ChannelId fader, same gain owner in docked and detached views.
 const lower=document.createElement("div");lower.className="sp-volume";
 lower.innerHTML='<div class="sp-level-head"><output class="sp-level-value">0.0 dB</output><button type="button" class="sp-clip" aria-label="Reset SoundPad clip indication" title="Reset observed clip">CLIP</button></div><div class="sp-fader-work"><div class="sp-meter" role="img" aria-label="SoundPad stereo post-fader meter unavailable"><div class="sp-meter-bars"><div class="sp-meter-lane"><div class="sp-meter-fill left"></div></div><div class="sp-meter-lane"><div class="sp-meter-fill right"></div></div></div><div class="sp-meter-scale">'+[0,-12,-24,-36,-48,-60].map(db=>'<span style="top:'+(-db/60*100)+'%">'+db+'</span>').join("")+'</div></div><div class="sp-fader-slot"><input class="sp-fader-input" type="range" min="0" max="100" step=".01" value="77" aria-label="SoundPad channel volume" disabled></div><div class="sp-fader-scale">'+vm.taper.map(([db,pct])=>'<span style="top:'+(100-pct)+'%">'+(db>0?"+":"")+db+'</span>').join("")+'</div></div><div class="sp-footer"><span>Sound FX</span><span aria-hidden="true">♫</span></div>';
 const fader=lower.querySelector(".sp-fader-input"),readout=lower.querySelector(".sp-level-value");
 let dragging=false,levelTimer=null,settleTimer=null,queued=null,visual=null;
 const meter=lower.querySelector(".sp-meter"),meterFills=[...meter.querySelectorAll(".sp-meter-fill")],clip=lower.querySelector(".sp-clip");
 let meterLease="",clipped=false;
 clip.onclick=()=>{clipped=false;clip.classList.remove("clipping");};
 function paintMeter(f){
   const key=lease(f);
   if(meterLease!==key){meterLease=key;clipped=false;}
   const measured=f.meterValid===true;
   if(!measured)clipped=false;
   const peaks=measured?[f.peakL,f.peakR]:[0,0];
   for(let i=0;i<2;i++){
     const db=peaks[i]>0?20*Math.log10(peaks[i]):-60;
     const pct=Math.max(0,Math.min(100,(db+60)/60*100));
     const lit=pct.toFixed(2)+"%";
     if(meterFills[i].style.getPropertyValue("--lit")!==lit)meterFills[i].style.setProperty("--lit",lit);
   }
   if(measured&&peaks.some(p=>p>=1))clipped=true;
   clip.classList.toggle("clipping",clipped);
   meter.setAttribute("aria-label",measured?"SoundPad stereo post-fader dBFS meter":"SoundPad stereo post-fader meter unavailable");
   const identity=window.ArSonSoundPadChannelIdentity?.(f.channel);
   const number=header.querySelector(".sp-channel-number"),name=header.querySelector(".sp-channel-name");
   const footer=lower.querySelector(".sp-footer span");
   const label=identity?.name||"Sound FX",caption=identity?.number||(f.channel==="0"?"SFX":"ID "+f.channel);
   if(number.textContent!==caption)number.textContent=caption;
   if(name.textContent!==label)name.textContent=label;
   if(footer.textContent!==label)footer.textContent=label;
   if(identity?.color&&/^#[0-9a-f]{6}$/i.test(identity.color)){
     root.style.setProperty("--sp-identity-color",identity.color);
   }else root.style.removeProperty("--sp-identity-color");
 }
 const lease=f=>f.channel+"/"+f.deviceEpoch+"/"+f.graphRevision;
 function paintLevel(db){readout.textContent=db<=-60?"−∞ dB":db.toFixed(1)+" dB";fader.setAttribute("aria-valuetext",readout.textContent);}
 function flushLevel(){if(levelTimer!==null){clearTimeout(levelTimer);levelTimer=null;}const q=queued;queued=null;if(q&&q.lease===lease(model.fader)){const intent=vm.faderIntent(model,q.db);if(intent){const {action,...payload}=intent;send(action,payload);}}}
 function clearVisual(){visual=null;if(settleTimer!==null){clearTimeout(settleTimer);settleTimer=null;}}
 function settleLevel(){if(settleTimer!==null)clearTimeout(settleTimer);settleTimer=setTimeout(()=>{settleTimer=null;visual=null;syncLevel();},1500);}
 function finishLevel(){dragging=false;flushLevel();if(visual)settleLevel();}
 function cancelLevel(){dragging=false;queued=null;if(levelTimer!==null){clearTimeout(levelTimer);levelTimer=null;}clearVisual();syncLevel();}
 fader.addEventListener("pointerdown",()=>{dragging=true;});
 fader.addEventListener("input",()=>{const db=Math.round(vm.fromTravel(Number(fader.value))*10)/10;visual={db,lease:lease(model.fader)};paintLevel(db);queued=visual;if(levelTimer===null)levelTimer=setTimeout(flushLevel,50);});
 fader.addEventListener("change",finishLevel);fader.addEventListener("pointerup",finishLevel);fader.addEventListener("pointercancel",cancelLevel);fader.addEventListener("blur",finishLevel);
 function syncLevel(){const f=model.fader,key=lease(f);if(visual&&visual.lease!==key){clearVisual();queued=null;dragging=false;}if(visual&&!dragging&&Math.abs(visual.db-f.db)<.11)clearVisual();fader.disabled=f.channel==="0";if(!dragging&&!visual){const val=String(vm.toTravel(f.db));if(fader.value!==val)fader.value=val;paintLevel(f.db);}}
 root.append(header,panel,lower);
 if(typeof ResizeObserver==="function"){const observer=new ResizeObserver(queueSize);observer.observe(grid);}
 if(child){document.body.classList.add("sp-child");document.body.append(root);}else{const master=document.getElementById("master");if(!master)return;master.before(root);}
 let toggle=null;if(!child){toggle=document.createElement("button");toggle.type="button";toggle.className="tool";toggle.textContent="SoundPad";toggle.setAttribute("aria-expanded","false");toolbar.append(toggle);}
 const menu=document.createElement("div");menu.className="sp-menu";menu.hidden=true;menu.setAttribute("role","dialog");menu.setAttribute("aria-label","SoundPad options");document.body.append(menu);
 function paint(){
   const hide=!opened||(!child&&model.detached);if(root.hidden!==hide){root.hidden=hide;if(hide){cancelLevel();}else queueSize();if(!child){body.classList.toggle("soundpad-open",!hide);window.dispatchEvent(new Event("resize"));}}
   if(toggle)toggle.setAttribute("aria-expanded",String(opened));
   syncLevel();paintMeter(model.fader);
   pads.forEach((b,i)=>{const p=model.pads[i],label=b.querySelector(".sp-label"),icon=b.querySelector(".sp-icon");
     if(label.textContent!==p.label)label.textContent=p.label;
     if(icon.dataset.icon!==p.icon){icon.dataset.icon=p.icon;icon.innerHTML=svg(p.icon);}
     b.classList.toggle("sp-ready",p.ready);const lit=String(p.active||pending.has(i)||p.ready),down=String(pressed.has(i));if(b.dataset.lit!==lit)b.dataset.lit=lit;if(b.dataset.down!==down)b.dataset.down=down;b.classList.toggle("sp-lit",p.active);b.classList.toggle("sp-pending",pending.has(i));b.classList.toggle("sp-down",pressed.has(i));b.classList.toggle("sp-loading",p.loading);
     const title=p.label+(p.loading?" · preparing":p.ready?" · ready":" · right-click to load");
     if(b.title!==title){b.title=title;b.setAttribute("aria-label",title);}
     if(b.getAttribute("aria-pressed")!==String(p.active))b.setAttribute("aria-pressed",String(p.active));
   });
   const msg=model.error||(!native?"Desktop app required":!model.pads.some(p=>p.loaded)?"Click a pad to load a sample":!model.routed?"Connect verified MAIN · play loaded pad":"Right-click to configure");
   if(status.textContent!==msg)status.textContent=msg;
 }
 function releaseAll(){pressed.clear();pointerIds.clear();keys.clear();paint();}
 function hit(i){pressed.add(i);paint();const command=vm.trigger(model,i);
   if(command&&native){const requestId="soundpad-trigger-"+viewId+"-"+(++serial);pending.set(i,{id:requestId,epoch:model.epoch,lastTrigger:model.pads[i].lastTrigger,sequence:null,deadline:performance.now()+1500});expirePending();backend.emitEvent("arMixAction",{...command,requestId});}
   else if(native&&!model.pads[i].loaded&&!model.pads[i].loading)send("soundPadLoad",{pad:i});
   else status.textContent=model.pads[i].loading?"Preparing sample…":"Sample not ready · right-click to replace";
 }
 function closeMenu(focus=false){const old=menuPad;menuPad=-1;menu.hidden=true;menu.replaceChildren();if(focus&&old>=0)pads[old].focus();}
 function menuButton(label,fn){const b=document.createElement("button");b.type="button";b.textContent=label;b.onclick=fn;menu.append(b);return b;}
 function showMenu(i,x,y){
   closeMenu();menuPad=i;const p=model.pads[i];menu.hidden=false;
   menuButton(p.loaded?"Replace sample…":"Load sample…",()=>{closeMenu(true);send("soundPadLoad",{pad:i});});
   menuButton("Rename…",()=>{menu.replaceChildren();const input=document.createElement("input");input.maxLength=64;input.value=p.label;input.setAttribute("aria-label","Pad name");menu.append(input);const apply=()=>{const value=input.value.trim();if(value){send("soundPadRename",{pad:i,value});closeMenu(true);}};menuButton("Apply",apply);input.onkeydown=e=>{if(e.key==="Enter"){e.preventDefault();apply();}};input.focus();input.select();});
   menuButton("Change icon…",()=>{menu.replaceChildren();const icons=document.createElement("div");icons.className="sp-icons";for(const name of vm.icons){const b=document.createElement("button");b.type="button";b.title=name;b.setAttribute("aria-label",name);b.innerHTML=svg(name);b.onclick=()=>{send("soundPadIcon",{pad:i,value:name});closeMenu(true);};icons.append(b);}menu.append(icons);icons.firstChild?.focus();});
   menuButton("Pad level…",()=>{menu.replaceChildren();const input=document.createElement("input");input.type="range";input.min="0";input.max="1";input.step=".01";input.value=String(p.gain);input.setAttribute("aria-label","Pad level");menu.append(input);menuButton("Apply",()=>{send("soundPadGain",{pad:i,value:Number(input.value)});closeMenu(true);});input.focus();});
   menuButton("Stop sample",()=>{send("soundPadStop",{pad:i});closeMenu(true);});
   menuButton("Clear pad",()=>{send("soundPadClear",{pad:i});closeMenu(true);});
   menu.style.left=Math.max(4,Math.min(x,innerWidth-menu.offsetWidth-4))+"px";menu.style.top=Math.max(4,Math.min(y,innerHeight-menu.offsetHeight-4))+"px";menu.firstChild?.focus();
 }
 const index=e=>{const b=e.target.closest?.(".sp-pad");return b&&grid.contains(b)?Number(b.dataset.pad):-1;};
 grid.addEventListener("pointerdown",e=>{const i=index(e);if(i<0||e.button!==0)return;e.preventDefault();closeMenu();pads[i].focus({preventScroll:true});pads[i].setPointerCapture?.(e.pointerId);pointerIds.set(e.pointerId,i);hit(i);});
 for(const event of ["pointerup","pointercancel","lostpointercapture"])grid.addEventListener(event,e=>{const i=pointerIds.get(e.pointerId);if(i!==undefined){pointerIds.delete(e.pointerId);if(![...pointerIds.values()].includes(i)&&!keys.has(i))pressed.delete(i);paint();}});
 grid.addEventListener("contextmenu",e=>{const i=index(e);if(i<0)return;e.preventDefault();e.stopPropagation();showMenu(i,e.clientX,e.clientY);});
 grid.addEventListener("keydown",e=>{const i=index(e);if(i<0)return;if(e.key==="ContextMenu"||e.shiftKey&&e.key==="F10"){e.preventDefault();const r=pads[i].getBoundingClientRect();showMenu(i,r.left,r.bottom);return;}if(e.key===" "||e.key==="Enter"){e.preventDefault();if(!e.repeat&&!keys.has(i)){keys.add(i);hit(i);}}});
 grid.addEventListener("keyup",e=>{const i=index(e);if(i>=0&&(e.key===" "||e.key==="Enter")){e.preventDefault();keys.delete(i);if(![...pointerIds.values()].includes(i))pressed.delete(i);paint();}});
 grid.addEventListener("focusout",e=>{const i=index(e);if(i>=0&&keys.delete(i)){if(![...pointerIds.values()].includes(i))pressed.delete(i);paint();}});
 window.addEventListener("blur",()=>{cancelLevel();releaseAll();closeMenu();});
 document.addEventListener("pointerdown",e=>{if(!menu.hidden&&!menu.contains(e.target))closeMenu();},true);
 document.addEventListener("keydown",e=>{if(e.key==="Escape"&&!menu.hidden){e.preventDefault();closeMenu(true);}});
 function open(value){opened=value;closeMenu();releaseAll();if(value)send("soundPadQuery");else {pending.clear();expirePending();send("soundPadUnsubscribe");}paint();}
 if(toggle)toggle.onclick=()=>{if(model.detached){send("soundPadDetach");return;}open(!opened);};
 if(child)header.addEventListener("pointerdown",e=>{if(e.button===0&&!e.target.closest("button")&&native)backend.emitEvent("arMixSoundPadWindowDrag",{});});
 header.addEventListener("click",e=>{const op=e.target.closest("button")?.dataset.op;if(op==="stop")send("soundPadStopAll");if(op==="dock")send(child?"soundPadDock":"soundPadDetach");if(op==="close"){if(child)send("soundPadDock");else open(false);}});
 if(native){
   backend.addEventListener("arMixSoundPadState",raw=>{const next=vm.accept(model,raw);if(next!==model){model=next;if(model.error&&!dragging){clearVisual();queued=null;}settlePending();}});
   backend.addEventListener("arMixSoundPadAck",ack=>{for(const [i,p] of pending)if(p.id===ack?.requestId){if(ack.ok===true&&typeof ack.sequence==="string"&&/^[1-9][0-9]{0,19}$/.test(ack.sequence))p.sequence=ack.sequence;else pending.delete(i);settlePending();break;}});
   if(child){backend.emitEvent("arMixSoundPadWindowReady",{});send("soundPadQuery");}
 }
 window.addEventListener("arMixSoundPadIdentityChanged",()=>{if(!root.hidden)paintMeter(model.fader);});
 paint();queueSize();
})();
