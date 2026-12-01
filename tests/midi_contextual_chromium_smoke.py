# SPDX-License-Identifier: AGPL-3.0-only
"""Actual approved assembled mixer: object-first MIDI Learn native bridge contract.
Only the MIDI host and native audio snapshot are emulated; no PCM claim."""
import importlib.util
import copy
import tempfile
import shutil
from pathlib import Path
from playwright.sync_api import sync_playwright, expect
from native_event_fixture import NATIVE_EVENTS
from approved_native_wire_gain_smoke import snapshot, emit, SOURCE

ROOT=Path(__file__).resolve().parents[1]
def main():
    spec=importlib.util.spec_from_file_location("native_bundle", ROOT/"scripts/build_approved_native_gui.py")
    bundle=importlib.util.module_from_spec(spec);spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory(prefix="armix-midi-ui-") as tmp, sync_playwright() as p:
        out=Path(tmp)/"bundle";bundle.stage(out)
        exe=shutil.which("google-chrome") or shutil.which("chromium") or shutil.which("google-chrome-stable")
        opts={"headless":True}
        if exe:opts["executable_path"]=exe
        browser=p.chromium.launch(**opts)
        page=browser.new_page(viewport={"width":1366,"height":768})
        errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
        page.add_init_script(NATIVE_EVENTS+"""window.__events=[];
          window.__JUCE__={backend:{emitEvent(name,payload){window.__events.push({name,payload});},...window.__nativeListenerMethods}};""")
        page.goto((out/"index.html").as_uri())
        page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
        state=snapshot()
        state["graph"]["capabilities"]["supportedOps"]+=["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]
        state["graph"]["channels"][0]["fxRackBypassed"]=False
        state["globalFxBypassed"]=False
        state["graph"]["channels"][0]["inserts"]=[{"id":"g5c-42","catalogId":"vendor-vst3|class-7","name":"Test FX","bypassed":False,"latencySamples":0}]
        state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
        emit(page,"arMixConsoleSnapshot",state)
        emit(page,"arMixHotkeyRegistry",{"schema":"arsonmix.hotkey-registry.v1","sessionId":"11111111-2222-4333-8444-555555555555","entries":[]})
        strip=page.locator('#tracks .strip[data-id="1"]')
        fader=strip.locator(".fader")
        fader_surface=strip.locator(".fader-box")
        pan=strip.locator(".center-pan")
        pan_surface=strip.locator(".pan-control")
        mute=strip.locator('[data-action="mute"]')
        solo=strip.locator('[data-action="solo"]')
        rack_power=strip.locator('[data-action="fxOn"]')
        slot_power=strip.locator('.fxslot-row[data-slot="0"] [data-action="slotPower"]')
        menu=page.locator("#armixContext")
        card=page.locator("#armixMidiLearn")
        # No capability advertisement: do not expose non-working mapping.
        fader_surface.click(button="right");expect(card).to_be_hidden()
        assert menu.get_by_role("menuitem",name="MIDI Learn…").count()==0
        projection={"schema":"arsonmix.midi-projection.v1","sequence":"1","revision":"0","context":"1","session":"1","phase":"idle","target":"","message":"","devices":[{"id":"1","label":"Test MIDI","connected":True,"enabled":True}],"targets":[{"id":str(i+11),"channelId":SOURCE,"operation":op,"label":"CH03 · "+op[4:].title(),"admitted":True} for i,op in enumerate(["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO","SET_FX_RACK_BYPASS"])],"mappings":[]}
        projection["targets"].append({"id":"16","channelId":state["graph"]["mainChannelId"],"operation":"SET_GLOBAL_FX_BYPASS","label":"Global FX Power","admitted":True})
        projection["targets"].append({"id":"17","channelId":SOURCE,"operation":"SET_FX_SLOT_BYPASS","insertId":"g5c-42","label":"CH03 · Test FX · Power","admitted":True})
        def publish(**patch):
            projection.update(patch);projection["sequence"]=str(int(projection["sequence"])+1);emit(page,"arMixMidiProjection",projection)
        def last(action):
            page.wait_for_function("(action)=>window.__events.some(e=>e.name==='arMixMidiIntent'&&e.payload.action===action)",arg=action)
            return page.evaluate("(action)=>window.__events.filter(e=>e.name==='arMixMidiIntent'&&e.payload.action===action).at(-1).payload",action)
        def accept(req,**patch):
            publish(**patch);emit(page,"arMixMidiAck",{"requestId":req["requestId"],"ok":True})
        publish()
        initial=fader.input_value()
        initial_pan=pan.input_value()
        for obj,tid in [(fader_surface,"11"),(pan_surface,"12"),(mute,"13"),(solo,"14"),(rack_power,"15"),(page.locator("#globalFxToggle"),"16"),(slot_power,"17")]:
            obj.click(button="right")
            expect(menu.get_by_role("menuitem",name="MIDI Learn…")).to_be_visible()
            if tid in ("11","12"):
                assert menu.get_attribute("data-kind")=="midi"
                width=menu.bounding_box()["width"]
                assert 65<=width<=140, f"Single-action MIDI menu width: {width}"
            if tid in ("13","14","15","17"):
                expect(menu.get_by_role("menuitem",name="Assign Hotkey…")).to_be_visible()
                assert menu.get_attribute("data-kind")=="hotkey"
                assert 85<=menu.bounding_box()["width"]<=260
                expect(menu.locator('[role="separator"]')).to_have_count(1)
            menu.get_by_role("menuitem",name="MIDI Learn…").click()
            req=last("learn");assert req["payload"]["target"]==tid
            accept(req,phase="armed",target=tid,message="")
            expect(card).to_be_visible()
            expect(card.get_by_text("Move a fader, knob or button",exact=False)).to_be_visible()
            assert fader.input_value()==initial and pan.input_value()==initial_pan
            assert not page.evaluate("()=>window.__events.some(e=>e.name==='arMixConsoleIntent')")
            mapping={"id":tid,"device":"1","target":tid,"hardware":"CC "+tid,"label":"CH03","mode":"Pickup" if tid in ("11","12") else "Toggle","status":"Active"}
            publish(phase="idle",target="",revision=str(int(projection["revision"])+1),mappings=[*projection["mappings"],mapping],message="Mapping saved")
            expect(card).to_be_hidden()
            expect(page.locator("#armixMidiManagerHost")).to_have_count(0)
        # The exact owner token, not the visible slot, determines mapping.
        replaced=copy.deepcopy(state)
        replaced["graph"]["revision"]="3"
        replaced["graph"]["channels"][0]["inserts"][0]["id"]="g5c-43"
        replaced["mixerSession"]["routeRevision"]="3"
        replaced["mixerSession"]["channels"]=copy.deepcopy(replaced["graph"]["channels"])
        emit(page,"arMixConsoleSnapshot",replaced)
        slot_power.click(button="right")
        assert menu.get_by_role("menuitem",name="Relearn MIDI…").count()==0
        assert menu.get_by_role("menuitem",name="MIDI Learn…").count()==0
        fader_surface.click(button="right")
        expect(menu.get_by_role("menuitem",name="Relearn MIDI…")).to_be_visible()
        expect(menu.get_by_role("menuitem",name="Edit MIDI Mapping…")).to_be_visible()
        expect(menu.get_by_role("menuitem",name="Remove MIDI Mapping")).to_be_visible()
        menu.get_by_role("menuitem",name="Relearn MIDI…").click()
        req=last("relearn");assert req["payload"]["mapping"]=="11"
        accept(req,phase="armed",target="11",message="")
        page.keyboard.press("Escape")
        req=last("cancel");accept(req,phase="idle",target="")
        expect(card).to_be_hidden()
        # Global learn intercepts before ordinary gesture path. No modal manager.
        page.locator("#armixMidiLearnMode").evaluate("(el)=>el.click()")
        expect(strip.locator(".fader-box")).to_have_class(__import__("re").compile("am-midi-eligible"))
        # Remove the pan assignment in the simulated native projection only.
        publish(mappings=[m for m in projection["mappings"] if m["target"]!="12"])
        pan_surface.click()
        req=last("learn");assert req["payload"]["target"]=="12"
        accept(req,phase="armed",target="12")
        page.keyboard.press("Escape");req=last("cancel");accept(req,phase="idle",target="")
        expect(card).to_be_hidden()
        assert pan.input_value()==initial_pan
        assert not page.evaluate("()=>window.__events.some(e=>e.name==='arMixConsoleIntent')")
        # A first-time controller enables inline then resumes the exact target.
        publish(devices=[{"id":"1","label":"Test MIDI","connected":True,"enabled":False}],mappings=[])
        fader_surface.click(button="right");menu.get_by_role("menuitem",name="MIDI Learn…").click()
        expect(card.get_by_role("button",name="Enable controller")).to_be_visible()
        card.get_by_role("button",name="Enable controller").click()
        req=last("enable");accept(req,devices=[{"id":"1","label":"Test MIDI","connected":True,"enabled":True}])
        req=last("learn");assert req["payload"]["target"]=="11"
        accept(req,phase="armed",target="11")
        # Close quick Learn, then exercise actual manager with two devices.
        page.keyboard.press("Escape");req=last("cancel");accept(req,phase="idle",target="")
        expect(card).to_be_hidden()
        publish(feedback={"outputs":[{"id":"9","label":"Controller OUT"}],"input":"0","output":"0","channel":-1,"protocol":"leds","ready":False,"active":False,"message":""},profileNames=[],profileBusy=False,showBrowse=True,focusFx=True,focusedFxLabel="",followSelection=False,followToken="1",surfaceChannels=[{"id":SOURCE,"label":"CH03"}],selectedChannel="0",bankEnabled=False,bankCount=1,bankPage=0,devices=[{"id":"1","label":"Controller A","connected":True,"enabled":True},{"id":"2","label":"Controller B","connected":True,"enabled":True}],
                mappings=[{"id":"51","device":"1","target":"11","hardware":"CC 7","label":"CH03 Fader","mode":"Pickup","status":"Active"},
                          {"id":"52","device":"2","target":"13","hardware":"Note 48","label":"CH03 Mute","mode":"Toggle","status":"Active"}])
        # Test the real application-menu path, not a programmatic hidden click.
        more=page.locator("#moreTools")
        more.locator("summary").click()
        more.get_by_role("button",name="Settings",exact=True).click()
        expect(page.locator("#armixMidiMenuCaption")).to_be_visible()
        expect(page.locator("#armixMidiManagerOpen")).to_be_visible()
        page.locator("#armixMidiManagerOpen").click()
        assert not more.evaluate("(el)=>el.open")
        manager=page.locator("#armixMidiManagerHost")
        expect(manager).to_be_visible()
        # Modeless workspace: header drag, whole-window containment, remount persistence.
        head=manager.locator(".am-midi-head")
        expect(head).to_have_css("height","34px")
        assert "repeating-linear-gradient" in manager.locator(".am-midi-panel").evaluate("(el)=>getComputedStyle(el).backgroundImage")
        assert "119, 126, 131" in manager.get_by_role("button",name="Learn",exact=True).evaluate("(el)=>getComputedStyle(el).backgroundImage") or manager.get_by_role("button",name="Learn",exact=True).is_disabled()
        expect(manager.get_by_label("Selected channel layer")).to_be_visible()
        expect(manager.get_by_role("button",name="Follow mixer selection")).to_be_visible()
        expect(manager.get_by_role("button",name="Refresh saved Shows")).to_be_visible()
        manager.get_by_label("Selected channel layer").select_option(SOURCE)
        req=last("selectChannel");assert req["payload"]=={"channel":SOURCE}
        accept(req,selectedChannel=SOURCE,context="2")
        manager.get_by_label("Selected channel layer").select_option("0")
        page.wait_for_function("()=>window.__events.filter(e=>e.name==='arMixMidiIntent'&&e.payload.action==='selectChannel').length===2")
        req=last("selectChannel");assert req["payload"]=={"channel":"0"}
        accept(req,selectedChannel="0",context="3")
        before=manager.bounding_box()
        grip=head.bounding_box()
        page.mouse.move(grip["x"]+45,grip["y"]+12)
        page.mouse.down();page.mouse.move(110,75,steps=12);page.mouse.up()
        moved=manager.bounding_box()
        assert abs(moved["x"]-before["x"])>100,moved
        assert moved["x"]>=0 and moved["y"]>=0,moved
        manager.get_by_role("button",name="Close MIDI manager").click()
        page.locator("#armixMidiDirect").click()
        expect(manager).to_be_visible()
        reopened=manager.bounding_box()
        assert abs(reopened["x"]-moved["x"])<=2 and abs(reopened["y"]-moved["y"])<=2,(moved,reopened)
        output=ROOT/"midi-visual-evidence";output.mkdir(exist_ok=True)
        # The shared close component and centered Lucide navigation are actual paint, not glyph text.
        assert manager.locator(".am-midi-close").evaluate("(el)=>el.classList.contains('armix-floating-close')&&getComputedStyle(el).width==='24px'")
        arrows=manager.locator(".am-midi-bank-nav button[aria-label$='bank'] svg")
        expect(arrows).to_have_count(2)
        for arrow in arrows.all():
            assert arrow.evaluate("(el)=>{const a=el.getBoundingClientRect(),b=el.parentElement.getBoundingClientRect();return Math.abs(a.y+a.height/2-b.y-b.height/2)<1.1}")
        assert manager.get_by_label("MIDI device").evaluate("(el)=>['50%','center'].includes(getComputedStyle(el).backgroundPositionY)")
        page.screenshot(path=str(output/"approved-midi-manager-1366.png"))
        page.set_viewport_size({"width":800,"height":540})
        page.wait_for_function("""()=>{const r=document.querySelector('#armixMidiManagerHost').getBoundingClientRect();return r.left>=0&&r.top>=0&&r.right<=innerWidth&&r.bottom<=innerHeight}""")
        cdp=page.context.new_cdp_session(page)
        cdp.send("Emulation.setDeviceMetricsOverride", {"width":800,"height":540,"deviceScaleFactor":1.5,"mobile":False})
        page.wait_for_function("()=>devicePixelRatio===1.5")
        page.screenshot(path=str(output/"approved-midi-manager-800-1.5.png"))
        cdp.send("Emulation.clearDeviceMetricsOverride")
        cdp.detach()
        page.set_viewport_size({"width":1366,"height":768})
        # Move away from the first strip and prove the underlying contextual
        # mixer interaction still works without closing the manager.
        grip=head.bounding_box()
        page.mouse.move(grip["x"]+45,grip["y"]+12)
        page.mouse.down();page.mouse.move(1330,100,steps=12);page.mouse.up()
        fader_surface.click(button="right")
        expect(menu.get_by_role("menuitem",name="Relearn MIDI…")).to_be_visible()
        expect(manager).to_be_visible()
        page.keyboard.press("Escape")
        rows=manager.locator("tbody tr")
        expect(rows).to_have_count(2)
        manager.get_by_label("MIDI device").select_option("2")
        expect(rows).to_have_count(2)
        manager.get_by_label("Find mapping").fill("Controller A")
        expect(rows).to_have_count(1)
        manager.get_by_label("Find mapping").fill("")
        manager.get_by_label("Mixer target").select_option("12")
        manager.get_by_role("button",name="Learn",exact=True).click()
        req=last("learn");assert req["payload"]=={"target":"12","device":"2"}
        accept(req,phase="armed",target="12")
        manager.get_by_role("button",name="Cancel",exact=True).click()
        req=last("cancel");accept(req,phase="idle",target="")
        manager.get_by_label("Encoder mode").select_option("2")
        manager.get_by_role("button",name="Learn",exact=True).click()
        req=last("learn");assert req["payload"]=={"target":"12","device":"2","mode":2},req
        accept(req,phase="armed",target="12")
        manager.get_by_role("button",name="Cancel",exact=True).click()
        req=last("cancel");accept(req,phase="idle",target="")
        publish(devices=[{"id":"1","label":"Controller A","connected":True,"enabled":True},{"id":"2","label":"Controller B","connected":False,"enabled":False}])
        expect(rows).to_have_count(2)
        expect(manager.get_by_role("button",name="Learn",exact=True)).to_be_disabled()
        rows.last.click();expect(manager.get_by_role("button",name="Remove",exact=True)).to_be_enabled()
        manager.get_by_role("button",name="Close MIDI manager").click()
        direct=page.locator("#armixMidiDirect")
        expect(direct).to_be_visible()
        expect(direct).to_have_attribute("data-ready","true")
        # MIDI is a normal console toolbar key, not a bespoke status badge.
        parity=direct.evaluate("""e=>{const other=[...document.querySelectorAll('.command-bar button.tool')].find(b=>b.textContent.trim()==='SoundPad');
          const a=getComputedStyle(e),b=getComputedStyle(other);
          const keys=['height','minHeight','borderRadius','borderWidth','fontSize','fontWeight','fontFamily','backgroundImage','boxShadow'];
          return keys.filter(k=>a[k]!==b[k]).map(k=>[k,a[k],b[k]]);
        }""")
        assert not parity,parity
        direct.click();expect(manager).to_be_visible()
        expect(direct).to_have_attribute("aria-expanded","true")
        manager.get_by_role("button",name="Close MIDI manager").click()
        expect(direct).to_have_attribute("aria-expanded","false")
        output=ROOT/"midi-visual-evidence";output.mkdir(exist_ok=True)
        page.screenshot(path=str(output/"approved-mixer-contextual-learn.png"))
        # Exercise the actual embedded desktop renderer with a simulated native
        # relay, including one request owner, stale tokens, actual shared close.
        publish(desktopManager=True)
        direct.click()
        expect(manager).to_have_count(0)
        assert page.evaluate("()=>window.__events.some(e=>e.name==='arMixMidiWindowOpen')")
        desktop=browser.new_page(viewport={"width":608,"height":540},device_scale_factor=1.5)
        desktop.on("pageerror",lambda e:errors.append(str(e)))
        desktop.add_init_script(NATIVE_EVENTS+"""window.__events=[];
          window.__JUCE__={backend:{emitEvent(name,payload){window.__events.push({name,payload});},...window.__nativeListenerMethods}};""")
        desktop.goto((out/"assets/midi-window.html").as_uri())
        desktop.wait_for_function("()=>window.__events.some(e=>e.name==='arMixMidiWindowReady')")
        emit(page,"arMixMidiWindowVisibility",{"visible":True})
        expect(direct).to_have_attribute("aria-expanded","true")
        def relay_state():
            state=page.evaluate("()=>window.__events.filter(e=>e.name==='arMixMidiWindowState').at(-1).payload")
            emit(desktop,"arMixMidiWindowState",state)
        relay_state()
        panel=desktop.locator(".am-midi-panel")
        expect(panel).to_be_visible()
        expect(panel.locator(".am-midi-close")).to_have_css("width","24px")
        assert panel.evaluate("(el)=>el.scrollWidth<=el.clientWidth+1")
        desktop.get_by_label("MIDI device").select_option("1")
        desktop.get_by_label("Mixer target").select_option("12")
        desktop.get_by_role("button",name="Learn",exact=True).click()
        desktop.wait_for_function("()=>window.__events.some(e=>e.name==='arMixMidiWindowIntent')")
        cmd=desktop.evaluate("()=>window.__events.filter(e=>e.name==='arMixMidiWindowIntent').at(-1).payload")
        before_count=page.evaluate("()=>window.__events.filter(e=>e.name==='arMixMidiIntent'&&e.payload.action==='learn').length")
        emit(page,"arMixMidiWindowIntent",cmd)
        page.wait_for_function("(n)=>window.__events.filter(e=>e.name==='arMixMidiIntent'&&e.payload.action==='learn').length===n+1",arg=before_count)
        req=last("learn")
        accept(req,phase="armed",target="12")
        relay_state()
        page.wait_for_function("(id)=>window.__events.some(e=>e.name==='arMixMidiWindowResult'&&e.payload.requestId===id)",arg=cmd["requestId"])
        result=page.evaluate("()=>window.__events.filter(e=>e.name==='arMixMidiWindowResult').at(-1).payload")
        emit(desktop,"arMixMidiWindowResult",result)
        expect(desktop.get_by_role("button",name="Cancel",exact=True)).to_be_enabled()
        desktop.get_by_role("button",name="Cancel",exact=True).click()
        desktop.wait_for_function("()=>window.__events.filter(e=>e.name==='arMixMidiWindowIntent').length===2")
        cmd=desktop.evaluate("()=>window.__events.filter(e=>e.name==='arMixMidiWindowIntent').at(-1).payload")
        cancel_count=page.evaluate("()=>window.__events.filter(e=>e.name==='arMixMidiIntent'&&e.payload.action==='cancel').length")
        emit(page,"arMixMidiWindowIntent",cmd)
        page.wait_for_function("(n)=>window.__events.filter(e=>e.name==='arMixMidiIntent'&&e.payload.action==='cancel').length===n+1",arg=cancel_count)
        accept(last("cancel"),phase="idle",target="")
        relay_state()
        page.wait_for_function("(id)=>window.__events.some(e=>e.name==='arMixMidiWindowResult'&&e.payload.requestId===id)",arg=cmd["requestId"])
        emit(desktop,"arMixMidiWindowResult",page.evaluate("()=>window.__events.filter(e=>e.name==='arMixMidiWindowResult').at(-1).payload"))
        expect(desktop.get_by_role("button",name="Learn",exact=True)).to_be_enabled()
        desktop.screenshot(path=str(output/"approved-midi-desktop-renderer-608-1.5.png"))
        desktop.get_by_role("button",name="Close MIDI manager").click()
        desktop.wait_for_function("()=>window.__events.some(e=>e.name==='arMixMidiWindowHide')")
        emit(page,"arMixMidiWindowVisibility",{"visible":False})
        expect(direct).to_have_attribute("aria-expanded","false")
        assert not errors,errors
        browser.close()
    print("Approved mixer object-first MIDI Learn Chromium contract PASS")
if __name__=="__main__":main()
