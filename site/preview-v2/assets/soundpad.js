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
 // Lucide 0.456.0 (https://github.com/lucide-icons/lucide/tree/0.456.0/icons).
 // Legacy bank IDs wave/clap/horn map to audio-waveform/hand/megaphone.
 // ISC License
 // Copyright (c) for portions of Lucide are held by Cole Bemis 2013-2022 as part of Feather (MIT). All other copyright (c) for Lucide are held by Lucide Contributors 2022.
 // Permission to use, copy, modify, and/or distribute this software for any
 // purpose with or without fee is hereby granted, provided that the above
 // copyright notice and this permission notice appear in all copies.
 // THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 // WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 // MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 // ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 // WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 // ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 // OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 const glyphs=Object.freeze({
  "wave": "<path d=\"M2 13a2 2 0 0 0 2-2V7a2 2 0 0 1 4 0v13a2 2 0 0 0 4 0V4a2 2 0 0 1 4 0v13a2 2 0 0 0 4 0v-4a2 2 0 0 1 2-2\" />",
  "laugh": "<circle cx=\"12\" cy=\"12\" r=\"10\" /><path d=\"M18 13a6 6 0 0 1-6 5 6 6 0 0 1-6-5h12Z\" /><line x1=\"9\" x2=\"9.01\" y1=\"9\" y2=\"9\" /><line x1=\"15\" x2=\"15.01\" y1=\"9\" y2=\"9\" />",
  "clap": "<path d=\"M18 11V6a2 2 0 0 0-2-2a2 2 0 0 0-2 2\" /><path d=\"M14 10V4a2 2 0 0 0-2-2a2 2 0 0 0-2 2v2\" /><path d=\"M10 10.5V6a2 2 0 0 0-2-2a2 2 0 0 0-2 2v8\" /><path d=\"M18 8a2 2 0 1 1 4 0v6a8 8 0 0 1-8 8h-2c-2.8 0-4.5-.86-5.99-2.34l-3.6-3.6a2 2 0 0 1 2.83-2.82L7 15\" />",
  "horn": "<path d=\"m3 11 18-5v12L3 14v-3z\" /><path d=\"M11.6 16.8a3 3 0 1 1-5.8-1.6\" />",
  "bell": "<path d=\"M6 8a6 6 0 0 1 12 0c0 7 3 9 3 9H3s3-2 3-9\" /><path d=\"M10.3 21a1.94 1.94 0 0 0 3.4 0\" />",
  "star": "<path d=\"M11.525 2.295a.53.53 0 0 1 .95 0l2.31 4.679a2.123 2.123 0 0 0 1.595 1.16l5.166.756a.53.53 0 0 1 .294.904l-3.736 3.638a2.123 2.123 0 0 0-.611 1.878l.882 5.14a.53.53 0 0 1-.771.56l-4.618-2.428a2.122 2.122 0 0 0-1.973 0L6.396 21.01a.53.53 0 0 1-.77-.56l.881-5.139a2.122 2.122 0 0 0-.611-1.879L2.16 9.795a.53.53 0 0 1 .294-.906l5.165-.755a2.122 2.122 0 0 0 1.597-1.16z\" />",
  "heart": "<path d=\"M19 14c1.49-1.46 3-3.21 3-5.5A5.5 5.5 0 0 0 16.5 3c-1.76 0-3 .5-4.5 2-1.5-1.5-2.74-2-4.5-2A5.5 5.5 0 0 0 2 8.5c0 2.3 1.5 4.05 3 5.5l7 7Z\" />",
  "drum": "<path d=\"m2 2 8 8\" /><path d=\"m22 2-8 8\" /><ellipse cx=\"12\" cy=\"9\" rx=\"10\" ry=\"5\" /><path d=\"M7 13.4v7.9\" /><path d=\"M12 14v8\" /><path d=\"M17 13.4v7.9\" /><path d=\"M2 9v8a10 5 0 0 0 20 0V9\" />",
  "music": "<path d=\"M9 18V5l12-2v13\" /><circle cx=\"6\" cy=\"18\" r=\"3\" /><circle cx=\"18\" cy=\"16\" r=\"3\" />",
  "music-2": "<circle cx=\"8\" cy=\"18\" r=\"4\" /><path d=\"M12 18V2l7 4\" />",
  "mic": "<path d=\"M12 2a3 3 0 0 0-3 3v7a3 3 0 0 0 6 0V5a3 3 0 0 0-3-3Z\" /><path d=\"M19 10v2a7 7 0 0 1-14 0v-2\" /><line x1=\"12\" x2=\"12\" y1=\"19\" y2=\"22\" />",
  "headphones": "<path d=\"M3 14h3a2 2 0 0 1 2 2v3a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-7a9 9 0 0 1 18 0v7a2 2 0 0 1-2 2h-1a2 2 0 0 1-2-2v-3a2 2 0 0 1 2-2h3\" />",
  "speaker": "<rect width=\"16\" height=\"20\" x=\"4\" y=\"2\" rx=\"2\" /><path d=\"M12 6h.01\" /><circle cx=\"12\" cy=\"14\" r=\"4\" /><path d=\"M12 14h.01\" />",
  "volume-2": "<path d=\"M11 4.702a.705.705 0 0 0-1.203-.498L6.413 7.587A1.4 1.4 0 0 1 5.416 8H3a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2.416a1.4 1.4 0 0 1 .997.413l3.383 3.384A.705.705 0 0 0 11 19.298z\" /><path d=\"M16 9a5 5 0 0 1 0 6\" /><path d=\"M19.364 18.364a9 9 0 0 0 0-12.728\" />",
  "radio": "<path d=\"M4.9 19.1C1 15.2 1 8.8 4.9 4.9\" /><path d=\"M7.8 16.2c-2.3-2.3-2.3-6.1 0-8.5\" /><circle cx=\"12\" cy=\"12\" r=\"2\" /><path d=\"M16.2 7.8c2.3 2.3 2.3 6.1 0 8.5\" /><path d=\"M19.1 4.9C23 8.8 23 15.1 19.1 19\" />",
  "guitar": "<path d=\"m11.9 12.1 4.514-4.514\" /><path d=\"M20.1 2.3a1 1 0 0 0-1.4 0l-1.114 1.114A2 2 0 0 0 17 4.828v1.344a2 2 0 0 1-.586 1.414A2 2 0 0 1 17.828 7h1.344a2 2 0 0 0 1.414-.586L21.7 5.3a1 1 0 0 0 0-1.4z\" /><path d=\"m6 16 2 2\" /><path d=\"M8.2 9.9C8.7 8.8 9.8 8 11 8c2.8 0 5 2.2 5 5 0 1.2-.8 2.3-1.9 2.8l-.9.4A2 2 0 0 0 12 18a4 4 0 0 1-4 4c-3.3 0-6-2.7-6-6a4 4 0 0 1 4-4 2 2 0 0 0 1.8-1.2z\" /><circle cx=\"11.5\" cy=\"12.5\" r=\".5\" fill=\"currentColor\" />",
  "piano": "<path d=\"M18.5 8c-1.4 0-2.6-.8-3.2-2A6.87 6.87 0 0 0 2 9v11a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2v-8.5C22 9.6 20.4 8 18.5 8\" /><path d=\"M2 14h20\" /><path d=\"M6 14v4\" /><path d=\"M10 14v4\" /><path d=\"M14 14v4\" /><path d=\"M18 14v4\" />",
  "disc-3": "<circle cx=\"12\" cy=\"12\" r=\"10\" /><path d=\"M6 12c0-1.7.7-3.2 1.8-4.2\" /><circle cx=\"12\" cy=\"12\" r=\"2\" /><path d=\"M18 12c0 1.7-.7 3.2-1.8 4.2\" />",
  "party-popper": "<path d=\"M5.8 11.3 2 22l10.7-3.79\" /><path d=\"M4 3h.01\" /><path d=\"M22 8h.01\" /><path d=\"M15 2h.01\" /><path d=\"M22 20h.01\" /><path d=\"m22 2-2.24.75a2.9 2.9 0 0 0-1.96 3.12c.1.86-.57 1.63-1.45 1.63h-.38c-.86 0-1.6.6-1.76 1.44L14 10\" /><path d=\"m22 13-.82-.33c-.86-.34-1.82.2-1.98 1.11c-.11.7-.72 1.22-1.43 1.22H17\" /><path d=\"m11 2 .33.82c.34.86-.2 1.82-1.11 1.98C9.52 4.9 9 5.52 9 6.23V7\" /><path d=\"M11 13c1.93 1.93 2.83 4.17 2 5-.83.83-3.07-.07-5-2-1.93-1.93-2.83-4.17-2-5 .83-.83 3.07.07 5 2Z\" />",
  "sparkles": "<path d=\"M9.937 15.5A2 2 0 0 0 8.5 14.063l-6.135-1.582a.5.5 0 0 1 0-.962L8.5 9.936A2 2 0 0 0 9.937 8.5l1.582-6.135a.5.5 0 0 1 .963 0L14.063 8.5A2 2 0 0 0 15.5 9.937l6.135 1.581a.5.5 0 0 1 0 .964L15.5 14.063a2 2 0 0 0-1.437 1.437l-1.582 6.135a.5.5 0 0 1-.963 0z\" /><path d=\"M20 3v4\" /><path d=\"M22 5h-4\" /><path d=\"M4 17v2\" /><path d=\"M5 18H3\" />",
  "zap": "<path d=\"M4 14a1 1 0 0 1-.78-1.63l9.9-10.2a.5.5 0 0 1 .86.46l-1.92 6.02A1 1 0 0 0 13 10h7a1 1 0 0 1 .78 1.63l-9.9 10.2a.5.5 0 0 1-.86-.46l1.92-6.02A1 1 0 0 0 11 14z\" />",
  "flame": "<path d=\"M8.5 14.5A2.5 2.5 0 0 0 11 12c0-1.38-.5-2-1-3-1.072-2.143-.224-4.054 2-6 .5 2.5 2 4.9 4 6.5 2 1.6 3 3.5 3 5.5a7 7 0 1 1-14 0c0-1.153.433-2.294 1-3a2.5 2.5 0 0 0 2.5 2.5z\" />",
  "bomb": "<circle cx=\"11\" cy=\"13\" r=\"9\" /><path d=\"M14.35 4.65 16.3 2.7a2.41 2.41 0 0 1 3.4 0l1.6 1.6a2.4 2.4 0 0 1 0 3.4l-1.95 1.95\" /><path d=\"m22 2-1.5 1.5\" />",
  "siren": "<path d=\"M7 18v-6a5 5 0 1 1 10 0v6\" /><path d=\"M5 21a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1v-1a2 2 0 0 0-2-2H7a2 2 0 0 0-2 2z\" /><path d=\"M21 12h1\" /><path d=\"M18.5 4.5 18 5\" /><path d=\"M2 12h1\" /><path d=\"M12 2v1\" /><path d=\"m4.929 4.929.707.707\" /><path d=\"M12 12v6\" />",
  "trophy": "<path d=\"M6 9H4.5a2.5 2.5 0 0 1 0-5H6\" /><path d=\"M18 9h1.5a2.5 2.5 0 0 0 0-5H18\" /><path d=\"M4 22h16\" /><path d=\"M10 14.66V17c0 .55-.47.98-.97 1.21C7.85 18.75 7 20.24 7 22\" /><path d=\"M14 14.66V17c0 .55.47.98.97 1.21C16.15 18.75 17 20.24 17 22\" /><path d=\"M18 2H6v7a6 6 0 0 0 12 0V2Z\" />",
  "smile": "<circle cx=\"12\" cy=\"12\" r=\"10\" /><path d=\"M8 14s1.5 2 4 2 4-2 4-2\" /><line x1=\"9\" x2=\"9.01\" y1=\"9\" y2=\"9\" /><line x1=\"15\" x2=\"15.01\" y1=\"9\" y2=\"9\" />",
  "ghost": "<path d=\"M9 10h.01\" /><path d=\"M15 10h.01\" /><path d=\"M12 2a8 8 0 0 0-8 8v12l3-3 2.5 2.5L12 19l2.5 2.5L17 19l3 3V10a8 8 0 0 0-8-8z\" />",
  "dog": "<path d=\"M11.25 16.25h1.5L12 17z\" /><path d=\"M16 14v.5\" /><path d=\"M4.42 11.247A13.152 13.152 0 0 0 4 14.556C4 18.728 7.582 21 12 21s8-2.272 8-6.444a11.702 11.702 0 0 0-.493-3.309\" /><path d=\"M8 14v.5\" /><path d=\"M8.5 8.5c-.384 1.05-1.083 2.028-2.344 2.5-1.931.722-3.576-.297-3.656-1-.113-.994 1.177-6.53 4-7 1.923-.321 3.651.845 3.651 2.235A7.497 7.497 0 0 1 14 5.277c0-1.39 1.844-2.598 3.767-2.277 2.823.47 4.113 6.006 4 7-.08.703-1.725 1.722-3.656 1-1.261-.472-1.855-1.45-2.239-2.5\" />",
  "cloud-lightning": "<path d=\"M6 16.326A7 7 0 1 1 15.71 8h1.79a4.5 4.5 0 0 1 .5 8.973\" /><path d=\"m13 12-3 5h4l-3 5\" />",
  "timer": "<line x1=\"10\" x2=\"14\" y1=\"2\" y2=\"2\" /><line x1=\"12\" x2=\"15\" y1=\"14\" y2=\"11\" /><circle cx=\"12\" cy=\"14\" r=\"8\" />",
  "circle-alert": "<circle cx=\"12\" cy=\"12\" r=\"10\" /><line x1=\"12\" x2=\"12\" y1=\"8\" y2=\"12\" /><line x1=\"12\" x2=\"12.01\" y1=\"16\" y2=\"16\" />",
  "car": "<path d=\"M19 17h2c.6 0 1-.4 1-1v-3c0-.9-.7-1.7-1.5-1.9C18.7 10.6 16 10 16 10s-1.3-1.4-2.2-2.3c-.5-.4-1.1-.7-1.8-.7H5c-.6 0-1.1.4-1.4.9l-1.4 2.9A3.7 3.7 0 0 0 2 12v4c0 .6.4 1 1 1h2\" /><circle cx=\"7\" cy=\"17\" r=\"2\" /><path d=\"M9 17h6\" /><circle cx=\"17\" cy=\"17\" r=\"2\" />"
});
 const svg=n=>'<svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">'+glyphs[n]+'</svg>';
 const pads=palette.map((color,i)=>{const b=document.createElement("button");b.type="button";b.className="sp-pad";b.dataset.pad=String(i);b.style.setProperty("--rgb",vm.rgb(color));b.innerHTML='<span class="sp-cap"><span class="sp-face"><span class="sp-emission"></span><span class="sp-glaze"></span><span class="sp-grain"></span><span class="sp-loop-mark" aria-hidden="true" hidden><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"><path d="m17 2 4 4-4 4M3 11V9a3 3 0 0 1 3-3h15M7 22l-4-4 4-4m14-1v2a3 3 0 0 1-3 3H3"/></svg></span><span class="sp-caption"><span class="sp-icon">'+svg("wave")+'</span><span class="sp-label">Pad '+(i+1)+'</span></span></span></span>';matrix.append(b);return b;});
 // Each page owns five full rows of stable pad IDs.
 const pager=document.createElement("div");pager.className="sp-pager";pager.innerHTML='<button type="button" aria-label="Previous pad page">‹</button><span>1 / 2</span><button type="button" aria-label="Next pad page">›</button><button type="button" data-op="stop" aria-description="Stop all samples" aria-label="Stop all samples">■</button><button type="button" data-op="dock" aria-label="'+(child?'Dock SoundPad':'Detach SoundPad')+'">'+(child?'⇥':'↗')+'</button><button type="button" data-op="close" class="armix-floating-close" aria-label="Close SoundPad"></button>';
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
     const disabled=f.channel==="0"||(isPfl&&!f.pflAvailable);
     if(key.disabled!==disabled)key.disabled=disabled;
     const pressed=String(isPfl?f.pflRequested:f[kind]);
     if(key.getAttribute("aria-pressed")!==pressed)key.setAttribute("aria-pressed",pressed);
     if(isPfl)describe(key,!f.pflAvailable?"PFL · waiting for mixer session":f.pflRequested&&!f.pflApplied?"PFL selected · waiting for MON output":"PFL · pre-fader MON audition");
   }
 }
 let dragging=false,levelTimer=null,settleTimer=null,queued=null,visual=null;
 const meter=lower.querySelector(".meter-box"),meterFills=[...meter.querySelectorAll(".meter-fill")],clip=lower.querySelector(".clip-indicator"),peakLamp=meter.querySelector(".peak");
 clip.removeAttribute("data-action");describe(clip,"Reset observed clip");clip.setAttribute("aria-label","Reset SoundPad clip indication");
 let meterLease="",clipped=false,meterDecayTimer=null;
 clip.onclick=()=>{clipped=false;clip.classList.remove("clipping");peakLamp.classList.remove("clipping");};
 function stopMeterDecay(){
   if(meterDecayTimer!==null){clearTimeout(meterDecayTimer);meterDecayTimer=null;}
 }
 // Native SoundPad state is change-only, unlike the regular mixer meter
 // telemetry. Advance the canonical V51 hold/release even after the final
 // zero (or steady low) sample, without waking the PCM or pad paint paths.
 function paintMeterLanes(f){
   const key=lease(f),changedLease=meterLease!==key;
   if(changedLease){meterLease=key;clipped=false;stopMeterDecay();}
   const measured=f.meterValid===true&&!root.hidden;
   if(!measured)clipped=false;
   const peaks=measured?[f.peakL,f.peakR]:[0,0],ts=performance.now();
   let releasing=false;
   for(let i=0;i<2;i++){
     const k="soundpad:"+i;
     if(changedLease||!measured)shell.clearMeter(meterFills[i],k);
     if(measured&&shell.meter(meterFills[i],peaks[i]>0?20*Math.log10(peaks[i]):-90,ts,k))releasing=true;
   }
   if(releasing){
     // One bounded 12 Hz continuation, shared by both stereo lanes.
     if(meterDecayTimer===null)meterDecayTimer=setTimeout(()=>{
       meterDecayTimer=null;paintMeterLanes(model.fader);
     },1000/12);
   }else stopMeterDecay();
   return peaks;
 }
 function paintMeter(f){
   const peaks=paintMeterLanes(f);
   const measured=f.meterValid===true&&!root.hidden;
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
 function closeMenu(focus=false){const old=menuPad;menuPad=-1;menu.hidden=true;menu.classList.remove("sp-picker");menu.replaceChildren();if(focus&&old>=0)pads[old].focus();}
 function menuButton(label,fn){const b=document.createElement("button");b.type="button";b.textContent=label;b.onclick=fn;menu.append(b);return b;}
 function fitMenu(x=Number.parseFloat(menu.style.left)||4,y=Number.parseFloat(menu.style.top)||4){
   menu.style.left=Math.max(4,Math.min(x,innerWidth-menu.offsetWidth-4))+"px";menu.style.top=Math.max(4,Math.min(y,innerHeight-menu.offsetHeight-4))+"px";
 }
 function showMenu(i,x,y){
   closeMenu();menuPad=i;const p=model.pads[i];menu.hidden=false;
   menuButton(p.loaded?"Replace sample…":"Load sample…",()=>{closeMenu(true);send("soundPadLoad",{pad:i});});
   if(native)menuButton("Assign hotkey…",()=>{closeMenu();send("soundPadAssignHotkey",{pad:i});});
   menuButton("Rename…",()=>{menu.replaceChildren();const input=document.createElement("input");input.maxLength=64;input.value=p.label;input.setAttribute("aria-label","Pad name");menu.append(input);const apply=()=>{const value=input.value.trim();if(value){send("soundPadRename",{pad:i,value});closeMenu(true);}};menuButton("Apply",apply);input.onkeydown=e=>{if(e.key==="Enter"){e.preventDefault();apply();}};input.focus();input.select();});
   menuButton("Change icon…",()=>{
     menu.replaceChildren();menu.classList.add("sp-picker");
     const icons=document.createElement("div");icons.className="sp-icons";
     for(const name of vm.icons){const b=document.createElement("button");b.type="button";b.setAttribute("aria-label",name);b.setAttribute("aria-pressed",String(name===p.icon));b.innerHTML=svg(name);b.onclick=()=>{send("soundPadIcon",{pad:i,value:name});closeMenu(true);};icons.append(b);}
     menu.append(icons);fitMenu();(icons.querySelector('[aria-pressed="true"]')||icons.firstChild)?.focus();
   });
   menuButton("Change color…",()=>{
     menu.replaceChildren();menu.classList.add("sp-picker");
     const colors=document.createElement("div");colors.className="sp-colors";
     const current=vm.colorFor(p,i);
     const input=document.createElement("input");input.type="text";input.maxLength=7;input.value=current;input.setAttribute("aria-label","Pad color (hex)");
     const apply=value=>{if(!vm.validColor(value)||!value){input.setCustomValidity("Use #RRGGBB");input.reportValidity();return;}send("soundPadColor",{pad:i,value:value.toLowerCase()});closeMenu(true);};
     for(const color of vm.swatches){const swatch=document.createElement("button");swatch.type="button";swatch.setAttribute("aria-label","Color "+color);swatch.setAttribute("aria-pressed",String(color.toLowerCase()===current.toLowerCase()));swatch.style.setProperty("--swatch",color);swatch.onclick=()=>apply(color);colors.append(swatch);}
     menu.append(colors,input);input.oninput=()=>input.setCustomValidity("");input.onkeydown=e=>{if(e.key==="Enter"){e.preventDefault();apply(input.value.trim());}};
     menuButton("Apply",()=>apply(input.value.trim()));
     menuButton("Default color",()=>{send("soundPadColor",{pad:i,value:""});closeMenu(true);});
     input.focus();input.select();
     fitMenu();
   });
   const loopButton=menuButton("Loop Play",()=>{send("soundPadLoop",{pad:i,value:!p.loop});closeMenu(true);});
   loopButton.setAttribute("role","checkbox");loopButton.setAttribute("aria-checked",String(p.loop));
   loopButton.textContent=(p.loop?"✓  ":"    ")+"Loop Play";
   menuButton("Pad level…",()=>{menu.replaceChildren();const input=document.createElement("input");input.type="range";input.min="0";input.max="1";input.step=".01";input.value=String(p.gain);input.setAttribute("aria-label","Pad level");menu.append(input);menuButton("Apply",()=>{send("soundPadGain",{pad:i,value:Number(input.value)});closeMenu(true);});input.focus();});
   menuButton("Stop sample",()=>{send("soundPadStop",{pad:i});closeMenu(true);});
   menuButton("Clear pad",()=>{send("soundPadClear",{pad:i});closeMenu(true);});
   fitMenu(x,y);menu.firstChild?.focus();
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
