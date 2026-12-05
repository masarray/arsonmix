# SPDX-License-Identifier: AGPL-3.0-only
"""M7A paired vocal ablation against frozen v0.6.0."""
import array, csv, hashlib, json, math, pathlib, statistics, subprocess, sys
from qualify_vocals import CLIPS, REV, download, pcm, wav, continuity_metrics
def run(exe, variant, rate, block, humanize, src, dst):
    s=subprocess.run([str(exe),variant,str(rate),str(block),str(humanize),str(src),str(dst)],capture_output=True,text=True,check=True,timeout=90)
    return dict(x.split("=",1) for x in s.stdout.split())
def main():
    exe,out=pathlib.Path(sys.argv[1]).resolve(),pathlib.Path(sys.argv[2]).resolve()
    out.mkdir(parents=True,exist_ok=True)
    (out/"ATTRIBUTION.txt").write_text("VocalSet (Wilkins et al., ISMIR 2018), CC BY 4.0. https://zenodo.org/records/1442513 ; https://creativecommons.org/licenses/by/4.0/\nPinned mirror "+REV+". Four-second energy-selected sustained-vowel crops, processed and latency-aligned with shared peak-safe gain. No musical target annotations or subjective listening claims.\n",encoding="utf-8")
    rows=[];fail=[]
    for name,(sha,size) in CLIPS.items():
        source=out/name;download(name,sha,size,source)
        rate,original=pcm(source)
        span=min(len(original),4*rate)
        start=max(range(0,max(1,len(original)-span+1),rate//2),key=lambda i:sum(v*v for v in original[i:i+span]))
        dry=original[start:start+span];src=out/"source.f32";src.write_bytes(dry.tobytes())
        for humanize in (0,70,100):
            res={}; aligned={}
            for variant in ("high","timed","m7a"):
                dst=out/"render.f32"
                m=run(exe,variant,rate,64,humanize,src,dst)
                raw=dst.read_bytes();m2=run(exe,variant,rate,257,humanize,src,dst)
                assert raw==dst.read_bytes(),(name,variant,humanize,"partition")
                delay=int(m["latency"]);assert delay==round(rate*.032)
                y=array.array("f");y.frombytes(raw)
                assert len(y)==span+delay and all(math.isfinite(v) for v in y)
                aligned[variant]=y[delay:]
                c=continuity_metrics(dry,aligned[variant],rate)
                res[variant]={**m,**c,"hash":hashlib.sha256(raw).hexdigest()}
                assert int(m["voiced_ticks"])>50
            a,b=res["high"],res["timed"]
            assert a["voiced_ticks"]==b["voiced_ticks"],(name,"voicing parity")
            # Prior continuity bounds independently applied to both ablations.
            for stage,base,next_ in (("timed",a,b),("seam",b,res["m7a"]),("combined",a,res["m7a"])):
                assert base["voiced_ticks"]==next_["voiced_ticks"],(name,stage,"voicing parity")
                if next_["dip_pct"]>base["dip_pct"]+.25:fail.append((name,humanize,stage,"dip_pct",base["dip_pct"],next_["dip_pct"]))
                if next_["p05_db"]<base["p05_db"]-.75:fail.append((name,humanize,stage,"p05_db",base["p05_db"],next_["p05_db"]))
                if next_["max_second_diff"]>base["max_second_diff"]*1.15+1.e-6:fail.append((name,humanize,stage,"max_second_diff",base["max_second_diff"],next_["max_second_diff"]))
            if True:
                gain=min(1.,.98/max(1.e-9,max(abs(v) for y in aligned.values() for v in y)))
                for variant,y in aligned.items():wav(out/f"{source.stem}-h{humanize}-{variant}.wav",rate,y,gain)
                wav(out/f"{source.stem}-h{humanize}-dry.wav",rate,dry,gain)
            row={"clip":name,"blob_sha":sha,"rate":rate,"humanize":humanize,**{f"{variant}_{k}":v for variant,m in res.items() for k,v in m.items()}}
            rows.append(row);print("M7A_REAL "+json.dumps(row),flush=True)
        source.unlink()
    for n in ("source.f32","render.f32"):(out/n).unlink(missing_ok=True)
    with (out/"metrics.csv").open("w",newline="") as f:
        writer=csv.DictWriter(f,fieldnames=list(rows[0]));writer.writeheader();writer.writerows(rows)
    expressive=[x for x in rows if x["humanize"]]
    summary={"clips":len(CLIPS),"conditions":len(rows),
        "old_switches":sum(int(x["high_switches"]) for x in expressive),
        "new_switches":sum(int(x["m7a_switches"]) for x in expressive),
        "old_dip_pct":statistics.mean(x["high_dip_pct"] for x in rows),
        "new_dip_pct":statistics.mean(x["m7a_dip_pct"] for x in rows),
        "median_cpu_ratio":statistics.median(float(x["m7a_realtime_fraction"])/float(x["high_realtime_fraction"]) for x in rows),
        "continuity_failures":fail}
    (out/"summary.json").write_text(json.dumps(summary,indent=2),encoding="utf-8")
    print("M7A_REAL_SUMMARY "+json.dumps(summary),flush=True)
    assert not fail,fail
if __name__=="__main__":main()
