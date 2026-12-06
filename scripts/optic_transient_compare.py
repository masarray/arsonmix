#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Compare the exact same transient fixture compiled against pinned M2i."""
import csv
import pathlib
import subprocess
import sys

def run(exe):
    lines=subprocess.check_output([exe],text=True).splitlines()
    rows={}
    for line in lines:
        label,shift,missing,excess,centroid,energy=line.split(",")
        if label!="transient_fixture": raise RuntimeError("invalid fixture")
        rows[float(shift)]=(int(missing),int(excess),float(centroid),float(energy))
    if set(rows)!={6.,12.,-12.}: raise RuntimeError("incomplete transient fixture")
    return rows

def main():
    old,new,output=sys.argv[1:]
    a,b=run(old),run(new)
    path=pathlib.Path(output)
    path.parent.mkdir(parents=True,exist_ok=True)
    failures=[]
    with path.open("w",newline="",encoding="utf-8") as f:
        w=csv.writer(f);w.writerow(["pitch_st","baseline_missing","current_missing","baseline_energy_excess","current_energy_excess","baseline_centroid_error_ms","current_centroid_error_ms","baseline_abs_energy_error_db","current_abs_energy_error_db"])
        for shift in sorted(a):
            m,e,c,d=a[shift];mm,ee,cc,dd=b[shift]
            w.writerow([shift,m,mm,e,ee,c,cc,d,dd])
            print("transient_pair",shift,a[shift],b[shift],flush=True)
            # No increased missing/excess event counts. Allow 1 ms / 1 dB
            # noninferiority for timing/energy error, not perceptual admission.
            if mm>m or ee>e or cc>c+1 or dd>d+1 or (shift==-12. and (mm>0 or ee>4 or cc>5 or dd>2.5)):
                failures.append(str(shift))
    if failures: raise RuntimeError("transient regression: "+", ".join(failures))
if __name__=="__main__":main()
