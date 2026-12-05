#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Paired M2v/current expression stress, using licensed pinned fixtures."""
import array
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
    exe,base,diagnostic,previous,folder,sha=sys.argv[1:]
    work=pathlib.Path(folder);work.mkdir(parents=True,exist_ok=True)
    ev=work/"evidence";ev.mkdir(exist_ok=True)
    (ev/"head.txt").write_text(sha+"\n")
    src=pathlib.Path(previous)
    sources=[("speech_male",src/"5703-47212-0000.ogg","LibriSpeech, CC BY 4.0"),("speech_female",src/"198-209-0000.ogg","LibriSpeech, CC BY 4.0"),("sing_female",src/"f1_long_straight_a.wav","VocalSet, CC BY 4.0"),("sing_male",src/"m2_long_straight_i.wav","VocalSet, CC BY 4.0")]
    sources.extend(download_media(work))
    (ev/"attribution.txt").write_text("\n".join(label+" "+credit for label,_,credit in sources)+"\nSpeech: https://www.openslr.org/12; singing: Wilkins et al., https://zenodo.org/records/1442513. Singing is sustained vowel, scream is a nonverbal vocalization not connected shouted speech. Trimmed/resampled/level-matched derivatives.\n")
    raw=work/"input.f32";wet=work/"output.f32";rng=random.Random(1076);fail=[];rows=[]
    with (ev/"blind-key.csv").open("w",newline="") as f:
        key=csv.writer(f);key.writerow(["file","source","character","revision"])
        for label,path,_ in sources:
            dry=read_clip(path,raw);save_float(raw,dry);clips=[("dry","source",dry)]
            for i,preset,shift in PROFILES:
                pair=[]
                for rev,renderer in (("M2v",base),("current",exe)):
                    lines=subprocess.check_output([renderer,str(raw),str(RATE),str(i),"5",str(wet)],text=True,timeout=30).splitlines()
                    m=lines[0].split(",")
                    if len(m)!=15 or int(m[4])!=1536:raise RuntimeError("expression renderer")
                    pcm=floats(wet)
                    if len(pcm)!=len(dry) or not all(math.isfinite(v) for v in pcm):raise RuntimeError("expression PCM")
                    # Wide F0 diagnostic is meaningful only on the speech
                    # and pitched singing recordings, not all bursts.
                    p=signature_pitch(diagnostic,raw,wet,shift) if label.startswith(("speech","sing")) else (0,0,0,0,0)
                    c=contour(dry,pcm)
                    pair.append((pcm,p,c,float(m[12]),float(m[13])))
                    clips.append((preset,rev,pcm))
                a,b=pair
                if i==12 and a[0]!=b[0]:fail.append(label+"/unchanged demon")
                n,t,d,u,run=a[1];nn,tt,dd,uu,rr=b[1]
                if n!=nn or tt<t-math.ceil(.03*n) or dd>d+1 or uu>u+math.ceil(.03*n) or rr>run+1:fail.append(label+"/"+preset+"/pitch")
                if b[2][0]!=a[2][0] or b[2][1]>a[2][1]+1 or b[2][2]<a[2][2]-.015:fail.append(label+"/"+preset+"/contour")
                rows.append([label,preset,*a[1],*b[1],*a[2],*b[2],a[3],b[3],a[4],b[4]])
                print("expression_pair",label,preset,a[1],b[1],a[2],b[2],flush=True)
            target=min(.08,min(.9*rms(x)/max(abs(v) for v in x) for _,_,x in clips));rng.shuffle(clips)
            for j,(preset,rev,pcm) in enumerate(clips):
                name=f"{label}-{j+1:02d}.wav";write_wav(ev/name,pcm,target/rms(pcm));key.writerow([name,label,preset,rev])
    if len(rows)!=30:raise RuntimeError("expression coverage")
    with (ev/"expression-pairs.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["source","preset","base_voiced","base_target","base_original_like","base_unresolved","base_run","current_voiced","current_target","current_original_like","current_unresolved","current_run","base_active","base_dips","base_corr","current_active","current_dips","current_corr","base_wall","current_wall","base_p99","current_p99"]);w.writerows(rows)
    print("expression_complete",len(rows),"failures",len(fail),flush=True)
    if fail:raise RuntimeError("expression gate: "+", ".join(fail))
if __name__=="__main__":main()
