# SPDX-License-Identifier: AGPL-3.0-only
"""Original deterministic synthetic musical study + EBU R128 measured A/B.
Not a recording, not ASKp audio, not subjective listening evidence."""
import argparse, array, json, math, pathlib, random, subprocess, re, sys
P=argparse.ArgumentParser();P.add_argument("--renderer",required=True);P.add_argument("--out",required=True);P.add_argument("--input",help="Optional authorized audio; first 30s");a=P.parse_args()
out=pathlib.Path(a.out);out.mkdir(parents=True,exist_ok=True)
def ff(*args):return subprocess.run(["ffmpeg","-hide_banner","-nostdin","-y",*map(str,args)],check=True,capture_output=True,text=True).stderr
def rawargs(path):return ["-f","f32le","-ar","48000","-ac","2","-i",path]
dry=out/"dry.f32"
if a.input: ff("-i",a.input,"-t","30","-ar","48000","-ac","2","-f","f32le",dry)
else:
 r=random.Random(7321); fs=48000; data=array.array("f")
 chords=[(130.81,164.81,196),(110,130.81,164.81),(87.31,110,130.81),(98,123.47,146.83)]
 for i in range(fs*12):
  t=i/fs; beat=t*2; phase=beat%1/2; bar=int(t//3)%4
  kick=.35*math.exp(-phase*29)*math.sin(2*math.pi*(49*phase+35*(1-math.exp(-phase*28))/28))
  n=r.uniform(-1,1); hat=.045*n*math.exp(-(t%0.25)*65)
  sn=.09*n*math.exp(-phase*34) if int(beat)%2 else 0
  f=chords[bar][0]/2; note=t%0.5; bass=.18*math.sin(2*math.pi*f*t)*min(1,note*120)*math.exp(-note*.9)
  ml=mr=0
  for j,f0 in enumerate(chords[bar]):
   e=min(1,(t%3)*12)*min(1,(3-t%3)*12); pl=math.exp(-(t%0.75)*2.7)
   v=.045*(math.sin(2*math.pi*f0*t)+.33*math.sin(2*math.pi*2*f0*t))*e*pl
   ml+=v*(1.2-j*.23);mr+=v*(.74+j*.23)
  f0=196 if bar%2==0 else 220; syll=t%0.75; env=math.sin(math.pi*min(1,syll/.70))**2
  voice=.045*env*sum(math.sin(2*math.pi*f0*k*t+0.08*math.sin(2*math.pi*5*t))/k for k in range(1,6))
  centre=kick+bass+voice+sn; data.extend((centre+ml+hat,centre+mr-hat*.45))
 if sys.byteorder!="little":data.byteswap()
 dry.write_bytes(data.tobytes())
def measure(path):
 log=ff(*rawargs(path),"-af","loudnorm=I=-23:TP=-1:LRA=7:print_format=json","-f","null","-")
 m=json.loads(re.findall(r'\{\s*"input_i".*?\}',log,re.S)[-1])
 return {k:float(m[k]) for k in ("input_i","input_tp","input_lra")}
paths={"dry":dry}
for preset in ["signature","warm","open","punch","vocal","mixbus"]:
 p=out/(preset+".f32");subprocess.run([a.renderer,str(dry),str(p),preset],check=True);paths[preset]=p
metrics={k:measure(v) for k,v in paths.items()}
target=min(x["input_i"] for x in metrics.values())
common=min(0.,-1-max(x["input_tp"] for x in metrics.values()))
for k,p in paths.items():
 # Unmatched common attenuation preserves real lift; matched uses offline scalar only.
 for suffix,gain in [("raw",common),("matched",target-metrics[k]["input_i"]+common)]:
  ff(*rawargs(p),"-af",f"volume={gain:.5f}dB","-c:a","pcm_s24le",out/f"{k}-{suffix}.wav")
 for v in [p]:v.unlink()
# Independently remeasure final matched WAV, not just calculated gain.
matched={}
for k in paths:
 log=ff("-i",out/f"{k}-matched.wav","-af","loudnorm=I=-23:TP=-1:LRA=7:print_format=json","-f","null","-")
 m=json.loads(re.findall(r'\{\s*"input_i".*?\}',log,re.S)[-1])
 matched[k]={x:float(m[x]) for x in ("input_i","input_tp","input_lra")}
assert max(abs(v["input_i"]-(target+common)) for v in matched.values())<=.10,matched
(out/"measurements.json").write_text(json.dumps({"fixture":"authorized input" if a.input else "original synthetic instrumental/formant study","target_lufs_before_common_trim":target,"common_trim_db":common,"measurement":metrics,"matched_remeasured":matched,"note":"EBU R128 via ffmpeg; offline scalar matching only; listening NOT assessed"},indent=2))
print(json.dumps(metrics,indent=2))
