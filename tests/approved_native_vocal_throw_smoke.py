"""Approved mixer boundary for Afterglow: v1 opens a native FX editor, not DOM.

WebView transport is emulated; this test does not claim Win32 window or DSP
coverage. Physical rendering, alpha, focus, and audio are separate checks.
"""
import copy
import importlib.util
from pathlib import Path
import tempfile
from playwright.sync_api import sync_playwright
from approved_native_wire_gain_smoke import snapshot, emit, ack, SOURCE

ROOT=Path(__file__).resolve().parents[1]
CATALOG="armix.builtin.vocal-throw.v1"
INSTANCE="vocal-throw-test-instance"

def main():
    spec=importlib.util.spec_from_file_location(
        "bundle",ROOT/"scripts/build_approved_native_gui.py")
    bundle=importlib.util.module_from_spec(spec);spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory(prefix="armix-afterglow-") as directory,sync_playwright() as pw:
        out=Path(directory);bundle.stage(out)
        browser=pw.chromium.launch(headless=True)
        page=browser.new_page(viewport={"width":1366,"height":768})
        errors=[]
        page.on("pageerror",lambda e:errors.append(str(e)))
        page.add_init_script("""window.__nativeListeners=new Map();
          window.__nativeIntents=[];window.__actions=[];
          window.__JUCE__={backend:{
            emitEvent(name,payload){
              if(name==='arMixConsoleIntent')window.__nativeIntents.push(payload);
              if(name==='arMixAction')window.__actions.push(payload);},
            addEventListener(name,callback){
              const old=window.__nativeListeners.get(name);
              window.__nativeListeners.set(name,old?
                payload=>{old(payload);callback(payload);}:callback);}}};""")
        page.goto((out/"index.html").as_uri())
        page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled")
        state=snapshot()
        state["graph"]["capabilities"]["supportedOps"]+=["LOAD_INSERT","REMOVE_INSERT","MOVE_INSERT"]
        emit(page,"arMixConsoleSnapshot",state)
        strip=page.locator('#tracks .strip[data-id="1"]')
        strip.locator('.fx-pick.empty').first.click()
        picker=page.locator("#fastResults [data-fast-native-throw]")
        picker.wait_for(state="visible")
        assert picker.count()==1,"exactly one v1 Vocal Throw option"
        assert picker.locator(".fast-effect-title").inner_text()=="Vocal Throw"
        picker.click()
        intents=page.evaluate("()=>__nativeIntents.filter(x=>x.operation==='LOAD_INSERT')")
        assert len(intents)==1 and intents[0]["payload"]["catalogId"]==CATALOG
        assert not page.evaluate("()=>__actions.some(x=>x.action==='routingFxEditor')")
        assert page.locator("#mxNativeVocalThrow").is_hidden()
        state["graph"].update(revision="3",rosterRevision="3")
        state["graph"]["channels"][0]["fxRackBypassed"]=False
        state["graph"]["channels"][0]["inserts"]=[{
            "id":INSTANCE,"catalogId":CATALOG,"name":"Vocal Throw","bypassed":False}]
        state["mixerSession"].update(routeRevision="3",rosterRevision="3",
            channels=copy.deepcopy(state["graph"]["channels"]))
        ack(page,state,intents[0]);emit(page,"arMixConsoleSnapshot",state)
        row=strip.locator('.fxslot-row[data-insert-id="'+INSTANCE+'"]')
        row.wait_for(state="visible")
        def opens():
            return page.evaluate("()=>__actions.filter(x=>x.action==='routingFxEditor')")
        def verify(request):
            assert request["channelId"]==SOURCE and request["slot"]==0,request
            assert request["instanceId"]==INSTANCE and request["deviceEpoch"]==state["device"]["epoch"],request
            assert request["revision"]=="3" and request.get("requestId"),request
            emit(page,"arMixRoutingFxEditorAck",{"ok":True,"retryable":False,
                "instanceId":INSTANCE,"requestId":request["requestId"]})
        prior=opens()
        if prior:verify(prior[-1])
        # Explicit reopen must dispatch a new correlated native ownership
        # request. Browser never opens the former embedded editor.
        row.locator('[data-action="openPlugin"]').click()
        page.wait_for_function("n=>__actions.filter(x=>x.action==='routingFxEditor').length>n",arg=len(prior))
        verify(opens()[-1])
        assert page.locator("#mxNativeVocalThrow").is_hidden()
        assert not page.evaluate("""()=>__actions.some(x=>
          x.catalogId==='armix.builtin.vocal-throw.v1'&&x.action==='floatingBuiltinOpen')""")
        assert not errors,errors
        browser.close()
    print("PASS isolated Vocal Throw v1 insert, exact native editor receipt and no WebView popup")

if __name__=="__main__":
    main()
