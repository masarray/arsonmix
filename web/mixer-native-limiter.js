// SPDX-License-Identifier: AGPL-3.0-only
// One approved mixer WebView. CONTROL/telemetry only, never browser DSP.
(()=>{
"use strict";
const ID="armix.builtin.limiter.v1",backend=window.__JUCE__?.backend,scope=window.__ARMIX_NATIVE_SCOPE__;
if(!backend?.emitEvent||!backend?.addEventListener||!scope?.displayMeterDbfs)return;
const doc=document,clamp=(x,a,b)=>Math.max(a,Math.min(b,x));
const eq=(a,b)=>a&&b&&["gainDb","ceilingDb","releaseMs"].every(k=>Math.fround(a[k])===Math.fround(b[k]))&&a.style===b.style&&a.autoRelease===b.autoRelease;
const valid=s=>!!s&&Number.isFinite(s.gainDb)&&s.gainDb>=-12&&s.gainDb<=18&&
 Number.isFinite(s.ceilingDb)&&s.ceilingDb>=-24&&s.ceilingDb<=0&&
 Number.isFinite(s.releaseMs)&&s.releaseMs>=20&&s.releaseMs<=1000&&
 Number.isInteger(s.style)&&s.style>=0&&s.style<=2&&typeof s.autoRelease==="boolean";
const fmt=(x,d=1)=>Number.isFinite(x)?x.toFixed(d):"—";
const panel=doc.createElement("section");panel.id="mxNativeLimiter";panel.hidden=true;
panel.setAttribute("aria-label","Native Limiter editor");
const style=doc.createElement("style");
style.textContent=
"#mxNativeLimiter{position:fixed;left:0;top:0;z-index:16000;width:min(760px,calc(100vw - 18px));max-height:calc(100vh - 12px);overflow:auto;box-sizing:border-box;color:#d3d7d7;font:11px/1.3 Inter,'Segoe UI',sans-serif;letter-spacing:.015em;border:1px solid #4b5050;border-bottom-color:#080b0c;border-radius:6px;background:linear-gradient(105deg,#141717a8,#070909df 55%,#171a1ac7),url('assets/geq31-brushed-metal.jpg') center/auto 100%;box-shadow:0 12px 32px #0009,inset 0 1px #ffffff24,inset 0 -2px #0008;isolation:isolate}"+
"#mxNativeLimiter[hidden],#mxNativeLimiter [hidden]{display:none!important}"+
"#mxNativeLimiter *{box-sizing:border-box}"+
"#mxNativeLimiter .mx-lim-head{height:37px;display:flex;align-items:center;gap:10px;padding:0 12px;border-bottom:1px solid #060808;box-shadow:0 1px #c6d0cf15;touch-action:none}"+
"#mxNativeLimiter .mx-lim-brand{font-size:15px;letter-spacing:.12em;font-weight:650;color:#e7e9e7;white-space:nowrap;text-shadow:0 1px #000}"+
"#mxNativeLimiter .mx-lim-channel{font-size:10px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:#a7b1b4;flex:1}"+
"#mxNativeLimiter .mx-lim-meta{font-size:9px;color:#aab7b9;white-space:nowrap}"+
"#mxNativeLimiter .mx-lim-tools{display:flex;align-items:center;gap:6px;padding:8px 12px;min-height:38px;flex-wrap:wrap}"+
"#mxNativeLimiter button:not(.armix-builtin-fx-power):not(.armix-builtin-fx-close),#mxNativeLimiter select,#mxNativeLimiter input[type=number]{font:500 11px/1.2 Inter,'Segoe UI',sans-serif;color:#e2e8e7;background:linear-gradient(#3b4141,#202525 48%,#191d1e 52%,#252b2d);border:1px solid #080c0d;border-radius:3px;box-shadow:inset 0 1px #ffffff25,0 1px #ffffff12;min-height:24px;padding:3px 7px}"+
"#mxNativeLimiter select{max-width:220px;min-width:0}#mxNativeLimiter option{background:#202728;color:#e2e8e7}"+
"#mxNativeLimiter button:disabled,#mxNativeLimiter input:disabled,#mxNativeLimiter select:disabled{opacity:.44;cursor:default}"+
"#mxNativeLimiter button:not(:disabled){cursor:pointer}#mxNativeLimiter button[aria-pressed=true]{color:#8de2d7;border-color:#4b9188;background:#223b37}"+
"#mxNativeLimiter :focus-visible{outline:1px solid #72d8c8;outline-offset:2px}"+
"#mxNativeLimiter .mx-lim-lcd{position:relative;margin:0 12px;display:grid;grid-template-columns:minmax(0,1fr) 70px 70px 57px;gap:6px;padding:9px 8px 7px;background:linear-gradient(115deg,#0c1d23,#040b10 46%,#08151b);border:1px solid #05090b;border-radius:5px;box-shadow:inset 0 2px 5px #000b,inset 0 0 0 1px #3a555e88,0 1px #87938d40;overflow:hidden}"+
"#mxNativeLimiter .mx-lim-lcd::after{content:'';position:absolute;inset:0;pointer-events:none;background:linear-gradient(110deg,#e3f6ff0a,transparent 40%);clip-path:polygon(0 0,100% 0,74% 32%,0 16%)}"+
"#mxNativeLimiter .mx-lim-graph{min-width:0;display:flex;flex-direction:column;gap:2px}"+
"#mxNativeLimiter .mx-lim-legend{height:15px;display:flex;align-items:center;gap:10px;white-space:nowrap;color:#aabdc4;font-size:9px;letter-spacing:.04em}"+
"#mxNativeLimiter .mx-lim-legend span:nth-child(2){color:#72d7ca}#mxNativeLimiter .mx-lim-legend span:nth-child(3){color:#e9a05f}"+
"#mxNativeLimiter canvas{display:block;width:100%;height:190px;min-width:0;background:#071219;border:0}"+
"#mxNativeLimiter .mx-lim-lcdfoot{display:flex;justify-content:space-between;gap:5px;color:#9db4bf;font-size:9px;white-space:nowrap}"+
"#mxNativeLimiter .mx-lim-meter{display:flex;flex-direction:column;align-items:center;gap:3px;min-width:0;color:#adbec4;font:10px/1.2 Inter,'Segoe UI',sans-serif}"+
"#mxNativeLimiter .mx-lim-meter .meter-box{height:190px!important;margin:0!important;grid-column:auto!important}"+
"#mxNativeLimiter .mx-lim-meter output{color:#d9efed;font:600 13px/1.2 Inter,'Segoe UI',sans-serif;font-variant-numeric:tabular-nums}"+
"#mxNativeLimiter .mx-lim-gr .meter-box{width:57px!important;min-width:57px!important;max-width:57px!important}"+
"#mxNativeLimiter .mx-lim-gr .vu-bars{width:25px!important;min-width:25px!important;max-width:25px!important;flex-basis:25px!important}"+
"#mxNativeLimiter .mx-lim-gr .meter-lane{transform:rotate(180deg);--meter-led-ramp:linear-gradient(to top,#d19b57,#dc754c 56%,#d03d36)!important}"+
"#mxNativeLimiter .mx-lim-gr output{color:#f1b17b}"+
" #mxNativeLimiter .mx-lim-deck{display:grid;grid-template-columns:118px 96px 96px minmax(120px,1fr) minmax(160px,1.15fr);align-items:center;gap:8px;padding:9px 12px 7px}"+
"#mxNativeLimiter .mx-lim-knob{display:grid;justify-items:center;align-content:center;gap:3px;min-width:0}"+
"#mxNativeLimiter .mx-lim-knob>label{font-size:10px;letter-spacing:.08em;color:#c4c9c8;text-shadow:0 1px #000}"+
"#mxNativeLimiter .mx-lim-dial{position:relative;width:64px;height:64px;border-radius:50%;touch-action:none;cursor:ns-resize;background:conic-gradient(from 225deg,#555f5f 0deg,#313b3b 270deg,transparent 270deg);outline-offset:2px}"+
"#mxNativeLimiter .mx-lim-knob:first-child .mx-lim-dial{width:84px;height:84px}"+
"#mxNativeLimiter .mx-lim-dial::after{content:'';position:absolute;inset:5px;border-radius:50%;background:#171b1b;z-index:0}"+
"#mxNativeLimiter .mx-lim-dial img{position:absolute;inset:8px;width:calc(100% - 16px);height:calc(100% - 16px);object-fit:contain;z-index:1;pointer-events:none;filter:none}"+
"#mxNativeLimiter .mx-lim-pointer{position:absolute;inset:10px;z-index:2;transform:rotate(var(--angle,0deg));pointer-events:none}"+
"#mxNativeLimiter .mx-lim-pointer::before{content:'';position:absolute;top:2px;left:calc(50% - 1px);width:2px;height:12px;background:#f0e6cf;border-radius:1px;box-shadow:0 1px 2px #000}"+
"#mxNativeLimiter .mx-lim-knob input{width:67px;text-align:center;font-variant-numeric:tabular-nums;background:#0a1418!important;color:#b8e8df!important;min-height:21px!important;padding:2px 3px!important}"+
"#mxNativeLimiter .mx-lim-knob:first-child input{font-size:14px;width:82px}"+
"#mxNativeLimiter .mx-lim-auto-value{min-width:67px;height:21px;text-align:center;padding:3px;background:#0a1418;border:1px solid #0a0d0e;border-radius:3px;color:#82d7ca;font:600 11px/1.2 Inter,Segoe UI,sans-serif}#mxNativeLimiter .mx-lim-dial[aria-disabled=true]{opacity:.6;cursor:default}"+
"#mxNativeLimiter .mx-lim-scale{position:absolute;inset:0;z-index:2;pointer-events:none;width:100%;height:100%}"+
"#mxNativeLimiter .mx-lim-unit{color:#9ca6a7;font-size:9px}"+
"#mxNativeLimiter .mx-lim-release,#mxNativeLimiter .mx-lim-delivery{display:grid;gap:5px;min-width:0}"+
"#mxNativeLimiter .mx-lim-cap{font-size:9px;letter-spacing:.12em;color:#adb6b3}"+
"#mxNativeLimiter .mx-lim-style{display:flex;gap:3px;flex-wrap:wrap}#mxNativeLimiter .mx-lim-style button{flex:1;padding:4px 5px!important}"+
"#mxNativeLimiter .mx-lim-delivery select{max-width:100%}"+
"#mxNativeLimiter .mx-lim-loudness{display:grid;grid-template-columns:repeat(6,minmax(0,1fr));gap:1px;margin:0 12px 6px;border:1px solid #0a0e10;border-radius:3px;background:#0a1115;overflow:hidden;box-shadow:inset 0 1px #000}"+
"#mxNativeLimiter .mx-lim-reading{padding:4px 6px 5px;background:#101b20;text-align:center;color:#adbec6;font-size:9px;font-variant-numeric:tabular-nums}"+
"#mxNativeLimiter .mx-lim-reading output{display:block;color:#d8eceb;font-size:15px;font-weight:550;line-height:1.25}"+
"#mxNativeLimiter .mx-lim-reading[data-key=i] output{color:#86ddd1}"+
"#mxNativeLimiter .mx-lim-foot{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:0 12px 8px;color:#b6c2c2;font-size:10px;flex-wrap:wrap}"+
"#mxNativeLimiter .mx-lim-status{overflow:hidden;text-overflow:ellipsis;white-space:nowrap;max-width:100%;color:#b5c8cc}"+
"#mxNativeLimiter label.mx-lim-check{display:inline-flex;align-items:center;gap:4px;white-space:nowrap;color:#bac5c4}"+
"#mxNativeLimiter input[type=checkbox]{accent-color:#54a99e;margin:0}"+
"#mxNativeLimiter .mx-lim-custom{display:flex;gap:4px;align-items:center}#mxNativeLimiter .mx-lim-custom input{width:56px}"+
"@media(max-width:640px){#mxNativeLimiter .mx-lim-deck{grid-template-columns:92px 76px 76px minmax(105px,1fr);gap:5px}#mxNativeLimiter .mx-lim-delivery{grid-column:1/-1;grid-template-columns:auto minmax(0,1fr) auto;align-items:center}#mxNativeLimiter .mx-lim-lcd{grid-template-columns:minmax(0,1fr) 70px 70px 57px;gap:3px;margin:0 7px}#mxNativeLimiter .mx-lim-knob:first-child .mx-lim-dial{width:72px;height:72px}#mxNativeLimiter .mx-lim-loudness{margin:0 7px 6px}#mxNativeLimiter .mx-lim-meta{display:none}}";
style.textContent+=`
#mxNativeLimiter{background:linear-gradient(110deg,#101313dc,#090c0de8 60%,#111515e0),url('assets/geq31-brushed-metal.jpg') center/auto 100%;letter-spacing:0}
#mxNativeLimiter .mx-lim-head{height:32px;padding:0 10px;gap:8px}
#mxNativeLimiter .mx-lim-brand{font-size:13px;letter-spacing:.08em}
#mxNativeLimiter .mx-lim-meta{font-size:10px;color:#909c9e;letter-spacing:.03em}
#mxNativeLimiter .mx-lim-tools{min-height:32px;padding:4px 10px;gap:5px;flex-wrap:nowrap}
#mxNativeLimiter .mx-lim-status{margin-left:auto;color:#98a6a8;font-size:10px}
#mxNativeLimiter .mx-lim-workspace{display:grid;grid-template-columns:118px minmax(0,1fr);gap:8px;padding:4px 10px 0;align-items:stretch}
#mxNativeLimiter .mx-lim-primary{display:flex;flex-direction:column;align-items:stretch;justify-content:center;gap:7px;min-width:0}
#mxNativeLimiter .mx-lim-primary .mx-lim-knob{gap:2px}
#mxNativeLimiter .mx-lim-primary .mx-lim-knob>label{font-size:11px;font-weight:600;letter-spacing:.05em;color:#dce5e4}
#mxNativeLimiter .mx-lim-primary .mx-lim-knob:first-child .mx-lim-dial{width:90px;height:90px}
#mxNativeLimiter .mx-lim-primary .mx-lim-knob:nth-child(2) .mx-lim-dial{width:58px;height:58px}
#mxNativeLimiter .mx-lim-primary .mx-lim-knob:first-child input{font-size:19px;width:86px;min-height:26px!important;color:#d5f7ef!important}
#mxNativeLimiter .mx-lim-drive{font-size:10px;color:#98aaa9;text-align:center;white-space:nowrap}
#mxNativeLimiter .mx-lim-lcd{margin:0;grid-template-columns:minmax(0,1fr) 58px 70px;gap:7px;padding:7px}
#mxNativeLimiter .mx-lim-lcd::after{background:none}
#mxNativeLimiter .mx-lim-graph{gap:2px}
#mxNativeLimiter .mx-lim-legend{font-size:10px;gap:11px;height:16px}
#mxNativeLimiter canvas{height:218px}
#mxNativeLimiter .mx-lim-meter .meter-box{height:218px!important}
#mxNativeLimiter .mx-lim-meter output{font-size:17px}
#mxNativeLimiter .mx-lim-lcdfoot{font-size:10px}
#mxNativeLimiter .mx-lim-deck{grid-template-columns:80px minmax(132px,1fr) minmax(210px,1.4fr);gap:10px;padding:6px 10px 3px;align-items:center}
#mxNativeLimiter .mx-lim-deck .mx-lim-knob:first-child .mx-lim-dial{width:46px;height:46px}
#mxNativeLimiter .mx-lim-deck .mx-lim-knob:first-child input{font-size:11px;width:65px}
#mxNativeLimiter .mx-lim-style button[aria-pressed=true]{background:#29443f;color:#b2eee1;border-color:#72a99b}
#mxNativeLimiter .mx-lim-main-readout{display:grid;grid-template-columns:minmax(0,1fr) auto;align-items:center;gap:5px 8px;font-variant-numeric:tabular-nums}
#mxNativeLimiter .mx-lim-main-readout .mx-lim-loudness{grid-column:1/-1;margin:0;grid-template-columns:repeat(2,minmax(0,1fr))}
#mxNativeLimiter .mx-lim-reading{padding:3px 5px;font-size:10px}
#mxNativeLimiter .mx-lim-reading output{font-size:17px}
#mxNativeLimiter [data-maxgr]{font-size:11px;color:#edb18a;white-space:nowrap}
#mxNativeLimiter .mx-lim-advanced{margin:0 10px 6px;border-top:1px solid #ffffff16}
#mxNativeLimiter .mx-lim-advanced summary{font-size:11px;color:#afbcbd;padding:5px 0 2px;cursor:pointer}
#mxNativeLimiter .mx-lim-options{display:grid;grid-template-columns:minmax(140px,1fr) minmax(0,1.5fr);gap:8px;padding:4px 0;color:#b4c2c3}
#mxNativeLimiter .mx-lim-options .mx-lim-secondary{grid-column:1/-1;grid-template-columns:repeat(4,minmax(0,1fr));margin:0}
#mxNativeLimiter .mx-lim-options .mx-lim-delivery{display:grid;grid-template-columns:1fr}
@media(max-width:640px){#mxNativeLimiter .mx-lim-workspace{grid-template-columns:94px minmax(0,1fr);gap:4px;padding:3px 6px 0}#mxNativeLimiter .mx-lim-primary .mx-lim-knob:first-child .mx-lim-dial{width:72px;height:72px}#mxNativeLimiter .mx-lim-lcd{grid-template-columns:minmax(0,1fr) 54px 66px;gap:3px;padding:5px}#mxNativeLimiter .mx-lim-deck{grid-template-columns:66px minmax(112px,1fr) minmax(156px,1.3fr);gap:5px;padding:4px 6px}#mxNativeLimiter .mx-lim-legend{gap:6px;font-size:9px}#mxNativeLimiter .mx-lim-main-readout{gap:3px}#mxNativeLimiter .mx-lim-meta{display:none}}
`;
doc.head.append(style);
const meterMarkup=(name,gr=false)=>{
 const ticks=gr?[0,6,12,18,24]:[0,-6,-12,-18,-24,-36,-48,-60];
 return '<div class="mx-lim-meter'+(gr?' mx-lim-gr':'')+'" data-meter="'+name+'"><span>'+name+'</span><div class="meter-box mono"><div class="vu-bars"><div class="meter-lane"><div class="meter-fill"></div><span class="meter-peak-hold"></span></div></div><div class="vu-scale"><div class="vu-scale-travel">'+ticks.map(v=>'<span class="vu-tick major'+(v===0?' zero':'')+'" style="top:'+(gr?v/24*100:-v/60*100)+'%"><span>'+v+'</span></span>').join("")+'</div></div></div><output>—</output><small>'+ (gr?'dB GR':'dBFS')+'</small></div>';
};
const knobs=[["gainDb","THRESHOLD",-19,11,.1,"dBFS"],["ceilingDb","CEILING",-24,0,.1,"dBFS"],["releaseMs","RELEASE",20,1000,1,"ms"]];
const engrave=()=>'<svg class="mx-lim-scale" viewBox="0 0 100 100" aria-hidden="true">'+Array.from({length:19},(_,i)=>{
 const a=(-135+i*15)*Math.PI/180,x=Math.sin(a),y=-Math.cos(a),r=i%3===0?42:45;
 return '<line x1="'+(50+x*r)+'" y1="'+(50+y*r)+'" x2="'+(50+x*49)+'" y2="'+(50+y*49)+'" stroke="'+(i%3===0?"#b3beb8":"#77807e")+'" stroke-width="'+(i%3===0?1.1:.65)+'"/>';
}).join("")+'</svg>';
panel.innerHTML='<header class="mx-lim-head"><span class="mx-lim-brand">LIMITER</span><span class="mx-lim-channel"></span><span class="mx-lim-meta" title="0 added audio samples">0 SAMPLES</span><span class="armix-fx-caption-pair"><button class="armix-builtin-fx-power" data-fx-state="unknown" aria-label="Limiter power">⏻</button><button class="armix-builtin-fx-close" aria-label="Close Limiter">×</button></span></header>'+
 '<div class="mx-lim-tools"><select data-preset aria-label="Limiter preset"><option value="CUSTOM">Custom</option></select><span class="mx-lim-status" role="status">Reading native state…</span></div>'+
 '<div class="mx-lim-lcd"><div class="mx-lim-graph"><div class="mx-lim-legend"><span>DRIVE</span><span>OUTPUT</span><span>REDUCTION</span></div><canvas aria-label="Native peak envelope and gain reduction history"></canvas><div class="mx-lim-lcdfoot"><span>INSERT PEAK · dBFS</span><span data-history>8 s</span></div></div>'+meterMarkup("GR",true)+meterMarkup("OUT")+'</div>'+
 '<div class="mx-lim-deck">'+knobs.map(([key,label,min,max,step,unit])=>'<div class="mx-lim-knob" data-knob="'+key+'"><label>'+label+'</label><div class="mx-lim-dial" role="slider" tabindex="0" aria-label="'+label+'" aria-valuemin="'+min+'" aria-valuemax="'+max+'"><img src="assets/mixer-gain-knob-brushed-steel.png" alt="" draggable="false"><span class="mx-lim-pointer"></span>'+engrave()+'</div><input type="number" aria-label="'+label+' value" min="'+min+'" max="'+max+'" step="'+step+'">'+(key==="releaseMs"?'<output class="mx-lim-auto-value" hidden>AUTO</output>':'')+'<span class="mx-lim-unit">'+unit+'</span></div>').join("")+
 '<div class="mx-lim-release"><span class="mx-lim-cap">RELEASE STYLE</span><div class="mx-lim-style"><button data-style="0">Natural</button><button data-style="1">Punch</button><button data-style="2">Smooth</button></div><label class="mx-lim-check"><input type="checkbox" data-auto>Auto release</label></div>'+
 '<div class="mx-lim-delivery"><span class="mx-lim-cap">DELIVERY TARGET · ADVISORY</span><select data-delivery aria-label="Delivery target"></select><span data-target>—</span><div class="mx-lim-custom" hidden><input type="number" min="-36" max="-6" step=".1" data-lufs aria-label="Target LUFS"><input type="number" min="-6" max="0" step=".1" data-tp aria-label="Target dBTP"></div></div></div>'+
 '<div class="mx-lim-loudness">'+[["m","M LUFS"],["s","S LUFS"],["i","I LUFS"],["lra","LRA LU"],["tp","TP dBTP"],["maxTp","MAX TP"]].map(([key,label])=>'<div class="mx-lim-reading" data-key="'+key+'">'+label+'<output>—</output></div>').join("")+'</div>'+
 '<footer class="mx-lim-foot"><span data-analysis>Analysis unavailable</span><span data-maxgr>MAX GR —</span><span><button data-reset>Reset</button> <label class="mx-lim-check"><input type="checkbox" data-pin>Pin analysis</label></span></footer>';
// The main operating surface is threshold / ceiling, history, GR and output.
const deck=panel.querySelector(".mx-lim-deck"),lcd=panel.querySelector(".mx-lim-lcd");
const workspace=doc.createElement("div");workspace.className="mx-lim-workspace";
const primary=doc.createElement("div");primary.className="mx-lim-primary";
primary.append(deck.querySelector('[data-knob="gainDb"]'),deck.querySelector('[data-knob="ceilingDb"]'));
const drive=doc.createElement("span");drive.className="mx-lim-drive";drive.title="Native drive = ceiling minus effective input threshold. Changing ceiling retains drive; threshold follows.";drive.textContent="Drive —";primary.append(drive);
lcd.before(workspace);workspace.append(primary,lcd);
const deliveryBox=deck.querySelector(".mx-lim-delivery");
const advanced=doc.createElement("details");advanced.className="mx-lim-advanced";
advanced.innerHTML='<summary>Metering & options</summary><div class="mx-lim-options"></div>';
const options=advanced.querySelector(".mx-lim-options");
options.append(deliveryBox);
const lock=doc.createElement("label");lock.className="mx-lim-check";
lock.innerHTML='<input type="checkbox" data-lock>Lock gain &amp; ceiling on preset recall';options.append(lock);
const loud=panel.querySelector(".mx-lim-loudness");
const secondary=doc.createElement("div");secondary.className="mx-lim-loudness mx-lim-secondary";
for(const key of ["m","s","lra","maxTp"])secondary.append(loud.querySelector('[data-key="'+key+'"]'));
options.append(secondary);
const foot=panel.querySelector(".mx-lim-foot");
const pin=foot.querySelector("[data-pin]").closest("label");options.append(pin);
const analysis=foot.querySelector("[data-analysis]");options.append(analysis);
foot.before(advanced);
const reset=foot.querySelector("[data-reset]");reset.textContent="Reset meters";
const mainReadout=doc.createElement("div");mainReadout.className="mx-lim-main-readout";
mainReadout.append(loud,foot.querySelector("[data-maxgr]"),reset);
deck.append(mainReadout);
foot.remove();
doc.body.append(panel);
// Inline-FX owner centers only on first open. A taller disclosure can
// otherwise grow below the WebView viewport, making visible controls unclickable.
advanced.addEventListener("toggle",()=>{
 if(!advanced.open||panel.hidden)return;
 requestAnimationFrame(()=>{
  if(panel.hidden||!advanced.open)return;
  const rect=panel.getBoundingClientRect();
  if(rect.bottom>innerHeight-4||rect.top<0)
   window.__ARMIX_NATIVE_INLINE_FX_CLIP__?.center(panel);
 });
});
const $=q=>panel.querySelector(q),canvas=$("canvas"),ctx=canvas.getContext("2d"),presetSelect=$("[data-preset]"),power=$(".armix-builtin-fx-power"),status=$(".mx-lim-status");
const controls=knobs.map(([key,label,min,max,step])=>{
 const host=$('[data-knob="'+key+'"]');return {key,min,max,step,host,dial:host.querySelector(".mx-lim-dial"),input:host.querySelector("input")};
});
const controlValue=(k,s)=>s?(k.key==="gainDb"?s.ceilingDb-s.gainDb:s[k.key]):undefined;
function updateBounds(k,s){
 if(k.key!=="gainDb"||!s)return;
 k.min=Number((s.ceilingDb-18).toFixed(1));k.max=Number((s.ceilingDb+12).toFixed(1));
 k.input.min=String(k.min);k.input.max=String(k.max);
 k.dial.setAttribute("aria-valuemin",String(k.min));k.dial.setAttribute("aria-valuemax",String(k.max));
}
const meters=["GR","OUT"].map(name=>{const root=$('[data-meter="'+name+'"]');return {name,fill:root.querySelector(".meter-fill"),value:root.querySelector("output")};});
let current=null,token="",timer=0,observer=null,hiddenObserver=null,raf=0,geometry=null,read=null,seq=0,
 accepted=null,draft=null,delivery=null,meta=null,selected=-1,pending=null,delayed=null,lease=null,lastMeterAt=0,lastMeterGen="",lastAnalysis=null,maxGr=0,latest=null,pinned=false,dirty=false,lastSnapshotAt=0;
const history=new Array(400);let head=0,count=0,elapsed=0;
function notice(s){status.textContent=s;}
function context(){
 if(!current)return null;
 const n=window.__ARMIX_NATIVE_M2__,v=n?.fxEditorState?.(),id=n?.nativeIdFor?.(current.track);
 const row=v?.graph?.channels?.find(c=>c.id===id),insert=row?.inserts?.[current.slot];
 if(!(v?.admitted||v?.logical)||v.retained||insert?.catalogId!==ID||insert.id!==current.instanceId)return null;
 return {channelId:id,deviceEpoch:v.logical?"0":v.device.epoch,graphRevision:v.graph.revision,instanceId:insert.id,slot:current.slot,...(v.logical?{workspaceToken:v.workspaceToken}:{})};
}
const sameIdentity=(a,b)=>a&&b&&["channelId","deviceEpoch","graphRevision","instanceId","slot"].every(k=>a[k]===b[k])&&(a.workspaceToken??"")===(b.workspaceToken??"");
function emit(action,c,id,extra={}){
 backend.emitEvent("arMixAction",{...c,action,requestId:id,editorToken:token,...extra});
}
// The offline no-poll optimization is scoped to the exact accepted lease.
function syncLease(){
 const c=context();if(!c)return null;
 if(lease&&!sameIdentity(lease,c)){
  // Never replay commands or show cached readback across an authority/revision boundary.
  read=pending=delayed=null;accepted=draft=delivery=meta=null;selected=-1;pinned=false;
  lastAnalysis=null;lastSnapshotAt=0;dirty=true;clearHistory();
  presetSelect.replaceChildren(new Option("Custom","CUSTOM"));
  $("[data-delivery]").replaceChildren();$("[data-target]").textContent="—";
  presetBar?.reset();notice("Mixer changed · reading native state…");
  paintControls();paintAnalysis(null);paintMeters();
 }
 lease=c;return c;
}
function request(){
 const c=syncLease();if(!c||read||!current)return;
 if(c.deviceEpoch==="0"&&accepted&&!pending&&!dirty)return;
 const id="lim-r-"+Date.now()+"-"+(++seq);read={id,c,at:performance.now()};
 dirty=false;emit("nativeLimiterSnapshot",c,id,{metadata:!meta});
}
function clearHistory(){head=count=0;elapsed=0;latest=null;lastMeterAt=0;lastMeterGen="";maxGr=0;requestPaint();}
function addHistory(row,rate){
 if(!Number.isFinite(row.frames)||row.frames<=0||!Number.isFinite(rate)||rate<=0||!Number.isFinite(row.gr))return;
 if(lastMeterGen&&row.generation!==lastMeterGen)clearHistory();
 else if(lastMeterAt&&performance.now()-lastMeterAt>300){head=count=0;elapsed=0;} // never join pre-gap and post-gap history
 lastMeterGen=row.generation;
 const dt=row.frames/rate;elapsed+=dt;
 latest={...row,end:elapsed,dt};
 history[head]=latest;head=(head+1)%history.length;count=Math.min(history.length,count+1);
 maxGr=Math.max(maxGr,row.gr);lastMeterAt=performance.now();
}
function requestPaint(){if(!raf&&!panel.hidden&&!doc.hidden)raf=requestAnimationFrame(draw);}
function resize(){
 const w=canvas.clientWidth,h=canvas.clientHeight,dpr=Math.min(2,devicePixelRatio||1);
 if(w<1||h<1)return;
 if(!geometry||w!==geometry.w||h!==geometry.h||dpr!==geometry.dpr){
  canvas.width=Math.ceil(w*dpr);canvas.height=Math.ceil(h*dpr);geometry={w,h,dpr};
 }
 requestPaint();
}
function draw(){
 raf=0;if(!geometry||panel.hidden)return;
 const {w,h,dpr}=geometry;ctx.setTransform(dpr,0,0,dpr,0,0);ctx.clearRect(0,0,w,h);
 const x0=4,x1=w-30,span=Math.max(1,x1-x0),grTop=16,grBottom=Math.round(h*.39),base=grBottom+19,bottom=h-18;
 if(x1<x0||bottom<=base)return;
 const py=v=>bottom-(clamp(v,-60,18)+60)/78*(bottom-base);
 const gy=v=>grTop+clamp(v,0,24)/24*(grBottom-grTop);
 ctx.font="10px Inter, Segoe UI, sans-serif";ctx.lineWidth=1;ctx.fillStyle="#a5b8bf";ctx.strokeStyle="#223941";
 for(const d of [0,6,12,18,24]){const y=gy(d);ctx.beginPath();ctx.moveTo(x0,y+.5);ctx.lineTo(x1,y+.5);ctx.stroke();ctx.fillText(String(d),x1+5,y+3);}
 for(const d of [12,0,-12,-24,-48,-60]){const y=py(d);ctx.beginPath();ctx.moveTo(x0,y+.5);ctx.lineTo(x1,y+.5);ctx.stroke();ctx.fillText(String(d),x1+5,y+3);}
 for(let t=0;t<=8;t+=2){const x=x1-t/8*span;ctx.strokeStyle="#1b333d";ctx.beginPath();ctx.moveTo(x+.5,grTop);ctx.lineTo(x+.5,bottom);ctx.stroke();ctx.fillText(t===0?"now":("-"+t+"s"),Math.min(x,x1-19),h-3);}
 if(accepted){ctx.strokeStyle="#dfc18b";ctx.setLineDash([3,3]);const y=py(accepted.ceilingDb);ctx.beginPath();ctx.moveTo(x0,y);ctx.lineTo(x1,y);ctx.stroke();ctx.setLineDash([]);}
 // Native callback-duration bins; never interpolate or invent PCM.
 for(let j=0;j<count;j++){
  const m=history[(head-count+j+history.length)%history.length],a=x1-(elapsed-m.end+m.dt)/8*span,z=x1-(elapsed-m.end)/8*span;
  if(z<x0)continue;const x=Math.max(x0,a),bw=Math.max(1,z-x);
  if(Number.isFinite(m.driven)){ctx.fillStyle="#9eaeb4";const y=py(m.driven);ctx.fillRect(x,y,bw,bottom-y);}
  if(Number.isFinite(m.output)){ctx.fillStyle="#297e76";const y=py(m.output);ctx.fillRect(x,y,bw,bottom-y);}
  if(m.gr>0){ctx.fillStyle="#bd714b90";ctx.fillRect(x,grTop,bw,gy(m.gr)-grTop);ctx.fillStyle="#f0ab76";ctx.fillRect(x,gy(m.gr),bw,1.5);}
 }
 if(latest&&latest.gr>0){ctx.fillStyle="#f0ad75";ctx.fillText("−"+fmt(latest.gr)+" dB",Math.max(x0,x1-60),10);}
}
function paintMeters(){
 const live=latest&&performance.now()-lastMeterAt<300&&power.dataset.fxState==="on";
 $("[data-history]").textContent=live?"8 s":latest?"8 s · paused":"8 s · waiting";
 const values=live?[latest.gr,latest.output]:[null,null];
 meters.forEach((m,i)=>{
  const db=values[i],value=Number.isFinite(db)?db:null;
  const display=m.name==="GR"?(value===null?-60:-60+clamp(value,0,24)*2.5):(value===null?-60:value);
  scope.displayMeterDbfs(m.fill,display,performance.now(),token+":"+m.name);
  m.value.textContent=live&&value===null&&m.name!=="GR"?"−∞":fmt(value);
 });
 $("[data-maxgr]").textContent="MAX GR "+(lastMeterGen?fmt(maxGr)+" dB":"—");
}
function paintPower(){
 const c=context(),v=window.__ARMIX_NATIVE_M2__?.fxEditorState?.();
 const row=v?.graph?.channels?.find(x=>x.id===c?.channelId),insert=row?.inserts?.[c?.slot];
 const state=!insert||typeof insert.bypassed!=="boolean"||typeof row.fxRackBypassed!=="boolean"?"unknown":row.fxRackBypassed||v.raw?.globalFxBypassed?"rack-off":insert.bypassed?"off":"on";
 power.dataset.fxState=state;power.disabled=state==="unknown"||state==="rack-off";
 power.setAttribute("aria-pressed",String(state==="on"));
}
function paintControls(){
 const usable=!!accepted&&!!context(),busy=!!pending;
 controls.forEach(k=>{
  updateBounds(k,draft);const v=controlValue(k,draft);const off=!usable||(busy&&!pending.continuous)||(k.key==="releaseMs"&&draft?.autoRelease);
  k.input.disabled=off;k.dial.setAttribute("aria-disabled",String(off));
  if(k.key==="releaseMs"){k.input.hidden=!!draft?.autoRelease;k.host.querySelector(".mx-lim-auto-value").hidden=!draft?.autoRelease;k.host.querySelector(".mx-lim-unit").textContent=draft?.autoRelease?"PROGRAM":"ms";}
  if(Number.isFinite(v)){
   if(doc.activeElement!==k.input)k.input.value=String(Number(v.toFixed(k.key==="releaseMs"?0:1)));
   k.dial.setAttribute("aria-valuenow",String(v));
   k.dial.style.setProperty("--angle",(-135+(v-k.min)/(k.max-k.min)*270)+"deg");
   k.dial.title=k.key==="releaseMs"&&draft?.autoRelease?"Auto release · stored manual "+v+" ms":(k.key==="gainDb"?"Effective input threshold":k.key)+" "+fmt(v);
  }else k.input.value="";
 });
 drive.textContent=accepted?"Drive "+(accepted.gainDb>0?"+":"")+fmt(accepted.gainDb)+" dB":"Drive —";
 for(const el of panel.querySelectorAll("[data-style],[data-auto],[data-lock],[data-delivery],[data-lufs],[data-tp]"))el.disabled=!usable||busy;
 for(const btn of panel.querySelectorAll("[data-style]"))btn.setAttribute("aria-pressed",String(Number(btn.dataset.style)===draft?.style));
 $("[data-auto]").checked=!!draft?.autoRelease;
 $("[data-lock]").checked=!!delivery?.outputLock;
 presetSelect.disabled=!usable||busy||!meta;
 if(!presetSelect.value.startsWith("user:"))presetSelect.value=selected>=0?"f:"+selected:"CUSTOM";
 if(delivery){$("[data-delivery]").value=String(delivery.profile);$(".mx-lim-custom").hidden=delivery.profile!==5;
  if(doc.activeElement!==$("[data-lufs]"))$("[data-lufs]").value=String(delivery.customLufs);
  if(doc.activeElement!==$("[data-tp]"))$("[data-tp]").value=String(delivery.customDbtp);
  const t=delivery.profile===5?{lufs:delivery.customLufs,dbtp:delivery.customDbtp}:meta?.targets?.[delivery.profile];
  $("[data-target]").textContent=t?fmt(t.lufs)+" LUFS / "+fmt(t.dbtp)+" dBTP":"—";
 }
 const live=usable&&context()?.deviceEpoch!=="0";
 $("[data-pin]").disabled=!live||busy;$("[data-reset]").disabled=!live||busy;
 $("[data-pin]").checked=pinned;paintPower();requestPaint();
}
function paintAnalysis(a){
 lastAnalysis=a||null;
 const available=a&&["measured","warming","gap"].includes(a.state)&&power.dataset.fxState==="on";
 for(const node of panel.querySelectorAll(".mx-lim-reading")){
  const key=node.dataset.key,valid=available&&a[key+"Valid"]===true;
  node.querySelector("output").textContent=valid?(a[key]===null?"−∞":fmt(a[key])):"—";
 }
 $("[data-analysis]").textContent=!a?"Offline · no audio measurement":available?
  a.state+" · "+fmt(a.seconds,0)+" s · segment "+a.segment+(a.gaps!=="0"?" · gaps "+a.gaps:""):"Analysis "+a.state;
}
function send(op,extra={},expected=null,continuous=false){
 const c=syncLease();if(!c||!accepted)return null;
 if(pending){if(continuous&&pending.continuous)delayed=eq(expected,pending.expected)?null:{op,extra,expected,continuous};return null;}
 if(op==="settings"&&eq(extra.settings,accepted)&&!extra.recall)return null;
 const id="lim-w-"+Date.now()+"-"+(++seq);
 pending={id,c,op,extra,expected,continuous,ack:false,at:performance.now()};
 emit("nativeLimiterCommand",c,id,{operation:op,...extra,continuous});
 notice("Applying…");paintControls();return id;
}
function applySettings(s,continuous=false,recall=false){
 if(!valid(s))return null;draft={...s};paintControls();
 return send("settings",{settings:s,recall},s,continuous);
}
function locked(s){return delivery?.outputLock&&accepted?{...s,gainDb:accepted.gainDb,ceilingDb:accepted.ceilingDb}:s;}
const presetBar=window.ArSonMixBuiltinFxPresetBar?.create({
 host:panel,select:presetSelect,label:"Limiter",catalogId:ID,context,
 stable:()=>!!accepted&&!pending&&!delayed,readAccepted:()=>accepted?{...accepted}:{},
 validate:valid,sameSettings:eq,recallSettings:locked,factoryValue:()=>selected>=0?"f:"+selected:"CUSTOM",
 notice,apply:s=>applySettings(locked(s),false,true)
});
function edit(k,v,continuous){
 if(!draft||k.input.disabled||!Number.isFinite(v))return;
 if(pending?.continuous)continuous=true;
 v=clamp(Math.round(v/k.step)*k.step,k.min,k.max);v=Number(v.toFixed(2));
 applySettings(k.key==="gainDb"?{...draft,gainDb:Number(clamp(draft.ceilingDb-v,-12,18).toFixed(2))}:{...draft,[k.key]:v},continuous);
}
for(const k of controls){
 let drag=null;
 k.dial.addEventListener("pointerdown",e=>{
  if(e.button!==0||k.input.disabled||!draft)return;
  drag={id:e.pointerId,y:e.clientY,v:controlValue(k,draft)};k.dial.setPointerCapture(e.pointerId);e.preventDefault();k.dial.focus();
 });
 k.dial.addEventListener("pointermove",e=>{if(drag?.id!==e.pointerId)return;edit(k,drag.v+(drag.y-e.clientY)*(k.max-k.min)/(e.shiftKey?1200:180),true);});
 k.dial.addEventListener("pointerup",e=>{if(drag?.id===e.pointerId){drag=null;try{k.dial.releasePointerCapture(e.pointerId);}catch{}}});
 k.dial.addEventListener("pointercancel",()=>{drag=null;});
 k.dial.addEventListener("keydown",e=>{
  if(k.input.disabled||!draft||!["ArrowUp","ArrowRight","ArrowDown","ArrowLeft","Home","End"].includes(e.key))return;
  e.preventDefault();e.stopPropagation();edit(k,e.key==="Home"?k.min:e.key==="End"?k.max:controlValue(k,draft)+(["ArrowUp","ArrowRight"].includes(e.key)?1:-1)*k.step*(e.shiftKey?1:3),true);
 });
 k.dial.addEventListener("dblclick",()=>{if(meta?.presets?.[0])edit(k,k.key==="gainDb"&&draft?draft.ceilingDb-meta.presets[0].settings.gainDb:meta.presets[0].settings[k.key],false);});
 window.ArMixFxGesture?.bindRange(k.input,{target:k.dial,get:()=>controlValue(k,draft),enabled:()=>!k.input.disabled,onChange:v=>edit(k,v,true)});
 k.input.addEventListener("change",()=>edit(k,Number(k.input.value),false));
 k.input.addEventListener("keydown",e=>{if(e.key==="Enter")k.input.blur();});
}
presetSelect.addEventListener("change",()=>{
 const value=presetSelect.value;if(presetBar?.selectUser(value))return;
 if(value.startsWith("f:")&&meta){
  const i=Number(value.slice(2)),s=meta.presets[i]?.settings;
  if(s){const id=send("preset",{preset:i},locked(s));if(id)presetBar?.factoryIntent(id);}
 }
 presetBar?.restoreSelection();
});
for(const btn of panel.querySelectorAll("[data-style]"))btn.addEventListener("click",()=>draft&&applySettings({...draft,style:Number(btn.dataset.style)}));
$("[data-auto]").addEventListener("change",e=>draft&&applySettings({...draft,autoRelease:e.target.checked}));
function changeDelivery(changes){if(delivery)send("delivery",{delivery:{...delivery,...changes}},{...delivery,...changes});}
$("[data-lock]").addEventListener("change",e=>changeDelivery({outputLock:e.target.checked}));
$("[data-delivery]").addEventListener("change",e=>changeDelivery({profile:Number(e.target.value)}));
$("[data-lufs]").addEventListener("change",e=>changeDelivery({customLufs:Number(e.target.value)}));
$("[data-tp]").addEventListener("change",e=>changeDelivery({customDbtp:Number(e.target.value)}));
$("[data-reset]").addEventListener("click",()=>send("reset"));
$("[data-pin]").addEventListener("change",e=>send("pin",{value:e.target.checked},e.target.checked));
power.addEventListener("click",()=>{if(context())window.__ARMIX_NATIVE_M2__?.consumeAction?.(current.track,"slotPower",{dataset:{slot:String(current.slot)}});});
function close(){
 if(!current)return;
 const c=context();if(token)emit("nativeLimiterClose",c||{},"lim-close-"+(++seq));
 clearInterval(timer);timer=0;observer?.disconnect();observer=null;hiddenObserver?.disconnect();hiddenObserver=null;
 if(raf)cancelAnimationFrame(raf);raf=0;
 for(const m of meters)scope.releaseLimiterMeter?.(m.fill,token+":"+m.name);
 current=null;token="";read=pending=delayed=lease=null;accepted=draft=delivery=meta=null;lastAnalysis=null;
 panel.hidden=true;advanced.open=false;presetBar?.reset();clearHistory();
}
$(".armix-builtin-fx-close").addEventListener("click",close);
doc.addEventListener("visibilitychange",()=>{if(doc.hidden)close();});
doc.addEventListener("keydown",e=>{if(e.key==="Escape"&&!panel.hidden&&!e.target.closest?.(".mx-fxp-form")&&panel.contains(doc.activeElement))close();});
function tick(){
 if(!current||panel.hidden){close();return;}
 if(!syncLease()){notice("FX changed · reopen");close();return;}
 if(read&&performance.now()-read.at>1200){read=null;dirty=true;notice("Native readback delayed");}
 if(pending&&performance.now()-pending.at>3500){
  presetBar?.rejectRecall(pending.id,"Native readback timeout");pending=delayed=null;dirty=true;notice("Readback timeout · checking accepted state");
 }
 presetBar?.tick();paintPower();paintMeters();if(lastAnalysis&&performance.now()-lastSnapshotAt>500)paintAnalysis({...lastAnalysis,state:"stale"});request();
}
backend.addEventListener("arMixBuiltinLimiterAck",reply=>{
 if(!pending||reply?.requestId!==pending.id||reply.editorToken!==token||!sameIdentity(pending.c,reply)||!sameIdentity(context(),reply))return;
 if(reply.status!=="APPLIED"&&reply.status!=="QUEUED"){
  presetBar?.rejectRecall(pending.id,reply.errorCode||"Rejected");pending=delayed=null;draft=accepted?{...accepted}:null;
  notice(reply.errorCode||"Limiter edit rejected");paintControls();
 }else pending.ack=true;
 dirty=true;request();
});
backend.addEventListener("arMixBuiltinLimiterSnapshot",reply=>{
 if(!current||!read||reply?.requestId!==read.id||reply.editorToken!==token||!sameIdentity(read.c,reply))return;
 read=null;
 if(reply.status!=="ACCEPTED"||!valid(reply.settings)||reply.addedLatencySamples!==0){dirty=true;notice(reply.errorCode||"Native state unavailable");return;}
 if(!sameIdentity(context(),reply)){dirty=true;return;}
 lastSnapshotAt=performance.now();
 if(reply.metadata&&!meta){
  meta=reply.metadata;
  presetSelect.replaceChildren(new Option("Custom","CUSTOM"),...meta.presets.map((p,i)=>new Option(p.name,"f:"+i)));
  $("[data-delivery]").replaceChildren(...meta.targets.map((p,i)=>new Option(p.name,String(i))));
 }
 const changed=!eq(accepted,reply.settings)||selected!==reply.preset||JSON.stringify(delivery)!==JSON.stringify(reply.delivery)||pinned!==reply.pinned;
 accepted={...reply.settings};delivery=reply.delivery;selected=reply.preset;pinned=reply.pinned;
 for(const row of reply.meter||[])addHistory(row,reply.sampleRate);
 paintPower();paintAnalysis(reply.analysis);paintMeters();requestPaint();
 let applied="";
 if(pending?.ack&&!reply.pending){
  const p=pending;
  const ok=p.op==="settings"||p.op==="preset"?eq(accepted,p.expected):
   p.op==="delivery"?Object.keys(p.expected).every(k=>delivery[k]===p.expected[k]||Math.abs(delivery[k]-p.expected[k])<.0001):
   p.op==="pin"?pinned===p.expected:true;
  pending=null;
  if(ok){applied=p.id;notice("Ready");if(p.op==="reset")clearHistory();}
  else{delayed=null;presetBar?.rejectRecall(p.id,"Readback mismatch");notice("Accepted state differs · review");}
  const next=delayed;delayed=null;draft={...accepted};
  if(next&&ok){draft={...next.expected};send(next.op,next.extra,next.expected,next.continuous);}
  paintControls();
 }else if(!pending){draft={...accepted};if(changed)notice("Ready");}
 if(changed||applied){presetBar?.onAccepted(accepted,applied);paintControls();}
});
window.ArSonMixNativeLimiter=Object.freeze({
 id:ID,
 open(track,slot){
  close();const n=window.__ARMIX_NATIVE_M2__,v=n?.fxEditorState?.(),id=n?.nativeIdFor?.(track);
  const insert=v?.graph?.channels?.find(c=>c.id===id)?.inserts?.[slot];
  if(insert?.catalogId!==ID||!insert.id||!(v.admitted||v.logical))return false;
  current={track,slot,instanceId:insert.id};token="lim-"+crypto.randomUUID();dirty=true;selected=-1;pinned=false;
  panel.dataset.fxTrackId=String(track.id);panel.dataset.fxSlot=String(slot);
  $(".mx-lim-channel").textContent=track.name||"Insert";panel.hidden=false;notice("Reading native state…");paintControls();paintAnalysis(null);
  observer=new ResizeObserver(resize);observer.observe(canvas);resize();
  hiddenObserver=new MutationObserver(()=>{if(panel.hidden)close();});hiddenObserver.observe(panel,{attributes:true,attributeFilter:["hidden"]});
  timer=setInterval(tick,40);request();return true;
 },
 close
});
})();
