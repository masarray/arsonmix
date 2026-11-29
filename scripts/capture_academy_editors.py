"""Capture exact approved editor pixels using existing regression fixtures.
JPEG payloads contain public product UI only; never Windows/PCM proof.
"""
from pathlib import Path
import base64, hashlib, json, os, subprocess, sys, tempfile
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
def run(*args,env=None):
    subprocess.run([sys.executable,*map(str,args)],cwd=ROOT,check=True,env=env)
with tempfile.TemporaryDirectory(prefix="academy-capture-") as t:
    tmp=Path(t)
    run("scripts/build_approved_native_gui.py","--out",tmp/"approved")
    run("tests/anti_noiz_approved_chromium_test.py",tmp/"approved")
    run("tests/approved_native_ducker_smoke.py")
    run("tools/de-ezzer/gesture_test.py",env={**os.environ,"DE_EZZER_SCREENSHOT":str(tmp/"de-ezzer.png")})
    for slug,path in (("anti-noiz",tmp/"anti-noiz-operator-pro-1366.png"),("auto-ducker",ROOT/"auto-ducker-native-editor.png"),("de-ezzer",tmp/"de-ezzer.png")):
        dest=tmp/(slug+".jpg")
        with Image.open(path) as im:
            im.convert("RGB").save(dest,format="JPEG",quality=87,optimize=True)
            w,h=im.size
        raw=dest.read_bytes()
        assert 12000<len(raw)<350000 and w>=400 and h>=200
        print("ACADEMY_CAPTURE_META "+json.dumps({"slug":slug,"width":w,"height":h,"sha256":hashlib.sha256(raw).hexdigest(),"bytes":len(raw),"sourceCommit":os.environ["GITHUB_SHA"],"mode":"approved editor Chromium fixture; not Windows/PCM"}),flush=True)
        data=base64.b64encode(raw).decode()
        for i in range(0,len(data),3000):
            print("ACADEMY_CAPTURE_DATA "+slug+" "+data[i:i+3000],flush=True)
        print("ACADEMY_CAPTURE_END "+slug,flush=True)
        target=ROOT/"academy-capture-output";target.mkdir(exist_ok=True)
        (target/dest.name).write_bytes(raw)
