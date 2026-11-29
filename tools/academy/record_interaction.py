"""Record real interaction in the official assembled Chromium preview.
This is browser UI practice, NOT native device, PCM or installed app evidence.
"""
import json
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
import subprocess
import sys
import time
from playwright.sync_api import sync_playwright

ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/"academy-interaction-output"
OUT.mkdir(exist_ok=True)
class Handler(SimpleHTTPRequestHandler):
    def log_message(self,*args): pass
server=ThreadingHTTPServer(("127.0.0.1",0),partial(Handler,directory=str(ROOT/"dist-pages")))
thread=Thread(target=server.serve_forever,daemon=True)
thread.start()
chapters=[]
try:
    with sync_playwright() as pw:
        browser=pw.chromium.launch(headless=True)
        context=browser.new_context(viewport={"width":1680,"height":900},device_scale_factor=1,
                                    record_video_dir=str(OUT/"raw"),record_video_size={"width":1280,"height":686})
        page=context.new_page()
        start=time.monotonic()
        errors=[]
        page.on("pageerror",lambda e:errors.append(str(e)))
        def chapter(key):
            chapters.append({"key":key,"start":round(time.monotonic()-start,3)})
        chapter("preview")
        page.goto(f"http://127.0.0.1:{server.server_port}/preview/")
        page.wait_for_selector('#tracks .strip[data-id="1"]')
        page.evaluate("document.fonts.ready")
        page.wait_for_timeout(2800)
        chapter("wire")
        page.locator('.section-rail [data-section="send"]').click()
        assert not page.locator(".console-body").evaluate("e=>e.classList.contains('collapsed-send')")
        page.wait_for_timeout(2200)
        chapter("patch")
        src=page.locator('#tracks .strip[data-id="8"] .wire-node-out')
        dest=page.locator('#tracks .strip[data-id="3"] .wire-node-in')
        def center(el):
            b=el.bounding_box()
            assert b and b["width"]>0 and b["height"]>0
            return b["x"]+b["width"]/2,b["y"]+b["height"]/2
        x0,y0=center(src);x1,y1=center(dest)
        page.mouse.move(x0,y0);page.mouse.down()
        page.mouse.move((x0+x1)/2,(y0+y1)/2,steps=12)
        assert page.locator("#wireLayer .wire-drag-line").count()>=2
        page.wait_for_timeout(700)
        page.mouse.move(x1,y1,steps=14);page.mouse.up()
        assert page.locator('#tracks .strip[data-id="3"] .wire-node-in.is-linked').count()==1
        assert page.locator('#tracks .strip[data-id="3"] .wire-gain').count()==1
        page.wait_for_timeout(3500)
        chapter("mute")
        mute=page.locator('#tracks .strip[data-id="1"] .mx-hw-key[data-hw-kind="mute"]')
        assert mute.get_attribute("aria-pressed")=="false"
        mute.click()
        assert mute.get_attribute("aria-pressed")=="true"
        page.wait_for_timeout(3000)
        mute.click()
        assert mute.get_attribute("aria-pressed")=="false"
        page.wait_for_timeout(1800)
        assert not errors,errors
        raw=page.video.path()
        context.close()
        browser.close()
finally:
    server.shutdown()
# Retain real screen frames; encode only to reduce download size.
video=OUT/"wire-practice.webm"
subprocess.run(["ffmpeg","-hide_banner","-loglevel","error","-y","-i",str(raw),
                "-vf","fps=8","-an","-c:v","libvpx-vp9","-crf","39","-b:v","0","-threads","2",str(video)],check=True)
meta=json.loads(subprocess.check_output(["ffprobe","-v","error","-show_entries","format=duration,size:stream=width,height","-of","json",str(video)],text=True))
duration=float(meta["format"]["duration"])
assert 10<duration<60 and len(chapters)==4
for i,ch in enumerate(chapters):
    ch["end"]=chapters[i+1]["start"] if i+1<len(chapters) else duration
    assert ch["start"]<ch["end"]<=duration+.5
print("ACADEMY_INTERACTION_PASS "+json.dumps({"chapters":chapters,"duration":duration,"width":meta["streams"][0]["width"],"height":meta["streams"][0]["height"]}),flush=True)
subprocess.run([sys.executable,str(ROOT/"tools/academy/export_media.py"),str(OUT),
                subprocess.check_output(["git","rev-parse","HEAD"],text=True).strip()],check=True)
