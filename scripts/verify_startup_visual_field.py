"""Exact packaged normal-launch screen evidence on the Windows runner.
Never confuse the updater probe with actual startup. Capture only this app's
visible desktop rectangle, not a desktop-wide recording or a synthetic image.
"""
import ctypes as C
from ctypes import wintypes as W
import hashlib, json, math, os, pathlib, subprocess, sys, time
from PIL import Image, ImageGrab, ImageChops, ImageStat, ImageDraw

u=C.WinDLL("user32",use_last_error=True)
try: u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
except AttributeError: pass
u.GetWindowRect.argtypes=[W.HWND,C.POINTER(W.RECT)]
u.GetWindowThreadProcessId.argtypes=[W.HWND,C.POINTER(W.DWORD)]
u.GetWindowTextW.argtypes=[W.HWND,W.LPWSTR,C.c_int]
u.IsWindowVisible.argtypes=[W.HWND]
u.GetDpiForWindow.argtypes=[W.HWND]
u.GetDpiForWindow.restype=W.UINT
u.GetWindowLongW.argtypes=[W.HWND,C.c_int]
CB=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
root=pathlib.Path(sys.argv[1]).resolve()
out=pathlib.Path(sys.argv[2]).resolve()
out.mkdir(parents=True,exist_ok=True)
manifest=json.loads((root/"BUILD_PROVENANCE.json").read_text(encoding="utf-8-sig"))
exe=root/manifest["executable"]
assert hashlib.sha256(exe.read_bytes()).hexdigest()==manifest["exeSha256"]
assert manifest["sourceCommit"]==os.environ["GITHUB_SHA"]
expected=Image.open("assets/startup/aurora-v3-chassis.png").convert("RGBA")
assert expected.size==(320,320)
target=expected.convert("RGB")
# Compare original static wordmark separately, so meter-only and dark
# background frames cannot pass simply because the dark chassis is dark.
brand=(85,218,235,263)
mask=Image.new("L",(320,320))
d=ImageDraw.Draw(mask);d.ellipse((27,27,293,293),fill=255)
d.rectangle((85,54,143,218),fill=0)
d.rectangle((174,54,231,222),fill=0)
mask=ImageChops.multiply(mask,expected.getchannel("A"))
local=out/"profile-local";roam=out/"profile-roaming"
local.mkdir(exist_ok=True);roam.mkdir(exist_ok=True)
env=os.environ.copy()
for key in ("ARSONMIX_UPDATE_PROBE","ARSONMIX_MULTIBAND_PICKER_PROBE"):env.pop(key,None)
env.update(APPDATA=str(roam),LOCALAPPDATA=str(local),ARSONMIX_PORTABLE_SUPERVISED="1")
receipt=local/"ArSonMix/diagnostics/startup-failure.txt"
def windows(pid):
    rows=[]
    @CB
    def cb(hwnd,lp):
        p=W.DWORD();u.GetWindowThreadProcessId(hwnd,C.byref(p))
        if p.value!=pid or not u.IsWindowVisible(hwnd):return True
        rc=W.RECT()
        if not u.GetWindowRect(hwnd,C.byref(rc)):return True
        box=(rc.left,rc.top,rc.right,rc.bottom)
        if box[2]-box[0]<180 or box[3]-box[1]<180:return True
        buf=C.create_unicode_buffer(512);u.GetWindowTextW(hwnd,buf,len(buf))
        rows.append((hwnd,buf.value,box,max(96,u.GetDpiForWindow(hwnd)),bool(u.GetWindowLongW(hwnd,-20)&8)))
        return True
    u.EnumWindows(cb,0)
    return rows
def snap(row):
    # Coordinates are physical pixels under per-monitor DPI awareness.
    return ImageGrab.grab(bbox=row[2],all_screens=True).convert("RGB")
def metrics(im,dpi):
    w,h=im.size
    n=min(w,h,round(320*dpi/96))
    x=(w-n)//2;y=(h-n)//2
    center=im.crop((x,y,x+n,y+n)).resize((320,320),Image.Resampling.BILINEAR)
    diff=ImageChops.difference(center,target)
    mae=sum(ImageStat.Stat(diff,mask).mean)/3
    a=center.crop(brand).convert("L");b=target.crop(brand).convert("L")
    aa=list(a.getdata());bb=list(b.getdata())
    ma=sum(aa)/len(aa);mb=sum(bb)/len(bb)
    corr=sum((i-ma)*(j-mb) for i,j in zip(aa,bb))/max(1,math.sqrt(sum((i-ma)**2 for i in aa)*sum((j-mb)**2 for j in bb)))
    f=center.crop((184,78,220,218)).convert("L")
    bright=[(i%f.width,i//f.width) for i,v in enumerate(f.getdata()) if v>125]
    cy=sum(p[1] for p in bright)/max(1,len(bright))
    return {"chassisMAE":round(mae,2),"brandCorrelation":round(corr,3),"faderBrightPixels":len(bright),"faderY":round(cy,2)},center
report={"sourceCommit":manifest["sourceCommit"],"exeSha256":manifest["exeSha256"],"mode":"NORMAL_LAUNCH_DESKTOP_CAPTURE","status":"INCONCLUSIVE","frames":[]}
proc=None
start=time.monotonic()
try:
    proc=subprocess.Popen([str(exe)],cwd=root,env=env)
    good=[];final=None;first=None;bad=[];seenSplash=False
    while time.monotonic()-start<40:
        if proc.poll() is not None:break
        rows=windows(proc.pid)
        splash=next((r for r in rows if "loading" in r[1].lower()),None)
        if splash is None:
            splash=next((r for r in rows if r[4] and "native mixer" not in r[1].lower() and (r[2][2]-r[2][0])>=250),None)
        mixer=next((r for r in rows if "native mixer" in r[1].lower()),None)
        elapsed=round((time.monotonic()-start)*1000)
        diag=receipt.read_text(encoding="utf-8",errors="replace") if receipt.exists() else ""
        if splash:
            seenSplash=True
            im=snap(splash)
            v,center=metrics(im,splash[3]);v.update(ms=elapsed,window=splash[1],size=list(im.size))
            report["frames"].append(v)
            # Strict artwork test: static chrome wordmark must correlate
            # and original fader must occupy its own visible slot.
            valid=v["chassisMAE"]<28 and v["brandCorrelation"]>.55 and v["faderBrightPixels"]>130
            if valid:
                good.append(v)
                if first is None:
                    first=elapsed;im.save(out/"01-splash-first.png")
                if len(good)==3:im.save(out/"02-splash-motion.png")
            elif first is None and not bad:
                bad.append(v);im.save(out/"00-unmatched-first.png")
            if "Stage: GUI_READY" in diag and valid:im.save(out/"03-ready-covered.png")
        elif mixer:
            im=snap(mixer)
            std=max(ImageStat.Stat(im.resize((160,120))).stddev)
            if first is not None and std<9:
                im.save(out/"04-black-intermediate.png")
                report["blackIntermediate"]=True
            if "Stage: GUI_READY" in diag and std>=9:
                final=elapsed
                im.save(out/"05-first-mixer.png")
                # One later sample checks the window stays rendered.
                time.sleep(.35)
                rows2=windows(proc.pid)
                m2=next((r for r in rows2 if "native mixer" in r[1].lower()),None)
                if m2:snap(m2).save(out/"06-mixer-settled.png")
                break
        time.sleep(.055)
    report["diagnostic"]=receipt.read_text(encoding="utf-8",errors="replace") if receipt.exists() else ""
    report.update(goodFrames=len(good),firstArtworkMs=first,firstMixerMs=final,seenSplash=seenSplash)
    report["faderTravelPx"]=round(max((v["faderY"] for v in good),default=0)-min((v["faderY"] for v in good),default=0),2)
    if not seenSplash:report["status"]="INCONCLUSIVE_NO_VISIBLE_SPLASH"
    elif len(good)<2:report["status"]="FAIL_ARTWORK_NOT_OBSERVED"
    elif final is None:report["status"]="FAIL_MIXER_NOT_OBSERVED"
    elif report.get("blackIntermediate"):report["status"]="FAIL_BLACK_INTERMEDIATE"
    elif report["faderTravelPx"]<1:report["status"]="INCONCLUSIVE_MOTION_NOT_OBSERVED"
    else:report["status"]="PASS_ARTWORK_AND_VISIBLE_HANDOFF"
except Exception as exc:
    report["error"]=repr(exc)
finally:
    if proc and proc.poll() is None:
        proc.terminate()
        try:proc.wait(timeout=5)
        except subprocess.TimeoutExpired:proc.kill();proc.wait()
    (out/"startup-visual.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
    # Delete isolated profile data. Only app rectangle PNGs + receipt are uploaded.
    import shutil
    shutil.rmtree(local,ignore_errors=True);shutil.rmtree(roam,ignore_errors=True)
print("STARTUP_VISUAL",report["status"],"frames",report.get("goodFrames",0))
sys.exit(0 if report["status"]=="PASS_ARTWORK_AND_VISIBLE_HANDOFF" else 1)
