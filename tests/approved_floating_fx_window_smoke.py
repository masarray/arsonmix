"""FUX-1: actual Chromium smoke of remaining separately hosted original FX UIs.

The tested URL is the native-only fx-window.html embedded in the same approved
/preview/ resource bundle. Browser backend is an explicit CONTROL-only fake:
NO audio/ASIO/Win32 ownership is claimed by a Chromium result.
"""
from __future__ import annotations
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
import importlib.util
import json
import tempfile
from playwright.sync_api import sync_playwright

from approved_native_wire_gain_smoke import snapshot
ROOT=Path(__file__).resolve().parents[1]
CASES=(
 ("armix.builtin.channel-eq.v1","#mxNativePeq"),
 ("armix.builtin.channel-compressor.v1","#mxNativeComp"),
 ("armix.builtin.graphic-eq31.v1","#mxNativeGeq31"),
 ("armix.builtin.auto-ducker.v1","#mxNativeDucker"),
 ("armix.builtin.arson-harmony.v1","#mxNativeHarmony"),
 ("armix.builtin.8d-sonku.v1","#mxNativeSonKu"),
)
CHANNEL="9007199254740993"
INSTANCE="logical:offline-smix-fux:12:"+CHANNEL+":0"


def document(catalog):
    fixture=json.loads((ROOT/"integration/console-v6/fixtures.json").read_text("utf-8"))["g0"]
    raw=json.loads(json.dumps(fixture))
    raw["mixerSession"]={"authority":"NONE","deviceEpoch":raw["device"]["epoch"]}
    raw["logicalMixer"]={
      "schema":"arsonmix.native.logical-mixer.v1","authority":"LOGICAL_ONLY",
      "workspaceToken":"offline-smix-fux","readOnly":False,"revision":"12",
      "physicalOutputAdmitted":False,"outputArmed":False,
      "graph":{"revision":"12","rosterRevision":"12",
       "capabilities":{"callbackOwnsChannelIds":False,
                       "supportedOps":["SET_FX_SLOT_BYPASS"]},
       "channels":[{"id":CHANNEL,"role":"INPUT","name":"FX Test",
          "processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,
          "mute":False,"solo":False},
          "fxRackBypassed":False,
          "inserts":[{"id":INSTANCE,"catalogId":catalog,
                     "name":"Approved built-in","bypassed":False}],"sends":[]}],
       "edges":[]}
    }
    return raw


INIT="""(() => {
  window.__fxOutbound=[];
  const handlers=new Map();
  window.__fxDispatch=(name,payload)=>{
    for(const listener of handlers.get(name)||[])listener(payload);
  };
  const backend={
    addEventListener(name,listener){
      const list=handlers.get(name)||[];list.push(listener);handlers.set(name,list);
    },
    emitEvent(name,payload){window.__fxOutbound.push({name,payload});}
  };
  window.__JUCE__={backend};
})()"""


def physical_power_transaction(browser,url):
    page=browser.new_page(viewport={"width":1366,"height":768})
    errors=[]
    page.on("pageerror",lambda error:errors.append(str(error)))
    try:
        page.add_init_script(INIT)
        page.goto(url)
        page.wait_for_function("()=>window.__fxOutbound?.some(x=>x.name==='arMixFloatingReady')")
        catalog="armix.builtin.auto-ducker.v1"
        state=snapshot()
        instance="physical-ducker-one"
        for channel in state["graph"]["channels"]:
            channel["fxRackBypassed"]=False
        state["graph"]["channels"][0]["inserts"]=[{"id":instance,"catalogId":catalog,"name":"Auto Ducker","bypassed":False}]
        state["mixerSession"]["channels"]=json.loads(json.dumps(state["graph"]["channels"]))
        payload={"snapshot":state,"channelId":CHANNEL,"slot":0,"catalogId":catalog,"instanceId":instance}
        page.evaluate("(p)=>window.__fxDispatch('arMixFloatingOpen',p)",payload)
        page.locator("#mxNativeDucker").wait_for(state="visible")
        def click():
            return page.evaluate("""channel=>{
                const list=()=>window.__fxOutbound.filter(x=>x.name==='arMixFloatingPower');
                const before=list().length;
                window.__ARMIX_NATIVE_M2__.consumeAction({nativeId:channel},"slotPower",{dataset:{slot:"0"}});
                return {count:list().length-before,payload:list().at(-1)?.payload};
            }""",CHANNEL)
        def ack(request):
            page.evaluate("(a)=>window.__fxDispatch('arMixNativeFxPowerAck',a)",
                {"requestId":request["requestId"],"ok":True,"channelId":CHANNEL,"bypassed":request["value"]})
        def publish(value):
            state["graph"]["channels"][0]["inserts"][0]["bypassed"]=value
            state["mixerSession"]["channels"]=json.loads(json.dumps(state["graph"]["channels"]))
            page.evaluate("(s)=>window.__fxDispatch('arMixConsoleSnapshot',s)",state)
        first=click();assert first["count"]==1 and first["payload"]["value"] is True
        ack(first["payload"])
        assert click()["count"]==0,"ACK alone released physical power fence"
        publish(True)
        second=click();assert second["count"]==1 and second["payload"]["value"] is False
        publish(False)
        assert click()["count"]==0,"snapshot alone released physical power fence"
        ack(second["payload"])
        third=click();assert third["count"]==1 and third["payload"]["value"] is True
        ack(first["payload"])
        assert click()["count"]==0,"late ACK released newer transaction"
        ack(third["payload"]);publish(True)
        assert click()["count"]==1
        assert not errors,errors
        print("PASS physical floating FX power ACK/readback order and late receipt fence")
    finally:
        page.close()


def main():
    spec=importlib.util.spec_from_file_location(
        "approved_bundle",ROOT/"scripts/build_approved_native_gui.py")
    mod=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    with tempfile.TemporaryDirectory(prefix="armix-owned-fx-") as directory:
        out=Path(directory)
        mod.stage(out)
        assert (out/"fx-window.html").is_file()
        assert (out/"assets/approved-floating-fx-bridge.js").is_file()
        class Handler(SimpleHTTPRequestHandler):
            def log_message(self,*args):pass
        server=ThreadingHTTPServer(("127.0.0.1",0),
               partial(Handler,directory=str(out)))
        thread=Thread(target=server.serve_forever,daemon=True)
        thread.start()
        try:
            with sync_playwright() as pw:
                browser=pw.chromium.launch(headless=True)
                try:
                    url=f"http://127.0.0.1:{server.server_address[1]}/fx-window.html"
                    chrome_reference=None
                    physical_power_transaction(browser,url)
                    # Old requests may outlive a cutover. Reject the Afterglow
                    # v1 catalog on the browser popup even with an exact lease.
                    retired=browser.new_page(viewport={"width":1366,"height":768})
                    try:
                        retired.add_init_script(INIT)
                        retired.goto(url)
                        retired.wait_for_function("()=>__fxOutbound.some(x=>x.name==='arMixFloatingReady')")
                        catalog="armix.builtin.vocal-throw.v1"
                        payload={"snapshot":document(catalog),"channelId":CHANNEL,
                                 "slot":0,"catalogId":catalog,"instanceId":INSTANCE}
                        retired.evaluate("(p)=>window.__fxDispatch('arMixFloatingOpen',p)",payload)
                        assert retired.locator("#mxNativeVocalThrow").is_hidden()
                        assert not retired.evaluate("""()=>__fxOutbound.some(x=>
                            x.name==='arMixFloatingPresented'&&x.payload?.catalogId==='armix.builtin.vocal-throw.v1')""")
                    finally:
                        retired.close()
                    for catalog,selector in CASES:
                        page=browser.new_page(viewport={"width":1580,"height":900},
                                               reduced_motion="reduce")
                        errors=[]
                        page.on("pageerror",lambda error:errors.append(str(error)))
                        try:
                            page.add_init_script(INIT)
                            page.goto(url)
                            page.wait_for_function("""()=>
                              window.__fxOutbound?.some(x=>x.name==='arMixFloatingReady')""")
                            payload={"snapshot":document(catalog),
                                "channelId":CHANNEL,"slot":0,"catalogId":catalog,
                                "instanceId":INSTANCE}
                            page.evaluate("(p)=>window.__fxDispatch('arMixFloatingOpen',p)",payload)
                            root=page.locator(selector)
                            root.wait_for(state="visible")
                            assert root.get_attribute("role")=="dialog",catalog
                            assert root.get_attribute("aria-modal")=="false",catalog
                            assert page.evaluate("""()=>
                                window.__ARMIX_NATIVE_M2__?.fxEditorState()?.logical===true"""),catalog
                            assert page.evaluate("""()=>
                                window.__fxOutbound.some(x=>x.name==='arMixFloatingMounted')"""),catalog
                            if "graphic-eq31" in catalog:
                                assert root.locator(".mx-geq31-range").count()==31
                                assert root.locator(".mx-geq31-size").count()==3
                            # Native HWND resizes from original panel content.
                            page.wait_for_function("""()=>
                                window.__fxOutbound.some(x=>x.name==='arMixFloatingSize')""")
                            # Seven originals are painted edge-to-edge. The only
                            # visible Close is the original hardware editor,
                            # never a second JUCE caption or fallback key.
                            assert page.locator("#fxWindowAbort").is_hidden(),catalog
                            if "graphic-eq31" in catalog:
                                assert root.locator(".mx-geq31-close").count()==1
                                actual=root.bounding_box()
                                native_size=page.evaluate("""()=>window.__fxOutbound
                                  .filter(x=>x.name==='arMixFloatingSize').at(-1)?.payload""")
                                assert actual and native_size
                                assert abs(actual["width"]-native_size["width"])<=2
                                assert abs(actual["height"]-native_size["height"])<=2
                                # The original header must initiate OS HWND drag,
                                # not move a CSS card inside its fixed WebView.
                                page.mouse.move(actual["x"]+30,actual["y"]+18)
                                page.mouse.down()
                                page.mouse.up()
                                assert page.evaluate("""()=>window.__fxOutbound.some(
                                  e=>e.name==='arMixFloatingDrag')""")
                                moved=root.bounding_box()
                                assert abs(moved["x"]-actual["x"])<1
                                assert abs(moved["y"]-actual["y"])<1
                                # S/M/L remeasure the real frameless HWND. No
                                # titlebar/body padding or bogus 1500x520 resize.
                                root.locator(".mx-geq31-size[data-size='S']").click()
                                page.wait_for_function("""()=>window.__fxOutbound.some(
                                  e=>e.name==='arMixFloatingSize'&&
                                  e.payload.width>=710&&e.payload.width<=720&&
                                  e.payload.height>=138&&e.payload.height<=142)""")
                                root.locator(".mx-geq31-size[data-size='L']").click()
                                page.wait_for_function("""()=>window.__fxOutbound
                                  .filter(e=>e.name==='arMixFloatingSize').at(-1)
                                  ?.payload.width>=1428""")
                            # Exact shared chrome: compare actual rendered CSS and
                            # physical hit boxes, not class names or a mockup.
                            chrome=root.evaluate("""root=>{
                              const power=root.querySelector('.armix-builtin-fx-power');
                              const close=root.querySelector('.armix-builtin-fx-close');
                              const props=['width','height','minWidth','maxWidth','minHeight','maxHeight',
                                'borderRadius','borderTopColor','borderTopWidth','backgroundImage',
                                'boxShadow','color','fontSize','lineHeight','filter','opacity','cursor'];
                              const read=el=>Object.fromEntries(props.map(k=>[k,getComputedStyle(el)[k]]));
                              const p=power.getBoundingClientRect(),c=close.getBoundingClientRect();
                              if(power.parentElement!==close.parentElement||
                                 !power.parentElement.classList.contains('armix-fx-caption-pair')||
                                 Math.abs(c.x-p.right-4)>.5||Math.abs(p.y-c.y)>.5||
                                 [p,c].some(r=>Math.abs(r.width-24)>.5||Math.abs(r.height-24)>.5))
                                throw Error('FX caption pair geometry mismatch '+JSON.stringify({p,c}));
                              const before=power.dataset.fxState,disabled=power.disabled;
                              const result={close:read(close),icon:getComputedStyle(close,'::after').backgroundImage,
                                mask:getComputedStyle(power,'::after').maskImage,
                                maskSize:getComputedStyle(power,'::after').maskSize,
                                iconSize:getComputedStyle(close,'::after').backgroundSize};
                              const geometry=['width','height','minWidth','maxWidth','minHeight','maxHeight','borderRadius','borderTopWidth'];
                              for(const k of geometry)if(getComputedStyle(power)[k]!==getComputedStyle(close)[k])
                                throw Error('FX caption geometry mismatch: '+k);
                              if(result.close.width!=='24px'||result.close.height!=='24px'||result.close.borderRadius!=='4px'||
                                 !decodeURIComponent(result.mask).includes('M8.5 6.4a7 7 0 1 0 7 0M12 4.5v7')||
                                 !decodeURIComponent(result.icon).includes('M6.4,19L5,17.6')||
                                 result.maskSize!=='22px 22px'||result.iconSize!=='22px 22px')
                                throw Error('FX caption face mismatch');
                              for(const state of ['on','off','rack-off','unknown']){
                                power.dataset.fxState=state;power.disabled=['rack-off','unknown'].includes(state);
                                result[state]={...read(power),disabled:power.disabled,fontFamily:getComputedStyle(power).fontFamily,
                                  fontWeight:getComputedStyle(power).fontWeight};
                              }
                              power.dataset.fxState=before;power.disabled=disabled;
                              return result;
                            }""")
                            # Both bypass lamps are orange by design. Authority is
                            # distinguished by the real disabled control and cursor,
                            # not by assigning the rack a second shade of orange.
                            expected_ink={"on":"rgb(82, 255, 120)","off":"rgb(255, 165, 60)",
                                          "rack-off":"rgb(255, 165, 60)","unknown":"rgb(132, 147, 152)"}
                            assert {k:chrome[k]["color"] for k in expected_ink}==expected_ink,(catalog,chrome)
                            for flag in expected_ink:
                                locked=flag in ("rack-off","unknown")
                                assert chrome[flag]["disabled"]==locked,(catalog,flag,chrome[flag])
                                assert chrome[flag]["cursor"]==("not-allowed" if locked else "pointer"),(catalog,flag,chrome[flag])
                            if chrome_reference is None: chrome_reference=chrome
                            else: assert chrome==chrome_reference,(catalog,chrome,chrome_reference)
                            if "auto-ducker" in catalog:
                                assert root.locator(".armix-builtin-fx-power").get_attribute("data-fx-state")=="on"
                                root.locator(".armix-builtin-fx-power").click()
                                assert root.locator(".armix-builtin-fx-power").get_attribute("data-fx-state")=="on"
                                root.screenshot(path=str(ROOT/"auto-ducker-native-owned.png"))
                            # A popup has no independent PCM. Power goes to
                            # exactly the native ChannelId/slot/instance and
                            # requires later ACK/readback to change appearance.
                            power=page.evaluate("""(channel)=>{
                                window.__ARMIX_NATIVE_M2__.consumeAction(
                                  {nativeId:channel},"slotPower",
                                  {dataset:{slot:"0"}});
                                return window.__fxOutbound.filter(
                                  x=>x.name==='arMixFloatingPower').at(-1)?.payload;
                            }""",CHANNEL)
                            assert power is not None,(catalog,"no native power intent")
                            assert power["channelId"]==CHANNEL
                            assert power["slot"]==0
                            assert power["instanceId"]==INSTANCE
                            assert power["catalogId"]==catalog
                            assert power["workspaceToken"]=="offline-smix-fux"
                            assert power["logical"] is True
                            assert power["value"] is True
                            # Closing the original editor must hide its HWND;
                            # a double-click must reopen the *same* module.
                            handle=page.evaluate("""(catalog)=>{
                                const key={
                                  "armix.builtin.channel-eq.v1":"ArSonMixNativeEq",
                                  "armix.builtin.channel-compressor.v1":"ArSonMixNativeCompressor",
                                  "armix.builtin.auto-ducker.v1":"ArSonMixNativeDucker",
                                  "armix.builtin.graphic-eq31.v1":"ArSonMixGraphicEq31",
                                  "armix.builtin.arson-harmony.v1":"ArSonMixNativeHarmony",
                                  "armix.builtin.8d-sonku.v1":"ArSonMixNativeSonKu"
                                }[catalog];
                                if(catalog==="armix.builtin.auto-ducker.v1")
                                  document.querySelector("#mxNativeDucker .armix-builtin-fx-close").click();
                                else window[key].close();
                                return key;
                            }""",catalog)
                            root.wait_for(state="hidden")
                            page.evaluate("(p)=>window.__fxDispatch('arMixFloatingOpen',p)",payload)
                            root.wait_for(state="visible")
                            assert page.evaluate("(key)=>!!window[key]",handle)
                            # A different instance cannot steal this editor.
                            forged={**payload,"instanceId":"wrong-instance"}
                            page.evaluate("(p)=>window.__fxDispatch('arMixFloatingOpen',p)",forged)
                            assert root.is_visible(),catalog
                            accepted_id=page.evaluate("""()=>window.__ARMIX_NATIVE_M2__
                              .fxEditorState()?.graph?.channels?.[0]?.inserts?.[0]?.id""")
                            assert accepted_id==INSTANCE,(catalog,accepted_id)
                            # A native-owned logical Power commit bumps the
                            # revision-scoped insert token. Reject arbitrary
                            # identity changes, but accept a rekey explicitly
                            # authorized by the matching durable native ACK.
                            revised=document(catalog)
                            revised_id="logical:offline-smix-fux:13:"+CHANNEL+":0"
                            revised["logicalMixer"]["revision"]="13"
                            revised["logicalMixer"]["graph"]["revision"]="13"
                            revised["logicalMixer"]["graph"]["rosterRevision"]="13"
                            revised["logicalMixer"]["graph"]["channels"][0]["inserts"][0]["id"]=revised_id
                            revised["logicalMixer"]["graph"]["channels"][0]["inserts"][0]["bypassed"]=True
                            rekey={**payload,"snapshot":revised,"instanceId":revised_id,
                                   "workspaceToken":"offline-smix-fux","rekeyFrom":INSTANCE}
                            wrong={**rekey,"rekeyFrom":"unrelated-insert"}
                            page.evaluate("(p)=>window.__fxDispatch('arMixFloatingOpen',p)",wrong)
                            assert page.evaluate("""()=>window.__ARMIX_NATIVE_M2__
                              .fxEditorState()?.graph?.channels?.[0]?.inserts?.[0]?.id""")==INSTANCE
                            page.evaluate("(p)=>window.__fxDispatch('arMixFloatingOpen',p)",rekey)
                            root.wait_for(state="visible")
                            assert page.evaluate("""()=>window.__ARMIX_NATIVE_M2__
                              .fxEditorState()?.graph?.channels?.[0]?.inserts?.[0]?.id""")==revised_id
                            # Host commits the rekey before emitting the correlated
                            # durable arMixLogicalAck. An unrelated receipt must
                            # not release the one-in-flight power fence.
                            page.evaluate("""()=>window.__fxDispatch('arMixLogicalAck',
                              {requestId:'logical-unrelated',status:'ACCEPTED'})""")
                            blocked=page.evaluate("""(channel)=>{
                                const count=()=>window.__fxOutbound.filter(
                                  x=>x.name==='arMixFloatingPower').length;
                                const before=count();
                                window.__ARMIX_NATIVE_M2__.consumeAction(
                                  {nativeId:channel},"slotPower",{dataset:{slot:"0"}});
                                return count()===before;
                            }""",CHANNEL)
                            assert blocked
                            page.evaluate("""(id)=>window.__fxDispatch('arMixLogicalAck',
                              {requestId:'logical-'+id,status:'ACCEPTED',revision:'13'})""",
                              power["requestId"])
                            next_power=page.evaluate("""(channel)=>{
                                window.__ARMIX_NATIVE_M2__.consumeAction(
                                  {nativeId:channel},"slotPower",
                                  {dataset:{slot:"0"}});
                                return window.__fxOutbound.filter(
                                  x=>x.name==='arMixFloatingPower').at(-1)?.payload;
                            }""",CHANNEL)
                            assert next_power["requestId"]!=power["requestId"]
                            assert next_power["instanceId"]==revised_id
                            assert next_power["graphRevision"]=="13"
                            assert next_power["value"] is False
                            if "auto-ducker" in catalog:
                                assert root.locator(".armix-builtin-fx-power").get_attribute("data-fx-state")=="off"
                            if "graphic-eq31" in catalog:
                                assert root.locator(".mx-geq31-power").get_attribute(
                                    "data-fx-state")=="off"
                            assert not errors,(catalog,errors)
                            print("PASS approved native FX popup",catalog)
                        finally:
                            page.close()
                finally:
                    browser.close()
        finally:
            server.shutdown()
    print("PASS original browser-backed FX plus rejection of migrated Vocal Throw; no hardware certification")


if __name__=="__main__":
    main()
