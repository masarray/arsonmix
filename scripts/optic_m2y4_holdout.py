#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Frozen M2y.4 independent-source paired holdout; no DSP tuning or listener simulation."""
import csv
import hashlib
import json
import math
import pathlib
import random
import subprocess
import sys
import tarfile
import urllib.parse
import urllib.request
from optic_m2_corpus import RATE, read_clip, save_float, floats, rms, articulation, write_wav
from optic_m2_expression import contour, trajectory
from optic_m2_speakers import signature_pitch, compare_pcm

CANDIDATE="7d5c0ef6344a108f17bec65628755b33328e887a"
REFERENCE="b6d44158f96220c5517a6578c85c48105b888f97"
URL="https://www.openslr.org/resources/12/test-clean.tar.gz"
SHA="39fde525e59672dc6d1551919b1478f724438a95aa55f874b576be21967e6c23"
SIZE=346663984
EXCLUDE={"84","2035","3853","8842","174","2078","3170","8297","198","5703"}
PRESETS=((0,"banana-crew",6),(1,"chipmunk",12),(2,"funny-duck",4),(3,"tiny-baby",9),(11,"tiny-alien",7),(12,"demon",-12))
CREMA=(
 ("1002_IEO_ANG_HI.wav",87598,"1affd52c09c545d847c4c4053d78fb086b7030c7aac25aed9df3cdd262cbc546"),
 ("1003_IEO_ANG_HI.wav",82260,"bbea3944d9bfa4b59f9747828647f1eef8f4ae8c64d672d8aefd102971c1cde0"),
 ("1004_IEO_FEA_HI.wav",107884,"6d80a6a27ca2236f43982baeaf41e810b17b2fc210b0b8bcd5273e10231b77ce"),
 ("1005_IEO_HAP_HI.wav",72650,"3044771d18160b93a229e13750a16e7f317e07dcb358418c97c4fe34f89d3257"))
VOCAL=(
 ("f2_scales_breathy_e.wav",762882,"fc4fb8feda63cb1b00e56b17f53f1a1c804901c1"),
 ("f2_long_trill_a.wav",1132638,"2dad83f87ac6bed8d1957c91d8fb0bff179361ae"))
LAUGH=(("Laughter(s).ogg","sagetyrtle / CC0"),("Evil_laugh.ogg","freesound / CC0; ensemble stress, not single speaker"))

def download(url, path, limit, size=None, sha=None, blob=None):
    req=urllib.request.Request(url,headers={"User-Agent":"ArSonMix-OPTIC-holdout/1.0 (https://github.com/masarray/arsonmix)"})
    with urllib.request.urlopen(req,timeout=60) as r,path.open("wb") as f:
        h=hashlib.sha256();n=0
        for b in iter(lambda:r.read(1024*1024),b""):
            n+=len(b)
            if n>limit:raise RuntimeError("download bound")
            h.update(b);f.write(b)
    if not n or (size is not None and n!=size) or (sha and h.hexdigest()!=sha):raise RuntimeError("source identity "+url)
    if blob and hashlib.sha1(f"blob {n}\0".encode()+path.read_bytes()).hexdigest()!=blob:raise RuntimeError("git blob identity")
    return h.hexdigest()

def rank(x):return hashlib.sha256(("OPTIC-M2y4-20261206/"+x).encode()).hexdigest()

def fixtures(work):
    archive=work/"test-clean.tar.gz"
    download(URL,archive,SIZE,SIZE,SHA)
    metadata={};chosen={}
    # Fixed hash rank, independent of output quality. Keep only two
    # ranked members per eligible speaker, no arbitrary path extraction.
    with tarfile.open(archive,"r|gz") as t:
        for member in t:
            parts=pathlib.PurePosixPath(member.name).parts
            if not member.isfile():continue
            if parts==("LibriSpeech","SPEAKERS.TXT"):
                for line in t.extractfile(member).read().decode("utf-8").splitlines():
                    p=[s.strip() for s in line.split("|")]
                    if len(p)>=3 and p[0].isdigit():metadata[p[0]]=(p[1],p[2])
            if len(parts)!=5 or parts[:2]!=("LibriSpeech","test-clean") or not parts[-1].endswith(".flac"):continue
            sp=parts[2];name=pathlib.PurePosixPath(parts[-1]).stem
            if sp in EXCLUDE or name.split("-")[:2]!=list(parts[2:4]) or not 60000<=member.size<=400000:continue
            a=chosen.setdefault(sp,[]);key=rank(name)
            if len(a)==2 and key>=a[-1][0]:continue
            a.append((key,name,t.extractfile(member).read()));a.sort();del a[2:]
    archive.unlink()
    for sex in ("F","M"):
        eligible=sorted((sp for sp,a in chosen.items() if len(a)==2 and metadata.get(sp)==(sex,"test-clean")),key=rank)
        if len(eligible)<4:raise RuntimeError("speaker metadata coverage")
        for sp in eligible[:4]:
            for _,name,data in chosen[sp]:
                path=work/(name+".flac");path.write_bytes(data)
                yield "speech",sp,sex,path,hashlib.sha256(data).hexdigest(),"LibriSpeech test-clean CC BY 4.0 "+URL
    for name,size,sha in CREMA:
        url="https://media.githubusercontent.com/media/CheyneyComputerScience/CREMA-D/1658cd342dff90010aa843eaeebd53610a08b1dc/AudioWAV/"+name
        path=work/name;digest=download(url,path,size,size,sha)
        yield "emotion",name[:4],"",path,digest,"CREMA-D ODbL/DbCL "+url
    for name,size,blob in VOCAL:
        url="https://raw.githubusercontent.com/interactiveaudiolab/interactiveaudiolab.github.io/77870f7179bf5c8476f740a6a9594109fad73636/demos/samples/"+urllib.parse.quote(name)
        path=work/name;digest=download(url,path,size,size,blob=blob)
        yield "singing","f2","F",path,digest,"VocalSet CC BY 4.0 (unseen clip, previously used singer) "+url
    for name,credit in LAUGH:
        md5=hashlib.md5(name.encode()).hexdigest()
        url="https://upload.wikimedia.org/wikipedia/commons/"+md5[0]+"/"+md5[:2]+"/"+urllib.parse.quote(name)
        path=work/name;digest=download(url,path,2*1024*1024)
        yield "laugh",name,"",path,digest,credit+" "+url+" (first-acquisition SHA256 recorded)"

def main():
    exe,base,diag,folder,head=sys.argv[1:]
    work=pathlib.Path(folder);work.mkdir(parents=True,exist_ok=True)
    ev=work/"evidence";ev.mkdir(exist_ok=True)
    blind=work/"listening";blind.mkdir(exist_ok=True)
    raw=work/"input.f32";wet=work/"output.f32"
    rows=[];fail=[];manifest=[];keys=[];trials=[]
    # A/B ordering independent of source selection and quality results.
    rng=random.Random(20261206)
    if head!=CANDIDATE:raise RuntimeError("frozen candidate identity")
    sources=list(fixtures(work))
    if len(sources)!=24 or len({v[3].name for v in sources})!=24:raise RuntimeError("source coverage")
    with (ev/"acquired.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["category","speaker","sex_metadata","file","sha256","attribution"])
        w.writerows((g,sp,sex,p.name,digest,credit) for g,sp,sex,p,digest,credit in sources)
    print("holdout_acquired",len(sources),flush=True)
    for group,sp,sex,path,digest,credit in sources:
        print("holdout_fixture",group,path.name,flush=True)
        dry=read_clip(path,raw);dry=dry[:len(dry)//4*4];save_float(raw,dry)
        if len(dry)<RATE:raise RuntimeError("short fixture")
        manifest.append([group,sp,sex,path.name,digest,len(dry),credit])
        for index,preset,shift in PRESETS:
            pair=[]
            for renderer in (base,exe):
                lines=subprocess.check_output([renderer,str(raw),str(RATE),str(index),"5",str(wet)],text=True,timeout=30).splitlines()
                expected_lines=3 if index in (0,1,12) else 1
                if len(lines)!=expected_lines or len(lines[0].split(","))!=15 or lines[0].split(",")[0]!="recorded" or int(lines[0].split(",")[4])!=1536:
                    raise RuntimeError(f"renderer evidence {path.name}/{preset}/{renderer}: {lines!r}")
                pcm=floats(wet)
                if len(pcm)!=len(dry) or not all(math.isfinite(x) for x in pcm):raise RuntimeError("PCM coverage")
                pitch=signature_pitch(diag,raw,wet,shift) if group!="laugh" else (0,0,0,0,0)
                c=contour(dry,pcm)
                art=articulation(dry,pcm) if index==12 and group in ("speech","emotion") else (0,0,0.,0.)
                tr=trajectory(diag,raw,wet,shift) if group=="singing" else None
                pair.append((pcm,wet.read_bytes(),pitch,c,art,tr))
            a,b=pair;n,t,d,u,run=a[2];nn,tt,dd,uu,rr=b[2]
            bad=[];margin=math.ceil(.03*n)
            if index in (0,1,2) and not compare_pcm(b[1],a[1])[1]:bad.append("unchanged-control")
            if nn!=n or tt<t-margin or dd>d+1 or uu>u+margin or rr>run+1:bad.append("pitch")
            if b[3][0]!=a[3][0] or b[3][1]>a[3][1]+(0 if group=="laugh" else 1) or b[3][2]<a[3][2]-.015:bad.append("contour")
            if b[4][0]!=a[4][0] or b[4][1]>a[4][1]+1 or b[4][2]<a[4][2]-.015:bad.append("articulation")
            if a[5] is not None:
                x,y=a[5],b[5]
                if x[0]!=y[0] or y[1]<x[1]-math.ceil(.03*x[0]) or y[2]>x[2]+10 or y[3]>x[3]+10:bad.append("trajectory")
            ident=path.stem+"/"+preset
            fail.extend(ident+"/"+v for v in bad)
            rows.append([group,sp,path.name,preset,n,t,tt,d,dd,u,uu,run,rr,a[3][1],b[3][1],a[3][2],b[3][2],a[4][1],b[4][1],a[4][2],b[4][2],";".join(bad)])
            with (ev/"partial-pairs.jsonl").open("a") as f:f.write(json.dumps(rows[-1])+"\n")
            print("holdout_pair",ident,"PASS" if not bad else ",".join(bad),flush=True)
            # Focus blind test on changed characters; preselected subset:
            # all laughter/singing/emotion, first utterance per speech speaker.
            if index in (3,11,12) and (group!="speech" or sum(1 for v in manifest if v[0]=="speech" and v[1]==sp)==1):
                tid=f"T{len(trials)+1:03d}";order=[0,1];rng.shuffle(order)
                # RMS match the two transformed versions, with a common
                # peak-safe cap; source reference is not a target likeness.
                gain=[.1/max(rms(v[0]),1e-12) for v in pair]
                safe=min(1.,.95/max(max(abs(x) for x in pair[j][0])*gain[j] for j in (0,1)))
                for label,j in zip(("A","B"),order):write_wav(blind/(tid+"-"+label+".wav"),pair[j][0],gain[j]*safe)
                write_wav(blind/(tid+"-source.wav"),dry,min(.1/max(rms(dry),1e-12),.95/max(abs(x) for x in dry)))
                keys.append([tid,path.name,preset,"A" if order[0]==1 else "B",head,REFERENCE])
                trials.append({"id":tid,"category":group,"character":preset})
    if len(manifest)!=24 or len(rows)!=144 or len(trials)!=48:raise RuntimeError(f"coverage {len(manifest)} {len(rows)} {len(trials)}")
    with (ev/"manifest.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["category","speaker","sex_metadata","file","sha256","samples","attribution"]);w.writerows(manifest)
    with (ev/"paired.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["category","speaker","file","preset","voiced","base_target","target","base_original","original","base_unresolved","unresolved","base_run","run","base_dips","dips","base_corr","corr","base_mapped_dips","mapped_dips","base_mapped_corr","mapped_corr","fail"]);w.writerows(rows)
    with (ev/"blind-key.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["trial","source","character","candidate_letter","candidate_sha","reference_sha"]);w.writerows(keys)
    summaries=[]
    for preset in [p[1] for p in PRESETS]:
        rr=[r for r in rows if r[3]==preset];n=sum(r[4] for r in rr);bt=sum(r[5] for r in rr);ct=sum(r[6] for r in rr)
        if ct<bt-math.ceil(.02*n):fail.append(preset+"/aggregate-pitch")
        summaries.append(dict(preset=preset,voiced=n,base_target=bt,target=ct,base_dips=sum(r[13] for r in rr),dips=sum(r[14] for r in rr),base_mapped=sum(r[17] for r in rr),mapped=sum(r[18] for r in rr)))
    demon=next(v for v in summaries if v["preset"]=="demon")
    if demon["mapped"]>demon["base_mapped"]:fail.append("demon/aggregate-articulation")
    if demon["dips"]>demon["base_dips"]:fail.append("demon/aggregate-contour")
    (ev/"summary.json").write_text(json.dumps({"candidate":head,"reference":REFERENCE,"fixtures":len(manifest),"pairs":len(rows),"results":summaries,"failures":fail,"listener_admission":"NOT_RUN"},indent=2))
    (blind/"trials.json").write_text(json.dumps(trials,indent=2))
    (blind/"attribution.txt").write_text("\n".join(sorted({r[-1] for r in manifest}))+"\nProcessed derivatives; LibriSpeech and VocalSet CC BY 4.0 https://creativecommons.org/licenses/by/4.0/; CREMA-D https://opendatacommons.org/licenses/odbl/1-0/ and https://opendatacommons.org/licenses/dbcl/1-0/; laughter CC0 https://creativecommons.org/publicdomain/zero/1.0/.")
    (blind/"README.txt").write_text("Extract ZIP. Listen to source for context, then randomized A/B at identical volume. Score independently (1 poor – 5 excellent) naturalness, articulation, continuity, character and musicality where relevant; report audible artifacts/timestamps and A/B/tie preference. Do not inspect key or objective metrics until ratings are submitted. This is a project-specific paired comparison, not a formal ITU MUSHRA certification. Human admission NOT RUN.\n")
    # A single local HTML file, no network/telemetry, no answer key.
    template=pathlib.Path(__file__).with_name("optic_holdout_listening.html").read_text()
    (blind/"index.html").write_text(template.replace("__TRIALS_JSON__",json.dumps(trials)))
    print("holdout_summary",json.dumps(summaries),flush=True)
    print("holdout_failures",json.dumps(fail),flush=True)
    if fail:raise RuntimeError("independent holdout failed: "+", ".join(fail))
if __name__=="__main__":main()
