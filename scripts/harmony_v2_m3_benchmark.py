#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Direct M2.2/M3 paired timing; steady and changing musical workload."""
import csv
import math
import pathlib
import statistics
import subprocess
import sys

def main():
    old,new,out=sys.argv[1:4]
    labels=sys.argv[4:] or ["m22","m3"]
    if len(labels)!=2:raise ValueError("expected two version labels")
    prev,candidate=labels
    out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
    configs=[(48000,64,1,3),(48000,64,8,3),(48000,64,16,3),
             (48000,256,16,3),(96000,64,8,3),(96000,64,16,3)]
    fields="rate,block,instances,voices,mean,p95,p99,p999,max,energy".split(",")
    summary=[]
    with (out/"m3-paired-raw.csv").open("w",newline="") as f:
        writer=csv.writer(f);writer.writerow(["scenario","version","round"]+fields)
        for scenario in ("steady","dynamic"):
            for config in configs:
                runs={prev:[],candidate:[]}
                for repeat in range(3):
                    order=[(prev,old),(candidate,new)]
                    if repeat%2:order.reverse()
                    for version,exe in order:
                        args=[exe,*map(str,config)]
                        if scenario=="dynamic":args.append(scenario)
                        values=list(map(float,subprocess.check_output(args,text=True,timeout=90).strip().split(",")))
                        if len(values)!=len(fields) or not all(math.isfinite(x) for x in values) or min(values[4:])<=0:
                            raise RuntimeError("invalid timing evidence")
                        writer.writerow([scenario,version,repeat,*values]);f.flush()
                        runs[version].append(values[4:])
                a,b=([statistics.median(x[i] for x in runs[v]) for i in range(5)] for v in labels)
                row=[scenario,*config,*a,*b,b[0]/a[0],b[2]/a[2]]
                summary.append(row)
                print(candidate+"_pair,"+",".join(map(str,row)),flush=True)
    with (out/"m3-paired-summary.csv").open("w",newline="") as f:
        writer=csv.writer(f);writer.writerow(["scenario",*fields[:4],*[prev+"_"+x for x in fields[4:9]],*[candidate+"_"+x for x in fields[4:9]],"mean_ratio","p99_ratio"]);writer.writerows(summary)
    failed=False
    for scenario in ("steady","dynamic"):
        multi=[r for r in summary if r[0]==scenario and r[3]>=8]
        mean=statistics.median(r[-2] for r in multi);p99=statistics.median(r[-1] for r in multi)
        print(f"{candidate}_paired_aggregate,{scenario},{mean},{p99}",flush=True)
        # Preserve M2.2's gain while allowing bounded gesture work and
        # normal shared-runner timing variation. Not certified WCET.
        failed |= mean>1.10 or p99>1.15
    if failed:raise SystemExit("M3 direct M2.2 performance regression threshold failed")

if __name__=="__main__":main()
