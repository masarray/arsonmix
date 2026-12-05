#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Offline M2y read-clock evidence; never use the trace build for timing."""
import csv
import math
import pathlib
import subprocess
import sys
from optic_m2_corpus import RATE, read_clip, save_float

def main():
    plain, instrumented, folder, previous, *extra = sys.argv[1:]
    if len(extra)>1: raise RuntimeError('optional offline experiment executable')
    experiment = extra[0] if extra else None
    previous = pathlib.Path(previous)
    work = pathlib.Path(folder)
    evidence = work / "evidence" / "source-clock"
    evidence.mkdir(parents=True, exist_ok=True)
    raw, normal, traced = (work / x for x in ("trace-input.f32", "trace-normal.f32", "trace-output.f32"))
    cases = (
        ("laugh", "laugh.ogg", (0, 1, 2, 3, 11, 12)),
        ("speech_effort_1001", "1001_IEO_ANG_HI.wav", (3, 11, 12)),
        ("speech_effort_1031", "1031_IEO_ANG_HI.wav", (12,)),
        ("speech_female", previous / "198-209-0000.ogg", (12,)),
        ("speech_male", previous / "5703-47212-0000.ogg", (12,)),
        ("sing_controlled", "synthetic_melody.wav", (3, 11, 12)),
        ("neutral_cursor_control", "laugh.ogg", (9,)),
    )
    summary = []
    for label, name, profiles in cases:
        dry = read_clip(work / name, raw)
        dry = dry[:len(dry)//4*4]
        save_float(raw, dry)
        for preset in profiles:
            trace = evidence / f"{label}-{preset}.csv"
            args = [str(raw), str(RATE), str(preset), "5"]
            subprocess.run([plain, *args, str(normal)], check=True, timeout=30, stdout=subprocess.DEVNULL)
            subprocess.run([instrumented, *args, str(traced), str(trace)], check=True, timeout=30, stdout=subprocess.DEVNULL)
            if normal.read_bytes() != traced.read_bytes() or traced.stat().st_size != len(dry)*4:
                raise RuntimeError(f"trace changed raw PCM: {label}/{preset}")
            with trace.open(newline="") as f:
                rows = list(csv.DictReader(f))
            # Product baseline stays unchanged. Optional experiment is
            # compiled ONLY with the offline trace macro; compare bit-level
            # canonical trajectory on targeted fixtures, never admit audio.
            experiment_hops = 0
            if experiment and preset==12 and label in ("laugh","sing_controlled","speech_female"):
                exp_trace=evidence / f"{label}-{preset}-experiment.csv"
                exp_pcm=work / "trace-experiment.f32"
                subprocess.run([experiment,*args,str(exp_pcm),str(exp_trace)],check=True,timeout=30,stdout=subprocess.DEVNULL)
                with exp_trace.open(newline="") as f: exp_rows=list(csv.DictReader(f))
                if len(exp_rows)!=len(rows) or any(a["canonical_hash"]!=b["canonical_hash"] or a["source_sample"]!=b["source_sample"] for a,b in zip(rows,exp_rows)):
                    raise RuntimeError(f"canonical phase trajectory changed: {label}/{preset}")
                experiment_hops=sum(int(r["burst_samples"])>0 for r in exp_rows)
                if label=="laugh" and experiment_hops==0:raise RuntimeError("missing experiment intervention")
                if label=="sing_controlled" and experiment_hops:raise RuntimeError("experimental melody intervention")
                if label=="sing_controlled" and exp_pcm.read_bytes()!=normal.read_bytes():raise RuntimeError("experimental melody PCM changed")
                print("canonical_phase_handoff",label,len(rows),"identical",experiment_hops,flush=True)
            start = 0
            for row in rows:
                count = int(row["count"])
                if int(row["source_sample"]) != start or not 0 < count <= round(RATE*.008):
                    raise RuntimeError("noncontiguous trace")
                if not all(math.isfinite(float(v)) for v in row.values()):
                    raise RuntimeError("nonfinite trace")
                if not 0 <= int(row["unvisited_samples"]) <= count or not 0 <= int(row["grain_samples"]) <= count:
                    raise RuntimeError("invalid occupancy")
                if not 0 <= float(row["mean_grain_weight"]) <= 1.00001:
                    raise RuntimeError("invalid grain weight")
                if not 0<=int(row["burst_samples"])<=count or not 0<=float(row["mean_burst_weight"])<=1.00001:
                    raise RuntimeError("invalid burst coverage")
                if int(row["burst_samples"]):raise RuntimeError("offline overlay leaked into normal trace")
                if preset == 9:
                    if (int(row["unvisited_samples"]) or abs(float(row["mean_center_occupancy"])-1)>1e-6
                            or float(row["mean_abs_cursor_error_samples"])>1e-6
                            or abs(float(row["source_energy"])-float(row["wave_energy"]))>1e-8):
                        raise RuntimeError("neutral cursor control")
                start += count
            if start != len(dry):
                raise RuntimeError("trace length")
            summary.append((label, preset, len(dry), len(rows), sum(int(r["unvisited_samples"]) for r in rows),
                            sum(float(r["unvisited_source_energy"])*int(r["count"]) for r in rows),
                            sum(float(r["source_energy"])*int(r["count"]) for r in rows), "identical",
                            experiment_hops, "identical" if experiment and preset==12 and label in ("laugh","sing_controlled","speech_female") else "not compared"))
    with (evidence/"summary.csv").open("w",newline="") as f:
        w=csv.writer(f)
        w.writerow(["source","preset","samples","hops","unvisited_samples","unvisited_source_energy_sum","source_energy_sum","raw_pcm","experiment_burst_hops","canonical_comparison"])
        w.writerows(summary)
    print("source_clock_trace",len(summary),"normal raw PCM identity and coverage PASS",flush=True)

if __name__ == "__main__":
    main()
