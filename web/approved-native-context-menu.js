// SPDX-License-Identifier: AGPL-3.0-only
// Native-only context surfaces; never mutate the Pages reference mixer or PCM.
(() => {
  "use strict";
  const backend=window.__JUCE__?.backend;
  const hooks=window.__ARMIX_NATIVE_M2__;
  const scope=window.__ARMIX_NATIVE_SCOPE__;
  if(!backend?.emitEvent||!backend?.addEventListener||!hooks?.enabled||!scope)return;
  function install(){
    const css=document.createElement("style");
    css.textContent=[
      "#armixContext{position:fixed;z-index:10020;box-sizing:border-box;width:max-content;min-width:0;max-width:min(260px,calc(100vw - 16px));max-height:calc(100vh - 16px);overflow:auto;padding:3px;background:#182a35;border:1px solid #4a6574;border-radius:5px;box-shadow:0 6px 18px #0009;color:#dcebf1;font:11px/1.3 Inter,system-ui,sans-serif}",
      "#armixContext[hidden],#armixOrbit[hidden]{display:none!important}",
      "#armixContext button{display:block;box-sizing:border-box;width:100%;min-height:25px;padding:5px 9px;border:0;border-radius:3px;background:transparent;color:inherit;text-align:left;font:inherit;cursor:pointer;overflow-wrap:anywhere}",
      "#armixContext [role=separator]{height:1px;background:#3b515d;margin:3px 5px}",
      "#armixContext .detail{max-width:220px;overflow-wrap:anywhere}",
      "#armixContext button:hover,#armixContext button:focus-visible{background:#2a4c5b;color:#fff;outline:none}",
      "#armixContext .danger{color:#ffc3bc}#armixContext .detail{font-size:10px;color:#a8bdc6;padding:5px 10px;line-height:1.5}",
      "#armixOrbit{position:fixed;z-index:10018;width:324px;max-width:calc(100vw - 16px);max-height:calc(100vh - 16px);overflow-y:auto;padding:13px;background:#142832;color:#e1eef3;border:1px solid #4b7081;border-radius:8px;box-shadow:0 16px 38px #000b;font:12px Inter,system-ui,sans-serif}",
      "#armixOrbit .head{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-bottom:8px;font-size:14px;font-weight:550;cursor:grab;touch-action:none}",
      "#armixOrbit .head:active{cursor:grabbing}",
      "#armixContext button:disabled{opacity:.35;cursor:default}",
      "#armixContext [data-menu=latency-check] svg{vertical-align:middle;margin-right:6px}",
      "#armixLatencyCheck{position:fixed;z-index:10026;width:296px;max-width:calc(100vw - 16px);max-height:calc(100vh - 16px);box-sizing:border-box;overflow:auto;padding:10px;border:1px solid #4b7081;border-radius:7px;background:#142832;color:#e1eef3;box-shadow:0 15px 35px #000b;font:12px/1.4 'ArSonMix Inter',Inter,system-ui,sans-serif}",
      "#armixLatencyCheck[hidden]{display:none!important}#armixLatencyCheck header{display:flex;justify-content:space-between;align-items:center;margin-bottom:4px}",
      "#armixLatencyCheck select,#armixLatencyCheck .latency-actions button{font:inherit;border:1px solid #426a7b;border-radius:4px;background:#0d202a;color:inherit;padding:4px 6px}",
      "#armixLatencyCheck select{max-width:100%;margin:4px 0}#armixLatencyCheck button:disabled{opacity:.45}#armixLatencyCheck .latency-actions{display:flex;gap:5px;flex-wrap:wrap;margin-top:8px}",
      "#armixLatencyCheck [data-latency-body]{white-space:pre-line;margin:7px 0;overflow-wrap:anywhere}#armixLatencyCheck [role=status]{color:#a9c2ca;font-size:11px}",
      "#armixHotkeyCard[hidden],#armixHotkeyRegister[hidden],#armixFxParamBrowse[hidden]{display:none!important}",
      "#armixFxParamBrowse{position:fixed;z-index:10026;width:355px;max-width:calc(100vw - 16px);max-height:76vh;box-sizing:border-box;display:flex;flex-direction:column;overflow:hidden;padding:11px;border:1px solid #507584;border-radius:7px;background:#142933;box-shadow:0 15px 35px #000b;color:#e0edf2;font:12px Inter,system-ui,sans-serif}",
      "#armixFxParamBrowse input{width:100%;box-sizing:border-box;height:29px;padding:5px 8px;background:#0d202a;color:#e5f4f6;border:1px solid #426a7b;border-radius:4px}",
      "#armixFxParamBrowse .armix-param-list{overflow-y:auto;min-height:64px;margin-top:8px}",
      "#armixFxParamBrowse .armix-param-row{padding:8px 2px;border-bottom:1px solid #304c5b;display:flex;align-items:center;gap:5px;justify-content:space-between}",
      "#armixFxParamBrowse .armix-param-name{min-width:0;flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}",
      "#armixFxParamBrowse .armix-param-actions{display:flex;flex-shrink:0;gap:4px}",
      "#armixFxParamBrowse button{cursor:pointer;border:1px solid #426c7d;border-radius:4px;background:#225061;color:#e4f5f7;padding:4px 7px;font:11px Inter,system-ui,sans-serif}",
      "#armixFxParamBrowse .armix-param-row span small{display:block;color:#88aebc;font-size:10px}",

      "#armixHotkeyCard,#armixHotkeyRegister{position:fixed;z-index:10028;box-sizing:border-box;max-width:calc(100vw - 16px);padding:12px;border:1px solid #4b7180;border-radius:7px;background:#132731;color:#dbeef4;box-shadow:0 14px 35px #000c;font:12px Inter,system-ui,sans-serif}",
      "#armixHotkeyCard{width:286px}#armixHotkeyRegister{width:580px;max-height:76vh;display:flex;flex-direction:column}",
      ".armix-hk-head{display:flex;justify-content:space-between;align-items:center;gap:10px;cursor:grab;touch-action:none;font-weight:550;font-size:12px;margin-bottom:10px}",
      ".armix-hk-target,.armix-hk-state{color:#a9c2ca;font-size:11px;margin:6px 0;overflow-wrap:anywhere}",
      ".armix-hk-chord{border:1px solid #385e70;background:#0e2029;border-radius:5px;text-align:center;padding:11px 6px;margin:10px 0;color:#b4e8f4;font-size:14px;font-weight:550}",
      ".armix-hk-operations{display:flex;gap:7px;justify-content:flex-end;margin-top:11px}",
      "#armixHotkeyCard button,#armixHotkeyRegister button{border:1px solid #3f6575;background:#214653;color:#e3f1f5;padding:5px 9px;border-radius:4px;font:inherit;cursor:pointer}",
      "#armixHotkeyCard button:disabled,#armixHotkeyRegister button:disabled{opacity:.45;cursor:default}",
      "#armixHotkeyRegister input{background:#0c2029;color:#e0f0f5;border:1px solid #395f71;border-radius:4px;height:29px;padding:4px 8px;box-sizing:border-box;width:100%}",
      "#armixHotkeyRegister .hk-list{overflow-y:auto;min-height:50px;max-height:58vh;margin-top:8px}",
      "#armixHotkeyRegister .hk-row{display:grid;grid-template-columns:110px 1fr 68px 86px 80px;align-items:center;gap:6px;padding:6px 3px;border-bottom:1px solid #294653;font-size:11px}",
      "#armixHotkeyRegister .hk-row .hk-status{color:#8acbc4}",
      "#armixHotkeyRegister .hk-row .hk-actions{display:flex;gap:3px}",
      "#armixHotkeyRegister .hk-row button{padding:4px 5px}",
      "body,body *{-webkit-user-select:none!important;user-select:none!important}",
      "input,textarea,[contenteditable],[contenteditable] *{-webkit-user-select:text!important;user-select:text!important}",
      "#armixOrbit .sub{color:#9cb8c3;font-size:11px;margin-bottom:12px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}",
      "#armixOrbit label{display:block;font-size:10px;color:#9ebac6;margin-top:9px}",
      "#armixOrbit select,#armixOrbit input{box-sizing:border-box;width:100%;height:29px;margin-top:3px;border:1px solid #486575;border-radius:4px;background:#0d1c25;color:#e2f3f7;padding:3px 7px;font:12px Inter,system-ui,sans-serif}",
      "#armixOrbit .grid{display:grid;grid-template-columns:1fr 1fr;gap:0 9px}",
      "#armixOrbit .foot{display:flex;gap:7px;margin-top:13px}#armixOrbit button{border:1px solid #52788a;border-radius:4px;background:#224858;color:#e1f5f9;padding:7px 9px;font:12px Inter,system-ui,sans-serif;cursor:pointer}",
      "#armixOrbit .foot button{flex:1}#armixOrbit button:disabled{opacity:.35;cursor:default}",
      "#armixOrbit .info{color:#9ebcc8;font-size:10px;line-height:1.5;margin-top:9px}",
      "#armixOrbit .state{color:#92e3d3}#armixOrbit button.close{background:transparent;border:0;font-size:16px;padding:1px 6px}"
    ].join("\n");
    document.head.appendChild(css);
    // The assembled GUI never emits hover titles. No global DOM observer.
    const hotkeyCard=document.createElement("section");
    hotkeyCard.id="armixHotkeyCard";hotkeyCard.hidden=true;
    hotkeyCard.setAttribute("role","dialog");
    hotkeyCard.setAttribute("aria-label","Assign Hotkey");
    hotkeyCard.innerHTML=
      '<div class="armix-hk-head"><span data-hk-title>ASSIGN HOTKEY</span><button type="button" data-hk-cancel aria-label="Close">×</button></div>'+
      '<div class="armix-hk-target" id="armixHkTarget"></div>'+
      '<div class="armix-hk-state">Please press Hotkey</div>'+
      '<div class="armix-hk-chord" id="armixHkChord">Press any key or combination</div>'+
      '<div class="armix-hk-state" id="armixHkError" role="status"></div>'+
      '<div class="armix-hk-operations"><button type="button" data-hk-cancel>Cancel</button><button type="button" data-hk-save disabled>Save</button></div>';
    document.body.appendChild(hotkeyCard);
    const hotkeyRegister=document.createElement("section");
    hotkeyRegister.id="armixHotkeyRegister";hotkeyRegister.hidden=true;
    hotkeyRegister.setAttribute("role","dialog");
    hotkeyRegister.setAttribute("aria-label","Hotkey Register");
    hotkeyRegister.innerHTML=
      '<div class="armix-hk-head"><span>HOTKEY REGISTER</span><button type="button" data-hk-register-close>×</button></div>'+
      '<input aria-label="Search hotkeys" placeholder="Find shortcut or target…" data-hk-search>'+
      '<div class="hk-list" data-hk-list></div>'+
      '<div class="armix-hk-state" data-hk-feedback role="status"></div>'+
      '<div class="armix-hk-operations"><button type="button" data-hk-panic>+ Emergency Mute</button><button type="button" data-hk-refresh>Refresh</button></div>';
    document.body.appendChild(hotkeyRegister);
    const fxParamPanel=document.createElement("section");
    fxParamPanel.id="armixFxParamBrowse";fxParamPanel.hidden=true;
    fxParamPanel.setAttribute("role","dialog");
    fxParamPanel.setAttribute("aria-label","Assign Parameter Hotkey");
    fxParamPanel.innerHTML=
      '<div class="armix-hk-head"><span>VST3 PARAMETERS</span><button type="button" data-fxparam-close aria-label="Close">×</button></div>'+
      '<div class="armix-hk-target" data-fxparam-title></div>'+
      '<input type="search" aria-label="Find VST3 parameter" placeholder="Find parameter…" data-fxparam-search>'+
      '<div class="armix-hk-state" role="status" data-fxparam-state>Reading VST3 parameters…</div>'+
      '<div class="armix-param-list" data-fxparam-list></div>';
    document.body.appendChild(fxParamPanel);
    const latencyCard=document.createElement("section");
    latencyCard.id="armixLatencyCheck";latencyCard.hidden=true;
    latencyCard.setAttribute("role","dialog");latencyCard.setAttribute("aria-label","Latency Check");
    latencyCard.innerHTML='<header><span>Latency Check</span><button type="button" class="armix-floating-close" data-latency-close aria-label="Close Latency Check">'+
      '<svg viewBox="0 0 24 24" width="20" height="20" fill="currentColor" aria-hidden="true"><path d="M6.4,19L5,17.6L10.6,12L5,6.4L6.4,5L12,10.6L17.6,5L19,6.4L13.4,12L19,17.6L17.6,19L12,13.4L6.4,19Z"/></svg></button></header>'+
      '<div data-latency-source></div><select aria-label="Destination" data-latency-path hidden></select>'+
      '<div data-latency-body></div><div role="status" data-latency-status></div>'+
      '<details data-latency-advanced><summary>Advanced · physical loopback</summary><label data-latency-wired-row hidden><input type="checkbox" data-latency-wired> Graph + device via wired return</label><button type="button" data-latency-device>Device RTL…</button></details>'+
      '<div class="latency-actions"><button type="button" data-latency-copy disabled>Copy Result</button>'+
      '<button type="button" data-latency-measure disabled>Measure &amp; Copy</button>'+
      '<button type="button" data-latency-cancel hidden>Cancel</button></div>';
    document.body.appendChild(latencyCard);
    const latencyEl=key=>latencyCard.querySelector("[data-latency-"+key+"]");
    let latencySerial=0,latencyIdentity=null,latencyRequest="",latencyCopy="",latencyRunning=false,latencyAnchor=null;
    function latencySend(action,requestId=latencyRequest){
      backend.emitEvent("arMixAction",{action,requestId,...latencyIdentity,key:latencyEl("path").value,
        physical:latencyEl("advanced").open&&!latencyEl("wired-row").hidden&&latencyEl("wired").checked});
    }
    function placeLatency(){
      if(latencyCard.hidden)return;
      const box=latencyAnchor?.getBoundingClientRect();
      if(box)place(latencyCard,box.left,box.bottom+4);
    }
    function readLatency(){
      latencyRequest="latency-"+Date.now()+"-"+ ++latencySerial;
      latencyCopy="";
      latencyEl("copy").disabled=latencyEl("measure").disabled=true;
      latencyEl("status").textContent="Reading accepted route…";
      latencySend("latencyCheckRead");
    }
    function closeLatency(focus){
      if(latencyRunning)latencySend("latencyCheckCancel");
      latencyRunning=false;latencyCard.hidden=true;latencyRequest="";latencyIdentity=null;
      if(focus)latencyAnchor?.focus({preventScroll:true});
      latencyAnchor=null;
    }
    function openLatency(track,anchor){
      const target=hooks.latencyCheckTarget?.(track);
      if(!target)return;
      closeLatency(false);
      latencyAnchor=anchor;latencyIdentity=target;
      latencyEl("source").textContent=track.name;
      latencyEl("body").textContent="";
      latencyEl("path").replaceChildren();latencyEl("path").hidden=true;
      latencyEl("cancel").hidden=true;
      latencyEl("wired").checked=false;latencyEl("wired-row").hidden=true;latencyEl("advanced").open=false;
      latencyCard.hidden=false;placeLatency();readLatency();
      latencyEl("close").focus({preventScroll:true});
    }
    latencyEl("close").onclick=()=>closeLatency(true);
    latencyEl("path").onchange=readLatency;
    latencyEl("copy").onclick=()=>latencySend("latencyCheckCopy",latencyCopy);
    latencyEl("cancel").onclick=()=>latencySend("latencyCheckCancel");
    latencyEl("device").onclick=()=>{closeLatency(false);hooks.latencyCheckDeviceSetup?.();};
    latencyEl("measure").onclick=()=>{
      latencyRequest="latency-"+Date.now()+"-"+ ++latencySerial;latencyRunning=true;
      latencyEl("measure").disabled=true;latencyEl("path").disabled=true;
      latencyEl("cancel").hidden=false;latencySend("latencyCheckMeasure");
    };
    backend.addEventListener("arMixLatencyCheck",message=>{
      const reply=message?.detail??message;
      if(latencyCard.hidden||!reply)return;
      if(reply.state==="COPIED"&&reply.requestId===latencyCopy){
        latencyEl("status").textContent="Result copied.";return;
      }
      if(reply.state==="STALE_COPY"&&reply.requestId===latencyCopy){
        latencyEl("status").textContent=reply.message;
        latencyEl("copy").disabled=latencyEl("measure").disabled=true;
        return;
      }
      if(reply.requestId!==latencyRequest)return;
      const data=reply.data;
      latencyRunning=reply.state==="CAPTURING";
      latencyEl("cancel").hidden=!latencyRunning;
      latencyEl("path").disabled=latencyRunning;
      latencyEl("wired").disabled=latencyRunning;
      latencyEl("status").textContent=reply.message||"";
      if(!data?.paths){
        if(!latencyRunning&&latencyCopy)latencyEl("measure").disabled=false;
        return;
      }
      latencyEl("source").textContent=data.channel+(data.path?" → "+data.path.name:"");
      const options=latencyEl("path");
      options.replaceChildren(...data.paths.map(x=>new Option(x.name,x.key)));
      options.hidden=data.paths.length<2;options.value=data.path?.key||"";
      const ms=n=>(1000*n/data.rate).toFixed(2)+" ms";
      const path=data.path,m=data.measured;
      latencyEl("wired-row").hidden=!data.wiredAvailable;
      if(!data.wiredAvailable)latencyEl("wired").checked=false;
      const lines=[];
      if(path){
        const range=path.first!==path.last;
        lines.push("Graph latency · "+ms(path.first)+(range?" – "+ms(path.last):""),
          "FX / PDC · "+path.firstFx+" / "+path.firstPdc+" samples"+
          (range?" first; "+path.lastFx+" / "+path.lastPdc+" last":""));
        if(Number.isInteger(data.driver))lines.push("Device I/O hint · "+ms(data.driver));
      }else lines.push("No admitted destination");
      for(const fx of data.rack||[])if(fx.samples)
        lines.push(fx.name+" · "+fx.samples+" samples"+(fx.bypassed?" · aligned bypass":""));
      if(m){
        lines.push((m.physical?"Measured graph + device":"Measured graph")+" · "+ms(m.median)+" · "+m.accepted+"/5 accepted",
          "Min–max · "+m.minimum+"–"+m.maximum+" samples");
        if(Number.isInteger(m.delta))lines.push("A/B · "+(m.delta>0?"+":"")+m.delta+" samples ("+ms(m.delta)+")");
        else if(m.previousIncompatible)lines.push("Previous result uses a different configuration.");
      }
      if(Number.isInteger(data.deviceRtl))lines.push("Saved Device RTL · "+ms(data.deviceRtl));
      if(data.policy)lines.push(data.policy);
      lines.push(data.device+" · "+data.rate+" Hz · "+data.buffer+" fr");
      latencyEl("body").textContent=lines.join("\n");
      if(!reply.message)latencyEl("status").textContent="Physical latency: not measured. Device RTL is in Audio I/O.";
      latencyCopy=reply.requestId;latencyEl("copy").disabled=false;
      latencyEl("measure").disabled=!path||!["MAIN","MONITOR"].includes(path.role)||path.first!==path.last;
      placeLatency();
    });
    window.addEventListener("resize",placeLatency);
    let fxParamSelection=null,fxParamStatus=null,fxParamRequest="";
    const moreTools=document.querySelector("#moreTools .more-tools-panel");
    if(moreTools){
      const openButton=document.createElement("button");
      openButton.type="button";openButton.className="tool";
      openButton.id="armixHotkeyRegisterOpen";openButton.textContent="Hotkeys";
      openButton.setAttribute("aria-label","Open Hotkey Register");
      moreTools.appendChild(openButton);
    }
    const menu=document.createElement("div");
    menu.id="armixContext";menu.hidden=true;menu.setAttribute("role","menu");
    document.body.appendChild(menu);
    const orbit=document.createElement("section");
    orbit.id="armixOrbit";orbit.hidden=true;orbit.setAttribute("role","dialog");
    orbit.setAttribute("aria-label","dearVR PRO 2 Orbit");
    orbit.innerHTML=
      '<div class="head"><span>dearVR · Orbit</span><button type="button" class="close" data-orbit-close aria-label="Close Orbit">×</button></div>'+
      '<div class="sub" id="armixOrbitTarget"></div>'+
      '<label for="armixOrbitShape">Motion path</label><select id="armixOrbitShape"><option value="0">Circle · 360°</option><option value="1">Front ↔ Back</option><option value="2">Left ↔ Right</option><option value="3">Circle · Rise/Fall</option><option value="4">Front ↔ Back · Rise/Fall</option><option value="5">Left ↔ Right · Rise/Fall</option></select>'+
      '<label for="armixOrbitAz">Azimuth parameter</label><select id="armixOrbitAz"></select>'+
      '<div class="grid"><div><label for="armixOrbitDistance">Distance parameter</label><select id="armixOrbitDistance"></select></div>'+
      '<div><label for="armixOrbitElevation">Elevation parameter</label><select id="armixOrbitElevation"></select></div></div>'+
      '<div class="grid"><div><label for="armixOrbitNear">Near</label><input id="armixOrbitNear" type="number" step=".1"></div>'+
      '<div><label for="armixOrbitFar">Far</label><input id="armixOrbitFar" type="number" step=".1"></div></div>'+
      '<div class="grid"><div><label for="armixOrbitSeconds">Seconds / turn</label><input id="armixOrbitSeconds" type="number" min="2" max="180" value="20" step="1"></div>'+
      '<div><label for="armixOrbitReverse">Direction</label><select id="armixOrbitReverse"><option value="false">Clockwise</option><option value="true">Counter-clockwise</option></select></div></div>'+
      '<div class="foot"><button type="button" data-orbit-start disabled>Start Orbit</button><button type="button" data-orbit-stop>Stop</button></div>'+
      '<div class="info" id="armixOrbitInfo">Reading verified VST3 parameters…</div>';
    document.body.appendChild(orbit);
    let menuTrack=null,menuSlot=-1,menuTarget=null,menuMidiTarget=null;
    const midi=window.ArSonMidiLearn?.mount({backend,hooks,scope});
    let orbitTrack=null,orbitSlot=-1,orbitTarget=null,orbitState=null;
    let orbitDrag=null;
    const $=id=>document.getElementById(id);
    const dismissMenu=()=>{menu.hidden=true;menuTrack=null;menuSlot=-1;menuTarget=null;menuMidiTarget=null;};
    // Both gestures use the same authoritative roster mutation. No local
    // removal, bypass of pending native edits, or implicit multi-delete.
    function deleteStrip(track){
      if(!track||!["audio","fx","bus"].includes(track.kind)||
         !hooks.canDeleteStrip?.(track))return false;
      return hooks.requestDeleteStrip?.(track)===true;
    }
    function place(el,x,y){
      el.style.left=Math.max(6,Math.min(x,window.innerWidth-(el.offsetWidth||222)-8))+"px";
      el.style.top=Math.max(6,Math.min(y,window.innerHeight-(el.offsetHeight||130)-8))+"px";
    }
    function showMenu(x,y,kind){
      menu.dataset.kind=kind;
      menu.hidden=false;
      if(kind==="strip"){
        const kindName=menuTrack?.kind==="audio"?"Track":
          menuTrack?.kind==="fx"?"AUX":"BUS";
          const canDelete=menuTrack?.kind!=="master" && hooks.canDeleteStrip?.(menuTrack);
          menu.innerHTML='<button role="menuitem" data-menu="rename">Rename…</button>'+
            (hooks.latencyCheckTarget?.(menuTrack)?
              '<button role="menuitem" data-menu="latency-check"><svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" aria-hidden="true"><path d="M10 2h4m-2 12 3-3"/><circle cx="12" cy="14" r="8"/></svg>Latency Check</button>':'')+
            (hooks.channelPerformanceCheckTarget?.(menuTrack)?
              '<button role="menuitem" data-menu="channel-performance-check">Performance Check</button>':'')+
            (hooks.canGroupSelected?.()?'<button role="menuitem" data-menu="group-selected">Group Selected</button>':'')+
            (hooks.canUngroupSelected?.()?'<button role="menuitem" data-menu="ungroup-selected">Ungroup Selected</button>':'')+
            '<button role="menuitem" class="danger" data-menu="delete" '+
            (canDelete?'':'disabled')+'>Delete '+kindName+'</button>'+
            (canDelete?'':'<div class="detail">Delete unavailable for this native strip</div>')+
            (eligibleHotkey(menuTrack,"SET_MUTE")?
              '<button role="menuitem" data-menu="hotkey-mute">Mute · Assign Hotkey…</button>'+
              '<button role="menuitem" data-menu="hotkey-solo">Solo · Assign Hotkey…</button>':'')+
            (hooks.rackFileTarget?.(menuTrack)?'<button role="menuitem" data-menu="rack-save">Save FX Rack…</button>'+
              '<button role="menuitem" data-menu="rack-open">Open FX Rack (replace)…</button>'+
              '<button role="menuitem" data-menu="rack-insert">Insert Saved FX…</button>'+
              '<div class="detail">Disarm MAIN / STREAM first</div>':'')+
            '<button role="menuitem" data-menu="hotkey-register">Hotkey Register…</button>';
      }else if(kind==="rack"){
        menu.innerHTML='<button role="menuitem" data-menu="rack-save">Save FX Rack…</button>'+
          '<button role="menuitem" data-menu="rack-open">Open FX Rack (replace)…</button>'+
          '<button role="menuitem" data-menu="rack-insert">Insert Saved FX…</button>'+
          '<div class="detail">Disarm MAIN / STREAM first</div>';
      }else if(kind==="fx"){
        menu.innerHTML=(hooks.performanceCheckTarget?.(menuTrack,menuSlot)?'<button role="menuitem" data-menu="performance-check">Performance Check</button>':'')+
          (hooks.canConvertReverbReturn?.(menuTrack,menuSlot)?
            '<button role="menuitem" data-menu="convert-reverb-return">Move to FX Return…</button>':'')+
          (hooks.rackFileTarget?.(menuTrack)?
            '<button role="menuitem" data-menu="rack-save-single">Save This FX…</button>'+
            '<button role="menuitem" data-menu="rack-deactivate">Deactivate &amp; Save FX…</button>'+
            '<button role="menuitem" data-menu="rack-save">Save FX Rack…</button>'+
            '<button role="menuitem" data-menu="rack-open">Open FX Rack (replace)…</button>'+
            '<button role="menuitem" data-menu="rack-insert">Insert Saved FX…</button>':'')+
          '<button role="menuitem" data-menu="fx-param-last">Last Touched Hotkey…</button>'+
          '<button role="menuitem" data-menu="fx-param-browse">Browse Parameters…</button>'+
          (hooks.orbitTarget(menuTrack,menuSlot)?
            '<button role="menuitem" data-menu="orbit">Orbit…</button>':'')+
          '<button role="menuitem" data-menu="hotkey-register">Hotkey Register…</button>';
      }else if(kind==="hotkey"){
        const existing=hotkeyEntries.find(m=>sameHotkeyTarget(m,menuTarget));
        const rackActions=hooks.rackFileTarget?.(menuTrack)&&
          ["SET_FX_RACK_BYPASS","SET_FX_SLOT_BYPASS"].includes(menuTarget?.operation)?
          (menuTarget.operation==="SET_FX_SLOT_BYPASS"?
            '<button role="menuitem" data-menu="rack-save-single">Save This FX…</button>'+
            '<button role="menuitem" data-menu="rack-deactivate">Deactivate &amp; Save FX…</button>':'')+
          '<button role="menuitem" data-menu="rack-save">Save FX Rack…</button>'+
          '<button role="menuitem" data-menu="rack-open">Open FX Rack (replace)…</button>'+
          '<button role="menuitem" data-menu="rack-insert">Insert Saved FX…</button>':'';
        menu.innerHTML=rackActions+'<button role="menuitem" data-menu="hotkey-add">'+
          (existing?'Change Hotkey…':'Assign Hotkey…')+'</button>'+
          (existing?'<button role="menuitem" data-menu="hotkey-remove">Remove Hotkey</button>':'')+
          '<button role="menuitem" data-menu="hotkey-register">Hotkey Register…</button>';
      }
      else if(kind==="midi")menu.replaceChildren();
      else menu.innerHTML='<button role="menuitem" data-menu="orbit">Orbit…</button>'+
          '<button role="menuitem" data-menu="hotkey-register">Hotkey Register…</button>';
      if(menuMidiTarget&&midi){
        const items=midi.menuItems(menuMidiTarget);
        if(items.length&&menu.childElementCount){const sep=document.createElement("div");sep.setAttribute("role","separator");menu.append(sep);}
        for(const item of items){
          const b=document.createElement("button");b.type="button";b.setAttribute("role","menuitem");
          b.dataset.menu=item.action;b.textContent=item.label;menu.append(b);
        }
      }
      place(menu,x,y);
      menu.querySelector("[role=menuitem]:not(:disabled)")?.focus({preventScroll:true});
    }
    function closeOrbit(){
      orbitDrag=null;
      orbit.hidden=true;orbitTrack=null;orbitSlot=-1;orbitTarget=null;orbitState=null;
    }
    function placeOrbitNear(x,y){
      // Open immediately BELOW the selected Orbit command; if there is
      // insufficient vertical room, open above it. Never teleport to (0,0)
      // after hiding the menu (hidden elements have offsetLeft == 0).
      const height=orbit.offsetHeight||440;
      const targetY=y+8+height<=window.innerHeight-8?y+8:y-height-8;
      place(orbit,x,targetY);
    }
    const dragBar=orbit.querySelector(".head");
    dragBar.addEventListener("pointerdown",e=>{
      if(orbit.hidden||e.button!==0||e.target.closest("button"))return;
      orbitDrag={id:e.pointerId,startX:e.clientX,startY:e.clientY,
        left:orbit.offsetLeft,top:orbit.offsetTop};
      dragBar.setPointerCapture(e.pointerId);
      e.preventDefault();
    });
    dragBar.addEventListener("pointermove",e=>{
      if(!orbitDrag||e.pointerId!==orbitDrag.id)return;
      place(orbit,orbitDrag.left+e.clientX-orbitDrag.startX,
        orbitDrag.top+e.clientY-orbitDrag.startY);
    });
    const releaseDrag=e=>{
      if(orbitDrag?.id!==e.pointerId)return;
      orbitDrag=null;
      if(dragBar.hasPointerCapture(e.pointerId))dragBar.releasePointerCapture(e.pointerId);
    };
    dragBar.addEventListener("pointerup",releaseDrag);
    dragBar.addEventListener("pointercancel",releaseDrag);
    dragBar.addEventListener("lostpointercapture",()=>{orbitDrag=null;});
    function orbitStillCurrent(){
      if(!orbitTrack||!orbitTarget)return false;
      const actual=hooks.orbitTarget(orbitTrack,orbitSlot);
      return actual?.insertId===orbitTarget.insertId &&
        actual?.channelId===orbitTarget.channelId &&
        actual?.authority===orbitTarget.authority;
    }
    function dispatchOrbit(kind,values={}){
      if(!orbitStillCurrent()){closeOrbit();return false;}
      return hooks.orbitAction(orbitTrack,orbitSlot,kind,values);
    }
    function populate(select,values,chosen,emptyLabel){
      select.replaceChildren();
      if(!values.length){
        const option=new Option(emptyLabel,"-1");select.add(option);return;
      }
      values.forEach(p=>{select.add(new Option(p.name+" · "+p.minText+" / "+p.maxText,String(p.index)));});
      if(values.some(p=>p.index===chosen))select.value=String(chosen);
    }
    function validOrbitValues(){
      const shape=Number($("armixOrbitShape").value),az=Number($("armixOrbitAz").value),
        distance=Number($("armixOrbitDistance").value),elevation=Number($("armixOrbitElevation").value),
        near=Number($("armixOrbitNear").value),far=Number($("armixOrbitFar").value),
        seconds=Number($("armixOrbitSeconds").value);
      const needsDistance=[1,2,4,5].includes(shape),needsElevation=shape>=3;
      const minimum=orbitState?.distanceUnit==="m"?orbitState.distanceMin:0;
      const maximum=orbitState?.distanceUnit==="m"?orbitState.distanceMax:100;
      return az>=0&&(!needsDistance||distance>=0)&&(!needsElevation||elevation>=0)&&
        Number.isFinite(near)&&Number.isFinite(far)&&near>=minimum&&far<=maximum&&
        near<=far&&seconds>=2&&seconds<=180&&Number.isFinite(seconds);
    }
    function paintOrbit(state){
      if(!orbitTarget||state?.channelId!==orbitTarget.channelId||
         state?.instanceId!==orbitTarget.insertId)return;
      if(!orbitStillCurrent()){closeOrbit();return;}
      const first=!orbitState;
      orbitState=state;
      const params=Array.isArray(state.parameters)?state.parameters:[];
      if(first){
        populate($("armixOrbitAz"),params.filter(p=>/azimuth/i.test(p.name)&&!/scale/i.test(p.name)),
          state.preferredParameter,"Azimuth not exposed");
        populate($("armixOrbitDistance"),params.filter(p=>/distance/i.test(p.name)),
          state.preferredDistance,"Distance not exposed");
        populate($("armixOrbitElevation"),params.filter(p=>/elevation/i.test(p.name)),
          state.preferredElevation,"Elevation not exposed");
        $("armixOrbitNear").value=String(state.nearSetpoint??1);
        $("armixOrbitFar").value=String(state.farSetpoint??3);
        $("armixOrbitSeconds").value=String(state.periodSeconds??20);
        $("armixOrbitReverse").value=String(Boolean(state.reverse));
        $("armixOrbitShape").value=String(state.shape??0);
      }
      const unit=state.distanceUnit==="m"?"m":"%";
      $("armixOrbitNear").previousElementSibling.textContent="Near ("+unit+")";
      $("armixOrbitFar").previousElementSibling.textContent="Far ("+unit+")";
      const active=state.active===true;
      $("armixOrbitInfo").textContent=active?
        "Orbit running · "+(state.polarMode==="MANUAL_REQUIRED"?
          "Select POLAR in the dearVR editor if needed":state.polarMode||"verified"):
        "Only this verified dearVR instance is controlled. The audio callback remains native.";
      $("armixOrbitInfo").classList.toggle("state",active);
      $("armixOrbitStop").disabled=!active;
      $("armixOrbitStart").disabled=!validOrbitValues();
    }
    // Give buttons identifiers without introducing a second UI renderer.
    orbit.querySelector("[data-orbit-start]").id="armixOrbitStart";
    orbit.querySelector("[data-orbit-stop]").id="armixOrbitStop";

    let hotkeyEntries=[],hotkeySession="",hotkeyPending=null,hotkeyEdit=null;
    let hotkeyChord=null,hotkeyTarget=null,dragHotkey=null;
    let hotkeySerial=0;
    let hotkeyPendingTimer=0;
    const hotkeyRequestTimeoutMs=5000;
    const nextHotkeyRequest=()=> "hotkey-ui-"+Date.now().toString(36)+"-"+(++hotkeySerial);
    const activeNative=()=>hooks.state?.()?.current;
    function eligibleHotkey(track,operation) {
      const channelId=hooks.nativeIdFor?.(track),state=activeNative();
      const channel=state?.graph?.channels?.find(ch=>ch.id===channelId);
      return state?.admitted===true && channelId && channel &&
        ["INPUT","GROUP","FX_RETURN"].includes(channel.role) &&
        ["SET_MUTE","SET_SOLO"].includes(operation) &&
        state.graph.capabilities.supportedOps.includes(operation)?channelId:null;
    }
    function nativeFxHotkeyTarget(button){
      const track=scope.findTrack(button),state=activeNative();
      const channelId=hooks.nativeIdFor?.(track);
      const channel=state?.graph?.channels?.find(ch=>ch.id===channelId);
      if(!state?.admitted||state?.retained||!channelId||!channel||
         !["INPUT","GROUP","FX_RETURN"].includes(channel.role))return null;
      if(button.dataset.action==="fxOn" &&
         typeof channel.fxRackBypassed==="boolean")
        return {kind:"hotkey",channelId,operation:"SET_FX_RACK_BYPASS",
          scope:"SESSION",label:track.name+" · FX Rack Power"};
      const slot=Number(button.dataset.slot ??
        button.closest(".fxslot-row")?.dataset.slot);
      const insert=channel.inserts?.[slot];
      if(button.dataset.action==="slotPower" && Number.isInteger(slot) &&
         slot>=0&&slot<8&&typeof insert?.id==="string"&&insert.id&&
         typeof insert.bypassed==="boolean")
        return {kind:"hotkey",channelId,operation:"SET_FX_SLOT_BYPASS",
          scope:"SESSION",slot,insertId:insert.id,
          label:track.name+" · FX "+(slot+1)+" · "+(insert.name||"Power")};
      return null;
    }
    function sameHotkeyTarget(m,target){
      return target && m.scope===target.scope &&
        m.operation===target.operation &&
        m.channelId===(target.channelId||"") &&
        (target.operation!=="TRIGGER_SOUND_PAD"||m.pad===target.pad) &&
        (!target.operation.startsWith("SET_FX_PARAM_") ||
          (m.insertId===target.insertId&&m.catalogId===target.catalogId&&
           m.paramId===target.paramId)) &&
        (target.operation!=="SET_FX_SLOT_BYPASS" ||
         m.insertId===target.insertId);
    }
    function fxParameterOwner(track,slot){
      const state=activeNative(),channelId=hooks.nativeIdFor?.(track);
      if(!state?.admitted||state?.retained||!channelId||
         !Number.isInteger(slot)||slot<0||slot>=8)return null;
      const channel=state.graph?.channels?.find(ch=>ch.id===channelId);
      if(!channel||!["INPUT","GROUP","FX_RETURN"].includes(channel.role))return null;
      const insert=channel.inserts?.[slot];
      if(!insert?.id||!insert?.catalogId)return null;
      return {channelId,slot,insertId:insert.id,catalogId:insert.catalogId,
        label:track.name+" · FX "+(slot+1),epoch:state.device?.epoch,
        revision:state.graph?.revision,rosterRevision:state.graph?.rosterRevision};
    }
    function closeFxParamBrowser(){
      fxParamPanel.hidden=true;
      fxParamSelection=null;fxParamStatus=null;fxParamRequest="";
    }
    function openFxParamBrowser(track,slot,mode,x,y){
      const owner=fxParameterOwner(track,slot);
      if(!owner)return;
      closeFxParamBrowser();
      fxParamSelection={...owner,mode};
      fxParamRequest=nextHotkeyRequest();
      fxParamPanel.hidden=false;
      fxParamPanel.querySelector("[data-fxparam-title]").textContent=owner.label;
      fxParamPanel.querySelector("[data-fxparam-search]").value="";
      fxParamPanel.querySelector("[data-fxparam-list]").replaceChildren();
      fxParamPanel.querySelector("[data-fxparam-state]").textContent="Inspecting native VST3…";
      place(fxParamPanel,x,y);
      backend.emitEvent("arMixFxParameterHotkeyInspect",{
        requestId:fxParamRequest,channelId:owner.channelId,
        insertId:owner.insertId,catalogId:owner.catalogId,
        deviceEpoch:owner.epoch,revision:owner.revision,
        rosterRevision:owner.rosterRevision});
    }
    function paintFxParamBrowser(){
      const list=fxParamPanel.querySelector("[data-fxparam-list]");
      list.replaceChildren();
      if(!fxParamSelection||!fxParamStatus?.ok)return;
      const filter=fxParamPanel.querySelector("[data-fxparam-search]").value.toLowerCase();
      const params=fxParamStatus.parameters||[];
      const last=fxParamStatus.lastTouchedId;
      const eligible=fxParamSelection.mode==="last"&&last?
        params.filter(p=>p.id===last):params;
      for(const p of eligible){
        if(!(p.name+" "+p.id).toLowerCase().includes(filter))continue;
        const row=document.createElement("div");
        row.className="armix-param-row";
        const label=document.createElement("span");label.className="armix-param-name";
        label.textContent=p.name||p.id;
        const detail=document.createElement("small");
        detail.textContent="ID "+p.id;
        label.appendChild(detail);row.appendChild(label);
        const commands=document.createElement("span");commands.className="armix-param-actions";
        const choices=p.toggle?[["Toggle","SET_FX_PARAM_TOGGLE"]]:
          [["+", "SET_FX_PARAM_UP"],["−","SET_FX_PARAM_DOWN"]];
        for(const [caption,operation] of choices){
          const button=document.createElement("button");
          button.type="button";button.textContent=caption;
          button.setAttribute("aria-label","Assign "+caption+" hotkey for "+(p.name||p.id));
          button.addEventListener("click",()=>{
            // Latest native accepted identity still must match the inspected
            // instance; a removed/replaced plugin must never capture a key.
            const current=activeNative()?.graph?.channels
              ?.find(ch=>ch.id===fxParamSelection.channelId)
              ?.inserts?.some(ins=>ins.id===fxParamSelection.insertId&&
                                     ins.catalogId===fxParamSelection.catalogId);
            if(!current){closeFxParamBrowser();return;}
            const target={scope:"SESSION",channelId:fxParamSelection.channelId,
              operation,slot:fxParamSelection.slot,
              insertId:fxParamSelection.insertId,catalogId:fxParamSelection.catalogId,
              paramId:p.id,paramName:p.name,
              label:fxParamSelection.label+" · "+p.name+" · "+caption};
            const existing=hotkeyEntries.find(m=>sameHotkeyTarget(m,target));
            closeFxParamBrowser();
            openHotkeyCapture(target,existing||null);
          });
          commands.appendChild(button);
        }
        row.appendChild(commands);list.appendChild(row);
      }
      if(!list.childElementCount) {
        const empty=document.createElement("span");empty.className="armix-hk-state";
        empty.textContent="No matching parameter";list.appendChild(empty);
      }
    }
    backend.addEventListener("arMixFxParameterHotkeyState",state=>{
      if(!fxParamSelection||state?.requestId!==fxParamRequest ||
         state.channelId!==fxParamSelection.channelId ||
         state.insertId!==fxParamSelection.insertId)return;
      fxParamStatus=state;
      const message=fxParamPanel.querySelector("[data-fxparam-state]");
      if(!state.ok){message.textContent=state.error||"VST3 unavailable";return;}
      message.textContent=fxParamSelection.mode==="last"?
        (state.lastTouchedId?"Verified last-touched parameter":
          "No vendor gesture yet · Browse Parameters instead"):
        "Automatable parameters · native ParamID";
      if(fxParamSelection.mode==="last"&&!state.lastTouchedId)
        fxParamSelection.mode="browse";
      paintFxParamBrowser();
    });
    fxParamPanel.querySelector("[data-fxparam-search]")
      .addEventListener("input",paintFxParamBrowser);
    fxParamPanel.addEventListener("click",e=>{
      if(e.target.closest("[data-fxparam-close]"))closeFxParamBrowser();
    });
    function requestHotkeyList(){
      backend.emitEvent("arMixHotkeyIntent",{operation:"LIST"});
    }
    // One bounded transaction; a missing bridge ACK/readback never leaves
    // keyboard capture or the mutation controls permanently locked.
    function clearHotkeyPending(){
      clearTimeout(hotkeyPendingTimer);hotkeyPendingTimer=0;hotkeyPending=null;
    }
    function unconfirmedHotkey(message){
      const showRegistry=!hotkeyCard.hidden&&document.hasFocus();
      clearHotkeyPending();
      closeHotkeyCapture();
      hotkeyRegister.querySelector("[data-hk-feedback]").textContent=message;
      // Never replay an ambiguous mutation. The host may have committed it.
      if(showRegistry)openHotkeyRegister();
      else requestHotkeyList();
    }
    function submitHotkeyMutation(kind,mapping){
      if(hotkeyPending)return;
      const requestId=nextHotkeyRequest();
      hotkeyPending={kind,requestId,mapping};
      hotkeyPendingTimer=setTimeout(()=>{
        if(hotkeyPending?.requestId===requestId)
          unconfirmedHotkey("Confirmation unavailable · check refreshed shortcuts before retry");
      },hotkeyRequestTimeoutMs);
      try{
        // Release capture immediately, not only after a native reply.
        setHotkeyCapture(false);
        backend.emitEvent("arMixHotkeyIntent",kind==="REGISTER"?
          {operation:kind,requestId,mapping}:{operation:kind,requestId,mappingId:mapping.id});
      }catch{
        unconfirmedHotkey("Native connection interrupted · check shortcuts before retry");
      }
    }
    function hotkeyLabel(mapping){
      if(mapping.operation==="PANIC_MUTE")return "Emergency Output Mute";
      if(mapping.operation==="TRIGGER_SOUND_PAD")return "SoundPad · Pad "+(mapping.pad+1);
      const channel=activeNative()?.graph?.channels?.find(c=>c.id===mapping.channelId);
      const name=channel?.name;
      const liveSlot=channel?.inserts?.findIndex(ins=>ins.id===mapping.insertId)??-1;
      const suffix=mapping.operation.startsWith("SET_FX_PARAM_")?
          "VST3 · "+(mapping.paramName||mapping.paramId)+" · "+
          (mapping.operation==="SET_FX_PARAM_TOGGLE"?"Toggle":
           mapping.operation==="SET_FX_PARAM_UP"?"Step +":"Step −"):
        mapping.operation==="SET_FX_RACK_BYPASS"?"FX Rack Power":
        mapping.operation==="SET_FX_SLOT_BYPASS"?
          "FX "+((liveSlot>=0?liveSlot:Number(mapping.slot))+1)+" · Power":
        mapping.operation==="SET_MUTE"?"Mute":"Solo";
      return (name||"Channel "+mapping.channelId)+" · "+suffix;
    }
    const specialKeys={
      Backspace:[8,"Backspace"],Tab:[9,"Tab"],Enter:[13,"Enter"],
      NumpadEnter:[13,"Enter"],Pause:[19,"Pause"],CapsLock:[20,"Caps Lock"],
      Escape:[27,"Esc"],Space:[32,"Space"],PageUp:[33,"Page Up"],
      PageDown:[34,"Page Down"],End:[35,"End"],Home:[36,"Home"],
      ArrowLeft:[37,"Left"],ArrowUp:[38,"Up"],ArrowRight:[39,"Right"],ArrowDown:[40,"Down"],
      PrintScreen:[44,"Print Screen"],Insert:[45,"Insert"],Delete:[46,"Delete"],
      NumpadMultiply:[106,"Num *"],NumpadAdd:[107,"Num +"],NumpadSubtract:[109,"Num −"],
      NumpadDecimal:[110,"Num ."],NumpadDivide:[111,"Num /"],
      NumpadClear:[12,"Clear"],
      NumLock:[144,"Num Lock"],ScrollLock:[145,"Scroll Lock"],
      Semicolon:[186,";"],Equal:[187,"="],Comma:[188,","],Minus:[189,"-"],
      Period:[190,"."],Slash:[191,"/"],Backquote:[192,"`"],
      BracketLeft:[219,"["],Backslash:[220,"\\"],BracketRight:[221,"]"],
      Quote:[222,"'"],IntlBackslash:[226,"Intl \\"]
    };
    function shortcutLabel(vk,mods){
      const special=Object.values(specialKeys).find(k=>k[0]===vk);
      const label=vk>=0x70&&vk<=0x87?"F"+(vk-0x6f):
        vk>=0x60&&vk<=0x69?"Num "+(vk-0x60):
        special?special[1]:String.fromCharCode(vk);
      return [(mods&2)?"Ctrl":null,(mods&1)?"Alt":null,
        (mods&4)?"Shift":null,(mods&8)?"Win":null,label].filter(Boolean).join(" + ");
    }
    function openHotkeyRegister(){
      hotkeyRegister.hidden=false;
      place(hotkeyRegister,Math.round((innerWidth-580)/2),62);
      requestHotkeyList();
      hotkeyRegister.querySelector("[data-hk-search]")?.focus({preventScroll:true});
    }
    function paintHotkeyRegister(){
      const target=hotkeyRegister.querySelector("[data-hk-list]");
      const filter=hotkeyRegister.querySelector("[data-hk-search]").value.toLowerCase();
      target.replaceChildren();
      const countByChord=new Map();
      for(const row of hotkeyEntries)if(row.status==="REGISTERED"){
        const key=row.vk+":"+row.modifiers;
        countByChord.set(key,(countByChord.get(key)||0)+1);
      }
      for(const mapping of hotkeyEntries){
        const title=hotkeyLabel(mapping),chord=shortcutLabel(mapping.vk,mapping.modifiers);
        if(!(title+" "+chord+" "+mapping.scope).toLowerCase().includes(filter))continue;
        const row=document.createElement("div");row.className="hk-row";
        const shared=countByChord.get(mapping.vk+":"+mapping.modifiers)||0;
        const mappingStatus=mapping.status==="SHADOWED_BY_PANIC"?"PANIC priority":
          mapping.status==="SHADOWED_BY_SOUND_PAD"?"SoundPad priority":
          mapping.status==="REGISTERED"&&shared>1?"GROUP · "+shared:
          mapping.status||"UNAVAILABLE";
        for(const [index,value] of [chord,title,mapping.scope,mappingStatus].entries()){
          const cell=document.createElement("span");cell.textContent=value;
          if(index===3){
            cell.className="hk-status";
            if(mapping.status==="SHADOWED_BY_PANIC")
              cell.setAttribute("aria-description","Saved shortcut is paused while the global emergency shortcut uses the same key.");
          }
          row.appendChild(cell);
        }
        const actions=document.createElement("span");actions.className="hk-actions";
        for(const action of ["Edit","Delete"]){
          const button=document.createElement("button");button.type="button";
          button.textContent=action;
          button.addEventListener("click",()=>{
            if(hotkeyPending)return;
            if(action==="Edit")openHotkeyCapture({
              channelId:mapping.channelId,operation:mapping.operation,
              slot:mapping.slot,insertId:mapping.insertId,
              catalogId:mapping.catalogId,paramId:mapping.paramId,
              paramName:mapping.paramName,pad:mapping.pad,
              label:title,scope:mapping.scope},mapping);
            else {
              submitHotkeyMutation("DELETE",mapping);
            }
          });
          actions.appendChild(button);
        }
        row.appendChild(actions);target.appendChild(row);
      }
      if(!target.childElementCount){
        const empty=document.createElement("div");empty.className="armix-hk-state";
        empty.textContent=hotkeyEntries.length?"No matching hotkeys":"No registered shortcuts";
        target.appendChild(empty);
      }
    }
    function setHotkeyCapture(active){
      backend.emitEvent("arMixHotkeyCapture",{enabled:Boolean(active)});
    }
    function closeHotkeyCapture(){
      hotkeyCard.hidden=true;hotkeyTarget=null;hotkeyEdit=null;hotkeyChord=null;
      setHotkeyCapture(false);
    }
    function openHotkeyCapture(target,editing=null){
      if(!target||hotkeyPending)return;
      closeHotkeyCapture();
      hotkeyTarget={...target,sessionId:target.scope==="SESSION"?hotkeySession:""};
      hotkeyEdit=editing;
      hotkeyCard.querySelector("[data-hk-title]").textContent=
        editing?"CHANGE HOTKEY":"ASSIGN HOTKEY";
      hotkeyChord=editing?{vk:editing.vk,modifiers:editing.modifiers}:null;
      $("armixHkTarget").textContent=target.label;
      $("armixHkChord").textContent=hotkeyChord?
        shortcutLabel(hotkeyChord.vk,hotkeyChord.modifiers):"Press any key or combination";
      $("armixHkError").textContent=target.operation==="SET_FX_SLOT_BYPASS"||
        target.operation==="SET_FX_RACK_BYPASS"?
        "Reuse a compatible FX shortcut to control both. Click Save to confirm.":
        "Shared with OBS · works in background. Click Save to confirm.";
      hotkeyCard.querySelector("[data-hk-save]").disabled=!hotkeyChord;
      hotkeyCard.hidden=false;
      place(hotkeyCard,Math.round((innerWidth-286)/2),Math.round(innerHeight/3));
      setHotkeyCapture(true);
      hotkeyCard.tabIndex=-1;hotkeyCard.focus({preventScroll:true});
    }
    function keyToVk(code,key){
      if(/^Key[A-Z]$/.test(code))return /^[a-z]$/i.test(key)?key.toUpperCase().charCodeAt(0):code.charCodeAt(3);
      if(/^Digit[0-9]$/.test(code))return code.charCodeAt(5);
      // Num Lock off sends navigation VKs, not VK_NUMPADn. Match what
      // GetAsyncKeyState observes rather than merely the physical location.
      if(/^Numpad[0-9]$/.test(code)||code==="NumpadDecimal"){
        const navigation={End:35,ArrowDown:40,PageDown:34,ArrowLeft:37,
          Clear:12,ArrowRight:39,Home:36,ArrowUp:38,PageUp:33,Insert:45,Delete:46};
        if(Object.prototype.hasOwnProperty.call(navigation,key))return navigation[key];
        if(code==="NumpadDecimal")return 110;
        return 0x60+Number(code.slice(6));
      }
      if(/^F([1-9]|1[0-9]|2[0-4])$/.test(code))return 0x6f+Number(code.slice(1));
      return specialKeys[code]?.[0]??null;
    }
    document.addEventListener("keydown",e=>{
      if(hotkeyCard.hidden||hotkeyPending)return;
      e.preventDefault();e.stopImmediatePropagation();
      if(e.repeat)return;
      // Modifier-only press is normal while composing a chord, not an error.
      if(/^(Control|Alt|Shift|Meta)(Left|Right)$/.test(e.code)||e.key==="AltGraph")return;
      const vk=keyToVk(e.code,e.key),modifiers=(e.altKey?1:0)|
        (e.ctrlKey?2:0)|(e.shiftKey?4:0)|(e.metaKey?8:0);
      if(hotkeyTarget?.operation==="TRIGGER_SOUND_PAD"&&!modifiers&&(vk===32||vk===13)){
        hotkeyChord=null;
        $("armixHkChord").textContent="Press any key or combination";
        $("armixHkError").textContent="Space and Enter activate the focused pad · choose another shortcut";
        hotkeyCard.querySelector("[data-hk-save]").disabled=true;
        return;
      }
      if(!vk){
        $("armixHkError").textContent="Key not recognized · press another key";
        return;
      }else{
        hotkeyChord={vk,modifiers};
        $("armixHkChord").textContent=shortcutLabel(vk,modifiers);
        $("armixHkError").textContent="Ready to save · other applications keep receiving this key";
      }
      hotkeyCard.querySelector("[data-hk-save]").disabled=!hotkeyChord;
    },true);
    // Native focus revocation also works if WebView missed its blur event.
    // Returning to the window never silently reacquires old capture authority.
    backend.addEventListener("arMixHotkeyCaptureRevoked",()=>{
      if(!hotkeyCard.hidden&&!hotkeyPending)closeHotkeyCapture();
    });
    window.addEventListener("focus",()=>{
      if(!hotkeyCard.hidden&&!hotkeyPending)closeHotkeyCapture();
    });
    document.addEventListener("visibilitychange",()=>{
      if(document.hidden&&!hotkeyCard.hidden)closeHotkeyCapture();
    });
    // Window blur below always releases capture; a pending mutation retains
    // only its bounded confirmation state, not the keyboard.
    hotkeyCard.addEventListener("click",e=>{
      if(e.target.closest("[data-hk-cancel]"))return closeHotkeyCapture();
      if(!e.target.closest("[data-hk-save]")||!hotkeyTarget||!hotkeyChord||
         hotkeyPending)return;
      const mapping={
        id:hotkeyEdit?.id||"hk-"+Date.now().toString(36)+"-"+(++hotkeySerial),
        scope:hotkeyTarget.scope,sessionId:hotkeyTarget.sessionId,
        channelId:hotkeyTarget.channelId||"",operation:hotkeyTarget.operation,
        vk:hotkeyChord.vk,modifiers:hotkeyChord.modifiers,
        ...(hotkeyTarget.operation==="TRIGGER_SOUND_PAD"?{pad:hotkeyTarget.pad}:{}),
        ...((hotkeyTarget.operation==="SET_FX_SLOT_BYPASS"||
             hotkeyTarget.operation.startsWith("SET_FX_PARAM_"))?
          {slot:hotkeyTarget.slot,insertId:hotkeyTarget.insertId}:{}),
        ...(hotkeyTarget.operation.startsWith("SET_FX_PARAM_")?
          {catalogId:hotkeyTarget.catalogId,paramId:hotkeyTarget.paramId,
           paramName:hotkeyTarget.paramName}:{})
      };
      $("armixHkError").textContent="Registering and saving in native host…";
      hotkeyCard.querySelector("[data-hk-save]").disabled=true;
      submitHotkeyMutation("REGISTER",mapping);
    });
    hotkeyRegister.addEventListener("click",e=>{
      if(e.target.closest("[data-hk-register-close]")){
        hotkeyRegister.hidden=true;return;
      }
      if(e.target.closest("[data-hk-refresh]"))requestHotkeyList();
      if(e.target.closest("[data-hk-panic]"))openHotkeyCapture({
        scope:"APP",operation:"PANIC_MUTE",channelId:"",
        label:"Emergency · Mute Hardware Output"});
    });
    hotkeyRegister.querySelector("[data-hk-search]").addEventListener("input",paintHotkeyRegister);
    $("armixHotkeyRegisterOpen")?.addEventListener("click",openHotkeyRegister);
    backend.addEventListener("arMixSoundPadAssignHotkey",pad=>{
      if(!Number.isInteger(pad)||pad<0||pad>=(window.ArSonSoundPadVM?.palette.length??0))return;
      const target={scope:"APP",operation:"TRIGGER_SOUND_PAD",pad,label:"SoundPad · Pad "+(pad+1)};
      openHotkeyCapture(target,hotkeyEntries.find(m=>sameHotkeyTarget(m,target))||null);
    });
    backend.addEventListener("arMixHotkeyFxGroupAck",ack=>{
      if(hotkeyRegister.hidden||hotkeyPending||ack?.ok!==false)return;
      hotkeyRegister.querySelector("[data-hk-feedback]").textContent=
        "Shared FX shortcut not applied · check each assigned target";
    });
    backend.addEventListener("arMixHotkeyRegistry",state=>{
      if(state?.schema!=="arsonmix.hotkey-registry.v1"||
         !Array.isArray(state.entries))return;
      // An expired/foreign ACK is not a current registry projection.
      // Query again only when no newer transaction owns confirmation.
      if(state.requestId&&state.requestId!==hotkeyPending?.requestId){
        if(!hotkeyPending)requestHotkeyList();
        return;
      }
      const nextSession=String(state.sessionId||"");
      // A new authoritative session supersedes an in-flight session edit.
      // Do not let a late ACK or LIST confirm a mapping from the old mixer.
      // An initially unsaved session may legitimately acquire its first ID
      // in the matching REGISTER ACK; that is not a session replacement.
      if(!state.requestId && hotkeyPending?.mapping?.scope==="SESSION" &&
         hotkeyPending.mapping.sessionId && hotkeyPending.mapping.sessionId!==nextSession){
        clearHotkeyPending();
        closeHotkeyCapture();
        hotkeyRegister.querySelector("[data-hk-feedback]").textContent=
          "Mixer session changed · choose the shortcut in the current mixer";
      }
      hotkeySession=nextSession;
      hotkeyEntries=state.entries;
      if(!hotkeyPending&&!hotkeyCard.hidden&&hotkeyTarget?.scope==="SESSION"&&
         hotkeyTarget.sessionId!==hotkeySession){
        closeHotkeyCapture();
        hotkeyRegister.querySelector("[data-hk-feedback]").textContent=
          "Mixer session changed · choose the shortcut in the current mixer";
      }
      if(hotkeyPending&&state.requestId===hotkeyPending.requestId){
        if(state.status!=="ACCEPTED"){
          $("armixHkError").textContent=state.errorCode==="HOTKEY_ALREADY_MAPPED"?
            "Incompatible shortcut · only distinct FX bypass targets can share a key":
            state.errorCode||"Native registration rejected";
          hotkeyRegister.querySelector("[data-hk-feedback]").textContent=
            state.errorCode||"Native registration rejected";
          hotkeyCard.querySelector("[data-hk-save]").disabled=!hotkeyChord;
          clearHotkeyPending();
          if(!hotkeyCard.hidden){
            if(document.hasFocus())setHotkeyCapture(true);
            else closeHotkeyCapture();
          }
        }else{
          hotkeyPending.acked=true;
          requestHotkeyList(); // independent native readback, not optimistic DOM
        }
      }else if(hotkeyPending?.acked&&!state.requestId){
        const p=hotkeyPending;
        const found=hotkeyEntries.find(m=>m.id===p.mapping?.id);
        const confirmed=p.kind==="DELETE"?!hotkeyEntries.some(m=>m.id===p.mapping.id):
          found&&found.vk===p.mapping.vk&&
          found.modifiers===p.mapping.modifiers&&found.operation===p.mapping.operation&&
          found.channelId===p.mapping.channelId&&found.scope===p.mapping.scope&&
          (found.operation!=="TRIGGER_SOUND_PAD"||found.pad===p.mapping.pad)&&
          found.sessionId===(p.mapping.scope==="APP"?"":p.mapping.sessionId||hotkeySession)&&
          (found.operation!=="SET_FX_SLOT_BYPASS"||
           found.insertId===p.mapping.insertId)&&
          (!found.operation.startsWith("SET_FX_PARAM_")||
           (found.insertId===p.mapping.insertId&&
            found.catalogId===p.mapping.catalogId&&
            found.paramId===p.mapping.paramId));
        if(confirmed){
          clearHotkeyPending();
          if(p.kind==="REGISTER")closeHotkeyCapture();
          hotkeyRegister.querySelector("[data-hk-feedback]").textContent="";
        }else{
          unconfirmedHotkey("Native readback mismatch · check refreshed shortcuts before retry");
        }
      }
      paintHotkeyRegister();
    });
    const hotkeyDragBar=hotkeyCard.querySelector(".armix-hk-head");
    hotkeyDragBar.addEventListener("pointerdown",e=>{
      if(e.button!==0||e.target.closest("button"))return;
      dragHotkey={id:e.pointerId,x:e.clientX,y:e.clientY,
        left:hotkeyCard.offsetLeft,top:hotkeyCard.offsetTop};
      hotkeyDragBar.setPointerCapture(e.pointerId);e.preventDefault();
    });
    hotkeyDragBar.addEventListener("pointermove",e=>{
      if(dragHotkey?.id!==e.pointerId)return;
      place(hotkeyCard,dragHotkey.left+e.clientX-dragHotkey.x,
        dragHotkey.top+e.clientY-dragHotkey.y);
    });
    const stopHotkeyDrag=e=>{
      if(dragHotkey?.id!==e.pointerId)return;dragHotkey=null;
      if(hotkeyDragBar.hasPointerCapture(e.pointerId))
        hotkeyDragBar.releasePointerCapture(e.pointerId);
    };
    hotkeyDragBar.addEventListener("pointerup",stopHotkeyDrag);
    hotkeyDragBar.addEventListener("pointercancel",stopHotkeyDrag);
    // Right-click on an actual MUTE/SOLO command, not an entire strip.
    document.addEventListener("contextmenu",e=>{
      // Never expose Chromium/WebView2 browser menu inside the native app.
      e.preventDefault();
      dismissMenu();
      menuMidiTarget=midi?.resolve(e.target)||null;
      if(menuMidiTarget&&["SET_FADER","SET_PAN","SET_GLOBAL_FX_BYPASS"].includes(menuMidiTarget.operation)){
        showMenu(e.clientX,e.clientY,"midi");return;
      }
      const power=e.target.closest?.('[data-action="slotPower"],[data-action="fxOn"]');
       if(power){
         const selected=nativeFxHotkeyTarget(power);
         if(selected){
           menuTrack=scope.findTrack(power);menuSlot=selected.slot??-1;
           menuTarget=selected;requestHotkeyList();
           showMenu(e.clientX,e.clientY,"hotkey");
         }else if(menuMidiTarget)showMenu(e.clientX,e.clientY,"midi");
         return;
       }
       const button=e.target.closest?.('.mx-hw-key[data-action="mute"],.mx-hw-key[data-action="solo"]');
      if(button){
        const track=scope.findTrack(button);
        const operation=button.dataset.action==="mute"?"SET_MUTE":"SET_SOLO";
        const channelId=eligibleHotkey(track,operation);
        if(channelId){
          menuTrack=track;menuSlot=-1;
          menuTarget={kind:"hotkey",channelId,operation,scope:"SESSION",
            label:track.name+" · "+button.dataset.action.toUpperCase()};
          showMenu(e.clientX,e.clientY,"hotkey");
        }else if(menuMidiTarget)showMenu(e.clientX,e.clientY,"midi");
        return;
      }
      const header=e.target.closest?.(".strip-identity-top");
      const row=e.target.closest?.(".fxslot-row:not(.is-empty)");
      const rack=e.target.closest?.(".fx-section");
      if(rack&&!row){
        const track=scope.findTrack(rack);
        if(hooks.rackFileTarget?.(track)){
          menuTrack=track;menuSlot=-1;showMenu(e.clientX,e.clientY,"rack");return;
        }
      }
      if(header){
        const track=scope.findTrack(header);
        if(!track||!["audio","fx","bus","master"].includes(track.kind))return;
        menuTrack=track;menuSlot=-1;
        showMenu(e.clientX,e.clientY,"strip");return;
      }
      if(row){
        const track=scope.findTrack(row),slot=Number(row.dataset.slot);
        const paramTarget=fxParameterOwner(track,slot);
        const orbitTarget=hooks.orbitTarget(track,slot);
        if(!paramTarget&&!orbitTarget){
          if(hooks.rackFileTarget?.(track)){
            menuTrack=track;menuSlot=-1;showMenu(e.clientX,e.clientY,"rack");
          }
          return;
        }
        menuTrack=track;menuSlot=slot;menuTarget=orbitTarget||paramTarget;
        showMenu(e.clientX,e.clientY,paramTarget?"fx":"orbit");
      }
    },true);
    menu.addEventListener("click",e=>{
      const btn=e.target.closest("[data-menu]");if(!btn)return;
      const action=btn.dataset.menu,track=menuTrack,slot=menuSlot;
      const selected=menuTarget,selectedMidi=menuMidiTarget;
      if(action.startsWith("midi-")){dismissMenu();midi?.choose(action,selectedMidi);return;}
      // Read coordinates before dismissMenu(): hidden menu offset is zero.
      const originX=menu.offsetLeft,originY=menu.offsetTop+menu.offsetHeight;
      if(action.startsWith("rack-")){
        const op={"rack-save":"SAVE","rack-save-single":"SAVE_SINGLE","rack-open":"OPEN","rack-insert":"INSERT",
          "rack-deactivate":"DEACTIVATE"}[action];
        dismissMenu();if(op)hooks.rackFile?.(track,op,slot,selected?.insertId);return;
      }
      if(action==="hotkey-register"){dismissMenu();openHotkeyRegister();return;}
      if(action==="convert-reverb-return"){
        // Explicit conversion changes serial dry attenuation and creates a
        // new wet-only lease; no destructive implicit drag interpretation.
        dismissMenu();hooks.convertReverbReturn?.(track,slot);return;
      }
      if(action==="fx-param-last"||action==="fx-param-browse"){
        const mode=action==="fx-param-last"?"last":"browse";
        dismissMenu();openFxParamBrowser(track,slot,mode,originX,originY);return;
      }
      if(action==="hotkey-add"&&selected?.kind==="hotkey"){
        const existing=hotkeyEntries.find(m=>sameHotkeyTarget(m,selected));
         dismissMenu();openHotkeyCapture(selected,existing||null);return;
      }
      if(action==="hotkey-remove"&&selected?.kind==="hotkey"){
         const existing=hotkeyEntries.find(m=>sameHotkeyTarget(m,selected));
         dismissMenu();
         if(existing&&!hotkeyPending){
           submitHotkeyMutation("DELETE",existing);
         }
         return;
       }
       if(action==="hotkey-mute"||action==="hotkey-solo"){
        const operation=action==="hotkey-mute"?"SET_MUTE":"SET_SOLO";
        const channelId=eligibleHotkey(track,operation);
        dismissMenu();
        if(channelId){
          const target={channelId,operation,scope:"SESSION",
            label:track.name+" · "+(operation==="SET_MUTE"?"MUTE":"SOLO")};
          openHotkeyCapture(target,hotkeyEntries.find(m=>sameHotkeyTarget(m,target))||null);
        }
        return;
      }
      if(action==="group-selected"||action==="ungroup-selected"){
        dismissMenu();
        if(action==="group-selected")hooks.groupSelected?.();
        else hooks.ungroupSelected?.();
        return;
      }
      if(action==="delete"){
        dismissMenu();deleteStrip(track);return;
      }
      dismissMenu();
      if(action==="performance-check"){hooks.performanceCheck?.(track,slot);return;}
      if(action==="channel-performance-check"){hooks.channelPerformanceCheck?.(track);return;}
      if(action==="latency-check"){
        const anchor=document.querySelector('.strip[data-id="'+track?.id+'"] .strip-identity-top');
        openLatency(track,anchor);return;
      }
      if(action==="rename"){
        const anchor=document.querySelector('.strip[data-id="'+track?.id+'"] .strip-identity-top');
        hooks.renameStrip?.(track,anchor);return;
      }
      if(action!=="orbit")return;
      const actual=hooks.orbitTarget(track,slot);
      if(!selected||selected.insertId!==actual?.insertId||
         selected.channelId!==actual?.channelId||
         selected.authority!==actual?.authority)return;
      orbitTrack=track;orbitSlot=slot;orbitTarget=selected;
      orbitState=null;orbit.hidden=false;
      $("armixOrbitTarget").textContent=track.name+" · FX "+(slot+1);
      $("armixOrbitInfo").textContent="Reading verified VST3 parameters…";
      $("armixOrbitStart").disabled=true;$("armixOrbitStop").disabled=true;
      placeOrbitNear(originX,originY);
      dispatchOrbit("inspect",{shape:Number($("armixOrbitShape").value)});
    });
    backend.addEventListener("arMixNativeOrbitState",paintOrbit);
    orbit.addEventListener("click",e=>{
      if(e.target.closest("[data-orbit-close]")){closeOrbit();return;}
      if(!orbitTrack)return;
      if(e.target.closest("[data-orbit-stop]")){dispatchOrbit("stop");return;}
      if(!e.target.closest("[data-orbit-start]")||!validOrbitValues())return;
      dispatchOrbit("start",{
        shape:Number($("armixOrbitShape").value),
        parameterIndex:Number($("armixOrbitAz").value),
        distanceIndex:Number($("armixOrbitDistance").value),
        elevationIndex:Number($("armixOrbitElevation").value),
        nearDistance:Number($("armixOrbitNear").value),
        farDistance:Number($("armixOrbitFar").value),
        distanceUnit:orbitState?.distanceUnit||"%",
        seconds:Number($("armixOrbitSeconds").value),
        reverse:$("armixOrbitReverse").value==="true"
      });
    });
    orbit.addEventListener("input",()=>{if(orbitState)$("armixOrbitStart").disabled=!validOrbitValues();});
    $("armixOrbitShape").addEventListener("change",()=>{
      if(orbitTrack)dispatchOrbit("inspect",{shape:Number($("armixOrbitShape").value)});
    });
    document.addEventListener("pointerdown",e=>{
      if(!menu.hidden&&!menu.contains(e.target))dismissMenu();
      if(!latencyCard.hidden&&!latencyCard.contains(e.target))closeLatency(false);
    },true);
    document.addEventListener("keydown",e=>{
      if(!menu.hidden&&["ArrowDown","ArrowUp","Home","End"].includes(e.key)){
        const items=[...menu.querySelectorAll('[role=menuitem]:not(:disabled)')];
        if(items.length){e.preventDefault();e.stopImmediatePropagation();const i=items.indexOf(document.activeElement);
          const next=e.key==="Home"?0:e.key==="End"?items.length-1:e.key==="ArrowDown"?(i+1)%items.length:(i<=0?items.length-1:i-1);
          items[next].focus({preventScroll:true});return;}
      }
      if((e.key==="ContextMenu"||(e.key==="F10"&&e.shiftKey))&&!e.repeat){
        const t=midi?.resolve(e.target);
        if(t){e.preventDefault();e.stopImmediatePropagation();dismissMenu();
          menuMidiTarget=t;const r=e.target.getBoundingClientRect();
          // Keyboard invokes the same existing menu/target ownership.
          if(["SET_MUTE","SET_SOLO"].includes(t.operation)){
            const track=scope.findTrack(e.target),id=eligibleHotkey(track,t.operation);
            if(id){menuTrack=track;menuTarget={kind:"hotkey",channelId:id,operation:t.operation,scope:"SESSION",label:track.name+" · "+t.operation.slice(4)};
              showMenu(r.left,r.bottom,"hotkey");return;}
          }
          if(["SET_FX_RACK_BYPASS","SET_FX_SLOT_BYPASS"].includes(t.operation)){
            const selected=nativeFxHotkeyTarget(t.control);
            if(selected){menuTrack=scope.findTrack(t.control);menuSlot=selected.slot??-1;menuTarget=selected;requestHotkeyList();showMenu(r.left,r.bottom,"hotkey");return;}
          }
          showMenu(r.left,r.bottom,"midi");return;
        }
        const identity=e.target.closest?.(".strip-identity-top");
        const track=identity&&scope.findTrack(identity);
        if(track&&hooks.latencyCheckTarget?.(track)){
          e.preventDefault();e.stopImmediatePropagation();dismissMenu();
          menuTrack=track;const r=identity.getBoundingClientRect();showMenu(r.left,r.bottom,"strip");return;
        }
      }
      if(e.key==="Delete"){
        if(e.defaultPrevented||e.repeat||e.ctrlKey||e.altKey||e.metaKey||e.shiftKey||
           !menu.hidden||!hotkeyCard.hidden||!hotkeyRegister.hidden||!fxParamPanel.hidden||!orbit.hidden)return;
        const target=e.target;
        // Only the mixer canvas or a strip identity may initiate deletion.
        // Text fields, faders, plugin tools, dialogs and other controls retain Delete.
        if(target!==document.body&&!target.closest?.(".strip-identity-top,.footer-label .name"))return;
        if(target.closest?.('input,textarea,select,[contenteditable]'))return;
        if([...document.querySelectorAll('[role="dialog"],dialog')].some(el=>
          !el.hidden&&el.getClientRects().length>0&&getComputedStyle(el).visibility!=="hidden"))return;
        const selected=(scope.tracks||[]).filter(t=>t.selected);
        if(selected.length!==1)return;
        const focused=scope.findTrack(target);
        if(focused&&focused.id!==selected[0].id)return;
        if(deleteStrip(selected[0])){e.preventDefault();e.stopImmediatePropagation();}
        return;
      }
      if(e.key!=="Escape")return;
      if(!latencyCard.hidden){e.preventDefault();e.stopImmediatePropagation();closeLatency(true);return;}
      if(!menu.hidden){e.preventDefault();e.stopImmediatePropagation();dismissMenu();}
      else if(!fxParamPanel.hidden){e.preventDefault();closeFxParamBrowser();}
      else if(!hotkeyRegister.hidden){e.preventDefault();hotkeyRegister.hidden=true;}
      else if(!orbit.hidden){e.preventDefault();e.stopImmediatePropagation();closeOrbit();}
    },true);
    window.addEventListener("blur",()=>{
      dismissMenu();
      if(!hotkeyCard.hidden)closeHotkeyCapture();
    });
    window.addEventListener("resize",dismissMenu);
    document.addEventListener("scroll",dismissMenu,true);
  }
  if(document.readyState==="loading")document.addEventListener("DOMContentLoaded",install,{once:true});
  else install();
})();
