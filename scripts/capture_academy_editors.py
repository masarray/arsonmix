"""Import two public product GUI images from existing scoped JUCE test artifacts
and render the pinned ArSonEQ upstream visual fixture. No native build or PCM.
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
    for artifact,filename,slug,sha in (
        (14887556932,"ArSonMix_Vocal_Reverb_Native_MIX_100.png","reverb-sis","be4fe3a40dada73e0c92e8ab93c465ca563afe4e"),
        (15116869327,"vocal-delay-singer.png","vocal-delay-v2","9fa6c49f4ec296228ee1533ead5bfdd44dd2e1e8")):
        archive=tmp/(str(artifact)+".zip")
        with archive.open("wb") as f:
            subprocess.run(["gh","api","repos/masarray/arsonmix/actions/artifacts/"+str(artifact)+"/zip"],stdout=f,check=True)
        with zipfile.ZipFile(archive) as z:
            matches=[n for n in z.namelist() if Path(n).name==filename]
            assert len(matches)==1
            capture(slug,z.read(matches[0]),sha,"actual JUCE component test snapshot; historical source")
    eq=ROOT/"academy-upstream-eq"
    assert subprocess.check_output(["git","-C",str(eq),"rev-parse","HEAD"],text=True).strip()=="1f9513d75faea306e06bafd7b68119d4b8bef276"
    subprocess.run(["node","WebUI/visual-qa.cjs"],cwd=eq,check=True)
    with sync_playwright() as pw:
        browser=pw.chromium.launch(headless=True)
        page=browser.new_page(viewport={"width":900,"height":535},device_scale_factor=1)
        errors=[]
        page.on("pageerror",lambda e:errors.append(str(e)))
        page.goto((eq/"WebUI/visual-qa.generated.html").as_uri())
        page.wait_for_function("document.querySelectorAll('.band-chip').length>0")
        page.wait_for_timeout(500)
        assert not errors,errors
        capture("arson-eq",page.screenshot(),"1f9513d75faea306e06bafd7b68119d4b8bef276","pinned upstream actual editor fixture; synthetic graph")
        browser.close()
