"""Exercise the real staged mixer DOM and its actual FX Rack navigation.
Only the native event peer is substituted; the isolated face fixture is
not sufficient to prove editor admission, shared placement and reopen.
"""
import copy
from functools import partial
from http.server import ThreadingHTTPServer, SimpleHTTPRequestHandler
import importlib.util
from pathlib import Path
import tempfile, threading
from playwright.sync_api import sync_playwright
from native_event_fixture import NATIVE_EVENTS
from approved_native_wire_gain_smoke import snapshot, emit, ack, SOURCE

ROOT=Path(__file__).resolve().parents[1]
CATALOG="armix.builtin.key-control.v1"
INSTANCE="keycontrol-native-1"

class Quiet(SimpleHTTPRequestHandler):
    def log_message(self,*args): pass

def main():
    spec=importlib.util.spec_from_file_location("bundle",ROOT/"scripts/build_approved_native_gui.py")
    bundle=importlib.util.module_from_spec(spec);spec.loader.exec_module(bundle)
    with tempfile.TemporaryDirectory(prefix="armix-keycontrol-bundle-") as tmp:
        out=Path(tmp);bundle.stage(out)
        server=ThreadingHTTPServer(("127.0.0.1",0),partial(Quiet,directory=tmp))
        thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
        try:
            with sync_playwright() as pw:
                browser=pw.chromium.launch()
                page=browser.new_page(viewport={"width":1366,"height":768},reduced_motion="reduce")
                errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
                page.add_init_script(NATIVE_EVENTS+"""window.__actions=[];window.__intents=[];
                window.__JUCE__={backend:{
                  emitEvent(name,payload){
                    if(name==='arMixAction')window.__actions.push(payload);
                    if(name==='arMixConsoleIntent')window.__intents.push(payload);
                  },...window.__nativeListenerMethods}};""")
                page.goto(f"http://127.0.0.1:{server.server_port}/index.html")
                page.wait_for_function("()=>window.__ARMIX_NATIVE_M2__?.enabled && window.ArSonMixNativeKeyControl")
                state=snapshot()
                state["graph"]["capabilities"]["supportedOps"]+=["LOAD_INSERT","MOVE_INSERT","REMOVE_INSERT","SET_FX_SLOT_BYPASS"]
                for ch in state["graph"]["channels"]:ch["fxRackBypassed"]=False
                state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
                emit(page,"arMixConsoleSnapshot",state)
                editor=page.locator("#mxNativeKeyControlHost")
                assert editor.is_hidden()
                strip=page.locator('#tracks .strip[data-id="1"]')
                # Native catalog is authoritative. No fallback KeyControl before
                # the private FIELD registry advertises the compiled processor.
                strip.locator(".fx-pick.empty").first.click()
                page.locator("#fastSearch").fill("KeyControl")
                assert page.locator("#fastResults").get_by_role("button",name="KeyControl",exact=False).count()==0
                page.locator("#fastClose").click()
                emit(page,"arMixCatalog",{"items":[],"builtIns":[{"id":CATALOG,"name":"KeyControl","category":"Utility","showInPicker":True}]})
                strip.locator(".fx-pick.empty").first.click()
                page.locator("#fastSearch").fill("KeyControl")
                page.locator("#fastResults").get_by_role("button",name="KeyControl",exact=False).click()
                page.wait_for_function("()=>window.__intents.some(x=>x.operation==='LOAD_INSERT')")
                insert=page.evaluate("()=>window.__intents.filter(x=>x.operation==='LOAD_INSERT').at(-1)")
                assert insert["payload"]["catalogId"]==CATALOG and insert["payload"]["slot"]==0,insert
                row=page.locator(f'#tracks .strip[data-id="1"] .fxslot-row[data-insert-id="{INSTANCE}"]')
                assert row.count()==0 and editor.is_hidden()
                state["graph"].update(revision="3",rosterRevision="3")
                state["graph"]["channels"][0]["inserts"]=[{"id":INSTANCE,"catalogId":CATALOG,"name":"KeyControl","bypassed":False}]
                state["mixerSession"].update(routeRevision="3",rosterRevision="3",channels=copy.deepcopy(state["graph"]["channels"]))
                ack(page,state,insert)
                assert row.count()==0 and editor.is_hidden()
                emit(page,"arMixConsoleSnapshot",state)
                row.wait_for(state="visible")
                def latest(action,after=0):
                    page.wait_for_function("([a,n])=>window.__actions.filter(x=>x.action===a).length>n",arg=[action,after])
                    return page.evaluate("a=>window.__actions.filter(x=>x.action===a).at(-1)",action)
                def reply(event,request,key,revision):
                    assert request["channelId"]==SOURCE and request["instanceId"]==INSTANCE and request["slot"]==0,request
                    packet={k:request[k] for k in ("requestId","channelId","deviceEpoch","graphRevision","instanceId","slot")}
                    packet.update(ok=True,snapshot={"semitones":key,"revision":str(revision),"busy":False})
                    emit(page,event,packet)
                # Native ACK + accepted graph may auto-open the same editor.
                # Explicit open is also valid if the native picker keeps it closed.
                if editor.is_hidden():row.locator('[data-action="openPlugin"]').click()
                editor.wait_for(state="visible")
                reply("arMixBuiltinKeyControlSnapshot",latest("nativeKeyControlSnapshot"),0,0)
                frame=editor.frame_locator("iframe")
                frame.locator("#sharp").wait_for(state="visible")
                box=editor.bounding_box()
                assert abs(box["x"]-(1366-box["width"])/2)<2 and abs(box["y"]-(768-box["height"])/2)<2,box
                frame.locator("#sharp").click()
                req=latest("nativeKeyControlSet")
                assert req["semitones"]==1 and req["baseRevision"]=="0"
                assert frame.locator("#readout").inner_text()=="0"
                reply("arMixBuiltinKeyControlAck",req,1,1)
                page.wait_for_function("()=>document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent==='+1'")
                # Reopen the actual rack row, not a test-only host API.
                frame.locator("#close").click();editor.wait_for(state="hidden")
                reads=page.evaluate("()=>window.__actions.filter(x=>x.action==='nativeKeyControlSnapshot').length")
                row.locator('[data-action="openPlugin"]').click()
                reply("arMixBuiltinKeyControlSnapshot",latest("nativeKeyControlSnapshot",reads),1,1)
                frame.locator("#reset").wait_for(state="visible")
                assert frame.locator("#readout").inner_text()=="+1"
                frame.locator("#reset").click()
                req=latest("nativeKeyControlSet",1)
                assert req["semitones"]==0 and req["baseRevision"]=="1"
                reply("arMixBuiltinKeyControlAck",req,0,2)
                page.wait_for_function("()=>document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent==='0'")
                # Actual shared rack authority: native Power is not a local
                # iframe boolean, and ACK alone must not paint it.
                for count,bypassed in enumerate((True,False)):
                    frame.locator("#bypass").click()
                    power=latest("routingNativeFxInsertBypass",count)
                    assert power["channelId"]==SOURCE and power["insertId"]==INSTANCE and power["slot"]==0 and power["value"] is bypassed,power
                    emit(page,"arMixNativeFxPowerAck",{"requestId":power["requestId"],"channelId":SOURCE,"insertId":INSTANCE,"ok":True,"bypassed":bypassed})
                    assert frame.locator("#bypass").get_attribute("data-fx-state")==("on" if bypassed else "off")
                    state["graph"]["channels"][0]["inserts"][0]["bypassed"]=bypassed
                    state["mixerSession"]["channels"]=copy.deepcopy(state["graph"]["channels"])
                    emit(page,"arMixConsoleSnapshot",state)
                    page.wait_for_function("v=>document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#bypass').dataset.fxState===v",arg="off" if bypassed else "on")
                    page.wait_for_function("()=>!document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#bypass').disabled")
                # Retire exact instance through real accepted graph readback.
                state["graph"].update(revision="4",rosterRevision="4")
                state["graph"]["channels"][0]["inserts"]=[]
                state["mixerSession"].update(routeRevision="4",rosterRevision="4",channels=copy.deepcopy(state["graph"]["channels"]))
                emit(page,"arMixConsoleSnapshot",state)
                editor.wait_for(state="hidden")
                assert not errors,errors
                browser.close()
            print("KEYCONTROL_APPROVED_BUNDLE_CATALOG_INSERT_POWER_NAVIGATION_ACK_REOPEN_RETIREMENT_PASS (native peer fixture)")
        finally:
            server.shutdown();server.server_close();thread.join(timeout=2)

if __name__=="__main__":main()
