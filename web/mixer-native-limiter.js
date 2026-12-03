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
style.textContent=`
@font-face{font-family:'Armix Limiter Inter';src:url('assets/limiter-InterVariable.woff2') format('woff2');font-weight:100 900;font-style:normal;font-display:swap}
@font-face{font-family:'Armix Limiter Doto';src:url('assets/limiter-DotoVariable.woff2') format('woff2');font-weight:100 900;font-style:normal;font-display:swap}
#mxNativeLimiter{--dial-size:78px;--lim-ui:'Armix Limiter Inter',Inter,'Segoe UI',sans-serif;--lim-digital:'Armix Limiter Doto',var(--lim-ui);--lim-dark-metal:linear-gradient(110deg,#080c0fe8,#10171be6 52%,#0a1013eb),url('assets/geq31-brushed-metal.jpg') center/auto 100%;--accent:#86e3d2;--amber:#edb27c;position:fixed;left:0;top:0;z-index:9000;width:min(780px,calc(100vw - 18px));max-height:calc(100vh - 12px);overflow:auto;box-sizing:border-box;color:#d8e0e2;font:700 11px/1.3 var(--lim-ui);border:1px solid #515b60;border-bottom-color:#080c0e;border-radius:6px;background:linear-gradient(112deg,#293135b8,#10171be8 49%,#20292dd9),url('assets/geq31-brushed-metal.jpg') center/auto 100%;box-shadow:0 12px 32px #0009,inset 0 1px #ffffff24,inset 0 -1px #000;isolation:isolate}
#mxNativeLimiter[hidden],#mxNativeLimiter [hidden]{display:none!important}
#mxNativeLimiter *{box-sizing:border-box}
#mxNativeLimiter .mx-lim-head{min-height:38px;display:flex;align-items:center;gap:7px;padding:3px 9px;border:0;background:var(--lim-dark-metal);box-shadow:0 2px 3px #0005;touch-action:none}
#mxNativeLimiter .mx-lim-brand{font-size:14px;font-weight:700;letter-spacing:.09em;color:#eff4f4;flex:none}
#mxNativeLimiter .mx-lim-channel{max-width:80px;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:#a3b2b8}
#mxNativeLimiter .mx-lim-meta{font-size:9px;color:#8e9fa6;white-space:nowrap}
#mxNativeLimiter .mx-lim-tools{display:flex;align-items:center;gap:4px;flex:1 1 auto;min-width:0;margin-left:11px}
#mxNativeLimiter button:not(.armix-builtin-fx-power):not(.armix-builtin-fx-close),#mxNativeLimiter select,#mxNativeLimiter input[type=number]{font:700 11px/1.2 var(--lim-ui);color:#dbe5e7;background:linear-gradient(#344045,#1b2429);border:1px solid #445359;border-bottom-color:#111a1e;border-radius:3px;min-height:23px;padding:3px 7px;box-shadow:inset 0 1px #ffffff12,0 1px 1px #0006}
#mxNativeLimiter select{max-width:144px;min-width:0}#mxNativeLimiter option{background:#182125;color:#e2e8e7}
#mxNativeLimiter .mx-lim-tools [data-preset],#mxNativeLimiter .mx-lim-tools button.mx-fxp-button:not(.armix-builtin-fx-power):not(.armix-builtin-fx-close){background:#222b30!important;background-image:none!important;box-shadow:none!important;border:1px solid #36454c!important;border-radius:3px!important;text-shadow:none!important;font:700 11px/1.2 var(--lim-ui)!important;min-height:23px;white-space:nowrap}
#mxNativeLimiter .mx-lim-tools [data-preset]:not(:disabled):hover,#mxNativeLimiter .mx-lim-tools button.mx-fxp-button:not(:disabled):hover{background:#2d3a40!important;border-color:#52656c!important}
#mxNativeLimiter button:disabled,#mxNativeLimiter input:disabled,#mxNativeLimiter select:disabled{opacity:.46;cursor:default}
#mxNativeLimiter button:not(:disabled){cursor:pointer}
#mxNativeLimiter :focus-visible{outline:1px solid #8de8d7;outline-offset:2px}
#mxNativeLimiter .mx-lim-status{margin-left:auto;color:#acbec4;font-size:10px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;min-width:0;max-width:48%;line-height:20px}
#mxNativeLimiter .mx-lim-lcd{position:relative;display:flex;flex-direction:column;min-width:0;gap:3px;padding:8px;background:linear-gradient(125deg,#14232b,#071117 52%,#0a151b);border:1px solid #111d22;border-radius:4px;box-shadow:inset 0 2px 5px #000c,inset 0 0 0 2px #091317;overflow:hidden}
#mxNativeLimiter .mx-lim-graph{min-width:0;display:flex;flex-direction:column;gap:3px}
#mxNativeLimiter .mx-lim-legend{font-family:var(--lim-digital);font-weight:900;height:16px;display:flex;align-items:center;gap:12px;font-size:10px;white-space:nowrap;color:#b3c4cc}
#mxNativeLimiter .mx-lim-legend span::before{content:'';display:inline-block;width:9px;height:2px;margin-right:5px;vertical-align:middle;background:currentColor}
#mxNativeLimiter .mx-lim-legend span:nth-child(2){color:#8de1cf}#mxNativeLimiter .mx-lim-legend span:nth-child(3){color:var(--amber)}
#mxNativeLimiter canvas{display:block;width:100%;height:194px;min-width:0;background:#071117;border:0;image-rendering:auto}
#mxNativeLimiter .mx-lim-lcdfoot{font-family:var(--lim-digital);font-weight:900;display:flex;justify-content:space-between;gap:5px;color:#9fb3bc;font-size:10px;white-space:nowrap}
#mxNativeLimiter .mx-lim-measure{display:grid;grid-template-columns:76px 58px 76px;grid-template-rows:minmax(0,1fr) auto;gap:6px 4px;align-content:stretch;grid-column:2;grid-row:1/3;min-width:0;padding:12px 6px 7px;background:linear-gradient(125deg,#111f26,#071117 52%,#0a151b);border:0;border-radius:0;box-shadow:inset 0 2px 5px #000b}
#mxNativeLimiter .mx-lim-meter{display:grid;grid-template-rows:19px minmax(var(--meter-height),1fr) 20px 13px;justify-items:center;align-items:center;gap:4px;min-width:0;min-height:0;color:#b4c6cd;font:900 11px/1.2 var(--lim-digital)}
#mxNativeLimiter .mx-lim-meter .meter-box{height:100%!important;min-height:var(--meter-height)!important;margin:0!important;grid-column:auto!important;width:70px!important;min-width:70px!important;max-width:70px!important;--lim-led-width:38px;position:relative!important;display:block!important;box-sizing:border-box!important;gap:0!important;padding:0!important;overflow:hidden!important;border:0!important;border-radius:0!important;background:transparent!important;box-shadow:none!important}
#mxNativeLimiter .mx-lim-meter .meter-box .vu-scale{position:absolute!important;inset:0 0 0 calc(var(--lim-led-width) + 2px)!important;width:auto!important;min-width:0!important;max-width:none!important;height:auto!important;flex:none!important;margin:0!important;box-sizing:border-box!important}
#mxNativeLimiter .mx-lim-meter .vu-tick .mx-lim-tick-label{position:absolute!important;display:block!important;left:5px!important;right:4px!important;top:-5px!important;width:auto!important;min-width:0!important;max-width:none!important;height:10px!important;line-height:10px!important;text-align:right!important;font:900 10px/10px var(--lim-digital)!important;letter-spacing:0!important;color:#b7cbd2!important;white-space:nowrap!important;overflow:visible!important;transform:none!important}
#mxNativeLimiter .mx-lim-meter .meter-box .vu-bars{position:absolute!important;inset:0 auto 0 0!important;width:var(--lim-led-width)!important;min-width:var(--lim-led-width)!important;max-width:var(--lim-led-width)!important;height:auto!important;flex:none!important;justify-content:center!important;margin:0!important;box-sizing:border-box!important;border:0!important;border-radius:0!important;box-shadow:none!important;background:transparent!important}
#mxNativeLimiter .mx-lim-meter output{color:#d7f1ed;font:900 11px/1.2 var(--lim-digital)!important;font-family:var(--lim-digital)!important;font-variant-numeric:tabular-nums;white-space:nowrap}
#mxNativeLimiter .mx-lim-meter-read{display:flex;justify-content:center;gap:4px;white-space:nowrap}
#mxNativeLimiter .mx-lim-meter small{font-size:9px;color:#9eb4bd;white-space:nowrap}
#mxNativeLimiter .mx-lim-gr .meter-box{width:56px!important;min-width:56px!important;max-width:56px!important;--lim-led-width:24px}
#mxNativeLimiter .mx-lim-gr .meter-lane{transform:rotate(180deg);--meter-led-ramp:linear-gradient(to top,#e6b279,#ec805c 56%,#e34d40)!important}
#mxNativeLimiter .mx-lim-gr output{color:var(--amber);font-size:14px!important}
#mxNativeLimiter .mx-lim-deck{display:grid;grid-template-columns:repeat(4,minmax(0,1fr)) minmax(70px,.85fr);align-items:start;gap:4px;padding:5px 0 0}
#mxNativeLimiter .mx-lim-knob{--knob-light:var(--accent);display:grid;grid-template-rows:16px var(--dial-size) 25px;justify-items:center;align-items:center;gap:3px;min-width:0}
#mxNativeLimiter .mx-lim-knob[data-knob=thresholdDb]{--knob-light:var(--amber)}
#mxNativeLimiter .mx-lim-knob>label{font-size:10px;letter-spacing:.055em;color:#d9e4e7;font-weight:700;text-align:center;white-space:nowrap}
#mxNativeLimiter .mx-lim-knob[data-knob=gainDb]>label{color:#adf3e5}
#mxNativeLimiter .mx-lim-dial{position:relative;width:var(--dial-size);height:var(--dial-size);border-radius:50%;touch-action:none;cursor:ns-resize;isolation:isolate;background:radial-gradient(circle,#0a0f12 57%,#273136 59%,#0a1115 70%,#39464b 71%,#151c20 73%);box-shadow:0 2px 3px #0009,inset 0 1px 2px #000d,0 1px 0 #a7bdc01c;outline-offset:3px}
#mxNativeLimiter .mx-lim-dial::before{content:'';position:absolute;inset:12%;border-radius:50%;z-index:0;background:linear-gradient(155deg,#5b666a,#1b2327 34%,#070b0d 67%,#20292d);border:1px solid #11191d;box-shadow:2px 5px 5px #000d,0 2px 1px #000,inset 0 1px 1px #9ba9ad7a;pointer-events:none}
#mxNativeLimiter .mx-lim-dial::after{content:'';position:absolute;inset:16%;z-index:2;border-radius:50%;box-shadow:inset 0 1px 1px #e7f1f5a0,inset 0 -1px 2px #061013c9;pointer-events:none}
#mxNativeLimiter .mx-lim-dial img{position:absolute;inset:15%;width:70%;height:70%;object-fit:contain;z-index:1;border-radius:50%;pointer-events:none}
#mxNativeLimiter .mx-lim-pointer{position:absolute;inset:17%;z-index:3;transform:rotate(var(--angle,-135deg));pointer-events:none}
#mxNativeLimiter .mx-lim-pointer::before{content:'';position:absolute;top:0;left:calc(50% - 1.5px);width:3px;height:9px;background:linear-gradient(#f0fbfc,#cbdcde);border-radius:1px;box-shadow:0 0 1px #000,1px 1px 1px #000a}
#mxNativeLimiter .mx-lim-scale{position:absolute;inset:0;z-index:4;pointer-events:none;width:100%;height:100%}
#mxNativeLimiter .mx-lim-arc-track{stroke:#10191e}
#mxNativeLimiter .mx-lim-arc-bed{stroke:#374950}
#mxNativeLimiter .mx-lim-arc-active,#mxNativeLimiter .mx-lim-arc-core{stroke:var(--knob-light);stroke-dasharray:var(--arc,0) 100}
#mxNativeLimiter .mx-lim-arc-active{opacity:.36}
#mxNativeLimiter .mx-lim-arc-core{opacity:1}
#mxNativeLimiter .mx-lim-dial[aria-disabled=true]{cursor:default}
/* Transaction lock is behavioral, not a hardware power/availability indication. */
#mxNativeLimiter .mx-lim-knob[data-inactive=true] .mx-lim-arc-active,#mxNativeLimiter .mx-lim-knob[data-inactive=true] .mx-lim-arc-core{opacity:.13}
#mxNativeLimiter .mx-lim-knob[data-inactive=false] .mx-lim-readout input:disabled{opacity:1}
#mxNativeLimiter[data-controls-ready=true] .mx-lim-style button:disabled{opacity:1}
#mxNativeLimiter .mx-lim-readout{width:min(88px,100%);height:25px;display:flex;align-items:center;justify-content:center;gap:3px;padding:0 3px;border-radius:3px;background:linear-gradient(#080f13,#142127);border:1px solid #142129;box-shadow:inset 0 1px 3px #000b}
#mxNativeLimiter .mx-lim-readout input{flex:0 1 auto;width:4.8ch;min-width:2ch;max-width:100%;height:23px!important;min-height:23px!important;appearance:textfield;text-align:center;font:900 15px/1.2 var(--lim-digital)!important;font-variant-numeric:tabular-nums;background:transparent!important;border:0!important;color:#dff5f2!important;padding:1px 0!important;box-shadow:none!important}
@supports(field-sizing:content){#mxNativeLimiter .mx-lim-readout input{width:auto;field-sizing:content}}
#mxNativeLimiter .mx-lim-readout input::-webkit-inner-spin-button,#mxNativeLimiter .mx-lim-readout input::-webkit-outer-spin-button{appearance:none;margin:0}
#mxNativeLimiter [data-knob=gainDb] input{color:#a7f5e4!important;font-weight:900!important}
#mxNativeLimiter [data-knob=thresholdDb] input{color:#f3c393!important}
#mxNativeLimiter .mx-lim-auto-value{font:900 13px/1.2 var(--lim-digital);color:#acc8c6;text-align:center}
#mxNativeLimiter .mx-lim-unit{flex:none;color:#a4b6bd;font:900 10px/1.2 var(--lim-digital);white-space:nowrap}
#mxNativeLimiter .mx-lim-release,#mxNativeLimiter .mx-lim-delivery{display:grid;gap:6px;min-width:0}
#mxNativeLimiter .mx-lim-release{grid-template-rows:16px var(--dial-size) 25px;justify-items:center;align-items:center;gap:3px}
#mxNativeLimiter .mx-lim-cap{font-size:10px;letter-spacing:.04em;color:#b6c8ce;white-space:nowrap}
#mxNativeLimiter .mx-lim-head .armix-fx-caption-pair{display:flex!important;flex:0 0 auto!important;min-width:0!important;align-items:center;justify-content:flex-end!important;gap:10px!important;margin-left:12px!important}
#mxNativeLimiter .mx-lim-head .armix-fx-caption-pair>button{flex:none!important;margin:0!important}
#mxNativeLimiter .mx-lim-style{flex:none;display:grid;grid-template-columns:repeat(3,62px);gap:1px;padding:1px;border:1px solid #293235;border-top-color:#10171a;border-left-color:#161e21;border-radius:5px;background:#20282c;box-shadow:inset 0 1px 1px #0006}
#mxNativeLimiter .mx-lim-style button:not(.armix-builtin-fx-power):not(.armix-builtin-fx-close){position:relative;height:25px;min-height:25px;margin:0!important;padding:2px 4px;border:1px solid #151c20;border-radius:3px;background:linear-gradient(180deg,#626b6e 0%,#424a4e 9%,#353d41 66%,#30373b 100%);color:#e1e8e9;box-shadow:inset 0 1px #aab4b659,inset 0 -1px #141b1f99,0 1px 0 #0005;line-height:1.1;text-shadow:0 1px 1px #0006}
#mxNativeLimiter .mx-lim-style button:not(:disabled):hover{color:#fff}
#mxNativeLimiter .mx-lim-style button[aria-pressed=true]:not(.armix-builtin-fx-power):not(.armix-builtin-fx-close),#mxNativeLimiter .mx-lim-style button:not(:disabled):active{background:linear-gradient(#293e3c,#354a47);border-color:#172926;color:#c5f9eb;box-shadow:inset 0 1px 2px #0006,inset 0 -1px #a5c9bf55;transform:none}
#mxNativeLimiter .mx-lim-style button[aria-pressed=true]::after{content:'';position:absolute;height:2px;width:20px;bottom:2px;left:calc(50% - 10px);border-radius:1px;background:#94e9d2;box-shadow:0 0 2px #71d6bd;pointer-events:none}
#mxNativeLimiter .mx-lim-auto-switch{position:relative;width:66px;height:30px;display:block;border:1px solid #11191d;border-radius:16px;padding:2px;background:linear-gradient(#313b40,#596469);box-shadow:inset 0 1px 1px #0007,inset 0 -1px #9ca9ad44;cursor:pointer}
#mxNativeLimiter .mx-lim-auto-switch input,#mxNativeLimiter .mx-lim-auto-switch input:disabled{position:absolute;appearance:none;opacity:0!important;outline:none!important;inset:0;width:100%;height:100%;margin:0;cursor:pointer;z-index:3}
#mxNativeLimiter .mx-lim-auto-switch:focus-within{outline:none!important}
/* Keyboard-only focus is a neutral inset on the track, never a blue bezel. */
#mxNativeLimiter .mx-lim-auto-switch input:focus-visible+.mx-lim-toggle-track{box-shadow:inset 0 1px 2px #0006,inset 0 0 0 2px #c4cdce}
#mxNativeLimiter .mx-lim-toggle-track{position:relative;display:block;width:100%;height:100%;border-radius:13px;background:linear-gradient(#74383b,#8a4547);box-shadow:inset 0 1px 2px #0006,inset 0 0 0 1px #243034;pointer-events:none;overflow:hidden}
#mxNativeLimiter .mx-lim-toggle-thumb{position:absolute;top:2px;left:2px;width:20px;height:20px;border-radius:50%;background:radial-gradient(ellipse at 30% 24%,#e3e9eb 0%,#adb9bd 42%,#7f8c92 85%);border:1px solid #465359;box-shadow:inset 0 1px #e1ebee77,inset 0 -1px #26333a66,0 1px 1px #0005;pointer-events:none}
#mxNativeLimiter .mx-lim-toggle-state{position:absolute;right:6px;top:0;height:100%;display:flex;align-items:center;font-size:10px;font-weight:700;letter-spacing:.03em;color:#f4d9d7;text-shadow:0 1px #000}
#mxNativeLimiter .mx-lim-toggle-state::before{content:'OFF'}
#mxNativeLimiter .mx-lim-auto-switch input:checked+.mx-lim-toggle-track{background:linear-gradient(#276b56,#39866c)}
#mxNativeLimiter .mx-lim-auto-switch input:checked+.mx-lim-toggle-track .mx-lim-toggle-thumb{left:calc(100% - 22px)}
#mxNativeLimiter .mx-lim-auto-switch input:checked+.mx-lim-toggle-track .mx-lim-toggle-state{right:auto;left:7px;color:#e4fff4}
#mxNativeLimiter .mx-lim-auto-switch input:checked+.mx-lim-toggle-track .mx-lim-toggle-state::before{content:'ON'}
#mxNativeLimiter .mx-lim-auto-switch:has(input:disabled){cursor:default}
#mxNativeLimiter:not([data-controls-ready=true]) .mx-lim-auto-switch:has(input:disabled){opacity:.45}
#mxNativeLimiter .mx-lim-body{--meter-height:254px;display:grid;grid-template-columns:minmax(0,1fr) 234px;grid-template-rows:auto auto;gap:6px 8px;margin:8px 10px 6px;align-items:stretch}
#mxNativeLimiter .mx-lim-main-readout{grid-column:1/-1;display:grid;grid-template-columns:minmax(0,1fr);align-items:center;align-self:end;font-variant-numeric:tabular-nums;border:0;padding:0}
#mxNativeLimiter .mx-lim-graph-actions{display:flex;align-items:center;gap:7px;white-space:nowrap}
#mxNativeLimiter .mx-lim-lcdfoot{align-items:center}
#mxNativeLimiter .mx-lim-lcdfoot [data-reset]{min-height:19px!important;padding:2px 6px!important;font:900 10px/1.2 var(--lim-digital)!important}
#mxNativeLimiter .mx-lim-loudness{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:2px;background:#0a151a;border:0;border-radius:0;overflow:hidden}
#mxNativeLimiter .mx-lim-main-readout .mx-lim-loudness{grid-column:1/-1}
#mxNativeLimiter .mx-lim-reading{font-family:var(--lim-digital);font-weight:900;padding:5px 1px 3px;text-align:center;color:#b0c3cb;font-size:9px;white-space:nowrap}
#mxNativeLimiter .mx-lim-reading output{display:block;color:#dbf0ed;font:900 16px/1.25 var(--lim-digital)!important;font-family:var(--lim-digital)!important;font-variant-numeric:tabular-nums}
#mxNativeLimiter .mx-lim-reading[data-key=s] output,#mxNativeLimiter .mx-lim-reading[data-key=i] output{color:#9deada}
#mxNativeLimiter [data-maxgr]{font-size:10px;color:var(--amber);white-space:nowrap}
#mxNativeLimiter .mx-lim-main-readout [data-reset]{min-height:20px!important;padding:2px 6px!important;font-size:10px!important}
#mxNativeLimiter .mx-lim-advanced{flex:1;min-width:0;margin:0;border:0}
#mxNativeLimiter .mx-lim-statusbar{display:flex;align-items:flex-start;gap:9px;padding:3px 10px;background:var(--lim-dark-metal);box-shadow:none;border:0!important}
#mxNativeLimiter .mx-lim-statusbar .mx-lim-meta{line-height:20px;flex:none}
#mxNativeLimiter .mx-lim-advanced summary{font-size:10px;color:#b0c2c9;padding:4px 0;cursor:pointer}
#mxNativeLimiter .mx-lim-options{display:grid;grid-template-columns:minmax(130px,1fr) minmax(0,1.5fr);gap:6px;padding:3px 0;color:#b4c2c3}
#mxNativeLimiter .mx-lim-options .mx-lim-secondary{grid-column:1/-1;grid-template-columns:repeat(3,minmax(0,1fr))}
#mxNativeLimiter .mx-lim-delivery select{max-width:100%}
#mxNativeLimiter label.mx-lim-check{display:inline-flex;align-items:center;gap:4px;white-space:nowrap;color:#b9c8cc}
#mxNativeLimiter input[type=checkbox]{accent-color:#62bdac;margin:0}
#mxNativeLimiter .mx-lim-custom{display:flex;gap:4px;align-items:center}#mxNativeLimiter .mx-lim-custom input{width:56px}
#mxNativeLimiter :is(.mx-lim-legend,.mx-lim-lcdfoot,.mx-lim-meter,.mx-lim-reading,.mx-lim-readout),#mxNativeLimiter :is(.mx-lim-legend,.mx-lim-lcdfoot,.mx-lim-meter,.mx-lim-reading,.mx-lim-readout) :is(span,small,output,input,button){font-family:var(--lim-digital)!important;font-weight:900!important}
#mxNativeLimiter .mx-lim-meter .meter-box .vu-tick .mx-lim-tick-label{font-family:var(--lim-digital)!important;font-weight:900!important}
@media(max-width:730px){#mxNativeLimiter{--dial-size:66px}#mxNativeLimiter .mx-lim-head{gap:5px;padding:3px 6px;flex-wrap:wrap}#mxNativeLimiter .mx-lim-meta{display:none}#mxNativeLimiter .mx-lim-tools{margin-left:0}#mxNativeLimiter .mx-lim-tools select{max-width:130px}#mxNativeLimiter .mx-lim-style{order:0;margin-left:4px}#mxNativeLimiter .mx-lim-head .armix-fx-caption-pair{margin-left:0!important;gap:8px!important}#mxNativeLimiter .mx-lim-body{margin:6px;gap:5px;--meter-height:242px}#mxNativeLimiter .mx-lim-deck{gap:2px}#mxNativeLimiter .mx-lim-legend{gap:6px;font-size:9px}#mxNativeLimiter .mx-lim-lcd{padding:5px}#mxNativeLimiter .mx-lim-cap{font-size:9px}}
@media(max-width:610px){#mxNativeLimiter .mx-lim-body{grid-template-columns:minmax(0,1fr);grid-template-rows:auto;--meter-height:220px}#mxNativeLimiter .mx-lim-measure{grid-column:1;grid-row:auto;grid-template-columns:repeat(3,minmax(0,1fr));grid-template-rows:auto auto}#mxNativeLimiter .mx-lim-style{order:3;margin-left:0}#mxNativeLimiter .mx-lim-tools{order:2;flex-basis:auto;flex-grow:1}#mxNativeLimiter .mx-lim-head .armix-fx-caption-pair{flex:0 0 auto!important}#mxNativeLimiter .mx-lim-channel{flex:1;max-width:none}#mxNativeLimiter .mx-lim-deck{grid-template-columns:repeat(4,minmax(0,1fr)) minmax(65px,.9fr)}}
@media(max-width:420px){#mxNativeLimiter .mx-lim-tools{flex-basis:100%}#mxNativeLimiter .mx-lim-deck{grid-template-columns:repeat(4,minmax(0,1fr))}#mxNativeLimiter .mx-lim-release{grid-column:1/-1;grid-template-columns:auto auto;grid-template-rows:auto;justify-content:end;gap:8px}#mxNativeLimiter .mx-lim-style{margin-left:0;grid-template-columns:repeat(3,56px)}}

`;
doc.head.append(style);
const meterMarkup=(name,gr=false)=>{
 const ticks=gr?[0,6,12,18,24]:[0,-6,-12,-18,-24,-36,-48,-60];
 const lanes=gr?["gr"]:name==="IN"?["inputL","inputR"]:["outputL","outputR"];
 return '<div class="mx-lim-meter'+(gr?' mx-lim-gr':'')+'" data-meter="'+name+'"><span>'+name+(gr?'':' · L/R')+'</span><div class="meter-box '+(gr?'mono':'stereo')+'"><div class="vu-bars">'+lanes.map(k=>'<div class="meter-lane" data-lane="'+k+'"><div class="meter-fill"></div><span class="meter-peak-hold"></span></div>').join("")+'</div><div class="vu-scale"><div class="vu-scale-travel">'+ticks.map(v=>'<span class="vu-tick major'+(v===0?' zero':'')+'" style="top:'+(gr?v/24*100:-v/60*100)+'%"><span class="mx-lim-tick-label">'+v+'</span></span>').join("")+'</div></div></div><div class="mx-lim-meter-read">'+lanes.map(k=>'<output data-level="'+k+'" aria-label="'+k+' level">—</output>').join("")+'</div><small>'+(gr?'dB GR':'dBFS')+'</small></div>';
};
const knobs=[["gainDb","GAIN",-12,18,.1,"dB"],["thresholdDb","THRESHOLD",-19,11,.1,"dBFS"],["ceilingDb","CEILING",-24,0,.1,"dBFS"],["releaseMs","RELEASE",20,1000,1,"ms"]];
const engrave=()=>'<svg class="mx-lim-scale" viewBox="0 0 100 100" aria-hidden="true"><path class="mx-lim-arc-track" d="M17.47 82.53 A46 46 0 1 1 82.53 82.53" fill="none" stroke-width="7" stroke-linecap="round"/><path class="mx-lim-arc-bed" d="M17.47 82.53 A46 46 0 1 1 82.53 82.53" fill="none" stroke-width="3.4" stroke-linecap="round"/><path class="mx-lim-arc-active" d="M17.47 82.53 A46 46 0 1 1 82.53 82.53" pathLength="100" fill="none" stroke-width="5.5" stroke-linecap="butt"/><path class="mx-lim-arc-core" d="M17.47 82.53 A46 46 0 1 1 82.53 82.53" pathLength="100" fill="none" stroke-width="2.5" stroke-linecap="butt"/></svg>';
panel.innerHTML='<header class="mx-lim-head"><span class="mx-lim-brand">LIMITER</span><span class="mx-lim-channel"></span><span class="mx-lim-meta" aria-description="0 added audio samples">0 SAMPLES</span><span class="armix-fx-caption-pair"><button class="armix-builtin-fx-power" data-fx-state="unknown" aria-label="Limiter power">⏻</button><button class="armix-builtin-fx-close" aria-label="Close Limiter">×</button></span></header>'+
 '<div class="mx-lim-tools"><select data-preset aria-label="Limiter preset"><option value="CUSTOM">Custom</option></select><span class="mx-lim-status" role="status">Reading native state…</span></div>'+
 '<div class="mx-lim-lcd"><div class="mx-lim-graph"><div class="mx-lim-legend"><span>DRIVEN</span><span>LIMITED</span><span aria-description="Gain reduction history: smoothed between measured interval extrema; 0–12+ dB. Linked stereo meter: 0–24 dB.">GAIN REDUCTION</span></div><canvas aria-label="Native peak envelope and gain reduction history"></canvas><div class="mx-lim-lcdfoot"><span>PEAK / GR</span><span data-history>3 s</span></div></div>'+meterMarkup("IN")+meterMarkup("GR",true)+meterMarkup("OUT")+'</div>'+
 '<div class="mx-lim-deck">'+knobs.map(([key,label,min,max,step,unit])=>'<div class="mx-lim-knob" data-knob="'+key+'"><label>'+label+'</label><div class="mx-lim-dial" role="slider" tabindex="0" aria-label="'+label+'" aria-valuemin="'+min+'" aria-valuemax="'+max+'"><img src="assets/mixer-gain-knob-brushed-steel.png" alt="" draggable="false"><span class="mx-lim-pointer"></span>'+engrave()+'</div><div class="mx-lim-readout"><input type="number" aria-label="'+label+' value" aria-description="'+unit+'" min="'+min+'" max="'+max+'" step="'+step+'">'+(key==="releaseMs"?'<output class="mx-lim-auto-value" hidden>AUTO</output>':'')+'<span class="mx-lim-unit">'+unit+'</span></div></div>').join("")+
 '<div class="mx-lim-release"><span class="mx-lim-cap">AUTO RELEASE</span><label class="mx-lim-auto-switch"><input type="checkbox" role="switch" data-auto aria-label="Auto release"><span class="mx-lim-toggle-track" aria-hidden="true"><span class="mx-lim-toggle-state"></span><span class="mx-lim-toggle-thumb"></span></span></label></div><div class="mx-lim-style" role="group" aria-label="Release style"><button type="button" data-style="0">Natural</button><button type="button" data-style="1">Punch</button><button type="button" data-style="2">Smooth</button></div>'+
 '<div class="mx-lim-delivery"><span class="mx-lim-cap">DELIVERY TARGET · ADVISORY</span><select data-delivery aria-label="Delivery target"></select><span data-target>—</span><div class="mx-lim-custom" hidden><input type="number" min="-36" max="-6" step=".1" data-lufs aria-label="Target LUFS"><input type="number" min="-6" max="0" step=".1" data-tp aria-label="Target dBTP"></div></div></div>'+
 '<div class="mx-lim-loudness">'+[["m","M LUFS"],["s","S LUFS"],["i","I LUFS"],["lra","LRA LU"],["tp","TP dBTP"],["maxTp","MAX TP"]].map(([key,label])=>'<div class="mx-lim-reading" data-key="'+key+'">'+label+'<output>—</output></div>').join("")+'</div>'+
 '<footer class="mx-lim-foot"><span data-analysis>Analysis unavailable</span><span data-maxgr>MAX GR —</span><span><button data-reset>Reset</button> <label class="mx-lim-check"><input type="checkbox" data-pin>Pin analysis</label></span></footer>';
// Gain, threshold and ceiling stay on the primary operating surface. Gain and
// effective threshold edit the same native gain field; ceiling is independent.
const deck=panel.querySelector(".mx-lim-deck");
const deliveryBox=deck.querySelector(".mx-lim-delivery");
const advanced=doc.createElement("details");advanced.className="mx-lim-advanced";
advanced.innerHTML='<summary>Metering & options</summary><div class="mx-lim-options"></div>';
const options=advanced.querySelector(".mx-lim-options");
options.append(deliveryBox);
const lock=doc.createElement("label");lock.className="mx-lim-check";
lock.innerHTML='<input type="checkbox" data-lock>Lock gain &amp; ceiling on preset recall';options.append(lock);
const loud=panel.querySelector(".mx-lim-loudness");
const secondary=doc.createElement("div");secondary.className="mx-lim-loudness mx-lim-secondary";
for(const key of ["m","lra","maxTp"])secondary.append(loud.querySelector('[data-key="'+key+'"]'));
options.append(secondary);
const foot=panel.querySelector(".mx-lim-foot");
const pin=foot.querySelector("[data-pin]").closest("label");options.append(pin);
const analysis=foot.querySelector("[data-analysis]");options.append(analysis);
foot.before(advanced);
const reset=foot.querySelector("[data-reset]");reset.textContent="Reset";
const mainReadout=doc.createElement("div");mainReadout.className="mx-lim-main-readout";
mainReadout.append(loud);
const graphActions=doc.createElement("span");graphActions.className="mx-lim-graph-actions";
graphActions.append(foot.querySelector("[data-maxgr]"),reset);
panel.querySelector(".mx-lim-lcdfoot").insertBefore(graphActions,panel.querySelector("[data-history]"));
const lcd=panel.querySelector(".mx-lim-lcd"),measure=doc.createElement("div");
measure.className="mx-lim-measure";
for(const meter of lcd.querySelectorAll(".mx-lim-meter"))measure.append(meter);
measure.append(mainReadout);
const body=doc.createElement("div");body.className="mx-lim-body";
lcd.before(body);body.append(lcd,deck,measure);
const header=panel.querySelector(".mx-lim-head"),tools=panel.querySelector(".mx-lim-tools");
header.insertBefore(tools,header.querySelector(".mx-lim-meta"));
header.insertBefore(panel.querySelector(".mx-lim-style"),header.querySelector(".mx-lim-meta"));
const statusbar=doc.createElement("footer");statusbar.className="mx-lim-statusbar";
statusbar.append(advanced,header.querySelector(".mx-lim-meta"),tools.querySelector(".mx-lim-status"));
foot.before(statusbar);foot.remove();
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
// Compare before writing: unchanged hardware values must not repaint on ACK/telemetry.
const setProp=(el,key,value)=>{if(el[key]!==value)el[key]=value;};
const setAttr=(el,key,value)=>{if(el.getAttribute(key)!==value)el.setAttribute(key,value);};
const setCss=(el,key,value)=>{if(el.style.getPropertyValue(key)!==value)el.style.setProperty(key,value);};
const controls=knobs.map(([key,label,min,max,step])=>{
 const host=$('[data-knob="'+key+'"]');return {key,min,max,step,host,dial:host.querySelector(".mx-lim-dial"),input:host.querySelector("input"),
 auto:host.querySelector(".mx-lim-auto-value"),unit:host.querySelector(".mx-lim-unit")};
});
const styleButtons=Array.from(panel.querySelectorAll("[data-style]"));
const autoSwitch=$("[data-auto]"),lockSwitch=$("[data-lock]"),deliverySelect=$("[data-delivery]"),lufsInput=$("[data-lufs]"),tpInput=$("[data-tp]"),customBox=$(".mx-lim-custom"),targetLabel=$("[data-target]"),pinSwitch=$("[data-pin]"),resetButton=$("[data-reset]");
const discreteControls=[...styleButtons,autoSwitch,lockSwitch,deliverySelect,lufsInput,tpInput];
const sameDelivery=(a,b)=>a===b||!!a&&!!b&&a.profile===b.profile&&a.customLufs===b.customLufs&&a.customDbtp===b.customDbtp&&a.outputLock===b.outputLock;
const controlValue=(k,s)=>s?(k.key==="thresholdDb"?s.ceilingDb-s.gainDb:s[k.key]):undefined;
function updateBounds(k,s){
 if(k.key!=="thresholdDb"||!s)return;
 k.min=Number((s.ceilingDb-18).toFixed(1));k.max=Number((s.ceilingDb+12).toFixed(1));
 setProp(k.input,"min",String(k.min));setProp(k.input,"max",String(k.max));
 setAttr(k.dial,"aria-valuemin",String(k.min));setAttr(k.dial,"aria-valuemax",String(k.max));
}
// Peak presentation only: native measurement and loudness timing remain authoritative.
const PEAK_HOLD_MS=1200,TP_HOLD_MS=2000,NUMERIC_MS=250;
const setText=(el,s)=>{if(el.textContent!==s)el.textContent=s;};
const peakState=()=>({held:undefined,until:0,next:0,shown:undefined});
function resetPeak(p){p.held=p.shown=undefined;p.until=p.next=0;}
function observePeak(p,v,now,hold){
 if(v===null)v=-Infinity;
 if(!Number.isFinite(v)&&v!==-Infinity)return;
 if(p.held===undefined||now>=p.until||v>=p.held){p.held=v;p.until=now+hold;}
}
function renderPeak(p,el,now,overload=false){
 if(p.held===undefined){setText(el,"—");return;}
 const urgent=overload&&p.held>0&&!(p.shown>0);
 if(p.shown!==undefined&&now<p.next&&!urgent)return;
 p.shown=p.held;p.next=now+NUMERIC_MS;
 setText(el,p.held===-Infinity?"−∞":fmt(p.held));
}
const meters=["inputL","inputR","gr","outputL","outputR"].map(name=>{
 const value=$('[data-level="'+name+'"]');
 value.ariaDescription=(name==="gr"?"Recent maximum gain reduction":"Recent sample peak")+" · 1.2 s hold";
 return {name,fill:$('[data-lane="'+name+'"] .meter-fill'),value,peak:peakState()};
});
const readings=Array.from(panel.querySelectorAll(".mx-lim-reading"),node=>({key:node.dataset.key,value:node.querySelector("output")}));
const tpPeak=peakState();
readings.find(r=>r.key==="tp").value.ariaDescription="Recent measured true peak · 2 s hold; MAX TP is the native measurement-segment maximum";
readings.find(r=>r.key==="maxTp").value.ariaDescription="Maximum measured true peak since native measurement segment/reset";
const historyLabel=$("[data-history]"),maxGrLabel=$("[data-maxgr]"),analysisLabel=$("[data-analysis]");
let tpGeneration=null,tpSegment=null,tpGaps=null,tpWindow=-1,tpNativeMax=undefined;
function resetTp(){resetPeak(tpPeak);tpGeneration=tpSegment=tpGaps=null;tpWindow=-1;tpNativeMax=undefined;}
function resetMeterPeaks(){for(const m of meters)resetPeak(m.peak);}
let current=null,token="",timer=0,observer=null,hiddenObserver=null,raf=0,geometry=null,read=null,seq=0,
 accepted=null,draft=null,delivery=null,meta=null,selected=-1,pending=null,delayed=null,lease=null,lastMeterAt=0,lastMeterGen="",lastAnalysis=null,maxGr=0,latest=null,pinned=false,dirty=false,lastSnapshotAt=0;
// Native pending remains authoritative even after browser transaction timeout.
let nativeBusy=false;
const HISTORY_SECONDS=3;
const history=new Array(150);let head=0,count=0,elapsed=0;
// Preallocated screen-space knots; only observed bin extrema, no PCM reconstruction.
const plotX=new Float64Array(history.length),plotDriven=new Float64Array(history.length),
 plotOutput=new Float64Array(history.length),plotGr=new Float64Array(history.length);
let plotCount=0,plotStart=0,plotEnd=0;
function notice(s){setText(status,s);}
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
  read=pending=delayed=null;accepted=draft=delivery=meta=null;selected=-1;pinned=false;nativeBusy=false;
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
 if(c.deviceEpoch==="0"&&accepted&&!pending&&!nativeBusy&&!dirty)return;
 const id="lim-r-"+Date.now()+"-"+(++seq);read={id,c,at:performance.now()};
 dirty=false;emit("nativeLimiterSnapshot",c,id,{metadata:!meta});
}
function clearHistory(){head=count=0;elapsed=0;latest=null;lastMeterAt=0;lastMeterGen="";maxGr=0;resetMeterPeaks();requestPaint();}
function addHistory(row,rate){
 if(!Number.isFinite(row.frames)||row.frames<=0||!Number.isFinite(rate)||rate<=0||!Number.isFinite(row.gr))return;
 if(lastMeterGen&&row.generation!==lastMeterGen)clearHistory();
 else if(lastMeterAt&&performance.now()-lastMeterAt>300){head=count=0;elapsed=0;resetMeterPeaks();} // never join pre-gap and post-gap history
 lastMeterGen=row.generation;
 const dt=row.frames/rate;elapsed+=dt;
 latest={...row,end:elapsed,dt};
 history[head]=latest;head=(head+1)%history.length;count=Math.min(history.length,count+1);
 maxGr=Math.max(maxGr,row.gr);lastMeterAt=performance.now();
 // All received interval extrema contribute, not only the last row.
 for(const m of meters)observePeak(m.peak,row[m.name],lastMeterAt,PEAK_HOLD_MS);
}
function requestPaint(){if(!raf&&!panel.hidden&&!doc.hidden)raf=requestAnimationFrame(draw);}
// One lazy font load for canvas labels, coalesced redraw after decode even without telemetry.
let lcdFontRequested=false;
function ensureLcdFont(){if(lcdFontRequested||!doc.fonts)return;lcdFontRequested=true;doc.fonts.load('900 10px "Armix Limiter Doto"','-60 12+ now').then(requestPaint,()=>{});}
function resize(){
 const w=canvas.clientWidth,h=canvas.clientHeight,dpr=Math.min(2,devicePixelRatio||1);
 if(w<1||h<1)return;
 if(!geometry||w!==geometry.w||h!==geometry.h||dpr!==geometry.dpr){
  canvas.width=Math.ceil(w*dpr);canvas.height=Math.ceil(h*dpr);geometry={w,h,dpr};
 }
 requestPaint();
}
// Cubic with horizontal tangents at both observed knots. It is monotone
// on each interval, passes through each extremum, and cannot overshoot.
// At a null bin the envelope is closed rather than interpolating a gap.
function connect(x0,y0,x1,y1){
 const d=(x1-x0)/3;
 ctx.bezierCurveTo(x0+d,y0,x1-d,y1,x1,y1);
}
function traceSeries(series,scale,baseline,fill,stroke){
 let open=false,px=0,py=0,first=0;
 ctx.beginPath();
 for(let i=0;i<plotCount;i++){
  const v=series[i],x=plotX[i];
  if(!Number.isFinite(v)){
   if(open){if(fill){ctx.lineTo(px,baseline);ctx.lineTo(first,baseline);ctx.closePath();}open=false;}
   continue;
  }
  const y=scale(v);
  if(!open){first=i===0?plotStart:x;ctx.moveTo(first,fill?baseline:y);if(fill)ctx.lineTo(first,y);ctx.lineTo(x,y);open=true;}
  else connect(px,py,x,y);
  px=x;py=y;
 }
 if(open){ctx.lineTo(plotEnd,py);if(fill){ctx.lineTo(plotEnd,baseline);ctx.lineTo(first,baseline);ctx.closePath();}}
 if(fill){ctx.fillStyle=fill;ctx.fill();}
 if(stroke){ctx.strokeStyle=stroke;ctx.lineWidth=1.35;ctx.lineJoin="round";ctx.lineCap="round";ctx.stroke();}
}
function draw(){
 raf=0;if(!geometry||panel.hidden)return;
 const {w,h,dpr}=geometry;ctx.setTransform(dpr,0,0,dpr,0,0);ctx.clearRect(0,0,w,h);
 const x0=5,x1=w-31,span=Math.max(1,x1-x0),top=11,grBottom=Math.round(h*.41),base=grBottom+19,bottom=h-17;
 if(x1<=x0||bottom<=base)return;
 const py=v=>bottom-(clamp(v,-60,18)+60)/78*(bottom-base),gy=v=>top+clamp(v,0,12)/12*(grBottom-top);
 ctx.font='900 10px "Armix Limiter Doto", Inter, Segoe UI, sans-serif';ctx.lineWidth=1;
 function ruler(values,map,color){ctx.fillStyle=color;for(const d of values){const y=map(d);ctx.strokeStyle="#223740";ctx.beginPath();ctx.moveTo(x0,y+.5);ctx.lineTo(x1,y+.5);ctx.stroke();ctx.fillText(map===gy&&d===12?"12+":String(d),x1+5,y+3);}}
 ruler([0,3,6,12],gy,"#d0a782");ruler([12,0,-24,-48,-60],py,"#9cb2bd");
 ctx.fillStyle="#8da4ae";
 for(let t=0;t<=HISTORY_SECONDS;t++){const x=x1-t/HISTORY_SECONDS*span;ctx.strokeStyle="#1a2b34";ctx.beginPath();ctx.moveTo(x+.5,top);ctx.lineTo(x+.5,bottom);ctx.stroke();ctx.fillText(t===0?"now":("-"+t+"s"),Math.min(x,x1-19),h-3);}
 plotCount=0;
 for(let j=0;j<count;j++){
  const m=history[(head-count+j+history.length)%history.length],a=x1-(elapsed-m.end+m.dt)/HISTORY_SECONDS*span,z=x1-(elapsed-m.end)/HISTORY_SECONDS*span;
  if(z<x0)continue;
  const i=plotCount++;if(i===0)plotStart=Math.max(x0,a);plotEnd=Math.min(x1,z);
  plotX[i]=clamp((a+z)*.5,x0,x1);plotDriven[i]=Number.isFinite(m.driven)?m.driven:NaN;
  plotOutput[i]=Number.isFinite(m.output)?m.output:NaN;plotGr[i]=m.gr;
 }
 ctx.save();ctx.beginPath();ctx.rect(x0,top,span,bottom-top);ctx.clip();
 // Subtle static depth in the envelope fill. No glow filters, FFT, or extra data.
 const driven=ctx.createLinearGradient(0,base,0,bottom);driven.addColorStop(0,"#a7bac6");driven.addColorStop(1,"#31434e");
 const limited=ctx.createLinearGradient(0,base,0,bottom);limited.addColorStop(0,"#55bcae");limited.addColorStop(1,"#154d4c");
 traceSeries(plotDriven,py,bottom,driven,null);traceSeries(plotDriven,py,bottom,null,"#a6b7c1");
 traceSeries(plotOutput,py,bottom,limited,null);traceSeries(plotOutput,py,bottom,null,"#81d9c7");
 if(accepted){const y=py(accepted.ceilingDb);ctx.strokeStyle="#c3ded6";ctx.setLineDash([4,4]);ctx.beginPath();ctx.moveTo(x0,y);ctx.lineTo(x1,y);ctx.stroke();ctx.setLineDash([]);}
 traceSeries(plotGr,gy,top,"#d89a6233",null);traceSeries(plotGr,gy,top,null,"#ffc18c");
 ctx.restore();
}
function paintMeters(){
 const now=performance.now(),live=latest&&now-lastMeterAt<300&&power.dataset.fxState==="on";
 if(!live)resetMeterPeaks();
 if(power.dataset.fxState!=="on"&&latest)clearHistory();
 setText(historyLabel,live?"3 s":latest?"3 s · paused":"3 s · waiting");
 for(const m of meters){
  const db=live?latest[m.name]:undefined,value=Number.isFinite(db)?db:null;
  const display=m.name==="gr"?(value===null?-60:-60+clamp(value,0,24)*2.5):(value===null?-60:value);
  scope.displayMeterDbfs(m.fill,display,now,token+":"+m.name);
  renderPeak(m.peak,m.value,now,m.name!=="gr");
 }
 setText(maxGrLabel,"MAX GR "+(lastMeterGen?fmt(maxGr)+" dB":"—"));
}
function paintPower(){
 const c=context(),v=window.__ARMIX_NATIVE_M2__?.fxEditorState?.();
 const row=v?.graph?.channels?.find(x=>x.id===c?.channelId),insert=row?.inserts?.[c?.slot];
 const state=!insert||typeof insert.bypassed!=="boolean"||typeof row.fxRackBypassed!=="boolean"?"unknown":row.fxRackBypassed||v.raw?.globalFxBypassed?"rack-off":insert.bypassed?"off":"on";
 setProp(power.dataset,"fxState",state);setProp(power,"disabled",state==="unknown"||state==="rack-off");
 setAttr(power,"aria-pressed",String(state==="on"));
}
function paintControls(){
 const c=context(),usable=!!accepted&&!!c,busy=!!pending||nativeBusy;
 setProp(panel.dataset,"controlsReady",String(usable));
 for(const k of controls){
  updateBounds(k,draft);const v=controlValue(k,draft);
  const inactive=!usable||(k.key==="releaseMs"&&!!draft?.autoRelease);
  const off=inactive||(busy&&!pending?.continuous);
  setProp(k.host.dataset,"inactive",String(inactive));
  setProp(k.input,"disabled",off);setAttr(k.dial,"aria-disabled",String(off));
  if(k.key==="releaseMs"){
   const auto=!!draft?.autoRelease;
   setProp(k.input,"hidden",auto);setProp(k.auto,"hidden",!auto);setProp(k.unit,"hidden",auto);
  }
  if(Number.isFinite(v)){
   if(doc.activeElement!==k.input)setProp(k.input,"value",String(Number(v.toFixed(k.key==="releaseMs"?0:1))));
   setAttr(k.dial,"aria-valuenow",String(v));
   const ratio=clamp((v-k.min)/(k.max-k.min),0,1);
   setCss(k.dial,"--angle",(-135+ratio*270)+"deg");setCss(k.dial,"--arc",String(ratio*100));
   setProp(k.dial,"ariaDescription",k.key==="releaseMs"&&draft?.autoRelease?"Auto release · stored manual "+v+" ms":(k.key==="thresholdDb"?"Effective input threshold · linked to gain":k.key==="gainDb"?"Pre-limiter gain · raises loudness":k.key==="ceilingDb"?"Sample peak ceiling · not true-peak limiting":k.key)+" "+fmt(v));
  }else{
   setProp(k.input,"value","");setCss(k.dial,"--arc","0");setCss(k.dial,"--angle","-135deg");
   if(k.dial.hasAttribute("aria-valuenow"))k.dial.removeAttribute("aria-valuenow");
  }
 }
 for(const el of discreteControls)setProp(el,"disabled",!usable||busy);
 for(const btn of styleButtons)setAttr(btn,"aria-pressed",String(Number(btn.dataset.style)===draft?.style));
 setProp(autoSwitch,"checked",!!draft?.autoRelease);setProp(lockSwitch,"checked",!!delivery?.outputLock);
 setProp(presetSelect,"disabled",!usable||busy||!meta);
 if(!presetSelect.value.startsWith("user:"))setProp(presetSelect,"value",selected>=0?"f:"+selected:"CUSTOM");
 if(delivery){
  setProp(deliverySelect,"value",String(delivery.profile));setProp(customBox,"hidden",delivery.profile!==5);
  if(doc.activeElement!==lufsInput)setProp(lufsInput,"value",String(delivery.customLufs));
  if(doc.activeElement!==tpInput)setProp(tpInput,"value",String(delivery.customDbtp));
  const t=delivery.profile===5?{lufs:delivery.customLufs,dbtp:delivery.customDbtp}:meta?.targets?.[delivery.profile];
  setText(targetLabel,t?fmt(t.lufs)+" LUFS / "+fmt(t.dbtp)+" dBTP":"—");
 }
 const live=usable&&c.deviceEpoch!=="0";
 setProp(pinSwitch,"disabled",!live||busy);setProp(resetButton,"disabled",!live||busy);
 setProp(pinSwitch,"checked",pinned);paintPower();presetBar?.paint();requestPaint();
}
function paintAnalysis(a,ingest=true){
 lastAnalysis=a||null;
 const now=performance.now(),available=a&&["measured","warming","gap"].includes(a.state)&&power.dataset.fxState==="on";
 if(!available)resetTp();
 else{
  if(tpGeneration!==a.generation||tpSegment!==a.segment||tpGaps!==a.gaps){
   resetTp();tpGeneration=a.generation;tpSegment=a.segment;tpGaps=a.gaps;
  }
  if(ingest){
   // Last completed 100 ms window; duplicate snapshots cannot renew an old hold.
   const windowId=Math.floor((a.seconds+1e-9)*10);
   if(a.tpValid===true&&windowId!==tpWindow){observePeak(tpPeak,a.tp,now,TP_HOLD_MS);tpWindow=windowId;}
   // A newly increased native maximum can precede the completed window.
   // Do not inject a historic maximum on editor open or segment change.
   if(a.maxTpValid===true){
    const v=a.maxTp===null?-Infinity:a.maxTp;
    if(tpNativeMax!==undefined&&v>tpNativeMax)observePeak(tpPeak,v,now,TP_HOLD_MS);
    tpNativeMax=v;
   }
  }
 }
 for(const {key,value} of readings){
  const valid=available&&a[key+"Valid"]===true;
  if(key==="tp"){
   if(!valid){resetPeak(tpPeak);tpWindow=-1;setText(value,"—");}
   else renderPeak(tpPeak,value,now,true);
  }else setText(value,valid?(a[key]===null?"−∞":fmt(a[key])):"—");
 }
 setText(analysisLabel,!a?"Offline · no audio measurement":available?
  a.state+" · "+fmt(a.seconds,0)+" s · segment "+a.segment+(a.gaps!=="0"?" · gaps "+a.gaps:""):"Analysis "+a.state);
}
function send(op,extra={},expected=null,continuous=false){
 const c=syncLease();if(!c||!accepted)return null;
 if(pending){
  if(op==="settings"&&continuous&&pending.continuous){
   delayed=eq(expected,pending.expected)?null:{op,extra,expected,continuous};
   draft={...expected};paintControls();
  }else paintControls(); // restore UI after any rejected local gesture
  return null;
 }
 if(nativeBusy){paintControls();return null;}
 if(op==="settings"&&eq(extra.settings,accepted)&&!extra.recall){draft={...accepted};paintControls();return null;}
 const id="lim-w-"+Date.now()+"-"+(++seq);
 pending={id,c,op,extra,expected,continuous,ack:false,at:performance.now()};
 if(op==="settings")draft={...expected};
 notice("Applying…");paintControls();
 emit("nativeLimiterCommand",c,id,{operation:op,...extra,continuous});
 return id;
}
function applySettings(s,continuous=false,recall=false){
 if(!valid(s))return null;
 return send("settings",{settings:s,recall},s,continuous);
}
function locked(s){return delivery?.outputLock&&accepted?{...s,gainDb:accepted.gainDb,ceilingDb:accepted.ceilingDb}:s;}
const presetBar=window.ArSonMixBuiltinFxPresetBar?.create({
 host:panel,select:presetSelect,label:"Limiter",catalogId:ID,context,
 stable:()=>!!accepted&&!pending&&!delayed&&!nativeBusy,readAccepted:()=>accepted?{...accepted}:{},
 validate:valid,sameSettings:eq,recallSettings:locked,factoryValue:()=>selected>=0?"f:"+selected:"CUSTOM",
 notice,apply:s=>applySettings(locked(s),false,true)
});
function edit(k,v,continuous){
 if(!syncLease()||!draft||k.input.disabled||!Number.isFinite(v))return;
 if(pending?.continuous)continuous=true;
 v=clamp(Math.round(v/k.step)*k.step,k.min,k.max);v=Number(v.toFixed(2));
 applySettings(k.key==="thresholdDb"?{...draft,gainDb:Number(clamp(draft.ceilingDb-v,-12,18).toFixed(2))}:{...draft,[k.key]:v},continuous);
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
 k.dial.addEventListener("lostpointercapture",()=>{drag=null;});
 k.dial.addEventListener("keydown",e=>{
  if(k.input.disabled||!draft||!["ArrowUp","ArrowRight","ArrowDown","ArrowLeft","Home","End"].includes(e.key))return;
  e.preventDefault();e.stopPropagation();edit(k,e.key==="Home"?k.min:e.key==="End"?k.max:controlValue(k,draft)+(["ArrowUp","ArrowRight"].includes(e.key)?1:-1)*k.step*(e.shiftKey?1:3),true);
 });
 k.dial.addEventListener("dblclick",()=>{if(meta?.presets?.[0])edit(k,k.key==="thresholdDb"&&draft?draft.ceilingDb-meta.presets[0].settings.gainDb:meta.presets[0].settings[k.key],false);});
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
 current=null;token="";read=pending=delayed=lease=null;accepted=draft=delivery=meta=null;lastAnalysis=null;nativeBusy=false;
 panel.hidden=true;advanced.open=false;presetBar?.reset();clearHistory();resetTp();
}
$(".armix-builtin-fx-close").addEventListener("click",close);
doc.addEventListener("visibilitychange",()=>{if(doc.hidden)close();});
doc.addEventListener("keydown",e=>{if(!window.ArSonMixFxWorkspace&&e.key==="Escape"&&!panel.hidden&&!e.target.closest?.(".mx-fxp-form")&&panel.contains(doc.activeElement))close();});
function tick(){
 if(!current||panel.hidden){close();return;}
 if(!syncLease()){notice("FX changed · reopen");close();return;}
 if(read&&performance.now()-read.at>1200){read=null;dirty=true;notice("Native readback delayed");}
 if(pending&&performance.now()-pending.at>3500){
  presetBar?.rejectRecall(pending.id,"Native readback timeout");pending=delayed=read=null;dirty=true;nativeBusy=true;
  draft=accepted?{...accepted}:null;notice("Readback timeout · checking accepted state");paintControls();
 }
 presetBar?.tick();paintPower();paintMeters();
 if(lastAnalysis){
  if(performance.now()-lastSnapshotAt>500&&lastAnalysis.state!=="stale")paintAnalysis({...lastAnalysis,state:"stale"},false);
  else if(power.dataset.fxState!=="on")paintAnalysis(lastAnalysis,false);
 }
 request();
}
backend.addEventListener("arMixBuiltinLimiterAck",reply=>{
 if(!pending||reply?.requestId!==pending.id||reply.editorToken!==token||!sameIdentity(pending.c,reply)||!sameIdentity(context(),reply))return;
 if(reply.status!=="APPLIED"&&reply.status!=="QUEUED"){
  presetBar?.rejectRecall(pending.id,reply.errorCode||"Rejected");pending=delayed=null;draft=accepted?{...accepted}:null;
  notice(reply.errorCode||"Limiter edit rejected");paintControls();
 }else if(!pending.ack){
  pending.ack=true;
  // A snapshot requested before ACK cannot prove this transaction.
  // Fence only the outstanding request; no command replay or new timer.
  read=null;
 }
 dirty=true;request();
});
backend.addEventListener("arMixBuiltinLimiterSnapshot",reply=>{
 if(!current||!read||reply?.requestId!==read.id||reply.editorToken!==token||!sameIdentity(read.c,reply))return;
 read=null;
 if(reply.status!=="ACCEPTED"||!valid(reply.settings)||reply.addedLatencySamples!==0){dirty=true;notice(reply.errorCode||"Native state unavailable");return;}
 if(!sameIdentity(context(),reply)){dirty=true;return;}
 lastSnapshotAt=performance.now();
 const metadataChanged=!!reply.metadata&&!meta;
 if(metadataChanged){
  meta=reply.metadata;
  presetSelect.replaceChildren(new Option("Custom","CUSTOM"),...meta.presets.map((p,i)=>new Option(p.name,"f:"+i)));
  $("[data-delivery]").replaceChildren(...meta.targets.map((p,i)=>new Option(p.name,String(i))));
 }
 const busyChanged=nativeBusy!==!!reply.pending;
 nativeBusy=!!reply.pending;
 const settingsChanged=!eq(accepted,reply.settings),deliveryChanged=!sameDelivery(delivery,reply.delivery);
 const changed=settingsChanged||selected!==reply.preset||deliveryChanged||pinned!==reply.pinned;
 if(settingsChanged)accepted={...reply.settings};
 if(deliveryChanged)delivery=reply.delivery;
 selected=reply.preset;pinned=reply.pinned;
 paintPower();
 if(pending?.ack&&!reply.pending&&pending.op==="reset"){clearHistory();resetTp();}
 if(power.dataset.fxState==="on")for(const row of reply.meter||[])addHistory(row,reply.sampleRate);
 else if(latest)clearHistory();
 paintAnalysis(reply.analysis);paintMeters();requestPaint();
 let applied="",settled=false;
 if(pending?.ack&&!reply.pending){
  const p=pending;
  const ok=p.op==="settings"||p.op==="preset"?eq(accepted,p.expected):
   p.op==="delivery"?Object.keys(p.expected).every(k=>delivery[k]===p.expected[k]||Math.abs(delivery[k]-p.expected[k])<.0001):
   p.op==="pin"?pinned===p.expected:true;
  pending=null;settled=true;
  if(ok){applied=p.id;notice("Ready");}
  else{delayed=null;presetBar?.rejectRecall(p.id,"Readback mismatch");notice("Accepted state differs · review");}
  const next=delayed;delayed=null;draft={...accepted};
  if(next&&ok)send(next.op,next.extra,next.expected,next.continuous);
 }else if(!pending){
  if(!eq(draft,accepted))draft={...accepted};
  if((changed||busyChanged)&&!nativeBusy)notice("Ready");
 }
 if(changed||applied)presetBar?.onAccepted(accepted,applied);
 if(changed||settled||busyChanged||metadataChanged)paintControls();
});
window.ArSonMixNativeLimiter=Object.freeze({
 id:ID,
 open(track,slot){
  close();const n=window.__ARMIX_NATIVE_M2__,v=n?.fxEditorState?.(),id=n?.nativeIdFor?.(track);
  const insert=v?.graph?.channels?.find(c=>c.id===id)?.inserts?.[slot];
  if(insert?.catalogId!==ID||!insert.id||!(v.admitted||v.logical))return false;
  current={track,slot,instanceId:insert.id};token="lim-"+crypto.randomUUID();dirty=true;selected=-1;pinned=false;
  panel.dataset.fxTrackId=String(track.id);panel.dataset.fxSlot=String(slot);
  $(".mx-lim-channel").textContent=track.name||"Insert";panel.hidden=false;window.ArSonMixFxWorkspace?.raise(panel);ensureLcdFont();notice("Reading native state…");paintControls();paintAnalysis(null);
  observer=new ResizeObserver(resize);observer.observe(canvas);resize();
  hiddenObserver=new MutationObserver(()=>{if(panel.hidden)close();});hiddenObserver.observe(panel,{attributes:true,attributeFilter:["hidden"]});
  timer=setInterval(tick,40);request();return true;
 },
 close
});
})();
