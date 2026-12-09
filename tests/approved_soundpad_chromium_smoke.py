#!/usr/bin/env python3
"""Real assembled native renderer, not a substitute pad demo.
JUCE event fixture proves GUI intent/readback only, not hardware audio.
"""
from pathlib import Path
import sys
import tempfile
from playwright.sync_api import sync_playwright
from native_event_fixture import NATIVE_EVENTS
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"scripts"))
import build_approved_native_gui as bundle

def geometry(page):
    return page.evaluate("""()=>{const root=document.querySelector('.console-body');
      const strip=document.querySelector('#tracks .strip'),main=document.querySelector('#master');
      return {capacity:Number(root.style.getPropertyValue('--bank-capacity')),
        unit:parseFloat(root.style.getPropertyValue('--channel-w')),
        strip:strip?.getBoundingClientRect().width,main:main.getBoundingClientRect().width,
        dock:root.dataset.soundPadDock, bank:[...document.querySelectorAll('#tracks .strip')].map(e=>e.dataset.id),
        pages:document.querySelector('#bankSelect').options.length};}""")

def exercise(browser,out,evidence,width,height):
    page=browser.new_page(viewport={"width":width,"height":height})
    errors=[]
    page.on("pageerror",lambda error:errors.append(str(error)))
    page.add_init_script(NATIVE_EVENTS+"""window.__padActions=[];window.__hotkeyActions=[];
      window.__JUCE__={backend:{emitEvent(name,payload){
        if(name==='arMixAction'&&String(payload.action).startsWith('soundPad'))window.__padActions.push(payload);
        if(name==='arMixHotkeyIntent')window.__hotkeyActions.push(payload);
      },...window.__nativeListenerMethods}};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__nativeListeners.has('arMixSoundPadState')")
    page.locator("#tracks .strip").first.wait_for(state="visible")
    page.evaluate("document.fonts.ready")
    assert page.locator(".sp-bank [title], .sp-menu [title]").count()==0
    # A plain custom tab stop in the assembled mixer needs the same
    # authored keyboard focus treatment as a native HTML control.
    viewport=page.locator("#viewport")
    page.keyboard.press("Tab")
    viewport.focus()
    assert viewport.evaluate("""e=>{
        const style=getComputedStyle(e);
        return document.activeElement===e&&e.matches(':focus-visible')&&
            style.outlineStyle==='solid'&&style.outlineColor==='rgb(158, 221, 236)';
    }""")
    before=geometry(page)
    assert abs(before["strip"]-before["main"])<=1.2,(width,before)
    page.screenshot(path=str(evidence/f"mixer-before-{width}.png"))
    toggle=page.get_by_role("button",name="SoundPad",exact=True)
    toggle.click()
    page.wait_for_function("()=>document.querySelector('.console-body').dataset.soundPadDock==='docked'")
    after=geometry(page)
    assert after["capacity"]==before["capacity"]-1,(width,before,after)
    assert abs(after["strip"]-before["strip"])<=.05,(width,before,after)
    assert abs(after["main"]-before["main"])<=.05,(width,before,after)
    assert abs(after["strip"]-after["main"])<=1.2,(width,after)
    assert after["bank"]==before["bank"][:after["capacity"]],(width,before,after)
    assert after["pages"]>=before["pages"],(width,before,after)
    assert page.locator(".sp-pad").count()==20
    assert abs(page.locator(".sp-bank").bounding_box()["width"]-after["strip"])<=.05
    # The actual rubber surface has all layers and real gradient diffusion.
    state=dict(epoch="1",revision="1",applied="20",routed=False,detached=False,error="",fader=dict(channel="22",deviceEpoch="9",graphRevision="31",db=0),
       pads=[dict(id=i,label=["Applause","Laugh","Air Horn","Bell"][i%4] if i<12 else f"Pad {i+1}",
          icon=["clap","laugh","horn","bell"][i%4] if i<12 else "wave",gain=.25,
          loaded=i<12,ready=i<12,loading=False,active=False,generation=str(i+1) if i<12 else "0",lastTrigger="0")
          for i in range(20)])
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    fader=page.locator(".sp-bank input.fader")
    assert fader.is_enabled()
    assert page.locator(".sp-bank .pan-section").count()==0
    assert page.locator(".sp-bank .switch-section .mx-hw-key").count()==3
    mute=page.locator('.sp-bank [data-hw-kind="mute"]')
    solo=page.locator('.sp-bank [data-hw-kind="solo"]')
    pfl=page.locator('.sp-bank [data-hw-kind="pfl"]')
    assert pfl.is_disabled()
    assert "waiting for mixer session" in pfl.get_attribute("aria-description")
    assert page.locator(".sp-bank [title], .sp-menu [title]").count()==0
    for key,kind in [(mute,"mute"),(solo,"solo")]:
        key.click()
        assert key.evaluate("e=>getComputedStyle(e).outlineStyle")=="none"
        assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadSwitch",channel="22",deviceEpoch="9",graphRevision="31",kind=kind,enabled=True)
        assert key.get_attribute("aria-pressed")=="false"
        state["fader"][kind]=True
        page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
        assert key.get_attribute("aria-pressed")=="true"
        key.click()
        assert page.evaluate("()=>window.__padActions.at(-1)")["enabled"] is False
        state["fader"][kind]=False
        page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    state["fader"].update(pflAvailable=True,pflSettled=True,pflApplied=False)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert "pre-fader MON" in pfl.get_attribute("aria-description")
    pfl.click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadSwitch",channel="22",deviceEpoch="9",graphRevision="31",kind="pfl",enabled=True)
    assert pfl.get_attribute("aria-pressed")=="false"
    state["fader"].update(pflSettled=False,pflRequested=True)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pfl.is_enabled() and pfl.get_attribute("aria-pressed")=="false"
    assert "waiting for MON output" in pfl.get_attribute("aria-description")
    pfl.click()
    assert page.evaluate("()=>window.__padActions.at(-1)")["enabled"] is False
    state["fader"].update(pflSettled=True,pflApplied=True,pflRequested=True)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pfl.get_attribute("aria-pressed")=="true"
    pfl.click()
    assert page.evaluate("()=>window.__padActions.at(-1)")["enabled"] is False
    state["fader"].update(pflApplied=False,pflAvailable=False)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    fader.evaluate("e=>{e.value='-12';e.dispatchEvent(new Event('input'));e.dispatchEvent(new Event('change'));}")
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadFader",channel="22",deviceEpoch="9",graphRevision="31",db=-12)
    state["fader"]["db"]=-12;state["revision"]="2"
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.locator(".sp-bank .fader-readout").inner_text()=="-12.0 dB"
    # Exact native ID is deliberately not the visible mixer ordinal.
    page.evaluate("""()=>{const source=[...document.querySelectorAll('#tracks .strip')].find(s=>s.querySelector('.identity-number').textContent==='CH 03');
        if(!source)throw Error('Reference Sound FX strip not visible');
        window.ArSonSoundPadChannelIdentity=id=>id==='22'?{number:'CH 03',name:'Sound FX',color:source.style.getPropertyValue('--track-color'),icon:source.querySelector('.identity-symbol').textContent}:null;
        window.dispatchEvent(new Event('arMixSoundPadIdentityChanged'));}""")
    assert page.locator(".sp-bank .identity-number").inner_text()=="CH 03"
    assert page.locator(".sp-bank .identity-name").inner_text()=="Sound FX"
    assert page.locator(".sp-bank .footer-label").inner_text().startswith("Sound FX")
    assert page.locator(".sp-bank .meter-fill").count()==2
    assert page.locator(".sp-bank .meter-fill.left").evaluate("e=>e.style.getPropertyValue('--lit')")=="0%"
    state["fader"].update(meterValid=True,peakL=.5,peakR=.25)
    state["revision"]="3"
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert float(page.locator(".sp-bank .meter-fill.left").evaluate("e=>e.style.getPropertyValue('--lit')").rstrip("%"))>float(page.locator(".sp-bank .meter-fill.right").evaluate("e=>e.style.getPropertyValue('--lit')").rstrip("%"))
    # A short hit followed by one zero snapshot: no further native state
    # notifications. Its stereo hold must continue down the V51 LED grid.
    marker=page.locator(".sp-bank .meter-lane .meter-peak-hold").first
    extent=lambda: float(marker.evaluate("e=>parseFloat(e.style.getPropertyValue('--peak-extent'))"))
    high=extent()
    state["fader"].update(peakL=0,peakR=0)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert marker.evaluate("e=>e.style.opacity")=="1"
    assert extent()==high
    page.wait_for_function("""high=>{const e=document.querySelector('.sp-bank .meter-peak-hold');
      const x=parseFloat(e.style.getPropertyValue('--peak-extent'));
      return e.style.opacity==='1'&&x<high&&x>14;}""",arg=high,timeout=2500)
    page.wait_for_function("()=>[...document.querySelectorAll('.sp-bank .meter-peak-hold')].every(e=>e.style.opacity==='0')",timeout=7000)
    # A measured hit after invalidation must repaint even at the same level.
    state["fader"].update(peakL=.5,peakR=.25)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert marker.evaluate("e=>e.style.opacity")=="1"
    state["fader"].update(meterValid=False)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.locator(".sp-bank .meter-fill.left").evaluate("e=>e.style.getPropertyValue('--lit')")=="0%"
    assert marker.evaluate("e=>e.style.opacity")=="0"
    state["fader"].update(meterValid=True)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert float(page.locator(".sp-bank .meter-fill.left").evaluate("e=>e.style.getPropertyValue('--lit')").rstrip("%"))>0
    assert marker.evaluate("e=>e.style.opacity")=="1"
    state["fader"].update(meterValid=False)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    # Repeated native meter snapshots must not mutate any pad DOM, including
    # hidden page two. A real metadata edit must still paint immediately.
    page.evaluate("""()=>{window.__padMutations=0;
      window.__padObserver=new MutationObserver(records=>window.__padMutations+=records.length);
      window.__padObserver.observe(document.querySelector('.sp-pad-matrix'),{subtree:true,attributes:true,childList:true,characterData:true});}""")
    for peak in [.1,.2,.3,.4]:
        state["fader"].update(meterValid=True,peakL=peak,peakR=peak/2)
        page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.evaluate("()=>window.__padMutations")==0
    state["pads"][19]["label"]="Hidden sample"
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.locator('[data-pad="19"] .sp-label').text_content()=="Hidden sample"
    state["pads"][19]["label"]="Pad 20"
    state["fader"].update(meterValid=False)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    page.evaluate("()=>window.__padObserver.disconnect()")
    # Capture and compare the identical operating point shown by the owner:
    # stereo Sound FX, same color/icon, unity gain, idle meter.
    state["revision"]="4";state["fader"]["db"]=0
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.locator(".sp-bank .fader-readout").inner_text()=="0.0 dB"
    # Actual pointer interaction on the calibrated rail, not just synthetic
    # assignment to input.value. End at the -24 dB physical tick.
    def well_style(strip):
        return strip.locator(".fader-box").evaluate("""e=>{const props=['outlineStyle','outlineWidth','borderColor','borderWidth','boxShadow','backgroundColor','backgroundImage'];const style=p=>Object.fromEntries(props.map(k=>[k,getComputedStyle(e,p)[k]]));return {box:style(null),well:style('::before'),inputOutline:getComputedStyle(e.querySelector('.fader')).outlineStyle};}""")
    pads_strip=page.locator(".sp-bank")
    unfocused=well_style(pads_strip)
    assert unfocused["box"]["outlineStyle"]=="none" and unfocused["inputOutline"]=="none",unfocused
    rail=page.locator(".sp-bank .fader-travel").bounding_box()
    page.keyboard.down("Alt")
    page.mouse.move(rail["x"]+rail["width"]/2,rail["y"]+rail["height"]*.23)
    page.mouse.down()
    assert fader.evaluate("e=>document.activeElement===e"),"Actual pointer focus required"
    assert well_style(pads_strip)==unfocused,("Fader well changed on pointer focus",unfocused,well_style(pads_strip))
    page.mouse.move(rail["x"]+rail["width"]/2,rail["y"]+rail["height"]*.61)
    assert well_style(pads_strip)==unfocused,"Fader well changed during drag"
    page.mouse.up()
    page.keyboard.up("Alt")
    assert well_style(pads_strip)==unfocused,"Fader well changed after release"
    # Keyboard focus and selection must not introduce a second chassis skin.
    fader.evaluate("e=>e.blur()")
    page.keyboard.press("Tab")
    fader.focus()
    assert fader.evaluate("e=>document.activeElement===e")
    assert well_style(pads_strip)==unfocused,"Fader well changed on keyboard focus"
    pads_strip.evaluate("e=>e.classList.add('selected')")
    assert well_style(pads_strip)==unfocused,"Selected fader well changed"
    pads_strip.evaluate("e=>e.classList.remove('selected')")
    fader.evaluate("e=>e.blur()")
    gain=page.evaluate("()=>window.__padActions.filter(a=>a.action==='soundPadFader').at(-1)")
    assert gain["channel"]=="22" and gain["deviceEpoch"]=="9" and abs(gain["db"]+24)<.5,gain
    # Settle the real native readback before capture at unity.
    state["revision"]="5";state["fader"]["db"]=gain["db"]
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    state["revision"]="6";state["fader"]["db"]=0
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.locator(".sp-bank .fader-readout").inner_text()=="0.0 dB"
    assert page.locator(".sp-metal-panel").bounding_box()["y"] < page.locator(".sp-bank .fader-section").bounding_box()["y"]
    page.wait_for_function("""()=>{const a=document.querySelector('#tracks .strip .fader-section'),b=document.querySelector('.sp-bank .fader-section');return a&&b&&Math.abs(a.getBoundingClientRect().top-b.getBoundingClientRect().top)<1}""")
    parity=page.evaluate("""()=>{const a=[...document.querySelectorAll('#tracks .strip')].find(s=>s.querySelector('.identity-number').textContent==='CH 03'),b=document.querySelector('.sp-bank');
      const props=['backgroundColor','backgroundImage','borderTopWidth','borderBottomWidth','boxShadow','paddingTop','paddingBottom','borderRadius'];
      const selectors=['.fader-section','.fader-head','.fader-workspace','.fader-box','.meter-box','.fader-travel','.cap','.bottom-section','.strip-identity-top','.footer-label','.meter-lane','.meter-fill','.vu-scale','.fader-scale','.switch-section'];
      for(const p of props)if(getComputedStyle(a)[p]!==getComputedStyle(b)[p])throw Error('Chassis '+p+' differs');
      const diffs=[];for(const s of selectors){const x=a.querySelector(s),y=b.querySelector(s),r=x.getBoundingClientRect(),q=y.getBoundingClientRect(),sx=getComputedStyle(x),sy=getComputedStyle(y);
        if(Math.abs(r.top-q.top)>1)diffs.push([s,'top',r.top,q.top]);
        if(Math.abs(r.height-q.height)>1||Math.abs(r.width-q.width)>1)diffs.push([s,'size',r.width,r.height,q.width,q.height]);
        for(const p of props)if(sx[p]!==sy[p])diffs.push([s,p,sx[p],sy[p]]);
      }return diffs;}""")
    assert not parity,(width,height,parity)
    assert page.locator(".sp-pad:visible").count()==10
    assert page.locator('[data-pad="9"]').is_visible()
    assert page.locator(".sp-bank .sp-status").count()==0
    grid=page.locator(".sp-grid").bounding_box()
    first=page.locator('[data-pad="0"]').bounding_box()
    tenth=page.locator('[data-pad="9"]').bounding_box()
    assert first["width"]>0 and first["height"]>0
    assert abs(grid["y"]+grid["height"]-tenth["y"]-tenth["height"]-1)<.6
    assert abs(grid["x"]+grid["width"]-tenth["x"]-tenth["width"]-1)<.6
    pad=page.locator('.sp-pad[data-pad="0"]')
    pad.scroll_into_view_if_needed()
    page.wait_for_function("""()=>{const e=document.querySelector('.sp-pad[data-pad="0"] .sp-emission');return e&&Math.abs(Number(getComputedStyle(e).opacity)-.0516)<.005}""")
    material=pad.evaluate("""e=>{const c=e.querySelector('.sp-cap'),f=e.querySelector('.sp-face'),l=e.querySelector('.sp-emission');
      return {aspect:e.offsetWidth/e.offsetHeight,gradient:getComputedStyle(l).backgroundImage,
        capShadow:getComputedStyle(c).boxShadow,faceShadow:getComputedStyle(f).boxShadow,
        sidewall:getComputedStyle(c).backgroundImage,glaze:!!e.querySelector('.sp-glaze'),grain:!!e.querySelector('.sp-grain')};}""")
    assert material["aspect"]>0 and material["glaze"] and material["grain"],material
    assert material["gradient"].count("radial-gradient")==2 and "linear-gradient" in material["gradient"],material
    assert material["capShadow"]!="none" and material["faceShadow"]!="none",material
    assert "rgba(0, 225, 188," in material["sidewall"],material
    # Actual assembled DOM: wrapper and SVG must fit the pad rather than
    # falling back to the intrinsic SVG size when a CSS variable is missing.
    glyphs=page.locator(".sp-pad:visible").evaluate_all("""pads=>pads.map(p=>{
      const cap=p.querySelector('.sp-face').getBoundingClientRect(),icon=p.querySelector('.sp-icon'),svg=icon.querySelector('svg'),label=p.querySelector('.sp-label').getBoundingClientRect(),a=icon.getBoundingClientRect(),b=svg.getBoundingClientRect();
      return {cap:cap.toJSON(),icon:a.toJSON(),svg:b.toJSON(),label:label.toJSON(),hidden:getComputedStyle(icon).display==='none'};
    })""")
    for g in glyphs:
        assert g["label"]["top"]>=g["cap"]["top"]-.5 and g["label"]["bottom"]<=g["cap"]["bottom"]+.5,g
        if not g["hidden"]:
            assert 8<=g["icon"]["width"]<=20.1 and 8<=g["icon"]["height"]<=20.1,g
            assert abs(g["svg"]["width"]-g["icon"]["width"])<.5 and abs(g["svg"]["height"]-g["icon"]["height"])<.5,g
            assert g["icon"]["top"]>=g["cap"]["top"]-.5 and g["icon"]["bottom"]<=g["label"]["top"]+.5,g
    assert page.locator('.sp-pad[data-pad="15"] .sp-face').evaluate("e=>getComputedStyle(e).backgroundImage.includes('rgb(205, 208, 208)')"), "Empty silicone must have white base material"
    assert pad.locator('.sp-label').evaluate('e=>e.scrollWidth<=e.clientWidth'), 'Sample label must remain readable inside the cap'
    page.screenshot(path=str(evidence/f"mixer-docked-{width}.png"))
    rect=pad.bounding_box()
    page.mouse.move(rect["x"]+rect["width"]/2,rect["y"]+rect["height"]/2)
    page.mouse.down()
    assert pad.evaluate("e=>getComputedStyle(e).outlineStyle")=="none"
    page.wait_for_function("""()=>{const e=document.querySelector('.sp-pad[data-pad="0"] .sp-cap');return Math.abs(new DOMMatrixReadOnly(getComputedStyle(e).transform).m42-1.8)<.1}""")
    command=page.evaluate("()=>window.__padActions.filter(a=>a.action==='soundPadTrigger').at(-1)")
    assert command and command["pad"]==0 and command["epoch"]=="1" and command["generation"]=="1",command
    assert command["requestId"].startswith("soundpad-trigger-") and len(command["requestId"])<=64
    assert len(command["requestId"].split("-"))==5,command
    assert pad.get_attribute("aria-pressed")=="false", "Pointer state must not fabricate playback"
    page.screenshot(path=str(evidence/f"mixer-pressed-{width}.png"))
    page.mouse.up()
    assert page.evaluate("()=>window.__padActions.filter(a=>a.action==='soundPadTrigger').length")==1
    page.evaluate("a=>window.__nativeListeners.get('arMixSoundPadAck')(a)",dict(requestId=command["requestId"],ok=True,sequence="21"))
    state.update(revision="7",routed=True,applied="21")
    state["pads"][0].update(active=True,lastTrigger="21")
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pad.get_attribute("aria-pressed")=="true"
    assert "playing" in pad.get_attribute("aria-description")
    assert page.locator(".sp-bank [title], .sp-menu [title]").count()==0
    assert "sp-lit" in pad.get_attribute("class") and pad.get_attribute("data-down")=="false"
    page.wait_for_function("""()=>Number(getComputedStyle(document.querySelector('.sp-pad[data-pad="0"] .sp-emission')).opacity)>.99""")
    assert pad.locator(".sp-cap").evaluate("""e=>{const bg=getComputedStyle(e).backgroundImage;return bg.includes('rgb(0, 225, 188)')&&getComputedStyle(e).overflow==='hidden'}"""), "Active silicone sidewall must carry the same RGB as its face"
    page.screenshot(path=str(evidence/f"mixer-active-{width}.png"))
    # Release never sends STOP. Rapid same-pad hits are separate requests,
    # and a previous ACK/readback cannot clear the newer pending indicator.
    pad.click()
    second=page.evaluate("()=>window.__padActions.filter(a=>a.action==='soundPadTrigger').at(-1)")
    pad.click()
    third=page.evaluate("()=>window.__padActions.filter(a=>a.action==='soundPadTrigger').at(-1)")
    assert len({command["requestId"],second["requestId"],third["requestId"]})==3
    page.evaluate("a=>window.__nativeListeners.get('arMixSoundPadAck')(a)",dict(requestId=second["requestId"],ok=True,sequence="22"))
    state.update(revision="8",applied="22")
    state["pads"][0]["lastTrigger"]="22"
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert "sp-pending" in pad.get_attribute("class")
    page.evaluate("a=>window.__nativeListeners.get('arMixSoundPadAck')(a)",dict(requestId=third["requestId"],ok=True,sequence="23"))
    state.update(revision="9",applied="23")
    state["pads"][0]["lastTrigger"]="23"
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert "sp-pending" not in pad.get_attribute("class")
    assert not page.evaluate("()=>window.__padActions.some(a=>a.action==='soundPadStop'||a.action==='soundPadStopAll')")
    state.update(revision="10",applied="24")
    state["pads"][0]["active"]=False
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pad.get_attribute("aria-pressed")=="false"
    assert "sp-lit" not in pad.get_attribute("class")
    page.wait_for_function("""()=>Math.abs(Number(getComputedStyle(document.querySelector('.sp-pad[data-pad="0"] .sp-emission')).opacity)-.0516)<.005""")
    assert page.locator('.sp-pad[data-pad="15"] .sp-emission').evaluate("e=>Number(getComputedStyle(e).opacity)")==0
    page.screenshot(path=str(evidence/f"mixer-return-idle-{width}.png"))
    last=page.locator('.sp-pad[data-pad="19"]')
    next_page=page.get_by_role("button",name="Next pad page")
    while not last.is_visible():
        assert next_page.is_enabled()
        next_page.click()
    assert page.locator(".sp-pad:visible").count()==10
    assert last.bounding_box()==tenth
    page.screenshot(path=str(evidence/f"mixer-page2-{width}.png"))
    last.click()
    assert page.evaluate("()=>window.__padActions.at(-1)") == dict(action="soundPadLoad",pad=19)
    last.click(button="right")
    page.get_by_role("button",name="Assign hotkey…",exact=True).click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadAssignHotkey",pad=19)
    if width==1366:
        page.evaluate("()=>window.__nativeListeners.get('arMixSoundPadAssignHotkey')(19)")
        target=page.locator("#armixHkTarget")
        assert target.is_visible() and target.inner_text()=="SoundPad · Pad 20"
        page.keyboard.press("Space")
        assert page.locator("[data-hk-save]").is_disabled()
        page.keyboard.press("F12")
        page.locator("[data-hk-save]").click()
        mapping=page.evaluate("()=>window.__hotkeyActions.find(x=>x.operation==='REGISTER').mapping")
        assert (mapping["scope"],mapping["operation"],mapping["pad"],mapping["vk"],mapping["modifiers"])==("APP","TRIGGER_SOUND_PAD",19,123,0)
    page8pad=page.locator('.sp-pad[data-pad="8"]')
    while not page8pad.is_visible():
        page.get_by_role('button',name='Previous pad page').click()
    page8pad.click()
    page8=page.evaluate("()=>window.__padActions.filter(a=>a.action==='soundPadTrigger').at(-1)")
    assert page8["pad"]==8 and page8["generation"]=="9",page8
    prev_page=page.get_by_role("button",name="Previous pad page")
    while not pad.is_visible():
        assert prev_page.is_enabled()
        prev_page.click()
    pad.click(button="right")
    assert page.get_by_role("button",name="Replace sample…",exact=True).is_visible()
    page.get_by_role("button",name="Replace sample…",exact=True).click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadLoad",pad=0)
    pad.click(button="right")
    page.get_by_role("button",name="Rename…",exact=True).click()
    page.get_by_role("textbox",name="Pad name").fill("Custom SFX")
    page.get_by_role("button",name="Apply",exact=True).click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadRename",pad=0,value="Custom SFX")
    pad.click(button="right")
    page.get_by_role("button",name="Change icon…",exact=True).click()
    assert page.locator(".sp-menu [title]").count()==0
    assert page.locator(".sp-icons button").count()==32
    assert page.locator(".sp-icons button[aria-pressed=true]").count()==1
    assert page.locator(".sp-icons button").first.evaluate("e=>getComputedStyle(e).fontFamily.includes('ArSonMix Inter')")
    assert page.locator(".sp-menu").evaluate("e=>getComputedStyle(e).fontFamily.includes('ArSonMix Inter')")
    assert page.locator(".sp-menu").evaluate("e=>{const r=e.getBoundingClientRect();return r.right<=innerWidth&&r.bottom<=innerHeight&&r.left>=0&&r.top>=0}")
    page.screenshot(path=str(evidence/f"mixer-icon-picker-{width}.png"))
    page.get_by_role("button",name="guitar",exact=True).click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadIcon",pad=0,value="guitar")
    pad.click(button="right")
    page.get_by_role("button",name="Change color…",exact=True).click()
    assert page.locator(".sp-menu [title]").count()==0
    assert page.locator(".sp-colors button").count()==32
    assert page.locator(".sp-colors button").evaluate_all("es=>new Set(es.map(e=>e.style.getPropertyValue('--swatch'))).size")==32
    assert page.locator(".sp-menu").evaluate("e=>{const r=e.getBoundingClientRect();return r.right<=innerWidth&&r.bottom<=innerHeight&&r.left>=0&&r.top>=0}")
    page.screenshot(path=str(evidence/f"mixer-color-picker-{width}.png"))
    page.get_by_role("textbox",name="Pad color (hex)").fill("#3478ef")
    page.get_by_role("button",name="Apply",exact=True).click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadColor",pad=0,value="#3478ef")
    state["revision"]="11"
    state["pads"][0].update(label="Custom SFX",icon="guitar",color="#3478ef")
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pad.locator(".sp-label").inner_text()=="Custom SFX"
    assert pad.locator(".sp-icon").get_attribute("data-icon")=="guitar"
    assert pad.evaluate("e=>e.style.getPropertyValue('--rgb')")=="52 120 239"
    page.screenshot(path=str(evidence/f"mixer-custom-{width}.png"))
    pad.click(button="right")
    loop=page.get_by_role("checkbox",name="Loop Play")
    assert loop.get_attribute("aria-checked")=="false"
    loop.click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadLoop",pad=0,value=True)
    assert not pad.locator(".sp-loop-mark").is_visible()
    state["pads"][0]["loop"]=True
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pad.locator(".sp-loop-mark").is_visible()
    assert "Loop Play" in pad.get_attribute("aria-label")
    page.screenshot(path=str(evidence/f"mixer-loop-{width}.png"))
    pad.click(button="right")
    loop=page.get_by_role("checkbox",name="Loop Play")
    assert loop.get_attribute("aria-checked")=="true"
    loop.click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadLoop",pad=0,value=False)
    state["pads"][0]["loop"]=False
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert not pad.locator(".sp-loop-mark").is_visible()
    pad.click(button="right")
    page.get_by_role("button",name="Change color…",exact=True).click()
    page.get_by_role("button",name="Default color",exact=True).click()
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadColor",pad=0,value="")
    close = page.get_by_role("button", name="Close SoundPad", exact=True)
    assert close.evaluate("""b => {
        const r = b.getBoundingClientRect(), row = b.parentNode.getBoundingClientRect();
        const glyph = getComputedStyle(b, '::after');
        return r.width === 24 && r.height === 24 && r.top >= row.top &&
            r.bottom <= row.bottom && glyph.backgroundImage.includes('data:image/svg+xml');
    }""")
    page.keyboard.press("Tab")
    close.focus()
    assert close.evaluate("b => getComputedStyle(b, '::after').backgroundImage.includes('radial-gradient')")
    close.press("Space")
    page.wait_for_function("()=>document.querySelector('.console-body').dataset.soundPadDock==='none'")
    restored=geometry(page)
    assert restored["capacity"]==before["capacity"] and abs(restored["strip"]-before["strip"])<=1,(before,restored)
    assert not errors,errors
    page.close()

def main():
    evidence=ROOT/"soundpad-visual-evidence";evidence.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp,sync_playwright() as p:
        out=Path(tmp)/"native";bundle.stage(out)
        browser=p.chromium.launch()
        for width,height in [(1100,930),(1366,768),(900,700),(1666,896)]:
            exercise(browser,out,evidence,width,height)
        browser.close()
    print("SoundPad assembled GUI: preserved channel/MAIN widths, two full pages of 10 pads and shortcut intent, stereo unity visual parity, material layers, trigger/ACK and empty-load PASS")
if __name__=="__main__": main()
