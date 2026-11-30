# SPDX-License-Identifier: AGPL-3.0-only
import argparse, functools, http.server, pathlib, threading
from playwright.sync_api import sync_playwright
p=argparse.ArgumentParser();p.add_argument("directory");a=p.parse_args();root=pathlib.Path(a.directory)
server=http.server.ThreadingHTTPServer(("127.0.0.1",0),functools.partial(http.server.SimpleHTTPRequestHandler,directory=str(root)))
threading.Thread(target=server.serve_forever,daemon=True).start()
with sync_playwright() as pw:
 browser=pw.chromium.launch(headless=True,args=["--no-sandbox"])
 for scale in [1,1.25,1.5]:
  page=browser.new_page(viewport={"width":860,"height":380},device_scale_factor=scale)
  errs=[];page.on("pageerror",lambda e:errs.append(str(e)))
  page.goto(f"http://127.0.0.1:{server.server_port}/index.html");page.get_by_role("slider",name="ENHANCE").wait_for()
  page.wait_for_function("document.querySelector('#amount output').textContent==='65%'")
  page.evaluate("document.fonts.ready")
  assert page.evaluate("Array.from(document.fonts).some(f=>f.family==='Inter'&&f.status==='loaded')")
  assert page.locator(".dial-label").first.evaluate("(e)=>getComputedStyle(e).fontFamily.startsWith('Inter')&&Number(getComputedStyle(e).fontWeight)===600")
  assert page.evaluate("Array.from(document.fonts).some(f=>f.family.replaceAll('\\"','')==='Enhancer Digital'&&f.status==='loaded')")
  assert page.locator("#amount output").evaluate("(e)=>getComputedStyle(e).fontFamily.includes('Enhancer Digital')&&getComputedStyle(e).fontWeight==='400'")
  assert page.locator("#meter-level").evaluate("(e)=>getComputedStyle(e).fontFamily.includes('Enhancer Digital')")
  assert page.locator("#trimDb output").evaluate("(e)=>getComputedStyle(e).fontFamily.includes('Enhancer Digital')")
  assert page.locator(".face").evaluate("(e)=>getComputedStyle(e).backgroundImage.includes('brushed-metal.jpg')")
  assert page.locator("#power").evaluate("(e)=>e.getBoundingClientRect().width===26&&e.getBoundingClientRect().height===24")
  assert page.locator("#close").evaluate("(e)=>e.getBoundingClientRect().width===24&&e.getBoundingClientRect().height===24")
  assert page.locator("#meter-l").evaluate("(e)=>e.style.getPropertyValue('--lit')==='80%'&&getComputedStyle(e).backgroundImage.includes('linear-gradient')")
  assert page.locator("#amount img").evaluate("(e)=>e.complete&&e.naturalWidth>0")
  assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
  page.wait_for_function("document.querySelector('#tube-module').dataset.hot==='true' && Number(getComputedStyle(document.querySelector('.tube-heat')).opacity)===1")
  assert page.locator(".led-body").first.evaluate("(e)=>getComputedStyle(e).stroke==='rgb(44, 168, 247)'")
  assert page.locator("#amount .knob-body").evaluate("(e)=>getComputedStyle(e).boxShadow.split('rgb').length>=4")
  # Ring endpoint, pointer angle, and readout derive from one normalized value.
  def check_arc(value):
   result=page.locator("#amount button").evaluate("""(e,v)=>{
     const arc=e.querySelector('.arc'),p=arc.querySelector('.led-core'), f=v/100;
     const pt=p.getPointAtLength(p.getTotalLength()*f), a=(-135+270*f)*Math.PI/180;
     return Math.abs(parseFloat(e.style.getPropertyValue('--angle'))-(-135+270*f))<.001 &&
      Math.abs(parseFloat(arc.getAttribute('stroke-dasharray'))-v)<.001 &&
      Math.hypot(pt.x-(50+43*Math.sin(a)),pt.y-(50-43*Math.cos(a)))<.12 &&
      Number(getComputedStyle(arc).opacity)===(v===0?0:1)
    }""",value)
   assert result, f"arc alignment at {value}"
  check_arc(65)
  # Actual bounds, not just declared CSS: one common mechanical centerline.
  assert page.evaluate("""()=>{
    const c=e=>{const r=e.getBoundingClientRect();return r.top+r.height/2};
    const a=c(document.querySelector('#amount .knob'));
    return [...document.querySelectorAll('.tone .knob,.tube-pair')].every(e=>Math.abs(c(e)-a)<1.5)
  }""")
  assert page.evaluate("""()=>{
    const a=document.querySelector('#power').getBoundingClientRect(),b=document.querySelector('#close').getBoundingClientRect();
    return Math.abs(b.left-a.right-10)<.5&&Math.abs(a.top-b.top)<.5
  }""")
  assert page.evaluate("""()=>{
    const b=s=>document.querySelector(s).getBoundingClientRect();
    return b('.tube-module').right<=b('.tone').left+.5 &&
      b('.tone').right<=b('.main-control').left+.5 &&
      b('.main-control').right<=b('.output').left+.5;
  }""")
  assert page.locator(".unit").inner_text().count("ARSONMIX")==1
  assert all(x not in page.locator(".unit").inner_text() for x in ["DEMO","DESIGN PREVIEW","SMART PROTECT","ZERO ADDED LATENCY","ArSonMix"])
  assert page.locator(".lcd-recess").count()==6
  assert page.locator(".meter-recess .meter-glass .meter-box").count()==1
  assert page.evaluate("""()=>[...document.querySelectorAll('.lcd-recess,.meter-recess')].every(e=>{
    const g=e.firstElementChild,r=e.getBoundingClientRect(),s=g.getBoundingClientRect();
    return s.left-r.left>=3&&r.right-s.right>=3&&getComputedStyle(g,'::after').pointerEvents==='none'&&getComputedStyle(g,'::after').backgroundImage==='none';
  })""")
  assert page.locator("#bypass-shade").is_hidden()
  page.locator("#power").click()
  page.wait_for_function("document.querySelector('#power').dataset.fxState==='off'&&document.querySelector('#tube-module').dataset.hot==='false'")
  assert page.locator("#amount output").text_content()=="65%"
  assert page.locator("#bypass-shade").is_visible() and page.locator("#bypass-shade").inner_text()=="BYPASSED"
  assert page.locator("#bypass-shade").evaluate("(e)=>getComputedStyle(e).fontSize==='51px'&&getComputedStyle(e).backgroundColor==='rgba(3, 6, 10, 0.72)'&&getComputedStyle(e).pointerEvents==='none'")
  page.wait_for_function("Number(getComputedStyle(document.querySelector('.tube-heat')).opacity)===0")
  page.locator(".unit").screenshot(path=str(root/f"enhancer-off-{int(scale*100)}dpi.png"))
  page.locator("#power").click()
  page.wait_for_function("document.querySelector('#power').dataset.fxState==='on'&&Number(getComputedStyle(document.querySelector('.tube-heat')).opacity)===1")
  assert page.locator("#bypass-shade").is_hidden()
  page.locator(".unit").screenshot(path=str(root/f"enhancer-{int(scale*100)}dpi.png"))
  knob=page.get_by_role("slider",name="ENHANCE");knob.focus();knob.press("ArrowUp")
  page.wait_for_function("document.querySelector('#amount output').textContent==='70%'")
  page.locator("#preset").select_option("warm");page.wait_for_function("document.querySelector('#amount output').textContent==='72%'")
  page.locator("#smart").click();page.wait_for_function("document.querySelector('#smart').getAttribute('aria-pressed')==='false'")
  knob.press("Home");page.wait_for_function("document.querySelector('#amount output').textContent==='0%'")
  check_arc(0)
  page.wait_for_function("document.querySelector('#tube-module').dataset.hot==='false'")
  knob.press("End");page.wait_for_function("document.querySelector('#amount output').textContent==='100%'");check_arc(100)
  page.wait_for_function("document.querySelector('#tube-module').dataset.hot==='true'")
  knob.press("Home");page.wait_for_function("document.querySelector('#amount output').textContent==='0%'")
  for _ in range(10): knob.press("ArrowUp")
  page.wait_for_function("document.querySelector('#amount output').textContent==='50%'");check_arc(50)
  knob.press("Home");page.wait_for_function("document.querySelector('#amount output').textContent==='0%'")
  box=knob.bounding_box();page.mouse.move(box["x"]+box["width"]/2,box["y"]+box["height"]/2);page.mouse.down();page.mouse.move(box["x"]+box["width"]/2,box["y"]+box["height"]/2-60,steps=5);page.mouse.up()
  page.wait_for_function("Number(document.querySelector('#amount button').getAttribute('aria-valuenow'))>0")
  page.locator("#close").click()
  assert page.locator(".unit").is_hidden() and page.locator("#closed-preview").is_visible()
  assert page.locator("#reopen").evaluate("(e)=>document.activeElement===e")
  assert not errs,errs
  page.close()
 # Check the transition widths, not only ideal desktop and narrow endpoints.
 for width in [640,800,841]:
  page=browser.new_page(viewport={"width":width,"height":550},reduced_motion="reduce")
  page.goto(f"http://127.0.0.1:{server.server_port}/index.html")
  page.get_by_role("slider",name="ENHANCE").wait_for()
  page.wait_for_function("document.querySelector('#amount output').textContent==='65%'")
  assert page.evaluate("""()=>{
    const nodes=[...document.querySelectorAll('.tone .knob')],r=nodes.map(e=>e.getBoundingClientRect()),t=document.querySelector('.tone').getBoundingClientRect();
    return r[0].left>=t.left&&r.at(-1).right<=t.right&&r.every((x,i)=>!i||x.left>=r[i-1].right)&&document.documentElement.scrollWidth<=innerWidth;
  }"""), f"rotary overlap at {width}"
  page.close()
 # Narrow viewport visual layout and no perpetual animation.
 page=browser.new_page(viewport={"width":400,"height":650},reduced_motion="reduce")
 page.goto(f"http://127.0.0.1:{server.server_port}/index.html")
 page.get_by_role("slider",name="ENHANCE").wait_for()
 page.wait_for_function("document.querySelector('#tube-module').dataset.hot==='true'")
 assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
 assert page.evaluate("document.getAnimations().length===0")
 page.locator(".unit").screenshot(path=str(root/"enhancer-compact.png"))
 page.close()
 browser.close()
server.shutdown()
print("PASS isolated GUI: canonical Power/Close geometry and lifecycle, loaded Inter bold, brushed asset, canonical BYPASSED shade, aligned instrument centers, 10px chrome gap, right master, local digital font, clean glass, recessed glass and illustrative meter, LED/pointer 0/50/65/100 alignment, depth layers, accepted-state heater, reduced motion, transition widths 640/800/841 and compact viewport, PNG material, preset/keyboard/drag/toggle, 100/125/150% DPR. Local simulated control only.")
