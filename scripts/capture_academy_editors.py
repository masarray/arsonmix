"""Render the pinned ArSonEQ upstream visual fixture. No native build or PCM.
All binary logs are public product screenshots, not secret/user data.
"""
import base64, hashlib, io, json, os, subprocess, sys, tempfile, zipfile
from pathlib import Path
from PIL import Image
from playwright.sync_api import sync_playwright
ROOT=Path(__file__).resolve().parents[1]
def capture(slug, data, source, mode):
    target=ROOT/"academy-capture-output";target.mkdir(exist_ok=True)
    dest=target/(slug+".jpg")
    with Image.open(io.BytesIO(data)) as im:
        im.convert("RGB").save(dest,format="JPEG",quality=88,optimize=True)
        w,h=im.size
    raw=dest.read_bytes()
    assert 12000<len(raw)<350000 and w>=400 and h>=200
    print("ACADEMY_CAPTURE_META "+json.dumps({"slug":slug,"width":w,"height":h,"sha256":hashlib.sha256(raw).hexdigest(),"bytes":len(raw),"sourceCommit":source,"mode":mode}),flush=True)
    encoded=base64.b64encode(raw).decode()
    for i in range(0,len(encoded),3000):
        print("ACADEMY_CAPTURE_DATA "+slug+" "+encoded[i:i+3000],flush=True)
    print("ACADEMY_CAPTURE_END "+slug,flush=True)

with tempfile.TemporaryDirectory(prefix="academy-media-") as directory:
    tmp=Path(directory)
    eq=ROOT/"academy-upstream-eq"
    assert subprocess.check_output(["git","-C",str(eq),"rev-parse","HEAD"],text=True).strip()=="1f9513d75faea306e06bafd7b68119d4b8bef276"
    subprocess.run(["node","WebUI/visual-qa.cjs"],cwd=eq,check=True)
    with sync_playwright() as pw:
        browser=pw.chromium.launch(headless=True)
        page=browser.new_page(viewport={"width":900,"height":535},device_scale_factor=1)
        errors=[]
        page.on("pageerror",lambda e:errors.append(str(e)))
        page.goto((eq/"WebUI/visual-qa.generated.html").as_uri())
        page.locator(".band-chip").first.wait_for(state="visible",timeout=10000)
        page.wait_for_timeout(500)
        assert not errors,errors
        capture("arson-eq",page.screenshot(),"1f9513d75faea306e06bafd7b68119d4b8bef276","pinned upstream actual editor fixture; synthetic graph")
        browser.close()
