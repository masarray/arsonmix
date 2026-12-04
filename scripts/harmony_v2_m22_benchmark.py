#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Paired renderer timing on same runner; not a physical ASIO/WCET guarantee."""
import csv
import pathlib
import statistics
import subprocess
import sys

def main():
    old,new,out=sys.argv[1:]
    out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
    configs=[(48000,b,n,3) for b in (64,128,256) for n in (1,4,8,16)]
    configs += [(96000,64,n,3) for n in (1,8,16)]
    configs += [(48000,64,n,1) for n in (1,8,16)]
    fields="rate,block,instances,voices,mean,p95,p99,p999,max,energy".split(",")
    summaries=[]
    with (out/"m22-timing-raw.csv").open("w",newline="") as f:
        writer=csv.writer(f);writer.writerow(["version","round"]+fields)
        for config in configs:
            measurements={"m21":[],"m22":[]}
            for repeat in range(3):
                order=[("m21",old),("m22",new)]
                if repeat%2:order.reverse()
                for name,exe in order:
                    line=subprocess.check_output([exe,*map(str,config)],text=True,timeout=90).strip()
                    values=list(map(float,line.split(",")))
                    if len(values)!=len(fields):raise RuntimeError(line)
                    writer.writerow([name,repeat,*values]);f.flush()
                    measurements[name].append(values[4:])
            med={name:[statistics.median(x[i] for x in vals) for i in range(6)] for name,vals in measurements.items()}
            # Median of 3 repeated per-run summaries. Retain all observed max
            # values in raw CSV; never represent these as certified WCET.
            a,b=med["m21"],med["m22"]
            row=[*config,*a[:5],*b[:5],b[0]/a[0],b[2]/a[2]]
            summaries.append(row)
            print("m22_pair,"+",".join(map(str,row)),flush=True)
    with (out/"m22-timing-summary.csv").open("w",newline="") as f:
        writer=csv.writer(f);writer.writerow(fields[:4]+["m21_"+x for x in fields[4:9]]+["m22_"+x for x in fields[4:9]]+["mean_ratio","p99_ratio"]);writer.writerows(summaries)
    multi=[r for r in summaries if r[2]>=4 and r[3]==3]
    mean=statistics.median(r[-2] for r in multi)
    tail=statistics.median(r[-1] for r in multi)
    print(f"m22_paired_aggregate,{mean},{tail}",flush=True)
    if mean>=.90 or tail>=1.0:raise SystemExit("M2.2 paired optimization threshold failed")

if __name__=="__main__":main()
