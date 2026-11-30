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
  assert page.locator("#amount img").evaluate("(e)=>e.complete&&e.naturalWidth>0")
  assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
  page.locator(".unit").screenshot(path=str(root/f"enhancer-{int(scale*100)}dpi.png"))
  knob=page.get_by_role("slider",name="ENHANCE");knob.focus();knob.press("ArrowUp")
  page.wait_for_function("document.querySelector('#amount output').textContent==='70%'")
  page.locator("#preset").select_option("warm");page.wait_for_function("document.querySelector('#amount output').textContent==='72%'")
  page.locator("#smart").click();page.wait_for_function("document.querySelector('#smart').getAttribute('aria-pressed')==='false'")
  knob.press("Home");page.wait_for_function("document.querySelector('#amount output').textContent==='0%'")
  box=knob.bounding_box();page.mouse.move(box["x"]+box["width"]/2,box["y"]+box["height"]/2);page.mouse.down();page.mouse.move(box["x"]+box["width"]/2,box["y"]+box["height"]/2-60,steps=5);page.mouse.up()
  page.wait_for_function("Number(document.querySelector('#amount button').getAttribute('aria-valuenow'))>0")
  assert not errs,errs
  page.close()
 browser.close()
server.shutdown()
print("PASS isolated GUI: PNG material loaded, preset/keyboard/drag/toggle, 100/125/150% DPR. Local simulated control only.")
