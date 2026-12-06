#!/usr/bin/env python3
"""Exact-source speech audition and controlled A/B metrics; not a Waves parity oracle."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import urllib.request

import numpy as np
from scipy import signal
from scipy.io import wavfile
from bender_m1c_diagnostics import PROBE, FS, pitch_oracle, envelope_correlation

BASE = "a37c8fe721e22491585e22de187c77ef3d1cd88b"
CORPUS = "9388a431e40ecb121018997686bff570967d84b0"
CLIPS = {
    "1089-134691-0001.wav": "cf4e5fa075c2d58b2babe8c8f9c6972772a734ee",
    "121-121726-0010.wav": "00ea5a5e45c2f295a29692df5b9b054f011e0eaf",
}
SETTINGS = [(0, 0), (7, 0), (-7, 0), (0, 7), (0, -7), (7, 4), (-7, -4), (12, 12), (-12, -12)]
ROOT = Path(__file__).resolve().parents[1]

def download(url, limit):
    with urllib.request.urlopen(url, timeout=30) as f:
        data = f.read(limit + 1)
    if len(data) > limit:
        raise ValueError("Oversized download: " + url)
    return data

def metrics(x, y, pitch):
    a, b = pitch_oracle(x), pitch_oracle(y)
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
                envelope_corr=envelope_correlation(x, y))

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline-dir", type=Path, help="Local exact baseline Core.h directory; default pinned GitHub source")
    parser.add_argument("--input", type=Path, action="append", help="Local mono WAV(s), e.g. own singing or speech; default public speech fixtures")
    args = parser.parse_args()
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
        exes = {}
        for label, src in [("before", baseline), ("after", ROOT / "engine/builtin_fx/bender")]:
            exe = work / label
            subprocess.run(["g++", "-std=c++20", "-O3", "-I" + str(src.resolve()), str(probe), "-o", str(exe)], check=True)
            exes[label] = exe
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
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(path), "-ac", "1", "-ar", str(FS), "-f", "f32le", str(raw)], check=True)
            x = np.fromfile(raw, dtype="<f4")
            if len(x) < FS//2 or len(x) > 60*FS or not np.isfinite(x).all():
                raise ValueError("Invalid input: " + str(path))
            # One fixed input level for all A/B variants, not independent peak normalization.
            x = (x * (.65 / max(float(np.max(abs(x))), 1e-8))).astype("<f4")
            x.tofile(raw)
            stem = "%02d-%s" % (index, path.stem)
            wavfile.write(args.out / (stem + "-dry.wav"), FS, x)
            for pitch, formant in SETTINGS:
                for label, exe in exes.items():
                    result = work / "out.raw"
                    subprocess.run([str(exe), str(raw), str(result), str(pitch), str(formant)], check=True, stdout=subprocess.DEVNULL)
                    rows = np.fromfile(result, dtype="<f4").reshape(-1, 2)
                    y = rows[:, 0]
                    if len(y) != len(x) or not np.isfinite(y).all():
                        raise ValueError("Invalid render")
                    if pitch == formant == 0 and not np.array_equal(x, y):
                        raise ValueError("Neutral not exact")
                    wavfile.write(args.out / ("%s-%s-P%+d-F%+d.wav" % (stem, label, pitch, formant)), FS, y)
                    row = dict(clip=stem, pitch=pitch, formant=formant, version=label, **metrics(x, y, pitch))
                    report["rows"].append(row)
                    print(json.dumps(row, allow_nan=False), flush=True)
    (args.out / "metrics.json").write_text(json.dumps(report, indent=2, allow_nan=False), encoding="utf-8")
    (args.out / "README.txt").write_text(
        "FLUX isolated source A/B, 48 kHz mono float WAV. Same input gain for all renders.\n"
        "Before = pinned prior FLUX, after = exact source_commit in metrics.json.\n"
        "Public fixtures: LibriSpeech, Vassil Panayotov et al., https://www.openslr.org/12/ (CC BY 4.0, https://creativecommons.org/licenses/by/4.0/).\n"
        "Retrieved ground-truth excerpts from Stability-AI/stable-codec-demo at " + CORPUS + ". Resampled, gain adjusted and transformed for comparison.\n"
        "No Waves render supplied. These are not perceptual parity or live-host evidence.\n"
        "For a direct reference audition, process the dry WAV in licensed Waves Vocal Bender at the named pitch/formant, Mix 100%, modulation/Flatten off; render without normalization.\n",
        encoding="utf-8")

if __name__ == "__main__":
    main()
