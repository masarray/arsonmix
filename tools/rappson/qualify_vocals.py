#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Pinned real-vocal engineering evidence, not subjective listening scores."""
import array
import csv
import hashlib
import math
import pathlib
import subprocess
import sys
import wave

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts.harmony_vocalset_qualification import CLIPS, download, REV

def pcm(path):
    with wave.open(str(path), "rb") as f:
        rate, n, width, channels = f.getframerate(), f.getnframes(), f.getsampwidth(), f.getnchannels()
        assert width == 2 and channels == 1, (width, channels)
        samples = array.array("h", f.readframes(n))
    if sys.byteorder != "little":
        samples.byteswap()
    return rate, array.array("f", (v / 32768.0 for v in samples))

def wav(path, rate, data, gain):
    v = array.array("h", (round(max(-1., min(32767/32768, x*gain))*32768) for x in data))
    if sys.byteorder != "little":
        v.byteswap()
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1); f.setsampwidth(2); f.setframerate(rate); f.writeframes(v.tobytes())

def run(renderer, rate, block, mode, inp, out, profile='balanced32', quality='legacy'):
    result = subprocess.run([str(renderer), str(rate), str(block), mode, str(inp), str(out), profile, quality],
                            check=True, capture_output=True, text=True, timeout=90)
    return dict(part.split("=", 1) for part in result.stdout.strip().split())

def main():
    renderer, out = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
    profile = sys.argv[3] if len(sys.argv) > 3 else 'balanced32'
    if profile not in ('balanced32', 'live20', 'fast12', 'creative48'):
        raise ValueError(profile)
    quality = sys.argv[4] if len(sys.argv) > 4 else 'legacy'
    if quality not in ('legacy','advanced'): raise ValueError(quality)
    out.mkdir(parents=True, exist_ok=True)
    (out/"ATTRIBUTION.txt").write_text(
        "Wilkins, J., Seetharaman, P., Wahl, A., & Pardo, B. (2018). VocalSet: A Singing Voice Dataset. ISMIR 2018.\n"
        "Source https://zenodo.org/records/1442513 ; CC BY 4.0 https://creativecommons.org/licenses/by/4.0/\n"
        f"Raw mirror https://github.com/mblackman/vocalset-vowel-voicebanks/tree/{REV}/source/vocalset\n"
        "Outputs are cropped, latency-aligned, processed RappSon derivatives, with shared peak-safe gain per clip.\n"
        "No ground-truth F0, formant accuracy, rapper phrase or subjective quality claim.\n", encoding="utf-8")
    rows=[]
    for name,(sha,size) in CLIPS.items():
        source=out/name; download(name,sha,size,source)
        rate, original=pcm(source)
        # Pick a 4-second region with maximal block energy (deterministic).
        span=min(len(original),4*rate)
        starts=list(range(0,max(1,len(original)-span+1),rate//2))
        start=max(starts,key=lambda i:sum(v*v for v in original[i:i+span]))
        data=original[start:start+span]
        inp=out/"source.f32";inp.write_bytes(data.tobytes())
        results={}
        for mode in ("dry","tune","creative","motion","chain","throat50","throat150"):
            target=out/"result.f32"; metrics=run(renderer,rate,64,mode,inp,target,profile,quality)
            raw=target.read_bytes()
            other=out/"compare.f32";run(renderer,rate,257,mode,inp,other,profile,quality)
            assert raw==other.read_bytes(), f"{name}/{mode}: block partition mismatch"
            y=array.array("f");y.frombytes(raw)
            delay=int(metrics["latency"]);assert len(y)==len(data)+delay
            assert delay==int(rate*{"fast12":.012,"live20":.020,"balanced32":.032,"creative48":.048}[profile]+.5)
            if mode=="dry":assert y[delay:]==data and all(v==0 for v in y[:delay]),"dry alignment"
            aligned=y[delay:]
            residual=math.sqrt(sum((a-b)**2 for a,b in zip(aligned,data))/len(data))
            assert all(math.isfinite(v) for v in y)
            # Fast12 intentionally falls back when no supported F0 is detected.
            # Record residual/voicing, rather than forcing processing of low voices.
            if mode!="dry" and profile!="fast12":
                assert residual>.0001, f"{name}/{mode}: no numerical effect"
                assert int(metrics["voiced"])>rate//20,f"{name}/{mode}: no voiced evidence"
            results[mode]=aligned
            row={"quality":quality,"profile":profile,"clip":name,"blob_sha":sha,"mode":mode,"sample_rate":rate,"crop_start":start,
                 "residual_rms":residual,"block_identical":True,"output_sha256":hashlib.sha256(raw).hexdigest(),**metrics}
            rows.append(row)
            print("RAPPSON_VOCAL "+" ".join(f"{k}={v}" for k,v in row.items()),flush=True)
        peak=max(abs(x) for y in results.values() for x in y)
        gain=min(1.,.98/max(peak,1.e-9))
        for mode,y in results.items():wav(out/f"{source.stem}-{mode}.wav",rate,y,gain)
        source.unlink()
    for p in ("source.f32","result.f32","compare.f32"):(out/p).unlink(missing_ok=True)
    with (out/"metrics.csv").open("w",newline="") as f:
        writer=csv.DictWriter(f,fieldnames=list(rows[0]));writer.writeheader();writer.writerows(rows)
    print(f"RAPPSON_VOCAL_PASS clips={len(CLIPS)} renders={len(rows)} block_comparisons={len(rows)}",flush=True)
if __name__=="__main__":main()
