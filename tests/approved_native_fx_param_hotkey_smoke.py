"""H2: actual assembled /preview/ native-only FX parameter-browser journey.

The JUCE bridge is mocked only to verify GUI intent/ACK/readback and stale
identity. Real hosted VST3 parameter-ID access is validated by MSVC CTest.
No fake audio PCM or vendor UI interception is claimed.
"""
import copy
import importlib.util
from pathlib import Path
import tempfile
from playwright.sync_api import sync_playwright
from native_event_fixture import NATIVE_EVENTS
from approved_native_wire_gain_smoke import snapshot, emit, SOURCE

ROOT=Path(__file__).resolve().parents[1]


def main():
    spec=importlib.util.spec_from_file_location(
        "native_bundle", ROOT/"scripts/build_approved_native_gui.py")
    bundle=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory(prefix="armix-h2-ui-") as tmp, sync_playwright() as p:
        out=Path(tmp)
        bundle.stage(out)
        browser=p.chromium.launch(headless=True)
        page=browser.new_page(viewport={"width":1366,"height":768})
        errors=[]
        page.on("pageerror",lambda e:errors.append(str(e)))
        page.add_init_script(NATIVE_EVENTS + """window.__events=[];
            window.__JUCE__={backend:{
              emitEvent(name,payload){window.__events.push({name,payload});},
              ...window.__nativeListenerMethods
            }};""")
        page.goto((out/"index.html").as_uri())
        page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
        state=snapshot()
        state["graph"]["channels"][0]["inserts"]=[{
            "id":"g5c-real-001","catalogId":"vendor-vst3|class-7",
            "name":"Vendor VST3","bypassed":False,"latencySamples":0}]
        state["graph"]["channels"][0]["fxRackBypassed"]=False
        state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
        emit(page,"arMixConsoleSnapshot",state)
        page.wait_for_selector('#tracks .strip[data-id="1"] .fxslot-row:not(.is-empty)')
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":"11111111-2222-4333-8444-555555555555",
            "entries":[]})
        row=page.locator('#tracks .strip[data-id="1"] .fxslot-row:not(.is-empty)').first

        row.click(button="right")
        menu=page.locator("#armixContext")
        assert menu.is_visible()
        assert menu.get_by_role("menuitem",name="Browse Parameters…").count()==1
        assert menu.get_by_role("menuitem",name="Last Touched Hotkey…").count()==1
        menu.get_by_role("menuitem",name="Browse Parameters…").click()
        page.wait_for_function("""()=>window.__events.some(e=>
            e.name==='arMixFxParameterHotkeyInspect')""")
        request=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixFxParameterHotkeyInspect').at(-1).payload""")
        assert request["channelId"]==SOURCE
        assert request["insertId"]=="g5c-real-001"
        assert request["catalogId"]=="vendor-vst3|class-7"
        assert request["deviceEpoch"]==state["device"]["epoch"]
        assert request["revision"]==state["graph"]["revision"]
        params=[
            {"id":"class:77","name":"Stereo Width","index":4,
             "toggle":False,"steps":2147483647,"value":0.5},
            {"id":"class:8","name":"Stereo Mode","index":0,
             "toggle":True,"steps":2,"value":0.0}]
        emit(page,"arMixFxParameterHotkeyState",{
            **request,"ok":True,"error":"NONE","slot":0,
            "parameters":params,"lastTouchedId":""})
        panel=page.locator("#armixFxParamBrowse")
        assert panel.is_visible()
        assert panel.locator(".armix-param-row").count()==2
        panel.get_by_role("button",name="Assign Toggle hotkey for Stereo Mode").click()
        card=page.locator("#armixHotkeyCard")
        assert card.is_visible()
        assert "Stereo Mode" in card.locator("#armixHkTarget").inner_text()
        # OBS-style plain F12, numpad, ordinary keys and Shift-only chords
        # are captured without a compulsory Ctrl/Alt modifier.
        for key,label in [("F12","F12"),("Numpad1","End"),("a","A"),
                          ("Shift+F5","Shift + F5"),("Space","Space"),("Escape","Esc"),
                          ("Enter","Enter")]:
            page.keyboard.press(key)
            assert card.is_visible()
            assert card.locator("#armixHkChord").inner_text()==label
            assert card.locator("[data-hk-save]").is_enabled()
        # Chromium's Playwright Numpad1 defaults to navigation/NumLock off.
        # Inject the corresponding NumLock-on DOM key representation through
        # Chromium's input protocol to verify the separate VK_NUMPAD1 path.
        cdp=page.context.new_cdp_session(page)
        cdp.send("Input.dispatchKeyEvent",{"type":"keyDown","key":"1",
            "code":"Numpad1","windowsVirtualKeyCode":97,"location":3})
        cdp.send("Input.dispatchKeyEvent",{"type":"keyUp","key":"1",
            "code":"Numpad1","windowsVirtualKeyCode":97,"location":3})
        assert card.locator("#armixHkChord").inner_text()=="Num 1"
        cdp.detach()
        page.keyboard.press("F12")
        card.locator("[data-hk-save]").click()
        reg=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER')
            .at(-1).payload""")
        mapping=reg["mapping"]
        assert mapping["channelId"]==SOURCE and mapping["slot"]==0
        assert mapping["insertId"]=="g5c-real-001"
        assert mapping["catalogId"]=="vendor-vst3|class-7"
        assert mapping["paramId"]=="class:8" and mapping["paramName"]=="Stereo Mode"
        assert mapping["operation"]=="SET_FX_PARAM_TOGGLE"
        assert mapping["vk"]==0x7b and mapping["modifiers"]==0
        # A native ACK alone is not accepted as persistent success.
        assert card.is_visible()
        registered={**mapping,"status":"REGISTERED"}
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[registered],
            "requestId":reg["requestId"],"status":"ACCEPTED"})
        assert card.is_visible()
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[registered]})
        assert card.is_hidden()

        # A restored session may share the global PANIC chord. Show the
        # native precedence without restoring visual hover tooltips.
        shadowed={**registered,"status":"SHADOWED_BY_PANIC"}
        panic={"id":"panic","scope":"APP","sessionId":"","channelId":"",
               "operation":"PANIC_MUTE","vk":mapping["vk"],
               "modifiers":mapping["modifiers"],"status":"REGISTERED"}
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[shadowed,panic]})
        registry=page.locator("#armixHotkeyRegister")
        status=registry.locator(".hk-status").filter(has_text="PANIC priority")
        assert status.count()==1
        assert status.get_attribute("title") is None
        assert "global emergency shortcut" in status.get_attribute("aria-description")
        assert registry.locator("[title]").count()==0
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[registered]})

        # A dropped ACK must not leave global shortcuts disabled or the
        # registry permanently locked. Use Chromium virtual time, no sleeps.
        # Exercise the real cascading menu instead of clicking a hidden
        # command in its inactive Scenes & Shows flyout.
        page.locator("#moreTools > summary").click()
        scenes=page.locator("#moreTools [data-menu-category=scenes]")
        scenes.click()
        assert scenes.get_attribute("aria-expanded")=="true"
        open_register=page.locator("#armixHotkeyRegisterOpen")
        assert open_register.is_visible()
        open_register.click()
        assert registry.is_visible()
        page.clock.install()
        registry.locator(".hk-row").first.get_by_role("button",name="Edit").click()
        page.keyboard.press("F10")
        card.locator("[data-hk-save]").click()
        assert page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyCapture').at(-1).payload.enabled""")==False
        missing=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER').at(-1).payload""")
        assert missing["mapping"]["vk"]==0x79
        # Pending save does not consume keyboard input, and blur dismisses
        # capture without discarding the transaction's confirmation state.
        page.evaluate("""()=>{window.__hkKeySeen=0;document.addEventListener(
            'keydown',()=>window.__hkKeySeen++); }""")
        page.keyboard.press("F9")
        assert page.evaluate("()=>window.__hkKeySeen")==1
        page.evaluate("()=>window.dispatchEvent(new Event('blur'))")
        assert card.is_hidden()
        assert page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyCapture').at(-1).payload.enabled""")==False
        before=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER').length""")
        page.clock.fast_forward(5100)
        assert "Confirmation unavailable" in registry.locator("[data-hk-feedback]").inner_text()
        assert page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER').length""")==before
        assert page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent').at(-1).payload.operation""")=="LIST"
        # Host may have committed despite the lost ACK. Fresh authoritative
        # readback must be visible; no duplicate save or optimistic success.
        committed={**missing["mapping"],"status":"REGISTERED"}
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[committed]})
        assert "F10" in registry.locator(".hk-row").first.inner_text()
        # A late ACK from the previous mutation must not roll back the
        # authoritative list while a new capture is being edited.
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[registered],
            "requestId":reg["requestId"],"status":"ACCEPTED"})
        assert "F10" in registry.locator(".hk-row").first.inner_text()
        registry.locator(".hk-row").first.get_by_role("button",name="Edit").click()
        assert card.is_visible()
        # Native focus revocation dismisses capture even if the WebView
        # did not receive a blur. A new session projection also revokes it.
        emit(page,"arMixHotkeyCaptureRevoked",None)
        assert card.is_hidden()
        registry.locator(".hk-row").first.get_by_role("button",name="Edit").click()
        assert card.is_visible()
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1","sessionId":"another-session","entries":[]})
        assert card.is_hidden()
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[committed]})
        # A pending edit belongs to the session that authored it.
        # An unsolicited new session must release the transaction immediately;
        # its delayed ACK cannot replace the new authoritative projection.
        registry.locator(".hk-row").first.get_by_role("button",name="Edit").click()
        page.keyboard.press("F11")
        card.locator("[data-hk-save]").click()
        old_pending=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER').at(-1).payload""")
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1","sessionId":"another-session","entries":[]})
        assert card.is_hidden()
        assert "Mixer session changed" in registry.locator("[data-hk-feedback]").inner_text()
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[committed],
            "requestId":old_pending["requestId"],"status":"ACCEPTED"})
        assert registry.locator(".hk-row").count()==0
        # The next session can immediately edit a newly projected shortcut.
        current={**committed,"id":"new-session-hotkey","sessionId":"another-session"}
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1","sessionId":"another-session","entries":[current]})
        registry.locator(".hk-row").first.get_by_role("button",name="Edit").click()
        assert card.is_visible()
        emit(page,"arMixHotkeyCaptureRevoked",None)
        assert card.is_hidden()
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":[committed]})
        # Independent native projection paints active sharing; unmatched
        # requests and individual editor ACKs must not fabricate groups.
        shared=[{**committed,"id":"fx-power-"+str(i),"status":"REGISTERED",
                 "operation":"SET_FX_SLOT_BYPASS","slot":i,
                 "insertId":"instance-"+str(i)} for i in range(2)]
        emit(page,"arMixHotkeyRegistry",{
            "schema":"arsonmix.hotkey-registry.v1",
            "sessionId":mapping["sessionId"],"entries":shared})
        assert registry.locator(".hk-status").all_text_contents()==["GROUP · 2","GROUP · 2"]
        emit(page,"arMixHotkeyFxGroupAck",{"ok":False,"targetCount":2})
        assert "Shared FX shortcut not applied" in registry.locator("[data-hk-feedback]").inner_text()
        registry.locator("[data-hk-register-close]").click()

        # Last Touched is NEVER fabricated: without a vendor gesture the
        # browser offers a genuine parameter browse fallback.
        row.click(button="right")
        menu.get_by_role("menuitem",name="Last Touched Hotkey…").click()
        request2=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixFxParameterHotkeyInspect').at(-1).payload""")
        emit(page,"arMixFxParameterHotkeyState",{
            **request2,"ok":True,"error":"NONE","slot":0,
            "parameters":params,"lastTouchedId":""})
        assert "No vendor gesture yet" in panel.inner_text()
        assert panel.locator(".armix-param-row").count()==2
        panel.locator("[data-fxparam-close]").click()
        row.click(button="right")
        menu.get_by_role("menuitem",name="Last Touched Hotkey…").click()
        request3=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixFxParameterHotkeyInspect').at(-1).payload""")
        emit(page,"arMixFxParameterHotkeyState",{
            **request3,"ok":True,"error":"NONE","slot":0,
            "parameters":params,"lastTouchedId":"class:77"})
        assert panel.locator(".armix-param-row").count()==1
        assert "Stereo Width" in panel.locator(".armix-param-row").inner_text()
        # Native parameter-ID mismatches/replaced VST instances cannot
        # rebind from the old row to a different plugin.
        replaced=copy.deepcopy(state)
        replaced["graph"]["revision"]="3"
        replaced["graph"]["channels"][0]["inserts"][0]["id"]="g5c-replaced"
        replaced["mixerSession"]["routeRevision"]="3"
        replaced["mixerSession"]["channels"]=copy.deepcopy(replaced["graph"]["channels"])
        emit(page,"arMixConsoleSnapshot",replaced)
        before=page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER').length""")
        panel.get_by_role("button",name="Assign + hotkey for Stereo Width").click()
        assert panel.is_hidden()
        assert page.evaluate("""()=>window.__events.filter(e=>
            e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER').length""")==before
        # Drive the real approved WebView controls: two power menus, same
        # captured chord, independent Save/ACK and authoritative readback.
        # The separate C++ test covers the device-independent journal.
        two=copy.deepcopy(replaced)
        two["graph"]["revision"]="4"
        two["graph"]["channels"][0]["inserts"].append({
            "id":"second-shared-fx","catalogId":"vendor-vst3|class-8",
            "name":"Second FX","bypassed":True,"latencySamples":0})
        two["mixerSession"]["routeRevision"]="4"
        two["mixerSession"]["channels"]=copy.deepcopy(two["graph"]["channels"])
        emit(page,"arMixConsoleSnapshot",two)
        shared_state={"schema":"arsonmix.hotkey-registry.v1",
                      "sessionId":mapping["sessionId"],"entries":[]}
        emit(page,"arMixHotkeyRegistry",shared_state)
        buttons=page.locator('#tracks .strip[data-id="1"] .fxslot-row:not(.is-empty) [data-action="slotPower"]')
        buttons.nth(1).wait_for()
        for slot, token in enumerate(("g5c-replaced","second-shared-fx")):
            buttons.nth(slot).click(button="right")
            menu.locator('[data-menu="hotkey-add"]').click()
            page.keyboard.press("Shift+F7")
            card.locator("[data-hk-save]").click()
            result=page.evaluate("""()=>window.__events.filter(e=>
                e.name==='arMixHotkeyIntent'&&e.payload.operation==='REGISTER').at(-1).payload""")
            saved=result["mapping"]
            assert (saved["channelId"],saved["slot"],saved["insertId"])==(SOURCE,slot,token)
            assert saved["operation"]=="SET_FX_SLOT_BYPASS" and (saved["vk"],saved["modifiers"])==(0x76,4)
            shared_state["entries"].append({**saved,"status":"REGISTERED"})
            emit(page,"arMixHotkeyRegistry",{**shared_state,"requestId":result["requestId"],"status":"ACCEPTED"})
            assert card.is_visible(), "ACK alone must not complete Save"
            emit(page,"arMixHotkeyRegistry",shared_state)
            assert card.is_hidden(), "exact independent readback must complete Save"
        assert not errors,errors
        browser.close()
    print("H2 compiled native VST3 ParamID Browse/Last Touched/ACK identity: PASS")


if __name__=="__main__":
    main()
