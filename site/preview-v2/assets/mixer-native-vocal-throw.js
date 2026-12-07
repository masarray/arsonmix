/* Vocal Throw: controls ONLY, on the single approved /preview/ mixer.
   No browser DSP or optimistic FX ACK: all state comes from JUCE PCM graph. */
(() => {
"use strict";
const ID="armix.builtin.vocal-throw.v1";
const defaults=()=>({mode:2,bpm:120,division:0,repeats:3,captureMs:460,
 silenceMs:220,thresholdDb:-35,wet:.42,decay:.55,ducking:.7});
const presets={
 Concert:defaults(),
 Fast:{...defaults(),division:1,repeats:4,captureMs:330,decay:.6},
 Ballad:{...defaults(),bpm:72,captureMs:650,wet:.48},
 Word:{...defaults(),mode:0,captureMs:280,silenceMs:180}
};
const ranges={bpm:[60,200],repeats:[1,6],captureMs:[80,1500],silenceMs:[80,900],
 thresholdDb:[-65,-15],wet:[0,1],decay:[.15,.9],ducking:[0,1]};
const valid=s=>s&&[0,1,2].includes(s.mode)&&[0,1,2,3].includes(s.division)&&
 Object.entries(ranges).every(([k,[min,max]])=>
 Number.isFinite(s[k])&&s[k]>=min&&s[k]<=max);
const same=(a,b)=>Object.keys(defaults()).every(k=>a[k]===b[k]);
const clamp=(v,min,max)=>Math.max(min,Math.min(max,v));
const backend=()=>window.__JUCE__?.backend;
const native=()=>typeof backend()?.emitEvent==="function";
const snapshot=()=>window.__ARMIX_NATIVE_M2__?.fxEditorState?.()||window.__ARMIX_NATIVE_M2__?.state?.()?.current;

const panel=document.createElement("section");
panel.className="mx-vthrow";panel.id="mxNativeVocalThrow";panel.hidden=true;
panel.setAttribute("role","dialog");panel.setAttribute("aria-modal","false");
panel.setAttribute("aria-label","Vocal Throw");
// One universal 260-degree rounded level arc for EVERY hardware encoder.
// The PNG cap and locator rotate together; only the cap and arc advance.
const rotaryArc='<svg class="vt-knob-meter" viewBox="0 0 100 100" aria-hidden="true" focusable="false">'+
 '<path class="vt-meter-track" d="M16.295 78.284 A44 44 0 1 1 83.705 78.284" pathLength="100"/>'+
 '<path class="vt-meter-fill" d="M16.295 78.284 A44 44 0 1 1 83.705 78.284" pathLength="100"/>'+
 '</svg>';
panel.innerHTML=[
 '<header class="vt-face-header"><div class="brand"><span class="brand-mark">ARSON</span><span class="brand-name">VOCAL THROW</span></div><span class="channel" id="vtChannel"></span>',
 '<label class="vt-preset"><select id="vtPreset" aria-label="Vocal Throw preset"><option value="Concert">Concert</option><option value="Fast">Fast Echo</option><option value="Ballad">Ballad</option><option value="Word">Last Word</option><option value="Custom" disabled>Custom</option></select></label>',
 '<button id="vtDetails" class="vt-details-switch" type="button" aria-expanded="false" aria-controls="vtDetailBay">Details</button>',
 '<span class="armix-fx-caption-pair"><button class="vt-power armix-builtin-fx-power" id="vtPower" data-fx-state="unknown" aria-pressed="false" aria-label="Vocal Throw state unavailable" type="button" disabled>⏻</button><button class="vt-close armix-floating-close armix-builtin-fx-close" id="vtClose" aria-label="Close Vocal Throw" aria-description="Close Vocal Throw" type="button">×</button></span></header>',
 '<div class="body vt-hardware"><section class="vt-console" aria-label="Vocal Throw hardware controls">',
 '<div class="vt-instrument">',
 '<div class="vt-center"><button id="vtThrow" class="vt-throw-button" type="button" aria-label="Throw captured vocal phrase" aria-description="THROW — send the captured phrase into the echo"><span class="vt-throw-aura" aria-hidden="true"></span></button><span class="vt-throw-engraving" aria-hidden="true">THROW</span></div>',
 '</div>',
 '<div class="vt-performance"><div class="vt-wet-module vt-encoder" data-key="wet"><span class="vt-encoder-name">MIX</span><button class="vt-encoder-face" id="vtWetDial" role="slider" type="button" aria-label="Echo wet mix" aria-valuemin="0" aria-valuemax="100" aria-valuenow="42" tabindex="0">'+rotaryArc+'<span class="vt-encoder-needle" aria-hidden="true"></span></button><output class="vt-encoder-value" id="vtWetValue">42%</output></div>',
 '<div class="vt-trigger"><div class="vt-mode-buttons" role="group" aria-label="Vocal trigger mode"><button type="button" data-mode="0">MAN</button><button type="button" data-mode="1">AUTO</button><button type="button" data-mode="2">HYBRID</button></div><select id="vtMode" class="vt-virtual-input" tabindex="-1" aria-hidden="true"><option value="0">Manual</option><option value="1">Auto</option><option value="2">Hybrid</option></select></div>',
 '<div class="vt-clock-tap"><div class="vt-tempo"><div class="vt-clock-screen" aria-label="Music tempo display"><div class="vt-lcd-top"><span>TEMPO</span><span id="vtClockLabel">MAN</span></div><div class="vt-lcd-digits"><button type="button" id="vtDisplayBpm" aria-description="Click to set manual BPM" aria-label="Edit manual BPM">120</button><span>BPM</span></div><label class="vt-manual-bpm"><input id="vtBpm" type="number" min="60" max="200" step="1" aria-label="Manual BPM" aria-description="Manual BPM"></label></div></div><button id="vtTap" class="vt-tap-button" type="button"><span>TAP</span><small>BPM</small></button></div></div></section>',
 '<section id="vtTransport" class="vt-transport" aria-label="Rhythm and music source">',
 '<div class="vt-pulse"><span class="vt-small-label">RHYTHM</span><div class="vt-division-buttons" role="group" aria-label="Delay division"><button type="button" data-division="0">1/4</button><button type="button" data-division="1">1/8</button><button type="button" data-division="2">1/8 D</button><button type="button" data-division="3">1/2</button></div><select id="vtDivision" class="vt-virtual-input" tabindex="-1" aria-hidden="true"><option value="0">1/4</option><option value="1">1/8</option><option value="2">1/8 D</option><option value="3">1/2</option></select><input id="vtRepeats" class="vt-virtual-input" type="number" min="1" max="6" step="1" tabindex="-1" aria-hidden="true"><div id="vtBeatRail" class="vt-repeat-leds" aria-label="Echo repeat count"><i></i><i></i><i></i><i></i><i></i><i></i><span id="vtRhythm" class="vt-screen-reader">1/4 · HYBRID</span></div></div>',
 '<div class="vt-music-source"><label for="vtMusicSource" class="vt-small-label">MUSIC</label><select id="vtMusicSource" aria-label="Music tempo source"><option value="0">Manual / TAP</option></select><span id="vtMusicStatus" class="music-status">TAP</span></div></section>',
 '<section id="vtDetailBay" class="vt-detail-bay" aria-label="Phrase detection and echo detail" hidden><div class="vt-encoder-bank" id="vtEncodersLeft" role="group" aria-label="Phrase detection"></div><div class="vt-encoder-bank" id="vtEncodersRight" role="group" aria-label="Echo tail"></div></section>',
 '<footer class="vt-status-rail"><span class="vt-device"><i class="dot" id="vtDot"></i><span id="vtStatus">LIVE</span></span><span class="vt-hint" id="vtHint" role="status"></span><span id="vtCount" aria-description="Completed throw cues">0</span></footer></div><div class="vt-bypass-veil" aria-hidden="true">BYPASSED</div>'
].join("");
document.body.append(panel);
const $=id=>panel.querySelector("#"+id);
function showDetails(open){
 $("vtDetails").setAttribute("aria-expanded",String(open));
 $("vtDetailBay").hidden=!open;
 $("vtTransport").hidden=open;
}
$("vtDetails").addEventListener("click",()=>{
 showDetails($("vtDetailBay").hidden);
});
// Name the actual legacy controls. No continuous-delay/V2 parameters here.
const guidance={
 captureMs:"Length of recent vocal audio captured by a throw.",
 silenceMs:"Silence needed to recognize a phrase ending in Auto or Hybrid.",
 thresholdDb:"Level that distinguishes vocal activity from room noise.",
 decay:"How much quieter each echo repeat becomes.",
 ducking:"Reduce echo while the singer is still singing.",
 repeats:"Maximum echo repeats per throw."
};
const encoderMeta={
 captureMs:["CAPTURE","ms",5,"vtEncodersLeft"],
 silenceMs:["END","ms",10,"vtEncodersLeft"],
 thresholdDb:["GATE","dB",1,"vtEncodersLeft"],
 decay:["DECAY","%",.01,"vtEncodersRight"],
 ducking:["DUCK","%",.01,"vtEncodersRight"],
 repeats:["REPEATS","x",1,"vtEncodersRight"]
};
for(const [key,[title,unit,,bank]] of Object.entries(encoderMeta)){
 const node=document.createElement("div");
 node.className="vt-encoder";node.dataset.key=key;
 node.innerHTML='<span class="vt-encoder-name">'+title+'</span>'+
  '<button class="vt-encoder-face" type="button" role="slider" tabindex="0" aria-label="'+title+'">'+rotaryArc+'<span class="vt-encoder-needle" aria-hidden="true"></span></button>'+
  '<output class="vt-encoder-value"></output>';
 node.querySelector("output").dataset.unit=unit;
 node.querySelector("button").setAttribute("aria-description",guidance[key]);
 $(bank).append(node);
}
let current=null,accepted=defaults(),draft=defaults(),pending=null,
 readId="",readSent=0,seq=1,taps=[],windowDrag=null;
let tempoPending=null,musicSource="0",musicReadback=null;
const context=()=>{
 const state=snapshot(),id=current&&window.__ARMIX_NATIVE_M2__?.nativeIdFor?.(current.track);
 const fx=state?.graph?.channels?.find(ch=>ch.id===id)?.inserts?.[current?.slot];
 if(!(state?.admitted||state?.logical)||!id||fx?.catalogId!==ID||fx?.id!==current?.instanceId)return null;
 return {channelId:id,slot:current.slot,instanceId:fx.id,
  deviceEpoch:state.logical?"0":state.device.epoch,
  ...(state.logical?{workspaceToken:state.workspaceToken}:{}),graphRevision:state.graph.revision};
};
const hint=text=>{$("vtHint").textContent=text;};
const presetBar=window.ArSonMixBuiltinFxPresetBar?.create({
 host:panel,select:$("vtPreset"),label:"Vocal Throw",catalogId:ID,
 context,stable:()=>!pending&&!tempoPending&&!rotaryDirty,
 readAccepted:()=>({...accepted}),validate:valid,
 factoryValue:settings=>Object.entries(presets)
   .find(([,v])=>same(v,settings))?.[0]||"Custom",
 notice:hint,
 // Typed portable data enters ONLY the existing native Throw SETTINGS SPSC.
 // No cue, live tempo source, echo history, or native callback file IO.
 apply:values=>{
  if(!valid(values)||pending||tempoPending||!context())return null;
  draft={...values};
  return send("nativeThrowSet")?pending?.requestId||null:null;
 }
});
if(!presetBar)throw Error("Shared native built-in preset bar not installed");
function refreshMusicChannels(){
 const state=snapshot(),ctx=context(),selector=$("vtMusicSource");
 const selected=tempoPending?.source||musicSource;
 const candidates=(state?.graph?.channels||[]).filter(ch=>
  ch&&ch.id&&String(ch.id)!==String(ctx?.channelId)&&
  ["INPUT","GROUP","FX_RETURN","FXRETURN"].includes(
   String(ch.role||"").toUpperCase().replaceAll("-","_")));
 selector.replaceChildren(new Option("Manual / TAP","0"));
 for(const ch of candidates)selector.add(new Option(
  String(ch.name||ch.id).slice(0,45),String(ch.id)));
 if([...selector.options].some(x=>x.value===String(selected)))
  selector.value=String(selected);
 else selector.value="0";
 selector.disabled=!ctx||!native()||Boolean(ctx.workspaceToken)||Boolean(tempoPending);
}
function renderMusicStatus(tempo){
 if(tempo)musicReadback=tempo;
 const label=$("vtMusicStatus"),clock=$("vtClockLabel"),number=$("vtDisplayBpm");
 const fallback=()=>{number.textContent=String(Math.round(accepted.bpm));clock.textContent="MAN";};
 if(tempoPending){label.textContent="CONNECT";label.ariaDescription="Validating music channel";clock.textContent="CHECK";return;}
 if(musicSource==="0"){label.textContent="TAP";label.ariaDescription="Manual BPM / TAP";fallback();return;}
 if(!musicReadback?.musicSourceActive){label.textContent="NO SIGNAL";label.ariaDescription="Music source unavailable · manual BPM fallback";fallback();return;}
 if(!musicReadback.musicLocked){label.textContent="LISTEN";label.ariaDescription="Listening for beat · manual BPM fallback";fallback();return;}
 const confidence=Math.round(Math.max(0,Math.min(1,Number(musicReadback.musicConfidence)||0))*100);
 const beatGrid=musicReadback.musicGridAvailable===true;
 const bpm=Math.round(Number(musicReadback.musicBpm));
 label.textContent=beatGrid?bpm+" · GRID":bpm+" · BPM";
 label.ariaDescription="Auto tempo "+bpm+" BPM · "+confidence+"% confidence · "+(beatGrid?"beat grid":"BPM only");
 clock.textContent=beatGrid?"LOCK":"AUTO";
 number.textContent=String(bpm);
}
function syncPower(){
 const state=snapshot(),id=current&&window.__ARMIX_NATIVE_M2__?.nativeIdFor?.(current.track);
 const lane=state?.graph?.channels?.find(ch=>ch.id===id),fx=lane?.inserts?.[current?.slot];
 const value=!context()?"unknown":(lane.fxRackBypassed||state?.raw?.globalFxBypassed===true)?"rack-off":fx.bypassed?"off":"on";
 panel.dataset.fxState=value;
 const btn=$("vtPower");btn.dataset.fxState=value;
 btn.disabled=value==="unknown"||value==="rack-off";
 btn.ariaDescription=value==="on"?"Active · click to bypass":value==="off"?"Bypassed · click to enable":
  value==="rack-off"?"FX rack bypassed":"Native FX unavailable";
 btn.setAttribute("aria-pressed",String(value==="on"));
 btn.setAttribute("aria-label",btn.ariaDescription);
 // A wheel-driven SET must never toggle the performance disc's grayscale.
 // Only a real trigger waits for its AUDIO ACK. A wheel SET may not dim this disc.
 $("vtThrow").disabled=value!=="on"||pending?.command==="nativeThrowTrigger";
 $("vtThrow").setAttribute("aria-busy",String(!!pending));
 $("vtStatus").textContent=value==="on"?
  ($("vtThrow").dataset.tail==="true"?"TAIL":"LIVE"):
  value==="off"?"BYPASS":value==="rack-off"?"RACK OFF":"OFFLINE";
}
function paint(){
 $("vtMode").value=String(draft.mode);
 if(panel.querySelector(".vt-clock-screen").dataset.editing!=="true")
  $("vtBpm").value=String(draft.bpm);
 $("vtDivision").value=String(draft.division);$("vtRepeats").value=String(draft.repeats);
 for(const [key,[,unit]] of Object.entries(encoderMeta)){
  const node=panel.querySelector('.vt-encoder[data-key="'+key+'"]');
  const min=ranges[key][0],max=ranges[key][1];
  const pct=(draft[key]-min)/(max-min);
  const turn=-130+260*pct;
  node.style.setProperty("--turn",turn.toFixed(2)+"deg");
  // pathLength=100 guarantees a linearly advancing, rounded 260-degree arc.
  // Never rotate the knob chassis with the pointer.
  node.style.setProperty("--arc-offset",(100-pct*100).toFixed(3));
  node.querySelector(".vt-encoder-value").textContent=
   (unit==="%"?Math.round(draft[key]*100):Math.round(draft[key]))+unit;
  const dial=node.querySelector(".vt-encoder-face");
  dial.setAttribute("aria-valuemin",String(min));
  dial.setAttribute("aria-valuemax",String(max));
  dial.setAttribute("aria-valuenow",String(draft[key]));
  dial.setAttribute("aria-valuetext",node.querySelector(".vt-encoder-value").textContent);
 }
 const wetPct=Math.round(draft.wet*100);
 $("vtWetValue").textContent=wetPct+"%";
 $("vtWetDial").style.setProperty("--turn",(-130+260*draft.wet).toFixed(2)+"deg");
 $("vtWetDial").style.setProperty("--arc-offset",(100-draft.wet*100).toFixed(3));
 $("vtWetDial").setAttribute("aria-valuenow",String(wetPct));
 $("vtWetDial").setAttribute("aria-valuetext",wetPct+" percent");
 for(const b of panel.querySelectorAll(".vt-mode-buttons button"))
  b.setAttribute("aria-pressed",String(Number(b.dataset.mode)===draft.mode));
 for(const b of panel.querySelectorAll(".vt-division-buttons button"))
  b.setAttribute("aria-pressed",String(Number(b.dataset.division)===draft.division));
 $("vtPreset").value=Object.entries(presets).find(([,v])=>same(v,draft))?.[0]||"Custom";
 presetBar.paint();
 const rhythmic=["1/4","1/8","DOTTED 1/8","1/2"][accepted.division];
 const modes=["MANUAL","AUTO","HYBRID"];
 $("vtRhythm").textContent=rhythmic+" · "+modes[accepted.mode];
 for(const [index,led] of [...$("vtBeatRail").querySelectorAll("i")].entries())
  led.dataset.on=String(index<accepted.repeats);
 renderMusicStatus();
 syncPower();
}
function requestSnapshot(force=false){
 const ctx=context();if(!native()||!ctx||panel.hidden)return;
 const now=Date.now();if(!force&&readId&&now-readSent<900)return;
 readId="throwsnap-"+now+"-"+(++seq);readSent=now;
 backend().emitEvent("arMixAction",{action:"nativeThrowSnapshot",requestId:readId,...ctx});
}
function send(command){
 const ctx=context();
 if(!native()||!ctx){hint("Native DSP unavailable");return false;}
 if(command==="nativeThrowTrigger"&&ctx.workspaceToken){hint("Connect audio to trigger the delay");return false;}
 if(pending){hint("Waiting for DSP ACK");return false;}
 if(command==="nativeThrowSet"&&(!valid(draft)||same(draft,accepted)))return false;
 const requestId="throw-"+String(Date.now()*1000+(++seq%1000));
 pending={requestId,command,ack:false,created:Date.now(),settings:command==="nativeThrowSet"?{...draft}:null};
 const payload={action:command,requestId,...ctx};
 if(command==="nativeThrowSet")payload.settings={...draft};
 backend().emitEvent("arMixAction",payload);
 hint(command==="nativeThrowTrigger"?"Waiting for audio callback":"Applying to DSP");
 syncPower();return true;
}
// The large LCD numerals double as the manual BPM edit target. Numeric
// entry is integrated into the screen and never dangles below the chassis.
const bpmScreen=panel.querySelector(".vt-clock-screen");
$("vtDisplayBpm").addEventListener("click",()=>{
 if(!current||pending)return;
 bpmScreen.dataset.editing="true";
 $("vtBpm").value=String(draft.bpm);
 $("vtBpm").focus();$("vtBpm").select();
});
$("vtBpm").addEventListener("keydown",e=>{
 if(e.key==="Escape"){
  e.preventDefault();e.stopPropagation();
  $("vtBpm").value=String(accepted.bpm);
  $("vtBpm").blur();
 }else if(e.key==="Enter"){
  e.preventDefault();$("vtBpm").blur();
 }
});
$("vtBpm").addEventListener("blur",()=>{bpmScreen.dataset.editing="false";});
for(const [key,id] of [["mode","vtMode"],["bpm","vtBpm"],
 ["division","vtDivision"],["repeats","vtRepeats"]]){
 $(id).addEventListener("change",()=>{
  draft={...draft,[key]:Number($(id).value)};paint();streamRotary();
 });
}
// Physical rotary control: vertical pointer drag, mouse wheel and keyboard.
let wheelFlush=null; // bounded control-plane stream, never PCM
let lastRotarySend=0,rotaryDirty=false;
function flushRotary(){
 clearTimeout(wheelFlush);wheelFlush=null;
 if(!rotaryDirty||pending||panel.hidden||!context())return;
 if(same(draft,accepted)){rotaryDirty=false;return;}
 if(send("nativeThrowSet")){rotaryDirty=false;lastRotarySend=Date.now();}
}
function streamRotary(){
 rotaryDirty=true;
 if(pending)return;
 const remaining=90-(Date.now()-lastRotarySend);
 if(remaining<=0)flushRotary();
 else if(!wheelFlush)wheelFlush=setTimeout(flushRotary,remaining);
}
// Stream during drag/wheel, one native edit in flight; retain latest draft.
function bindRotary(face,key,step){
 const [min,max]=ranges[key];
 const quantize=v=>clamp(Number((min+Math.round((v-min)/step)*step).toFixed(8)),min,max);
 let gesture=null;
 const update=v=>{if(!context())return;const next=quantize(v);if(next===draft[key])return;draft={...draft,[key]:next};paint();streamRotary();};
 face.addEventListener("pointerdown",e=>{
  if(e.button!==0||!context())return;
  gesture={id:e.pointerId,y:e.clientY,initial:draft[key],changed:false};
  face.setPointerCapture(e.pointerId);e.preventDefault();
 });
 face.addEventListener("pointermove",e=>{
  if(!gesture||gesture.id!==e.pointerId)return;
  const next=quantize(gesture.initial+(gesture.y-e.clientY)*(max-min)/168*(e.shiftKey?.1:1));
  if(next!==draft[key]){gesture.changed=true;update(next);}
  e.preventDefault();
 });
 const finish=e=>{
  if(!gesture||e.pointerId!==gesture.id)return;
  const changed=gesture.changed;gesture=null;
  if(face.hasPointerCapture?.(e.pointerId))face.releasePointerCapture(e.pointerId);
  if(changed)flushRotary();
 };
 face.addEventListener("pointerup",finish);
 face.addEventListener("pointercancel",()=>{gesture=null;paint();});
 face.addEventListener("wheel",e=>{
  const dir=window.ArMixFxGesture.direction(e);if(!dir||!context())return;
  e.preventDefault();e.stopPropagation();
  update(draft[key]+dir*step*(e.shiftKey?1:2));
 },{passive:false});
 face.addEventListener("keydown",e=>{
  const delta={ArrowUp:1,ArrowRight:1,ArrowDown:-1,ArrowLeft:-1,PageUp:5,PageDown:-5}[e.key];
  if(delta===undefined&&e.key!=="Home"&&e.key!=="End")return;
  e.preventDefault();
  update(e.key==="Home"?min:e.key==="End"?max:draft[key]+delta*step);
  flushRotary();
 });
 face.addEventListener("dblclick",()=>{
  update(defaults()[key]);flushRotary();
 });
}
for(const [key,[,,step]] of Object.entries(encoderMeta))
 bindRotary(panel.querySelector('.vt-encoder[data-key="'+key+'"] .vt-encoder-face'),key,step);
bindRotary($("vtWetDial"),"wet",.01);
for(const button of panel.querySelectorAll(".vt-mode-buttons button")){
 button.addEventListener("click",()=>{
  $("vtMode").value=button.dataset.mode;
  $("vtMode").dispatchEvent(new Event("change",{bubbles:true}));
 });
}
for(const button of panel.querySelectorAll(".vt-division-buttons button")){
 button.addEventListener("click",()=>{
  $("vtDivision").value=button.dataset.division;
  $("vtDivision").dispatchEvent(new Event("change",{bubbles:true}));
 });
}
$("vtMusicSource").addEventListener("change",()=>{
 const ctx=context(),source=String($("vtMusicSource").value);
 if(!ctx||!native()||tempoPending){refreshMusicChannels();return;}
 const requestId="tempo-"+Date.now()+"-"+(++seq);
 tempoPending={requestId,source,created:Date.now()};
 backend().emitEvent("arMixAction",{
  action:"nativeThrowTempoSource",requestId,sourceChannelId:source,...ctx});
 renderMusicStatus();refreshMusicChannels();
});
$("vtPreset").addEventListener("change",()=>{
 const chosen=$("vtPreset").value;
 if(presetBar.selectUser(chosen))return;
 const p=presets[chosen];if(!p)return;
 draft={...p};paint();
 if(send("nativeThrowSet"))presetBar.factoryIntent(pending?.requestId);
});
$("vtThrow").addEventListener("click",()=>send("nativeThrowTrigger"));
$("vtTap").addEventListener("click",()=>{
 const now=performance.now();
 if(taps.length&&now-taps[taps.length-1]>2500)taps=[];
 taps.push(now);if(taps.length>6)taps.shift();
 if(taps.length<3){hint("Tap at least three beats");return;}
 const deltas=taps.slice(1).map((time,i)=>time-taps[i]).filter(v=>v>=280&&v<=1200);
 if(deltas.length<2){hint("Tap a steady beat");return;}
 const ordered=[...deltas].sort((a,b)=>a-b);
 const median=ordered[Math.floor(ordered.length/2)];
 draft={...draft,bpm:clamp(Math.round(60000/median),60,200)};
 paint();send("nativeThrowSet");
});
$("vtPower").addEventListener("click",()=>{
 if(current&&context())window.__ARMIX_NATIVE_M2__?.consumeAction?.(
  current.track,"slotPower",{dataset:{slot:String(current.slot)}});
});
$("vtClose").addEventListener("click",()=>{
 clearTimeout(wheelFlush);wheelFlush=null;rotaryDirty=false;
 panel.hidden=true;pending=null;tempoPending=null;readId="";presetBar.close();
});
window.addEventListener("keydown",e=>{
 if(!window.ArSonMixFxWorkspace&&e.key==="Escape"&&!panel.hidden){
 if(e.target.closest?.(".mx-fxp-form"))return;
 panel.hidden=true;pending=null;readId="";presetBar.close();
}
});
const head=panel.querySelector("header");
head.addEventListener("pointerdown",e=>{
 if(e.button||e.target.closest("button,select"))return;
 const box=panel.getBoundingClientRect();
 windowDrag={id:e.pointerId,dx:e.clientX-box.left,dy:e.clientY-box.top};
 head.setPointerCapture(e.pointerId);e.preventDefault();
});
head.addEventListener("pointermove",e=>{
 if(!windowDrag||e.pointerId!==windowDrag.id)return;
 panel.style.left=clamp(e.clientX-windowDrag.dx,0,Math.max(0,innerWidth-panel.offsetWidth))+"px";
 panel.style.top=clamp(e.clientY-windowDrag.dy,0,Math.max(0,innerHeight-panel.offsetHeight))+"px";
});
head.addEventListener("pointerup",e=>{windowDrag=null;head.releasePointerCapture?.(e.pointerId);});
window.ArSonMixNativeVocalThrow=Object.freeze({
 id:ID,
 insert(target){return Boolean(window.__ARMIX_NATIVE_M2__?.insertPlugin?.(ID,target));},
 open(track,slot){
  current={track,slot,instanceId:null};pending=null;tempoPending=null;musicSource="0";musicReadback=null;readId="";
  clearTimeout(wheelFlush);wheelFlush=null;rotaryDirty=false;lastRotarySend=0;
  presetBar.reset();
  const state=snapshot(),id=window.__ARMIX_NATIVE_M2__?.nativeIdFor?.(track);
  const insert=state?.graph?.channels?.find(ch=>ch.id===id)?.inserts?.[slot];
  if(native()&&(state?.admitted||state?.logical)&&insert?.catalogId===ID&&insert.id){
   current.instanceId=insert.id;draft=defaults();accepted=defaults();
   hint("");
  }else if(!native()){draft=defaults();accepted=defaults();
   hint("Browser preview only · no PCM");}
  else hint("Native FX instance unavailable");
  $("vtChannel").textContent=track.name||"CH";
  panel.dataset.fxTrackId=String(track.id);panel.dataset.fxSlot=String(slot);
  showDetails(false);panel.hidden=false;paint();refreshMusicChannels();requestSnapshot(true);
 },
 close(){panel.hidden=true;pending=null;readId="";presetBar.close();}
});
backend()?.addEventListener?.("arMixBuiltinThrowTempoAck",reply=>{
 if(!tempoPending||reply?.requestId!==tempoPending.requestId)return;
 if(reply.status==="APPLIED"){
  musicSource=tempoPending.source;
  hint("");
 }else hint("Tempo source rejected · "+(reply.errorCode||"STALE"));
 tempoPending=null;refreshMusicChannels();renderMusicStatus();
 requestSnapshot(true);
});
backend()?.addEventListener?.("arMixBuiltinThrowQueue",reply=>{
 if(!pending||reply?.requestId!==pending.requestId)return;
 if(reply.status==="REJECTED"){hint("DSP rejected · "+(reply.errorCode||"STALE"));
  pending=null;rotaryDirty=false;requestSnapshot(true);syncPower();}
});
backend()?.addEventListener?.("arMixBuiltinThrowAck",reply=>{
 if(!pending||reply?.requestId!==pending.requestId)return;
 if(reply.status!=="APPLIED"){hint("DSP rejected · "+(reply.errorCode||"UNKNOWN"));
  pending=null;rotaryDirty=false;requestSnapshot(true);syncPower();return;}
 if(pending.command==="nativeThrowTrigger"){hint("");
  pending=null;requestSnapshot(true);syncPower();}
 else{pending.ack=true;requestSnapshot(true);}
});
backend()?.addEventListener?.("arMixBuiltinThrowSnapshot",reply=>{
 if(panel.hidden||reply?.requestId!==readId)return;
 readId="";readSent=0;
 const ctx=context();
 if(!ctx||reply.status!=="ACCEPTED"||reply.channelId!==ctx.channelId||
    reply.instanceId!==ctx.instanceId||reply.deviceEpoch!==ctx.deviceEpoch||
    reply.graphRevision!==ctx.graphRevision||!valid(reply.settings)||
    reply.addedLatencySamples!==0){hint("Stale FX graph · reopen editor");return;}
 if(reply.musicSourceChannelId!==undefined) {
  musicSource=String(reply.musicSourceChannelId||"0");
  refreshMusicChannels();renderMusicStatus(reply);
 }
 $("vtCount").textContent=String(reply.throwCount||0);
 $("vtCount").setAttribute("aria-label",String(reply.throwCount||0)+" completed throws");
 $("vtDot").classList.toggle("active",reply.tailActive===true);
 $("vtBeatRail").dataset.playing=String(reply.tailActive===true);
 $("vtThrow").dataset.tail=String(reply.tailActive===true);
 $("vtStatus").textContent=reply.tailActive?"TAIL":"LIVE";
 const confirmedSettingsId=pending?.command==="nativeThrowSet"?pending.requestId:"";
 if(pending){
  if(!pending.ack||reply.appliedRequestId!==pending.requestId)return;
  accepted={...reply.settings};if(!rotaryDirty)draft={...accepted};pending=null;
  hint("");
 }else{accepted={...reply.settings};if(!rotaryDirty)draft={...accepted};}
 presetBar.onAccepted(accepted,confirmedSettingsId);
 paint();if(rotaryDirty)streamRotary();
});
backend()?.addEventListener?.("arMixConsoleSnapshot",()=>{
 if(panel.hidden)return;
 if(native()&&!context()){
  pending=null;tempoPending=null;rotaryDirty=false;clearTimeout(wheelFlush);wheelFlush=null;
  hint("FX graph changed · reopen");
 }
 refreshMusicChannels();syncPower();
});
window.setInterval(()=>{
 if(panel.hidden)return;
 presetBar.tick();
 if(pending&&Date.now()-pending.created>3500){hint("DSP ACK timeout");pending=null;rotaryDirty=false;requestSnapshot(true);}
 if(tempoPending&&Date.now()-tempoPending.created>3500){
  hint("Tempo source ACK timeout");tempoPending=null;refreshMusicChannels();
 }
 if(rotaryDirty&&!pending)streamRotary();
 if(native()&&!snapshot()?.logical)requestSnapshot();
 syncPower();
},250);
})();
