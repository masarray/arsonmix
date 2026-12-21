# SPDX-License-Identifier: AGPL-3.0-only
"""Browser integration test of the production bundle and exact native protocol.
The backend is a test double. This does not claim native PCM or hardware proof."""
import functools, http.server, pathlib, sys, tempfile, threading, json
from playwright.sync_api import sync_playwright
ROOT=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"scripts"))
from stage_enhancer_native import stage_enhancer
manifest=json.loads(pathlib.Path(sys.argv[1]).read_text("utf-8"))
with tempfile.TemporaryDirectory() as tmp:
 root=pathlib.Path(tmp);(root/"assets").mkdir();stage_enhancer(root/"assets")
 (root/"index.html").write_text('<!doctype html><meta charset="utf-8"><div id="mixer" style="width:100px">Mixer unaffected</div><script src="assets/enhancer-native.js" defer></script>',encoding="utf-8")
 server=http.server.ThreadingHTTPServer(("127.0.0.1",0),functools.partial(http.server.SimpleHTTPRequestHandler,directory=tmp))
 threading.Thread(target=server.serve_forever,daemon=True).start()
 try:
  with sync_playwright() as pw:
   browser=pw.chromium.launch(headless=True,args=["--no-sandbox"])
   page=browser.new_page(viewport={"width":1100,"height":700},device_scale_factor=1.5,reduced_motion="reduce")
   errors=[];page.on("pageerror",lambda e:errors.append(str(e)))
   fixture="""(()=>{
    const presets=PRESETS;
    let revision=0n,params={...presets.find(p=>p.id==="signature").params},frames=0n;
    const listeners={},events=[];
    const fx={id:"g5c-42",catalogId:"armix.builtin.enhancer.v1",bypassed:false};
    const row={id:"42",fxRackBypassed:false,inserts:[fx]};
    const view={admitted:true,retained:false,logical:false,device:{epoch:"7"},graph:{revision:"9",channels:[row]},raw:{globalFxBypassed:false}};
    const track={id:1,nativeId:"42"};
    const snap=(include=false)=>({instance:"9007199254740993",epoch:"4",revision:String(revision),params:{...params},...(include?{presets}:{}),meter:{frames:String(++frames*64n),peakL:.5,peakR:.25,bypassed:fx.bypassed||row.fxRackBypassed||view.raw.globalFxBypassed}});
    const reply=(name,r,data)=>queueMicrotask(()=>listeners[name]?.({...r,...data}));
    window.fixture={events,fx,row,view,track,params:()=>({...params}),listeners};
    window.__ARMIX_NATIVE_M2__={fxEditorState:()=>view,nativeIdFor:t=>t.nativeId,
     consumeAction(t,action,b){if(action!=="slotPower"||b.closest().dataset.insertId!==fx.id)throw Error("wrong power route");events.push({action});setTimeout(()=>{fx.bypassed=!fx.bypassed;},30);return true;}};
    window.__JUCE__={backend:{addEventListener:(name,fn)=>{listeners[name]=fn;},
     emitEvent:(event,r)=>{events.push(r);if(event!=="arMixAction")throw Error("unexpected event");
      if(r.action==="nativeEnhancerSnapshot")reply("arMixBuiltinEnhancerSnapshot",r,{ok:true,snapshot:snap(r.includePresets)});
      else if(r.action==="nativeEnhancerSet"){
       const c=r.command;
       if(c.instance!=="9007199254740993"||c.epoch!=="4"||c.baseRevision!==String(revision)||Object.hasOwn(c.params,"enabled"))throw Error("bad native command");
       reply("arMixBuiltinEnhancerQueue",r,{ok:true});
       setTimeout(()=>{params={...c.params};revision++;reply("arMixBuiltinEnhancerAck",r,{ok:true,snapshot:snap()});},40);
      }
     }}};
   })();""".replace("PRESETS",json.dumps(manifest["presets"]))
   page.add_init_script(fixture)
   page.goto(f"http://127.0.0.1:{server.server_port}/index.html")
   page.wait_for_function("!!window.ArSonMixNativeEnhancer")
   assert page.evaluate("ArSonMixNativeEnhancer.open(fixture.track,0)")
   host=page.locator("#mxNativeEnhancerHost")
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').shadowRoot.querySelector('#amount output')?.textContent==='65%'")
   page.evaluate("document.fonts.ready")
   assert host.locator("#meter-level").inner_text()=="−6.0 dBFS"
   assert host.locator(".unit").evaluate("(e)=>e.dataset.enabled==='true'")
   assert page.evaluate("getComputedStyle(document.getElementById('mixer')).width==='100px'")
   assert host.locator(".led-segment").count()==126
   def chrome(state,color):
    power=host.locator("#power")
    assert power.get_attribute("data-fx-state")==state
    assert power.is_disabled()==(state in ("rack-off","unknown"))
    assert power.evaluate("(e)=>{const s=getComputedStyle(e);return [s.width,s.height,s.color,s.opacity]}")==["24px","24px",color,"1"]
    assert power.evaluate("(e)=>getComputedStyle(e).backgroundImage.startsWith('linear-gradient')")
   # Shared approved caption optical palette; preserve sizing and state assertions.
   chrome("on","rgb(82, 255, 120)")
   assert host.locator(".armix-fx-caption-pair").evaluate("(g)=>{const a=g.querySelector('#power').getBoundingClientRect(),b=g.querySelector('#close').getBoundingClientRect();return Math.abs(b.left-a.right-4)<.6&&Math.abs(g.getBoundingClientRect().width-52)<.6&&a.width===24&&b.width===24}")
   assert host.locator("#close").evaluate("(e)=>{const s=getComputedStyle(e),p=getComputedStyle(e,'::after');return s.width==='24px'&&s.height==='24px'&&s.fontSize==='0px'&&p.backgroundImage.includes('data:image/svg+xml')}")
   assert host.locator(".signature-wordmark").evaluate("(e)=>{const b=e.getBoundingClientRect(),p=e.closest('.head').querySelector('.preset').getBoundingClientRect(),h=e.closest('.head').getBoundingClientRect(),v=e.viewBox.baseVal,g=e.querySelector('g').getBBox();return e.getAttribute('aria-label')==='Enhancer'&&e.querySelectorAll('path').length===8&&b.width>75&&b.height<=45&&b.right<=p.left&&b.top>=h.top&&b.bottom<=h.bottom&&g.x>=v.x&&g.y>=v.y&&g.x+g.width<=v.x+v.width&&g.y+g.height<=v.y+v.height&&getComputedStyle(e.querySelector('path')).fill.includes('enhancer-signature-gold')}")
   host.locator(".unit").screenshot(path=str(root/"native-signature.png"))
   host.locator("#amount button").press("End")
   page.wait_for_function("fixture.params().amount===1")
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').shadowRoot.querySelector('#amount output')?.textContent==='100%'")
   host.locator("#power").click()
   # No optimistic blackout before canonical graph readback.
   page.wait_for_function("fixture.fx.bypassed===true")
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').shadowRoot.querySelector('.unit').dataset.enabled==='false'")
   chrome("off","rgb(255, 165, 60)")
   assert host.locator(".read").first.evaluate("(e)=>getComputedStyle(e).visibility==='hidden'")
   assert host.locator("#meter-l").evaluate("(e)=>getComputedStyle(e).visibility==='hidden'")
   assert host.locator(".tube-light").first.evaluate("(e)=>getComputedStyle(e).opacity==='0'")
   host.locator("#power").click()
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').shadowRoot.querySelector('.unit').dataset.enabled==='true'")
   assert host.locator("#amount output").inner_text()=="100%"
   page.evaluate("fixture.row.fxRackBypassed=true;ArSonMixNativeEnhancer.refreshPower()")
   assert host.locator(".unit").evaluate("(e)=>e.dataset.enabled==='false'")
   assert host.locator("#power").is_disabled()
   chrome("rack-off","rgb(255, 165, 60)")
   page.evaluate("fixture.row.fxRackBypassed=false;ArSonMixNativeEnhancer.refreshPower()")
   assert host.locator(".unit").evaluate("(e)=>e.dataset.enabled==='true'")
   # Changing unrelated graph revision must not reset the same exact insert.
   page.evaluate("fixture.view.graph.revision='10'")
   page.wait_for_timeout(120)
   assert host.locator("#amount output").inner_text()=="100%"
   # Close is view-only and cancels polling.
   host.locator("#close").click();assert host.is_hidden()
   before=page.evaluate("fixture.events.length")
   page.wait_for_timeout(180);assert page.evaluate("fixture.events.length")==before
   assert page.evaluate("ArSonMixNativeEnhancer.open(fixture.track,0)")
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').shadowRoot.querySelector('#amount output')?.textContent==='100%'")
   page.evaluate("fixture.fx.id='g5c-43'")
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').hidden")
   # A saved logical workspace has no physical owner or PCM meter.
   page.evaluate("""()=>{const f=fixture;f.view.admitted=false;f.view.logical=true;f.view.workspaceToken="saved-workspace";f.view.device.epoch="0";f.fx.id="logical:workspace:10:42:0";let amount=f.params().amount,rev=0;const hash=()=>String(rev+1).repeat(64);window.__JUCE__.backend.emitEvent=(event,r)=>{f.events.push(r);if(r.deviceEpoch!=="0"||r.workspaceToken!=="saved-workspace")throw Error("wrong logical authority");const snapshot={instance:"42",epoch:"10",revision:String(rev),params:{...f.params(),amount},stateHash:hash(),...(r.includePresets?{presets:PRESETS}: {})};if(r.action==="nativeEnhancerSet"){if(r.command.stateHash!==hash()||r.command.instance!=="42"||r.command.epoch!=="10"||r.command.baseRevision!==String(rev))throw Error("stale logical state");amount=r.command.params.amount;rev++;snapshot.params.amount=amount;snapshot.revision=String(rev);snapshot.stateHash=hash();}queueMicrotask(()=>f.listeners[r.action==="nativeEnhancerSet"?"arMixBuiltinEnhancerAck":"arMixBuiltinEnhancerSnapshot"]({...r,ok:true,snapshot}));};}""".replace("PRESETS",json.dumps(manifest["presets"])))
   assert page.evaluate("ArSonMixNativeEnhancer.open(fixture.track,0)")
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').shadowRoot.querySelector('#amount output')?.textContent==='100%'")
   host.locator("#amount button").press("Home")
   page.wait_for_function("document.getElementById('mxNativeEnhancerHost').shadowRoot.querySelector('#amount output')?.textContent==='0%'")
   page.wait_for_function("fixture.events.some(e=>e.action==='nativeEnhancerSet'&&e.workspaceToken==='saved-workspace')")
   before=page.evaluate("fixture.events.length");page.wait_for_timeout(180);assert page.evaluate("fixture.events.length")==before
   host.locator("#close").click();assert host.is_hidden()
   assert not errors,errors
   browser.close()
 finally:server.shutdown()
print("PASS native V6 resource/transport fixture: exact identity, ACK, PCM meter packet, slot/rack blackout, close/reopen, graph revision and stale owner")
