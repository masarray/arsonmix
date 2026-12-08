#!/usr/bin/env python3
"""Stage the EXACT ONE approved /preview/ Pages GUI into native JUCE WebView2.

Calls scripts/build_pages.py to generate the *same* published index.html and
assets. There is no second HTML/CSS assembler, cloned GUI, or alternate skin.
A nonvisual bridge JS and fail-closed native intent hooks are the only additions.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import mimetypes
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from importlib.util import module_from_spec, spec_from_file_location
# Both CLI execution and importlib-based native source contracts load this file.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from compose_idle_mixer import without_mixer_tooltips
from stage_keycontrol_native import stage_keycontrol

ROOT = Path(__file__).resolve().parents[1]
CANONICAL = ROOT / "site" / "preview-v2"
NATIVE_ADAPTER = ROOT / "web" / "approved-native-bridge.js"
ADAPTER_MARKER = ('<script defer src="assets/approved-native-contract.js"></script>\n'
                  '<script defer src="assets/approved-device-view-model.js"></script>\n'
                  '<script defer src="assets/approved-channel-strip-view-model.js"></script>\n'
                  '<script defer src="assets/approved-fx-rack-view-model.js"></script>\n'
                  '<script defer src="assets/approved-wire-view-model.js"></script>\n'
                  '<script defer src="assets/performance-monitor.js"></script>\n'
                  '<script defer src="assets/approved-native-bridge.js"></script>\n'
                  '<script defer src="assets/anti-noiz-native.js"></script>\n'
                  '<script defer src="assets/enhancer-native.js"></script>\n'
                  '<script defer src="assets/keycontrol-native-host.js"></script>\n'
                  '<script defer src="assets/mixer-native-limiter.js"></script>\n'
                  '<script defer src="assets/midi-view-model.js"></script>\n'
                  '<script defer src="assets/midi-manager.js"></script>\n'
                  '<script defer src="assets/approved-native-midi-learn.js"></script>\n'
                  '<script defer src="assets/approved-native-context-menu.js"></script>\n'
                  '<script defer src="assets/approved-native-legal.js"></script>\n')
SCHEMA = "arsonmix.approved-native-pages-bundle.v2"


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def build_public_pages(destination: Path) -> Path:
    """Call the ONE authoritative Pages assembler; never duplicate its CSS/JS rules."""
    result = subprocess.run(
        [sys.executable, "-X", "utf8", str(ROOT / "scripts" / "build_pages.py"),
         "--out", str(destination), "--sha", "native-source-check",
         "--branch", "native-approved-gui"],
        cwd=ROOT, capture_output=True, encoding="utf-8", errors="replace",
    )
    if result.returncode:
        detail = (result.stderr or result.stdout).strip()
        raise RuntimeError(f"Pages assembler exited with status {result.returncode}: {detail}")
    public = destination / "preview"
    data = json.loads((public / "build.json").read_text("utf-8"))
    if data.get("kind") != "APPROVED_SINGLE_GUI" or data.get("canonical_url") != "/preview/":
        raise ValueError("Pages build is not the user-approved single /preview/ GUI")
    if not (public / "index.html").is_file():
        raise ValueError("Pages assembler did not generate the approved HTML")
    return public


def accepted_pages_html() -> str:
    with tempfile.TemporaryDirectory(prefix="armix-pages-source-") as tmp:
        return (build_public_pages(Path(tmp) / "public") / "index.html").read_text("utf-8")


# Native-only event seam: preserve the public visual hierarchy and DOM while
# injecting verified JUCE controls. Every anchor is fail-closed and reversible;
# no divergent layout, fake PCM, or duplicate HTML skin.
NATIVE_EVENT_HOOKS = (
    # The mixer shell must remain visible even with zero audio endpoints or
    # before the first accepted roster. Native control intents are still
    # fenced by the bridge's authoritative ACK/readback; no mock PCM runs.
    ("Mixer · Reference Session", "Mixer · Native Session"),
    ("Interactive visual reference. Changes are local to this mockup.", "Preparing native mixer…"),
    ("SIMULATED METERS · NO REAL AUDIO", "NATIVE AUDIO"),
    # Shared UI fader law, tick calibration and detent live in approved Pages;
    # native keeps EXACTLY the same visual/interaction geometry.
    # Only the compiled Windows WebView gets verified native driver inputs.
    # Public /preview/ continues to show its labeled simulated reference.
    ("const channelOptions=(t,type)=>{\n",
     "const channelOptions=(t,type)=>{\n"
     " if(type==='external'&&window.__JUCE__?.backend)\n"
     "  return window.__ARMIX_NATIVE_M2__?.externalChoices?.(t)||['None'];\n"
     " if(type==='input'&&window.__JUCE__?.backend)\n"
     "  return window.__ARMIX_NATIVE_M2__?.inputChoices?.(t)||['None'];\n"
     " if(type==='output'&&window.__JUCE__?.backend)\n"
     "  return window.__ARMIX_NATIVE_M2__?.outputChoices?.(t)||[t.output];\n"),
    # Rehydrate the MAIN MON selector synchronously after every strip rebuild.
    # A view/bank/SOF change must never wait for the next hardware telemetry.
    (" masterEl.innerHTML=strip(master);\n",
     " masterEl.innerHTML=strip(master);\n"
     " window.__ARMIX_NATIVE_M2__?.paintMainMonitor?.();\n"),
    (" old.replaceWith(updated);\n",
     " old.replaceWith(updated);\n"
     " if(t.kind==='master')window.__ARMIX_NATIVE_M2__?.paintMainMonitor?.();\n"),
    ("function replugWireEdge(sourceId,oldDestId,nextDestId){\n",
     "function replugWireEdge(sourceId,oldDestId,nextDestId,releasePoint,movingEdgeId){\n"
     " if(window.__JUCE__?.backend && releasePoint!==undefined){\n"
     "  window.__ARMIX_NATIVE_M2__?.consumeNativeWireReplug?.("
     "sourceId,oldDestId,nextDestId,releasePoint,movingEdgeId);\n"
     "  return false; // Gesture: native ACK+readback, never demo mutation.\n"
     " }\n"
     " // Workspace Remove (no pointer) continues into native wireGraphCommit.\n"),
    ("function wireGraphCommit(ops,{record=true}={}){\n",
     "function wireGraphCommit(ops,{record=true}={}){\n"
     " if(window.__JUCE__?.backend){window.__ARMIX_NATIVE_M2__?.consumeWire?.(ops);return false;}\n"),
    ("function wireWsUndo(){\n",
     "function wireWsUndo(){\n"
     " if(window.__JUCE__?.backend){window.__ARMIX_NATIVE_M2__?.consumeUndo?.();return false;}\n"),
    ("function handleField(event){\n",
     "function handleField(event){\n"
     " if(window.__JUCE__?.backend){window.__ARMIX_NATIVE_M2__?.consumeField?.(event);return;}\n"),
    # Native-only: the SAME original quick picker/manager owns the UI.
    # Only insertion leaves the demo reducer and goes to JUCE's actual VST3
    # graph; never mark a browser insert as loaded.
    ("function applyChannelIdentity(){\n",
     "function applyChannelIdentity(){\n"
     " if(window.__JUCE__?.backend&&!window.__ARMIX_NATIVE_M2__?.applyIdentity?.())return;\n"),
    ("function insertCatalogPlugin(id){\n",
     "function insertCatalogPlugin(id){\n"
     " if(window.__JUCE__?.backend){window.__ARMIX_NATIVE_M2__?.insertPlugin?.(id,activeFxTarget);return;}\n"),
    (" if(a==='wireExpand'){document.querySelector('.section-rail",
     " if(window.__JUCE__?.backend&&!window.__ARMIX_NATIVE_M2__?.enabled)return;\n"
     " if(window.__ARMIX_NATIVE_M2__?.consumeAction?.(t,a,btn))return;\n"
     " if(a==='wireExpand'){document.querySelector('.section-rail"),
    ("document.querySelector('.console-body').addEventListener('dblclick',e=>{\n"
     " const t=findTrack(e.target);if(!t)return;\n",
     "document.querySelector('.console-body').addEventListener('dblclick',e=>{\n"
     " const t=findTrack(e.target);if(!t)return;\n"
     " if(window.__JUCE__?.backend&&!window.__ARMIX_NATIVE_M2__?.enabled)return;\n"
     " if(window.__ARMIX_NATIVE_M2__?.consumeDoubleClick?.(e,t))return;\n"),
    # Native-only: prevent keyboard FX moves from mutating demo inserts in JUCE.
    ("function fxNativeTransactionRequired(){\n",
     "function fxNativeTransactionRequired(){\n"
     " if(window.__JUCE__?.backend)return true;\n"),
    # V60 source sends the final change through handleField() exactly once
    # on pointer release. The existing native-only handleField interception
    # below/above takes that committed target to the ACK/readback dispatcher.
    # Do NOT install a second synthetic pointerup native event.
    # Stage B: retain the approved exact V51 portrait meter gradient/peak hold
    # and dBFS calibration. Only elide redundant WebView2 style mutations:
    # these are authoritative native telemetry writes, NOT simulated signal.
    # The ORIGINAL Pages model and CSS are untouched; native_html is exactly
    # reversible by public_from_native, and no new stylesheet is loaded.
    ("const meterPeakHolds=new Map();\n",
     "const meterPeakHolds=new Map();\n"
     "const nativeMeterPainted=new WeakMap(); // native only, freed with detached fills\n"),
    (" const litPx=Math.min(geometry.height,steps*METER_STEP_PX);\n"
     " fill.style.setProperty('--lit',(100*litPx/geometry.height)+'%');\n",
     " const litPx=Math.min(geometry.height,steps*METER_STEP_PX);\n"
     " let painted=nativeMeterPainted.get(fill);\n"
     " if(!painted){painted={marker:lane.querySelector('.meter-peak-hold')};nativeMeterPainted.set(fill,painted);}\n"
     " const lit=(100*litPx/geometry.height)+'%';\n"
     " if(painted.lit!==lit){fill.style.setProperty('--lit',lit);painted.lit=lit;}\n"),
    (" const marker=lane.querySelector('.meter-peak-hold');\n"
     " if(marker){\n"
     "  marker.style.opacity=peak.steps>0?'1':'0';\n",
     " const marker=painted.marker;\n"
     " if(marker){\n"
     "  const opacity=peak.steps>0?'1':'0';\n"
     "  if(painted.opacity!==opacity){marker.style.opacity=opacity;painted.opacity=opacity;}\n"),
    ("  marker.style.setProperty('--peak-extent',extent+'px');\n",
     "  const peakExtent=extent+'px';\n"
     "  if(painted.peakExtent!==peakExtent){marker.style.setProperty('--peak-extent',peakExtent);painted.peakExtent=peakExtent;}\n"),
    # Direct clear must invalidate the cached style values as well as the
    # hold, otherwise the same measured level after a lease change is lost.
    ("clearMeter:(fill,key)=>{meterPeakHolds.delete(key);if(fill){",
     "clearMeter:(fill,key)=>{meterPeakHolds.delete(key);if(fill){nativeMeterPainted.delete(fill);"),
    # Stage B: WIRE idle pointer proximity still works, but avoid forcing a
    # synchronous layout read for *every mousemove* while a 12 Hz snapshot
    # updates native meters. Bound geometry age and invalidate on scroll/resize.
    ("let nearWireOut=null;\n",
     "let nearWireOut=null;\n"
     "let nativeWireBounds=new WeakMap();\n"
     "window.addEventListener('resize',()=>{nativeWireBounds=new WeakMap();},{passive:true});\n"
     "window.addEventListener('scroll',()=>{nativeWireBounds=new WeakMap();},true);\n"),
    (" let out=tray?.querySelector('.wire-node-out:not(:disabled)')||null;\n"
     " if(out){\n"
     "  const r=out.getBoundingClientRect();\n",
     " let out=tray?.querySelector('.wire-node-out:not(:disabled)')||null;\n"
     " if(out){\n"
     "  const now=performance.now();\n"
     "  let box=nativeWireBounds.get(out);\n"
     "  if(!box||now-box.at>=120){box={at:now,rect:out.getBoundingClientRect()};nativeWireBounds.set(out,box);}\n"
     "  const r=box.rect;\n"),
    # Native WebView2 only: expose the original Pages IIFE model to the thin
    # bridge. No second renderer/state reducer, no change to public /preview/.
    ("restorePluginPreferences();init();\n})();",
     "let verifiedM4WireSignature='',verifiedM4WireDirty=false;\n"
     "window.__ARMIX_NATIVE_SCOPE__=Object.freeze({\n"
     " get tracks(){return tracks;},get master(){return master;},\n"
     " get wireEdges(){return wireEdges;}, // native read-only UI edge identity\n"
     " get sofEnabled(){return sofEnabled;},get sofTarget(){return sofTarget;},\n"
     " get sofTargetId(){return sofTargetId;},toggleSof,\n"
     " get selectedWireEdgeId(){return selectedWireEdgeId;},\n"
     " get wireGainDragging(){return !!sendKnobDrag;},paintWireKnob,\n"
     " syncNativeWireGains(rows){\n"
     "  for(const row of rows){\n"
     "   const edge=wireEdges.find(e=>e.id===row.id&&e.enabled);\n"
     "   if(!edge||!Number.isFinite(row.levelDb))continue;\n"
     "   if(edge.kind!=='primary')edge.levelDb=row.levelDb;\n"
     "   const input=document.querySelector('.wire-gain[data-wire-id=\"'+edge.id+'\"]');\n"
     "   if(input&&input!==sendKnobDrag?.input&&!row.pending){\n"
     "    input.value=String(row.levelDb);paintWireKnob(input,row.levelDb);\n"
     "   }\n"
     "   // Inspector LCD follows independent accepted native PCM readback,\n"
     "   // not a speculative range input. No strip or inspector rerender.\n"
     "   const ws=document.getElementById('wireWsGain');\n"
     "   if(ws?.dataset.wsGain===String(edge.id)&&!row.pending){\n"
     "    if(document.activeElement!==ws)ws.value=String(row.levelDb);\n"
     "    const value=document.getElementById('wireWsGainText');\n"
     "    if(value)value.textContent=(edge.kind==='primary'?'CH LEVEL · ':'')+row.levelDb+' dB';\n"
     "   }\n"
     "  }\n"
     " },\n"
     " rollbackNativeWireInspector(rows){\n"
     "  const gain=document.getElementById('wireWsGain');\n"
     "  const text=document.getElementById('wireWsGainText');\n"
     "  // Rejection/expiry has no new PCM snapshot. Restore the last admitted\n"
     "  // readback in-place rather than leaving a forever-PENDING inspector.\n"
     "  if(!gain||!text?.textContent?.startsWith('PENDING · '))return false;\n"
     "  const id=Number(gain.dataset.wsGain);\n"
     "  const edge=wireEdges.find(e=>e.id===id&&e.enabled);\n"
     "  const row=Array.isArray(rows)?rows.find(r=>r.id===id&&Number.isFinite(r.levelDb)):null;\n"
     "  if(!edge||!row){gain.disabled=true;text.textContent='SEND UNAVAILABLE';return true;}\n"
     "  edge.levelDb=row.levelDb;\n"
     "  gain.value=String(row.levelDb); // same focused input, no DOM replacement\n"
     "  text.textContent='UNCHANGED · '+row.levelDb+' dB';\n"
     "  return true;\n"
     " },\n"
     " syncVerifiedM4Wires(rows,ids){\n"
     "  if(!Array.isArray(rows)||rows.length!==10||!Array.isArray(ids)||ids.length!==10)\n"
     "   return false;\n"
     "  const tracksById=new Map(tracks.filter(t=>t.kind==='audio').map(t=>[t.id,t]));\n"
     "  if(new Set(ids).size!==10||ids.some(id=>!tracksById.has(id))||\n"
     "     rows.some(r=>!r||typeof r.main!=='boolean'))return false;\n"
     "  const next=[];\n"
     "  for(let i=0;i<10;i++)if(rows[i].main){\n"
     "   const prior=wireEdges.find(e=>e.enabled&&e.kind==='primary'&&\n"
     "     e.sourceId===ids[i]&&e.destId===master.id);\n"
     "   next.push(prior||{id:nextWireId++,sourceId:ids[i],destId:master.id,\n"
     "     kind:'primary',mode:'postFader',enabled:true,levelDb:0});\n"
     "  }\n"
     "  const sig=rows.map((r,i)=>r.main?String(ids[i]):'').join('|');\n"
     "  if(sig!==verifiedM4WireSignature || wireEdges.length!==next.length ||\n"
     "     next.some((e,i)=>wireEdges[i]!==e)){\n"
     "   wireEdges=next;verifiedM4WireSignature=sig;verifiedM4WireDirty=true;\n"
     "   if(selectedWireEdgeId!==null&&!wireEdges.some(e=>e.id===selectedWireEdgeId))\n"
     "    selectedWireEdgeId=null;\n"
     "   syncWireOutputProjection();\n"
     "  }\n"
     "  if(verifiedM4WireDirty&&!wireGesture&&!faderGesture&&\n"
     "     !document.activeElement?.matches?.('.strip select')){\n"
     "   verifiedM4WireDirty=false;refreshWireRoutingNodes();\n"
     "  }\n"
     "  return true;\n"
     " },\n"
     " make,render,findTrack,displayMeterDbfs,revealTrack,\n"
     " releaseLimiterMeter(fill,key){const lane=fill?.parentElement;if(lane){meterObserver?.unobserve(lane);meterGeometry.delete(lane);}meterPeakHolds.delete(key);},\n"
     " openChannelIdentity,closeChannelIdentity,\n"
     " get identityTrackId(){return identityTrackId;},\n"
     " get identityColor(){return identityColor;},get identityIcon(){return identityIcon;},\n"
     " refreshStrip,syncFaderVisual,faderVisualNeedsSync,openFastPicker,openPluginBrowser,\n"
     " get activeFaderId(){return faderGesture?Number(faderGesture.input.closest('.strip')?.dataset.id):-1;},\n"
     " cancelNativeSessionGestures(){\n"
     "  const f=faderGesture,g=gainDialGesture,w=wireGesture;\n"
     "  faderGesture=null;gainDialGesture=null;wireGesture=null;\n"
     "  if(f?.box?.hasPointerCapture?.(f.pointerId))f.box.releasePointerCapture?.(f.pointerId);\n"
     "  if(g){delete g.input.dataset.gainDragging;if(g.dial?.hasPointerCapture?.(g.id))g.dial.releasePointerCapture?.(g.id);}\n"
     "  if(w){setWireSnapTarget(null);wireSuppressClick=true;consoleBody.classList.remove('wire-dragging');\n"
     "   consoleBody.querySelectorAll('.is-replug-origin,.is-drag-origin').forEach(el=>el.classList.remove('is-replug-origin','is-drag-origin'));\n"
     "   const owner=consoleBody.querySelector('.strip[data-id=\"'+(w.originDestId??w.sourceId)+'\"] '+(w.originDestId!=null?'.wire-node-in':'.wire-node-out'));\n"
     "   if(owner?.hasPointerCapture?.(w.pointerId))owner.releasePointerCapture?.(w.pointerId);}\n"
     "  ++wireMotion.token;wireMotion.key=null;wireMotion.offset=0;stopWireRetraction();\n"
     "  // A project replacement must display MAIN gains, not the previous project send mix.\n"
     "  sofEnabled=false;sofTargetId=null;sofTarget='';\n"
     "  const sof=document.getElementById('sofToggle');sof?.classList.remove('active');sof?.setAttribute('aria-pressed','false');\n"
     "  consoleBody.classList.remove('sends-mode');\n"
     " },\n"
     " setNativeCatalog(rows){\n"
     "  pluginCatalog=rows.filter(x=>x&&typeof x.id==='string'&&typeof x.name==='string').map(x=>({\n"
     "   id:x.id,name:x.name,vendor:x.vendor||'Unknown',category:x.category||'Utility',\n"
     "   format:x.format==='Native'?'Native':'VST3',status:'ready',latencySamples:null,\n"
     "   favorite:!!x.favorite,hidden:x.format!=='Native'&&x.hidden===true}));\n"
     "  const label=document.querySelector('.plugin-disclaimer');\n"
     "  if(label)label.textContent='Native EQ/Compressor/Harmony ready · external VST3 require verified scan';\n"
     "  renderPluginCatalog();renderFastPicker();return pluginCatalog.length;\n"
     " },\n"
     " closeNativePicker(){setFastPicker(false);},\n"
     " colors:COLORS,channelIcons:CHANNEL_ICONS,wireGraph:ArSonWireGraph,\n"
     " allocateWireId(){return nextWireId++;},kickWireSpring,\n"
     " playAcceptedWireSpring(sourceId,destId){\n"
     "  const source=wireSourceTrack(sourceId);\n"
     "  if(!source||wireGesture?.active||!wireFor(sourceId,destId))return;\n"
     "  if(String(sourceId)===wireRetractOverlay?.dataset.wireRetract)stopWireRetraction();\n"
     "  // Select the source only after verified native admission, so the\n"
     "  // original source-focused SVG has the accepted cable geometry.\n"
     "  const key=sourceId+'-'+destId;\n"
     "  if(document.querySelector('.strip[data-id=\\\"'+sourceId+'\\\"]')&&\n"
     "     (!wireMotionGeometry.has(key)||!document.querySelector('#wireLayer path[data-cable-key=\\\"'+key+'\\\"]'))){\n"
     "   if(!source.selected)selectTrack(source);else renderWireRouting();\n"
     "  }\n"
     "  kickWireSpring(sourceId,destId);\n"
     " },\n"
     " animateAcceptedWireRetract:startWireRetraction,\n"
     " installGraph(channels,main,edges){\n"
     "  tracks=channels;master=main;wireEdges=edges;\n"
     "  wireWsHistory=[];selectedWireEdgeId=null;\n"
     "  syncWireOutputProjection();render();\n"
     " },\n"
     " stopDemo(){if(preview)togglePreview();}\n"
     "});\nrestorePluginPreferences();init();\n})();"),
)


# Native-only WIRE Inspector: keep the public /preview/ HTML strictly unchanged.
# These fail-closed exact-source edits are reversed by public_from_native().
# A PRIMARY_OUT is unity, a PARALLEL_SEND can target MAIN, and native edits
# are never accepted by the browser mock before installed PCM readback.
NATIVE_EVENT_HOOKS += (
    (" if(edge&&!isMain){\n  const pct=wireGainPercent(edge.levelDb);\n  controls+='<label class=\"wire-pot is-active\" style=\"--wire-pot-fill:'+\n   escapeHtml(t.color)+';--wire-pct:'+pct+'%;--wire-deg:'+(-135+pct*2.7).toFixed(1)+\n   'deg\" title=\"'+escapeHtml((sender?.name||'Source')+' → '+t.name+' · '+\n   wireDbText(edge.levelDb))+'\"><input class=\"wire-gain\" type=\"range\" min=\"-60\" max=\"6\" step=\"0.1\" value=\"'+\n   edge.levelDb+'\" data-field=\"wireGain\" data-wire-id=\"'+edge.id+\n   '\" style=\"--wire-pct:'+pct+'%\" aria-label=\"Wire send level '+\n   escapeHtml((sender?.name||'Source')+' to '+t.name)+\n   '\"><span class=\"wire-gain-caption\" aria-hidden=\"true\">LVL</span></label>';\n",
     " if(!isMain&&connected){\n  // All arrivals are summed by the receiver's one native PCM channel.\n  // This knob is independent incoming WIRE SUM LEVEL, never a selection-dependent SEND gain.\n  const wireDisplayDb=Math.max(-60,Math.min(6,Number(t.wireSumGainDb)||0));\n  const wireEditable=window.__ARMIX_NATIVE_M2__?.canWireChannelLevel?.(t.id)===true;\n  const pct=wireGainPercent(wireDisplayDb);\n  controls+='<label class=\"wire-pot is-active\" style=\"--wire-pot-fill:'+\n   escapeHtml(t.color)+';--wire-pct:'+pct+'%;--wire-deg:'+(-135+pct*2.7).toFixed(1)+\n   'deg\" title=\"'+escapeHtml(t.name+' · CH LVL after SUM ('+incomingCount+\n   ' incoming) · '+wireDbText(wireDisplayDb))+'\"><input class=\"wire-gain\" type=\"range\" min=\"-60\" max=\"6\" step=\"0.1\" value=\"'+\n   wireDisplayDb+'\" data-field=\"wireChannelLevel\" data-channel-id=\"'+t.id+\n   '\" '+(wireEditable?'':' disabled')+' style=\"--wire-pct:'+pct+'%\" aria-label=\"'+\n   escapeHtml(t.name+' incoming WIRE sum level')+\n   '\"><span class=\"wire-gain-caption\" aria-hidden=\"true\">LVL</span></label>';"),
)

NATIVE_EVENT_HOOKS += (
    (" const tapEditable=!native||(src.nativeTapAvailable===true&&\n  edge?.kind==='send'&&['PRE_FADER','POST_FADER'].includes(edge.nativeTap));\n",
     " const nativePrimaryDb=edge?.kind==='primary'?0:edge?.levelDb;\n const gainEditable=edge&&(!native?edge.kind!=='primary':\n  window.__ARMIX_NATIVE_M2__?.canWireGain?.(edge.id,edge.sourceId)===true);\n const tapEditable=edge&&(!native?edge.kind!=='primary':\n  window.__ARMIX_NATIVE_M2__?.canWireTap?.(edge.id,edge.sourceId)===true);\n"),
    (" const controls=edge?\n  '<div class=\"wire-ws-controls\"><label for=\"wireWsGain\">SEND LEVEL</label>'+\n  '<input type=\"range\" id=\"wireWsGain\" data-ws-gain=\"'+edge.id+'\" min=\"-60\" max=\"6\" step=\"1\" value=\"'+edge.levelDb+'\" '+(dst.kind==='master'?'disabled':'')+'>'+\n  '<span id=\"wireWsGainText\">'+edge.levelDb+' dB</span>'+\n  '<label for=\"wireWsTap\">TAP</label>'+\n  '<select id=\"wireWsTap\" data-ws-tap=\"'+edge.id+'\" '+\n  (edge.kind==='primary'||!tapEditable?'disabled':'')+\n  (native?' title=\"Change this exact SEND tap after native PCM ACK\"':'')+'>'+\n  '<option value=\"send\" '+(tapValue==='send'?'selected':'')+'>'+\n   (native?'POST FADER':'Follow Fader')+'</option>'+\n  '<option value=\"split\" '+(tapValue==='split'?'selected':'')+'>'+\n   (native?'PRE FADER':'Pre FX')+'</option></select>'+\n  '<button type=\"button\" data-ws-remove=\"'+key+'\">'+(wireWsRemoveConfirm===key?'Confirm remove':'Disconnect')+'</button></div>':\n  '<div class=\"wire-ws-controls\"><span>Managed by existing '+escapeHtml(info.kind.toUpperCase())+' routing. No duplicate WIRE edge.</span></div>';\n",
     " const controls=edge?\n  '<div class=\"wire-ws-controls\"><label for=\"wireWsGain\">'+(native&&edge.kind==='primary'&&gainEditable?'CH LEVEL':edge.kind==='primary'?'PRIMARY OUT':'SEND LEVEL')+'</label>'+\n  '<input type=\"range\" id=\"wireWsGain\" data-ws-gain=\"'+edge.id+'\" min=\"-60\" max=\"6\" step=\"1\" value=\"'+nativePrimaryDb+'\" '+\n   (gainEditable?'':'disabled')+' title=\"'+(edge.kind==='primary'?'PRIMARY CH LEVEL · controls source channel fader (WIRE stays unity)':\n     native?'SEND LEVEL · native PCM ACK required':'SEND LEVEL · GUI reference only')+'\">'+\n  '<span id=\"wireWsGainText\">'+(edge.kind==='primary'&&native&&gainEditable?'CH LEVEL · '+nativePrimaryDb+' dB':edge.kind==='primary'?'PRIMARY · UNITY':\n    edge.levelDb+' dB')+'</span>'+\n  '<label for=\"wireWsTap\">TAP</label>'+\n  '<select id=\"wireWsTap\" data-ws-tap=\"'+edge.id+'\" '+\n  (edge.kind==='primary'||!tapEditable?'disabled':'')+\n  (native?' title=\"Change this exact SEND tap after native PCM ACK\"':'')+'>'+\n  '<option value=\"send\" '+(tapValue==='send'?'selected':'')+'>'+\n   (native?'POST FADER':'Follow Fader')+'</option>'+\n  '<option value=\"split\" '+(tapValue==='split'?'selected':'')+'>'+\n   (native?'PRE FADER':'Pre FX')+'</option></select>'+\n  '<button type=\"button\" data-ws-remove=\"'+key+'\">'+(wireWsRemoveConfirm===key?'Confirm remove':'Disconnect')+'</button></div>':\n  '<div class=\"wire-ws-controls\"><span>Managed by existing '+escapeHtml(info.kind.toUpperCase())+' routing. No duplicate WIRE edge.</span></div>';\n"),
    ("document.getElementById('wireWsInspector').addEventListener('input',e=>{\n const gain=e.target.closest?.('[data-ws-gain]');\n if(!gain)return;\n const edge=wireEdges.find(x=>x.id===Number(gain.dataset.wsGain)&&x.enabled);\n if(!edge||edge.destId===master.id)return;\n const amount=Math.max(-60,Math.min(6,Math.round(Number(gain.value)||0)));\n if(!wireGraphCommit([{type:'GAIN',sourceId:edge.sourceId,edgeId:edge.id,\n  levelDb:amount}],{record:false}))return;\n document.getElementById('wireWsGainText').textContent=amount+' dB';\n});\ndocument.getElementById('wireWsInspector').addEventListener('change',e=>{\n const gain=e.target.closest?.('[data-ws-gain]'),tap=e.target.closest?.('[data-ws-tap]');\n if(tap){\n  const edge=wireEdges.find(x=>x.id===Number(tap.dataset.wsTap)&&x.enabled);\n  if(!edge||!wireGraphCommit([{type:'MODE',sourceId:edge.sourceId,edgeId:edge.id,\n   mode:tap.value==='split'?'split':'send'}],{record:false}))return;\n  const owner=wireSourceTrack(edge.sourceId);if(owner)owner.wireTapMode=tap.value==='split'?'split':'send';\n }\n if(gain||tap){\n  wireWsRecord(wireWsEditBefore);wireWsEditBefore=null;render();renderWireWorkspace();\n  say('WIRE inspector accepted · reference graph only');\n }\n});\n\n",
     "document.getElementById('wireWsInspector').addEventListener('input',e=>{\n const gain=e.target.closest?.('[data-ws-gain]');\n if(!gain)return;\n const edge=wireEdges.find(x=>x.id===Number(gain.dataset.wsGain)&&x.enabled);\n if(!edge)return;\n const amount=Math.max(-60,Math.min(6,Math.round(Number(gain.value)||0)));\n if(window.__JUCE__?.backend&&edge.kind==='primary')return; // commit once on change\n if(window.__JUCE__?.backend){\n  if(window.__ARMIX_NATIVE_M2__?.canWireGain?.(edge.id,edge.sourceId)!==true)return;\n  // Coalesce rapid gestures in the existing native control queue. This LCD\n  // shows a pending operation, NEVER a speculative accepted PCM level.\n  window.__ARMIX_NATIVE_M2__?.consumeWire?.([{type:'GAIN',\n   sourceId:edge.sourceId,edgeId:edge.id,levelDb:amount}]);\n  const readout=document.getElementById('wireWsGainText');\n  if(readout)readout.textContent='PENDING · '+amount+' dB';\n  return;\n }\n if(!wireGraphCommit([{type:'GAIN',sourceId:edge.sourceId,edgeId:edge.id,\n  levelDb:amount}],{record:false}))return;\n document.getElementById('wireWsGainText').textContent=amount+' dB';\n});\ndocument.getElementById('wireWsInspector').addEventListener('change',e=>{\n const gain=e.target.closest?.('[data-ws-gain]'),tap=e.target.closest?.('[data-ws-tap]');\n if(window.__JUCE__?.backend){\n  if(gain){\n   const edge=wireEdges.find(x=>x.id===Number(gain.dataset.wsGain)&&x.enabled);\n   if(edge&&window.__ARMIX_NATIVE_M2__?.canWireGain?.(edge.id,edge.sourceId)===true){\n    // Keyboard-only range change may not have emitted 'input'.\n    window.__ARMIX_NATIVE_M2__?.consumeWire?.([{type:'GAIN',sourceId:edge.sourceId,\n     edgeId:edge.id,levelDb:Math.max(-60,Math.min(6,Math.round(Number(gain.value)||0)))}]);\n   }\n  }\n  if(tap){\n   const edge=wireEdges.find(x=>x.id===Number(tap.dataset.wsTap)&&x.enabled);\n   const requested=tap.value==='split'?'split':'send';\n   // Restore the accepted selector position immediately. An independent\n   // structural readback will move it after the engine actually publishes.\n   tap.value=edge?.nativeTap==='PRE_FADER'?'split':'send';\n   if(edge&&window.__ARMIX_NATIVE_M2__?.canWireTap?.(edge.id,edge.sourceId)===true){\n    window.__ARMIX_NATIVE_M2__?.consumeWire?.([{type:'MODE',sourceId:edge.sourceId,\n     edgeId:edge.id,mode:requested}]);\n    say('WIRE tap requested · awaiting accepted native PCM readback');\n   }else say('WIRE tap unavailable · native graph or EdgeId changed');\n  }\n  wireWsEditBefore=null;return; // native owns state; no demo undo or full repaint\n }\n if(tap){\n  const edge=wireEdges.find(x=>x.id===Number(tap.dataset.wsTap)&&x.enabled);\n  if(!edge||!wireGraphCommit([{type:'MODE',sourceId:edge.sourceId,edgeId:edge.id,\n   mode:tap.value==='split'?'split':'send'}],{record:false}))return;\n  const owner=wireSourceTrack(edge.sourceId);if(owner)owner.wireTapMode=tap.value==='split'?'split':'send';\n }\n if(gain||tap){\n  wireWsRecord(wireWsEditBefore);wireWsEditBefore=null;render();renderWireWorkspace();\n  say('WIRE inspector accepted · reference graph only');\n }\n});\n\n"),
)



# Native catalogue wording is an exact reversible edit, never a Pages patch.
NATIVE_EVENT_HOOKS += (
    ('<option value="hidden">Hidden</option>', '<option value="hidden">Removed VST3</option>'),
    ("(p.hidden?'Show':'Hide')", "(p.hidden?'Restore to list':'Remove from list')"),
)

def native_html(approved: str | None = None) -> str:
    original = accepted_pages_html() if approved is None else approved
    newline = "\r\n" if "\r\n" in original else "\n"
    html = original.replace("\r\n", "\n")
    if html.count("</body>") != 1 or ADAPTER_MARKER in html:
        raise ValueError("Approved Pages must have exactly one body and no prior native injection")
    for raw_before, raw_after in NATIVE_EVENT_HOOKS:
        before, after = map(without_mixer_tooltips, (raw_before, raw_after))
        if html.count(before) != 1 or after in html:
            raise ValueError("Native-only M2 control hook anchor drift: " + before[:55])
        html = html.replace(before, after, 1)
    html = html.replace("</body>", ADAPTER_MARKER + "\n</body>")
    return html.replace("\n", newline)


def public_from_native(native: str) -> str:
    """Reconstruct original public Pages HTML byte-for-byte from the native source."""
    newline = "\r\n" if "\r\n" in native else "\n"
    html = native.replace("\r\n", "\n")
    if html.count(ADAPTER_MARKER + "\n") != 1:
        raise ValueError("Native adapter marker missing or duplicated")
    html = html.replace(ADAPTER_MARKER + "\n", "", 1)
    for raw_before, raw_after in reversed(NATIVE_EVENT_HOOKS):
        before, after = map(without_mixer_tooltips, (raw_before, raw_after))
        if html.count(after) != 1:
            raise ValueError("Native-only M2 control hook missing or duplicated")
        html = html.replace(after, before, 1)
    return html.replace("\n", newline)



def floating_fx_html() -> str:
    """Native-only WINDOW frame, not another public product GUI.

    It imports exactly the already approved Pages CSS and the six native
    editor modules from /preview/; JUCE remains the sole PCM/VST authority.
    Only the selected editor module is loaded on demand by its micro-bridge.
    """
    return """<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ArSonMix · Floating FX</title>
<link rel="stylesheet" href="assets/arsonmix-approved-runtime.css">
<style>
html,body{margin:0;padding:0;width:100%;height:100%;overflow:hidden;
 background:#101921;color:#e5f6fc}
#fxWindowStatus{position:fixed;left:20px;top:20px;font:12px sans-serif;color:#8fcfe1}
#fxWindowBody #fxWindowAbort{position:fixed!important;right:10px;top:7px}
#fxWindowBody #fxWindowAbort[hidden]{display:none!important}
/* Popup HWND itself moves beyond the mixer; DO NOT drag a second fake
   window inside the child WebView's clipped compositing rectangle. */
body :is(#mxNativePeq,#mxNativeComp,#mxNativeDucker,#mxNativeGeq31,#mxNativeHarmony,
 #mxNativeVocalThrow,#mxNativeSonKu){left:0!important;top:0!important}
</style>
<script defer src="assets/approved-native-contract.js"></script>
<script defer src="assets/mixer-builtin-fx-gesture.js"></script>
<script defer src="assets/mixer-builtin-fx-preset-bar.js"></script>
<script defer src="assets/approved-floating-fx-bridge.js"></script>
</head><body id="fxWindowBody"><output id="fxWindowStatus" role="status">Loading owned FX editor…</output>
<button id="fxWindowAbort" class="armix-floating-close" type="button"
 aria-label="Close unavailable FX editor"></button></body></html>
"""


def floating_player_html() -> str:
    """Native-only surface: reuse the approved Player loader and compiled CSS."""
    return """<!doctype html>
<html lang="en" data-armix-player-window="true"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ArSon Player</title>
<link rel="stylesheet" href="assets/arsonmix-approved-runtime.css">
<style>
html,body{margin:0;padding:0;width:100%;height:100%;overflow:hidden;background:#101921}
html[data-armix-player-window] .app{display:contents!important}
html[data-armix-player-window] .command-bar,html[data-armix-player-window] #playerMini{display:none!important}
html[data-armix-player-window] #arsonPlayer{position:fixed!important;inset:0!important;width:100%!important;height:100%!important;margin:0!important;transform:none!important;max-width:none!important;max-height:none!important;box-shadow:none!important}
#playerWindowAbort{position:fixed;right:8px;top:8px;z-index:10000;color:#e0f4fa;background:#263e4b;border:1px solid #526977;border-radius:4px;padding:6px}
#playerWindowAbort[hidden]{display:none!important}
</style>
<script defer src="assets/mixer-contextual-buttons.js"></script>
</head><body><div class="app"><div class="command-bar" hidden><button id="pluginsButton" type="button">Plugins</button></div></div>
<button id="playerWindowAbort" type="button" onclick="window.__JUCE__?.backend?.emitEvent('arMixPlayerWindowHide',{})">Close Player</button>
</body></html>
"""


def safe_symbol(filename: str) -> str:
    # JUCE 8 BinaryData: 'mixer-control-keys.css' -> 'mixercontrolkeys_css'
    stem, ext = filename.rsplit(".", 1)
    return re.sub(r"[^A-Za-z0-9_]", "", stem).replace("_", "") + "_" + re.sub(r"[^A-Za-z0-9]", "", ext)


def resource_header(files: list[Path], root: Path) -> str:
    identifiers = {}
    lines = [
        "// Generated from scripts/build_pages.py /preview/. DO NOT EDIT.",
        "// Only the approved Pages renderer; NO legacy web/index or console-native UI.",
        "#pragma once",
        "inline bool resolveApprovedGuiResource(const juce::String& request,",
        "                                       const char*& data, int& size, juce::String& mime)",
        "{",
        '    const auto path = request.upToFirstOccurrenceOf("?", false, false);',
    ]
    for file in files:
        uri = "/" + file.relative_to(root).as_posix()
        sym = safe_symbol(file.name)
        if sym in identifiers:
            raise ValueError(f"JUCE symbol collision: {sym}: {identifiers[sym]}, {uri}")
        identifiers[sym] = uri
        mime = mimetypes.guess_type(file.name)[0] or "application/octet-stream"
        if file.suffix == ".js":
            mime = "text/javascript"
        elif file.suffix == ".css":
            mime = "text/css"
        elif file.suffix == ".woff2":
            mime = "font/woff2"
        condition = '(path == "/" || path == "/index.html")' if uri == "/index.html" else f"(path == {json.dumps(uri)})"
        lines.extend([
            f"    if {condition}",
            "    {",
            f"        data = BinaryData::{sym};",
            f"        size = BinaryData::{sym}Size;",
            f"        mime = {json.dumps(mime)};",
            "        return true;",
            "    }",
        ])
    return "\n".join([*lines, "    return false;", "}", ""])


def stage(out: Path) -> dict:
    out = out.resolve()
    if out in (ROOT, ROOT / "site", ROOT / "web", CANONICAL) or (out / ".git").exists():
        raise ValueError(f"Unsafe bundle destination: {out}")
    with tempfile.TemporaryDirectory(prefix="armix-native-pages-") as tmp:
        pages = build_public_pages(Path(tmp) / "public")
        approved = (pages / "index.html").read_bytes()
        if out.exists():
            shutil.rmtree(out)
        out.mkdir(parents=True)
        shutil.copytree(pages / "assets", out / "assets")
        # Immutable owner-approved KeyControl V6.1. Included in the manifest,
        # JUCE BinaryData and EXE byte verifier; no operator registration yet.
        stage_keycontrol(ROOT / "tools/key-control/web/ArSonMix_KeyControl_V6.html",
                         out / "assets")
        shutil.copy2(NATIVE_ADAPTER, out / "assets" / "approved-native-bridge.js")
        # Native monitor shares its renderer with the assembled browser fallback.
        for name in ("performance-monitor.js", "performance-monitor.css", "performance-window.html"):
            shutil.copy2(ROOT / "web" / name, out / "assets" / name)
        # Native-only MIDI presentation; never install or simulate a host in public Pages.
        for name in ("midi-view-model.js", "midi-manager.js", "midi-manager.css", "midi-window.js", "midi-window.html"):
            shutil.copy2(CANONICAL / "assets" / name, out / "assets" / name)
        shutil.copy2(ROOT / "web" / "approved-native-midi-learn.js",
                     out / "assets" / "approved-native-midi-learn.js")
        shutil.copy2(ROOT / "web" / "approved-native-context-menu.js",
                     out / "assets" / "approved-native-context-menu.js")
        shutil.copy2(ROOT / "web" / "approved-native-legal.js",
                     out / "assets" / "approved-native-legal.js")
        shutil.copy2(ROOT / "web" / "approved-native-contract.js",
                     out / "assets" / "approved-native-contract.js")
        shutil.copy2(ROOT / "web" / "approved-device-view-model.js",
                     out / "assets" / "approved-device-view-model.js")
        shutil.copy2(ROOT / "web" / "approved-channel-strip-view-model.js",
                     out / "assets" / "approved-channel-strip-view-model.js")
        shutil.copy2(ROOT / "web" / "approved-fx-rack-view-model.js",
                     out / "assets" / "approved-fx-rack-view-model.js")
        shutil.copy2(ROOT / "web" / "approved-wire-view-model.js",
                     out / "assets" / "approved-wire-view-model.js")
        shutil.copy2(ROOT / "web" / "approved-floating-fx-bridge.js",
                     out / "assets" / "approved-floating-fx-bridge.js")
        # Project the original meter CSS owner onto the Limiter instrument only.
        # Existing mixer selectors/geometry remain byte-identical; no fake strip wrappers.
        meter = (CANONICAL / "assets" / "mixer-meter-display.css").read_text("utf-8")
        meter = re.sub(r"\.console-body(?:\[data-density=\"compact\"\])?(?: \.strip)?", "#mxNativeLimiter", meter)
        meter = re.sub(r"(?m)^(\.meter-box|\.meter-lane|\.meter-fill)", r"#mxNativeLimiter \1", meter)
        # Keep exactly one compiled shared Pages stylesheet. The meter projection
        # belongs inside the existing native-only Limiter style, in the original
        # cascade order (projected meter first, editor rules second).
        limiter = (ROOT / "web" / "mixer-native-limiter.js").read_text("utf-8")
        marker = "style.textContent=`"
        if limiter.count(marker) != 1:
            raise ValueError("Limiter style ownership marker missing or ambiguous")
        limiter = limiter.replace(marker, "style.textContent=" + json.dumps(meter + "\n") + "+`", 1)
        (out / "assets" / "mixer-native-limiter.js").write_text(limiter, encoding="utf-8")
        # Native-only offline typefaces; unique resource basenames avoid JUCE BinaryData collisions.
        shutil.copy2(ROOT / "site" / "fonts" / "InterVariable.woff2",
                     out / "assets" / "limiter-InterVariable.woff2")
        shutil.copy2(ROOT / "web" / "assets" / "fonts" / "OFL-LICENSE-Inter.txt",
                     out / "assets" / "limiter-OFL-Inter.txt")
        shutil.copy2(ROOT / "web" / "assets" / "fonts" / "limiter-DotoVariable.woff2",
                     out / "assets" / "limiter-DotoVariable.woff2")
        shutil.copy2(ROOT / "web" / "assets" / "fonts" / "limiter-OFL-Doto.txt",
                     out / "assets" / "limiter-OFL-Doto.txt")
        # One canonical Anti Noiz editor (also used by its isolated harness).
        # Bundle ES module exports as a classic script for the native resource
        # provider. Scope CSS to its panel; never modify approved Pages CSS.
        an = ROOT / "tools" / "anti-noiz" / "web"
        sources = [(an / name).read_text("utf-8") for name in
                   ("editor.mjs", "native_transport.mjs", "native_entry.mjs")]
        parts = [re.sub(r"^import .*?;\s*$", "", source, flags=re.M)
                 for source in sources]
        code = "\n".join(re.sub(r"^export ", "", part, flags=re.M)
                         for part in parts)
        style = json.dumps((an / "editor.css").read_text("utf-8"))
        (out / "assets" / "anti-noiz-native.js").write_text(
            "(()=>{\n'use strict';\nconst antiNoizStyle=" + style +
            ";\n" + code + "\n})();\n", encoding="utf-8")
        # Resolve by source location: this assembler is also imported by contract tests.
        spec = spec_from_file_location("stage_enhancer_native", ROOT / "scripts" / "stage_enhancer_native.py")
        if spec is None or spec.loader is None:
            raise RuntimeError("Enhancer native staging module unavailable")
        enhancer_stage = module_from_spec(spec)
        spec.loader.exec_module(enhancer_stage)
        enhancer_stage.stage_enhancer(out / "assets")
        native = native_html(approved.decode("utf-8")).encode("utf-8")
        (out / "index.html").write_bytes(native)
        (out / "fx-window.html").write_text(floating_fx_html(),encoding="utf-8")
        (out / "player-window.html").write_text(floating_player_html(),encoding="utf-8")
        # Detached Pads uses the same canonical strip renderer, not a second
        # markup or skin. Extract the named canonical source blocks verbatim.
        source = approved.decode("utf-8")
        def pads_block(first, last):
            if source.count(first) != 1 or source.count(last) != 1:
                raise ValueError("Canonical Pads strip source anchor changed")
            start = source.index(first)
            return source[start:source.index(last, start)]
        pads_shell = (
            "(()=>{const sofEnabled=false;const iconFor=()=> '♬';"
            "const escapeHtml=s=>String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/\\x22/g,'&quot;');\n"
            + pads_block("function formatDb(n)", "function panLabel(n)")
            + pads_block("const METER_DBFS_MIN=", "/* Safe read-only calibration probe")
            + pads_block("function sectionFader(t)", "const DENSITY_WIDTH=Object.freeze")
            + pads_block("function syncFaderVisual(t,element,previewDb)", "function faderVisualNeedsSync(t)")
            + "\n})();")
        (out / "assets" / "soundpad-channel-shell.js").write_text(pads_shell, encoding="utf-8")
        (out / "assets" / "soundpad-window.html").write_text('''<!doctype html><html lang="en" data-soundpad-window="true"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>SoundPad</title><link rel="stylesheet" href="arsonmix-approved-runtime.css"><script defer src="soundpad-channel-shell.js"></script><script defer src="soundpad-view-model.js"></script><script defer src="soundpad.js"></script></head><body></body></html>''',encoding="utf-8")
    files = [out / "index.html", out / "fx-window.html", out / "player-window.html",
             *sorted(p for p in (out / "assets").rglob("*") if p.is_file())]
    if any(p.is_symlink() or p.relative_to(out).parts[0] not in ("index.html", "fx-window.html", "player-window.html", "assets") for p in files):
        raise ValueError("Unsafe GUI resource input")
    if len(files) != len({f.name for f in files}):
        raise ValueError("Duplicate GUI asset basename would collide in JUCE BinaryData")
    (out / "ApprovedGuiResources.h").write_text(resource_header(files, out), encoding="utf-8")
    manifest = {
        "schema": SCHEMA,
        "authoritativePagesRoute": "/preview/",
        "authoritativePagesOutput": "preview/index.html",
        "canonicalSource": "site/preview-v2/index.html",
        "canonicalSourceSha256": sha256((CANONICAL / "index.html").read_bytes()),
        "approvedPagesHtmlSha256": sha256(approved),
        "nativeHtmlSha256": sha256(native),
        "adapter": "web/approved-native-bridge.js",
        "adapterState": "SCAFFOLD_ONLY__NOT_LIVE_PCM",
        "files": [{"path":p.relative_to(out).as_posix(), "sha256":sha256(p.read_bytes())} for p in files],
    }
    (out / "approved-gui-manifest.json").write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return manifest


def verify(out: Path) -> dict:
    if not out.is_dir():
        raise ValueError("Approved native bundle missing")
    before = (out / "approved-gui-manifest.json").read_bytes()
    existing = json.loads(before)
    with tempfile.TemporaryDirectory(prefix="armix-approved-check-") as tmp:
        expected_out = Path(tmp) / "bundle"
        expected = stage(expected_out)
        if existing != expected:
            # Diagnose the exact differing byte source. Never weaken the gate,
            # and never hide a Python/zlib or asset generation mismatch behind
            # an unhelpful generic manifest error.
            mismatches = []
            for key in sorted(set(existing) | set(expected)):
                old, new = existing.get(key), expected.get(key)
                if old == new:
                    continue
                if key == "files" and isinstance(old, list) and isinstance(new, list):
                    old_files = {x["path"]: x["sha256"] for x in old}
                    new_files = {x["path"]: x["sha256"] for x in new}
                    for path in sorted(old_files.keys() | new_files.keys()):
                        if old_files.get(path) != new_files.get(path):
                            mismatches.append(
                                f"resource={path} existing={old_files.get(path)} regenerated={new_files.get(path)}")
                else:
                    mismatches.append(f"field={key} existing={old!r} regenerated={new!r}")
            raise ValueError("STALE OR WRONG APPROVED GUI BUNDLE: " +
                             "; ".join(mismatches[:4]))
        paths = {"index.html", "ApprovedGuiResources.h", "approved-gui-manifest.json"}
        paths.update(p["path"] for p in expected["files"])
        for path in sorted(paths):
            if (out / path).read_bytes() != (expected_out / path).read_bytes():
                raise ValueError(f"STALE OR WRONG APPROVED GUI BUNDLE: {path}")
    return existing


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--out", required=True, type=Path)
    p.add_argument("--verify", action="store_true")
    args = p.parse_args()
    result = verify(args.out) if args.verify else stage(args.out)
    print("APPROVED_NATIVE_GUI_BUNDLE_OK", result["approvedPagesHtmlSha256"],
          len(result["files"]), "resources", result["adapterState"])


if __name__ == "__main__":
    main()
