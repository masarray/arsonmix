# SPDX-License-Identifier: AGPL-3.0-only
import csv,json,statistics,sys
rows=list(csv.DictReader(open(sys.argv[1],encoding="utf-8")))
assert len(rows)==148,len(rows)
primary=[r for r in rows if int(r["rate"])==48000 and int(r["mode"])==1 and int(r["block"]) in (64,128)]
assert len(primary)==10,len(primary)
def ratio(new,old,items):return statistics.median(float(r[new])/float(r[old]) for r in items)
summary={"scenarios":len(rows),"primary_pairs":len(primary),
 "primary_storage_reduction_pct":100*(1-ratio("final_storage","compat_storage",primary)),
 "primary_cpu_reduction_pct":100*(1-ratio("final_cpu","compat_cpu",primary)),
 "primary_p99_reduction_pct":100*(1-ratio("final_p99","compat_p99",primary)),
 "primary_p999_reduction_pct":100*(1-ratio("final_p999","compat_p999",primary)),
 "primary_overhead_vs_v060_pct":100*(ratio("final_cpu","m6b_cpu",primary)-1),
 "all_median_cpu_reduction_pct":100*(1-ratio("final_cpu","compat_cpu",rows)),
 "compat_deadline_misses":sum(int(r["compat_misses"]) for r in rows),
 "final_deadline_misses":sum(int(r["final_misses"]) for r in rows),
 "final_allocations":sum(int(r["final_allocs"]) for r in rows)}
print("M7A_PERFORMANCE_SUMMARY "+json.dumps(summary,sort_keys=True))
with open(sys.argv[2],"w",encoding="utf-8") as f:json.dump(summary,f,indent=2)
assert summary["final_allocations"]==0 and summary["primary_storage_reduction_pct"]>=20
# Report CPU target as evidence; shared CI timing is not a deterministic physical gate.
