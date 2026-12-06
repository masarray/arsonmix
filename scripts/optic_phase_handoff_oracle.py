#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Offline falsification on level-matched audition WAVs, NOT runtime or admission.
Usage: python scripts/optic_phase_handoff_oracle.py speaker.zip expression.zip /tmp/optic-pcm output.csv
The analyzer is tools/optic/analyze_m2_pcm.cpp built at the same qualified revision.
No new runtime dependencies. Full-support oracle deliberately exceeds the 32 ms latency budget.
"""
import array
import csv
import io
import math
import pathlib
import subprocess
import sys
import tempfile
import wave
import zipfile
from optic_m2_corpus import RATE, articulation, save_float
from optic_m2_expression import contour

def wav(z, name):
    with wave.open(io.BytesIO(z.read(name))) as w:
        if (w.getnchannels(),w.getsampwidth(),w.getframerate())!=(1,2,RATE):
            raise RuntimeError("unexpected audition format")
        a=array.array("h");a.frombytes(w.readframes(w.getnframes()))
        if sys.byteorder!="little":a.byteswap()
        return [x/32767. for x in a]

def protect(src, centers, lead, tail):
    # Retain baseline within the estimator's support. Causal variant uses
    # only 32ms nominal delay minus 20ms right half of the reference.
    # This is a counterfactual, not an implementable source F0 detector.
    m=bytearray([1])*len(src)
    for i in centers:
        a=max(0,i-lead);b=min(len(m),i+tail)
        m[a:b]=bytes(b-a)
    w=[float(x) for x in m]
    fade=96
    for i in range(1,len(m)):
        if m[i]==m[i-1]:continue
        if m[i]:
            for j in range(min(fade,len(m)-i)):
                w[i+j]*=.5-.5*math.cos(math.pi*j/fade)
        else:
            for j in range(min(fade,i)):
                w[i-min(fade,i)+j]*=.5+.5*math.cos(math.pi*j/fade)
    return w

def evaluate(z, rowkeys, ident, base, current, dry, analyzer, work, kind):
    x=wav(z,dry);a=wav(z,base);b=wav(z,current)
    n=min(len(x),len(a),len(b))//4*4
    x,a,b=x[:n],a[:n],b[:n]
    gain=.5/max(abs(v) for v in x);x=[v*gain for v in x]
    gain=.5/max(abs(v) for v in a);a=[v*gain for v in a];b=[v*gain for v in b]
    raw,wet=work/"source.f32",work/"wet.f32";save_float(raw,x)
    lines=subprocess.check_output([analyzer,str(raw),str(raw),"-12","--trajectory"],text=True,timeout=60)
    centers=[]
    for r in csv.DictReader(io.StringIO(lines)):
        i=round(float(r["time_s"])*RATE)
        if i%960==0 and 65<=float(r["source_hz"])<=900:centers.append(i)
    variants=[("baseline",a),("overlay",b)]
    for name,lead in (("causal_context_proxy",576),("full_support_oracle",2884)):
        weight=protect(x,centers,lead,960)
        variants.append((name,[v+g*(u-v) for v,u,g in zip(a,b,weight)]))
    out=[]
    for name,y in variants:
        save_float(wet,y)
        pitch=subprocess.check_output([analyzer,str(raw),str(wet),"-12"],text=True,timeout=45).strip().split(",")
        if len(pitch)!=7 or pitch[0]!="wide_pcm":raise RuntimeError("pitch analyzer")
        art=articulation(x,y) if kind=="speech" else contour(x,y)
        out.append([kind,ident,name,*pitch[1:6],art[1],art[2]])
    return out

def main():
    speaker,expression,analyzer,output=sys.argv[1:]
    analyzer=str(pathlib.Path(analyzer).resolve())
    rows=[]
    with tempfile.TemporaryDirectory() as tmp:
        work=pathlib.Path(tmp)
        with zipfile.ZipFile(speaker) as z:
            keys={(r["utterance"],r["preset"],r["revision"]):r["file"] for r in csv.DictReader(io.TextIOWrapper(z.open("blind-key.csv")))}
            for u in sorted({k[0] for k in keys}):
                rows.extend(evaluate(z,keys,u,keys[u,"demon","M2u"],keys[u,"demon","current"],keys[u,"dry","source"],analyzer,work,"speech"))
        with zipfile.ZipFile(expression) as z:
            keys={(r["source"],r["character"],r["revision"]):r["file"] for r in csv.DictReader(io.TextIOWrapper(z.open("blind-key.csv")))}
            rows.extend(evaluate(z,keys,"laugh",keys["laugh","demon","M2w"],keys["laugh","demon","current"],keys["laugh","dry","source"],analyzer,work,"laugh"))
    with open(output,"w",newline="") as f:
        w=csv.writer(f);w.writerow(["kind","fixture","variant","voiced","target","original_like","unresolved","max_dry_run","dips","contour_corr"]);w.writerows(rows)
    for name in ("baseline","overlay","causal_context_proxy","full_support_oracle"):
        speech=[r for r in rows if r[0]=="speech" and r[2]==name];laugh=next(r for r in rows if r[0]=="laugh" and r[2]==name)
        print(name,"target",sum(int(r[4]) for r in speech),"mapped dips",sum(r[8] for r in speech),"laugh dips",laugh[8])
if __name__=="__main__":main()
