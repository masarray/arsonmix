#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import csv
import pathlib
import statistics
import subprocess
import sys

def read(exe):
    p=subprocess.run([exe],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=150)
    print(p.stdout,flush=True)
    return [line.split(",") for line in p.stdout.splitlines() if line.startswith("m35_")],p.returncode

def main():
    old,new,out=sys.argv[1:]
    out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
    a,ra=read(old);b,rb=read(new)
    with (out/"m35-acoustic.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["version","metric","rate","values..."])
        for name,rows in (("m34",a),("m35",b)):
            for row in rows:w.writerow([name,*row])
    if ra or rb or len(a)!=60 or len(b)!=60:raise RuntimeError("incomplete final acoustic evidence")
    def rows(data,metric):return [list(map(float,r[1:])) for r in data if r[0]==metric]
    x,y=rows(a,"m35_onset"),rows(b,"m35_onset")
    gain=[u[4]-v[4] for u,v in zip(x,y)]
    pitch=[u[3]-v[3] for u,v in zip(x,y)]
    support=min(v[6]/u[6] for u,v in zip(x,y))
    errors=max(v[5] for v in y)
    print(f"m35_acquisition,median_pitch_gain_ms={statistics.median(pitch)},median_wet_gain_ms={statistics.median(gain)},worst_wet_gain_ms={min(gain)},max_initial_error_cents={errors},min_support={support}",flush=True)
    if statistics.median(gain)<8 or min(gain)<-5 or errors>50 or support<.65:raise RuntimeError("M3.5 acquisition gate failed")
    x,y=rows(a,"m35_formant"),rows(b,"m35_formant")
    delta=statistics.mean(v[3]-u[3] for u,v in zip(x,y))
    print(f"m35_formant_aggregate,error_delta_db={delta}",flush=True)
    for i in range(0,15,3):
        low,neutral,high=y[i:i+3]
        spread=high[2]-low[2]
        print(f"m35_formant_range,{low[0]},{spread},{low[4]},{neutral[4]},{high[4]}",flush=True)
        if not low[2]+15<neutral[2]<high[2]-15 or min(low[4],neutral[4],high[4])<3:raise RuntimeError("M3.5 formant responsiveness gate failed")
    if delta>.5:raise RuntimeError("M3.5 spectral error gate failed")
if __name__=="__main__":main()
