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
    page.add_init_script(NATIVE_EVENTS+"""window.__padActions=[];
      window.__JUCE__={backend:{emitEvent(name,payload){
        if(name==='arMixAction'&&String(payload.action).startsWith('soundPad'))window.__padActions.push(payload);
      },...window.__nativeListenerMethods}};""")
    page.goto((out/"index.html").as_uri())
    page.wait_for_function("()=>window.__nativeListeners.has('arMixSoundPadState')")
    page.locator("#tracks .strip").first.wait_for(state="visible")
    page.evaluate("document.fonts.ready")
    before=geometry(page)
    page.screenshot(path=str(evidence/f"mixer-before-{width}.png"))
    toggle=page.get_by_role("button",name="SoundPad",exact=True)
    toggle.click()
    page.wait_for_function("()=>document.querySelector('.console-body').dataset.soundPadDock==='docked'")
    after=geometry(page)
    assert after["capacity"]==before["capacity"]-1,(width,before,after)
    assert abs(after["strip"]-before["strip"])<=1,(width,before,after)
    assert abs(after["main"]-before["main"])<=1,(width,before,after)
    assert after["bank"]==before["bank"][:after["capacity"]],(width,before,after)
    assert after["pages"]>=before["pages"],(width,before,after)
    assert page.locator(".sp-pad").count()==16
    # The actual rubber surface has all layers and real gradient diffusion.
    state=dict(epoch="1",revision="1",applied="20",routed=False,detached=False,error="",fader=dict(channel="22",deviceEpoch="9",graphRevision="31",db=0),
       pads=[dict(id=i,label=["Applause","Laugh","Air Horn","Bell"][i%4] if i<12 else f"Pad {i+1}",
          icon=["clap","laugh","horn","bell"][i%4] if i<12 else "wave",gain=.25,
          loaded=i<12,ready=i<12,loading=False,active=False,generation=str(i+1) if i<12 else "0",lastTrigger="0")
          for i in range(16)])
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    fader=page.locator(".sp-fader-input")
    assert fader.is_enabled()
    assert page.locator(".sp-bank .pan-section,.sp-bank .switch-section").count()==0
    fader.evaluate("e=>{e.value='54';e.dispatchEvent(new Event('input'));e.dispatchEvent(new Event('change'));}")
    assert page.evaluate("()=>window.__padActions.at(-1)")==dict(action="soundPadFader",channel="22",deviceEpoch="9",graphRevision="31",db=-12)
    state["fader"]["db"]=-12;state["revision"]="2"
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.locator(".sp-level-value").inner_text()=="-12.0 dB"
    # Exact native ID is deliberately not the visible mixer ordinal.
    page.evaluate("""()=>{window.ArSonSoundPadChannelIdentity=id=>id==='22'?{number:'CH 03',name:'Sound FX',color:'#ac682c'}:null;
        window.dispatchEvent(new Event('arMixSoundPadIdentityChanged'));}""")
    assert page.locator(".sp-channel-number").inner_text()=="CH 03"
    assert page.locator(".sp-channel-name").inner_text()=="Sound FX"
    assert page.locator(".sp-footer").inner_text().startswith("Sound FX")
    assert page.locator(".sp-meter-fill").count()==2
    assert page.locator(".sp-meter-fill.left").evaluate("e=>e.style.getPropertyValue('--lit')")=="0.00%"
    state["fader"].update(meterValid=True,peakL=.5,peakR=.25)
    state["revision"]="3"
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert float(page.locator(".sp-meter-fill.left").evaluate("e=>e.style.getPropertyValue('--lit')").rstrip("%"))>float(page.locator(".sp-meter-fill.right").evaluate("e=>e.style.getPropertyValue('--lit')").rstrip("%"))
    state["fader"].update(meterValid=False)
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert page.locator(".sp-meter-fill.left").evaluate("e=>e.style.getPropertyValue('--lit')")=="0.00%"
    assert page.locator(".sp-metal-panel").bounding_box()["y"] < page.locator(".sp-volume").bounding_box()["y"]
    cap=page.locator(".sp-fader-input").evaluate("e=>getComputedStyle(e).getPropertyValue('--sp-cap-h').trim()")
    assert cap in ("54px","50px","48px"),cap
    pad=page.locator('.sp-pad[data-pad="0"]')
    pad.scroll_into_view_if_needed()
    page.wait_for_function("""()=>{const e=document.querySelector('.sp-pad[data-pad="0"] .sp-emission');return e&&Math.abs(Number(getComputedStyle(e).opacity)-.86)<.01}""")
    material=pad.evaluate("""e=>{const c=e.querySelector('.sp-cap'),f=e.querySelector('.sp-face'),l=e.querySelector('.sp-emission');
      return {aspect:e.offsetWidth/e.offsetHeight,gradient:getComputedStyle(l).backgroundImage,
        capShadow:getComputedStyle(c).boxShadow,faceShadow:getComputedStyle(f).boxShadow,
        glaze:!!e.querySelector('.sp-glaze'),grain:!!e.querySelector('.sp-grain')};}""")
    assert .97<=material["aspect"]<=1.03 and material["glaze"] and material["grain"],material
    assert material["gradient"].count("radial-gradient")==2 and "linear-gradient" in material["gradient"],material
    assert material["capShadow"]!="none" and material["faceShadow"]!="none",material
    assert pad.locator('.sp-label').evaluate('e=>e.scrollWidth<=e.clientWidth'), 'Sample label must remain readable inside the cap'
    page.screenshot(path=str(evidence/f"mixer-docked-{width}.png"))
    rect=pad.bounding_box()
    page.mouse.move(rect["x"]+rect["width"]/2,rect["y"]+rect["height"]/2)
    page.mouse.down()
    page.wait_for_function("""()=>{const e=document.querySelector('.sp-pad[data-pad="0"] .sp-cap');return Math.abs(new DOMMatrixReadOnly(getComputedStyle(e).transform).m42-1.8)<.1}""")
    command=page.evaluate("()=>window.__padActions.filter(a=>a.action==='soundPadTrigger').at(-1)")
    assert command and command["pad"]==0 and command["epoch"]=="1" and command["generation"]=="1",command
    assert command["requestId"].startswith("soundpad-trigger-") and len(command["requestId"])<=64
    assert len(command["requestId"].split("-"))==5,command
    assert pad.get_attribute("aria-pressed")=="false", "Pointer state must not fabricate playback"
    page.screenshot(path=str(evidence/f"mixer-pressed-{width}.png"))
    page.mouse.up()
    page.evaluate("a=>window.__nativeListeners.get('arMixSoundPadAck')(a)",dict(requestId=command["requestId"],ok=True,sequence="21"))
    state.update(revision="3",routed=True,applied="21")
    state["pads"][0].update(active=True,lastTrigger="21")
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pad.get_attribute("aria-pressed")=="true"
    state.update(revision="4",applied="22")
    state["pads"][0]["active"]=False
    page.evaluate("s=>window.__nativeListeners.get('arMixSoundPadState')(s)",state)
    assert pad.get_attribute("aria-pressed")=="false"
    last=page.locator('.sp-pad[data-pad="15"]')
    next_page=page.get_by_role("button",name="Next pad page")
    while not last.is_visible():
        assert next_page.is_enabled()
        next_page.click()
    last.click()
    assert page.evaluate("()=>window.__padActions.at(-1)") == dict(action="soundPadLoad",pad=15)
    prev_page=page.get_by_role("button",name="Previous pad page")
    while not pad.is_visible():
        assert prev_page.is_enabled()
        prev_page.click()
    pad.click(button="right")
    assert page.get_by_role("button",name="Rename…",exact=True).is_visible()
    page.keyboard.press("Escape")
    page.locator('.sp-header [data-op="close"]').click()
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
        for width,height in [(1100,930),(1366,768),(900,700)]:
            exercise(browser,out,evidence,width,height)
        browser.close()
    print("SoundPad assembled GUI: preserved channel/MAIN widths, 16 square pads, material layers, trigger/ACK and empty-load PASS")
if __name__=="__main__": main()
