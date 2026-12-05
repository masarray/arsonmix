#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""M2s expanded, deterministic speaker-stratified paired evidence.
Offline only, no model downloads or runtime dependencies. Never extract archive paths.
"""
import csv
import hashlib
import math
import pathlib
import random
import subprocess
import sys
import tarfile
import urllib.request
from optic_m2_corpus import RATE, read_clip, save_float, floats, rms, articulation, write_wav

URL="https://www.openslr.org/resources/12/dev-clean.tar.gz"
SHA="76f87d090650617fca0cac8f88b9416e0ebf80350acb97b343a85fa903728ab3"
SIZE=337926286
PRESETS=((0,"banana-crew",6),(1,"chipmunk",12),(12,"demon",-12))

def archive(path):
    h=hashlib.sha256();n=0
    if not path.exists():
        with urllib.request.urlopen(URL,timeout=60) as r,path.open("wb") as f:
            while True:
                b=r.read(1024*1024)
                if not b: break
                n+=len(b)
                if n>SIZE: raise RuntimeError("archive too large")
                h.update(b);f.write(b)
    else:
        with path.open("rb") as f:
            for b in iter(lambda:f.read(1024*1024),b""):
                n+=len(b);h.update(b)
    if n!=SIZE or h.hexdigest()!=SHA: raise RuntimeError("LibriSpeech archive identity mismatch")

def samples(path,work):
    with tarfile.open(path,"r:gz") as t:
        members=t.getmembers()
        meta=next(m for m in members if m.name.endswith("/SPEAKERS.TXT"))
        speakers={}
        for line in t.extractfile(meta).read().decode("utf-8").splitlines():
            p=[x.strip() for x in line.split("|")]
            if len(p)>=5 and p[0].isdigit() and p[2]=="dev-clean": speakers[p[0]]=p[1]
        groups={}
        for m in members:
            parts=pathlib.PurePosixPath(m.name).parts
            if m.isfile() and len(parts)==5 and parts[1]=="dev-clean" and parts[-1].endswith(".flac") and parts[2] in speakers and 16000<m.size<2*1024*1024:
                groups.setdefault(parts[2],[]).append(m)
        ids=[]
        for sex in ("F","M"):
            pool=sorted((i for i in groups if speakers[i]==sex),key=int)
            if len(pool)<4: raise RuntimeError("speaker coverage")
            ids.extend(pool[k*(len(pool)-1)//3] for k in range(4))
        # Select lexicographically, before rendering. Prefer 3–6s utterances
        # using decoded duration only, never DSP success or F0 as selection.
        for sp in ids:
            count=0
            for m in sorted(groups[sp],key=lambda m:m.name):
                name=pathlib.PurePosixPath(m.name).stem
                source=work/"source.flac"
                source.write_bytes(t.extractfile(m).read())
                duration=float(subprocess.check_output(["ffprobe","-v","error","-show_entries","format=duration","-of","default=noprint_wrappers=1:nokey=1",str(source)],text=True,timeout=15))
                if duration<3 or duration>10: continue
                yield sp,speakers[sp],name,source,duration,hashlib.sha256(source.read_bytes()).hexdigest()
                count+=1
                if count==2:break
            if count!=2:raise RuntimeError("insufficient utterances "+sp)

def render(exe,diagnostic,raw,wet,index,shift):
    lines=subprocess.check_output([exe,str(raw),str(RATE),str(index),"5",str(wet)],text=True,timeout=30).strip().splitlines()
    m=lines[0].split(",")
    if len(lines)!=3 or len(m)!=15 or int(m[4])!=1536:raise RuntimeError("renderer evidence")
    wide=subprocess.check_output([diagnostic,str(raw),str(wet),str(shift)],text=True,timeout=45).strip().split(",")
    if len(wide)!=7 or wide[0]!="wide_pcm":raise RuntimeError("pitch diagnostic")
    n,t,d,u,run=map(int,wide[1:6])
    if not n or min(t,d,u,run)<0 or max(t,d,u)>n:raise RuntimeError("pitch counts")
    c=lines[2].split(",")
    return floats(wet),(n,t,d,u,run,int(c[5]),int(c[6]),float(m[13]),float(m[14]))

def main():
    exe,base,diagnostic,work,sha=sys.argv[1:]
    work=pathlib.Path(work);work.mkdir(parents=True,exist_ok=True);ev=work/"evidence";ev.mkdir(exist_ok=True)
    (ev/"head.txt").write_text(sha+"\n")
    (ev/"attribution.txt").write_text("LibriSpeech / OpenSLR 12, Vassil Panayotov, Guoguo Chen, Daniel Povey, Sanjeev Khudanpur et al. CC BY 4.0 https://creativecommons.org/licenses/by/4.0/\n"+URL+" SHA256 "+SHA+"\nAudio resampled, peak-normalized, trimmed to 6s, OPTIC processed and level-matched. No endorsement.\n")
    arc=work/"dev-clean.tar.gz";archive(arc)
    raw=work/"input.f32";wet=work/"output.f32"
    rows=[];failures=[];rng=random.Random(1076)
    with (ev/"paired.csv").open("w",newline="") as f,(ev/"blind-key.csv").open("w",newline="") as k:
        w=csv.writer(f);key=csv.writer(k)
        w.writerow(["speaker","sex_metadata","utterance","sha256","source_duration","preset","revision","voiced","target","original_like","unresolved","max_dry_run","legacy_max_bad_run","legacy_dips","wall_ratio","p99_budget","rich_frames","mapped_dips","mapped_corr","presence_db"])
        key.writerow(["file","utterance","preset","revision"])
        for sp,sex,name,source,duration,digest in samples(arc,work):
            dry=read_clip(source,raw);save_float(raw,dry)
            clips=[("dry","source",dry)]
            for i,preset,shift in PRESETS:
                pair=[]
                for label,renderer in (("M2r",base),("current",exe)):
                    pcm,m=render(renderer,diagnostic,raw,wet,i,shift)
                    if len(pcm)!=len(dry) or not all(math.isfinite(x) for x in pcm):raise RuntimeError("PCM")
                    a=articulation(dry,pcm) if i==12 else ["","","",""]
                    row=[sp,sex,name,digest,round(duration,3),preset,label,*m,*a];w.writerow(row);f.flush()
                    pair.append((m,a));clips.append((preset,label,pcm))
                (a,x),(b,y)=pair
                if a[0]!=b[0]:raise RuntimeError("unpaired source")
                margin=math.ceil(.03*a[0])
                if b[1]<a[1]-margin or b[2]>a[2]+margin or b[3]>a[3]+margin or b[4]>a[4]+1 or b[5]>a[5]+2 or b[6]>a[6]+2:
                    failures.append(name+"/"+preset+"/pitch")
                if i==12:
                    if x[0]!=y[0]:raise RuntimeError("unpaired articulation")
                    if y[1]>x[1]+1 or y[2]<x[2]-.015:failures.append(name+"/articulation")
                    rows.append((sp,name,a,b,x,y))
                    print("speaker_pair",sp,sex,name,a[:7],b[:7],x,y,flush=True)
            target=min(.08,min(.9*rms(x)/max(abs(v) for v in x) for _,_,x in clips))
            rng.shuffle(clips)
            for j,(preset,label,pcm) in enumerate(clips):
                file=f"{name}-{j+1:02d}.wav";write_wav(ev/file,pcm,target/rms(pcm));key.writerow([file,name,preset,label])
    if len(rows)!=16 or len({r[0] for r in rows})!=8:raise RuntimeError("coverage not met")
    for sp in sorted({r[0] for r in rows}):
        a=[r for r in rows if r[0]==sp]
        print("speaker_summary",sp,sum(r[2][0] for r in a),sum(r[2][1] for r in a),sum(r[3][1] for r in a),sum(r[4][1] for r in a),sum(r[5][1] for r in a),flush=True)
    old=sum(r[4][1] for r in rows);new=sum(r[5][1] for r in rows)
    oc=sum(r[4][2] for r in rows)/len(rows);nc=sum(r[5][2] for r in rows)/len(rows)
    print("expanded_summary",len(rows),len({r[0] for r in rows}),sum(r[2][0] for r in rows),sum(r[2][1] for r in rows),sum(r[3][1] for r in rows),old,new,oc,nc,flush=True)
    # Aggregate articulation must not regress. Require an actual improvement
    # (fewer mapped dips or increased mean envelope correlation), not just EQ.
    if new>old or nc<oc-.002 or not (new<old or nc>oc+.001):failures.append("aggregate articulation")
    (ev/"LISTENING.md").write_text("Blind RMS-matched audition, 8 metadata-stratified speakers, 16 utterances. Rate intelligibility, naturalness, character continuity and artifacts before opening blind-key.csv. No listener scores collected. These metrics are acoustic proxies, not MOS or WER.\n")
    if failures:raise RuntimeError("M2s paired gate: "+", ".join(failures))
if __name__=="__main__":main()
