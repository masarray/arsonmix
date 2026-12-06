#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Paired M2v/current expression stress, using licensed pinned fixtures."""
import array
import io
import statistics
import csv
import hashlib
import math
import pathlib
import random
import subprocess
import sys
import urllib.parse
import urllib.request
from optic_m2_corpus import RATE, read_clip, save_float, floats, rms, write_wav
from optic_m2_speakers import signature_pitch, spectral_contrast, compare_pcm

# Wikimedia Commons structured-data SHA1 and exact byte size, no mutable
# source substitution. Media licenses permit derivative audition files.
MEDIA=(
 ("laugh","Laughter.ogg",395993,"e46f1ee739d737af4efa4ddf639eb94bc00e7f08","ezwa / public domain"),
 ("scream","UncleSigmund - ahhh (cc0) (freesound).mp3",105533,"fec0d313ef149a7b3936bee450606782c6bc9ff6","UncleSigmund / CC0 1.0"),
)
PROFILES=((0,"banana-crew",6),(2,"funny-duck",4),(3,"tiny-baby",9),(11,"tiny-alien",7),(12,"demon",-12))

def download_media(work):
    for label,name,size,sha,credit in MEDIA:
        name=name.replace(" ","_")
        md5=hashlib.md5(name.encode()).hexdigest()
        url="https://upload.wikimedia.org/wikipedia/commons/"+md5[0]+"/"+md5[:2]+"/"+urllib.parse.quote(name)
        dst=work/(label+pathlib.Path(name).suffix)
        req=urllib.request.Request(url,headers={"User-Agent":"ArSonMix-OPTIC-qualification/1.0 (https://github.com/masarray/arsonmix)"})
        with urllib.request.urlopen(req,timeout=25) as r:data=r.read(size+1)
        if len(data)!=size or hashlib.sha1(data).hexdigest()!=sha:raise RuntimeError("expression fixture checksum "+label)
        dst.write_bytes(data)
        yield label,dst,credit+" https://commons.wikimedia.org/wiki/File:"+urllib.parse.quote(name)+" SHA1 "+sha

def download_performance(work):
    vocal_rev="77870f7179bf5c8476f740a6a9594109fad73636"
    crema_rev="1658cd342dff90010aa843eaeebd53610a08b1dc"
    vocal=(
      ("sing_vibrato","f2_scales_vibrato_a(1).wav",961118,"ba919c8a6da035d780cd3a36d2aed3c2e8bd6493"),
      ("sing_scale","f2_scales_straight_e.wav",1205686,"adfc175b465b06a63c33a9981667445ac0b0e762"),
      ("sing_belt","f2_scales_belt_a.wav",682894,"0d81fab9dc7e9372be4affcb66f8c245fe21a315"))
    crema=(
      ("1001_IEO_ANG_HI.wav",61972,"a6a173a924668940761223ce19a99045785f5c55a8689c7123ae8fcd9230c39a"),
      ("1016_IEO_ANG_HI.wav",87598,"400b8c65731dbf6fcfcac2031c8750d4e8b2019fc86abcd085fabd4b7167cd2a"),
      ("1031_IEO_ANG_HI.wav",76920,"1469407d32a08194e3f5bd646c8199a0091bdb9ba133e77e2ec893172350857e"),
      ("1046_IEO_ANG_HI.wav",74786,"41451ac7e7c03b3d876a9515d5198717fd072c02b71c17177d6ced189c0a837c"))
    for label,name,size,sha in vocal:
        url="https://raw.githubusercontent.com/interactiveaudiolab/interactiveaudiolab.github.io/"+vocal_rev+"/demos/samples/"+urllib.parse.quote(name)
        with urllib.request.urlopen(url,timeout=30) as r:data=r.read(size+1)
        if len(data)!=size or hashlib.sha1(f"blob {size}\0".encode()+data).hexdigest()!=sha:raise RuntimeError("VocalSet identity "+label)
        dst=work/name;dst.write_bytes(data)
        yield label,dst,"VocalSet / Wilkins et al. CC BY 4.0 "+url+" blob "+sha
    for name,size,sha in crema:
        url="https://media.githubusercontent.com/media/CheyneyComputerScience/CREMA-D/"+crema_rev+"/AudioWAV/"+name
        with urllib.request.urlopen(url,timeout=30) as r:data=r.read(size+1)
        if len(data)!=size or hashlib.sha256(data).hexdigest()!=sha:raise RuntimeError("CREMA identity "+name)
        dst=work/name;dst.write_bytes(data)
        yield "speech_effort_"+name[:4],dst,"Cao et al. CREMA-D ODbL 1.0, DbCL 1.0 "+url+" SHA256 "+sha

def synthetic_melody(work):
    phase=0.;data=array.array("f");notes=(110,165,138.5913,196)
    for i in range(4*RATE):
        t=i/RATE;note=min(3,int(t));u=t-note
        start=notes[max(0,note-1)];glide=min(1,u/.18)
        hz=2**((1-glide)*math.log2(start)+glide*math.log2(notes[note])+.045*math.sin(2*math.pi*5.5*t))
        phase+=2*math.pi*hz/RATE
        env=min(1.,u/.012,(1-u)/.012)
        data.append(.28*env*(math.sin(phase)+.4*math.sin(2*phase)+.2*math.sin(3*phase)))
    dst=work/"synthetic_melody.wav";write_wav(dst,data,1.)
    return "sing_controlled",dst,"Generated deterministic vibrato/portamento fixture; not a human recording."

def trajectory(diagnostic,raw,wet,shift):
    lines=subprocess.check_output([diagnostic,str(raw),str(wet),str(shift),"--trajectory"],text=True,timeout=60)
    rows=list(csv.DictReader(io.StringIO(lines)));valid=0;errors=[];steps=[];prev=None
    for row in rows:
        t,a,b=(float(row[k]) for k in ("time_s","source_hz","wet_hz"))
        if not 65<=a<=900:prev=None;continue
        valid+=1
        if b<=0:prev=None;continue
        err=1200*math.log2(b/a)-100*shift
        errors.append(abs(err))
        if prev is not None and abs(t-prev[0]-.01)<.001:steps.append(abs(err-prev[1]))
        prev=t,err
    if not valid or not errors or not steps:raise RuntimeError("trajectory coverage")
    return valid,len(errors),statistics.median(errors),statistics.median(steps)

def contour(dry,wet):
    # Level-invariant 20 ms energy contour; compare to baseline, not
    # a subjective naturalness metric. Avoid classifying unvoiced F0.
    def frames(x):
        return [sum(v*v for v in x[i:i+960])/960 for i in range(0,len(x)-959,960)]
    a,b=frames(dry),frames(wet)
    if len(a)!=len(b) or len(a)<10:raise RuntimeError("contour coverage")
    ea=max(sum(a)/len(a),1e-12);eb=max(sum(b)/len(b),1e-12)
    p=[(10*math.log10(max(x/ea,1e-8)),10*math.log10(max(y/eb,1e-8))) for x,y in zip(a,b) if x>ea*.01]
    if len(p)<5:raise RuntimeError("active coverage")
    mx=sum(x for x,y in p)/len(p);my=sum(y for x,y in p)/len(p)
    c=sum((x-mx)*(y-my) for x,y in p)/math.sqrt(max(1e-12,sum((x-mx)**2 for x,y in p)*sum((y-my)**2 for x,y in p)))
    dips=sum(y<x-12 for x,y in p)
    return len(p),dips,c

def main():
    exe,base,diagnostic,previous,folder,sha,prior=sys.argv[1:]
    work=pathlib.Path(folder);work.mkdir(parents=True,exist_ok=True)
    ev=work/"evidence";ev.mkdir(exist_ok=True)
    (ev/"head.txt").write_text(sha+"\n")
    src=pathlib.Path(previous)
    sources=[("speech_male",src/"5703-47212-0000.ogg","LibriSpeech, CC BY 4.0"),("speech_female",src/"198-209-0000.ogg","LibriSpeech, CC BY 4.0"),("sing_female",src/"f1_long_straight_a.wav","VocalSet, CC BY 4.0"),("sing_male",src/"m2_long_straight_i.wav","VocalSet, CC BY 4.0")]
    sources.extend(download_media(work))
    sources.extend(download_performance(work))
    sources.append(synthetic_melody(work))
    (ev/"attribution.txt").write_text("\n".join(label+" "+credit for label,_,credit in sources)+"\nSpeech: https://www.openslr.org/12; singing: Wilkins et al., https://zenodo.org/records/1442513. Includes sustained vowels, real melodic scales/vibrato/belt and synthetic glides. CREMA-D high-intensity acted angry sentences are a proxy for connected shouted speech, not a verified shout label. Database https://opendatacommons.org/licenses/odbl/1-0/; contents https://opendatacommons.org/licenses/dbcl/1-0/. Trimmed/resampled/level-matched derivatives.\n")
    raw=work/"input.f32";wet=work/"output.f32";rng=random.Random(1076);fail=[];rows=[];trajectories=[]
    with (ev/"blind-key.csv").open("w",newline="") as f:
        key=csv.writer(f);key.writerow(["file","source","character","revision"])
        for label,path,_ in sources:
            dry=read_clip(path,raw);dry=dry[:len(dry)//4*4];save_float(raw,dry);clips=[("dry","source",dry)]
            for i,preset,shift in PROFILES:
                pair=[]
                for rev,renderer in (("M2w",base),("current",exe)):
                    lines=subprocess.check_output([renderer,str(raw),str(RATE),str(i),"5",str(wet)],text=True,timeout=30).splitlines()
                    m=lines[0].split(",")
                    if len(m)!=15 or int(m[4])!=1536:raise RuntimeError("expression renderer")
                    pcm=floats(wet)
                    if len(pcm)!=len(dry) or not all(math.isfinite(v) for v in pcm):raise RuntimeError("expression PCM")
                    # Wide F0 diagnostic is meaningful only on the speech
                    # and pitched singing recordings, not all bursts.
                    p=signature_pitch(diagnostic,raw,wet,shift) if label.startswith(("speech","sing")) else (0,0,0,0,0)
                    c=contour(dry,pcm)
                    tr=trajectory(diagnostic,raw,wet,shift) if label in ("sing_vibrato","sing_scale","sing_belt","sing_controlled") else None
                    pair.append((pcm,p,c,float(m[12]),float(m[13]),tr))
                    clips.append((preset,rev,pcm))
                a,b=pair
                # Preserve the historical M2w gate below and compare the
                # new scheduler directly against the exact admitted M2x.
                prior_line=subprocess.check_output([prior,str(raw),str(RATE),str(i),"5",str(wet)],text=True,timeout=30).splitlines()[0].split(",")
                if len(prior_line)!=15 or int(prior_line[4])!=1536:raise RuntimeError("M2x renderer")
                prev_pcm=floats(wet)
                if len(prev_pcm)!=len(dry) or not all(math.isfinite(v) for v in prev_pcm):raise RuntimeError("M2x PCM")
                prev_c=contour(dry,prev_pcm)
                if i in (0,2) and prev_pcm!=b[0]:fail.append(label+"/"+preset+"/M2x unchanged")
                if i in (3,11,12):
                    prev_p=signature_pitch(diagnostic,raw,wet,shift) if label.startswith(("speech","sing")) else (0,0,0,0,0)
                    n0,t0,d0,u0,r0=prev_p
                    nn,tt,dd,uu,rr=b[1]
                    if nn!=n0 or tt<t0-math.ceil(.03*n0) or dd>d0+1 or uu>u0+math.ceil(.03*n0) or rr>r0+1:fail.append(label+"/"+preset+"/M2x pitch")
                    if b[2][0]!=prev_c[0] or b[2][1]>prev_c[1]+1 or b[2][2]<prev_c[2]-.015:fail.append(label+"/"+preset+"/M2x contour")
                    if label=="laugh" and b[2][1]>prev_c[1]:fail.append(preset+"/M2x laugh noninferiority")
                    if b[5] is not None:
                        tr0=trajectory(diagnostic,raw,wet,shift)
                        tr1=b[5]
                        if tr0[0]!=tr1[0] or tr1[1]<tr0[1]-math.ceil(.03*tr0[0]) or tr1[2]>tr0[2]+10 or tr1[3]>tr0[3]+10:fail.append(label+"/"+preset+"/M2x trajectory")
                if label=="laugh" and i in (3,11) and b[2][1]>1:fail.append(preset+"/qualified recenter regression")
                if label=="laugh" and i==12 and b[2][1]>=6:fail.append("demon/strict laugh improvement")
                n,t,d,u,run=a[1];nn,tt,dd,uu,rr=b[1]
                if n!=nn or tt<t-math.ceil(.03*n) or dd>d+1 or uu>u+math.ceil(.03*n) or rr>run+1:fail.append(label+"/"+preset+"/pitch")
                if b[2][0]!=a[2][0] or b[2][1]>a[2][1]+1 or b[2][2]<a[2][2]-.015:fail.append(label+"/"+preset+"/contour")
                if a[5] is not None:
                    aa,bb=a[5],b[5]
                    trajectories.append([label,preset,*aa,*bb])
                    if aa[0]!=bb[0] or bb[1]<aa[1]-math.ceil(.03*aa[0]) or bb[2]>aa[2]+10 or bb[3]>aa[3]+10:fail.append(label+"/"+preset+"/trajectory")
                    # Absolute musical engineering gate in addition to paired
                    # noninferiority. Estimate coverage, cents error and
                    # frame-to-frame residual; not a human vibrato score.
                    if bb[1]<.95*bb[0] or bb[2]>25 or bb[3]>12:fail.append(label+"/"+preset+"/absolute intonation")
                    print("intonation_pair",label,preset,aa,bb,flush=True)
                rows.append([label,preset,*a[1],*b[1],*a[2],*b[2],a[3],b[3],a[4],b[4]])
                print("expression_pair",label,preset,a[1],b[1],a[2],b[2],flush=True)
            target=min(.08,min(.9*rms(x)/max(abs(v) for v in x) for _,_,x in clips));rng.shuffle(clips)
            for j,(preset,rev,pcm) in enumerate(clips):
                name=f"{label}-{j+1:02d}.wav";write_wav(ev/name,pcm,target/rms(pcm));key.writerow([name,label,preset,rev])
    if len(rows)!=70 or len(trajectories)!=20:raise RuntimeError("expression coverage")
    with (ev/"intonation-pairs.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["source","preset","base_voiced","base_resolved","base_median_abs_cents","base_median_delta_error_cents","current_voiced","current_resolved","current_median_abs_cents","current_median_delta_error_cents"]);w.writerows(trajectories)
    laugh=[r for r in rows if r[0]=="laugh"]
    old=sum(r[13] for r in laugh);new=sum(r[16] for r in laugh)
    print("laugh_dropout_summary",old,new,flush=True)
    if new>=old:fail.append("rapid laugh dropout improvement")
    if new>=10:fail.append("strict improvement over qualified upshift 10 dips")
    with (ev/"expression-pairs.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["source","preset","base_voiced","base_target","base_original_like","base_unresolved","base_run","current_voiced","current_target","current_original_like","current_unresolved","current_run","base_active","base_dips","base_corr","current_active","current_dips","current_corr","base_wall","current_wall","base_p99","current_p99"]);w.writerows(rows)
    print("expression_complete",len(rows),"failures",len(fail),flush=True)
    if fail:raise RuntimeError("expression gate: "+", ".join(fail))
if __name__=="__main__":main()
