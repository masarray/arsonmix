"""Actual Chromium using the staged native document and a deterministic fake
native event peer. No Windows WebView2, no audio or product qualification claim.
"""
from functools import partial
from http.server import ThreadingHTTPServer, SimpleHTTPRequestHandler
from io import BytesIO
from pathlib import Path
import sys, tempfile, threading
from PIL import Image, ImageChops
from playwright.sync_api import sync_playwright

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"scripts"))
from stage_keycontrol_native import stage_keycontrol
MASTER=ROOT/"tools/key-control/web/ArSonMix_KeyControl_V6.html"

HARNESS="""<!doctype html><html><head><meta charset="utf-8"></head><body>
<script>
const listeners=new Map(), writes=[];
let accepted=0,revision=0,queued=null,rejectNext=false,initialSnapshot=null,holdSnapshot=true;
let heldKey=null,holdKey=false;
window.addEventListener("message",event=>{
 if(holdKey&&event.source===document.querySelector("#mxNativeKeyControlHost iframe")?.contentWindow
    &&event.origin===location.origin&&event.data?.keycontrol&&event.data.type==="key"){
  holdKey=false;heldKey=event;event.stopImmediatePropagation();
 }
},true);
const track={id:"track"},insert={id:"instance-A",catalogId:"armix.builtin.key-control.v1",bypassed:false};
const row={id:"1",inserts:[insert],fxRackBypassed:false};
const view={admitted:true,retained:false,logical:false,device:{epoch:"1"},graph:{revision:"1",channels:[row]},raw:{globalFxBypassed:false}};
const emit=(event,payload)=>{for(const fn of listeners.get(event)||[])fn(payload);};
const hash=()=>String(accepted+6).padStart(64,"0");
const state=()=>({semitones:accepted,revision:view.logical?"0":String(revision),busy:!!queued,...(view.logical?{stateHash:hash()}:{})});
const reply=(event,p,ok=true,snapshot)=>setTimeout(()=>emit(event,{...p,ok,snapshot}),5);
window.__JUCE__={backend:{addEventListener:(event,fn)=>{if(!listeners.has(event))listeners.set(event,[]);listeners.get(event).push(fn);},
emitEvent:(event,p)=>{
 if(event!=="arMixAction")return;
 if(p.action==="nativeKeyControlSnapshot"){
  if(holdSnapshot)initialSnapshot=p;
  else reply("arMixBuiltinKeyControlSnapshot",p,true,state());
  return;
 }
 if(p.action==="nativeKeyControlSet"){
  writes.push(p.semitones);
  if(view.logical){
   if(p.workspaceToken!==view.workspaceToken||p.deviceEpoch!=="0"||p.stateHash!==hash()||p.baseRevision!=="0"){
    reply("arMixBuiltinKeyControlAck",p,false);return;
   }
   queued=p;return;
  }
  if(rejectNext||queued||p.baseRevision!==String(revision)){rejectNext=false;reply("arMixBuiltinKeyControlQueue",p,false);return;}
  queued=p;reply("arMixBuiltinKeyControlQueue",p,true);
 }
}}};
window.__ARMIX_NATIVE_M2__={fxEditorState:()=>view,nativeIdFor:t=>t===track?"1":null,
 consumeAction:(t,action)=>{if(t===track&&action==="slotPower")insert.bypassed=!insert.bypassed;return true;}};
window.testPeer={open:()=>ArSonMixNativeKeyControl.open(track,0),writes:()=>writes.slice(),
 releaseInitialSnapshot:()=>{
  if(!initialSnapshot)throw Error("no initial snapshot request");
  holdSnapshot=false;reply("arMixBuiltinKeyControlSnapshot",initialSnapshot,true,state());initialSnapshot=null;
 },
 holdNextKey:()=>{holdKey=true;},keyHeld:()=>!!heldKey,
 deliverKey:()=>{const event=heldKey;heldKey=null;window.dispatchEvent(new MessageEvent("message",event));},
 accept:()=>{const p=queued;if(!p)throw Error("no queued edit");accepted=p.semitones;++revision;queued=null;reply("arMixBuiltinKeyControlAck",p,true,state());},
 stale:()=>{if(queued)reply("arMixBuiltinKeyControlAck",{...queued,instanceId:"retired"},true,{semitones:6,revision:"99",busy:false});},
 reject:()=>{rejectNext=true;},
 rejectQueued:()=>{const p=queued;if(!p)throw Error("no queued edit");queued=null;reply("arMixBuiltinKeyControlAck",p,false);},
 rack:v=>{row.fxRackBypassed=v;},global:v=>{view.raw.globalFxBypassed=v;},
 offline:()=>{view.logical=true;view.admitted=false;view.workspaceToken="logical-workspace";},
 changeWorkspace:()=>{view.workspaceToken="other-workspace";},
 replace:()=>{insert.id="instance-B";}};
</script><script src="assets/keycontrol-native-host.js"></script></body></html>"""

class Quiet(SimpleHTTPRequestHandler):
    def log_message(self,*args): pass

def panel_pixels(locator):
    im=Image.open(BytesIO(locator.screenshot(animations="disabled"))).convert("RGB")
    # Only exclude the transparent outer corner/shadow compositing; the
    # hardware interior must be pixel-identical at the same DPI and state.
    return im.crop((12,12,im.width-12,im.height-12))

with tempfile.TemporaryDirectory() as tmp:
    folder=Path(tmp);assets=folder/"assets";assets.mkdir()
    stage_keycontrol(MASTER,assets)
    (folder/"index.html").write_text(HARNESS,encoding="utf-8")
    server=ThreadingHTTPServer(("127.0.0.1",0),partial(Quiet,directory=tmp))
    thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
    url=f"http://127.0.0.1:{server.server_port}"
    try:
        with sync_playwright() as p:
            browser=p.chromium.launch(args=["--no-sandbox"])
            context=browser.new_context(viewport={"width":1000,"height":500},reduced_motion="reduce",device_scale_factor=1)
            page=context.new_page();errors=[]
            page.on("pageerror",lambda e:errors.append(str(e)))
            page.goto(url);assert page.evaluate("testPeer.open()")
            frame=page.frame_locator("#mxNativeKeyControlHost iframe")
            panel=frame.locator("#panel")
            frame.locator("#sharp").wait_for(state="visible")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').style.visibility==='visible'")
            assert panel.get_attribute("aria-busy")=="true"
            assert frame.locator("#readout").inner_text()=="—"
            assert frame.locator("#sharp").is_disabled() and frame.locator("#bypass").is_disabled()
            assert frame.locator("#close").is_enabled()
            assert page.evaluate("testPeer.writes()")==[]
            page.evaluate("testPeer.releaseInitialSnapshot()")
            panel.locator("#sharp:enabled").wait_for()
            assert frame.locator("#readout").inner_text()=="0"
            direct=context.new_page();direct.set_viewport_size({"width":716,"height":302});direct.goto(url+"/assets/keycontrol-v61.html")
            page.mouse.move(950,450);direct.mouse.move(710,298)
            before=panel.bounding_box();master=direct.locator("#panel").bounding_box()
            assert before["width"]==master["width"]==680 and before["height"]==master["height"],(before,master)
            assert ImageChops.difference(panel_pixels(panel),panel_pixels(direct.locator("#panel"))).getbbox() is None,"hardware face pixel mismatch"
            assert page.locator("#mxNativeKeyControlHost iframe").get_attribute("title") is None
            assert frame.locator("[title]").count()==0
            panel.evaluate("""panel => {
                const doc = panel.ownerDocument;
                doc.defaultView.keyControlContextMenus = [];
                doc.addEventListener('contextmenu', event =>
                    doc.defaultView.keyControlContextMenus.push(event.defaultPrevented));
            }""")
            for selector in (".titlebar", "#sharp", "#wheel", "#bypass"):
                frame.locator(selector).click(button="right")
            assert panel.evaluate("panel => panel.ownerDocument.defaultView.keyControlContextMenus")==[True]*4
            assert page.evaluate("testPeer.writes()")==[]
            assert frame.locator("#readout").inner_text()=="0"
            assert frame.locator("#bypass").get_attribute("aria-pressed")=="true"
            # Deliver a polling correction after the editor has stepped but
            # before its postMessage reaches the host. The next click must
            # increment the local intent, even while readback stays at zero.
            page.evaluate("""() => {
                const editor = document.querySelector('#mxNativeKeyControlHost iframe').contentWindow;
                editor.addEventListener('message', function onState(event) {
                    if (event.source===window && event.data?.type==='state' &&
                        event.data.correct && testPeer.keyHeld()) {
                        editor.removeEventListener('message', onState);
                        window.commandAfterPoll = editor.keyControlDiagnostics().command;
                    }
                });
                testPeer.holdNextKey();
            }""")
            frame.locator("#sharp").click()
            page.wait_for_function("testPeer.keyHeld()")
            page.wait_for_function("window.commandAfterPoll!==undefined")
            assert page.evaluate("window.commandAfterPoll")==1,"polling rewound an intent in transit"
            assert frame.locator("#readout").inner_text()=="0"
            page.evaluate("testPeer.deliverKey()")
            page.wait_for_function("testPeer.writes().length===1")
            for _ in range(2):frame.locator("#sharp").click()
            assert page.evaluate("testPeer.writes()")==[1]
            assert frame.locator("#readout").inner_text()=="0"
            page.evaluate("testPeer.stale()");page.wait_for_timeout(40)
            assert frame.locator("#readout").inner_text()=="0"
            page.evaluate("testPeer.accept()")
            page.wait_for_function("testPeer.writes().length===2")
            assert page.evaluate("testPeer.writes()")==[1,3]
            assert frame.locator("#readout").inner_text()=="+1"
            page.evaluate("testPeer.accept()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent==='+3'")
            page.evaluate("testPeer.reject()");frame.locator("#flat").click()
            page.wait_for_function("testPeer.writes().length===3")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentWindow.keyControlDiagnostics().command===3")
            assert frame.locator("#readout").inner_text()=="+3"
            # A rejected previous edit must not cancel a new held drag.
            frame.locator("#flat").click()
            page.wait_for_function("testPeer.writes().length===4")
            wheel=frame.locator(".wheel").bounding_box()
            x=wheel["x"]+wheel["width"]*.5;y=wheel["y"]+wheel["height"]*.5
            page.mouse.move(x,y);page.mouse.down()
            page.mouse.move(x-220,y,steps=8)
            diagnostic="document.querySelector('#mxNativeKeyControlHost iframe').contentWindow.keyControlDiagnostics()"
            page.wait_for_function(diagnostic+".dragging===true")
            page.evaluate("testPeer.rejectQueued()")
            page.wait_for_timeout(300)
            assert page.evaluate(diagnostic+".dragging"),"old rejected ACK cancelled current pointer gesture"
            assert frame.locator("#readout").inner_text()=="+3"
            assert page.evaluate(diagnostic+".pos")>4.0,"drag must land on a DIFFERENT accepted key"
            page.mouse.up()
            page.wait_for_function(diagnostic+".dragging===false")
            page.wait_for_function("testPeer.writes().length===5")
            assert page.evaluate("testPeer.writes().at(-1)") in (4,5,6)
            page.evaluate("testPeer.accept()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent!=='+3'")
            frame.locator("#reset").click()
            page.wait_for_function("testPeer.writes().length===6")
            page.evaluate("testPeer.accept()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent==='0'")
            # A newer coalesced edit must survive rejection of the first.
            for _ in range(3):frame.locator("#sharp").click()
            page.wait_for_function("testPeer.writes().length===7")
            assert page.evaluate("testPeer.writes().at(-1)")==1
            page.evaluate("testPeer.rejectQueued()")
            page.wait_for_function("testPeer.writes().length===8")
            assert page.evaluate("testPeer.writes().at(-1)")==3
            page.evaluate("testPeer.accept()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent==='+3'")
            frame.locator("#reset").click()
            page.wait_for_function("testPeer.writes().length===9")
            page.evaluate("testPeer.accept()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent==='0'")
            frame.locator("#bypass").click()
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#bypass').dataset.fxState==='off'")
            assert frame.locator("[title]").count()==0
            frame.locator("#bypass").click()
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#bypass').dataset.fxState==='on'")
            page.evaluate("testPeer.rack(true)")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#bypass').disabled")
            page.evaluate("testPeer.rack(false)")
            page.wait_for_function("!document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#bypass').disabled")
            frame.locator("#close").click()
            page.locator("#mxNativeKeyControlHost").wait_for(state="hidden")
            assert page.evaluate("testPeer.open()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument?.querySelector('#readout')?.textContent==='0'")
            page.evaluate("testPeer.replace()")
            page.locator("#mxNativeKeyControlHost").wait_for(state="hidden")
            page.evaluate("testPeer.offline()")
            assert page.evaluate("testPeer.open()")
            frame.locator("#sharp").wait_for(state="visible")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument?.querySelector('#readout')?.textContent==='0'")
            frame.locator("#sharp").click()
            page.wait_for_function("testPeer.writes().length===10")
            assert frame.locator("#readout").inner_text()=="0"
            page.evaluate("testPeer.accept()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument.querySelector('#readout').textContent==='+1'")
            frame.locator("#close").click()
            page.locator("#mxNativeKeyControlHost").wait_for(state="hidden")
            assert page.evaluate("testPeer.open()")
            page.wait_for_function("document.querySelector('#mxNativeKeyControlHost iframe').contentDocument?.querySelector('#readout')?.textContent==='+1'")
            page.evaluate("testPeer.changeWorkspace()")
            page.locator("#mxNativeKeyControlHost").wait_for(state="hidden")
            assert not errors,errors
            browser.close()
        print("PASS: exact hardware face interior pixels, accepted-only numeric state, coalesced edits, stale ACK, rejection reconcile, native power, close/reopen and replaced identity; Chromium fixture only.")
    finally:
        server.shutdown();server.server_close();thread.join(timeout=2)
