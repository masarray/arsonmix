#!/usr/bin/env python3
"""8D-SonKu real compiled WebView2 GUI: native insert -> ACK -> readback -> editor.
Transport is emulated, never PCM. Native DSP is independently tested by CTest.
The test does not invoke private mixer state APIs to fake accepted inserts.
"""
import copy
import importlib.util
from pathlib import Path
from approved_floating_fx_component_harness import project_approved_editor_for_component_smoke
import tempfile
from playwright.sync_api import sync_playwright
from approved_native_wire_gain_smoke import snapshot, emit, ack, SOURCE
from approved_native_offline_logical_smoke import snapshot as offline_snapshot
from native_event_fixture import NATIVE_EVENTS

ROOT=Path(__file__).resolve().parents[1]
CATALOG="armix.builtin.8d-sonku.v1"
INSTANCE="sonku-accepted-instance"
SETTINGS={
    "startAzimuthDegrees":0.0,
    "revolutionSeconds":12.0,
    "stereoSpreadDegrees":60.0,
    "spatialMix":1.0,
    "outputTrim":0.75,
    "moving":True,
    "clockwise":True,
    "spacePreset":0,
    "sourceDistanceMeters":1.6,
    "roomAmount":0.55,
    "ambience":0.30,
}

def last_action(page,name):
    actions=page.evaluate(
        "name=>window.__actions.filter(a=>a.action===name)",name)
    assert actions, "Expected actual native action "+name
    return actions[-1]

def accepted_snapshot(page,state,settings,applied=None,schema=2,observed=None):
    read=last_action(page,"nativeSonKuSnapshot")
    payload={
        "requestId":read["requestId"],"status":"ACCEPTED","schemaVersion":schema,
        "channelId":SOURCE,"slot":0,"instanceId":INSTANCE,
        "deviceEpoch":state["device"]["epoch"],
        "graphRevision":state["graph"]["revision"],
        "observedAzimuthDegrees":settings["startAzimuthDegrees"] if observed is None else observed,
        "settings":copy.deepcopy(settings),
    }
    if schema in (11,12):
        payload.update(p84MusicFusion=True,p85AcousticCoherence=True,
            p86HorizontalFocus=True,p87MusicalAirBody=True,
            p88PerceptualAlignment=True,p89StereoRoomDepth=True,
            p90TrueExternalSpeaker=True,p91p92MusicBassFoundation=True)
    if schema==12:
        payload.update(p94FrontBackDepthCue=True,p95MusicalPresence=True,
            p96DistanceReinforcement=True,p97StageImpact=True,
            p98SceneVoicing=True,p99MusicalVocalDepth=True)
    if applied:payload["appliedRequestId"]=applied
    emit(page,"arMixBuiltinSonKuSnapshot",payload)
    return read["requestId"]

def exercise(browser,out,width,height):
    page=browser.new_page(viewport={"width":width,"height":height})
    failures=[]
    page.on("pageerror",lambda exc:failures.append(str(exc)))
    page.add_init_script("""window.__nativeListeners=new Map();
      window.__nativeIntents=[];window.__actions=[];
      window.__JUCE__={backend:{
        emitEvent(name,payload){
          if(name==='arMixConsoleIntent')window.__nativeIntents.push(payload);
          if(name==='arMixAction')window.__actions.push(payload);
        },
        addEventListener(name,callback){
          const prior=window.__nativeListeners.get(name);
          window.__nativeListeners.set(name,prior?
            packet=>{prior(packet);callback(packet)}:callback);
        }
      }};""")
    page.goto((out/"index.html").as_uri())
    project_approved_editor_for_component_smoke(page)
    page.wait_for_function(
        "()=>window.__ARMIX_NATIVE_M2__?.enabled && window.ArSonMixNativeSonKu",
        timeout=15000)
    state=snapshot()
    state["graph"]["capabilities"]["supportedOps"]+=["LOAD_INSERT","REMOVE_INSERT"]
    emit(page,"arMixConsoleSnapshot",state)
    if width<500:page.locator("#bankSelect").select_option("0")
    strip=page.locator('#tracks .strip[data-id="1"]')
    strip.locator(".fx-pick.empty").first.click()
    # Real assembled WebView picker: Guitar FX is a catalog Native processor
    # BEFORE the VST3 divider; SonKu retains its one specialized editor button.
    # This catches the #657 / SonKu M4 cross-branch regression at the operator
    # click surface, not merely by matching assembler source strings.
    guitar=page.locator('#fastResults [data-fast-id="armix.builtin.guitar-rig.v1"]')
    guitar.wait_for(state="visible",timeout=6000)
    assert guitar.count()==1,"Native Guitar FX missing or duplicated in BUILT-IN FX"
    assert page.evaluate("""()=>{
      const node=document.querySelector('#fastResults [data-fast-id="armix.builtin.guitar-rig.v1"]');
      const group=Array.from(document.querySelectorAll('#fastResults .fast-fx-category'));
      return group.length===2 && group[0].textContent==='BUILT-IN FX' &&
        group[1].textContent==='VST3 PLUGINS' &&
        (group[0].compareDocumentPosition(node)&Node.DOCUMENT_POSITION_FOLLOWING)!==0 &&
        (node.compareDocumentPosition(group[1])&Node.DOCUMENT_POSITION_FOLLOWING)!==0;
    }"""),"Guitar FX shown under VST3 instead of first native BUILT-IN shelf"
    assert page.locator('#fastResults [data-fast-id="armix.builtin.8d-sonku.v1"]').count()==0, (
        "SonKu specialized editor must not be duplicated as catalog generic")
    picker=page.locator("#fastResults [data-fast-native-sonku]")
    picker.wait_for(state="visible")
    assert picker.count()==1,"8D-SonKu picker duplicated or missing"
    assert page.locator("#mxNativeSonKu").is_hidden(),"Editor opened before native ACK"
    picker.click()
    requests=page.evaluate(
        "()=>window.__nativeIntents.filter(x=>x.operation==='LOAD_INSERT')")
    assert len(requests)==1,requests
    req=requests[0]
    assert req["payload"]["catalogId"]==CATALOG,req
    assert page.locator("#mxNativeSonKu").is_hidden(),"Editor opened on intent only"
    state["graph"].update(revision="3",rosterRevision="3")
    state["graph"]["channels"][0]["inserts"].append({
        "id":INSTANCE,"catalogId":CATALOG,"name":"8D-SonKu","bypassed":False})
    state["mixerSession"].update(routeRevision="3",rosterRevision="3",
        channels=copy.deepcopy(state["graph"]["channels"]))
    ack(page,state,req)
    # Acceptance alone does not paint active DSP; readback authorizes editor.
    assert page.locator("#mxNativeSonKu").is_hidden()
    emit(page,"arMixConsoleSnapshot",state)
    editor=page.locator("#mxNativeSonKu")
    editor.wait_for(state="visible",timeout=5000)
    assert editor.locator("#skMap .sk-src").count()==2
    # Modeless native editor must be movable just like EQ and Compressor.
    # Drag only the non-interactive brand area; never start drags on Power
    # or Presets. Native inline clipping is separately owned by the host.
    head=editor.locator(".sk-head")
    before_box=editor.bounding_box()
    assert before_box
    header_box=head.bounding_box()
    assert header_box
    drag_x=header_box["x"]+29
    drag_y=header_box["y"]+header_box["height"]*.5
    page.mouse.move(drag_x,drag_y)
    page.mouse.down()
    page.mouse.move(drag_x+40,drag_y+26,steps=5)
    page.mouse.up()
    moved_box=editor.bounding_box()
    assert moved_box
    assert moved_box["x"]>=-1 and moved_box["y"]>=-1,moved_box
    assert moved_box["x"]+moved_box["width"]<=width+2,moved_box
    if width-before_box["width"]>70:
        assert moved_box["x"]>before_box["x"]+4,(
            "Movable SonKu header failed to drag",before_box,moved_box)
    assert editor.locator("#skPower").count()==1
    assert editor.locator("#skPower").get_attribute("data-fx-state")=="unknown",(
        "Missing native FX rack bypass readback must NOT fake power ON")
    assert editor.locator("#skPreset").is_disabled(),(
        "Old schema v2 must NOT offer P9.1+P9.2 factory scenes")
    assert editor.locator("#skMap .sk-src").count()==2
    assert editor.locator("#skMap svg, #skOrbitRail").count()==0
    assert editor.locator(".sk-stage .sk-rotary-grid .sk-dial").count()==4
    assert editor.locator("#skListenerArt").get_attribute("data-orientation")=="front-up-rear"
    assert editor.locator("#skListenerArt").get_attribute("src")=="assets/sonku-v12-listener-preview.png"
    assert editor.evaluate("""async n=>{
      const assets=['brushed-graphite.jpg','fastener.svg','PAN-SLIDER.png','room-3d.png','listener-preview.png','speaker-approved.png','knob.png'];
      for(const name of assets){const im=new Image();im.src='assets/sonku-v12-'+name;await im.decode();if(!im.naturalWidth)return false;}
      const map=n.querySelector('#skMap'),box=map.getBoundingClientRect();
      return Math.abs(box.width/box.height-16/9)<.02 &&
        getComputedStyle(n.querySelector('#skListenerArt')).zIndex==='3' &&
        [...map.querySelectorAll('.sk-src')].every(x=>x.parentElement===map) &&
        getComputedStyle(n.querySelector('.skv12-face')).backgroundImage.includes('sonku-v12-brushed-graphite.jpg');
    }"""),"V12 bundled assets or optical stack incorrect"
    for knob in ("skSpeed","skSpread","skHeadYaw","skTrim"):
        assert editor.locator("#"+knob).get_attribute("type")=="range"
        assert editor.locator("#"+knob).evaluate("(n)=>n.closest('.sk-dial')!==null")
    assert editor.locator("#skMotion").inner_text()=="ORBIT"
    assert editor.locator("#skDirection").inner_text()=="CLOCKWISE"
    assert editor.locator("#skMode").text_content()=="NATIVE HRTF"
    # 250ms visualization timer must not overwrite an unacknowledged
    # snapshot request (real JUCE message thread can be temporarily busy).
    count=page.evaluate(
        "()=>window.__actions.filter(a=>a.action==='nativeSonKuSnapshot').length")
    page.wait_for_timeout(700)
    after=page.evaluate(
        "()=>window.__actions.filter(a=>a.action==='nativeSonKuSnapshot').length")
    assert after==count, "Unanswered SonKu readback was overwritten"
    # Admission now establishes authoritative rack bypass state. Only a
    # confirmed ON insert is allowed to extrapolate an audible orbit;
    # UNKNOWN or bypassed should remain frozen, never simulate PCM.
    state["graph"]["channels"][0]["fxRackBypassed"]=False
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("""()=>document.getElementById('mxNativeSonKu')
                             ?.dataset.fxState==='on'""")
    # Capture the actual staged editor, with a native-transport fixture matching
    # the approved V12 default. No screenshot of the independent prototype.
    v12={**SETTINGS,"stereoSpreadDegrees":127.0,"startAzimuthDegrees":0.0,
         "outputTrim":1.8,"spacePreset":3,"sourceDistanceMeters":2.7,
         "roomAmount":1.0,"ambience":0.77,"renderMode":9,
         "musicCompatibleLowFrequency":False,"headYawDegrees":0.0,
         "directElevationDegrees":0.0,"hrtfElevationTrimDegrees":0.0,"sceneVoicing":1}
    accepted_snapshot(page,state,v12,schema=12)
    page.wait_for_function("""()=>document.getElementById('skPreset').value==='orbitStage'""")
    assert editor.locator("#skElevationRow").is_visible()
    assert editor.locator("#skHrtfAlignRow").is_visible()
    assert editor.locator("#skTrimValue").inner_text()=="+5.1 dB"
    assert abs(editor.bounding_box()["width"]-900)<2,editor.bounding_box()
    assert editor.locator(".sk-dial").first.evaluate("n=>Math.abs(n.getBoundingClientRect().width-70)<1")
    editor.screenshot(path="arsonmix-sonku-editor-v12-large.png")
    editor.locator('[data-size-mode="small"]').click()
    assert abs(editor.bounding_box()["width"]-720)<2,editor.bounding_box()
    assert editor.locator(".sk-dial").first.evaluate("n=>Math.abs(n.getBoundingClientRect().width-56)<1")
    editor.screenshot(path="arsonmix-sonku-editor-v12-small.png")
    editor.locator('[data-size-mode="large"]').click()
    assert abs(editor.bounding_box()["width"]-900)<2
    page.wait_for_timeout(300)
    # V12 above uses spread 127; the legacy test scene below uses 60.
    # Capture the old geometry pair before the deliberate configuration
    # change. A 721-keyframe predicate alone also matches that OLD pair
    # until the next rAF installs the new geometry.
    page.wait_for_function("""()=>[...document.querySelectorAll('#skMap .sk-src')]
      .every(n=>n.getAnimations().some(a=>a.effect.getKeyframes().length===721))""")
    page.evaluate("""()=>{
      window.__sonkuOldOrbit=[...document.querySelectorAll('#skMap .sk-src')].map(n=>{
        const a=n.getAnimations().find(a=>a.effect.getKeyframes().length===721);
        return {n,a,first:a.effect.getKeyframes()[0].transform};
      });
    }""")
    last_read=accepted_snapshot(page,state,SETTINGS)
    page.wait_for_function("""()=>window.__sonkuOldOrbit.length===2 &&
      window.__sonkuOldOrbit.every(({n,a,first})=>
        !n.getAnimations().includes(a) && a.playState==='idle' &&
        n.getAnimations().some(next=>next.playState==='running' &&
          Number.isFinite(next.currentTime) &&
          next.effect.getKeyframes().length===721 &&
          next.effect.getKeyframes()[0].transform!==first))""")
    page.evaluate("()=>delete window.__sonkuOldOrbit")
    # A true visual animation must advance BETWEEN native readbacks.
    # The old 250ms setInterval was ~4fps despite valid DSP PCM.
    # Actual browser animation effects: both transforms run on one timeline,
    # never animate layout or z-index. The existing depth metadata remains
    # authoritative at each JS observation.
    page.wait_for_function("""()=>[...document.querySelectorAll('#skMap .sk-src')].every(n=>
      n.getAnimations().some(a=>a.effect.getKeyframes().length===721 &&
        a.effect.getKeyframes().every(k=>typeof k.transform==='string')))""")
    # Verify the actual production nodes, not a synthetic CSS animation.
    # The compositor path must not keep writing inline transforms every frame.
    page.evaluate("""()=>{
      window.__sonkuOrbitProbe=[...document.querySelectorAll('#skMap .sk-src')].map(n=>{
        const a=n.getAnimations().find(a=>a.effect.getKeyframes().length===721);
        return {n,a,start:a.currentTime,transform:n.style.transform};
      });
    }""")
    vx0=editor.locator('.sk-src[data-index="0"]').get_attribute("data-visual-x")
    page.wait_for_timeout(150)
    vx1=editor.locator('.sk-src[data-index="0"]').get_attribute("data-visual-x")
    orbit=page.evaluate("""()=>window.__sonkuOrbitProbe.map(({n,a,start,transform})=>({
      sameAnimation:n.getAnimations().includes(a),
      timeAdvanced:Number(a.currentTime)-Number(start),
      inlineUnchanged:n.style.transform===transform
    }))""")
    assert len(orbit)==2 and all(v["sameAnimation"] and v["inlineUnchanged"] and
        v["timeAdvanced"]>0 for v in orbit),orbit
    assert abs(orbit[0]["timeAdvanced"]-orbit[1]["timeAdvanced"])<5,orbit
    assert abs(float(vx1)-float(vx0))>1.0,("Orbit is frozen between readbacks",vx0,vx1)
    # Exercise an actual request-correlated steady-state native readback,
    # not just a gap without telemetry. The same geometry must retain both
    # animation objects, even with bounded correction of the running phase.
    page.wait_for_function("""id=>window.__actions.filter(a=>
      a.action==='nativeSonKuSnapshot').at(-1)?.requestId!==id""",arg=last_read)
    phase=page.evaluate("""()=>((window.__sonkuOrbitProbe[0].a.currentTime/12000*360)%360+360)%360""")
    accepted_snapshot(page,state,SETTINGS,observed=(phase+3)%360)
    page.wait_for_timeout(150)
    orbit=page.evaluate("""()=>window.__sonkuOrbitProbe.map(({n,a,start,transform})=>({
      sameAnimation:n.getAnimations().includes(a),
      timeAdvanced:Number(a.currentTime)-Number(start),
      inlineUnchanged:n.style.transform===transform,
      rate:a.playbackRate
    }))""")
    assert len(orbit)==2 and all(v["sameAnimation"] and v["inlineUnchanged"] and
        v["timeAdvanced"]>0 and .8<=v["rate"]<=1.2 for v in orbit),orbit
    assert abs(orbit[0]["timeAdvanced"]-orbit[1]["timeAdvanced"])<5,orbit
    page.evaluate("()=>delete window.__sonkuOrbitProbe")
    # Regression: bypassed native PCM cannot advance azimuth. The visual
    # must FREEZE its last pose and ignore the stale 250ms readback PLL.
    # This is the user-reported erratic left/right icon flicker.
    state["graph"]["channels"][0]["inserts"][0]["bypassed"]=True
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("""()=>document.getElementById('mxNativeSonKu')
                              ?.dataset.fxState==='off'""")
    freeze_x=editor.locator('.sk-src[data-index="0"]').get_attribute("data-visual-x")
    page.wait_for_timeout(450)
    still_x=editor.locator('.sk-src[data-index="0"]').get_attribute("data-visual-x")
    assert freeze_x==still_x,("Bypassed PCM must freeze last speaker icon",freeze_x,still_x)
    assert editor.locator('#skMap .sk-src').evaluate_all("els=>els.every(n=>n.getAnimations().length===0)")
    state["graph"]["channels"][0]["inserts"][0]["bypassed"]=False
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("""()=>document.getElementById('mxNativeSonKu')
                              ?.dataset.fxState==='on'""")
    accepted_snapshot(page,state,SETTINGS)
    resume_x=editor.locator('.sk-src[data-index="0"]').get_attribute("data-visual-x")
    page.wait_for_timeout(180)
    resumed_x=editor.locator('.sk-src[data-index="0"]').get_attribute("data-visual-x")
    assert abs(float(resumed_x)-float(resume_x))>1.0,(
        "Enabled PCM must resume running source orbit",resume_x,resumed_x)
    # Close/reopen must use the installed FX rack click, never a private open().
    editor.locator("#skClose").click()
    assert editor.is_hidden()
    row=strip.locator('.fxslot-row[data-insert-id="'+INSTANCE+'"]')
    row.wait_for(state="visible")
    # Real native bootstrap policy must override missing/false snapshot flags.
    # Browser harness proves dispatch and no DOM fallback, not a JUCE HWND.
    page.evaluate("""()=>{window.__JUCE__.initialisationData={
        arMixSonKuRenderer:["JUCE_SVG_PNG"]};}""")
    row.locator('[data-action="openPlugin"]').click()
    command=last_action(page,"nativeSonKuEditorOpen")
    assert command["instanceId"]==INSTANCE and command["channelId"]==SOURCE,command
    assert editor.is_hidden()
    emit(page,"arMixSonKuNativeOpen",{"requestId":command["requestId"],
        "instanceId":INSTANCE,"ok":False,"renderer":"JUCE_SVG_PNG",
        "reason":"TEST_REJECTION"})
    assert editor.is_hidden()
    assert page.evaluate("""()=>window.ArSonMixNativeSonKu.open(
        {id:1,name:"TEST"},0)===false""")
    assert editor.is_hidden()
    # Explicit A/B mode preserves the existing WebView acceptance suite.
    page.evaluate("""()=>{window.__JUCE__.initialisationData={
        arMixSonKuRenderer:["WEBVIEW2_AB"]};}""")
    row.locator('[data-action="openPlugin"]').click()
    editor.wait_for(state="visible")
    accepted_snapshot(page,state,SETTINGS)
    editor.locator("#skMotion").click()
    command=last_action(page,"nativeSonKuSet")
    assert command["settings"]["moving"] is False and command["holdOrbitPhase"] is True,command
    assert editor.locator("#skMotion").inner_text()=="ORBIT","motion is not accepted until native readback"
    assert command["instanceId"]==INSTANCE and command["channelId"]==SOURCE
    emit(page,"arMixBuiltinSonKuQueue",{
        "requestId":command["requestId"],"status":"QUEUED"})
    emit(page,"arMixBuiltinSonKuAck",{
        "requestId":command["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,{**SETTINGS,"moving":False,"startAzimuthDegrees":127.0},
        applied=command["requestId"])
    assert editor.locator("#skMotion").inner_text()=="ORBIT"
    assert editor.locator("#skMotion").get_attribute("aria-pressed")=="false"
    assert int(editor.locator("#skMap [aria-valuenow]").first.get_attribute("aria-valuenow"))==round(127-SETTINGS["stereoSpreadDegrees"]/2)
    assert "ACCEPTED" in editor.locator("#skHint").inner_text()
    # Verify native HRTF azimuth is unchanged while screen orientation
    # now matches the real user: FRONT=TOP, anatomical RIGHT=SCREEN RIGHT.
    def pose(degrees):
        page.wait_for_timeout(270)
        settings={**SETTINGS,"moving":False,"stereoSpreadDegrees":0.0,
                  "startAzimuthDegrees":float(degrees)}
        accepted_snapshot(page,state,settings)
        # Acoustic anchor is distinct from the readable icon's display offset.
        # The offset NEVER alters native azimuth when both sources coincide.
        nodes=editor.locator('#skMap .sk-src')
        data=nodes.evaluate_all(r"""els=>els.map(n=>({
          ax:Number(n.dataset.acousticX),ay:Number(n.dataset.acousticY),
          vx:Number(n.dataset.visualX),vy:Number(n.dataset.visualY),
          value:Number(n.getAttribute('aria-valuenow')),
          layer:n.parentElement.id,depth:n.dataset.depth,
          scale:new DOMMatrixReadOnly(getComputedStyle(n).transform).a,
          z:Number(getComputedStyle(n).zIndex),
          opacity:Number(getComputedStyle(n).opacity)}))""")
        assert len(data)==2 and data[0]["value"]==data[1]["value"]==degrees,data
        assert abs(data[0]["ax"]-data[1]["ax"])<.01,data
        assert abs(data[0]["ay"]-data[1]["ay"])<.01,data
        scale=(data[0]["scale"]+data[1]["scale"])/2
        assert (abs(data[0]["vx"]-data[1]["vx"])>=42*scale-.02 or
                abs(data[0]["vy"]-data[1]["vy"])>=64.64*scale-.02),data
        assert all(n["layer"]=="skMap" for n in data),data
        return data[0]["ax"],data[0]["ay"],data[0]
    x,y,front=pose(0);assert abs(x-280)<1 and abs(y-(171-64/1.22))<1,("FRONT",x,y)
    editor.locator("#skMap").screenshot(path=f"arsonmix-sonku-editor-front-depth-{width}.png")
    x,y,right=pose(90);assert abs(x-468)<1 and abs(y-171)<1,("RIGHT",x,y)
    x,y,rear=pose(180);assert abs(x-280)<1 and abs(y-(171+64/.78))<1,("REAR",x,y)
    editor.locator("#skMap").screenshot(path=f"arsonmix-sonku-editor-rear-depth-{width}.png")
    x,y,left=pose(-90);assert abs(x-92)<1 and abs(y-171)<1,("LEFT",x,y)
    assert editor.locator(".sk-controls > .sk-space-panel").count()==1
    assert editor.locator("#skPreset").count()==1
    assert editor.locator("#skPower.armix-builtin-fx-power").count()==1
    assert front["depth"]=="far" and rear["depth"]=="near"
    assert front["scale"]<right["scale"]<rear["scale"]
    assert front["z"]<3<rear["z"]
    _,_,far_side=pose(89)
    _,_,near_side=pose(91)
    assert far_side["depth"]=="far" and near_side["depth"]=="near"
    assert far_side["layer"]==near_side["layer"]=="skMap"
    assert abs(far_side["scale"]-near_side["scale"])<.02
    # L and R belong to independent near/far planes when they straddle 90°.
    # Native control snapshots are request-correlated; allow a fresh read
    # instead of reusing the previous consumed requestId (rejected as stale).
    page.wait_for_timeout(270)
    accepted_snapshot(page,state,{**SETTINGS,"moving":False,
        "startAzimuthDegrees":90.0,"stereoSpreadDegrees":40.0})
    pair=editor.locator("#skMap .sk-src").evaluate_all(
        "els=>els.map(n=>({layer:n.parentElement.id,depth:n.dataset.depth}))")
    assert {v["depth"] for v in pair}=={"far","near"},pair
    editor.locator("#skMap").screenshot(path=f"arsonmix-sonku-editor-split-depth-{width}.png")
    page.wait_for_timeout(270)
    accepted_snapshot(page,state,{**SETTINGS,"moving":False,
        "startAzimuthDegrees":-90.0,"stereoSpreadDegrees":0.0})
    # All drag paths now STREAM native edits DURING the gesture. A burst
    # must emit only one in-flight command; the most recent sample follows
    # verified ACK+snapshot, not hundreds of SPSC entries or false UI ACKs.
    def command_count():
        return page.evaluate(
            "()=>window.__actions.filter(a=>a.action==='nativeSonKuSet').length")
    def applied_settings(action,settings):
        emit(page,"arMixBuiltinSonKuAck",{
            "requestId":action["requestId"],"status":"APPLIED"})
        accepted_snapshot(page,state,settings,applied=action["requestId"])
    svg=editor.locator("#skMap").bounding_box()
    assert svg
    def screen(x,y):
        return tuple(editor.locator("#skMap").evaluate("""(map,xy)=>{
            const b=map.getBoundingClientRect();
            return [b.left+xy[0]*b.width/560,b.top+xy[1]*b.height/315];
        }""",[x,y]))

    # SVG speaker movement must affect the JUCE PCM route BEFORE mouseup.
    # FRONT is now visual TOP and acoustic 0°, not bottom.
    source=editor.locator('.sk-src[data-index="0"]')
    sx,sy=screen(float(source.get_attribute("data-visual-x")),
                 float(source.get_attribute("data-visual-y")))
    import math
    vx,vy=float(source.get_attribute("data-visual-x")),float(source.get_attribute("data-visual-y"))
    pointer_angle=math.degrees(math.atan2((vx-280)/188,-(vy-171)/64))
    offset=((-90-pointer_angle+180)%360)-180
    a=math.radians(-offset)
    ex,ey=screen(280+188*math.sin(a),171-64*math.cos(a))
    before=command_count()
    page.mouse.move(sx,sy)
    page.mouse.down()
    page.mouse.move(ex,ey,steps=10)
    assert command_count()==before+1,"Speaker drag not live / SPSC flooded"
    first=last_action(page,"nativeSonKuSet")
    assert first["settings"]["moving"] is False
    page.mouse.up()
    assert command_count()==before+1,"Unverified sends flooded during drag"
    applied_settings(first,{**SETTINGS,"moving":False,
        "stereoSpreadDegrees":0.0,
        "startAzimuthDegrees":first["settings"]["startAzimuthDegrees"]})
    dragAction=last_action(page,"nativeSonKuSet")
    assert dragAction["settings"]["moving"] is False
    assert abs(dragAction["settings"]["startAzimuthDegrees"])<5,dragAction
    if dragAction["requestId"]!=first["requestId"]:
        assert command_count()==before+2,"Latest-wins did not coalesce"
        applied_settings(dragAction,{**SETTINGS,"moving":False,
            "stereoSpreadDegrees":0.0,"startAzimuthDegrees":
            dragAction["settings"]["startAzimuthDegrees"]})

    # Same global gesture scheduler handles FOUR rotary knobs (pointer, key).
    # The original bug sent NOTHING until pointer release.
    knob=editor.locator("#skSpeed").locator("..")
    box=knob.bounding_box();assert box
    x=box["x"]+box["width"]*.5;y=box["y"]+box["height"]*.5
    before=command_count()
    page.mouse.move(x,y);page.mouse.down()
    page.mouse.move(x,y-17,steps=6)
    assert command_count()==before+1,"Rotary does not stream native edit"
    knobFirst=last_action(page,"nativeSonKuSet")
    page.mouse.up()
    assert command_count()==before+1,"Rotary overran single in-flight"
    firstSettings={**SETTINGS,"moving":False,
        "stereoSpreadDegrees":0.0,"startAzimuthDegrees":0.0,
        "revolutionSeconds":knobFirst["settings"]["revolutionSeconds"]}
    applied_settings(knobFirst,firstSettings)
    dialAction=last_action(page,"nativeSonKuSet")
    assert dialAction["settings"]["revolutionSeconds"]>12,dialAction
    if dialAction["requestId"]!=knobFirst["requestId"]:
        assert command_count()==before+2
        applied_settings(dialAction,{**firstSettings,
            "revolutionSeconds":dialAction["settings"]["revolutionSeconds"]})
    # Verify wheel target is the visible dial, not its pointer-events:none range.
    before=command_count()
    knob.hover();page.mouse.wheel(0,-120)
    page.wait_for_function("n=>window.__actions.filter(a=>a.action==='nativeSonKuSet').length>n",arg=before)
    wheel=last_action(page,"nativeSonKuSet")
    assert wheel["settings"]["revolutionSeconds"]>dialAction["settings"]["revolutionSeconds"]
    applied_settings(wheel,wheel["settings"])
    # M4: native SPACE must be an actual typed ACK/readback edit.
    # No browser-only audio, no visual success before PCM applied.
    assert editor.locator(".sk-space-options button").count()==4
    assert editor.locator("#skDistance").is_disabled()
    assert editor.locator("#skAmbience").is_disabled()
    assert editor.locator("#skReflections").is_disabled()
    assert editor.locator("#skTrimValue").inner_text().endswith("dB")
    assert editor.locator("#skTrim").get_attribute("max")=="12"
    room=editor.locator('[data-sk-room="2"]')
    room.scroll_into_view_if_needed()
    assert room.get_attribute("aria-pressed")=="false"
    # V12 mechanical keys have dark edges and a deliberately subtle metallic bevel.
    # Canonical power/close retain their independent semantic chrome.
    def assert_dark_released(locator):
        style=locator.evaluate("""n=>{
          const s=getComputedStyle(n);
          return {borders:[s.borderTopColor,s.borderRightColor,
            s.borderBottomColor,s.borderLeftColor],shadow:s.boxShadow};
        }""")
        if locator.get_attribute("id") in ("skPower","skClose"):
            expected=("rgb(99, 113, 121)" if locator.get_attribute("id")=="skPower"
                      else "rgb(96, 125, 140)")
            assert all(c==expected for c in style["borders"]),style
        else:
            assert all(c=="rgb(13, 17, 19)" for c in style["borders"]),style
        assert style["shadow"]!="none",style
    assert_dark_released(room)
    assert_dark_released(editor.locator("#skClose"))
    released=room.evaluate("n=>getComputedStyle(n).boxShadow")
    bounds=room.bounding_box()
    assert bounds
    page.mouse.move(bounds["x"]+bounds["width"]/2,bounds["y"]+bounds["height"]/2)
    page.mouse.down()
    try:
        assert room.evaluate("n=>n.matches(':active')")
        # V12's tactile depression is animated over 75 ms. Test the
        # settled visual state while the pointer is still physically held.
        page.wait_for_function("""shadow=>{
          const n=document.querySelector('#mxNativeSonKu [data-sk-room="2"]');
          const cs=getComputedStyle(n);
          return n.matches(':active') && cs.boxShadow!==shadow &&
            cs.transform!=='none' &&
            Math.abs(new DOMMatrixReadOnly(cs.transform).m42-1)<.02;
        }""",arg=released,timeout=1500)
        assert room.get_attribute("aria-pressed")=="false"
        editor.screenshot(path=f"arsonmix-sonku-hardware-pressed-{width}.png")
    finally:
        page.mouse.up()
    scene=last_action(page,"nativeSonKuSet")
    assert scene["settings"]["spacePreset"]==2,scene
    assert scene["settings"]["sourceDistanceMeters"]==1.6,scene
    assert scene["settings"]["roomAmount"]==0.55,scene
    assert scene["settings"]["ambience"]==0.30,scene
    assert "ACCEPTED" not in editor.locator("#skHint").inner_text()
    emit(page,"arMixBuiltinSonKuAck",{
        "requestId":scene["requestId"],"status":"APPLIED"})
    sceneState={**SETTINGS,"moving":False,"startAzimuthDegrees":0.0,
                "stereoSpreadDegrees":0.0,
                "revolutionSeconds":dialAction["settings"]["revolutionSeconds"],
                "spacePreset":2}
    accepted_snapshot(page,state,sceneState,applied=scene["requestId"])
    assert room.get_attribute("aria-pressed")=="true"
    # Approved V12 room key remains mechanically latched 1px below its
    # released face, not visually popped back up after the native ACK.
    page.wait_for_function("""shadow=>{
      const n=document.querySelector('#mxNativeSonKu [data-sk-room="2"]');
      const cs=getComputedStyle(n),t=cs.transform;
      return n.getAttribute('aria-pressed')==='true' && cs.boxShadow!==shadow &&
        t!=='none' && Math.abs(new DOMMatrixReadOnly(t).m42-1)<.02;
    }""",arg=released,timeout=1500)
    assert editor.locator("#skDistance").is_enabled()
    editor.screenshot(path=f"arsonmix-sonku-hardware-latched-{width}.png")
    assert editor.locator("#skAmbience").is_enabled()
    assert editor.locator("#skReflections").is_enabled()
    # The 0..100% controls must reach independent native wet parameters,
    # never only browser-side visual labels. Include a >unity GAIN request
    # to prove the formerly capped 0..100% trim has genuinely become dB gain.
    def apply_slider(selector,value,field):
        editor.locator(selector).evaluate("""(n,v)=>{
          n.value=String(v);
          n.dispatchEvent(new Event('input',{bubbles:true}));
          n.dispatchEvent(new Event('change',{bubbles:true}));
        }""",value)
        sent=last_action(page,"nativeSonKuSet")
        assert field in sent["settings"],sent
        emit(page,"arMixBuiltinSonKuAck",{
            "requestId":sent["requestId"],"status":"APPLIED"})
        return sent
    gain=apply_slider("#skTrim",6.0,"outputTrim")
    assert 1.99<gain["settings"]["outputTrim"]<2.0,gain
    sceneState={**sceneState,"outputTrim":gain["settings"]["outputTrim"]}
    accepted_snapshot(page,state,sceneState,applied=gain["requestId"])
    assert "+6.0 dB" in editor.locator("#skTrimValue").inner_text()
    reflections=apply_slider("#skReflections",85,"roomAmount")
    assert abs(reflections["settings"]["roomAmount"]-.85)<.001
    sceneState={**sceneState,"roomAmount":.85}
    accepted_snapshot(page,state,sceneState,applied=reflections["requestId"])
    assert editor.locator("#skReflectionsValue").inner_text()=="85%"
    reverb=apply_slider("#skAmbience",70,"ambience")
    assert abs(reverb["settings"]["ambience"]-.70)<.001
    sceneState={**sceneState,"ambience":.70}
    accepted_snapshot(page,state,sceneState,applied=reverb["requestId"])
    assert editor.locator("#skAmbienceValue").inner_text()=="70%"
    # All ROOM sliders are realtime, independent of final pointer release.
    # Native mock ACK is deliberately withheld while the mouse is moving:
    # there MUST be one, and only one, SPSC edit in flight.
    slider=editor.locator("#skDistance")
    rect=slider.bounding_box();assert rect
    sy=rect["y"]+rect["height"]*.5
    before=command_count()
    page.mouse.move(rect["x"]+rect["width"]*.20,sy)
    page.mouse.down()
    page.mouse.move(rect["x"]+rect["width"]*.76,sy,steps=12)
    held=float(slider.input_value())
    assert held>3.0,("Distance pointer gesture not effective",held)
    assert command_count()==before+1,"Distance changed only after release or flooded DSP"
    distanceFirst=last_action(page,"nativeSonKuSet")
    assert distanceFirst["settings"]["sourceDistanceMeters"]>=1.6
    # Simulate a delayed periodic snapshot DURING the gesture: no thumb snap.
    page.wait_for_timeout(310)
    accepted_snapshot(page,state,sceneState)
    assert abs(float(slider.input_value())-held)<.15,(
        "Native snapshot incorrectly reverted held range thumb",
        held,slider.input_value())
    assert editor.locator("#skDistanceValue").inner_text()==f"{held:.1f} m"
    page.mouse.up()
    assert command_count()==before+1
    firstState={**sceneState,
                "sourceDistanceMeters":distanceFirst["settings"]["sourceDistanceMeters"]}
    applied_settings(distanceFirst,firstState)
    userDistance=last_action(page,"nativeSonKuSet")
    assert userDistance["settings"]["sourceDistanceMeters"]>3.,userDistance
    if userDistance["requestId"]!=distanceFirst["requestId"]:
        assert command_count()==before+2,"Latest range edit not coalesced after ACK"
        sceneState={**sceneState,
                    "sourceDistanceMeters":userDistance["settings"]["sourceDistanceMeters"]}
        applied_settings(userDistance,sceneState)
    else:
        sceneState=firstState
    # Verify a burst of 30 values on REVERB sends bounded realtime packets
    # before a final change. This catches accidental unbounded streaming.
    before=command_count()
    editor.locator("#skAmbience").evaluate("""n=>{
      for(let i=0;i<30;i++){
        n.value=String(i%2?i*3:30+i);
        n.dispatchEvent(new Event('input',{bubbles:true}));
      }
    }""")
    page.wait_for_timeout(60)
    assert command_count()==before+1,"Reverb did not stream / issued uncontrolled edits"
    one=last_action(page,"nativeSonKuSet")
    assert one["settings"]["ambience"]!=sceneState["ambience"]
    # Make a FINAL distinct value while earlier PCM ACK is still pending.
    editor.locator("#skAmbience").evaluate("""n=>{
       n.value="71";n.dispatchEvent(new Event('input',{bubbles:true}));
       n.dispatchEvent(new Event('change',{bubbles:true}));
    }""")
    assert command_count()==before+1,"Reverb flooded the native SPSC"
    applied_settings(one,{**sceneState,"ambience":one["settings"]["ambience"]})
    finalReverb=last_action(page,"nativeSonKuSet")
    assert finalReverb["requestId"]!=one["requestId"],"Latest 71% edit lost"
    assert finalReverb["settings"]["ambience"]==.71
    sceneState={**sceneState,"ambience":.71}
    applied_settings(finalReverb,sceneState)
    # Programmatic range edit emits native DOM input+change for keyboard /
    # automation, using the exact same transaction and ACK fences.
    editor.locator("#skDistance").evaluate("""n=>{
      n.value='5.0';n.dispatchEvent(new Event('input',{bubbles:true}));
      n.dispatchEvent(new Event('change',{bubbles:true}));}""")
    distance=last_action(page,"nativeSonKuSet")
    assert distance["settings"]["spacePreset"]==2,distance
    assert abs(distance["settings"]["sourceDistanceMeters"]-5.0)<.01,distance
    emit(page,"arMixBuiltinSonKuAck",{
        "requestId":distance["requestId"],"status":"APPLIED"})
    sceneState={**sceneState,"sourceDistanceMeters":5.0}
    accepted_snapshot(page,state,sceneState,applied=distance["requestId"])
    editor.locator('[data-sk-room="1"]').click()
    clamped=last_action(page,"nativeSonKuSet")
    assert clamped["settings"]["spacePreset"]==1,clamped
    assert clamped["settings"]["sourceDistanceMeters"]<=3.1,clamped
    emit(page,"arMixBuiltinSonKuAck",{
        "requestId":clamped["requestId"],"status":"APPLIED"})
    sceneState={**sceneState,"spacePreset":1,
                "sourceDistanceMeters":clamped["settings"]["sourceDistanceMeters"]}
    accepted_snapshot(page,state,sceneState,applied=clamped["requestId"])
    editor.locator('[data-sk-room="0"]').click()
    off=last_action(page,"nativeSonKuSet")
    assert off["settings"]["spacePreset"]==0,off
    emit(page,"arMixBuiltinSonKuAck",{
        "requestId":off["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,{**sceneState,"spacePreset":0},
                      applied=off["requestId"])
    assert editor.locator("#skDistance").is_disabled()
    assert editor.locator("#skAmbience").is_disabled()
    assert editor.locator("#skReflections").is_disabled()
    # Every schema-v2 compatible rotary is tested with INPUT ALONE,
    # not a synthetic input+change pair that could hide release-only audio.
    sceneState={**sceneState,"spacePreset":0}
    for control,value,key in [
        ("skSpeed",18.0,"revolutionSeconds"),
        ("skSpread",45,"stereoSpreadDegrees"),
        ("skTrim",3.0,"outputTrim"),
    ]:
        before=command_count()
        editor.locator("#"+control).evaluate("""(n,v)=>{
            n.value=String(v);
            n.dispatchEvent(new Event('input',{bubbles:true}));
        }""",value)
        page.wait_for_timeout(58)
        assert command_count()==before+1,(control,"no native edit on input")
        cmd=last_action(page,"nativeSonKuSet")
        assert cmd["settings"][key]!=sceneState[key],(control,cmd)
        sceneState={**sceneState,key:cmd["settings"][key]}
        applied_settings(cmd,sceneState)
        # Committing an already-applied value must not create a duplicate
        # SPSC native edit.
        editor.locator("#"+control).evaluate(
            "n=>n.dispatchEvent(new Event('change',{bubbles:true}))")
        assert command_count()==before+1,(control,"duplicate final edit")
    # A genuine schema-v11 native capability unlocks the five ready-to-use
    # scenes. This is a REAL DOM event and nativeSonKuSet/ACK/readback, not
    # a fixture directly mutating the editor's internal draft.
    room11={**sceneState,"renderMode":9,"musicCompatibleLowFrequency":False,
        "headYawDegrees":0.0,"directElevationDegrees":0.0,
        "hrtfElevationTrimDegrees":0.0}
    page.wait_for_timeout(300)
    accepted_snapshot(page,state,room11,schema=11)
    assert editor.locator("#skMix").count()==0
    assert editor.locator("#skYawRow").count()==0
    yaw=editor.locator("#skHeadYaw")
    assert yaw.is_enabled()
    assert "sk-rotary" in yaw.locator("xpath=ancestor::label").get_attribute("class").split()
    before=command_count()
    yaw.evaluate("""n=>{n.value='-47';n.dispatchEvent(new Event('input',{bubbles:true}));}""")
    page.wait_for_timeout(58)
    assert command_count()==before+1,"Yaw must stream before release"
    yaw_cmd=last_action(page,"nativeSonKuSet")
    assert yaw_cmd["settings"]["headYawDegrees"]==-47
    assert yaw_cmd["settings"]["spatialMix"]==1
    emit(page,"arMixBuiltinSonKuAck",{"requestId":yaw_cmd["requestId"],"status":"APPLIED"})
    room11=yaw_cmd["settings"]
    accepted_snapshot(page,state,room11,applied=yaw_cmd["requestId"],schema=11)
    assert yaw.input_value()=="-47"
    assert editor.locator("#skYawValue").inner_text()=="-47°"
    yaw.evaluate("n=>n.dispatchEvent(new Event('change',{bubbles:true}))")
    assert command_count()==before+1
    # Actual mouse gesture through the existing tactile knob path.
    dial=yaw.locator("..")
    dial.scroll_into_view_if_needed()
    bounds=dial.bounding_box()
    assert bounds
    x=bounds["x"]+bounds["width"]/2
    y=bounds["y"]+bounds["height"]/2
    before=command_count()
    page.mouse.move(x,y)
    page.mouse.down()
    page.mouse.move(x,y-12)
    page.wait_for_timeout(58)
    assert command_count()==before+1,"Yaw drag did not send native edit"
    drag_cmd=last_action(page,"nativeSonKuSet")
    assert drag_cmd["settings"]["headYawDegrees"]>-47
    page.mouse.up()
    emit(page,"arMixBuiltinSonKuAck",{"requestId":drag_cmd["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,drag_cmd["settings"],applied=drag_cmd["requestId"],schema=11)
    assert command_count()==before+1
    assert float(yaw.input_value())==drag_cmd["settings"]["headYawDegrees"]
    # Bipolar arc must start at 12 o'clock and terminate exactly at the
    # pointer, including both endpoints and a completely neutral 0°.
    def check_yaw_arc(value):
        arc=yaw.evaluate("""n=>{
          const d=n.closest('.sk-dial');
          const cs=getComputedStyle(d);
          const track=getComputedStyle(d.querySelector('.sk-dial-track'));
          const needle=getComputedStyle(d.querySelector('.sk-dial-needle'));
          const m=new DOMMatrixReadOnly(needle.transform);
          return {bipolar:d.classList.contains('sk-dial-bipolar'),
            start:parseFloat(cs.getPropertyValue('--sk-arc-start')),
            end:parseFloat(cs.getPropertyValue('--sk-arc-end')),
            sweep:parseFloat(cs.getPropertyValue('--sk-sweep')),
            needle:Math.atan2(m.b,m.a)*180/Math.PI,
            duration:needle.transitionDuration,
            lit:[...d.querySelectorAll('.skv12-led-segment')].map((e,i)=>e.classList.contains('skv12-lit')?i:-1).filter(i=>i>=0)};
        }""")
        sweep=135+value*.75
        assert arc["bipolar"] and abs(arc["sweep"]-sweep)<.011,arc
        assert abs(arc["start"]-min(135,sweep))<.011,arc
        assert abs(arc["end"]-max(135,sweep))<.011,arc
        assert abs(arc["needle"]-(sweep-135))<.02,arc
        assert arc["duration"]=="0s",arc
        idx=round((value+180)/360*20)
        assert arc["lit"]==list(range(min(10,idx),max(10,idx)+1)),arc
    for value in (-180,-90,0,90,180):
        before=command_count()
        yaw.evaluate("""(n,v)=>{n.value=String(v);n.dispatchEvent(new Event('input',{bubbles:true}));}""",value)
        page.wait_for_timeout(58)
        assert command_count()==before+1,(value,"yaw native edit missing")
        cmd=last_action(page,"nativeSonKuSet")
        assert cmd["settings"]["headYawDegrees"]==value and cmd["settings"]["spatialMix"]==1
        check_yaw_arc(value) # live draft, before ACK
        emit(page,"arMixBuiltinSonKuAck",{"requestId":cmd["requestId"],"status":"APPLIED"})
        accepted_snapshot(page,state,cmd["settings"],applied=cmd["requestId"],schema=11)
        check_yaw_arc(value) # authoritative readback
        if value in (-90,0,90):
            dial.screenshot(path=f"arsonmix-sonku-editor-yaw-{value}-{width}.png")
    before=command_count()
    dial.dblclick()
    page.wait_for_timeout(58)
    assert command_count()==before+1,"Double-click must center yaw once"
    cmd=last_action(page,"nativeSonKuSet")
    assert cmd["settings"]["headYawDegrees"]==0
    emit(page,"arMixBuiltinSonKuAck",{"requestId":cmd["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,cmd["settings"],applied=cmd["requestId"],schema=11)
    check_yaw_arc(0)
    factory=editor.locator("#skPreset")
    assert factory.is_enabled(),"Valid P9.1+P9.2 native capability must unlock presets"
    assert factory.input_value()=="CUSTOM","Saved non-factory scene was overwritten"
    before=command_count()
    factory.select_option("music")
    assert command_count()==before+1,"Factory scene did not issue one native transaction"
    applied=last_action(page,"nativeSonKuSet")
    proposed=applied["settings"]
    assert proposed["renderMode"]==9 and proposed["moving"] is True,proposed
    assert proposed["revolutionSeconds"]==6.5,proposed
    assert proposed["stereoSpreadDegrees"]==82 and proposed["outputTrim"]==1.9,proposed
    assert proposed["spacePreset"]==3 and proposed["sourceDistanceMeters"]==3.1,proposed
    assert abs(proposed["roomAmount"]-1.0)<.001 and abs(proposed["ambience"]-.62)<.001
    emit(page,"arMixBuiltinSonKuAck",{
        "requestId":applied["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,proposed,applied=applied["requestId"],schema=11)
    assert factory.input_value()=="music","Native-accepted preset did not stay selected"
    # Owner regression: real held speaker drag with repeated native ACKs.
    factory.evaluate("""n=>{
      window.__presetDragMutations=[];
      window.__presetDragObserver=new MutationObserver(records=>{
        for(const r of records)window.__presetDragMutations.push(r.attributeName||r.type);
      });
      window.__presetDragObserver.observe(n,{attributes:true,childList:true,
        subtree:true,attributeFilter:['disabled']});
    }""")
    speaker=editor.locator('.sk-src[data-index="0"]')
    rect=speaker.bounding_box()
    assert rect
    page.mouse.move(rect["x"]+rect["width"]/2,rect["y"]+rect["height"]/2)
    page.mouse.down()
    before=command_count()
    for x,y in [(280,107),(468,171),(280,235)]:
        page.wait_for_timeout(50)
        page.mouse.move(*screen(x,y))
        page.wait_for_function("""n=>window.__actions.filter(a=>a.action==='nativeSonKuSet').length===n""",
                               arg=before+1,timeout=2000)
        assert factory.is_enabled() and factory.input_value()=="music"
        cmd=last_action(page,"nativeSonKuSet")
        assert cmd["settings"]["moving"] is False
        emit(page,"arMixBuiltinSonKuAck",{"requestId":cmd["requestId"],"status":"APPLIED"})
        assert factory.is_enabled() and factory.input_value()=="music"
        accepted_snapshot(page,state,cmd["settings"],applied=cmd["requestId"],schema=11)
        assert factory.is_enabled() and factory.input_value()=="music"
        before+=1
    page.mouse.up()
    assert command_count()==before,"Release replayed already accepted speaker edit"
    assert factory.is_enabled() and factory.input_value()=="CUSTOM"
    mutations=factory.evaluate("""()=>{
      const obs=window.__presetDragObserver;
      for(const r of obs.takeRecords())window.__presetDragMutations.push(r.attributeName||r.type);
      obs.disconnect();return window.__presetDragMutations;
    }""")
    assert not mutations,("Preset selector DOM mutated during manual drag",mutations)
    factory.select_option("music")
    restored=last_action(page,"nativeSonKuSet")
    emit(page,"arMixBuiltinSonKuAck",{"requestId":restored["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,restored["settings"],applied=restored["requestId"],schema=11)
    assert factory.is_enabled() and factory.input_value()=="music"
    # Orbit transaction must not flash the accepted LED or preset availability.
    motion=editor.locator("#skMotion")
    page.evaluate("""()=>{
      window.__orbitMutations=[];
      const n=document.getElementById('skMotion'),p=document.getElementById('skPreset');
      window.__orbitObserver=new MutationObserver(rs=>{
        for(const r of rs)window.__orbitMutations.push([r.target.id,r.attributeName,r.oldValue]);
      });
      window.__orbitObserver.observe(n,{attributes:true,attributeOldValue:true,attributeFilter:['aria-pressed']});
      window.__orbitObserver.observe(p,{attributes:true,attributeOldValue:true,attributeFilter:['disabled']});
    }""")
    # P10.5: ACK received but accepted readback is lost. The existing
    # heartbeat must retry a READ, not replay SET or get stuck.
    before=command_count()
    motion.click()
    lost_read=last_action(page,"nativeSonKuSet")
    assert command_count()==before+1
    assert factory.is_enabled() and factory.input_value()=="music"
    assert motion.get_attribute("aria-pressed")=="true"
    motion.evaluate("n=>n.click()")
    assert command_count()==before+1,"Pending Orbit accepted a second SET"
    assert not editor.locator(".sk-controls").evaluate("n=>n.inert")
    assert page.evaluate("()=>window.__orbitMutations")==[]
    emit(page,"arMixBuiltinSonKuAck",{"requestId":lost_read["requestId"],"status":"APPLIED"})
    first_read=last_action(page,"nativeSonKuSnapshot")["requestId"]
    page.wait_for_function("""id=>window.__actions.filter(a=>a.action==='nativeSonKuSnapshot').at(-1).requestId!==id""",
                           arg=first_read,timeout=2500)
    assert command_count()==before+1
    assert factory.is_enabled() and motion.get_attribute("aria-pressed")=="true"
    accepted_snapshot(page,state,lost_read["settings"],applied=lost_read["requestId"],schema=11)
    assert editor.locator("#skHint").inner_text()=="DSP APPLIED · ACCEPTED"
    assert factory.is_enabled() and motion.get_attribute("aria-pressed")=="false"
    mutations=page.evaluate("""()=>{
      const o=window.__orbitObserver;
      for(const r of o.takeRecords())window.__orbitMutations.push([r.target.id,r.attributeName,r.oldValue]);
      o.disconnect();return window.__orbitMutations;
    }""")
    assert mutations==[["skMotion","aria-pressed","true"]],mutations
    # Missing ACK entirely. No optimistic success; readback must match the
    # exact applied request, not merely the same instance or settings.
    before=command_count()
    editor.locator("#skMotion").click()
    lost_ack=last_action(page,"nativeSonKuSet")
    assert command_count()==before+1
    page.wait_for_function("""()=>document.querySelector('#mxNativeSonKu').dataset.recovering==='true'""",
                           timeout=4500)
    assert "TIMEOUT" in editor.locator("#skHint").inner_text()
    assert factory.is_disabled()
    assert editor.locator(".sk-controls").evaluate("n=>n.inert")
    accepted_snapshot(page,state,lost_read["settings"],applied=lost_read["requestId"],schema=11)
    assert editor.get_attribute("data-recovering")=="true"
    editor.locator("#skMotion").evaluate("n=>n.click()")
    assert command_count()==before+1,"Recovery must not replay or race pending native SET"
    stale_read=last_action(page,"nativeSonKuSnapshot")["requestId"]
    page.wait_for_function("""id=>window.__actions.filter(a=>a.action==='nativeSonKuSnapshot').at(-1).requestId!==id""",
                           arg=stale_read,timeout=2500)
    accepted_snapshot(page,state,lost_ack["settings"],applied=lost_ack["requestId"],schema=11)
    assert editor.get_attribute("data-recovering")=="true","Snapshot alone cannot substitute for ACK"
    assert factory.is_disabled()
    emit(page,"arMixBuiltinSonKuAck",{"requestId":lost_ack["requestId"],"status":"APPLIED"})
    assert editor.get_attribute("data-recovering")=="true","ACK alone cannot unlock recovery"
    assert factory.is_disabled()
    accepted_snapshot(page,state,lost_ack["settings"],applied=lost_ack["requestId"],schema=11)
    assert editor.get_attribute("data-recovering")=="false"
    assert editor.locator("#skHint").inner_text()=="DSP APPLIED · ACCEPTED"
    assert factory.is_enabled()
    emit(page,"arMixBuiltinSonKuAck",{"requestId":lost_ack["requestId"],"status":"APPLIED"})
    assert editor.locator("#skHint").inner_text()=="DSP APPLIED · ACCEPTED"
    assert command_count()==before+1
    # New transaction after recovery remains ACK+readback gated.
    editor.locator("#skMotion").click()
    recovered_edit=last_action(page,"nativeSonKuSet")
    assert recovered_edit["requestId"]!=lost_ack["requestId"]
    emit(page,"arMixBuiltinSonKuAck",{"requestId":recovered_edit["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,recovered_edit["settings"],applied=recovered_edit["requestId"],schema=11)
    factory.select_option("music")
    restored=last_action(page,"nativeSonKuSet")
    emit(page,"arMixBuiltinSonKuAck",{"requestId":restored["requestId"],"status":"APPLIED"})
    accepted_snapshot(page,state,restored["settings"],applied=restored["requestId"],schema=11)
    assert factory.input_value()=="music"
    # Actual accepted mixer graph is the SINGLE authority for FX Power,
    # including individual insert bypass vs whole rack disabled.
    state["graph"]["channels"][0]["fxRackBypassed"]=False
    state["graph"]["channels"][0]["inserts"][0]["bypassed"]=False
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("""()=>
      document.getElementById('skPower')?.dataset.fxState==='on'""")
    assert editor.locator("#skPower").is_enabled()
    state["graph"]["channels"][0]["inserts"][0]["bypassed"]=True
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("""()=>
      document.getElementById('skPower')?.dataset.fxState==='off'""")
    assert editor.locator("#skPower").is_enabled()
    assert_dark_released(editor.locator("#skPower"))
    state["graph"]["channels"][0]["fxRackBypassed"]=True
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("""()=>
      document.getElementById('skPower')?.dataset.fxState==='rack-off'""")
    assert editor.locator("#skPower").is_disabled()
    bounds=editor.bounding_box()
    assert bounds and bounds["width"]>260 and bounds["width"]<width+2
    # All listener and rendering JS exceptions remain fatal.
    assert not failures,(width,height,failures)
    page.screenshot(path=f"arsonmix-sonku-editor-{width}.png")
    # Native FUX-1 is a fixed hardware face, clipped by the ONE mixer WebView.
    # Assert original geometry AND recoverability rather than forcing mobile layout.
    assert page.locator("#armix-native-inline-fx-clip").count()==1
    def native_layout():
        return editor.evaluate("""n=>{
          const box=n.getBoundingClientRect(),head=n.querySelector('.sk-head');
          const map=n.querySelector('#skMap'),b=map.getBoundingClientRect();
          return {width:box.width,scroll:n.scrollWidth,client:n.clientWidth,
            headScroll:head.scrollWidth,headClient:head.clientWidth,
            mapWidth:map.getBoundingClientRect().width,mapHeight:map.getBoundingClientRect().height,
            columns:getComputedStyle(n.querySelector('.sk-content')).gridTemplateColumns,
            spaceColumns:getComputedStyle(n.querySelector('.sk-space-panel')).gridTemplateColumns,
            roundTrip:Math.abs(b.width/b.height-16/9)};
        }""")
    before=command_count()
    editor.locator('[data-size-mode="small"]').click()
    assert abs(editor.bounding_box()["width"]-720)<2
    editor.locator('[data-size-mode="large"]').click()
    assert abs(editor.bounding_box()["width"]-900)<2
    assert command_count()==before,"Size switch must not edit DSP"
    baseline=native_layout()
    for viewport in ({"width":680,"height":740},{"width":390,"height":740}):
        page.set_viewport_size(viewport)
        page.wait_for_timeout(100)
        layout=native_layout()
        assert abs(layout["width"]-900)<2,layout
        assert layout["scroll"]<=layout["client"]+1,layout
        assert layout["headScroll"]<=layout["headClient"]+1,layout
        assert layout["columns"]==baseline["columns"],layout
        assert layout["spaceColumns"]==baseline["spaceColumns"],layout
        assert abs(layout["mapWidth"]-baseline["mapWidth"])<1,layout
        assert abs(layout["mapHeight"]-baseline["mapHeight"])<1,layout
        assert layout["roundTrip"]<.02,layout
        page.screenshot(path=f"arsonmix-sonku-editor-native-clipped-{viewport['width']}.png")
        # Use the actual production pan owner, then verify the close target
        # is physically reachable in the clipped viewport.
        editor.evaluate("""n=>{
          const close=n.querySelector('#skClose').getBoundingClientRect();
          window.__ARMIX_NATIVE_INLINE_FX_CLIP__.move(n,innerWidth-close.right-12,0);
        }""")
        close=editor.locator("#skClose").bounding_box()
        assert close and close["x"]>=0 and close["x"]+close["width"]<=viewport["width"],close
        assert abs(editor.bounding_box()["width"]-900)<2
        page.screenshot(path=f"arsonmix-sonku-editor-native-panned-{viewport['width']}.png")
    editor.locator("#skClose").click()
    assert editor.is_hidden()
    assert not failures,failures
    page.close()

def exercise_browser_layout(browser,out):
    # Independent non-native visual-only instance of the same compiled module.
    page=browser.new_page(viewport={"width":680,"height":740})
    failures=[]
    page.on("pageerror",lambda exc:failures.append(str(exc)))
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.ArSonMixNativeSonKu")
    assert page.locator("#armix-native-inline-fx-clip").count()==0
    page.evaluate("""()=>window.ArSonMixNativeSonKu.open(
        {id:22,name:'VISUAL PREVIEW',slotBypass:[false]},0)""")
    editor=page.locator("#mxNativeSonKu")
    editor.wait_for(state="visible")
    page.set_viewport_size({"width":1280,"height":800})
    head=editor.locator(".sk-head")
    before=editor.bounding_box()
    h=head.bounding_box()
    page.mouse.move(h["x"]+20,h["y"]+h["height"]/2)
    page.mouse.down()
    page.mouse.move(1277,797,steps=12)
    page.mouse.up()
    parked=editor.bounding_box()
    assert parked["x"]+parked["width"]>1280+20,parked
    assert parked["y"]+parked["height"]>800+20,parked
    assert abs(parked["width"]-before["width"])<1,(before,parked)
    assert page.evaluate("()=>scrollX===0&&scrollY===0")
    page.screenshot(path="arsonmix-sonku-editor-browser-edge-parked.png")
    h=head.bounding_box()
    page.mouse.dblclick(h["x"]+12,min(795,h["y"]+10))
    restored=editor.bounding_box()
    assert restored["x"]>=0 and restored["x"]+restored["width"]<=1281,restored
    assert restored["y"]>=0 and restored["y"]+restored["height"]<=801,restored
    for viewport in ({"width":680,"height":740},{"width":390,"height":740}):
        page.set_viewport_size(viewport)
        page.wait_for_timeout(100)
        layout=editor.evaluate("""n=>{
          const box=n.getBoundingClientRect(),head=n.querySelector('.sk-head');
          const close=n.querySelector('#skClose').getBoundingClientRect();
          return {left:box.left,right:box.right,scroll:n.scrollWidth,client:n.clientWidth,
            headScroll:head.scrollWidth,headClient:head.clientWidth,closeRight:close.right};
        }""")
        assert layout["left"]>=-1 and layout["right"]<=viewport["width"]+1,layout
        assert layout["scroll"]<=layout["client"]+1,layout
        assert layout["headScroll"]<=layout["headClient"]+1,layout
        assert layout["closeRight"]<=layout["right"]+1,layout
        page.screenshot(path=f"arsonmix-sonku-editor-responsive-{viewport['width']}.png")
    assert not failures,failures
    page.close()

def exercise_offline_workspace(browser,out):
    # FIELD bootstrap selects JUCE for live. Offline logical state is a
    # distinct authority and must retain its existing editor without audio.
    page=browser.new_page(viewport={"width":1366,"height":768})
    failures=[]
    page.on("pageerror",lambda exc:failures.append(str(exc)))
    page.add_init_script(NATIVE_EVENTS + """window.__events=[];
      window.__JUCE__={initialisationData:{arMixSonKuRenderer:["JUCE_SVG_PNG"]},
        backend:{emitEvent(name,payload){window.__events.push({name,payload});},
                 ...window.__nativeListenerMethods}};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
    project_approved_editor_for_component_smoke(page)
    state=offline_snapshot()
    state["logicalMixer"]["graph"]["channels"][0]["inserts"]=[
        {"id":"logical-sonku","catalogId":CATALOG,"name":"8D-SonKu","bypassed":False}]
    emit(page,"arMixConsoleSnapshot",state)
    page.wait_for_function("()=>document.documentElement.dataset.armixNativeAuthority==='logical-editable'")
    page.locator("#tracks .strip").first.locator('[data-action="openPlugin"][data-slot="0"]').click()
    editor=page.locator("#mxNativeSonKu")
    editor.wait_for(state="visible")
    page.wait_for_function("()=>window.__events.some(e=>e.payload?.action==='nativeSonKuSnapshot')")
    req=page.evaluate("()=>window.__events.find(e=>e.payload?.action==='nativeSonKuSnapshot').payload")
    assert req["workspaceToken"]=="workspace-a" and req["deviceEpoch"]=="0",req
    assert req["instanceId"]=="logical-sonku" and req["channelId"]=="1",req
    assert not page.evaluate("()=>window.__events.some(e=>e.payload?.action==='nativeSonKuEditorOpen'||e.name==='arMixConsoleIntent')")
    editor.locator("#skClose").click()
    assert editor.is_hidden()
    assert page.evaluate("()=>window.ArSonMixNativeSonKu.open({id:999,name:'UNKNOWN'},0)===false")
    assert editor.is_hidden()
    assert not failures,failures
    page.close()
    print("PASS SonKu FIELD bootstrap: accepted offline editor state-only, invalid identity rejected")

def main():
    spec=importlib.util.spec_from_file_location(
        "bundle",ROOT/"scripts/build_approved_native_gui.py")
    bundle=importlib.util.module_from_spec(spec);spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory(prefix="armix-sonku-") as temp,sync_playwright() as p:
        out=Path(temp);bundle.stage(out)
        browser=p.chromium.launch(headless=True)
        # Exact native DSP at full hardware size; narrow clipped SonKu editor
        # now tested inside the original mixer WebView with five peers.
        for width,height in [(1366,768)]:
            exercise(browser,out,width,height)
        exercise_browser_layout(browser,out)
        exercise_offline_workspace(browser,out)
        browser.close()
    print("PASS 8D-SonKu actual native editor: insert intent, no premature GUI,"
          " ACK/readback, reopen, typed settings, native clipping and browser responsiveness."
          " Browser uses a transport mock; native DSP requires CTest and hardware FAT.")

if __name__=="__main__":
    main()
