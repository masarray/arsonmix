# SPDX-License-Identifier: AGPL-3.0-only
"""Exact-source A/B PCM and allocation gate; timing is observational on shared CI."""
import csv
import statistics
import sys

def load(path):
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    keyed = {tuple(int(r[k]) for k in ("rate", "mode", "quality", "block")): r for r in rows}
    expected = {(r, m, q, b) for r in (32000, 44100, 48000, 88200, 96000, 176400, 192000)
                for m in range(4) for q in range(2) for b in (32, 64, 257)}
    if len(rows) != len(expected) or keyed.keys() != expected:
        raise SystemExit("incomplete performance matrix")
    return keyed

allow_audio_change = len(sys.argv) == 4 and sys.argv[3] == "--continuity-change"
allow_contour_change = len(sys.argv) == 4 and sys.argv[3] == "--balanced-contour-change"
a, b = map(load, sys.argv[1:3])
changed = 0
for key in sorted(a):
    changed += a[key]["pcm_hash"] != b[key]["pcm_hash"]
    # Engine enum: live20=0, balanced32=1, creative48=2, fast12=3.
    changed_profile = allow_contour_change and key[1] in (1, 2) and key[2] == 1
    for field in (("latency",) if allow_audio_change or changed_profile else ("latency", "pcm_hash")):
        if a[key][field] != b[key][field]:
            raise SystemExit(f"M5B parity failed {key}: {field}")
    if int(b[key]["allocations"]) or int(a[key]["allocations"]):
        raise SystemExit(f"audio allocation {key}")
    for rows in (a, b):
        if rows[key]["pcm_hash"] != rows[key[:3] + (32,)]["pcm_hash"]:
            raise SystemExit(f"partition parity failed {key}")
if allow_contour_change:
    print(f"P1 latency and partition parity: {len(b)}/{len(b)}; changed PCM rows: {changed}; all 126 unaffected rows exact; zero ordinary C++ allocations")
elif allow_audio_change:
    print(f"P0 latency and within-version partition parity: {len(b)}/{len(b)}; intentional cross-version PCM differences: {changed}; zero ordinary C++ allocations")
else:
    print(f"M5C exact M5b PCM digest / latency parity: {len(b)}/{len(b)}; zero ordinary C++ allocations")
for quality in (0, 1):
    keys = [k for k in b if k[2] == quality]
    print("quality", quality, "median relative realtime fraction",
          statistics.median(float(b[k]["realtime_fraction"]) / max(1e-12, float(a[k]["realtime_fraction"])) for k in keys))
    for rows, label in ((a, "baseline"), (b, "optimized")):
        print(label, "max p99 budget fraction", max(float(rows[k]["p99_budget"]) for k in keys),
              "max p99.9 budget fraction", max(float(rows[k]["p999_budget"]) for k in keys),
              "deadline misses", sum(int(rows[k]["deadline_misses"]) for k in keys),
              "max storage bytes", max(int(rows[k]["storage_bytes"]) for k in keys))
print("Timing is shared-runner wall clock, not physical ASIO or a hard scheduling guarantee.")
