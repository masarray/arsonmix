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
    plain, instrumented, folder = sys.argv[1:]
    work = pathlib.Path(folder)
    evidence = work / "evidence" / "source-clock"
    evidence.mkdir(parents=True, exist_ok=True)
    raw, normal, traced = (work / x for x in ("trace-input.f32", "trace-normal.f32", "trace-output.f32"))
    cases = (
        ("laugh", "laugh.ogg", (0, 1, 2, 3, 11, 12)),
        ("speech_effort_1001", "1001_IEO_ANG_HI.wav", (3, 11, 12)),
        ("speech_effort_1031", "1031_IEO_ANG_HI.wav", (12,)),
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
                state, source, begin, end = (int(row[k]) for k in ("read_period_state","source_period_state","start_period_state","end_period_state"))
                bias = float(row["clock_bias_samples"])
                if any(v not in (-1,0,1,2,3) for v in (state,source,begin,end)):
                    raise RuntimeError("invalid period state")
                if bias and (preset != 12 or any(v!=2 for v in (state,source,begin,end)) or bias != round(RATE*.008*.5)):
                    raise RuntimeError("source-time scheduling contract")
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
                            sum(float(r["clock_bias_samples"])!=0 for r in rows),
                            sum(any(int(r[k])==3 for k in ("source_period_state","start_period_state","end_period_state")) for r in rows)))
    with (evidence/"summary.csv").open("w",newline="") as f:
        w=csv.writer(f)
        w.writerow(["source","preset","samples","hops","unvisited_samples","unvisited_source_energy_sum","source_energy_sum","raw_pcm","recentered_hops","voiced_source_veto_hops"])
        w.writerows(summary)
    print("source_clock_trace",len(summary),"raw PCM identity and coverage PASS",flush=True)

if __name__ == "__main__":
    main()
