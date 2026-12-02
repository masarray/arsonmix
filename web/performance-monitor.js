// SPDX-License-Identifier: AGPL-3.0-only
// Shared presentation for the owned desktop peer and contained browser fallback.
// Only native accepted observations can populate measurements; no demo metrics.
(function(){
"use strict";
const fmt=(v,d=1)=>typeof v==="number"&&Number.isFinite(v)?v.toFixed(d):"—";
const metric=(v,s,d=1)=>typeof v==="number"&&Number.isFinite(v)?v.toFixed(d)+s:"—";
const columns=[["name","FX"],["channel","Channel"],["avgUs","Avg µs"],["p99Us","P99 µs"],["peakUs","Peak µs"],["loadPct","RT %"],["worker","Worker µs"],["latency","PDC ms"],["state","State"]];
const labels={INACTIVE:"Ready · choose recording or benchmark",BASELINE:"Baseline · profiler OFF",COLLECTING:"Collecting…",OBSERVING:"Live",COPIED:"Report copied",COPY_FAILED:"Clipboard unavailable · retry",COMPLETE:"Complete",STOPPED:"Stopped",WAITING_GRAPH:"Waiting for verified render",WAITING_CALLBACK:"Waiting for callback boundary",CONFIGURATION_CHANGED:"Interrupted · configuration changed",WORKSPACE_CHANGED:"Interrupted · mixer workspace changed",DEVICE_CHANGED:"Interrupted · audio device changed",GRAPH_CHANGED:"Interrupted · native graph changed",OUTPUT_STATE_CHANGED:"Interrupted · output state changed",ROUTE_REVOKED:"Interrupted · render route revoked",RENDER_STALLED:"Interrupted · callback stalled",RENDER_UNVERIFIED:"Interrupted · render evidence unavailable",RENDER_SCOPE_CHANGED:"Interrupted · render scope changed",ROUTING_FX_CHANGED:"Interrupted · routing or FX state changed",CONTROL_TRANSACTION:"Interrupted · exclusive audio transaction",CONTROL_BUSY:"Audio transaction busy · retry",CAPTURE_BUSY:"Measurement already active",DIAGNOSTIC_ROUTE:"Interrupted · diagnostic route active",WINDOW_UNAVAILABLE:"Interrupted · monitor window unavailable",UNAVAILABLE:"Native processing unavailable",TARGET_CHANGED:"Target changed · reopen",NO_SAMPLES:"No qualified render samples",INCOMPLETE_CALLBACK:"Incomplete callback · restart",BENCHMARK_TIMEOUT:"Benchmark timed out · retry",RECORD_TIMEOUT:"Recording timed out · retry"};
const svg=(path)=>'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="12" height="12" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'+path+'</svg>';
function mount(host,options){
 const root=document.createElement("section");
 root.id="armixPerformanceMonitor";root.dataset.desktop=String(options.desktop);root.dataset.state="INACTIVE";
 root.setAttribute("role","dialog");root.setAttribute("aria-label","Performance Monitor");root.setAttribute("aria-modal","false");
 if(!document.querySelector('link[data-performance-style]')&&!options.desktop){
   const link=document.createElement("link");link.rel="stylesheet";link.href="assets/performance-monitor.css";link.dataset.performanceStyle="true";document.head.append(link);
 }
 root.innerHTML='<header class="pm-head"><span class="pm-accent"></span><strong>Performance Monitor</strong><span class="pm-status" role="status" data-perf-note>Ready</span><button type="button" class="armix-floating-close" data-perf-close aria-label="Close Performance Monitor">'+svg('<path d="M18 6 6 18M6 6l12 12"/>')+'</button></header>'+
 '<div class="pm-metrics">'+[["cpu","App CPU"],["systemCpu","System CPU"],["ram","App RAM"],["rt","RT Load"],["headroom","Headroom"],["budget","Callback budget"]].map(([k,v])=>'<div><small>'+v+'</small><span data-pm-metric="'+k+'">—</span></div>').join("")+'</div>'+
 '<div class="pm-tools"><span class="pm-scope" data-perf-summary>All FX · deadline misses —</span><button type="button" class="pm-key" data-perf-live aria-pressed="false">Start Recording</button><button type="button" class="pm-key" data-perf-stop disabled>Stop</button><button type="button" class="pm-key" data-perf-bench>Run Benchmark</button><button type="button" class="pm-key" data-perf-cancel disabled>Cancel</button><button type="button" class="pm-key" data-perf-copy disabled>Copy Report</button><button type="button" class="pm-key" data-perf-all>All FX</button></div>'+
 '<div class="pm-progress" data-perf-progress hidden role="progressbar" aria-label="Measurement progress" aria-valuemin="0" aria-valuemax="20" aria-valuenow="0"><span></span></div>'+
 '<div class="pm-table"><table aria-label="Observed FX performance"><thead><tr>'+columns.map(([k,v])=>'<th scope="col" aria-sort="none"><button type="button" data-perf-sort="'+k+'">'+v+'<span aria-hidden="true"></span></button></th>').join("")+'</tr></thead><tbody data-perf-rows></tbody></table></div>'+
 '<details class="pm-detail"><summary>Smart Performance Assistant · details</summary><div data-pm-assistant></div><p>App CPU and RAM are host-process only. RT share is inclusive host elapsed time against observed callback budgets, not CPU usage; rows must not be summed. Worker is actual accepted DSP receipt wall time, not worker CPU. PDC is declared insert latency; no physical RTL claim. P95/P99 require 20/100 samples. Start Recording measures up to 60 s; Stop retains the actual elapsed report. Run Benchmark measures 10 s OFF + 10 s ON. Cancel discards the active measurement. Only Copy Report writes the clipboard. Configuration changes interrupt capture; restart explicitly. No signal injection or automatic engine settings.</p></details>';
 host.append(root);
 const q=s=>root.querySelector(s);
 let request="",completed="",target={channelId:"",instanceId:""},activeTarget=target,serial=0,mode="inactive",data=null,retained=null,sort="loadPct",direction=-1,closed=false,copyPending=false,finishPending=false,assistant=null,benchmarkTimeout=null,resultKind="",scopeKey="",terminalNotice="";
 function send(action,id,extra={}){options.send({action,requestId:id,...extra});}
 const stopBenchmarkTimeout=()=>{if(benchmarkTimeout!==null){clearTimeout(benchmarkTimeout);benchmarkTimeout=null;}};
 function cancelActive(){
   stopBenchmarkTimeout();const id=request;request="";finishPending=false;
   if(id)send("performanceStop",id);
 }
 function restoreReport(s){
   stopBenchmarkTimeout();request="";mode="inactive";finishPending=false;
   data=retained;terminalNotice=s;state(s);paint();renderAssistant();
 }
 function state(s){root.dataset.state=s;q("[data-perf-note]").textContent=s==="OBSERVING"&&mode==="benchmark"?"Profiling · ON":labels[s]||s;q("[data-perf-live]").setAttribute("aria-pressed",String(mode==="live"));}
 function start(benchmark=false){
   if(closed||mode!=="inactive"||copyPending)return;
   mode=benchmark?"benchmark":"live";data=null;terminalNotice="";activeTarget={...target};
   request="performance-"+Date.now()+"-"+(++serial);
   state("COLLECTING");paint();
   benchmarkTimeout=setTimeout(()=>{
     if(closed||mode==="inactive")return;
     const timedOut=mode==="benchmark"?"BENCHMARK_TIMEOUT":"RECORD_TIMEOUT";
     cancelActive();restoreReport(timedOut);
   },benchmark?35000:70000);
   send(benchmark?"performanceBenchmark":"performanceStart",request,{channelId:activeTarget.channelId,instanceId:activeTarget.instanceId});
 }
 function paint(){
   const d=data||{},c=d.callback||{},rate=d.config?.rate||0;
   const metrics={cpu:metric(d.cpu,"%"),systemCpu:metric(d.systemCpu,"%"),ram:metric(d.ram," MiB",0),rt:metric(c.loadPct,"%"),headroom:metric(c.headroomPct,"%"),budget:metric(c.meanDeadlineUs," µs",0)};
   for(const [k,v] of Object.entries(metrics))q('[data-pm-metric="'+k+'"]').textContent=v;
   const shownTarget=mode==="inactive"?target:activeTarget;
   q("[data-perf-summary]").textContent=(d.config?.scopeLabel||(shownTarget.channelId?"Selected target":"All FX"))+" · misses "+fmt(c.over,0)+" · "+metric(d.seconds," s");
   const benchmarking=mode==="benchmark",recording=mode==="live",busy=benchmarking||recording,baseline=root.dataset.state==="BASELINE";
   const duration=Number.isFinite(d.seconds)?fmt(d.seconds,1)+"s":"";
   const matched=Number.isFinite(d.baselineInterval?.seconds)&&Number.isFinite(d.activeInterval?.seconds);
   const benchmarkDuration=matched?"OFF "+fmt(d.baselineInterval.seconds,1)+"s / ON "+fmt(d.activeInterval.seconds,1)+"s":"OFF unavailable / ON "+(duration||"—");
   const copy=q("[data-perf-copy]");
   copy.disabled=copyPending||busy||!(c.calls>0)||!completed;
   copy.textContent="Copy Report";
   const progress=q("[data-perf-progress]");
   progress.hidden=!busy&&!completed;
   const elapsed=Number.isFinite(d.phaseElapsed)?Math.max(0,Math.min(10,d.phaseElapsed)):0;
   const phaseOn=d.phaseOn===true||root.dataset.state==="OBSERVING";
   const limit=benchmarking||(!busy&&resultKind==="benchmark")?20:60;
   const observed=benchmarking?(baseline?elapsed:phaseOn?10+elapsed:0):!busy&&completed&&resultKind==="benchmark"?(matched?20:Math.min(10,Math.max(0,Number(d.seconds)||0))):Math.min(60,Math.max(0,Number(d.seconds)||0));
   progress.setAttribute("aria-valuemax",String(limit));
   progress.setAttribute("aria-valuenow",String(observed));
   progress.firstElementChild.style.width=(observed/limit*100)+"%";
   if(recording)q("[data-perf-note]").textContent=finishPending?"Finalizing report…":"Recording · "+fmt(observed,1)+"/60 s";
   if(!busy&&completed&&!copyPending&&!terminalNotice){
     const result=resultKind==="benchmark"?"Benchmark":d.captureStatus==="EARLY_STOP"?"Early stop":"Report";
     q("[data-perf-note]").textContent=result+" · "+(resultKind==="benchmark"?benchmarkDuration:duration)+(root.dataset.state==="COPIED"?" · copied":root.dataset.state==="COPY_FAILED"?" · copy failed, retry":" · ready");
   }
   if(!busy&&terminalNotice)q("[data-perf-note]").textContent=(labels[terminalNotice]||terminalNotice)+(completed?" · previous report retained":"");
   const phase=baseline?(d.baselineWaiting?"Waiting for verified render":"1/2 · Baseline · profiler OFF"):phaseOn?"2/2 · Profiling · ON":"Starting benchmark";
   if(benchmarking){
     q("[data-perf-note]").textContent=phase+(baseline&&!d.baselineWaiting||phaseOn?" · "+fmt(elapsed,0)+"/10 s":"");
     q("[data-perf-summary]").textContent=(d.config?.scopeLabel||(activeTarget.channelId?"Selected target":"All FX"))+" · "+(baseline?"FX timing paused":"Collecting live FX timing");
   }
   q("[data-perf-bench]").setAttribute("aria-pressed",String(benchmarking));
   q("[data-perf-live]").disabled=busy||copyPending;
   q("[data-perf-stop]").disabled=!recording||finishPending;
   q("[data-perf-bench]").disabled=busy||copyPending;
   q("[data-perf-cancel]").disabled=!busy;
   q("[data-perf-all]").disabled=busy||copyPending||(!target.channelId&&!target.instanceId);
   const rows=Array.isArray(d.rows)?d.rows.slice():[];
   const val=r=>sort==="latency"?r.declaredSamples:sort==="worker"?r.workerStats?.avgUs:["name","channel","state"].includes(sort)?r[sort]:r.stats?.[sort];
   rows.sort((a,b)=>{const x=val(a),y=val(b);if(x==null)return y==null?String(a.instance).localeCompare(String(b.instance)):1;if(y==null)return -1;return direction*(typeof x==="string"?x.localeCompare(y):x-y)||String(a.instance).localeCompare(String(b.instance));});
   for(const b of root.querySelectorAll("[data-perf-sort]")){
     const active=b.dataset.perfSort===sort;b.closest("th").setAttribute("aria-sort",active?(direction===1?"ascending":"descending"):"none");
     b.querySelector("span").innerHTML=active?svg(direction===1?'<path d="m6 15 6-6 6 6"/>':'<path d="m6 9 6 6 6-6"/>'):"";
   }
   const body=q("[data-perf-rows]");
   const nodes=rows.map(r=>{
     const tr=document.createElement("tr");tr.dataset.instance=String(r.instance||"");tr.dataset.fault=String(r.state==="FAULT");
     const stats=r.stats||{},worker=r.workerStats||{};
     tr.setAttribute("aria-label",String(r.name||"")+" · "+String(r.channel||"")+" · "+String(r.instance||"")+" · P95 "+fmt(stats.p95Us)+" µs · calls "+fmt(stats.calls,0));
     const state=r.state==="ENABLED"?(stats.calls>0?"Active":"Not sampled"):r.state==="BYPASS_REQUESTED"?"Bypass":r.state||"—";
     for(const v of [r.name,r.channel,fmt(stats.avgUs),fmt(stats.p99Us),fmt(stats.peakUs),fmt(stats.loadPct),r.isolated?fmt(worker.avgUs):"—",rate>0?fmt(1000*r.declaredSamples/rate,2):"—",state]){
       const td=document.createElement("td");td.textContent=v??"—";tr.append(td);
     }return tr;
   });
   if(!nodes.length){const tr=document.createElement("tr"),td=document.createElement("td");td.colSpan=columns.length;td.className="pm-empty";td.textContent=d.config?"No FX in this scope":labels[root.dataset.state]||"Waiting for verified native data";tr.append(td);nodes.push(tr);}
   body.replaceChildren(...nodes);
 }
 function renderAssistant(){
   const host=q("[data-pm-assistant]"),p=assistant,d=data||{},lines=[];
   if(d.nativeLatencyPlanValid===true){
     const label=x=>x===true?"independent / live-first":x===false?"aligned":"unavailable";
     const rate=d.config?.rate;
     const range=(a,b)=>rate>0&&Number.isFinite(a)&&Number.isFinite(b)?fmt(a*1000/rate,2)+(a!==b?"–"+fmt(b*1000/rate,2):"")+" ms":"—";
     lines.push("Accepted MAIN: "+label(d.nativeLatencyPlanMainIndependent)+" · "+range(d.nativeLatencyPlanMainEarliestSamples,d.nativeLatencyPlanAlignedSamples));
     if(d.nativeLatencyPlanHasMonitor===true)lines.push("Accepted MONITOR: "+label(d.nativeLatencyPlanMonitorIndependent)+" · "+range(d.nativeLatencyPlanMonitorEarliestSamples,d.nativeLatencyPlanMonitorOutputSamples));
   }
   if(p?.headroom)lines.push("Recent render: P99 "+p.headroom.p99+" · headroom "+p.headroom.margin);
   if(p?.fxPeak)lines.push("Historical FX peak: "+p.fxPeak.name+" · "+p.fxPeak.percent+" of period");
   if(p?.correlation)lines.push("Late callbacks: "+p.correlation.withinLate+" after in-budget / "+p.correlation.overLate+" after over-budget");
   for(const r of p?.reviews||[])lines.push(r.name+" · "+r.action);
   for(const r of p?.recommendations||[])lines.push(r);
   if(Number.isFinite(d.availableRam))lines.push("Available system RAM: "+fmt(d.availableRam,0)+" MiB");
   if(!lines.length)lines.push("No verified advisory evidence.");
   host.replaceChildren(...lines.map(v=>{const p=document.createElement("p");p.textContent=v;return p;}));
 }
 function accept(m){
   if(closed||!m?.requestId)return;
   const s=m.state;
   if(m.requestId===completed){
     if(!copyPending||!["COPIED","COPY_FAILED","UNAVAILABLE"].includes(s))return;
     stopBenchmarkTimeout();copyPending=false;terminalNotice="";data=retained;
     state(s==="UNAVAILABLE"?"COPY_FAILED":s);paint();return;
   }
   if(m.requestId!==request)return; // native request identity owns the lifecycle
   if(["BASELINE","COLLECTING","OBSERVING"].includes(s)){
     if(m.data&&Array.isArray(m.data.rows))data=m.data;
     state(s);paint();renderAssistant();return;
   }
   if(s==="COMPLETE"&&Array.isArray(m.data?.rows)&&m.data?.callback?.calls>0){
     stopBenchmarkTimeout();resultKind=mode==="benchmark"?"benchmark":"record";
     completed=m.requestId;request="";copyPending=finishPending=false;mode="inactive";
     retained=data=m.data;terminalNotice="";state(s);paint();renderAssistant();return;
   }
   // A failed/cancelled attempt cannot overwrite the previous native receipt.
   restoreReport(s==="COMPLETE"?"NO_SAMPLES":s);
 }
 function close(){if(closed)return;closed=true;cancelActive();if(completed)send("performanceStop",completed);completed="";copyPending=false;root.remove();options.close();}
 q("[data-perf-close]").onclick=close;
 q("[data-perf-live]").onclick=()=>start(false);
 q("[data-perf-bench]").onclick=()=>start(true);
 q("[data-perf-stop]").onclick=()=>{if(mode!=="live"||finishPending||!request)return;finishPending=true;paint();send("performanceFinish",request);};
 q("[data-perf-cancel]").onclick=()=>{if(mode==="inactive")return;cancelActive();restoreReport("STOPPED");};
 q("[data-perf-copy]").onclick=()=>{const id=completed;if(!id||copyPending||mode!=="inactive")return;copyPending=true;terminalNotice="";paint();
   benchmarkTimeout=setTimeout(()=>{if(closed||!copyPending||completed!==id)return;copyPending=false;state("COPY_FAILED");paint();},5000);
   send("performanceCopy",id);};
 function selectScope(t){
   const key=JSON.stringify([t?.workspaceGeneration??"",t?.channelId||"",t?.instanceId||""]);
   if(scopeKey===key)return;
   scopeKey=key;target={channelId:t?.channelId||"",instanceId:t?.instanceId||""};
   // Scope is the NEXT requested target. Native owns the admitted job;
   // a snapshot/desktop scope update must not cancel or restart it.
   if(mode==="inactive"&&!completed&&!terminalNotice)state("INACTIVE");
   paint();renderAssistant();
 }
 q("[data-perf-all]").onclick=()=>selectScope({});
 for(const b of root.querySelectorAll("[data-perf-sort]"))b.onclick=()=>{const next=b.dataset.perfSort;direction=sort===next?-direction:["name","channel","state"].includes(next)?1:-1;sort=next;paint();};
 root.addEventListener("keydown",e=>{if(e.key==="Escape"){e.stopPropagation();close();}});
 const header=q(".pm-head");
 header.addEventListener("pointerdown",e=>{
   if(e.button!==0||e.target.closest("button"))return;
   e.preventDefault();if(options.drag){options.drag();return;}
   const rect=root.getBoundingClientRect(),dx=e.clientX-rect.left,dy=e.clientY-rect.top;
   header.setPointerCapture(e.pointerId);
   const move=m=>{root.style.left=Math.max(0,Math.min(innerWidth-96,m.clientX-dx))+"px";root.style.top=Math.max(0,Math.min(innerHeight-34,m.clientY-dy))+"px";};
   const end=()=>{header.removeEventListener("pointermove",move);header.removeEventListener("pointerup",end);header.removeEventListener("pointercancel",end);};
   header.addEventListener("pointermove",move);header.addEventListener("pointerup",end);header.addEventListener("pointercancel",end);
 });
 paint();renderAssistant();
 return {accept,assistant(p){assistant=p;renderAssistant();},scope:selectScope,close};
}
window.ArSonPerformanceMonitor=Object.freeze({mount});
if(document.documentElement.dataset.armixPerformanceWindow==="true"){
 const backend=window.__JUCE__?.backend;if(!backend)return;
 let view=null;
 backend.addEventListener("arMixPerformanceWindowScope",message=>{
   if(!view)view=mount(document.body,{desktop:true,send:cmd=>backend.emitEvent("arMixPerformanceWindowIntent",cmd),close(){view=null;backend.emitEvent("arMixPerformanceWindowHide",{});},drag(){backend.emitEvent("arMixPerformanceWindowDrag",{});}});
   view.scope(message?.detail??message);
 });
 backend.addEventListener("arMixPerformanceCheck",message=>view?.accept(message?.detail??message));
 backend.addEventListener("arMixPerformanceAssistant",message=>view?.assistant(message?.detail??message));
 backend.addEventListener("arMixPerformanceWindowCloseRequest",()=>view?.close());
 backend.emitEvent("arMixPerformanceWindowReady",{});
}
})();
