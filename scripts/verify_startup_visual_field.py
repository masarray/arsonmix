"""Exact packaged normal-launch screen evidence on the Windows runner.
Never confuse the updater probe with actual startup. Capture only this app's
visible desktop rectangle, not a desktop-wide recording or a synthetic image.
"""
import ctypes as C
from ctypes import wintypes as W
import hashlib, json, math, os, pathlib, re, shutil, subprocess, sys, tempfile, time
import tkinter as tk
from PIL import Image, ImageGrab, ImageChops, ImageStat, ImageDraw

u=C.WinDLL("user32",use_last_error=True)
dwm=C.WinDLL("dwmapi",use_last_error=True)
dwm.DwmGetWindowAttribute.argtypes=[W.HWND,W.DWORD,C.c_void_p,W.DWORD]
dwm.DwmGetWindowAttribute.restype=C.c_long
u.IsIconic.argtypes=[W.HWND]
u.GetSystemMetrics.argtypes=[C.c_int]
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
assert manifest["sourceCommit"]==os.environ.get("ARMIX_VISUAL_EXPECTED_SOURCE",os.environ["GITHUB_SHA"])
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
# An intentionally bright test-owned desktop backdrop makes alpha failures
# observable even on a runner whose original wallpaper happens to be dark.
exterior=Image.new("L",(320,320),255)
ImageDraw.Draw(exterior).ellipse((8,8,312,312),fill=0)
exterior=ImageChops.multiply(exterior,expected.getchannel("A").point(lambda a:255 if a<2 else 0))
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
        cloak=W.DWORD()
        hr=dwm.DwmGetWindowAttribute(hwnd,14,C.byref(cloak),C.sizeof(cloak))
        rows.append((hwnd,buf.value,box,max(96,u.GetDpiForWindow(hwnd)),bool(u.GetWindowLongW(hwnd,-20)&8),cloak.value if hr==0 else None,bool(u.IsIconic(hwnd))))
        return True
    u.EnumWindows(cb,0)
    return rows
def snap(row):
    # Coordinates are physical pixels under per-monitor DPI awareness.
    return ImageGrab.grab(bbox=row[2],all_screens=True,include_layered_windows=True).convert("RGB")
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
report={"sourceCommit":manifest["sourceCommit"],"exeSha256":manifest["exeSha256"],"mode":"NORMAL_LAUNCH_LAYERED_ALPHA_AND_CLOAK_CAPTURE","status":"INCONCLUSIVE","frames":[]}
proc=None
backdrop=None
isolated=None
try:
    # Run a copy of the exact uploaded EXE, never mutate the delivery folder.
    isolated=pathlib.Path(tempfile.mkdtemp(prefix="aurora-normal-launch-",dir=os.environ.get("RUNNER_TEMP")))
    image=isolated/"Image"
    shutil.copytree(root,image)
    launchExe=image/manifest["executable"]
    assert hashlib.sha256(launchExe.read_bytes()).hexdigest()==manifest["exeSha256"]
    backdrop=tk.Tk()
    backdrop.overrideredirect(True)
    # Keep non-topmost runner windows behind the reference surface.
    # The product splash opens above it as a new topmost HWND.
    backdrop.attributes("-topmost",True)
    sw,sh=backdrop.winfo_screenwidth(),backdrop.winfo_screenheight()
    backdrop.geometry(f"{sw}x{sh}+0+0")
    canvas=tk.Canvas(backdrop,highlightthickness=0,bg="#b9c8db")
    canvas.pack(fill="both",expand=True)
    for y in range(0,sh,48):
        for x in range(0,sw,48):
            canvas.create_rectangle(x,y,x+48,y+48,fill=("#b9c8db" if (x//48+y//48)%2 else "#d6adc7"),outline="")
    backdrop.update()
    backdrop.lift()
    backdrop.update()
    time.sleep(.15)
    # Keep full desktop reference only in memory; evidence files are cropped
    # to application rectangles over a test-owned surface.
    desktop=ImageGrab.grab(all_screens=True,include_layered_windows=True).convert("RGB")
    vx,vy=u.GetSystemMetrics(76),u.GetSystemMetrics(77)
    start=time.monotonic()
    proc=subprocess.Popen([str(launchExe)],cwd=image,env=env)
    good=[];final=None;first=None;bad=[];seenSplash=False;alphaPass=0;backdropHidden=False
    while time.monotonic()-start<40:
        if proc.poll() is not None:break
        backdrop.update_idletasks()
        rows=windows(proc.pid)
        splash=next((r for r in rows if "loading" in r[1].lower() and r[5]==0 and not r[6]),None)
        mixers=[r for r in rows if "native mixer" in r[1].lower()]
        mixer=next((r for r in mixers if r[5]==0 and not r[6]),None)
        elapsed=round((time.monotonic()-start)*1000)
        diag=receipt.read_text(encoding="utf-8",errors="replace") if receipt.exists() else ""
        ready="Stage: GUI_READY" in diag
        if any(r[5] is None for r in mixers):report["cloakQueryUnavailable"]=True
        if any(r[5] not in (None,0) for r in mixers):report["observedCloakedMixer"]=True
        if mixer and not backdropHidden:
            # Observe real HWND visibility/cloak before uncovering the mixer.
            backdrop.withdraw()
            backdrop.update()
            backdropHidden=True
        if mixer and not ready:
            if not report.get("prematureMixer"):
                snap(mixer).save(out/"00-premature-mixer.png")
            report["prematureMixer"]=True
        if splash and not backdropHidden:
            seenSplash=True
            im=snap(splash)
            v,center=metrics(im,splash[3])
            expectedSize=max(160,min(640,round(320*splash[3]/96)))
            v["compact"]=abs(im.width-expectedSize)<=4 and abs(im.height-expectedSize)<=4
            l,t,r,b=splash[2]
            behind=desktop.crop((l-vx,t-vy,r-vx,b-vy)).resize((320,320),Image.Resampling.BILINEAR)
            diff=ImageChops.difference(center,behind)
            v["exteriorMAE"]=round(sum(ImageStat.Stat(diff,exterior).mean)/3,2)
            v["referenceExteriorMean"]=round(sum(ImageStat.Stat(behind,exterior).mean)/3,2)
            v.update(ms=elapsed,window=splash[1],size=list(im.size))
            report["frames"].append(v)
            valid=v["chassisMAE"]<28 and v["brandCorrelation"]>.55 and v["faderBrightPixels"]>130
            alphaOK=v["compact"] and v["referenceExteriorMean"]>100 and v["exteriorMAE"]<7
            if not ready:
                if alphaOK:alphaPass+=1
                else:
                    if not report.get("exteriorFailure"):im.save(out/"00-exterior-failure.png")
                    report["exteriorFailure"]=True
            if valid and alphaOK:
                good.append(v)
                if first is None:
                    first=elapsed;im.save(out/"01-splash-first.png")
                if len(good)==3:im.save(out/"02-splash-motion.png")
            elif first is None and not bad:
                bad.append(v);im.save(out/"00-unmatched-first.png")
        if mixer:
            im=snap(mixer)
            # Test areas outside the logo; a centered splash must not make
            # an otherwise empty mixer pass a global image variance check.
            w,h=im.size
            sideA=im.crop((0,0,max(1,w//3),h)).resize((80,120))
            sideB=im.crop((w*2//3,0,w,h)).resize((80,120))
            std=min(max(ImageStat.Stat(sideA).stddev),max(ImageStat.Stat(sideB).stddev))
            if first is not None and std<9:
                if not report.get("blackIntermediate"):im.save(out/"04-black-intermediate.png")
                report["blackIntermediate"]=True
            if ready and std>=9 and not splash:
                final=elapsed
                im.save(out/"05-first-mixer.png")
                time.sleep(.15)
                rows2=windows(proc.pid)
                m2=next((r for r in rows2 if "native mixer" in r[1].lower() and r[5]==0 and not r[6]),None)
                if m2:snap(m2).save(out/"06-mixer-settled.png")
                break
        time.sleep(.045)
    report["diagnostic"]=receipt.read_text(encoding="utf-8",errors="replace") if receipt.exists() else ""
    report.update(goodFrames=len(good),firstArtworkMs=first,firstMixerMs=final,seenSplash=seenSplash,transparentFrames=alphaPass)
    report["faderTravelPx"]=round(max((v["faderY"] for v in good),default=0)-min((v["faderY"] for v in good),default=0),2)
    cadence=re.search(r"frames=(\d+), max_frame_gap_ms=([\d.]+)",report["diagnostic"])
    if cadence:report.update(presentedFrames=int(cadence.group(1)),maxFrameGapMs=float(cadence.group(2)))
    if report.get("prematureMixer"):report["status"]="FAIL_PRE_READY_MIXER_VISIBLE"
    elif report.get("exteriorFailure"):report["status"]="FAIL_NONTRANSPARENT_OR_OVERSIZED_SPLASH"
    elif not seenSplash:report["status"]="INCONCLUSIVE_NO_VISIBLE_SPLASH"
    elif len(good)<2 or alphaPass<2:report["status"]="FAIL_COMPLETE_ALPHA_ARTWORK_NOT_OBSERVED"
    elif final is None:report["status"]="FAIL_MIXER_NOT_OBSERVED"
    elif report.get("blackIntermediate"):report["status"]="FAIL_BLACK_INTERMEDIATE"
    elif report.get("cloakQueryUnavailable") or not report.get("observedCloakedMixer"):report["status"]="INCONCLUSIVE_CLOAK_NOT_OBSERVED"
    elif not cadence or int(cadence.group(1))<2:report["status"]="INCONCLUSIVE_NATIVE_CADENCE"
    elif float(cadence.group(2))>80:report["status"]="FAIL_FRAME_STALL_OVER_80MS"
    elif report["faderTravelPx"]<1:report["status"]="INCONCLUSIVE_MOTION_NOT_OBSERVED"
    else:report["status"]="PASS_COMPACT_ALPHA_ARTWORK_CLOAK_CADENCE_AND_HANDOFF"
except Exception as exc:
    report["error"]=repr(exc)
finally:
    if proc and proc.poll() is None:
        proc.terminate()
        try:proc.wait(timeout=5)
        except subprocess.TimeoutExpired:proc.kill();proc.wait()
    (out/"startup-visual.json").write_text(json.dumps(report,indent=2),encoding="utf-8")
    # Delete isolated profile data. Only app rectangle PNGs + receipt are uploaded.
    if backdrop is not None:backdrop.destroy()
    if isolated is not None:shutil.rmtree(isolated,ignore_errors=True)
    shutil.rmtree(local,ignore_errors=True);shutil.rmtree(roam,ignore_errors=True)
print("STARTUP_VISUAL",report["status"],"frames",report.get("goodFrames",0))
sys.exit(0 if report["status"]=="PASS_COMPACT_ALPHA_ARTWORK_CLOAK_CADENCE_AND_HANDOFF" else 1)
