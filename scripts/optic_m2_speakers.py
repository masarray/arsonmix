#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""M2s expanded, deterministic speaker-stratified paired evidence.
Offline only, no model downloads or runtime dependencies. Never extract archive paths.
"""
import array
import csv
import hashlib
import math
import pathlib
import random
import subprocess
import sys
import statistics
import tarfile
import urllib.request
from optic_m2_corpus import RATE, read_clip, save_float, floats, rms, articulation, write_wav

URL="https://www.openslr.org/resources/12/dev-clean.tar.gz"
SHA="76f87d090650617fca0cac8f88b9416e0ebf80350acb97b343a85fa903728ab3"
SIZE=337926286
PRESETS=((0,"banana-crew",6),(1,"chipmunk",12),(12,"demon",-12))
SIGNATURES={0:(900,1420),2:(1420,570),3:(2240,900),11:(2240,1420)}
EXTRA=((2,"funny-duck",4),(3,"tiny-baby",9),(11,"tiny-alien",7))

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

def samples(work):
    # Manifest frozen from successful M2s evidence (artifact 15930008846).
    # Cache contains only these licensed public FLACs. Rehash every file,
    # even on a cache hit. A corrupt/missing cache falls back to the archive.
    manifest=pathlib.Path(__file__).with_name("optic_m2_speaker_manifest.csv")
    with manifest.open(newline="") as f: rows=list(csv.DictReader(f))
    if len(rows)!=16 or len({r["utterance"] for r in rows})!=16: raise RuntimeError("manifest coverage")
    fixtures=work/"fixtures";fixtures.mkdir(exist_ok=True)
    def valid(r):
        p=fixtures/(r["utterance"]+".flac")
        return p.is_file() and 16000<p.stat().st_size<2*1024*1024 and hashlib.sha256(p.read_bytes()).hexdigest()==r["sha256"]
    missing={r["utterance"]:r for r in rows if not valid(r)}
    if missing:
        path=work/"dev-clean.tar.gz";archive(path)
        with tarfile.open(path,"r|gz") as t:
            for m in t:
                parts=pathlib.PurePosixPath(m.name).parts
                if not m.isfile() or len(parts)!=5 or parts[0]!="LibriSpeech" or parts[1]!="dev-clean" or not parts[-1].endswith(".flac"):continue
                name=pathlib.PurePosixPath(m.name).stem
                if name not in missing:continue
                if name.split("-")[:2]!=list(parts[2:4]) or not 16000<m.size<2*1024*1024:raise RuntimeError("invalid fixture member")
                data=t.extractfile(m).read()
                if hashlib.sha256(data).hexdigest()!=missing[name]["sha256"]:raise RuntimeError("fixture checksum")
                (fixtures/(name+".flac")).write_bytes(data)
                del missing[name]
                if not missing:break
        if missing:raise RuntimeError("missing fixture members")
        path.unlink()
    if not all(valid(r) for r in rows):raise RuntimeError("fixture verification")
    for r in rows:
        name=r["utterance"];source=fixtures/(name+".flac")
        yield name.split("-")[0],r["sex_metadata"],name,source,float(r["source_duration"]),r["sha256"]

def render(exe,diagnostic,raw,wet,index,shift):
    lines=subprocess.check_output([exe,str(raw),str(RATE),str(index),"5",str(wet)],text=True,timeout=30).strip().splitlines()
    m=lines[0].split(",")
    if len(lines)!=3 or len(m)!=15 or int(m[4])!=1536:raise RuntimeError("renderer evidence")
    wide=subprocess.check_output([diagnostic,str(raw),str(wet),str(shift)],text=True,timeout=45).strip().split(",")
    if len(wide)!=7 or wide[0]!="wide_pcm":raise RuntimeError("pitch diagnostic")
    n,t,d,u,run=map(int,wide[1:6])
    if not n or min(t,d,u,run)<0 or max(t,d,u)>n:raise RuntimeError("pitch counts")
    c=lines[2].split(",")
    return floats(wet),(n,t,d,u,run,int(c[5]),int(c[6]),float(m[12]),float(m[13]))

def compare_pcm(actual,reference):
    # Exact identity is recorded separately. Independent optimized builds
    # may differ at float-rounding level. A full-scale numerical bound and
    # a signal-relative bound must both hold; no gain/phase alignment,
    # normalization, window omission, or quantization of raw PCM.
    if len(actual)!=len(reference) or not actual or len(actual)%4:raise RuntimeError("unpaired PCM bytes")
    a=array.array("f");b=array.array("f");a.frombytes(actual);b.frombytes(reference)
    if sys.byteorder!="little":a.byteswap();b.byteswap()
    peak=0.;energy=0.;ref_energy=0.
    for x,y in zip(a,b):
        if not math.isfinite(x) or not math.isfinite(y):raise RuntimeError("nonfinite reference PCM")
        d=float(x)-float(y);peak=max(peak,abs(d));energy+=d*d;ref_energy+=float(y)*float(y)
    rms_error=math.sqrt(energy/len(a));relative=math.sqrt(energy/max(ref_energy,1e-20))
    equivalent=peak<=1e-6 and rms_error<=1e-7 and relative<=2e-6
    return actual==reference,equivalent,peak,rms_error,relative

def spectral_contrast(pcm,index):
    # Offline diagnostic only. Two fixed bandpasses (Q=2.5) measure
    # relative energy, invariant to global level. No learned classifier,
    # pitch labels, listener scores or original character references.
    def energy(hz):
        w=2*math.pi*hz/RATE;a=math.sin(w)/5
        b=a/(1+a);a1=-2*math.cos(w)/(1+a);a2=(1-a)/(1+a)
        z1=z2=e=0.
        for x in pcm:
            y=b*x+z1;z1=z2-a1*y;z2=-b*x-a2*y;e+=y*y
        return e
    high,low=SIGNATURES[index]
    return 10*math.log10(max(energy(high),1e-15)/max(energy(low),1e-15))

def signature_pitch(diagnostic,raw,wet,shift):
    wide=subprocess.check_output([diagnostic,str(raw),str(wet),str(shift)],text=True,timeout=45).strip().split(",")
    if len(wide)!=7 or wide[0]!="wide_pcm":raise RuntimeError("signature diagnostic")
    n,t,d,u,run=map(int,wide[1:6])
    if not n or min(t,d,u,run)<0 or max(t,d,u)>n:raise RuntimeError("signature pitch counts")
    return n,t,d,u,run

def main():
    exe,base,diagnostic,work,sha,reference=sys.argv[1:]
    work=pathlib.Path(work);work.mkdir(parents=True,exist_ok=True);ev=work/"evidence";ev.mkdir(exist_ok=True)
    (ev/"head.txt").write_text(sha+"\n")
    (ev/"attribution.txt").write_text("LibriSpeech / OpenSLR 12, Vassil Panayotov, Guoguo Chen, Daniel Povey, Sanjeev Khudanpur et al. CC BY 4.0 https://creativecommons.org/licenses/by/4.0/\n"+URL+" SHA256 "+SHA+"\nAudio resampled, peak-normalized, trimmed to 6s, OPTIC processed and level-matched. No endorsement.\n")
    raw=work/"input.f32";wet=work/"output.f32"
    rows=[];failures=[];rng=random.Random(1076);perf=[];signatures=[];seen=set()
    with (ev/"paired.csv").open("w",newline="") as f,(ev/"blind-key.csv").open("w",newline="") as k:
        w=csv.writer(f);key=csv.writer(k)
        w.writerow(["speaker","sex_metadata","utterance","sha256","source_duration","preset","revision","voiced","target","original_like","unresolved","max_dry_run","legacy_max_bad_run","legacy_dips","wall_ratio","p99_budget","rich_frames","mapped_dips","mapped_corr","presence_db"])
        key.writerow(["file","utterance","preset","revision"])
        for sp,sex,name,source,duration,digest in samples(work):
            dry=read_clip(source,raw);save_float(raw,dry)
            clips=[("dry","source",dry)]
            for i,preset,shift in PRESETS:
                pair=[]
                # M2u is the frozen pre-signature reference. Alternate
                # timing order to reduce systematic warm-cache bias.
                def ref_render():
                    line=subprocess.check_output([reference,str(raw),str(RATE),str(i),"5",str(wet)],text=True,timeout=30).splitlines()[0].split(",")
                    if len(line)!=15 or int(line[4])!=1536:raise RuntimeError("reference evidence")
                    return wet.read_bytes(),float(line[12]),float(line[13])
                ref=ref_render() if len(perf)%2==0 else None
                for label,renderer in (("M2r",base),("current",exe)):
                    pcm,m=render(renderer,diagnostic,raw,wet,i,shift)
                    if len(pcm)!=len(dry) or not all(math.isfinite(x) for x in pcm):raise RuntimeError("PCM")
                    a=articulation(dry,pcm) if i==12 else ["","","",""]
                    row=[sp,sex,name,digest,round(duration,3),preset,label,*m,*a];w.writerow(row);f.flush()
                    pair.append((m,a));clips.append((preset,label,pcm))
                    if label=="current":
                        actual=wet.read_bytes()
                        if ref is None:ref=ref_render()
                        exact,equivalent,peak,rms_error,relative=compare_pcm(actual,ref[0])
                        perf.append([sp,name,preset,exact,equivalent,peak,rms_error,relative,ref[1],m[7],ref[2],m[8]])
                        if i==1 and not equivalent:failures.append(name+"/"+preset+"/M2u unchanged PCM")
                        if i==12:
                            # M2u Demon PCM was byte-identical to admitted M2x
                            # and 0c90435; changed waveform is intentional.
                            # Keep the old reference and compare articulation
                            # and pitch directly instead of pretending identity.
                            ref_pcm=array.array("f");ref_pcm.frombytes(ref[0])
                            if sys.byteorder!="little":ref_pcm.byteswap()
                            wet.write_bytes(ref[0]);old_pitch=signature_pitch(diagnostic,raw,wet,shift)
                            old_art=articulation(dry,ref_pcm)
                            if m[0]!=old_pitch[0] or m[1]<old_pitch[1]-math.ceil(.03*m[0]) or m[2]>old_pitch[2]+1 or m[3]>old_pitch[3]+math.ceil(.03*m[0]) or m[4]>old_pitch[4]+1:failures.append(name+"/demon/M2u pitch")
                            if a[0]!=old_art[0] or a[1]>old_art[1]+1 or a[2]<old_art[2]-.015:failures.append(name+"/demon/M2u articulation")
                            clips.append((preset,"M2u",ref_pcm))
                        if i==0:
                            ref_pcm=array.array("f");ref_pcm.frombytes(ref[0])
                            if sys.byteorder!="little":ref_pcm.byteswap()
                            before=spectral_contrast(ref_pcm,i);after=spectral_contrast(pcm,i)
                            wet.write_bytes(ref[0]);old_pitch=signature_pitch(diagnostic,raw,wet,shift)
                            if m[0]!=old_pitch[0] or m[1]<old_pitch[1]-math.ceil(.03*m[0]) or m[2]>old_pitch[2]+1 or m[3]>old_pitch[3]+math.ceil(.03*m[0]) or m[4]>old_pitch[4]+1:failures.append(name+"/banana/M2u pitch")
                            signatures.append([sp,name,preset,before,after,after-before,*old_pitch,*m[:5]])
                            clips.append((preset,"M2u",ref_pcm))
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
            # One deterministically selected utterance per speaker for
            # the three additional archetypes. Retain full Banana coverage.
            if sp not in seen:
                seen.add(sp)
                for i,preset,shift in EXTRA:
                    pair=[]
                    for label,renderer in (("M2u",reference),("current",exe)):
                        line=subprocess.check_output([renderer,str(raw),str(RATE),str(i),"5",str(wet)],text=True,timeout=30).splitlines()[0].split(",")
                        if len(line)!=15 or int(line[4])!=1536:raise RuntimeError("extra renderer evidence")
                        pcm=floats(wet)
                        if len(pcm)!=len(dry) or not all(math.isfinite(x) for x in pcm):raise RuntimeError("extra PCM")
                        p=signature_pitch(diagnostic,raw,wet,shift)
                        pair.append((spectral_contrast(pcm,i),p));clips.append((preset,label,pcm))
                    (before,a),(after,b)=pair
                    if a[0]!=b[0] or b[1]<a[1]-math.ceil(.03*a[0]) or b[2]>a[2]+1 or b[3]>a[3]+math.ceil(.03*a[0]) or b[4]>a[4]+1:failures.append(name+"/"+preset+"/M2u pitch")
                    signatures.append([sp,name,preset,before,after,after-before,*a,*b])
            target=min(.08,min(.9*rms(x)/max(abs(v) for v in x) for _,_,x in clips))
            rng.shuffle(clips)
            for j,(preset,label,pcm) in enumerate(clips):
                file=f"{name}-{j+1:02d}.wav";write_wav(ev/file,pcm,target/rms(pcm));key.writerow([file,name,preset,label])
    if len(signatures)!=40 or len(seen)!=8:raise RuntimeError("signature coverage")
    with (ev/"signature-pairs.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["speaker","utterance","preset","m2u_contrast_db","current_contrast_db","delta_db","m2u_voiced","m2u_target","m2u_original_like","m2u_unresolved","m2u_max_dry_run","current_voiced","current_target","current_original_like","current_unresolved","current_max_dry_run"]);w.writerows(signatures)
    for preset in ("banana-crew","funny-duck","tiny-baby","tiny-alien"):
        p=[r for r in signatures if r[2]==preset]
        delta=statistics.median(r[5] for r in p);positive=sum(r[5]>0 for r in p)
        print("signature_summary",preset,len(p),delta,positive,sum(r[7] for r in p),sum(r[12] for r in p),flush=True)
        if delta<.25 or positive<math.ceil(.75*len(p)):failures.append(preset+"/spectral direction")
    if len(perf)!=48:raise RuntimeError("performance coverage")
    with (ev/"optimization-pairs.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["speaker","utterance","preset","exact_pcm","numerically_equivalent","peak_error_fs","rms_error_fs","relative_rms_error","m2u_wall_ratio","current_wall_ratio","m2u_p99","current_p99"]);w.writerows(perf)
    for _,preset,_ in PRESETS:
        p=[r for r in perf if r[2]==preset]
        print("optimization_summary",preset,"exact",sum(r[3] for r in p),"equivalent",sum(r[4] for r in p),"total",len(p),"errors",*[max(r[j] for r in p) for j in range(5,8)],"timing",*[sum(r[j] for r in p)/len(p) for j in range(8,12)],flush=True)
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
    # Retain the previously verified M2s improvement, not just M2r.
    # Counts are from the exact frozen 16-utterance manifest, same estimator.
    target=sum(r[3][1] for r in rows)
    if new>22 or target<1221:failures.append("M2t absolute preservation")
    print("m2t_floor",target,new,nc,flush=True)
    (ev/"LISTENING.md").write_text("Blind RMS-matched audition, 8 metadata-stratified speakers, 16 utterances. Rate intelligibility, naturalness, character continuity and artifacts before opening blind-key.csv. M2u/current signature variants included for Banana, Duck, Baby, Alien. No listener scores collected. These metrics are acoustic proxies, not MOS, WER or verified character recognition.\n")
    if failures:raise RuntimeError("M2v paired gate: "+", ".join(failures))
if __name__=="__main__":main()
