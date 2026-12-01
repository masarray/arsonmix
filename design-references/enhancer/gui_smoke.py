# SPDX-License-Identifier: AGPL-3.0-only
"""Exact approved V6 assets, accepted-state blackout and interactive editor regression."""
import argparse, functools, hashlib, http.server, pathlib, threading
from playwright.sync_api import sync_playwright
p=argparse.ArgumentParser();p.add_argument("directory");a=p.parse_args();root=pathlib.Path(a.directory)
for name,sha in {"kt88-cold.png":"6071e1157012491342b8b94bf7f0354e015c4c9c","kt88-warm.png":"4d8f57c87640abee254551ae2c71abc05489884e","InterVariable.woff2":"5a8d3e72ad7ffb62af3b146e1b1f54ab5813a212","Doto.woff2":"7c1451be0bd211e66f55c95e1e205ef6354eb063","brushed-metal.jpg":"642ce462ded77fbdd12c0d8dfa423f9a0b2ee215","knob.png":"7bae3ba396c9c952d7e549e7236bf4ece257d147"}.items():
 data=(root/name).read_bytes()
 assert hashlib.sha1(f"blob {len(data)}\0".encode()+data).hexdigest()==sha, name
server=http.server.ThreadingHTTPServer(("127.0.0.1",0),functools.partial(http.server.SimpleHTTPRequestHandler,directory=str(root)))
threading.Thread(target=server.serve_forever,daemon=True).start()
with sync_playwright() as pw:
 browser=pw.chromium.launch(headless=True,args=["--no-sandbox"])
 for width,dpr in [(400,1.5),(640,1.5),(701,1.5),(800,1.5),(891,1.5),(960,1.5),(1100,1),(1100,1.25),(1100,1.5)]:
  page=browser.new_page(viewport={"width":width,"height":700},device_scale_factor=dpr,reduced_motion="reduce")
  errors=[];failures=[];page.on("pageerror",lambda e:errors.append(str(e)));page.on("requestfailed",lambda e:failures.append(e.url))
  page.goto(f"http://127.0.0.1:{server.server_port}/index.html")
  page.wait_for_function("document.querySelector('#amount output')?.textContent==='65%'")
  page.evaluate("document.fonts.ready")
  assert page.locator(".signature-wordmark").evaluate("(e)=>{const b=e.getBoundingClientRect(),p=e.closest('.head').querySelector('.preset').getBoundingClientRect(),h=e.closest('.head').getBoundingClientRect(),v=e.viewBox.baseVal,g=e.querySelector('g').getBBox();return e.getAttribute('aria-label')==='Enhancer'&&e.querySelectorAll('path').length===8&&b.width>75&&b.height<=45&&b.right<=p.left&&b.top>=h.top&&b.bottom<=h.bottom&&g.x>=v.x&&g.y>=v.y&&g.x+g.width<=v.x+v.width&&g.y+g.height<=v.y+v.height&&getComputedStyle(e.querySelector('path')).fill.includes('enhancer-signature-gold')}")
  assert page.evaluate("Array.from(document.fonts).some(f=>f.family==='Inter'&&f.status==='loaded')&&Array.from(document.fonts).some(f=>f.family==='Doto'&&f.status==='loaded')")
  assert page.evaluate("""async()=>{for(const x of ['kt88-cold.png','kt88-warm.png']){const i=new Image();i.src=x;await i.decode();if(!i.naturalWidth)return false}return true}""")
  assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
  assert page.locator(".led-segment").count()==126
  assert page.locator("#amount .lit").count()==14
  assert page.evaluate("""()=>{const r=[...document.querySelectorAll('.tone .knob')].map(e=>e.getBoundingClientRect());return r.every((x,i)=>!i||x.left>=r[i-1].right)}""")
  # The current canonical built-in FX caption owner defines 24px square keys, 4px gap.
  assert page.evaluate("""()=>{const a=document.querySelector('#power').getBoundingClientRect(),b=document.querySelector('#close').getBoundingClientRect(),g=document.querySelector('.armix-fx-caption-pair').getBoundingClientRect();return Math.abs(b.left-a.right-4)<.6&&[a.width,a.height,b.width,b.height].every(v=>Math.abs(v-24)<.6)&&Math.abs(g.width-52)<.6}""")
  def fits():
   assert page.evaluate("""()=>[...document.querySelectorAll('.lcd-recess,.meter-recess')].every(e=>{const r=e.getBoundingClientRect();return [...e.querySelectorAll('output')].every(o=>{const q=document.createRange();q.selectNodeContents(o);const b=q.getBoundingClientRect();return b.left>=r.left-.6&&b.right<=r.right+.6})})""")
  fits()
  values=page.locator(".read").all_text_contents()
  geom=page.locator(".tube-optics").evaluate_all("(es)=>es.map(e=>{const r=e.getBoundingClientRect();return [r.x,r.y,r.width,r.height]})")
  on=page.locator(".tube-light").first.evaluate("(e)=>Number(getComputedStyle(e).opacity)")
  assert .6<on<.8
  if width==1100:page.locator(".unit").screenshot(path=str(root/f"enhancer-{int(dpr*100)}dpi.png"))
  page.locator("#power").click();page.wait_for_function("document.querySelector('.unit').dataset.enabled==='false'")
  assert page.locator("#bypass-shade").is_visible()
  assert page.evaluate("""()=>[...document.querySelectorAll('.read,.level,.vu-scale,.meter-legend,.meter-fill,.meter-peak-hold,.peak-led')].every(e=>getComputedStyle(e).visibility==='hidden')""")
  assert page.evaluate("""()=>[...document.querySelectorAll('.led-segment')].every(e=>getComputedStyle(e).stroke==='rgb(38, 48, 51)'&&getComputedStyle(e).filter==='none')""")
  assert page.evaluate("""()=>[...document.querySelectorAll('.tube-light')].every(e=>Number(getComputedStyle(e).opacity)===0)""")
  assert values==page.locator(".read").all_text_contents()
  if width==1100:page.locator(".unit").screenshot(path=str(root/f"enhancer-off-{int(dpr*100)}dpi.png"))
  page.locator("#power").click();page.wait_for_function("document.querySelector('.unit').dataset.enabled==='true'")
  assert values==page.locator(".read").all_text_contents()
  assert page.locator("#amount output").is_visible() and page.locator("#meter-l").is_visible()
  for key in ["amount","bass","body","detail","width","trimDb"]:
   page.locator(f"#{key} button").press("End")
  page.wait_for_function("document.querySelector('#tube-module').dataset.heater==='1.000'")
  assert page.locator("#amount .lit").count()==21
  assert geom==page.locator(".tube-optics").evaluate_all("(es)=>es.map(e=>{const r=e.getBoundingClientRect();return [r.x,r.y,r.width,r.height]})")
  fits()
  if width==1100 and dpr==1.5:page.locator(".unit").screenshot(path=str(root/"enhancer-max-150dpi.png"))
  page.locator("#trimDb button").press("Home");fits()
  page.locator("#preset").select_option("warm")
  page.wait_for_function("document.querySelector('#amount output').textContent==='72%'")
  page.locator("#amount button").press("Home")
  page.wait_for_function("document.querySelector('#tube-module').dataset.heater==='0.220'")
  assert page.locator("#amount .lit").count()==0
  knob=page.locator("#amount button");box=knob.bounding_box()
  page.mouse.move(box["x"]+box["width"]/2,box["y"]+box["height"]/2);page.mouse.down();page.mouse.move(box["x"]+box["width"]/2,box["y"]+box["height"]/2-45,steps=5);page.mouse.up()
  page.wait_for_function("Number(document.querySelector('#amount button').getAttribute('aria-valuenow'))>0")
  page.locator("#close").click();assert page.locator(".unit").is_hidden() and page.locator("#closed-preview").is_visible()
  assert not errors,errors;assert not failures,failures
  page.close()
 browser.close()
server.shutdown()
print("PASS approved V6 asset hashes, nine viewport/DPR configurations, accepted full blackout and restoration, tube geometry, LCD fit, presets, drag and close")
