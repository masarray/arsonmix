# SPDX-License-Identifier: AGPL-3.0-only
import csv, json, statistics, sys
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
 "max_relative_null_db":max((20*__import__("math").log10(max(1e-30,float(r["null_rms"])/max(1e-30,float(r["reference_rms"])))) for r in rows)),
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
assert summary["bit_exact_pairs"]==len(rows), "strict bit-exact gate: diagnostic evidence only"
