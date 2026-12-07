#!/usr/bin/env python3
"""Exact-source speech audition and controlled A/B metrics; not a Waves parity oracle."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import tempfile
import urllib.request

import numpy as np
from scipy import signal
from scipy.io import wavfile
from bender_m1c_diagnostics import PROBE, FS, pitch_oracle, envelope_correlation
from bender_psola_lab import render as psola_render, self_test as psola_self_test

BASE = "d2f00356e25884e4e5ff3b89f7fc0d401db8fb7f"
CORPUS = "9388a431e40ecb121018997686bff570967d84b0"
CLIPS = {
    "1089-134691-0001.wav": "cf4e5fa075c2d58b2babe8c8f9c6972772a734ee",
    "121-121726-0010.wav": "00ea5a5e45c2f295a29692df5b9b054f011e0eaf",
}
SETTINGS = [(0, 0), (7, 0), (-7, 0), (12, 0), (-12, 0), (0, -1.5), (0, 7), (0, -7), (0, 12), (0, -12), (2.77, 3.77), (7, 4), (-7, -4), (12, 12), (-12, -12)]
ROOT = Path(__file__).resolve().parents[1]

def download(url, limit):
    with urllib.request.urlopen(url, timeout=30) as f:
        data = f.read(limit + 1)
    if len(data) > limit:
        raise ValueError("Oversized download: " + url)
    return data

def metrics(x, y, pitch, oracle):
    a, b = oracle, pitch_oracle(y)
    active = a > 0
    resolved = active & (b > 0)
    err = 1200 * np.log2(b[resolved] / a[resolved]) - 100 * pitch
    # A missing pitch is never removed from the target-hit denominator.
    # These are signal proxies, not validated perceptual scores.
    return dict(voiced=int(active.sum()), resolved=int(resolved.sum()),
                target_hits=int((abs(err) <= 100).sum()),
                median_cents=float(np.median(abs(err))) if err.size else None,
                p95_cents=float(np.percentile(abs(err), 95)) if err.size else None,
                rms=float(np.sqrt(np.mean(y*y))), peak=float(np.max(abs(y))),
                envelope_corr=[float(v) if np.isfinite(v) else None for v in envelope_correlation(x,y)],
                active_rms_ratio=active_rms_ratio(x,y),
                active_dropout_fraction=active_dropout_fraction(x,y),
                **continuity_metrics(x,y,oracle),
                band_energy_db=band_energy(y),
                derivative_p99=float(np.percentile(abs(np.diff(y)),99)))

def continuity_metrics(x,y,hz):
    # 10 ms frames; independently mark dry voiced support using the oracle.
    # No assumption that every active consonant is a voiced vowel.
    n=len(x)//480*480
    a,b=[np.sqrt(np.mean(z[:n].reshape(-1,480)**2,axis=1)) for z in (x,y)]
    voiced=np.zeros(len(a),dtype=bool)
    for i,h in enumerate(hz):
        if h>0: voiced[2*i+1:2*i+3]=True
    active=voiced&(a>max(.001,.05*float(a.max())))
    lost=active&(b<.25*a)
    edges=np.flatnonzero(np.diff(np.r_[False,lost,False]))
    lengths=edges[1::2]-edges[::2]
    return dict(voiced_attenuation_fraction=float(lost.sum()/max(1,active.sum())),
                voiced_gap_max_ms=int(10*max(lengths,default=0)),
                voiced_gaps_ge20ms=int((lengths>=2).sum()))

def active_dropout_fraction(x,y):
    n=len(x)//480*480
    a,b=[np.sqrt(np.mean(z[:n].reshape(-1,480)**2,axis=1)) for z in (x,y)]
    active=a>max(.001,.05*float(a.max()))
    return float(np.mean(b[active]<.25*a[active])) if active.any() else None

def active_rms_ratio(x,y):
    n=len(x)//480*480
    a,b=[np.sqrt(np.mean(z[:n].reshape(-1,480)**2,axis=1)) for z in (x,y)]
    active=a>max(.001,.05*float(a.max()))
    return float(np.median(b[active]/a[active])) if active.any() else None

def band_energy(y):
    f,p=signal.welch(y,FS,nperseg=2048)
    total=max(float(p.sum()),1e-20)
    return [float(10*np.log10(max(float(p[(f>=lo)&(f<hi)].sum())/total,1e-12)))
            for lo,hi in [(0,300),(300,1000),(1000,3000),(3000,8000),(8000,24000)]]

def read_wav(path):
    sr,pcm=wavfile.read(path)
    if sr<=0 or pcm.ndim not in (1,2):
        raise ValueError("Invalid WAV: "+str(path))
    if pcm.dtype.kind=="i":
        pcm=pcm.astype(np.float64)/float(-np.iinfo(pcm.dtype).min)
    elif pcm.dtype.kind=="u":
        mid=(np.iinfo(pcm.dtype).max+1)/2
        pcm=(pcm.astype(np.float64)-mid)/mid
    elif pcm.dtype.kind=="f":
        pcm=pcm.astype(np.float64)
    else:
        raise ValueError("Unsupported WAV PCM: "+str(path))
    if pcm.ndim==2:
        pcm=pcm.mean(axis=1)
    if sr!=FS:
        divisor=math.gcd(sr,FS)
        pcm=signal.resample_poly(pcm,FS//divisor,sr//divisor)
    return pcm.astype("<f4")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline-dir", type=Path, help="Local exact baseline Core.h directory; default pinned GitHub source")
    parser.add_argument("--input", type=Path, action="append", help="Local mono WAV(s), e.g. own singing or speech; default public speech fixtures")
    parser.add_argument("--waves-dir", type=Path, help="Optional local licensed reference WAVs: <stem>-waves-P+7-F+0.wav etc, exact dry input, 48 kHz mono; no normalization")
    args = parser.parse_args()
    psola_self_test(FS)
    args.out.mkdir(parents=True, exist_ok=True)
    sha = subprocess.check_output(["git", "-C", str(ROOT), "rev-parse", "HEAD"], text=True).strip()
    report = {"source_commit": sha, "baseline_commit": BASE if not args.baseline_dir else None, "rows": []}
    with tempfile.TemporaryDirectory(prefix="flux-audition-") as tmp:
        work = Path(tmp)
        probe = work / "probe.cpp"
        probe.write_text(PROBE, encoding="utf-8")
        baseline = args.baseline_dir
        if not baseline:
            baseline = work / "baseline"
            baseline.mkdir()
            (baseline / "Core.h").write_bytes(download(
                "https://raw.githubusercontent.com/masarray/arsonmix/" + BASE + "/engine/builtin_fx/bender/Core.h", 100000))
            (baseline / "SourceFormant.h").write_bytes(download(
                "https://raw.githubusercontent.com/masarray/arsonmix/" + BASE + "/engine/builtin_fx/bender/SourceFormant.h", 100000))
        exes = {}
        for label, src in [("before", baseline), ("after", ROOT / "engine/builtin_fx/bender")]:
            exe = work / label
            subprocess.run(["g++", "-std=c++20", "-O3", "-I" + str(src.resolve()), str(probe), "-o", str(exe)], check=True)
            exes[label] = exe
            chorus=work/("chorus-"+label)
            subprocess.run(["g++","-std=c++20","-O3","-I"+str(src.resolve()),str(ROOT/"tests/bender_chorus.cpp"),"-o",str(chorus)],check=True)
            result=subprocess.check_output([str(chorus)],text=True)
            (args.out/("chorus-"+label+".txt")).write_text(result,encoding="utf-8")
            print("CHORUS "+label+"\n"+result,flush=True)
        formant_exe=work/"source_filter_lab"
        subprocess.run(["g++","-std=c++20","-O3",str(ROOT/"tests/bender_formant_lab.cpp"),"-o",str(formant_exe)],check=True)
        # Same harmonic excitation, known resonance. Compare spectral
        # centroid on the settled section; the experimental filter is not
        # admitted merely because it has no voicing gate.
        tt=np.arange(FS*2)/FS
        synth=sum(.08*np.exp(-.5*((k*100-800)/240)**2)*np.sin(2*np.pi*k*100*tt) for k in range(1,41)).astype("<f4")
        synth.tofile(work/"synthetic.raw")
        for st in (-12,-7,-1.5,1.5,7,12):
            out=work/"synthetic.out"
            subprocess.run([str(formant_exe),str(work/"synthetic.raw"),str(out),str(st)],check=True)
            yy=np.fromfile(out,dtype="<f4")
            ff=np.fft.rfftfreq(FS,1/FS)
            power=abs(np.fft.rfft(yy[-FS:]*np.hanning(FS)))**2
            center=float((ff*power).sum()/power.sum())
            print(json.dumps(dict(formant_lab_synthetic=st,centroid_hz=center,target_centroid_hz=800*2**(st/12),finite=bool(np.isfinite(yy).all()))),flush=True)
        inputs = args.input or []
        if not inputs:
            for name, blob in CLIPS.items():
                url = "https://raw.githubusercontent.com/Stability-AI/stable-codec-demo/" + CORPUS + "/audios/groundtruth_speech/" + name
                data = download(url, 2000000)
                actual = hashlib.sha1(("blob %d\0" % len(data)).encode() + data).hexdigest()
                if actual != blob:
                    raise ValueError("Fixture Git blob digest mismatch: " + name)
                path = work / name
                path.write_bytes(data)
                inputs.append(path)
        for index, path in enumerate(inputs):
            raw = work / "in.raw"
            x = read_wav(path)
            if len(x) < FS//2 or len(x) > 60*FS or not np.isfinite(x).all():
                raise ValueError("Invalid input: " + str(path))
            # One fixed input level for all A/B variants, not independent peak normalization.
            x = (x * (.65 / max(float(np.max(abs(x))), 1e-8))).astype("<f4")
            x.tofile(raw)
            stem = "%02d-%s" % (index, path.stem)
            wavfile.write(args.out / (stem + "-dry.wav"), FS, x)
            trace=None
            oracle=pitch_oracle(x)
            report.setdefault("inputs",[]).append(dict(clip=stem,sha256=hashlib.sha256(x.tobytes()).hexdigest(),band_energy_db=band_energy(x)))
            for pitch, formant in SETTINGS:
                for label, exe in exes.items():
                    result = work / "out.raw"
                    subprocess.run([str(exe), str(raw), str(result), str(pitch), str(formant)], check=True, stdout=subprocess.DEVNULL)
                    rows = np.fromfile(result, dtype="<f4").reshape(-1, 2)
                    y = rows[:, 0]
                    if label=="after" and pitch==formant==0:
                        trace=rows[:,1].copy()
                    if len(y) != len(x) or not np.isfinite(y).all():
                        raise ValueError("Invalid render")
                    if pitch == formant == 0 and not np.array_equal(x, y):
                        raise ValueError("Neutral not exact")
                    wavfile.write(args.out / ("%s-%s-P%+g-F%+g.wav" % (stem, label, pitch, formant)), FS, y)
                    centers=np.arange(len(oracle))*960+960
                    valid=oracle>0
                    tracked=rows[centers,1]
                    resolved=valid&(tracked>0)
                    errors=1200*np.log2(tracked[resolved]/oracle[resolved])
                    row = dict(clip=stem, pitch=pitch, formant=formant, version=label,
                               tracker_resolved=int(resolved.sum()),tracker_correct=int((abs(errors)<=100).sum()),
                               **metrics(x, y, pitch, oracle))
                    report["rows"].append(row)
                    print(json.dumps(row, allow_nan=False), flush=True)
                if pitch==0 and formant!=0:
                    result=work/"lab.raw"
                    subprocess.run([str(formant_exe),str(raw),str(result),str(formant)],check=True)
                    y=np.fromfile(result,dtype="<f4")
                    if len(y)!=len(x) or not np.isfinite(y).all():
                        raise ValueError("Invalid source filter render")
                    wavfile.write(args.out/("%s-source-filter-lab-P%+g-F%+g.wav"%(stem,pitch,formant)),FS,y)
                    row=dict(clip=stem,pitch=pitch,formant=formant,version="source_filter_lab",**metrics(x,y,pitch,oracle))
                    report["rows"].append(row)
                    print(json.dumps(row,allow_nan=False),flush=True)
                if formant==0 and pitch!=0:
                    if trace is None:
                        raise RuntimeError("Neutral detector trace unavailable")
                    y,coverage=psola_render(x,trace,pitch,FS)
                    wavfile.write(args.out/("%s-psola-P%+g-F%+g.wav"%(stem,pitch,formant)),FS,y)
                    row=dict(clip=stem,pitch=pitch,formant=formant,version="psola",**coverage,**metrics(x,y,pitch,oracle))
                    report["rows"].append(row)
                    print(json.dumps(row,allow_nan=False),flush=True)
                if args.waves_dir:
                    ref=args.waves_dir/("%s-waves-P%+g-F%+g.wav"%(stem,pitch,formant))
                    if not ref.is_file():
                        raise FileNotFoundError(ref)
                    sr,y=wavfile.read(ref)
                    if sr!=FS or y.ndim!=1 or len(y)!=len(x):
                        raise ValueError("Reference must be exact-length mono 48 kHz: "+str(ref))
                    if y.dtype.kind=="i":
                        y=y.astype(np.float64)/max(abs(np.iinfo(y.dtype).min),np.iinfo(y.dtype).max)
                    elif y.dtype.kind=="u":
                        y=(y.astype(np.float64)-128)/128
                    elif y.dtype.kind!="f":
                        raise ValueError("Unsupported reference PCM")
                    if not np.isfinite(y).all():
                        raise ValueError("Invalid reference")
                    row=dict(clip=stem,pitch=pitch,formant=formant,version="waves",file_sha256=hashlib.sha256(ref.read_bytes()).hexdigest(),**metrics(x,y,pitch,oracle))
                    report["rows"].append(row)
                    print(json.dumps(row,allow_nan=False),flush=True)
    if not args.input:
        warm=[r for r in report["rows"] if r["version"]=="after" and r["pitch"]==0 and r["formant"]==-1.5]
        if len(warm)!=2 or any(r["voiced_gaps_ge20ms"]!=0 or r["active_dropout_fraction"]>.01 for r in warm) or sum(r["target_hits"] for r in warm)<.95*sum(r["voiced"] for r in warm):
            raise RuntimeError("Warm Vocal source-preserving real speech admission failed")
    (args.out / "metrics.json").write_text(json.dumps(report, indent=2, allow_nan=False), encoding="utf-8")
    (args.out / "README.txt").write_text(
        "FLUX isolated source A/B, 48 kHz mono float WAV. Same input gain for all renders.\n"
        "Before = pinned prior FLUX, after = exact source_commit in metrics.json.\n"
        "Public fixtures: LibriSpeech, Vassil Panayotov et al., https://www.openslr.org/12/ (CC BY 4.0, https://creativecommons.org/licenses/by/4.0/).\n"
        "Retrieved ground-truth excerpts from Stability-AI/stable-codec-demo at " + CORPUS + ". Resampled, gain adjusted and transformed for comparison.\n"
        "Source-filter lab: causal LPC/minimum-phase FIR comparator for pitch=0 only; not linked to product or admitted. Includes Warm Vocal 0/-1.5.\n"
        "PSOLA is offline, pitch-only, and uses the same causal detector trace; no zero-latency claim.\n"
        "Pitch oracle is limited to about 60-667 Hz; octave extremes are descriptive, not admission gates.\n"
        "Licensed Waves renders are optional local inputs; see metrics.json. These metrics are not perceptual parity or live-host evidence.\n"
        "For a direct reference audition, process the dry WAV in licensed Waves Vocal Bender at the named pitch/formant, Mix 100%, modulation/Flatten off; render without normalization.\n",
        encoding="utf-8")

if __name__ == "__main__":
    main()
