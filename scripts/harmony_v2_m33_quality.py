#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import csv
import pathlib
import statistics
import subprocess
import sys

def read(exe):
    p=subprocess.run([exe],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=120)
    print(p.stdout,flush=True)
    rows=[line.split(",") for line in p.stdout.splitlines() if line.startswith("m33_")]
    return rows,p.returncode

def main():
    old,new,out=sys.argv[1:]
    out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
    a,ra=read(old);b,rb=read(new)
    with (out/"m33-natural-pcm.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["version","metric","rate","values..."])
        for label,rows in (("m32",a),("m33",b)):
            for row in rows:w.writerow([label,*row])
    if ra or rb or len(a)!=20 or len(b)!=20:raise RuntimeError("incomplete M3.3 evidence")
    old_t=[list(map(float,r[2:])) for r in a if r[0]=="m33_transition"]
    new_t=[list(map(float,r[2:])) for r in b if r[0]=="m33_transition"]
    old_f=[float(r[4]) for r in a if r[0]=="m33_formant"]
    new_f=[float(r[4]) for r in b if r[0]=="m33_formant"]
    leakage=[(y[1]/y[0])/max(x[1]/x[0],1.e-9) for x,y in zip(old_t,new_t)]
    support=[min(y[0]/x[0],y[2]/x[2]) for x,y in zip(old_t,new_t)]
    spectral=statistics.mean(new_f)-statistics.mean(old_f)
    print(f"m33_aggregate,leakage_ratio={statistics.median(leakage)},min_voiced_support={min(support)},spectral_error_delta_db={spectral}",flush=True)
    if statistics.median(leakage)>.85 or min(support)<.70 or spectral>1.0:
        raise SystemExit("M3.3 relative natural-rendering regression gate failed")
if __name__=="__main__":main()
