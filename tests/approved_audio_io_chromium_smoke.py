"""Targeted real Chromium test of the approved Audio I/O panel.
Mock native transport proves DOM -> intent -> ACK -> installed readback, not PCM.
"""
import copy
from pathlib import Path
import sys
import tempfile
from playwright.sync_api import sync_playwright
from native_event_fixture import NATIVE_EVENTS
from approved_native_wire_gain_smoke import snapshot, emit, SOURCE, RECEIVER, open_verified_audio_io, verify_external_output, select_ribbon_workflow

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"scripts"))
import build_approved_native_gui as bundle

def verify_custom_input(page,out):
    errors=[]
    page.on("pageerror",lambda e:errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    # Owner's file group: New is the first toolbar item, with a loaded
    # document-plus icon and no extra word in the visible/accessibility label.
    menu=page.locator("#moreTools")
    assert menu.evaluate("(el)=>el===el.parentElement.firstElementChild")
    menu.locator(":scope > summary").click()
    new=page.locator("#moreTools [data-native-new-project]")
    assert new.is_visible() and new.inner_text()=="New"
    assert page.locator(".command-bar [data-native-extra-output], .command-bar [data-native-first-sound]").count()==0
    assert page.locator("#moreTools .mixer-file-tool").all_text_contents()==["New","Save","Open"]
    page.wait_for_function("()=>{const i=document.querySelector('[data-native-new-project] img');return i&&i.complete&&i.naturalWidth>0}")
    icon=new.locator("img")
    assert icon.get_attribute("src")=="assets/mixer-new.svg" and icon.get_attribute("alt")==""
    menu.locator(":scope > summary").click()
    # Mixer + Anti Noiz may subscribe to the same real JUCE event.
    assert page.evaluate("()=>window.__nativeListenerCount('arMixConsoleSnapshot')") >= 2
    state=snapshot()
    state["workspaceGeneration"]="0"
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        enabledInputs=[0,2,3],inputEndpoints=[
            {"id":"in:"+str(port),"port":port,"callback":index,
             "label":"Mic "+str(port+1),"active":True}
            for index,port in enumerate([0,2,3])])
    emit(page,"arMixConsoleSnapshot",state)
    inventory=open_verified_audio_io(page,state,"inputs")
    # Actual assembled UI: tab content cannot resize the window or hide Close.
    dialog=page.locator(".armix-audio-dialog")
    initial=dialog.bounding_box()
    for tab in ("device","pins","inputs","routing","performance","diagnostics","inputs"):
        button=dialog.locator(f'button[data-audio-tab="{tab}"]')
        if not button.is_enabled(): continue
        button.click()
        bounds=dialog.bounding_box()
        close=dialog.locator("[data-audio-close]")
        assert bounds and initial and abs(bounds["width"]-initial["width"])<1 and abs(bounds["height"]-initial["height"])<1,(tab,bounds,initial)
        assert close.is_visible() and close.evaluate("e=>{const r=e.getBoundingClientRect();return r.top>=0&&r.bottom<=innerHeight&&r.right<=innerWidth}"),tab
        content=dialog.locator(".armix-audio-content")
        content.evaluate("e=>e.scrollTop=e.scrollHeight")
        assert close.evaluate("e=>{const r=e.getBoundingClientRect();return e.contains(document.elementFromPoint(r.x+r.width/2,r.y+r.height/2))}"),tab
        content.evaluate("e=>e.scrollTop=0")
    # Native store fixture: save does not mutate mixer; ACK alone does not
    # publish the preset. Only independent correlated disk readback does.
    inventory["namedPatches"]={"revision":0,"readOnly":False,"entries":[]}
    emit(page,"arMixAudioDeviceInventory",inventory)
    tools=page.locator("[data-audio-input-grid] [data-io-matrix-tools]")
    assert not tools.evaluate("(e)=>e.open")
    assert page.locator("[data-audio-input-grid] .armix-patch-grid").is_visible()
    tools.locator(":scope > summary").click()
    name=page.get_by_label("Preset name",exact=True)
    name.fill("Vocal Stereo")
    page.get_by_label("Preset format",exact=True).select_option("STEREO")
    page.get_by_label("Preset L pin",exact=True).select_option("3")
    page.get_by_label("Preset R pin",exact=True).select_option("3")
    save=page.get_by_role("button",name="Save preset",exact=True)
    assert save.is_disabled()
    page.get_by_label("Preset R pin",exact=True).select_option("0")
    save.click()
    preset_req=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioNamedPatchEdit').at(-1)")
    assert preset_req and preset_req["operation"]=="SAVE" and preset_req["name"]=="Vocal Stereo"
    assert (preset_req["left"],preset_req["right"],preset_req["leftName"],preset_req["rightName"])==(3,0,"Mic 4","Mic 1")
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")==0
    emit(page,"arMixNamedPatchAck",{"requestId":preset_req["requestId"],"ok":True})
    assert page.locator('option[value="preset:fixture-1"]').count()==0
    # Simulate native busy dropping the first read-only request. The edit
    # must not be replayed, and only a correlated readback can settle it.
    page.wait_for_function("(id)=>window.__actions.filter(x=>x.action==='audioNamedPatchRead'&&x.requestId===id).length>=2",arg=preset_req["requestId"])
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='audioNamedPatchEdit').length")==1
    assert page.locator('option[value="preset:fixture-1"]').count()==0
    entry={k:preset_req[k] for k in ("name","side","mode","left","right","leftName","rightName")}
    entry.update(id="fixture-1",available=True)
    inventory["namedPatches"]={"revision":1,"readOnly":False,"entries":[entry]}
    emit(page,"arMixNamedPatchReadback",{"requestId":preset_req["requestId"],
        "active":inventory["active"],"namedPatches":inventory["namedPatches"]})
    row=page.locator("[data-audio-input-grid] tbody tr").filter(has_text="CH03")
    row.wait_for(state="visible")
    select=row.get_by_label("CH03 assignment",exact=True)
    select.select_option("__custom_stereo__")
    left=row.get_by_label("CH03 L pin",exact=True)
    right=row.get_by_label("CH03 R pin",exact=True)
    left.select_option("3")
    right.select_option("3")
    apply=row.get_by_role("button",name="Set stereo pair",exact=True,include_hidden=True)
    assert apply.is_disabled(),"same physical pin must never become stereo"
    right.select_option("0")
    assert apply.is_enabled()
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")==0
    # A complete named preset is applied immediately, without an extra click.
    select.select_option("preset:fixture-1")
    assert apply.is_hidden()
    assert row.locator('[data-mark="L"]').count()==0
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').at(-1)")
    assert req and req["channelId"]==SOURCE and req["mode"]=="STEREO",req
    assert (req["left"],req["right"])==(3,0),req
    assert row.locator('[data-mark="L"]').count()==0,"request alone painted installed crosspoint"
    emit(page,"arMixNativeSourceAck",{"requestId":req["requestId"],"channelId":SOURCE,
        "ok":True,"graphRevision":"3"})
    assert row.locator('[data-mark="L"]').count()==0,"ACK alone painted installed crosspoint"
    state["graph"]["revision"]="3"
    state["graph"]["channels"][0]["source"]={"sourceFormat":"STEREO","portId":"in:3","portIdRight":"in:0"}
    state["mixerSession"]["routeRevision"]="3"
    state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
    emit(page,"arMixConsoleSnapshot",state)
    row.locator('[data-mark="L"]').wait_for(state="visible")
    assert row.locator('.armix-patch-cell').nth(0).get_attribute("data-mark")=="R"
    assert row.locator('.armix-patch-cell').nth(2).get_attribute("data-mark")=="L"
    assert row.locator('[data-draft="true"]').count()==0
    # After installed readback the pending lock must clear without another
    # telemetry snapshot (real regression: old render preceded settlement).
    assert page.get_by_label("Saved input preset",exact=True).is_enabled()
    # Rename is metadata-only; no additional SOURCE operation.
    page.get_by_label("Saved input preset",exact=True).select_option("fixture-1")
    page.get_by_label("Preset name",exact=True).fill("Studio Vocal")
    page.get_by_role("button",name="Save preset",exact=True).click()
    rename=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioNamedPatchEdit').at(-1)")
    assert rename["id"]=="fixture-1" and rename["revision"]==1
    assert rename["name"]=="Studio Vocal"
    emit(page,"arMixNamedPatchAck",{"requestId":rename["requestId"],"ok":True})
    entry["name"]="Studio Vocal"
    inventory["namedPatches"]={"revision":2,"readOnly":False,"fileExchange":True,"entries":[entry]}
    emit(page,"arMixNamedPatchReadback",{"requestId":rename["requestId"],
        "active":inventory["active"],"namedPatches":inventory["namedPatches"]})
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")==1
    assert row.locator('[data-mark="L"]').count()==1
    # Interchange uses accepted metadata, not the current route or ARM state.
    page.get_by_text("Import / Export presets",exact=True).click()
    page.get_by_role("button",name="Export profile",exact=True).click()
    import json
    profile=json.loads(page.get_by_label("I/O profile JSON").input_value())
    assert profile["schema"]=="arsonmix.io-profile.v1" and profile["entries"][0]["name"]=="Studio Vocal"
    assert "id" not in profile["entries"][0] and "available" not in profile["entries"][0]
    # Native save/open transport is separate from mutation. File response
    # is a reviewable draft; only explicit Import submits an edit.
    page.get_by_role("button",name="Save .ario file",exact=True).click()
    file_save=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioNamedProfileFile').at(-1)")
    assert file_save["operation"]=="EXPORT" and file_save["revision"]==2 and "profile" not in file_save
    emit(page,"arMixNamedProfileFileResult",{"requestId":file_save["requestId"],"operation":"EXPORT","ok":True})
    page.get_by_role("button",name="Open .ario file",exact=True).click()
    file_open=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioNamedProfileFile').at(-1)")
    assert file_open["operation"]=="OPEN" and file_open["requestId"]!=file_save["requestId"]
    profile["entries"][0]["name"]="Imported Vocal"
    emit(page,"arMixNamedProfileFileResult",{"requestId":file_save["requestId"],"operation":"OPEN","ok":True,"profile":profile})
    assert json.loads(page.get_by_label("I/O profile JSON").input_value())["entries"][0]["name"]=="Studio Vocal"
    emit(page,"arMixNamedProfileFileResult",{"requestId":file_open["requestId"],"operation":"OPEN","ok":True,"profile":profile})
    assert json.loads(page.get_by_label("I/O profile JSON").input_value())==profile
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='audioNamedPatchEdit').length")==2
    page.get_by_role("button",name="Import profile",exact=True).click()
    imported=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioNamedPatchEdit').at(-1)")
    assert imported["operation"]=="IMPORT" and imported["revision"]==2 and imported["profile"]==profile
    emit(page,"arMixNamedPatchAck",{"requestId":imported["requestId"],"ok":True})
    assert page.locator('option[value="preset:fixture-2"]').count()==0
    new_entry={**entry,"id":"fixture-2","name":"Imported Vocal"}
    inventory["namedPatches"]={"revision":3,"readOnly":False,"entries":[entry,new_entry]}
    # General inventory can arrive before the correlated import readback.
    # Compare against the pre-edit baseline, not this newer observation.
    emit(page,"arMixAudioDeviceInventory",inventory)
    assert page.get_by_label("Saved input preset",exact=True).is_disabled()
    emit(page,"arMixNamedPatchReadback",{"requestId":rename["requestId"],
        "active":inventory["active"],"namedPatches":inventory["namedPatches"]})
    assert page.get_by_label("Saved input preset",exact=True).is_disabled()
    emit(page,"arMixNamedPatchReadback",{"requestId":imported["requestId"],
        "active":{**inventory["active"],"deviceGeneration":inventory["active"]["deviceGeneration"]+1},"namedPatches":inventory["namedPatches"]})
    assert page.get_by_label("Saved input preset",exact=True).is_disabled()
    emit(page,"arMixNamedPatchReadback",{"requestId":imported["requestId"],
        "active":inventory["active"],"namedPatches":inventory["namedPatches"]})
    assert page.get_by_label("Saved input preset",exact=True).is_enabled()
    assert page.locator('option[value="preset:fixture-2"]').count()>0
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")==1
    page.screenshot(path="audio-io-custom-stereo.png")
    # Preset appears on another input strip without creating a new graph
    # authority. Choose it directly; actual wire payload remains physical.
    page.locator("[data-audio-close]").click()
    direct=page.locator('#tracks .strip[data-id="2"] select[data-field="input"]')
    direct.wait_for(state="visible")
    label=direct.locator('option',has_text="Preset · Studio Vocal").first.get_attribute("value")
    direct.select_option(label)
    second=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').at(-1)")
    assert second["requestId"]!=req["requestId"] and (second["left"],second["right"])==(3,0),second
    assert not errors,errors

def toggle_then_snapshot(page, title, state):
    # Same JS task: exercise disclosure activation immediately followed by
    # native reconciliation, before a deferred details toggle event can run.
    page.evaluate("""([title,state])=>{
        const summary=[...document.querySelectorAll('summary')].find(s=>s.textContent===title);
        if(!summary)throw Error('Missing logical disclosure: '+title);
        summary.click();
        window.__nativeListeners.get('arMixConsoleSnapshot')(state);
    }""",[title,state])

def verify_logical_inputs(page,out):
    errors=[]
    page.on("pageerror",lambda e:errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.confirm=()=>{throw Error('Stock confirmation must not be used');};
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        enabledInputs=[0,2,3],inputEndpoints=[
            {"id":"in:"+str(port),"port":port,"callback":index,
             "label":"Mic "+str(port+1),"active":True}
            for index,port in enumerate([0,2,3])])
    state["logicalInputRegistry"]={"revision":"1","ports":[],"references":[]}
    emit(page,"arMixConsoleSnapshot",state)
    open_verified_audio_io(page,state,"inputs")
    page.locator("[data-audio-input-grid] [data-io-matrix-tools] > summary").click()
    title="Session logical inputs"
    summary=page.get_by_text(title,exact=True)
    summary.press("Enter")
    name=page.get_by_label("Logical input name",exact=True)
    assert name.is_visible()
    # Change only a registry revision so native reconciliation rebuilds the
    # editor; closing/opening must survive an immediate snapshot in both directions.
    state["logicalInputRegistry"]["revision"]="2"
    toggle_then_snapshot(page,title,state)
    assert not name.is_visible()
    state["logicalInputRegistry"]["revision"]="3"
    toggle_then_snapshot(page,title,state)
    assert name.is_visible()
    name.fill("Live Vocal")
    page.get_by_role("button",name="Add port",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalInputEdit').at(-1)")
    assert req["operation"]=="ADD" and req["logicalRevision"]=="3"
    portid="9007199254740999"
    emit(page,"arMixLogicalInputAck",{"requestId":req["requestId"],"ok":True,
        "logicalRevision":"4","graphRevision":state["graph"]["revision"]})
    select=page.get_by_label("Logical input port",exact=True)
    assert select.locator("option[value='"+portid+"']").count()==0
    port={"id":portid,"name":"Live Vocal","format":"MONO","bound":False}
    state["logicalInputRegistry"]={"revision":"4","ports":[port],"references":[]}
    emit(page,"arMixConsoleSnapshot",state)
    select.select_option(portid)
    page.get_by_label("Logical L pin",exact=True).select_option("0")
    page.get_by_role("button",name="Apply pin binding",exact=True).click()
    bind=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalInputEdit').at(-1)")
    assert bind["operation"]=="BIND" and bind["portId"]==portid and bind["leftName"]=="Mic 1"
    emit(page,"arMixLogicalInputAck",{"requestId":bind["requestId"],"ok":True,
        "logicalRevision":"5","graphRevision":state["graph"]["revision"]})
    port.update(bound=True,left=0,right=-1,leftName="Mic 1",rightName="",
        backend="ASIO",capture="Test ASIO",playback="Test ASIO")
    state["logicalInputRegistry"]={"revision":"5","ports":[port],"references":[]}
    emit(page,"arMixConsoleSnapshot",state)
    page.get_by_label("Logical input channel",exact=True).select_option(SOURCE)
    page.get_by_role("button",name="Assign to channel",exact=True).click()
    assign=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalInputEdit').at(-1)")
    assert assign["operation"]=="ASSIGN" and assign["channelId"]==SOURCE and assign["portId"]==portid
    emit(page,"arMixLogicalInputAck",{"requestId":assign["requestId"],"ok":False,"error":"fixture reject"})
    assert page.get_by_label("Logical input port",exact=True).is_enabled()
    assert page.get_by_label("Logical input channel",exact=True).locator("option[value='"+SOURCE+"']").inner_text().find("Live Vocal")==-1
    # Simulate an accepted same-graph remap. Publication updates the
    # logical binding immediately, while callback readback completes later.
    ref={"channelId":SOURCE,"portId":portid,"state":"PENDING"}
    state["logicalInputRegistry"]={"revision":"6","ports":[port],"references":[ref]}
    emit(page,"arMixConsoleSnapshot",state)
    assert "Switching input" in select.locator("option[value='"+portid+"']").inner_text()
    ref["state"]="RESOLVED"
    emit(page,"arMixConsoleSnapshot",state)
    assert "Switching input" not in select.locator("option[value='"+portid+"']").inner_text()
    assert not errors,errors

def verify_bus_remap(page,out):
    errors=[]
    page.on("pageerror",lambda e:errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.confirm=()=>{throw Error('Stock confirmation must not be used');};
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        outputArmed=True,enabledOutputs=list(range(8)),
        outputEndpoints=[{"id":"out:"+str(n),"port":n,"callback":n,
                          "label":"ASIO "+str(n+1),"active":True} for n in range(8)])
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[2,3],
        externalOutputs=[{"channelId":SOURCE,"physicalLeft":6,"physicalRight":7,"status":"LIVE"}],
        externalRevision="2",physicalBusPatchSupported=True,physicalBusOutputObserved=True,
        physicalBusSecondaryArmed=False,operatorOutputMuted=False)
    emit(page,"arMixConsoleSnapshot",state)
    open_verified_audio_io(page,state,"routing")
    assert page.locator("[data-audio-hardware-routing]").evaluate("(e)=>e.open")
    rows=page.locator("[data-audio-output-grid] tbody tr")
    main=rows.nth(0);monitor=rows.nth(1)
    assert main.get_by_label("MAIN assignment",exact=True).is_enabled()
    assert main.locator(".armix-patch-cell").nth(0).get_attribute("data-mark")=="L"
    select=main.get_by_label("MAIN assignment",exact=True)
    choices=select.locator("option").all_text_contents()
    assert len(choices)==2 and any(x.startswith("OUT 5/6") for x in choices),choices
    assert not any(x.startswith(("OUT 3/4","OUT 7/8")) for x in choices),choices
    select.select_option(label=next(x for x in choices if x.startswith("OUT 5/6")))
    assert main.locator('[data-draft="true"]').count()==0
    dialog=page.get_by_role("dialog",name="Remap bus output")
    assert dialog.is_visible()
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='routingPhysicalBusOutput')")
    dialog.get_by_role("button",name="Cancel",exact=True).click()
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='routingPhysicalBusOutput')")
    select.select_option(label=next(x for x in choices if x.startswith("OUT 5/6")))
    state["device"]["outputArmed"]=False
    state["operatorOutputMuted"]=True
    emit(page,"arMixConsoleSnapshot",state)
    dialog.get_by_role("button",name="Remap output",exact=True).click()
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='routingPhysicalBusOutput')")
    state["device"]["outputArmed"]=True
    state["operatorOutputMuted"]=False
    emit(page,"arMixConsoleSnapshot",state)
    select=main.get_by_label("MAIN assignment",exact=True)
    select.select_option(label=next(x for x in select.locator("option").all_text_contents() if x.startswith("OUT 5/6")))
    dialog.get_by_role("button",name="Remap output",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingPhysicalBusOutput').at(-1)")
    assert req and req["bus"]=="MAIN" and req["confirmed"] is True,req
    assert (req["previousLeft"],req["previousRight"],req["left"],req["right"])==(0,1,4,5),req
    assert (req["leftName"],req["rightName"])==("ASIO 5","ASIO 6")
    emit(page,"arMixPhysicalBusOutputAck",{"requestId":req["requestId"],"ok":True})
    assert main.locator(".armix-patch-cell").nth(0).get_attribute("data-mark")=="L"
    state["physicalMainOutputs"]=[4,5]
    state["physicalBusOutputObserved"]=False
    emit(page,"arMixConsoleSnapshot",state)
    assert main.locator('[data-draft="true"]').count()==2
    assert main.get_by_label("MAIN assignment",exact=True).count()==0
    state["physicalBusOutputObserved"]=True
    emit(page,"arMixConsoleSnapshot",state)
    assert main.locator('[data-draft="true"]').count()==0
    assert main.locator(".armix-patch-cell").nth(4).get_attribute("data-mark")=="L"
    assert monitor.locator(".armix-patch-cell").nth(2).get_attribute("data-mark")=="L"
    assert state["device"]["enabledOutputs"]==list(range(8))
    # Freed previous MAIN pair becomes a candidate for existing MONITOR.
    select=monitor.get_by_label("MONITOR assignment",exact=True)
    choices=select.locator("option").all_text_contents()
    assert any(x.startswith("OUT 1/2") for x in choices),choices
    assert not any(x.startswith(("OUT 5/6","OUT 7/8")) for x in choices),choices
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='audioDeviceApply')")

    # Separate explicit PDC choice with exactly the same hardware pairs.
    state["monitorTiming"]={"policy":"INDEPENDENT_MONITOR","mainSamples":48,
        "monitorSamples":0,"potentialSaving":48}
    emit(page,"arMixConsoleSnapshot",state)
    local=page.get_by_role("button",name="Align MONITOR only",exact=True)
    assert local.is_disabled(), "timing policy cannot implicitly stop armed outputs"
    state["device"]["outputArmed"]=False
    state["operatorOutputMuted"]=True
    emit(page,"arMixConsoleSnapshot",state)
    local.click()
    timing=page.get_by_role("dialog",name="Monitor timing",exact=True)
    assert timing.is_visible() and "MAIN and independent outputs" in timing.inner_text()
    timing.get_by_role("button",name="Apply timing",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingMonitorTiming').at(-1)")
    assert req["policy"]=="MONITOR_ONLY_ALIGNED" and req["main"]==[4,5] and req["monitor"]==[2,3]
    emit(page,"arMixMonitorTimingAck",{"requestId":req["requestId"],"ok":True,"revision":"3"})
    assert "Singer low latency" in page.locator("[data-monitor-timing-value]").inner_text()
    state["graph"]["revision"]="3"
    state["mixerSession"]["routeRevision"]="3"
    state["physicalBusOutputObserved"]=False
    state["monitorTiming"]={"policy":"MONITOR_ONLY_ALIGNED","mainSamples":48,
        "monitorSamples":23,"potentialSaving":25}
    emit(page,"arMixConsoleSnapshot",state)
    assert local.is_disabled() and "awaiting callback" in page.locator("[data-monitor-timing-value]").inner_text()
    state["physicalBusOutputObserved"]=True
    emit(page,"arMixConsoleSnapshot",state)
    assert "MONITOR aligned only" in page.locator("[data-monitor-timing-value]").inner_text()
    assert "awaiting callback" not in page.locator("[data-monitor-timing-value]").inner_text()
    assert not page.evaluate("()=>window.__actions.some(x=>['audioDeviceApply','monitor'].includes(x.action))")
    assert not errors,errors

def verify_input_matrix_direct_patch(page,out):
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        enabledInputs=[0,1,2,3],inputEndpoints=[
        {"id":"in:"+str(i),"port":i,"callback":i,"label":"Mic "+str(i+1),"active":True} for i in range(4)])
    emit(page,"arMixConsoleSnapshot",state)
    open_verified_audio_io(page,state,"inputs")
    row=page.locator("[data-audio-input-grid] tbody tr").filter(has=page.get_by_label("CH03 assignment",exact=True))
    cell=row.locator(".armix-patch-cell").first
    cell.click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').at(-1)")
    assert req and req["channelId"]==SOURCE and req["left"]==0,req
    assert cell.get_attribute("data-mark")==""
    emit(page,"arMixNativeSourceAck",{"requestId":req["requestId"],"channelId":SOURCE,"ok":True,"graphRevision":"3"})
    state["graph"]["revision"]="3"
    state["graph"]["channels"][0]["source"]={"sourceFormat":req["mode"],"portId":"in:0",**({"portIdRight":"in:1"} if req["mode"]=="STEREO" else {})}
    state["mixerSession"].update(routeRevision="3",channels=copy.deepcopy(state["graph"]["channels"]))
    emit(page,"arMixConsoleSnapshot",state)
    assert cell.get_attribute("data-mark") in ("L","M")
    # Same-revision physical retarget: native target ACK plus independent
    # control readback, while the crossfade receipt is still pending.
    target=row.locator(".armix-patch-cell").nth(2)
    target.click()
    switch=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').at(-1)")
    assert switch["requestId"]!=req["requestId"] and switch["mode"]==req["mode"],switch
    # Capture pairs may overlap: the matrix intentionally supports 2+3,
    # not merely even/odd physical output-style pairs.
    assert 2 in (switch["left"],switch["right"]) and switch["left"]!=req["left"],switch
    emit(page,"arMixNativeSourceAck",{"requestId":switch["requestId"],"channelId":SOURCE,"ok":True,
        "graphRevision":"3","sourceSwitchTicket":"2"})
    assert target.get_attribute("data-mark")=="","ACK alone cannot install a target"
    state["graph"]["channels"][0]["source"]={"sourceFormat":switch["mode"],"portId":"in:"+str(switch["left"]),
        **({"portIdRight":"in:"+str(switch["right"])} if switch["mode"]=="STEREO" else {}),
        "requestedSwitchTicket":"2"}
    state["mixerSession"].update(routeRevision="3",channels=copy.deepcopy(state["graph"]["channels"]))
    emit(page,"arMixConsoleSnapshot",state)
    assert target.get_attribute("data-mark") in ("L","R","M")
    assert target.get_attribute("data-draft")=="true","callback pending is not PCM receipt"
    assert target.is_enabled(),"accepted source target must not block subsequent input edits"
    target.click()
    clear=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').at(-1)")
    assert clear["requestId"]!=switch["requestId"] and clear["mode"]=="NONE",clear
    assert target.get_attribute("data-mark") in ("L","R","M")
    emit(page,"arMixNativeSourceAck",{"requestId":clear["requestId"],"channelId":SOURCE,"ok":True,
        "graphRevision":"3","sourceSwitchTicket":"3"})
    assert target.get_attribute("data-mark") in ("L","R","M"),"ACK alone must not clear an installed pin"
    state["graph"]["channels"][0]["source"]={"sourceFormat":"NONE","requestedSwitchTicket":"3"}
    state["mixerSession"].update(routeRevision="3",channels=copy.deepcopy(state["graph"]["channels"]))
    emit(page,"arMixConsoleSnapshot",state)
    assert cell.get_attribute("data-mark")==""
    assert target.get_attribute("data-mark")==""
    assert row.get_by_label("CH03 assignment",exact=True).locator("option:checked").inner_text()=="None"
    assert target.is_enabled(),"an accepted detach must release the row before the callback"
    target.click()
    again=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').at(-1)")
    assert again["requestId"]!=clear["requestId"] and again["mode"]==switch["mode"],again
    # One pending input must not lock other tracks or install optimistic PCM.
    other=page.get_by_label("CH04 assignment",exact=True)
    other_row=page.locator("[data-audio-input-grid] tbody tr").filter(has=other)
    count=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")
    assert other.is_enabled()
    other.select_option(label="Mono · Mic 2 [IN 2]")
    assert other_row.locator('[data-io-source-work="queued"]').count()==1
    other.select_option(label="Mono · Mic 4 [IN 4]")
    assert "Mic 4" in other_row.locator('[data-io-source-work="queued"]').inner_text()
    assert other_row.locator('[data-mark="M"],[data-mark="L"],[data-mark="R"]').count()==0
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")==count
    other_row.get_by_role("button",name="Keep installed",exact=True).click()
    assert other_row.locator('[data-io-source-work]').count()==0
    other.select_option(label="Mono · Mic 4 [IN 4]")
    emit(page,"arMixNativeSourceAck",{"requestId":clear["requestId"],"channelId":SOURCE,"ok":True,"graphRevision":"3"})
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")==count
    emit(page,"arMixNativeSourceAck",{"requestId":again["requestId"],"channelId":SOURCE,"ok":False,"error":"TEST_INPUT_REJECTED","graphRevision":"3"})
    assert page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length")==count
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("n=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').length===n",arg=count+1)
    queued=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingNativeSourcePatch').at(-1)")
    assert queued["channelId"]==RECEIVER and queued["mode"]=="MONO" and queued["left"]==3,queued
    assert queued["graphRevision"]=="3"
    assert other_row.locator('[data-mark="M"]').count()==0
    emit(page,"arMixNativeSourceAck",{"requestId":queued["requestId"],"channelId":RECEIVER,"ok":True,"graphRevision":"4"})
    state["graph"]["revision"]="4"
    state["graph"]["channels"][1]["source"]={"sourceFormat":"MONO","portId":"in:3"}
    state["mixerSession"].update(routeRevision="4",channels=copy.deepcopy(state["graph"]["channels"]))
    emit(page,"arMixConsoleSnapshot",state)
    assert other_row.locator('.armix-patch-cell').nth(3).get_attribute("data-mark")=="M"
    assert other_row.locator('[data-io-source-work]').count()==0
    assert not page.evaluate("()=>window.__actions.some(x=>['monitor','routingDryStop','audioDeviceApply'].includes(x.action))")

def verify_audio_io_shell(page, out, pin_count):
    page.add_init_script(NATIVE_EVENTS + """window.__JUCE__={backend:{
        emitEvent(){}, ...window.__nativeListenerMethods}};""")
    page.goto((out / "index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state = snapshot()
    state["productionCallbackLive"] = True
    labels = ["Maono HP Out 1", "Maono HP Out 2", "Maono VC Out 1", "Maono VC Out 2",
              "Maono VC Out 3", "Maono VC Out 4", "Maono Loopback 1", "Maono Loopback 2"]
    state["device"].update(
        backend="ASIO", captureDevice="Maono ProStudio 2x2 ASIO", playbackDevice="Maono ProStudio 2x2 ASIO",
        sampleRate=48000, bufferFrames=128, outputArmed=True, enabledOutputs=list(range(pin_count)),
        outputEndpoints=[{"id":f"out:{i}", "port":i, "callback":i, "active":True,
                          "label":labels[i] if i < len(labels) else f"Playback {i+1}"}
                         for i in range(pin_count)])
    state.update(physicalMainOutputs=[0,1], physicalMonitorOutputs=[], externalOutputs=[],
                 externalRevision="8", physicalBusPatchSupported=True, physicalBusOutputObserved=True)
    emit(page,"arMixConsoleSnapshot",state)
    open_verified_audio_io(page,state,"device")
    dialog = page.get_by_role("dialog", name="Audio hardware setup")
    close = page.get_by_role("button", name="Close Audio I/O")
    from approved_floating_window_chromium_smoke import check_clip_and_recover
    check_clip_and_recover(page,".armix-audio-dialog",".armix-audio-dialog .armix-audio-top")
    initial = dialog.bounding_box()
    assert dialog.evaluate("""e=>{const s=getComputedStyle(e),b=getComputedStyle(document.querySelector('#tracks .strip'));return s.backgroundImage===b.backgroundImage&&s.backgroundColor===b.backgroundColor&&s.backgroundSize===b.backgroundSize&&s.backgroundSize.includes('256px 128px');}"""),"Native Audio I/O must share exact brushed chassis"
    for tab in ("Hardware Pins","Inputs","Outputs","Performance","Diagnostics","Audio Device"):
        page.get_by_role("tab", name=tab, exact=True).click()
        assert dialog.bounding_box() == initial, f"{tab} resized the Audio I/O shell"
        assert close.evaluate("(el)=>{const r=el.getBoundingClientRect();return el===document.elementFromPoint(r.x+r.width/2,r.y+r.height/2)}"), tab
        assert dialog.evaluate("(el)=>el.scrollWidth===el.clientWidth"), tab
        if tab == "Outputs" and pin_count > 8:
            matrix = dialog.get_by_role("region", name="Output patch matrix")
            assert matrix.evaluate("(el)=>el.scrollWidth>el.clientWidth")
            row = matrix.locator("tbody tr").filter(has=page.get_by_label("CH03 assignment",exact=True))
            row.get_by_role("button",name=f"CH03 / Playback {pin_count}",exact=True).scroll_into_view_if_needed()
            assert matrix.evaluate("(el)=>el.scrollLeft>0")
            assert row.locator("td").first.bounding_box()["x"] >= matrix.bounding_box()["x"]
    page.get_by_role("tab", name="Audio Device").focus()
    page.keyboard.press("ArrowRight")
    assert page.get_by_role("tab", name="Hardware Pins").get_attribute("aria-selected") == "true"
    page.keyboard.press("Escape")
    assert dialog.is_hidden()
    assert page.locator("[data-native-io]:focus").count() == 1


def verify_output_matrix_direct_patch(page,out):
    errors=[]
    page.on("pageerror",lambda e:errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        outputArmed=True,enabledOutputs=list(range(8)),
        outputEndpoints=[{"id":"out:"+str(n),"port":n,"callback":n,
                          "label":"ASIO "+str(n+1),"active":True} for n in range(8)])
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[],
        externalOutputs=[],externalRevision="2",physicalBusPatchSupported=True,
        physicalBusOutputObserved=True,physicalBusPatchPending=False,
        physicalBusSecondaryArmed=False,operatorOutputMuted=False)
    emit(page,"arMixConsoleSnapshot",state)
    inventory=open_verified_audio_io(page,state,"routing")
    grid=page.locator("[data-audio-output-grid]")
    assert grid.locator(".armix-custom-stereo").count()==0
    assert grid.get_by_role("button",name="Set stereo pair",exact=True).count()==0
    emit(page,"arMixStatus",{"secondaryOutputReady":True,"secondaryOutputArmed":True,
        "secondaryOutputName":"Realtek HD Audio","secondaryOutputFault":False})
    assert "Realtek HD Audio" in grid.locator("[data-secondary-endpoint]").inner_text()
    assert grid.locator("[data-secondary-endpoint] td").first.inner_text()=="STREAM"
    assert "MONITOR" not in grid.locator("tbody tr > td:first-child").all_inner_texts()
    assert grid.get_by_label("STREAM playback device").input_value()=="Realtek HD Audio"
    assert page.get_by_label("MAIN secondary monitor output").input_value()=="Realtek HD Audio"
    row=grid.locator("tbody tr").filter(has=page.get_by_label("CH03 assignment",exact=True))
    cells=row.locator(".armix-patch-cell")
    assert cells.nth(0).is_disabled() and cells.nth(1).is_disabled()
    assert cells.nth(2).is_enabled() and cells.nth(3).is_enabled()
    # Direct matrix click dispatches once, no Apply or speculative mark.
    cells.nth(2).click()
    assert cells.nth(2).get_attribute("data-mark")==""
    assert not page.get_by_role("dialog",name="External output").is_visible()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingExternalOutput').at(-1)")
    assert req and req["channelId"]==SOURCE and (req["left"],req["right"])==(2,3),req
    assert req["deviceEpoch"]==state["device"]["epoch"] and isinstance(req["deviceEpoch"],str),req
    assert req["revision"]==state["externalRevision"] and isinstance(req["revision"],str),req
    emit(page,"arMixExternalOutputAck",{"requestId":req["requestId"],"ok":True})
    state["externalOutputs"]=[{"channelId":SOURCE,"physicalLeft":2,"physicalRight":3,"status":"LIVE"}]
    emit(page,"arMixConsoleSnapshot",state)
    assert cells.nth(2).get_attribute("data-mark")=="L"
    assert cells.nth(2).get_attribute("data-draft")=="false"
    # Field reproduction: assignment remains valid but physical callback
    # has no receipt while operator output is muted. Clear must not require
    # Resume, source attachment, a new device setup, or an 8s timeout.
    state["device"]["outputArmed"]=False
    state["operatorOutputMuted"]=True
    state["physicalBusOutputObserved"]=False
    state["externalOutputs"][0]["status"]="PENDING"
    emit(page,"arMixConsoleSnapshot",state)
    assert cells.nth(3).is_enabled()
    cells.nth(3).click()
    assert cells.nth(2).get_attribute("data-mark")=="L","unassign must await native readback"
    remove=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingExternalOutput').at(-1)")
    assert (remove["left"],remove["right"])==(-1,-1),remove
    emit(page,"arMixExternalOutputAck",{"requestId":remove["requestId"],"ok":True})
    state["externalOutputs"]=[]
    emit(page,"arMixConsoleSnapshot",state)
    assert cells.nth(2).get_attribute("data-mark")==""
    # Assign while muted, native ACK plus PENDING target readback (not
    # audible PCM) must release row and every unrelated output selector.
    cells.nth(2).click()
    again=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingExternalOutput').at(-1)")
    assert again["requestId"]!=remove["requestId"] and (again["left"],again["right"])==(2,3)
    state["externalOutputs"]=[{"channelId":SOURCE,"physicalLeft":2,"physicalRight":3,"status":"PENDING"}]
    emit(page,"arMixConsoleSnapshot",state)
    assert cells.nth(2).get_attribute("data-mark")=="L"
    assert cells.nth(3).is_disabled(),"readback alone does not settle an outstanding edit"
    emit(page,"arMixExternalOutputAck",{"requestId":again["requestId"],"ok":True})
    assert cells.nth(3).is_enabled(),"a late ACK settles against the existing readback without another snapshot"
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='monitor'&&x.value===true)")
    row.get_by_label("CH03 assignment",exact=True).select_option(label="None")
    final=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingExternalOutput').at(-1)")
    assert final["requestId"]!=again["requestId"] and (final["left"],final["right"])==(-1,-1)
    emit(page,"arMixExternalOutputAck",{"requestId":final["requestId"],"ok":True})
    state["externalOutputs"]=[]
    emit(page,"arMixConsoleSnapshot",state)
    assert cells.nth(2).get_attribute("data-mark")==""
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='audioDeviceApply'||(x.action==='monitor'&&x.value===true))")
    assert not errors,errors

def verify_logical_outputs(page,out):
    errors=[]
    page.on("pageerror",lambda e:errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.confirm=()=>{throw Error('Stock confirmation must not be used');};
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        outputArmed=True,enabledOutputs=list(range(6)),
        outputEndpoints=[{"id":"out:"+str(n),"port":n,"callback":n,
            "label":"ASIO "+str(n+1),"active":True} for n in range(6)])
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[],
        externalOutputs=[],externalRevision="2",physicalBusPatchSupported=True,
        physicalBusOutputObserved=True,physicalBusSecondaryArmed=False,operatorOutputMuted=False,
        logicalOutputRegistry={"revision":"1","ports":[],"references":[]})
    emit(page,"arMixConsoleSnapshot",state)
    open_verified_audio_io(page,state,"routing")
    assert page.locator("[data-audio-hardware-routing]").evaluate("(e)=>e.open")
    page.locator("[data-audio-output-grid] [data-io-matrix-tools] > summary").click()
    title="Session logical outputs"
    page.get_by_text(title,exact=True).click()
    name=page.get_by_label("Logical output name",exact=True)
    assert name.is_visible() and name.is_enabled()
    # Reopen on a fresh armed snapshot; metadata and individual external
    # destinations do not require an operator STOP.
    page.get_by_text(title,exact=True).click()
    assert not name.is_visible()
    state["physicalBusSecondaryArmed"]=True
    toggle_then_snapshot(page,title,state)
    assert name.is_visible() and name.is_enabled()
    name.fill("Stage Amp")
    page.get_by_role("button",name="Add port",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalOutputEdit').at(-1)")
    assert req["operation"]=="ADD" and req["logicalRevision"]=="1"
    portid="9007199254740999"
    rev=state["graph"]["revision"]
    emit(page,"arMixLogicalOutputAck",{"requestId":req["requestId"],"ok":True,
        "logicalRevision":"2","graphRevision":rev})
    select=page.get_by_label("Logical output port",exact=True)
    assert select.locator("option[value='"+portid+"']").count()==0
    port={"id":portid,"name":"Stage Amp","format":"STEREO","bound":False}
    state["logicalOutputRegistry"]={"revision":"2","ports":[port],"references":[]}
    emit(page,"arMixConsoleSnapshot",state)
    select.select_option(portid)
    page.get_by_label("Logical output stereo pair",exact=True).select_option("4")
    page.get_by_role("button",name="Apply output pair",exact=True).click()
    page.get_by_role("dialog",name="Logical output").get_by_role("button",name="Apply output",exact=True).click()
    bind=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalOutputEdit').at(-1)")
    assert bind["operation"]=="BIND" and bind["confirmed"] is True
    assert (bind["left"],bind["right"],bind["leftName"],bind["rightName"])==(4,5,"ASIO 5","ASIO 6")
    emit(page,"arMixLogicalOutputAck",{"requestId":bind["requestId"],"ok":True,
        "logicalRevision":"3","graphRevision":rev})
    port.update(bound=True,left=4,right=5,leftName="ASIO 5",rightName="ASIO 6",
        backend="ASIO",playback="Test ASIO")
    state["logicalOutputRegistry"]={"revision":"3","ports":[port],"references":[]}
    emit(page,"arMixConsoleSnapshot",state)
    channel=page.get_by_label("Logical output channel",exact=True)
    channel.select_option(SOURCE)
    page.get_by_role("button",name="Assign to channel",exact=True).click()
    page.get_by_role("dialog",name="Logical output").get_by_role("button",name="Apply output",exact=True).click()
    assign=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalOutputEdit').at(-1)")
    assert assign["operation"]=="ASSIGN" and assign["channelId"]==SOURCE and assign["portId"]==portid
    emit(page,"arMixLogicalOutputAck",{"requestId":assign["requestId"],"ok":False,"error":"fixture reject"})
    assert channel.is_enabled()
    assert "Stage Amp" not in channel.locator("option[value='"+SOURCE+"']").inner_text()
    page.get_by_role("button",name="Assign to channel",exact=True).click()
    page.get_by_role("dialog",name="Logical output").get_by_role("button",name="Apply output",exact=True).click()
    assign=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalOutputEdit').at(-1)")
    new_rev=rev # same PCM graph, local external target only
    emit(page,"arMixLogicalOutputAck",{"requestId":assign["requestId"],"ok":True,
        "logicalRevision":"4","graphRevision":new_rev})
    assert "Stage Amp" not in channel.locator("option[value='"+SOURCE+"']").inner_text()
    state["graph"]["revision"]=new_rev
    state["mixerSession"]["routeRevision"]=new_rev
    state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
    state["logicalOutputRegistry"]={"revision":"4","ports":[port],
        "references":[{"channelId":SOURCE,"portId":portid,"role":"EXTERNAL","state":"PENDING"}]}
    state["externalOutputs"]=[{"channelId":SOURCE,"physicalLeft":4,"physicalRight":5,"status":"PENDING"}]
    state["externalRevision"]=new_rev
    emit(page,"arMixConsoleSnapshot",state)
    assert "Stage Amp" in channel.locator("option[value='"+SOURCE+"']").inner_text()
    row=page.locator("[data-audio-output-grid] tbody tr").filter(has_text="CH03")
    assert row.get_by_label("CH03 assignment",exact=True).count()==0
    assert row.locator(".armix-patch-cell").nth(4).get_attribute("data-mark")=="L"
    # Live disconnect and shared external edits remain available.
    # Physical MAIN/MONITOR changes remain gated.
    state["device"]["outputArmed"]=True
    state["operatorOutputMuted"]=False
    state["physicalBusSecondaryArmed"]=True
    emit(page,"arMixConsoleSnapshot",state)
    assert channel.is_enabled()
    # Native replay protection survives WebView recreation. Preserve the
    # accepted live state, reload only the presentation, and make CLEAR the
    # first logical-I/O request of the new page (old serial would be 1 again).
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='monitor'||x.action==='secondaryOutputEnable'||x.action==='audioDeviceApply')")
    page.reload()
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    emit(page,"arMixConsoleSnapshot",state)
    open_verified_audio_io(page,state,"routing")
    tools=page.locator("[data-audio-output-grid] [data-io-matrix-tools]")
    if not tools.evaluate("(e)=>e.open"):
        tools.locator(":scope > summary").click()
    disclosure=page.get_by_text(title,exact=True)
    if not disclosure.evaluate("(e)=>e.parentElement.open"):
        disclosure.click()
    assert channel.is_enabled()
    channel.select_option(SOURCE)
    page.get_by_label("Logical output port",exact=True).select_option(portid)
    assert page.get_by_role("button",name="Assign to channel",exact=True).is_enabled()
    assert page.get_by_role("button",name="Apply output pair",exact=True).is_enabled()
    # A shared external alias remains editable; MAIN assignment does not.
    other=next(c["id"] for c in state["graph"]["channels"] if c["id"]!=SOURCE and c["role"]=="INPUT")
    state["logicalOutputRegistry"]["references"].append({"channelId":other,"portId":portid,"role":"EXTERNAL","state":"RESOLVED"})
    state["logicalOutputRegistry"]["revision"]="5"
    emit(page,"arMixConsoleSnapshot",state)
    assert page.get_by_role("button",name="Apply output pair",exact=True).is_enabled()
    assert page.get_by_role("button",name="Unbind port",exact=True).is_enabled()
    mainid=next(c["id"] for c in state["graph"]["channels"] if c["role"]=="MAIN")
    channel.select_option(mainid)
    assert page.get_by_role("button",name="Assign to channel",exact=True).is_disabled()
    channel.select_option(SOURCE)
    state["logicalOutputRegistry"]["references"].pop()
    state["logicalOutputRegistry"]["revision"]="6"
    emit(page,"arMixConsoleSnapshot",state)
    clear=page.get_by_role("button",name="Clear logical assignment",exact=True)
    assert clear.is_enabled()
    clear.click()
    page.get_by_role("dialog",name="Logical output").get_by_role("button",name="Clear output",exact=True).click()
    removed=page.evaluate("()=>window.__actions.filter(x=>x.action==='routingLogicalOutputEdit').at(-1)")
    assert removed["operation"]=="CLEAR" and removed["channelId"]==SOURCE and removed["confirmed"] is True
    assert removed["graphRevision"]==new_rev and removed["logicalRevision"]=="6"
    assert removed["requestId"].startswith("logical-io-") and len(removed["requestId"])<=64
    assert removed["requestId"]!=req["requestId"],"new WebView must not replay the old first request"
    # A late ACK from the destroyed page cannot settle the new request.
    emit(page,"arMixLogicalOutputAck",{"requestId":req["requestId"],"ok":False,"error":"old page ACK"})
    assert clear.is_disabled() and "Stage Amp" in channel.locator("option[value='"+SOURCE+"']").inner_text()
    emit(page,"arMixLogicalOutputAck",{"requestId":removed["requestId"],"ok":True,
        "logicalRevision":"7","graphRevision":new_rev})
    assert "Stage Amp" in channel.locator("option[value='"+SOURCE+"']").inner_text()
    state["logicalOutputRegistry"]={"revision":"7","ports":[port],"references":[]}
    state["externalOutputs"]=[]
    emit(page,"arMixConsoleSnapshot",state)
    assert "Stage Amp" not in channel.locator("option[value='"+SOURCE+"']").inner_text()
    assert clear.is_disabled()
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='monitor'||x.action==='secondaryOutputEnable'||x.action==='audioDeviceApply')")
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='routingPhysicalExternalOutput')")
    assert not errors,errors

def verify_io_defaults(page,out):
    errors=[]
    page.on("pageerror",lambda e:errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.confirm=()=>{throw Error('Stock confirmation must not be used');};
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        outputArmed=False,enabledOutputs=list(range(6)),
        outputEndpoints=[{"id":"out:"+str(n),"port":n,"callback":n,
            "label":"ASIO "+str(n+1),"active":True} for n in range(6)])
    port={"id":"9007199254740999","name":"Stage Amp","format":"STEREO","bound":False}
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[],externalOutputs=[],
        externalRevision="2",physicalBusPatchSupported=True,physicalBusOutputObserved=True,
        physicalBusSecondaryArmed=False,operatorOutputMuted=True,
        logicalInputRegistry={"revision":"1","ports":[],"references":[]},
        logicalOutputRegistry={"revision":"2","ports":[port],"references":[]},
        ioDefaults={"revision":"0","readOnly":False,"canLoad":False,"inputs":0,"outputs":0})
    emit(page,"arMixConsoleSnapshot",state)
    open_verified_audio_io(page,state,"routing")
    assert page.locator("[data-audio-hardware-routing]").evaluate("(e)=>e.open")
    page.locator("[data-audio-output-grid] [data-io-matrix-tools] > summary").click()
    save=page.get_by_role("button",name="Make Default",exact=True)
    load=page.get_by_role("button",name="Load Default",exact=True)
    clear=page.get_by_role("button",name="Clear Default",exact=True)
    assert save.is_enabled() and load.is_disabled() and clear.is_disabled()
    save.click()
    page.get_by_role("dialog",name="I/O defaults").get_by_role("button",name="Make Default",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioIoDefaults').at(-1)")
    assert req["operation"]=="SAVE" and req["revision"]=="0" and req["outputRevision"]=="2"
    assert req["confirmed"] is True and "ports" not in req
    emit(page,"arMixIoDefaultsAck",{"requestId":req["requestId"],"ok":True,"revision":"1",
        "inputRevision":"1","outputRevision":"2"})
    assert save.is_disabled() and clear.is_disabled()
    state["ioDefaults"]={"revision":"1","readOnly":False,"canLoad":False,"inputs":0,"outputs":1}
    emit(page,"arMixConsoleSnapshot",state)
    assert save.is_enabled() and clear.is_enabled() and load.is_disabled()
    # Native authority reports a pristine empty mixer; no browser inference.
    state["logicalOutputRegistry"]={"revision":"3","ports":[],"references":[]}
    state["ioDefaults"]["canLoad"]=True
    emit(page,"arMixConsoleSnapshot",state)
    assert save.is_disabled() and load.is_enabled()
    load.click()
    page.get_by_role("dialog",name="I/O defaults").get_by_role("button",name="Load Default",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioIoDefaults').at(-1)")
    assert req["operation"]=="LOAD" and req["revision"]=="1" and req["outputRevision"]=="3"
    emit(page,"arMixIoDefaultsAck",{"requestId":req["requestId"],"ok":True,"revision":"1",
        "inputRevision":"2","outputRevision":"4"})
    assert load.is_disabled() and save.is_disabled()
    state["logicalInputRegistry"]["revision"]="2"
    state["logicalOutputRegistry"]={"revision":"4","ports":[port],"references":[]}
    state["ioDefaults"]["canLoad"]=False
    emit(page,"arMixConsoleSnapshot",state)
    assert save.is_enabled() and load.is_disabled()
    clear.click()
    page.get_by_role("dialog",name="I/O defaults").get_by_role("button",name="Clear Default",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='audioIoDefaults').at(-1)")
    emit(page,"arMixIoDefaultsAck",{"requestId":req["requestId"],"ok":False,"error":"fixture reject"})
    assert clear.is_enabled()
    assert not page.evaluate("()=>window.__actions.some(x=>x.action==='routingLogicalOutputEdit')")
    assert not errors,errors

def verify_additional_output(page,out):
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods}};""")
    errors=[]
    page.on("pageerror",lambda error:errors.append(str(error)))
    page.goto((out / "index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",outputArmed=True,
        enabledOutputs=list(range(8)),
        outputEndpoints=[{"id":"out:"+str(i),"port":i,"callback":i,
                          "label":"Maono "+str(i+1),"active":True} for i in range(8)])
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[],
                 externalRevision="2",externalOutputs=[])
    emit(page,"arMixConsoleSnapshot",state)
    live={"monitor":True,"directRouteAuthorized":True,"adaptiveClockActive":False,
          "diagnosticRoute":"NORMAL","dryRoutingLab":{"hasAcceptedRoute":True},
          "secondaryOutputReady":False,"secondaryOutputArmed":False}
    emit(page,"arMixStatus",live)
    page.get_by_label("MAIN secondary monitor output").select_option("__armix_settings__")
    panel=page.get_by_role("dialog",name="Additional Output")
    assert panel.is_visible()
    assert panel.evaluate("""e=>{const s=getComputedStyle(e),b=getComputedStyle(document.querySelector('#tracks .strip'));return s.backgroundImage===b.backgroundImage&&s.backgroundColor===b.backgroundColor&&s.backgroundSize===b.backgroundSize;}"""),"Additional Output chassis"
    assert page.evaluate("()=>typeof window.__arMixOpenAdditionalOutput")== "undefined"
    inventory_req=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputInventory').at(-1)")
    assert inventory_req["action"]=="secondaryOutputInventory"
    emit(page,"arMixSecondaryOutputInventory",{"requestId":"foreign","outputs":["Speakers"]})
    assert panel.get_by_role("button",name="Enable output",exact=True).is_disabled()
    emit(page,"arMixSecondaryOutputInventory",{"requestId":inventory_req["requestId"],"outputs":["CABLE Input","Speakers"]})
    assert panel.get_by_label("Windows playback device").input_value()=="CABLE Input"
    # Same list, different verified preference must update selection.
    panel.get_by_role("button",name="Refresh").click()
    inventory_req=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputInventory').at(-1)")
    assert inventory_req["force"] is True
    emit(page,"arMixSecondaryOutputInventory",{"requestId":inventory_req["requestId"],
         "outputs":["CABLE Input","Speakers"],"preferredOutput":"Speakers","hasSavedOutput":True})
    assert panel.get_by_label("Windows playback device").input_value()=="Speakers"
    panel.get_by_role("button",name="Refresh").click()
    inventory_req=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputInventory').at(-1)")
    emit(page,"arMixSecondaryOutputInventory",{"requestId":inventory_req["requestId"],
         "outputs":["CABLE Input","Speakers"],"preferredOutput":"","hasSavedOutput":True})
    assert panel.get_by_label("Windows playback device").input_value()==""
    assert panel.get_by_role("button",name="Enable output",exact=True).is_disabled()
    panel.get_by_label("Windows playback device").select_option("CABLE Input")
    panel.get_by_role("button",name="Enable output",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputEnable').at(-1)")
    assert req["value"]=="CABLE Input" and req["requestId"]
    assert req["inventoryId"]==inventory_req["requestId"]
    emit(page,"arMixSecondaryOutputAck",{"requestId":"wrong","action":req["action"],"ok":False})
    assert panel.get_by_role("button",name="Enable output",exact=True).is_disabled()
    emit(page,"arMixSecondaryOutputAck",{"requestId":req["requestId"],"action":req["action"],"ok":False,"error":"Endpoint rejected"})
    assert panel.get_by_role("alert").inner_text()=="Endpoint rejected"
    panel.get_by_role("button",name="Enable output",exact=True).click()
    req=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputEnable').at(-1)")
    emit(page,"arMixSecondaryOutputAck",{"requestId":req["requestId"],"action":req["action"],"ok":True,"preferenceSaved":True,"endpoint":"CABLE Input"})
    assert panel.get_by_role("button",name="Enable output",exact=True).is_disabled()
    live.update(secondaryOutputReady=True,secondaryOutputName="CABLE Input")
    emit(page,"arMixStatus",live)
    assert panel.get_by_role("button",name="Enable output",exact=True).is_disabled()
    live["secondaryOutputArmed"]=True
    emit(page,"arMixStatus",live)
    assert panel.get_by_role("button",name="Disconnect").is_enabled()
    assert not panel.get_by_role("button",name="Separate headphone mix").is_visible()
    assert page.evaluate("()=>window.__actions.filter(a=>['monitor','secondaryOutputArm'].includes(a.action)).length")==0
    panel.get_by_role("button",name="Close Additional Output").click()
    # Audio I/O uses the same control instance inline, without another dialog.
    inventory=open_verified_audio_io(page,state,"routing")
    inline=page.locator("[data-audio-extra-output]")
    assert inline.get_by_label("Windows playback device").is_visible()
    assert page.locator("[data-audio-hardware-routing]").evaluate("(e)=>e.open")
    assert inline.get_by_role("button",name="Disconnect").is_enabled()
    assert not panel.is_visible()
    assert page.locator("[data-extra-device]").count()==1
    assert page.locator("[data-audio-output-matrix]").get_by_text("MAIN MIRROR",exact=False).is_visible()
    # Fault recovery is native-owned; a lost sink must not look enabled.
    live.update(secondaryOutputReady=False,secondaryOutputArmed=False,
                secondaryOutputFault=True,secondaryOutputRecovering=True,
                secondaryOutputRecoveryName="CABLE Input")
    emit(page,"arMixStatus",live)
    assert inline.locator("[data-extra-status]").inner_text().startswith("Reconnecting")
    assert inline.get_by_role("button",name="Enable output",exact=True).is_disabled()
    assert inline.get_by_role("button",name="Disconnect").is_enabled()
    assert page.locator("[data-audio-output-matrix]").get_by_text("RECOVERING",exact=True).is_visible()
    live.update(secondaryOutputReady=True,secondaryOutputArmed=True,
                secondaryOutputFault=False,secondaryOutputRecovering=False)
    emit(page,"arMixStatus",live)
    assert inline.locator("[data-extra-status]").inner_text().startswith("Enabled")
    # Disconnect is also available during a later recovery.
    live.update(secondaryOutputReady=False,secondaryOutputArmed=False,
                secondaryOutputFault=True,secondaryOutputRecovering=True)
    emit(page,"arMixStatus",live)
    inline.get_by_role("button",name="Disconnect").click()
    req=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputStop').at(-1)")
    # Stop completion includes the native durable-preference receipt. Without
    # it the saved endpoint must remain disconnectable, not falsely cleared.
    emit(page,"arMixSecondaryOutputAck",{"requestId":req["requestId"],"action":req["action"],"ok":True,"preferenceSaved":True})
    live.update(secondaryOutputReady=False,secondaryOutputArmed=False,secondaryOutputName="",
                secondaryOutputFault=False,secondaryOutputRecovering=False,secondaryOutputRecoveryName="")
    emit(page,"arMixStatus",live)
    assert inline.get_by_role("button",name="Disconnect").is_disabled()
    assert not page.locator("[data-audio-output-matrix]").get_by_text("MAIN MIRROR",exact=False).count()
    live["directRouteAuthorized"]=False
    emit(page,"arMixStatus",live)
    assert inline.get_by_role("button",name="Set up audio").is_visible()
    inline.get_by_role("button",name="Set up audio").click()
    assert page.locator('button[data-audio-tab="device"]').get_attribute("aria-selected")=="true"
    live["directRouteAuthorized"]=True
    emit(page,"arMixStatus",live)
    # Owner field regression: a8b0ad3 opened the generic JUCE selector
    # instead of the active driver's own control panel. A driver without
    # panel capability must not expose or dispatch the action.
    page.locator('button[data-audio-tab="device"]').click()
    driver_panel=page.locator("[data-audio-driver-panel]")
    inventory["active"]["hasControlPanel"]=False
    emit(page,"arMixAudioDeviceInventory",inventory)
    assert driver_panel.is_hidden()
    before=page.evaluate("()=>window.__actions.filter(a=>['audioDriverPanel','audioSetup','audioDeviceApply'].includes(a.action)).length")
    driver_panel.evaluate("el=>el.click()") # stale queued DOM click, not a visible operator action
    assert page.evaluate("()=>window.__actions.filter(a=>['audioDriverPanel','audioSetup','audioDeviceApply'].includes(a.action)).length")==before
    inventory["active"]["hasControlPanel"]=True
    emit(page,"arMixAudioDeviceInventory",inventory)
    assert driver_panel.is_visible() and driver_panel.is_enabled()
    driver_panel.click()
    dispatched=page.evaluate("()=>window.__actions.filter(a=>['audioDriverPanel','audioSetup','audioDeviceApply'].includes(a.action))")
    assert len(dispatched)==before+1,dispatched
    assert dispatched[-1]=={"action":"audioDriverPanel","driver":inventory["active"]["playbackDevice"],
        "deviceGeneration":inventory["active"]["deviceGeneration"]},dispatched[-1]
    assert driver_panel.is_visible(),"Vendor panel action must not close Audio I/O"
    assert not page.evaluate("()=>window.__actions.some(a=>a.action==='audioSetup')"),"Never substitute JUCE Audio Device Selector"
    print("ASIO_VENDOR_PANEL_DIRECT_DISPATCH_PASS (mock transport; physical driver HWND not tested)")
    assert not errors,errors


def verify_main_monitor_shortcut(page,out):
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods}};""")
    page.goto((out / "index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",outputArmed=True,
        enabledOutputs=list(range(8)),
        outputEndpoints=[{"id":"out:"+str(i),"port":i,"callback":i,
                          "label":"Maono "+str(i+1),"active":True} for i in range(8)])
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[],
                 externalRevision="2",externalOutputs=[])
    emit(page,"arMixConsoleSnapshot",state)
    live={"monitor":True,"directRouteAuthorized":True,"adaptiveClockActive":False,
          "diagnosticRoute":"NORMAL","dryRoutingLab":{"hasAcceptedRoute":True},
          "secondaryOutputReady":False,"secondaryOutputArmed":False}
    emit(page,"arMixStatus",live)
    mon=page.get_by_label("MAIN secondary monitor output")
    assert mon.is_visible() and mon.input_value()==""
    req=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputInventory').at(-1)")
    assert req and req["requestId"]
    emit(page,"arMixSecondaryOutputInventory",{"requestId":req["requestId"],
         "outputs":["CABLE Input","Speakers","USB DAC"]})
    assert mon.input_value()==""
    assert page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputEnable').length")==0
    primary_select=page.locator(".strip.master select[data-field=output]")
    primary=primary_select.input_value()
    assert primary_select.locator("option",has_text="Configure audio output…").count()==1
    mon.select_option("USB DAC")
    enable=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputEnable').at(-1)")
    assert enable["value"]=="USB DAC" and enable["inventoryId"]==req["requestId"]
    assert mon.input_value()=="" and mon.is_disabled()
    emit(page,"arMixSecondaryOutputAck",{"requestId":enable["requestId"],"action":enable["action"],"ok":True})
    assert mon.input_value()==""
    live.update(secondaryOutputReady=True,secondaryOutputArmed=True,secondaryOutputName="USB DAC")
    emit(page,"arMixStatus",live)
    assert mon.input_value()=="USB DAC"
    assert page.locator(".strip.master select[data-field=output]").input_value()==primary
    # GAIN/FX mode rebuilds strips even while native telemetry is unchanged.
    before=page.evaluate("()=>window.__actions.length")
    for view in ("gainView","fxView"):
        page.locator("#"+view).click()
        assert mon.is_enabled() and mon.input_value()=="USB DAC"
        assert page.locator(".strip.master select[data-field=output]").input_value()==primary
        assert page.evaluate("()=>window.__actions.length")==before
    inventory=open_verified_audio_io(page,state,"routing")
    # Opening the I/O surface requests a fresh Windows endpoint inventory.
    # Respond to that exact native request, not a stale pre-open receipt.
    latest=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputInventory').at(-1)")
    if latest and latest["requestId"]!=req["requestId"]:
        emit(page,"arMixSecondaryOutputInventory",{"requestId":latest["requestId"],
             "outputs":["CABLE Input","Speakers","USB DAC"]})
    matrix_mon=page.get_by_label("STREAM playback device",exact=True)
    assert matrix_mon.input_value()=="USB DAC"
    matrix_mon.select_option("")
    stop=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputStop').at(-1)")
    assert stop["requestId"] and mon.input_value()=="USB DAC"
    emit(page,"arMixSecondaryOutputAck",{"requestId":stop["requestId"],"action":stop["action"],"ok":True})
    live.update(secondaryOutputReady=False,secondaryOutputArmed=False,secondaryOutputName="")
    emit(page,"arMixStatus",live)
    assert mon.input_value()=="" and matrix_mon.input_value()==""
    matrix_mon.select_option("Speakers")
    second=page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryOutputEnable').at(-1)")
    assert second["requestId"]!=enable["requestId"] and second["value"]=="Speakers"
    assert matrix_mon.input_value()=="" and mon.input_value()==""
    emit(page,"arMixSecondaryOutputAck",{"requestId":second["requestId"],"action":second["action"],"ok":True})
    live.update(secondaryOutputReady=True,secondaryOutputArmed=True,secondaryOutputName="Speakers")
    emit(page,"arMixStatus",live)
    assert matrix_mon.input_value()=="Speakers" and mon.input_value()=="Speakers"
    assert page.evaluate("()=>window.__actions.filter(a=>['monitor','secondaryOutputArm','audioDeviceApply'].includes(a.action)).length")==0
    # A separate buffer change reuses the existing verified device transaction.
    inventory["active"]["buffers"]=[128,256,512,state["device"]["bufferFrames"]]
    emit(page,"arMixAudioDeviceInventory",inventory)
    page.locator("[data-audio-close]").click()
    select_ribbon_workflow(page,"io")
    buffer=page.locator("select[data-audio-value=buffer]")
    old=state["device"]["bufferFrames"]
    target=256 if old!=256 else 512
    assert buffer.is_enabled() and buffer.input_value()==str(old)
    buffer.select_option(str(target))
    page.wait_for_function("()=>window.__actions.some(a=>a.action==='audioDeviceApply')")
    apply=page.evaluate("()=>window.__actions.filter(a=>a.action==='audioDeviceApply').at(-1)")
    assert apply["config"]["bufferSize"]==target,apply
    assert buffer.is_disabled() and buffer.input_value()==str(old)
    assert page.locator(".armix-audio-dialog").is_hidden()

def verify_independent_output(page,out,legacy_empty=False):
    """Two-pin native fixture: one mode action, no manual mute/arm ritual."""
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods}};""")
    errors=[]
    page.on("pageerror",lambda error:errors.append(str(error)))
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["workspaceGeneration"]="0"
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        outputArmed=True,enabledOutputs=[0,1],
        outputEndpoints=[{"id":"out:"+str(i),"port":i,"callback":i,
            "label":"ASIO "+str(i+1),"active":True} for i in range(2)])
    state["graph"]["capabilities"]["supportedOps"].append("SET_SEND_ENABLED")
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[],externalOutputs=[],
                 physicalBusPatchSupported=True,physicalBusOutputObserved=True,physicalBusSecondaryArmed=True,
                 secondaryMainOnly=False,externalRevision="2")
    emit(page,"arMixConsoleSnapshot",state)
    live={"monitor":True,"directRouteAuthorized":True,"adaptiveClockActive":False,
          "diagnosticRoute":"NORMAL","dryRoutingLab":{"hasAcceptedRoute":True,"busOutputObserved":True,
          "secondaryMainOnly":False,"epoch":state["device"]["epoch"],"nativeBus":{"graphRevision":"2"}},
          "secondaryOutputReady":True,"secondaryOutputArmed":True,"secondaryOutputName":"CABLE Input"}
    emit(page,"arMixStatus",live)
    page.get_by_label("MAIN secondary monitor output").select_option("__armix_settings__")
    panel=page.get_by_role("dialog",name="Additional Output")
    req=page.evaluate("()=>window.__actions.at(-1)")
    emit(page,"arMixSecondaryOutputInventory",{"requestId":req["requestId"],"outputs":["CABLE Input"]})
    if not legacy_empty:
        # Actual GUI source assignment is independent of the physical pair,
        # uses the accepted ChannelId, and waits for callback readback.
        live.update(secondaryProgrammeSourceId="0",secondaryProgrammeSourceValid=True,
                    secondaryProgrammeSourceApplied=True)
        emit(page,"arMixStatus",live)
        source=panel.get_by_label("Secondary programme source")
        channel=next(ch for ch in state["graph"]["channels"] if ch["role"] in ("INPUT","GROUP","FX_RETURN"))
        assert source.is_visible() and source.is_enabled() and source.input_value()=="0"
        source.select_option(channel["id"])
        source_req=page.evaluate("()=>window.__actions.at(-1)")
        assert source_req["action"]=="secondaryOutputSource"
        assert source_req["value"]=={"channelId":channel["id"],"deviceEpoch":state["device"]["epoch"],
            "graphRevision":"2","rosterRevision":"2","workspaceGeneration":"0"}
        assert source.input_value()=="0" and source.is_disabled()
        emit(page,"arMixSecondaryOutputAck",{"requestId":source_req["requestId"],"action":source_req["action"],"ok":True})
        assert source.is_disabled()
        live.update(secondaryProgrammeSourceId=channel["id"],secondaryProgrammeSourceApplied=False)
        emit(page,"arMixStatus",live)
        assert source.input_value()==channel["id"] and source.is_disabled()
        live["secondaryProgrammeSourceApplied"]=True
        emit(page,"arMixStatus",live)
        assert source.is_enabled() and source.input_value()==channel["id"]
        assert panel.locator("[data-extra-mode]").inner_text()=="Independent programme"
        assert panel.locator("[data-extra-mix]").is_disabled()
        source.select_option("0")
        restore=page.evaluate("()=>window.__actions.at(-1)")
        assert restore["action"]=="secondaryOutputSource" and restore["value"]["channelId"]=="0"
        emit(page,"arMixSecondaryOutputAck",{"requestId":restore["requestId"],"action":restore["action"],"ok":True})
        live.update(secondaryProgrammeSourceId="0",secondaryProgrammeSourceApplied=True)
        emit(page,"arMixStatus",live)
        assert source.is_enabled() and source.input_value()=="0"
        print("SECONDARY_PROGRAMME_SOURCE_READBACK_PASS",flush=True)
    button=panel.get_by_role("button",name="Separate headphone mix")
    assert button.is_enabled()
    button.click()
    req=page.evaluate("()=>window.__actions.at(-1)")
    assert req["action"]=="secondaryOutputSplit"
    assert req["value"]=={"enabled":True,"smart":True,"deviceEpoch":state["device"]["epoch"],
        "graphRevision":"2","rosterRevision":"2"}
    emit(page,"arMixSecondaryOutputAck",{"requestId":"foreign","action":req["action"],"ok":False})
    assert button.is_disabled()
    emit(page,"arMixSecondaryOutputAck",{"requestId":req["requestId"],"action":req["action"],"ok":True,"graphRevision":"3"})
    assert button.is_disabled()
    live["dryRoutingLab"].update(secondaryMainOnly=True,busOutputObserved=False)
    live.update(secondaryOutputArmed=False,secondaryOutputRecovering=True,secondaryOutputRecoveryName="CABLE Input")
    emit(page,"arMixStatus",live)
    assert panel.get_by_role("button",name="Use same mix").is_disabled()
    assert panel.get_by_role("button",name="Disconnect").is_enabled()
    # Even observed live status with new graph revision cannot complete
    # until the accepted console snapshot and physical pair arrive.
    live["dryRoutingLab"].update(busOutputObserved=True,nativeBus={"graphRevision":"3"})
    live.update(secondaryOutputArmed=True,secondaryOutputRecovering=False)
    emit(page,"arMixStatus",live)
    assert panel.get_by_role("button",name="Use same mix").is_disabled()
    state.update(secondaryMainOnly=True,physicalMainOutputs=[],physicalMonitorOutputs=[0,1])
    state["graph"].update(revision="3",rosterRevision="3")
    monitor_id="987654321"
    monitor={"id":monitor_id,"name":"MONITOR","role":"MONITOR","processingFormat":"STEREO",
             "controls":{"faderDb":0,"pan":0,"mute":False,"solo":False},"inserts":[],"sends":[]}
    state["graph"]["channels"].append(monitor)
    state["graph"]["destinations"].append({k:monitor[k] for k in ("id","role","name")})
    monitor_edge={"edgeId":"9223372036854775900","from":SOURCE,"to":monitor_id,
        "primaryOutput":False,"gainLinear":.25,"tap":"PRE_FADER","enabled":True,"sendEnabled":True,"signalKind":"AUDIO"}
    if not legacy_empty:
        state["graph"]["rosterRevision"]="4" # creation + starter in one graph publication
        state["graph"]["edges"].append(monitor_edge)
    state["mixerSession"].update(routeRevision="3",rosterRevision=state["graph"]["rosterRevision"],
        channels=copy.deepcopy(state["graph"]["channels"]))
    emit(page,"arMixConsoleSnapshot",state)
    # The preceding status is fresh; accepted snapshot settles without
    # waiting for another event, including graph projection.
    assert panel.get_by_role("button",name="Use same mix").is_enabled()
    assert panel.locator("[data-extra-status]").inner_text().startswith("Enabled")
    starter=panel.get_by_role("button",name="Create headphone mix")
    if legacy_empty:
        assert starter.is_enabled()
        assert "PRE-fader" in panel.locator("[data-extra-mix-hint]").inner_text()
        starter.click()
        req=page.evaluate("()=>window.__actions.at(-1)")
        assert req["action"]=="secondaryMonitorStarter" and req["value"]["graphRevision"]=="3"
        emit(page,"arMixSecondaryOutputAck",{"requestId":req["requestId"],"action":req["action"],"ok":True,"graphRevision":"4"})
        assert starter.is_disabled()
        state["graph"].update(revision="4",rosterRevision="4")
        state["graph"]["edges"].append(monitor_edge)
        state["mixerSession"].update(routeRevision="4",rosterRevision="4")
        emit(page,"arMixConsoleSnapshot",state)
        live["dryRoutingLab"]["nativeBus"]["graphRevision"]="4"
        emit(page,"arMixStatus",live)
    else:
        assert page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryMonitorStarter').length")==0
    assert not starter.is_visible()
    assert panel.get_by_role("button",name="Use same mix").is_enabled()
    assert "preserved" in panel.locator("[data-extra-mix-hint]").inner_text()
    # Destination navigation is the existing SOF, not a second mixer or native write.
    edit=panel.get_by_role("button",name="Edit headphone mix")
    assert edit.is_enabled()
    before=page.evaluate("()=>window.__actions.length")
    edit.click()
    assert not panel.is_visible()
    assert page.locator("#ribbon-tab-mixer").get_attribute("aria-selected")=="true"
    assert page.locator("#sofToggle").is_visible()
    assert page.locator("#mixContext").inner_text()=="MONITOR MIX"
    mon=page.get_by_label("MAIN secondary monitor output")
    # SOF rebuilds MAIN; the accepted route must be painted immediately,
    # with no injected telemetry, timeout, or synthetic native action.
    assert mon.is_enabled() and mon.input_value()=="__armix_split__"
    assert page.evaluate("()=>window.__actions.length")==before
    pfl=page.locator('#tracks .strip[data-id="1"] [data-action="cue"]')
    assert pfl.is_disabled()
    state["nativePfl"]={"selectable":True,"available":False,"deviceEpoch":state["device"]["epoch"],
        "graphRevision":state["graph"]["revision"],"eligible":[SOURCE],
        "requested":"","applied":"","settled":True}
    emit(page,"arMixConsoleSnapshot",state)
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="false"
    pfl.click()
    cue=page.evaluate("()=>window.__actions.at(-1)")
    assert cue["action"]=="routingNativePfl" and cue["channelId"]==SOURCE and cue["enabled"] is True
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="false"
    emit(page,"arMixNativePflAck",{"requestId":cue["requestId"],"ok":True})
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="false"
    state["nativePfl"].update(requested=SOURCE,settled=False)
    emit(page,"arMixConsoleSnapshot",state)
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="true"
    state["nativePfl"].update(available=True,applied=SOURCE,settled=True)
    emit(page,"arMixConsoleSnapshot",state)
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="true"
    before=page.evaluate("()=>window.__actions.length")
    select_ribbon_workflow(page,"mixer")
    # Reproduce a transient admission lock on the entry button while SOF is
    # active. The real visible Return to Main must still escape locally.
    page.locator("#sofToggle").evaluate("el=>el.disabled=true")
    escape=page.locator("#ribbonMainMix")
    assert escape.is_visible() and escape.is_enabled()
    escape.click()
    assert page.locator("#mixContext").inner_text()=="MAIN MIX"
    assert page.locator("#gainView").is_enabled() and page.locator("#fxView").is_enabled()
    page.locator("#sofToggle").evaluate("el=>el.disabled=false")
    assert mon.is_enabled() and mon.input_value()=="__armix_split__"
    assert page.evaluate("()=>window.__actions.length")==before
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="true"
    pfl.click()
    clear=page.evaluate("()=>window.__actions.at(-1)")
    assert clear["action"]=="routingNativePfl" and clear["enabled"] is False
    # Readback-before-ACK must also settle without sending another intent.
    state["nativePfl"].update(requested="",applied="",settled=True)
    emit(page,"arMixConsoleSnapshot",state)
    assert pfl.is_enabled()
    emit(page,"arMixNativePflAck",{"requestId":clear["requestId"],"ok":True})
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="false"
    mon.select_option("__armix_settings__")
    panel.get_by_role("button",name="Use same mix").click()
    same=page.evaluate("()=>window.__actions.at(-1)")
    assert same["action"]=="secondaryOutputSplit" and same["value"]["enabled"] is False
    next_rev=str(int(state["graph"]["revision"])+1)
    emit(page,"arMixSecondaryOutputAck",{"requestId":same["requestId"],"action":same["action"],"ok":True,"graphRevision":next_rev})
    state.update(secondaryMainOnly=False,physicalMainOutputs=[0,1],physicalMonitorOutputs=[])
    state["graph"]["revision"]=next_rev
    state["mixerSession"]["routeRevision"]=next_rev
    emit(page,"arMixConsoleSnapshot",state)
    live["dryRoutingLab"].update(secondaryMainOnly=False,nativeBus={"graphRevision":next_rev})
    emit(page,"arMixStatus",live)
    assert panel.get_by_role("button",name="Separate headphone mix").is_enabled()
    assert not panel.get_by_role("button",name="Edit headphone mix").is_visible()
    assert pfl.is_disabled() and pfl.get_attribute("aria-pressed")=="false"
    # Re-enter Separate: no starter transaction and no change to the authored send.
    panel.get_by_role("button",name="Separate headphone mix").click()
    again=page.evaluate("()=>window.__actions.at(-1)")
    assert again["action"]=="secondaryOutputSplit" and again["value"]["enabled"] is True
    next_rev=str(int(next_rev)+1)
    state.update(secondaryMainOnly=True,physicalMainOutputs=[],physicalMonitorOutputs=[0,1])
    state["graph"]["revision"]=next_rev
    state["mixerSession"]["routeRevision"]=next_rev
    emit(page,"arMixConsoleSnapshot",state)
    live["dryRoutingLab"].update(secondaryMainOnly=True,nativeBus={"graphRevision":next_rev})
    emit(page,"arMixStatus",live)
    assert panel.get_by_role("button",name="Use same mix").is_disabled()
    # ACK may be last; no extra status cycle is necessary.
    emit(page,"arMixSecondaryOutputAck",{"requestId":again["requestId"],"action":again["action"],"ok":True,"graphRevision":next_rev})
    assert panel.get_by_role("button",name="Use same mix").is_enabled()
    assert not panel.get_by_role("button",name="Create headphone mix").is_visible()
    assert panel.get_by_role("button",name="Edit headphone mix").is_enabled()
    assert any(e==monitor_edge for e in state["graph"]["edges"])
    assert page.evaluate("()=>window.__actions.filter(a=>a.action==='secondaryMonitorStarter').length")==int(legacy_empty)
    # A real operator can disconnect the Windows endpoint while split is
    # active. MAIN must be recoverable to the original ASIO pins without
    # re-enabling Windows or discarding the authored headphone sends.
    panel.get_by_role("button",name="Disconnect").click()
    stop=page.evaluate("()=>window.__actions.at(-1)")
    assert stop["action"]=="secondaryOutputStop"
    emit(page,"arMixSecondaryOutputAck",{"requestId":stop["requestId"],"action":stop["action"],"ok":True,"preferenceSaved":True})
    live.update(secondaryOutputReady=False,secondaryOutputArmed=False,
                secondaryOutputRecovering=False,secondaryOutputRecoveryName="",secondaryOutputName="")
    emit(page,"arMixStatus",live)
    restore=panel.get_by_role("button",name="Restore MAIN to ASIO")
    assert restore.is_enabled()
    restore.click()
    recover=page.evaluate("()=>window.__actions.at(-1)")
    assert recover["action"]=="secondaryOutputSplit" and recover["value"]["enabled"] is False
    assert restore.is_disabled()
    next_rev=str(int(next_rev)+1)
    emit(page,"arMixSecondaryOutputAck",{"requestId":recover["requestId"],"action":recover["action"],
        "ok":True,"graphRevision":next_rev,"resumeSecondary":False})
    assert restore.is_disabled() # ACK alone cannot declare a new mapping
    state.update(secondaryMainOnly=False,physicalMainOutputs=[0,1],
                 physicalMonitorOutputs=[],physicalBusSecondaryArmed=False)
    state["graph"]["revision"]=next_rev
    state["mixerSession"]["routeRevision"]=next_rev
    emit(page,"arMixConsoleSnapshot",state)
    assert panel.locator("[data-extra-status]").inner_text().startswith("Verifying")
    live["dryRoutingLab"].update(secondaryMainOnly=False,nativeBus={"graphRevision":next_rev})
    emit(page,"arMixStatus",live)
    # Same mix without an armed Windows destination hides the split action.
    # Verify the real element too: hidden controls cannot be activated.
    assert not panel.get_by_role("button",name="Separate headphone mix").is_visible()
    assert panel.locator("[data-extra-mix]").is_disabled()
    assert not panel.get_by_role("button",name="Edit headphone mix").is_visible()
    assert not panel.locator("[data-extra-status]").inner_text().startswith("Verifying")
    assert any(e==monitor_edge for e in state["graph"]["edges"])
    assert page.evaluate("()=>window.__actions.filter(a=>['monitor','secondaryOutputArm','secondaryOutputEnable'].includes(a.action)).length")==0
    assert not errors,errors


def verify_first_sound(page,out,single=False):
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods}};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    pins=[2] if single else [0,2]
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        outputArmed=False,enabledInputs=pins,inputEndpoints=[
            {"id":"in:"+str(i),"port":i,"callback":j,"label":"Mic "+str(i+1),"active":True}
            for j,i in enumerate(pins)])
    emit(page,"arMixConsoleSnapshot",state)
    assert page.locator(".command-bar [data-native-first-sound]").count()==0
    direct=page.locator('#tracks .strip[data-id="1"] select[data-field="input"]')
    assert direct.is_visible() and direct.is_enabled(), "First accepted projection enables channel IN"
    assert page.evaluate("()=>window.__actions.filter(a=>a.action==='routingNativeSourcePatch').length")==0
    assert direct.input_value()=="None"
    label="Mono · Mic 3 [IN 3]"
    assert direct.locator("option").filter(has_text=label).count()==1
    direct.select_option(label)
    assert page.evaluate("()=>window.__actions.filter(a=>a.action==='routingNativeSourcePatch').length")==1
    req=page.evaluate("()=>window.__actions.filter(a=>a.action==='routingNativeSourcePatch').at(-1)")
    assert req["channelId"]==SOURCE and req["left"]==2 and req["mode"]=="MONO"
    assert direct.input_value()=="None", "request alone must not change accepted route"
    emit(page,"arMixNativeSourceAck",{"requestId":req["requestId"],"channelId":SOURCE,"ok":True,"graphRevision":"3"})
    state["graph"].update(revision="3")
    state["graph"]["channels"][0]["source"]={"sourceFormat":"MONO","portId":"in:2"}
    state["mixerSession"].update(routeRevision="3",channels=copy.deepcopy(state["graph"]["channels"]))
    emit(page,"arMixConsoleSnapshot",state)
    assert direct.input_value()==label, "Installed native source readback owns IN"
    assert page.locator(".command-bar [data-native-first-sound]").count()==0
    assert page.evaluate("()=>window.__actions.filter(a=>a.action==='monitor').length")==0


def verify_custom_recovery_routes(page,out):
    """Normal recovery and Player must reuse custom Audio I/O, never JUCE."""
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>document.querySelector('.command-bar > [data-native-io]')")
    assert page.get_by_text("Open JUCE driver recovery",exact=True).count()==0
    page.locator("#moreTools > summary").click()
    page.locator('[data-menu-category="settings"]').click()
    assert page.locator("#moreTools .arNativeAdvancedRecovery").count()==0
    page.locator("#armix-menu-settings").get_by_role("button",name="Audio I/O",exact=True).click()
    dialog=page.locator(".armix-audio-dialog")
    assert dialog.is_visible()
    dialog.locator('[data-audio-tab="diagnostics"]').click()
    dialog.locator(".arNativeAdvancedRecovery > summary").click()
    dialog.get_by_role("button",name="Open Audio I/O recovery").click()
    assert dialog.is_visible()
    assert dialog.count()==1
    page.locator("[data-audio-close]").click()
    assert not dialog.is_visible()
    select_ribbon_workflow(page,"player")
    page.locator("#playerToggle").click()
    emit(page,"arMixPlayerState",{"schema":"arsonmix.player.v1",
        "chooseOutput":True,"error":"Choose a verified MAIN output"})
    before=page.evaluate("()=>window.__actions.filter(a=>a.action==='playerChooseOutput').length")
    page.locator("#playerChooseOutput").click()
    assert page.evaluate("()=>window.__actions.filter(a=>a.action==='playerChooseOutput').length")==before+1
    assert not dialog.is_visible(), "no speculative recovery before native dispatcher"
    # The real ConsoleWindow action validates Player selection and error,
    # then emits arMixOpenAudioIO. Exercise the same reply in this mock.
    emit(page,"arMixOpenAudioIO",True)
    assert dialog.is_visible() and dialog.count()==1
    assert not page.evaluate("""()=>window.__actions.some(a=>
      ['audioSetup','audioDeviceApply'].includes(a.action))""")
    page.locator("[data-audio-close]").click()
    emit(page,"arMixOpenAudioIO",True)
    assert dialog.is_visible() and dialog.count()==1
    assert not page.evaluate("()=>window.__actions.some(a=>a.action==='audioDeviceApply')")

def verify_actionable_field_attention(page,out,screenshot=None):
    page.clock.install()
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction'||name==='arMixConsoleIntent')window.__actions.push({name,...payload});},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    emit(page,"arMixConsoleSnapshot",state)
    select_ribbon_workflow(page,"io")
    out_field=page.locator('.strip.master select[data-field="output"]')
    io=page.locator('.command-bar [data-native-io]')
    mon=page.locator('.strip.master [data-main-monitor]')
    assert out_field.count()==1 and io.count()==1 and mon.count()==1
    assert out_field.get_attribute("data-armix-attention") is None
    assert mon.get_attribute("data-armix-attention") is None
    offline=copy.deepcopy(state)
    offline["productionCallbackLive"]=False
    offline["device"]["outputArmed"]=False
    offline["graph"].update(revision="3",bindingState="NEEDS_REMAP")
    offline["graph"]["capabilities"].update(callbackOwnsChannelIds=False,supportedOps=[])
    offline["mixerSession"].update(routeRevision="3",bindingState="NEEDS_REMAP")
    offline["secondaryOutputFault"]=True
    emit(page,"arMixConsoleSnapshot",offline)
    page.wait_for_function("()=>document.querySelector('.strip.master select[data-field=output]')?.dataset.armixAttention==='review'")
    assert io.get_attribute("data-armix-attention")=="review"
    assert mon.get_attribute("data-armix-attention") is None
    assert "Open Audio I/O" in out_field.get_attribute("aria-description")
    assert page.locator('.strip:not(.master) [data-armix-attention]').count()==0
    assert out_field.evaluate("e=>getComputedStyle(e).outlineStyle")=="solid"
    if screenshot: page.screenshot(path=screenshot)
    io.click()
    hint=page.locator("#armix-playback-attention")
    assert hint.is_visible() and "then Apply" in hint.inner_text()
    assert page.locator('[data-audio-field="playback"]').get_attribute("aria-describedby")== "armix-playback-attention"
    assert not page.evaluate("()=>window.__actions.some(a=>a.action==='audioDeviceApply')")
    page.locator("[data-audio-close]").click()
    page.clock.run_for(2500)
    emit(page,"arMixConsoleSnapshot",offline)
    assert out_field.get_attribute("data-armix-attention")=="review"
    page.clock.run_for(1600)
    emit(page,"arMixConsoleSnapshot",offline)
    assert out_field.get_attribute("data-armix-attention") is None
    assert io.get_attribute("data-armix-attention") is None
    assert "Open Audio I/O" in out_field.get_attribute("aria-description")
    io.click() # remounting the dialog doesn't extend the episode
    assert hint.is_visible()
    assert page.locator('[data-audio-field="playback"]').get_attribute("data-armix-attention") is None
    page.locator("[data-audio-close]").click()
    state["graph"]["revision"]="4"
    state["mixerSession"]["routeRevision"]="4"
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("()=>!document.querySelector('.strip.master select[data-field=output]')?.dataset.armixAttention")
    assert io.get_attribute("data-armix-attention") is None
    # A fresh failure after confirmed recovery may pulse again. Clear it
    # immediately on recovery, without waiting out the full four seconds.
    offline["graph"]["revision"]="5"
    offline["mixerSession"]["routeRevision"]="5"
    emit(page,"arMixConsoleSnapshot",offline)
    assert io.get_attribute("data-armix-attention")=="review"
    state["graph"]["revision"]="6"
    state["mixerSession"]["routeRevision"]="6"
    state["device"]["outputArmed"]=False # a normal muted output is never an incident
    emit(page,"arMixConsoleSnapshot",state)
    assert io.get_attribute("data-armix-attention") is None
    emit(page,"arMixStatus",{"secondaryOutputReady":False,
      "secondaryOutputArmed":False,"secondaryOutputFault":True,"secondaryOutputName":"",
      "dryRoutingLab":{"epoch":state["device"]["epoch"]}})
    assert mon.get_attribute("data-armix-attention") is None
    emit(page,"arMixStatus",{"secondaryOutputReady":False,"secondaryOutputArmed":False,
      "secondaryOutputRecovering":True,"secondaryOutputName":"Stream Cable",
      "dryRoutingLab":{"epoch":state["device"]["epoch"]}})
    assert mon.get_attribute("data-armix-attention") is None
    emit(page,"arMixStatus",{"secondaryOutputReady":False,"secondaryOutputArmed":False,
      "secondaryOutputFault":True,"secondaryOutputName":"Stream Cable",
      "dryRoutingLab":{"epoch":state["device"]["epoch"]}})
    assert mon.get_attribute("data-armix-attention")=="fault"
    assert "Disconnect" in mon.get_attribute("aria-description")
    assert out_field.get_attribute("data-armix-attention") is None
    emit(page,"arMixStatus",{"secondaryOutputReady":True,"secondaryOutputArmed":True,
      "secondaryOutputFault":False,"secondaryOutputName":"Stream Cable",
      "dryRoutingLab":{"epoch":state["device"]["epoch"]}})
    assert mon.get_attribute("data-armix-attention") is None
    assert not page.evaluate("""()=>window.__actions.some(a=>
      a.name==="arMixConsoleIntent"||["audioDeviceApply","secondaryOutputStop","secondaryOutputArm","monitor"].includes(a.action))""")

def verify_independent_field_attention(page,out):
    page.clock.install()
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{emitEvent(name,payload){
        if(name==='arMixAction'||name==='arMixConsoleIntent')window.__actions.push({name,...payload});
      },...window.__nativeListenerMethods}};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["productionCallbackLive"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO",
        outputArmed=True,enabledOutputs=list(range(8)),
        outputEndpoints=[{"id":"out:"+str(n),"port":n,"callback":n,
                          "label":"ASIO "+str(n+1),"active":True} for n in range(8)])
    output={"channelId":SOURCE,"physicalLeft":4,"physicalRight":5,"status":"LIVE"}
    state.update(physicalMainOutputs=[0,1],physicalMonitorOutputs=[],
        externalOutputs=[output],externalRevision="2",physicalBusPatchSupported=True,
        physicalBusOutputObserved=True,physicalBusPatchPending=False,
        physicalBusSecondaryArmed=False,operatorOutputMuted=False)
    ch=state["graph"]["channels"][0]
    insert={"id":"owner-insert-2","catalogId":"Fixture.VST3","name":"Fixture VST3",
            "bypassed":False,"editorFaulted":False,"runtimeFaulted":False}
    ch.update(fxRackBypassed=False,inserts=[insert])
    def publish():
        state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
        emit(page,"arMixConsoleSnapshot",state)
    publish()
    fx=page.locator('button[data-action="openPlugin"]').filter(has_text="Fixture VST3")
    strip=page.locator(".strip").filter(has=fx)
    ext=strip.locator('[data-field="external"]')
    power=strip.locator('[data-action="slotPower"][data-slot="0"]')
    assert fx.count()==1 and ext.count()==1
    assert fx.get_attribute("data-armix-attention") is None
    assert ext.get_attribute("data-armix-attention") is None
    output["status"]="NEEDS_REMAP"
    insert["editorFaulted"]=True
    publish()
    assert fx.get_attribute("data-armix-attention")=="fault"
    assert "audio processing remains independent" in fx.get_attribute("aria-description")
    assert power.get_attribute("aria-pressed")=="true"
    assert ext.get_attribute("data-armix-attention")=="review"
    assert "choose a verified ASIO pair" in ext.get_attribute("aria-description")
    assert ext.is_enabled() and fx.is_enabled()
    assert page.locator('[data-armix-attention]').count()==2
    page.clock.run_for(4100)
    publish()
    assert page.locator('[data-armix-attention]').count()==0
    assert fx.evaluate("e=>e.style.getPropertyValue('color')")==""
    assert "Retry the editor" in fx.get_attribute("aria-description")
    # Unknown/missing FX metadata and a pin inventory mismatch without a
    # native remap status cannot falsely rearm either episode.
    del insert["editorFaulted"]
    del insert["runtimeFaulted"]
    output.update(status="LIVE",physicalLeft=20,physicalRight=21)
    publish()
    assert page.locator('[data-armix-attention]').count()==0
    insert.update(editorFaulted=True,runtimeFaulted=False)
    output["status"]="NEEDS_REMAP"
    publish()
    assert page.locator('[data-armix-attention]').count()==0
    insert.update(editorFaulted=False,runtimeFaulted=False)
    output.update(status="LIVE",physicalLeft=4,physicalRight=5)
    publish()
    assert fx.get_attribute("aria-description") is None
    insert["restoreHeld"]=True
    publish()
    page.clock.run_for(4100)
    publish()
    assert fx.get_attribute("data-fx-unavailable")=="true"
    assert fx.evaluate("e=>getComputedStyle(e).color")=="rgb(250, 131, 139)"
    assert "Saved settings retained" in fx.get_attribute("aria-description")
    assert fx.is_enabled() and ext.is_enabled()
    assert power.get_attribute("aria-pressed")=="false"
    insert["restoreHeld"]=False
    publish()
    assert fx.get_attribute("data-fx-unavailable")=="false"
    assert fx.get_attribute("aria-description") is None
    insert["editorFaulted"]=True
    publish()
    assert fx.get_attribute("data-armix-attention")=="fault"
    assert ext.get_attribute("data-armix-attention") is None
    assert page.evaluate("""()=>window.__actions.every(a=>
      a.name!=="arMixConsoleIntent"&&
      !["routingExternalOutput","routingFxEditor","audioDeviceApply","monitor"].includes(a.action))""")


def verify_startup_audio_setup(page,out,manual=False):
    page.add_init_script(NATIVE_EVENTS + """window.__events=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){window.__events.push({name,payload});},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>document.querySelector('.command-bar > [data-native-io]')")
    dialog=page.locator(".armix-audio-dialog")
    emit(page,"arMixStatus",{"startupAudioSetupRequired":False})
    assert not dialog.is_visible()
    if manual:
        emit(page,"arMixOpenAudioIO",True)
        assert dialog.is_visible()
        assert page.locator("[data-audio-startup-guide]").is_hidden()
        page.locator("[data-audio-close]").click()
    else:
        page.evaluate("""()=>{const d=document.createElement('dialog');d.id='startup-block';document.body.append(d);d.showModal();}""")
        emit(page,"arMixStatus",{"startupAudioSetupRequired":True})
        assert not dialog.is_visible()
        page.evaluate("()=>document.querySelector('#startup-block').remove()")
    emit(page,"arMixStatus",{"startupAudioSetupRequired":True})
    if not manual:
        assert dialog.is_visible()
        assert page.locator("[data-audio-startup-guide]").is_visible()
        assert dialog.locator('[data-audio-tab="device"]').get_attribute("aria-selected")=="true"
        page.locator("[data-audio-close]").click()
    for _ in range(3):
        emit(page,"arMixStatus",{"startupAudioSetupRequired":True})
        assert not dialog.is_visible()
    assert page.evaluate("()=>window.__events.filter(e=>e.name==='arMixAudioSetupPresented').length")==1
    assert page.evaluate("()=>window.__events.filter(e=>e.name==='arMixAction'&&e.payload.action==='audioDeviceInventory').length")==1
    assert not page.evaluate("""()=>window.__events.some(e=>e.name==='arMixAction'&&
      ['audioDeviceApply','monitor','routingNativeSourcePatch','routingExternalOutput'].includes(e.payload.action))""")
    emit(page,"arMixOpenAudioIO",True)
    assert dialog.is_visible() and dialog.count()==1
    page.locator("[data-audio-close]").click()
    # Runtime recovery is passive: no dialog/focus/inventory until user acts.
    inventories="()=>window.__events.filter(e=>e.name==='arMixAction'&&e.payload.action==='audioDeviceInventory').length"
    inventory_before=page.evaluate(inventories)
    for episode in ("1","1","2","2"):
        emit(page,"arMixStatus",{"audioRecoverySetupEpisode":episode})
        assert not dialog.is_visible() and page.evaluate(inventories)==inventory_before
    emit(page,"arMixOpenAudioIO",True)
    assert dialog.is_visible() and dialog.count()==1
    assert page.locator("[data-audio-recovery-guide]").is_visible()
    assert page.locator("[data-audio-startup-guide]").is_hidden()
    emit(page,"arMixStatus",{"audioRecoverySetupEpisode":"2"})
    assert page.evaluate(inventories)==inventory_before+1
    page.locator("[data-audio-close]").click()
    emit(page,"arMixStatus",{"audioRecoverySetupEpisode":"0"})
    assert not dialog.is_visible()
    emit(page,"arMixOpenAudioIO",True)
    assert page.locator("[data-audio-recovery-guide]").is_hidden()
    page.locator("[data-audio-close]").click()
    assert not page.evaluate("""()=>window.__events.some(e=>e.name==='arMixAction'&&
      ['audioDeviceApply','monitor','audioSetup'].includes(e.payload.action))""")

def verify_recovery_audio_setup(page,out):
    """One automatic recovery presentation across status updates and fault episodes."""
    page.add_init_script(NATIVE_EVENTS + """window.__events=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){window.__events.push({name,payload});},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>document.querySelector('.command-bar > [data-native-io]')")
    dialog=page.locator(".armix-audio-dialog")
    inventories="()=>window.__events.filter(e=>e.name==='arMixAction'&&e.payload.action==='audioDeviceInventory').length"
    emit(page,"arMixStatus",{"audioRecoverySetupEpisode":"1","audioRecoverySetupRequired":False})
    assert not dialog.is_visible()
    page.evaluate("""()=>{const d=document.createElement('dialog');d.id='recovery-block';document.body.append(d);d.showModal();}""")
    offer={"audioRecoverySetupEpisode":"1","audioRecoverySetupRequired":True}
    emit(page,"arMixStatus",offer)
    assert not dialog.is_visible() and page.evaluate(inventories)==0
    page.evaluate("()=>document.querySelector('#recovery-block').remove()")
    emit(page,"arMixStatus",offer)
    assert dialog.is_visible() and dialog.count()==1
    assert page.locator("[data-audio-recovery-guide]").is_visible()
    assert page.locator("[data-audio-startup-guide]").is_hidden()
    for _ in range(3):
        emit(page,"arMixStatus",offer)
    emit(page,"arMixOpenAudioIO",True)
    assert page.evaluate(inventories)==1
    page.locator("[data-audio-close]").click()
    for episode in ("1","0","2","2"):
        emit(page,"arMixStatus",{"audioRecoverySetupEpisode":episode,"audioRecoverySetupRequired":True})
        assert not dialog.is_visible() and page.evaluate(inventories)==1
    assert page.evaluate("()=>window.__events.filter(e=>e.name==='arMixAudioSetupPresented').length")==1
    emit(page,"arMixOpenAudioIO",True)
    assert dialog.is_visible() and page.evaluate(inventories)==2
    assert not page.evaluate("""()=>window.__events.some(e=>e.name==='arMixAction'&&
      ['audioDeviceApply','monitor','audioSetup'].includes(e.payload.action))""")

def verify_performance_monitor(page,out):
    """Real assembled renderer with explicit mock native receipts (not hardware)."""
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){window.__actions.push({name,...payload});},
        ...window.__nativeListenerMethods
      }};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["workspaceGeneration"]="0"
    state["productionCallbackLive"]=True
    emit(page,"arMixConsoleSnapshot",state)
    page.locator('#tracks .strip[data-id="1"] .strip-identity-top').click(button="right")
    page.locator('[data-menu="channel-performance-check"]').click()
    monitor=page.get_by_role("dialog",name="Performance Monitor")
    monitor.wait_for()
    assert monitor.get_attribute("aria-modal")=="false"
    assert not page.locator(".armix-audio-dialog").is_visible()
    assert page.evaluate("()=>!window.__actions.some(x=>x.action==='performanceStart')")
    monitor.locator("[data-perf-live]").click()
    req=page.evaluate("()=>window.__actions.filter(x=>x.action==='performanceStart').at(-1)")
    assert req["channelId"]==SOURCE and req["instanceId"]=="" and req["workspaceGeneration"]=="0",req
    copy_report=monitor.locator("[data-perf-copy]")
    assert copy_report.is_disabled()
    data={"rows":[
        {"instance":"fixture-1","name":"ArSonEQ","channel":"CH03","channelId":SOURCE,"state":"ENABLED","declaredSamples":0,"stats":{"calls":240,"avgUs":8,"p95Us":10,"p99Us":12,"peakUs":16,"loadPct":0.6}},
        {"instance":"fixture-2","name":"VST3 Fixture","channel":"CH03","channelId":SOURCE,"state":"ENABLED","declaredSamples":64,"stats":{"calls":240,"avgUs":24,"p95Us":32,"p99Us":40,"peakUs":50,"loadPct":1.8},"isolated":True,"workerStats":{"calls":239,"avgUs":17}},
        {"instance":"fixture-3","name":"ArSonComp","channel":"CH03","channelId":SOURCE,"state":"BYPASS_REQUESTED","declaredSamples":0,"stats":{"calls":240,"avgUs":4,"p95Us":6,"p99Us":8,"peakUs":10,"loadPct":0.3}}
    ],"config":{"scopeLabel":"CH03","rate":48000},"callback":{"calls":240,"loadPct":5.5,"headroomPct":94.5,"meanDeadlineUs":1333.3,"over":0},"cpu":2.2,"systemCpu":12.1,"ram":242,"seconds":4,
    "nativeLatencyPlanValid":True,"nativeLatencyPlanMainIndependent":True,"nativeLatencyPlanHasMonitor":False,"nativeLatencyPlanMainEarliestSamples":0,"nativeLatencyPlanAlignedSamples":64}
    emit(page,"arMixPerformanceCheck",{"requestId":"stale","state":"OBSERVING","data":data})
    assert copy_report.is_disabled()
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"OBSERVING","data":data})
    assert copy_report.is_disabled()
    assert monitor.locator("tbody tr").count()==3
    assert monitor.locator("tbody tr").first.get_attribute("data-instance")=="fixture-2"
    assert monitor.locator('[data-pm-metric="cpu"]').inner_text()=="2.2%"
    monitor.locator('[data-perf-sort="name"]').click()
    assert monitor.locator("tbody tr").first.get_attribute("data-instance")=="fixture-3"
    assert monitor.locator('th[aria-sort="ascending"]').count()==1
    assert not monitor.locator("details").evaluate("el=>el.open")
    initial=monitor.bounding_box()
    head=monitor.locator(".pm-head").bounding_box()
    page.mouse.move(head["x"]+60,head["y"]+15)
    page.mouse.down()
    page.mouse.move(head["x"]+25,head["y"]+35,steps=5)
    page.mouse.up()
    moved=monitor.bounding_box()
    assert moved["x"]!=initial["x"] or moved["y"]!=initial["y"],(initial,moved)
    assert moved["x"]>=0 and moved["y"]>=0
    monitor.screenshot(path="performance-monitor-"+str(page.viewport_size["width"])+".png")
    monitor.locator("details summary").click()
    assert "Accepted MAIN: independent / live-first" in monitor.locator("[data-pm-assistant]").inner_text()
    monitor.locator("details summary").click()
    assert copy_report.inner_text()=="Copy Report" and copy_report.is_disabled()
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuemax")=="60"
    monitor.locator("[data-perf-stop]").click()
    cmd=page.evaluate("()=>window.__actions.at(-1)")
    assert cmd["action"]=="performanceFinish" and cmd["requestId"]==req["requestId"]
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"COMPLETE","data":{**data,"captureStatus":"EARLY_STOP"}})
    assert copy_report.is_enabled()
    assert "Early stop" in monitor.locator("[data-perf-note]").inner_text()
    assert page.evaluate("()=>!window.__actions.some(x=>x.action==='performanceCopy')")
    copy_report.click()
    cmd=page.evaluate("()=>window.__actions.at(-1)")
    assert cmd["action"]=="performanceCopy" and cmd["requestId"]==req["requestId"]
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"COPY_FAILED","data":data})
    assert copy_report.is_enabled()
    assert "retry" in monitor.locator("[data-perf-note]").inner_text()
    copy_report.click()
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"COPIED","data":data})
    monitor.locator("[data-perf-bench]").click()
    cmd=page.evaluate("()=>window.__actions.at(-1)")
    assert cmd["action"]=="performanceBenchmark" and cmd["channelId"]==SOURCE
    assert copy_report.is_disabled()
    baseline={**data,"rows":[{**r,"stats":None,"workerStats":None} for r in data["rows"]],
              "callback":None,"phaseElapsed":4,"phaseDuration":10,"baselineWaiting":False}
    emit(page,"arMixPerformanceCheck",{"requestId":cmd["requestId"],"state":"BASELINE","data":baseline})
    assert "profiler OFF" in monitor.locator("[data-perf-note]").inner_text()
    assert "4/10 s" in monitor.locator("[data-perf-note]").inner_text()
    assert monitor.locator("tbody tr").count()==3
    assert "Not sampled" in monitor.locator("tbody").inner_text()
    assert monitor.locator('[data-pm-metric="rt"]').inner_text()=="—"
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuenow")=="4"
    assert monitor.locator("[data-perf-cancel]").is_enabled()
    monitor.screenshot(path="performance-monitor-baseline-"+str(page.viewport_size["width"])+".png")
    emit(page,"arMixPerformanceCheck",{"requestId":cmd["requestId"],"state":"COLLECTING","data":{**baseline,"phaseElapsed":0,"phaseOn":True}})
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuenow")=="10"
    emit(page,"arMixPerformanceCheck",{"requestId":cmd["requestId"],"state":"OBSERVING","data":{**data,"phaseElapsed":5}})
    assert copy_report.is_disabled()
    assert "Profiling" in monitor.locator("[data-perf-note]").inner_text()
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuenow")=="15"
    count=page.evaluate("()=>window.__actions.length")
    paired={**data,"seconds":10.1,"pairedBenchmark":True,"baselineInterval":{"seconds":10.06},"activeInterval":{"seconds":10.1},"captureStatus":"PAIRED_BENCHMARK"}
    emit(page,"arMixPerformanceCheck",{"requestId":cmd["requestId"],"state":"COMPLETE","data":paired})
    assert page.evaluate("()=>window.__actions.length")==count
    assert copy_report.is_enabled()
    assert "OFF 10.1s / ON 10.1s" in monitor.locator("[data-perf-note]").inner_text()
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuenow")=="20"
    assert copy_report.inner_text()=="Copy Report"
    assert monitor.locator("[data-perf-bench]").inner_text()=="Run Benchmark"
    monitor.locator("[data-perf-bench]").click()
    second=page.evaluate("()=>window.__actions.at(-1)")
    monitor.locator("[data-perf-cancel]").click()
    assert page.evaluate("()=>window.__actions.at(-1).action")=="performanceStop"
    assert page.evaluate("()=>window.__actions.at(-1).requestId")==second["requestId"]
    emit(page,"arMixPerformanceCheck",{"requestId":second["requestId"],"state":"COPIED","data":data})
    assert "Stopped" in monitor.locator("[data-perf-note]").inner_text()
    monitor.locator("[data-perf-live]").click()
    after_benchmark=page.evaluate("()=>window.__actions.at(-1)")
    emit(page,"arMixPerformanceCheck",{"requestId":after_benchmark["requestId"],"state":"OBSERVING","data":{**data,"seconds":24}})
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuemax")=="60"
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuenow")=="24"
    monitor.locator("[data-perf-close]").click()
    assert not monitor.is_visible()
    assert page.evaluate("()=>window.__actions.at(-1).action")=="performanceStop"
    # Audio I/O is only an entry point, with no duplicated profiler.
    inventory=open_verified_audio_io(page,state,"performance")
    setup=page.locator(".armix-audio-dialog")
    assert setup.locator("[data-perf-rows]").count()==0
    setup.locator("[data-perf-open]").click()
    assert not setup.is_visible() and monitor.is_visible()
    monitor.locator("[data-perf-live]").click()
    assert page.evaluate("()=>window.__actions.at(-1).action")=="performanceStart"
    monitor.locator("[data-perf-close]").click()
    # Native-owned capability must dispatch the desktop-open event, not DOM overlay.
    state["performanceOwnedWindowSupported"]=True
    state["graph"]["revision"]="3"
    state["mixerSession"]["routeRevision"]="3"
    emit(page,"arMixConsoleSnapshot",state)
    page.locator('#tracks .strip[data-id="1"] .strip-identity-top').click(button="right")
    page.locator('[data-menu="channel-performance-check"]').click()
    assert page.evaluate("()=>window.__actions.at(-1).name")=="arMixPerformanceWindowOpen"
    assert not monitor.is_visible()

def verify_performance_desktop_renderer(page,out):
    """Same HTML/JS/CSS loaded by owned WebView2; browser transport emulation."""
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{emitEvent(name,payload){window.__actions.push({name,...payload});},...window.__nativeListenerMethods}};""")
    page.goto((out/"assets"/"performance-window.html").as_uri())
    page.wait_for_function("()=>window.__actions.some(x=>x.name==='arMixPerformanceWindowReady')")
    emit(page,"arMixPerformanceWindowScope",{"channelId":"","instanceId":"","workspaceGeneration":"0"})
    monitor=page.get_by_role("dialog",name="Performance Monitor")
    assert monitor.is_visible()
    assert page.evaluate("()=>!window.__actions.some(x=>x.action==='performanceStart')")
    monitor.locator("[data-perf-live]").click()
    req=page.evaluate("()=>window.__actions.at(-1)")
    assert req["name"]=="arMixPerformanceWindowIntent" and req["action"]=="performanceStart"
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"WAITING_GRAPH"})
    assert "Waiting" in monitor.locator("[data-perf-note]").inner_text()
    page.wait_for_timeout(800)
    assert page.evaluate("()=>window.__actions.at(-1).requestId")==req["requestId"]
    monitor.locator("[data-perf-live]").click()
    req=page.evaluate("()=>window.__actions.at(-1)")
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"OBSERVING","data":{"rows":[{"name":"ArSonEQ","channel":"CH03","instance":"native-fixture","state":"ENABLED","declaredSamples":0,"stats":{"calls":200,"avgUs":5,"p99Us":8,"peakUs":12,"loadPct":0.4}}],"callback":{"calls":200,"loadPct":4,"headroomPct":96,"meanDeadlineUs":1333,"over":0},"cpu":2,"ram":240,"config":{"rate":48000,"scopeLabel":"All FX"}}})
    assert monitor.locator("tbody tr").first.get_attribute("data-instance")=="native-fixture"
    monitor.screenshot(path="performance-monitor-desktop-renderer.png")
    final={"rows":[{"name":"ArSonEQ","channel":"CH03","instance":"native-fixture","state":"ENABLED","declaredSamples":0,"stats":{"calls":45000,"avgUs":5}}],
           "callback":{"calls":45000,"loadPct":4,"headroomPct":96,"meanDeadlineUs":1333,"over":0},"config":{"rate":48000,"scopeLabel":"All FX"},"seconds":60.1,"captureStatus":"COMPLETED_60S"}
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"COMPLETE","data":final})
    assert monitor.locator("[data-perf-copy]").inner_text()=="Copy Report"
    assert monitor.locator("[data-perf-live]").inner_text()=="Start Recording"
    count=page.evaluate("()=>window.__actions.length")
    emit(page,"arMixPerformanceWindowScope",{"channelId":"","instanceId":"","workspaceGeneration":"0"})
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"OBSERVING","data":{**final,"seconds":1}})
    page.wait_for_timeout(800)
    assert page.evaluate("()=>window.__actions.length")==count
    assert monitor.locator("[data-perf-copy]").inner_text()=="Copy Report"
    assert "60.1s" in monitor.locator("[data-perf-note]").inner_text()
    monitor.screenshot(path="performance-monitor-desktop-complete.png")
    monitor.locator("[data-perf-copy]").click()
    assert page.evaluate("()=>window.__actions.at(-1).requestId")==req["requestId"]
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"COPIED","data":final})
    assert "60.1s" in monitor.locator("[data-perf-note]").inner_text()
    monitor.locator("[data-perf-live]").click()
    interrupted=page.evaluate("()=>window.__actions.at(-1)")
    # Presentation scope notifications cannot cancel the admitted native request.
    emit(page,"arMixPerformanceWindowScope",{"channelId":"","instanceId":"","workspaceGeneration":"1"})
    assert page.evaluate("()=>window.__actions.at(-1).requestId")==interrupted["requestId"]
    assert monitor.locator("[data-perf-stop]").is_enabled()
    emit(page,"arMixPerformanceCheck",{"requestId":interrupted["requestId"],"state":"OUTPUT_STATE_CHANGED"})
    assert "output state changed" in monitor.locator("[data-perf-note]").inner_text()
    assert "previous report retained" in monitor.locator("[data-perf-note]").inner_text()
    assert monitor.locator("[data-perf-copy]").is_enabled()
    assert monitor.locator("[data-perf-progress]").get_attribute("aria-valuenow")=="60"
    page.wait_for_timeout(800)
    assert page.evaluate("()=>window.__actions.at(-1).requestId")==interrupted["requestId"]
    monitor.locator("[data-perf-bench]").click()
    bench=page.evaluate("()=>window.__actions.at(-1)")
    assert bench["action"]=="performanceBenchmark" and bench["channelId"]=="" and bench["instanceId"]==""
    inventory={"rows":[{"name":"ArSonEQ","channel":"CH03","instance":"native-fixture","state":"ENABLED","declaredSamples":0}],
               "config":{"rate":48000,"scopeLabel":"All FX"},"phaseElapsed":6,"phaseDuration":10}
    emit(page,"arMixPerformanceCheck",{"requestId":bench["requestId"],"state":"BASELINE","data":inventory})
    assert monitor.locator("tbody tr").first.get_attribute("data-instance")=="native-fixture"
    assert "6/10 s" in monitor.locator("[data-perf-note]").inner_text()
    monitor.screenshot(path="performance-monitor-desktop-baseline.png")
    emit(page,"arMixPerformanceCheck",{"requestId":bench["requestId"],"state":"BENCHMARK_TIMEOUT"})
    assert "timed out" in monitor.locator("[data-perf-note]").inner_text()
    assert monitor.locator("[data-perf-bench]").inner_text()=="Run Benchmark"
    assert monitor.locator("[data-perf-progress]").is_visible() # prior 60s receipt retained
    assert monitor.locator("[data-perf-copy]").is_enabled()
    monitor.locator("[data-perf-copy]").click()
    assert page.evaluate("()=>window.__actions.at(-1).requestId")==req["requestId"]
    emit(page,"arMixPerformanceCheck",{"requestId":req["requestId"],"state":"COPIED","data":final})
    monitor.locator("[data-perf-close]").click()
    assert page.evaluate("()=>window.__actions.at(-1).name")=="arMixPerformanceWindowHide"

def verify_application_input(page,out):
    errors=[]
    page.on("pageerror",lambda e:errors.append(str(e)))
    page.add_init_script(NATIVE_EVENTS + """window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){if(name==='arMixAction')window.__actions.push(payload);},
        ...window.__nativeListenerMethods}};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    state=snapshot()
    state["applicationInputAvailable"]=True
    state["device"].update(backend="ASIO",captureDevice="Test ASIO",playbackDevice="Test ASIO")
    emit(page,"arMixConsoleSnapshot",state)
    direct=page.locator('#tracks .strip[data-id="1"] select[data-field="input"]')
    old=direct.input_value()
    direct.select_option(label="From Application…")
    picker=page.get_by_role("dialog",name="From Application")
    assert picker.is_visible()
    request=page.evaluate("()=>window.__actions.find(x=>x.action==='applicationInputList')")
    assert request["channelId"]==SOURCE and request["deviceEpoch"]==state["device"]["epoch"]
    assert direct.input_value()==old
    use=picker.get_by_role("button",name="Use as input")
    assert use.is_disabled()
    emit(page,"arMixApplicationInputList",{"requestId":"old","lease":"old","labels":["Bogus"]})
    assert picker.get_by_role("option",name="Bogus").count()==0
    emit(page,"arMixApplicationInputList",{"requestId":request["requestId"],"lease":"7",
         "labels":["Brave · YouTube","Spotify"]})
    picker.get_by_label("Running application").select_option(label="Brave · YouTube")
    use.click()
    selection=page.evaluate("()=>window.__actions.find(x=>x.action==='applicationInputSelect')")
    assert selection["channelId"]==SOURCE and selection["lease"]=="7" and selection["index"]==0
    assert "pid" not in selection and not picker.is_visible()
    emit(page,"arMixApplicationInputResult",{"requestId":selection["requestId"],"ok":True})
    assert direct.input_value()==old, "ACK alone must not replace accepted input"
    row=state["graph"]["channels"][0]
    row["source"]={"sourceFormat":"APPLICATION","sourceId":"4"}
    state["mixerSession"]["channels"][0]["source"]=row["source"]
    state["applicationInputLabel"]="Brave"
    state["graph"]["revision"]="3"
    state["mixerSession"]["routeRevision"]="3"
    emit(page,"arMixConsoleSnapshot",state)
    assert direct.input_value()=="Brave"
    state["applicationInputLabel"]="Application Audio (stopped)"
    emit(page,"arMixConsoleSnapshot",state)
    assert direct.input_value()=="Application Audio (stopped)"
    assert not page.evaluate("()=>window.__actions.some(x=>['audioDeviceApply','monitor'].includes(x.action))")
    assert not errors,errors

def main():
    with tempfile.TemporaryDirectory(prefix="armix-audio-io-") as tmp,sync_playwright() as p:
        out=Path(tmp)
        bundle.stage(out)
        browser=p.chromium.launch(headless=True)
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_application_input(page,out)
        page.close()
        for width,height in [(1366,768),(800,520)]:
            page=browser.new_page(viewport={"width":width,"height":height})
            verify_performance_monitor(page,out)
            page.close()
        page=browser.new_page(viewport={"width":760,"height":430})
        verify_performance_desktop_renderer(page,out)
        page.close()
        for width,height,pins in [(1650,930,8),(1100,620,8),(880,540,32)]:
            page=browser.new_page(viewport={"width":width,"height":height})
            verify_audio_io_shell(page,out,pins)
            page.close()
        for width,height in [(1366,768),(1024,576)]:
            page=browser.new_page(viewport={"width":width,"height":height})
            verify_custom_input(page,out)
            page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_external_output(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_additional_output(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":768})
        verify_main_monitor_shortcut(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_independent_output(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_independent_output(page,out,legacy_empty=True)
        page.close()
        page=browser.new_page(viewport={"width":1024,"height":576})
        verify_first_sound(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":768})
        verify_first_sound(page,out,single=True)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_bus_remap(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_output_matrix_direct_patch(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_input_matrix_direct_patch(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_logical_inputs(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_logical_outputs(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":900})
        verify_io_defaults(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1366,"height":768})
        verify_custom_recovery_routes(page,out)
        page.close()
        for manual in (False,True):
            page=browser.new_page(viewport={"width":1024,"height":576})
            verify_startup_audio_setup(page,out,manual)
            page.close()
        page=browser.new_page(viewport={"width":1024,"height":576})
        verify_recovery_audio_setup(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1650,"height":930})
        verify_actionable_field_attention(page,out)
        page.close()
        page=browser.new_page(viewport={"width":1650,"height":930})
        verify_independent_field_attention(page,out)
        page.close()
        browser.close()
    print("PASS compiled Audio I/O pin discovery, stereo draft/ACK/readback, external output, muted bus remap, logical disclosure race and defaults")

if __name__=="__main__":main()
