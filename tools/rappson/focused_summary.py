# SPDX-License-Identifier: AGPL-3.0-only
import csv, json, math, statistics, sys
rows=list(csv.DictReader(open(sys.argv[1],encoding="utf-8")))
assert len(rows)==232, len(rows) # 7*4*2*4 + 8 repeat runs
assert all(int(r["legacy_allocs"])==int(r["focus_allocs"])==0 for r in rows)
primary=[r for r in rows if int(r["rate"])==48000 and int(r["mode"])==1 and int(r["block"]) in (64,128)]
assert len(primary)==12,len(primary)
ratio=lambda r,new,old:float(r[new])/float(r[old])
summary={"pairs":len(rows),"primary_pairs":len(primary),
 "bit_exact_pairs":sum(r["legacy_hash"]==r["focus_hash"] and float(r["max_delta"])==0 for r in rows),
 "max_abs_delta":max(float(r["max_delta"]) for r in rows),
 "max_null_rms":max(float(r["null_rms"]) for r in rows),
 "max_relative_null_db":max((20*math.log10(max(1e-30,float(r["null_rms"])/max(1e-30,float(r["reference_rms"])))) for r in rows)),
 "primary_storage_reduction_pct":100*(1-statistics.median(ratio(r,"focus_storage","legacy_storage") for r in primary)),
 "primary_cpu_reduction_pct":100*(1-statistics.median(ratio(r,"focus_cpu","legacy_cpu") for r in primary)),
 "primary_p99_reduction_pct":100*(1-statistics.median(ratio(r,"focus_p99","legacy_p99") for r in primary)),
 "all_median_cpu_reduction_pct":100*(1-statistics.median(ratio(r,"focus_cpu","legacy_cpu") for r in rows)),
 "legacy_observed_deadline_misses":sum(int(r["legacy_misses"]) for r in rows),
 "focus_observed_deadline_misses":sum(int(r["focus_misses"]) for r in rows),
 "storage_target_met":all(ratio(r,"focus_storage","legacy_storage")<=.8 for r in primary),
 "cpu_target_met":statistics.median(ratio(r,"focus_cpu","legacy_cpu") for r in primary)<=.9}
print("RAPPSON_FOCUSED_SUMMARY "+json.dumps(summary,sort_keys=True))
with open(sys.argv[2],"w",encoding="utf-8") as f:json.dump(summary,f,indent=2)
# CPU goal is reported rather than used as a flaky shared-runner hard gate.
# Final M6A admission needs physical repeated benchmark, not CI timing alone.
assert summary["storage_target_met"],summary
# 2026-12-05 diagnostic run 47503917000: all scalar pairs exact; optimized
# differences are bounded to 5.96e-8 peak / -158.7 dB relative RMS null.
# Mathematical equivalence is proved in the scalar run; production optimized
# arithmetic must retain an independently tiny bound, not simply "sounds same".
if len(sys.argv)>3 and sys.argv[3]=="--scalar":
    assert summary["bit_exact_pairs"]==len(rows), "scalar cross-engine bit-exact gate"
else:
    assert summary["max_abs_delta"]<=2**-23, "optimized peak residual exceeds one float epsilon at unity"
    assert summary["max_relative_null_db"]<=-140., "optimized relative RMS null regression"
print("RAPPSON_FOCUSED_EQUIVALENCE_PASS", "scalar" if len(sys.argv)>3 else "optimized")
