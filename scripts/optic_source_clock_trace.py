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
    plain, instrumented, disabled, reference, qualified, folder, previous = sys.argv[1:]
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
            base_trace=evidence / f"{label}-{preset}-canonical.csv"
            base_pcm=work / "trace-disabled.f32"
            subprocess.run([disabled,*args,str(base_pcm),str(base_trace)],check=True,timeout=30,stdout=subprocess.DEVNULL)
            with base_trace.open(newline="") as f: base_rows=list(csv.DictReader(f))
            if len(base_rows)!=len(rows) or any(a["canonical_hash"]!=b["canonical_hash"] or a["source_sample"]!=b["source_sample"] for a,b in zip(rows,base_rows)):
                raise RuntimeError(f"canonical phase trajectory changed: {label}/{preset}")
            if any(int(r["burst_samples"]) for r in base_rows):raise RuntimeError("disabled residual leaked")
            if preset==12:
                ref_pcm=work/"trace-reference.f32"
                subprocess.run([reference,*args,str(ref_pcm)],check=True,timeout=30,stdout=subprocess.DEVNULL)
                if ref_pcm.read_bytes()!=base_pcm.read_bytes():raise RuntimeError("disabled Demon not exact M2x")
            elif preset in (3,11):
                ref_pcm=work/"trace-reference.f32"
                subprocess.run([qualified,*args,str(ref_pcm)],check=True,timeout=30,stdout=subprocess.DEVNULL)
                if ref_pcm.read_bytes()!=base_pcm.read_bytes():raise RuntimeError("disabled Tiny not exact M2y.3d")
            elif base_pcm.read_bytes()!=normal.read_bytes():
                raise RuntimeError("unmodified character PCM changed")
            correction_hops=sum(int(r["burst_samples"])>0 for r in rows)
            if label=="laugh" and preset==12 and correction_hops==0:raise RuntimeError("missing Demon residual")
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
                if preset!=12 and int(row["burst_samples"]):raise RuntimeError("unexpected character residual")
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
                            correction_hops, "identical"))
    with (evidence/"summary.csv").open("w",newline="") as f:
        w=csv.writer(f)
        w.writerow(["source","preset","samples","hops","unvisited_samples","unvisited_source_energy_sum","source_energy_sum","raw_pcm","residual_hops","canonical_comparison"])
        w.writerows(summary)
    print("source_clock_trace",len(summary),"normal raw PCM identity, disabled reference, canonical trajectory and coverage PASS",flush=True)

if __name__ == "__main__":
    main()
