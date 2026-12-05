#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Bounded, independently labelled read-speech pilot. No rap claim."""
import array
import concurrent.futures
import csv
import hashlib
import io
import json
import math
import pathlib
import statistics
import subprocess
import sys
import time
import urllib.request
import wave

BASE="https://www2.spsc.tugraz.at/databases/PTDB-TUG/SPEECH%20DATA"
PILOT=("F01","F03","F06","F10","M01","M03","M06","M10")
HOLDOUT=tuple(f"{sex}{i:02d}" for sex in ("F","M") for i in range(1,11) if f"{sex}{i:02d}" not in PILOT)
SPEAKERS=PILOT+HOLDOUT
PROFILES=("balanced32","live20","fast12")
QUALITIES=("legacy","advanced")
OFFSETS=(6,16,26)  # nominal center 16 ms of documented 32-ms window; sensitivity ±10 ms
def get(url,limit):
    for attempt in range(3):
        try:
            with urllib.request.urlopen(urllib.request.Request(url,headers={"User-Agent":"RappSon academic pitch QA/1.0"}),timeout=25) as f:
                raw=f.read(limit+1)
            if not raw or len(raw)>limit: raise ValueError("response size")
            return raw
        except (OSError,ValueError):
            if attempt==2: raise
            time.sleep(1+attempt)
def get_clip(item):
    speaker,utt=item;sex="FEMALE" if speaker[0]=="F" else "MALE"
    mic=f"{BASE}/{sex}/MIC/{speaker}/mic_{speaker}_{utt}.wav"
    ref=f"{BASE}/{sex}/REF/{speaker}/ref_{speaker}_{utt}.f0"
    raw=get(mic,6_000_000);reference=get(ref,500_000)
    with wave.open(io.BytesIO(raw),"rb") as f:
        assert (f.getframerate(),f.getnchannels(),f.getsampwidth())==(48000,1,2)
        data=array.array("h",f.readframes(f.getnframes()))
    if sys.byteorder!="little":data.byteswap()
    pcm=array.array("f",(x/32768. for x in data))
    refs=[tuple(map(float,line.split())) for line in reference.decode("ascii").splitlines() if line.strip()]
    assert all(len(r)==4 and all(math.isfinite(x) for x in r) for r in refs)
    assert len(refs)>100 and abs(len(refs)*480-len(data))<4800, (len(refs),len(data))
    provenance={"speaker":speaker,"utterance":utt,"mic_url":mic,"ref_url":ref,
                "mic_sha256":hashlib.sha256(raw).hexdigest(),"ref_sha256":hashlib.sha256(reference).hexdigest()}
    return provenance,pcm,refs
def score(refs,trace,profile,offset):
    counts=dict(frames=0,reference_voiced=0,reference_unvoiced=0,unsupported=0,eligible=0,
                voiced_missed=0,unvoiced_false=0,unsupported_false=0,paired=0,gross=0,octave=0,abs_cents_sum=0.)
    for i,ref in enumerate(refs):
        t=i*10+offset
        if t not in trace: continue
        hz,confidence=trace[t];voiced=hz>0 and confidence>=.84
        truth=ref[0]>0 and ref[1]>=.5
        counts["frames"]+=1
        if not truth:
            counts["reference_unvoiced"]+=1
            counts["unvoiced_false"]+=int(voiced);continue
        counts["reference_voiced"]+=1
        if profile=="fast12" and ref[0]<160:
            counts["unsupported"]+=1;counts["unsupported_false"]+=int(voiced);continue
        counts["eligible"]+=1
        if not voiced:counts["voiced_missed"]+=1;continue
        counts["paired"]+=1
        err=abs(1200*math.log2(hz/ref[0]))
        counts["abs_cents_sum"]+=err
        counts["gross"]+=int(err>100)
        counts["octave"]+=int(1000<=err<=1400)
    return counts
def main():
    exe=pathlib.Path(sys.argv[1]).resolve();out=pathlib.Path(sys.argv[2]);out.mkdir(parents=True,exist_ok=True)
    baseline=pathlib.Path(sys.argv[3]).resolve() if len(sys.argv)>3 else None
    rows=[];baseline_rows=[];provenance=[];changed_frames=0;total_changed_profile_frames=0
    # Same predetermined phrases across eight speakers; no clip selected by result.
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        for info,pcm,refs in pool.map(get_clip,[(s,u) for s in SPEAKERS for u in ("sa1","sa2",f"sx{3+45*(int(s[1:])-1)}")]):
            provenance.append(info)
            src=out/"speech.f32";src.write_bytes(pcm.tobytes())
            for profile in PROFILES:
                for quality in QUALITIES:
                    p=subprocess.run([str(exe),"48000",profile,quality,str(src)],check=True,capture_output=True,text=True,timeout=30)
                    trace={int(r["source_ms"]):(float(r["hz"]),float(r["confidence"])) for r in csv.DictReader(io.StringIO(p.stdout))}
                    old_trace=None
                    if baseline:
                        old_run=subprocess.run([str(baseline),"48000",profile,quality,str(src)],check=True,capture_output=True,text=True,timeout=30)
                        old_trace={int(r["source_ms"]):(float(r["hz"]),float(r["confidence"])) for r in csv.DictReader(io.StringIO(old_run.stdout))}
                        assert old_trace.keys()==trace.keys(),"P1 reference frame grid mismatch"
                        if (profile,quality)!=("balanced32","advanced"):
                            assert old_trace==trace,"P1 unaffected tracker changed"
                        else:
                            for t,(hz,conf) in trace.items():
                                ohz,oc=old_trace[t]
                                assert (hz>0 and conf>=.84)==(ohz>0 and oc>=.84),"P1 voicing classification changed"
                                changed_frames+=int(hz!=ohz)
                                total_changed_profile_frames+=1
                    for offset in OFFSETS:
                        counts=score(refs,trace,profile,offset)
                        meta={"speaker":info["speaker"],"utterance":info["utterance"],"profile":profile,"quality":quality,"offset_ms":offset}
                        rows.append({**meta,**counts})
                        if old_trace is not None: baseline_rows.append({**meta,**score(refs,old_trace,profile,offset)})
            print("PTDB_CLIP",info["speaker"],info["utterance"],len(refs),flush=True)
    src.unlink(missing_ok=True)
    with (out/"per_clip.csv").open("w",newline="") as f:
        writer=csv.DictWriter(f,fieldnames=list(rows[0]));writer.writeheader();writer.writerows(rows)
    summary=[]
    for split in ("pilot","holdout","new_phrase"):
      members=PILOT if split=="pilot" else HOLDOUT if split=="holdout" else SPEAKERS
      for profile in PROFILES:
        for quality in QUALITIES:
            for offset in OFFSETS:
                chosen=[r for r in rows if r["speaker"] in members and (r["utterance"].startswith("sx")==(split=="new_phrase")) and (r["profile"],r["quality"],r["offset_ms"])==(profile,quality,offset)]
                total={k:sum(r[k] for r in chosen) for k in score([],{},profile,offset)}
                def pct(n,d):return 100*total[n]/max(1,total[d])
                record={"split":split,"profile":profile,"quality":quality,"offset_ms":offset,**total,
                        "miss_pct":pct("voiced_missed","eligible"),"false_voiced_pct":pct("unvoiced_false","reference_unvoiced"),
                        "unsupported_false_pct":pct("unsupported_false","unsupported"),"gross_paired_pct":pct("gross","paired"),
                        "octave_paired_pct":pct("octave","paired"),"mean_abs_cents":total["abs_cents_sum"]/max(1,total["paired"])}
                summary.append(record);print("PTDB_METRICS "+json.dumps(record),flush=True)
    (out/"summary.json").write_text(json.dumps(summary,indent=2))
    (out/"source_manifest.json").write_text(json.dumps(provenance,indent=2))
    (out/"ATTRIBUTION.txt").write_text("PTDB-TUG, Pirker, Wohlmayr, Petrik, Pernkopf, Interspeech 2011, DOI 10.21437/Interspeech.2011-317. ODbL 1.0 and DbCL 1.0. https://www.spsc.tugraz.at/databases-and-tools/ptdb-tug-pitch-tracking-database-from-graz-university-of-technology.html\nNo raw speech redistributed. Reference derived by RAPT from laryngograph, 32ms window/10ms hop. Assumed center 16ms; offsets 6/26 sensitivity. Read speech not rap. Fast12 F0<160 excluded from eligible recall and reported separately. Pilot metrics not product certification.\n")
    assert len(provenance)==60 and all(r["eligible"]>100 and r["reference_unvoiced"]>100 for r in summary)
    # Predetermined non-regression budgets, not a product certification.
    # Apply separately to both speaker groups and all alignment assumptions.
    failures=[]
    for row in summary:
        if row["quality"]!="advanced": continue
        old=next(r for r in summary if r["quality"]=="legacy" and
                 (r["split"],r["profile"],r["offset_ms"])==(row["split"],row["profile"],row["offset_ms"]))
        budgets={"miss_pct":3.0 if row["profile"]=="fast12" else 1.0,
                 "false_voiced_pct":.5,"gross_paired_pct":.5,"octave_paired_pct":.3}
        for k,budget in budgets.items():
            if row[k]>old[k]+budget: failures.append((row["split"],row["profile"],row["offset_ms"],k,old[k],row[k]))
        if row["profile"]=="fast12" and row["unsupported_false_pct"]>old["unsupported_false_pct"]:
            failures.append((row["split"],row["profile"],row["offset_ms"],"unsupported_false_pct",old["unsupported_false_pct"],row["unsupported_false_pct"]))
    if baseline:
        # Paired same-input comparison against the last qualified version,
        # not merely Advanced versus Legacy in the same commit.
        paired=[]
        for row in summary:
            if (row["profile"],row["quality"])!=("balanced32","advanced"): continue
            members=PILOT if row["split"]=="pilot" else HOLDOUT if row["split"]=="holdout" else SPEAKERS
            chosen=[r for r in baseline_rows if r["speaker"] in members and
                    (r["utterance"].startswith("sx")==(row["split"]=="new_phrase")) and
                    (r["profile"],r["quality"],r["offset_ms"])==(row["profile"],row["quality"],row["offset_ms"])]
            total={k:sum(r[k] for r in chosen) for k in score([],{},row["profile"],row["offset_ms"])}
            def pct(n,d):return 100*total[n]/max(1,total[d])
            prior={"miss_pct":pct("voiced_missed","eligible"),"false_voiced_pct":pct("unvoiced_false","reference_unvoiced"),
                   "gross_paired_pct":pct("gross","paired"),"octave_paired_pct":pct("octave","paired"),
                   "mean_abs_cents":total["abs_cents_sum"]/max(1,total["paired"])}
            budgets={"miss_pct":0.,"false_voiced_pct":0.,"gross_paired_pct":.2,"octave_paired_pct":.1,"mean_abs_cents":1.}
            for k,budget in budgets.items():
                if row[k]>prior[k]+budget+1.e-9: failures.append(("P1",row["split"],row["offset_ms"],k,prior[k],row[k]))
            record={"split":row["split"],"offset_ms":row["offset_ms"],"before":prior,"after":{k:row[k] for k in prior}}
            paired.append(record);print("P1_SPEECH_AB "+json.dumps(record),flush=True)
        assert changed_frames>0 and len(paired)==9
        (out/"p1_paired_baseline.json").write_text(json.dumps({"baseline_commit":"03cb1cb0078b8f614d71a68a137b0a4af5a88010","changed_frames":changed_frames,"total_frames":total_changed_profile_frames,"comparisons":paired},indent=2))
        print(f"P1_SPEECH_FRAMES changed={changed_frames} total={total_changed_profile_frames}",flush=True)
    (out/"regression_verdict.json").write_text(json.dumps({"failures":failures,"passed":not failures},indent=2))
    print("PTDB_COMPLETE clips=60 comparisons=360 offset_metrics=1080",flush=True)
    if failures: raise AssertionError("PTDB_REGRESSION "+repr(failures))
    print("PTDB_REGRESSION_PASS",flush=True)
if __name__=="__main__":main()
