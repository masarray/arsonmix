#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import csv
import array
import wave
import pathlib
import statistics
import subprocess
import sys

def read(exe):
    p=subprocess.run([exe],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=120)
    print(p.stdout,flush=True)
    rows=[list(map(float,line.split(",")[1:])) for line in p.stdout.splitlines() if line.startswith("m34_warm,")]
    retier=[list(map(float,line.split(",")[1:])) for line in p.stdout.splitlines() if line.startswith("m34_retier,")]
    return rows,retier,p.returncode

def main():
    old,new,out=sys.argv[1:]
    out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
    a,ta,ra=read(old);b,tb,rb=read(new)
    with (out/"m34-wet-response.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["version","rate","f0","source_age_ms","warm_step_ms","low_rms","high_rms","cold_acquisition_ms"])
        for v,rows in (("m33",a),("m34",b)):
            for row in rows:w.writerow([v,*row])
    if ra or rb or len(a)!=15 or len(b)!=15 or len(ta)!=5 or len(tb)!=5:raise RuntimeError("incomplete latency evidence")
    with (out/"m34-retier.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["version","rate","short_samples","long_samples","held_samples","reentry_samples","early_rms","bass_rms","return_rms","reentry_rms"])
        for v,rows in (("m33",ta),("m34",tb)):
            for row in rows:w.writerow([v,*row])
    retier_support=min(y[i]/x[i] for x,y in zip(ta,tb) for i in range(5,9))
    if retier_support<.65:raise RuntimeError("M3.4 retier voiced support gate failed")
    if any(x[:2]!=y[:2] for x,y in zip(a,b)):raise RuntimeError("mispaired latency fixtures")
    reductions=[x[3]-y[3] for x,y in zip(a,b)]
    support=[min(y[4]/x[4],y[5]/x[5]) for x,y in zip(a,b)]
    print(f"m34_aggregate,median_step_reduction_ms={statistics.median(reductions)},min_step_reduction_ms={min(reductions)},min_support={min(support)}",flush=True)
    cold=[y[6]-x[6] for x,y in zip(a,b)]
    print(f"m34_cold,median_delta_ms={statistics.median(cold)},max_delta_ms={max(cold)},retier_support={retier_support}",flush=True)
    if statistics.median(reductions)<8 or min(reductions)<-3 or min(support)<.65 or max(cold)>12:
        raise SystemExit("M3.4 measured wet-response gate failed")
    # The earlier pinned corpus step verified and downloaded the source WAVs.
    # Measure wet-only support; summed dry must not hide a lost harmony voice.
    from harmony_vocalset_qualification import CLIPS
    names=("f1_long_straight_a.wav","f1_long_straight_i.wav","m1_long_straight_a.wav","m2_long_straight_i.wav")
    with (out/"m34-singers.csv").open("w",newline="") as f:
        w=csv.writer(f);w.writerow(["clip","blob","version","rate","wet_rms","supported_fraction","mean_nominal_age_ms"])
        for name in names:
            with wave.open(str(out.parent/name),"rb") as wav:
                rate=wav.getframerate();wav.setpos(rate);samples=array.array("h",wav.readframes(min(4*rate,wav.getnframes()-rate)))
            if sys.byteorder!="little":samples.byteswap()
            peak=max(abs(x) for x in samples);raw=out.parent/"m34-singer.f32";raw.write_bytes(array.array("f",(x*.25/peak for x in samples)).tobytes())
            rows=[]
            for label,exe in (("m33",old),("m34",new)):
                line=subprocess.check_output([exe,str(raw),str(rate)],text=True,timeout=90).strip();print(name+","+label+","+line,flush=True)
                row=list(map(float,line.split(",")[1:]));rows.append(row);w.writerow([name,CLIPS[name][0],label,*row])
            a,b=rows
            if b[1]<.65*a[1] or b[2]<a[2]-.15 or b[3]>40.01:raise RuntimeError("M3.4 isolated singer backing regression: "+name)
if __name__=="__main__":main()
