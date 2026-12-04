#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import csv
import pathlib
import statistics
import subprocess
import sys

def read(exe):
    p=subprocess.run([exe],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=120)
    print(p.stdout,flush=True)
    rows=[list(map(float,line.split(",")[1:])) for line in p.stdout.splitlines() if line.startswith("m34_warm,")]
    return rows,p.returncode

def main():
    old,new,out=sys.argv[1:]
    out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
    a,ra=read(old);b,rb=read(new)
    with (out/"m34-wet-response.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["version","rate","f0","source_age_ms","warm_step_ms","low_rms","high_rms"])
        for v,rows in (("m33",a),("m34",b)):
            for row in rows:w.writerow([v,*row])
    if ra or rb or len(a)!=15 or len(b)!=15:raise RuntimeError("incomplete latency evidence")
    if any(x[:2]!=y[:2] for x,y in zip(a,b)):raise RuntimeError("mispaired latency fixtures")
    reductions=[x[3]-y[3] for x,y in zip(a,b)]
    support=[min(y[4]/x[4],y[5]/x[5]) for x,y in zip(a,b)]
    print(f"m34_aggregate,median_step_reduction_ms={statistics.median(reductions)},min_step_reduction_ms={min(reductions)},min_support={min(support)}",flush=True)
    if statistics.median(reductions)<8 or min(reductions)<-3 or min(support)<.65:
        raise SystemExit("M3.4 measured wet-response gate failed")
if __name__=="__main__":main()
