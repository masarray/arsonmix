# SPDX-License-Identifier: AGPL-3.0-only
"""Paired connected read speech + held-out sustained singing, no subjective scores."""
import array, csv, concurrent.futures, hashlib, json, math, pathlib, statistics, sys
from qualify_m7a import run
from qualify_speech import get_clip
from qualify_vocals import download, pcm, wav, continuity_metrics, REV
# Fixed speakers / vowels, not selected by result. Do not redistribute PTDB raw/derivatives.
SPEAKERS=("F02","F04","F07","F09","M02","M04","M07","M09")
SING={"f2_long_straight_a.wav":("9ea8d2066cfa82a61499c6b81e4f181e1b3f1770",1055986),
      "f3_long_straight_i.wav":("4f2f9bf98d8b69becc74e57ee3189fb655c5e598",942854),
      "f4_long_straight_o.wav":("7c0497333b95aec2a77b29e2c4835f42834aeebe",983662),
      "m1_long_straight_i.wav":("6b21881a24e0ec17afab623512937983b5049abd",897668),
      "m3_long_straight_a.wav":("8b56049761e620000620ef77838a76e363b5b48a",1037528),
      "m4_long_straight_o.wav":("9ba6360132ad1354b426e83043fd18d1e7da5963",649850),
      "m5_long_straight_u.wav":("b2b4720dbe7b85b171520853423d3552f14dea66",954328)}
# m1 is a frozen regression reference; six other singers are held out.
VARIANTS=("m7a","m7b")
def rendered(exe,out,data,rate,variant,h):
    src=out/"source.f32";dst=out/"render.f32";src.write_bytes(data.tobytes())
    meta=run(exe,variant,rate,64,h,src,dst);raw=dst.read_bytes()
    run(exe,variant,rate,257,h,src,dst);assert raw==dst.read_bytes(),(variant,"partition")
    y=array.array("f");y.frombytes(raw);delay=int(meta["latency"])
    assert delay==round(rate*.032) and len(y)==len(data)+delay and all(math.isfinite(v) for v in y)
    return y[delay:],meta
def unvoiced_error(x,y,refs,offset):
    # Conservative core of reference-unvoiced run. Three adjacent reference
    # frames unvoiced; separate boundary metric for immediate voiced neighbors.
    result={"core_e":0.,"core_p":0.,"edge_e":0.,"edge_p":0.,"core_frames":0,"edge_frames":0}
    voice=[r[0]>0 and r[1]>=.5 for r in refs]
    for i in range(1,len(voice)-1):
        if voice[i]:continue
        k="edge" if voice[i-1] or voice[i+1] else "core"
        at=(i*10+offset)*48
        if at<96 or at+96>len(x):continue
        for j in range(at-96,at+96):
            result[k+"_e"]+=(x[j]-y[j])**2;result[k+"_p"]+=x[j]**2
        result[k+"_frames"]+=1
    return result
def compare(name,kind,h,x,rate,refs=None):
    metrics={};rendered_pcm={};meta={}
    for v in VARIANTS:
        y,m=rendered(EXE,OUT,x,rate,v,h);rendered_pcm[v]=y;meta[v]=m
        metrics[v]={**continuity_metrics(x,y,rate),**{k:float(m[k]) for k in ("voiced_ticks","switches","realtime_fraction")}}
        if refs:
            for offset in (6,16,26):
                metrics[v].update({f"{k}_{offset}":a for k,a in unvoiced_error(x,y,refs,offset).items()})
    base=metrics["m7a"]
    for v in VARIANTS[1:]:
        a=metrics[v];assert a["voiced_ticks"]==base["voiced_ticks"],(name,v,"voicing")
        assert a["switches"]==base["switches"],(name,v,"musical target")
        for k,budget in (("dip_pct",.5),("p05_db",.75),("max_second_diff",.15)):
            bad=a[k]>base[k]+budget if k=="dip_pct" else a[k]<base[k]-budget if k=="p05_db" else a[k]>base[k]*(1+budget)+1.e-6
            if bad:FAIL[v].append((name,h,k,base[k],a[k]))
    if kind=="sing":
        gain=min(1.,.98/max(1.e-9,max(abs(v) for y in rendered_pcm.values() for v in y)))
        for v,y in rendered_pcm.items():wav(OUT/f"{name}-h{h}-{v}.wav",rate,y,gain)
        wav(OUT/f"{name}-h{h}-dry.wav",rate,x,gain)
    row={"clip":name,"kind":kind,"humanize":h,"rate":rate,**{f"{v}_{k}":a for v,mm in metrics.items() for k,a in mm.items()}}
    ROWS.append(row);print("M7B_REAL "+json.dumps(row),flush=True)
def main():
    global EXE,OUT,ROWS,FAIL
    EXE=pathlib.Path(sys.argv[1]).resolve();OUT=pathlib.Path(sys.argv[2]).resolve();OUT.mkdir(parents=True,exist_ok=True)
    ROWS=[];FAIL={v:[] for v in VARIANTS[1:]};provenance=[]
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        for info,x,refs in pool.map(get_clip,[(s,u) for s in SPEAKERS for u in ("sa1","sa2")]):
            provenance.append(info);compare(info["speaker"]+"-"+info["utterance"],"speech",70,x,48000,refs)
    for name,(sha,size) in SING.items():
        p=OUT/name;download(name,sha,size,p);rate,x=pcm(p)
        # First four seconds, not maximum-energy selected.
        x=x[:4*rate];provenance.append({"clip":name,"blob_sha":sha,"size":size,"mirror_revision":REV})
        for h in (0,70):compare(p.stem,"sing",h,x,rate)
        p.unlink()
    for name in ("source.f32","render.f32"):(OUT/name).unlink(missing_ok=True)
    speech=[x for x in ROWS if x["kind"]=="speech"]
    result={"speech_clips":len(speech),"sing_conditions":len(ROWS)-len(speech),"variants":{},"continuity_failures":FAIL}
    for v in VARIANTS:
        q={}
        for off in (6,16,26):
            for k in ("core","edge"):
                e=sum(x[f"{v}_{k}_e_{off}"] for x in speech);p=sum(x[f"{v}_{k}_p_{off}"] for x in speech)
                q[f"{k}_nrmse_{off}"]=math.sqrt(e/max(p,1.e-20))
        q["dip_pct_mean"]=statistics.mean(x[v+"_dip_pct"] for x in ROWS)
        q["cpu_ratio_median"]=statistics.median(x[v+"_realtime_fraction"]/x["m7a_realtime_fraction"] for x in ROWS)
        result["variants"][v]=q
    (OUT/"metrics.json").write_text(json.dumps(ROWS,indent=2))
    (OUT/"source_manifest.json").write_text(json.dumps(provenance,indent=2))
    (OUT/"summary.json").write_text(json.dumps(result,indent=2))
    (OUT/"ATTRIBUTION.txt").write_text("PTDB-TUG (Pirker et al., 2011), ODbL/DbCL; https://www.spsc.tugraz.at/databases-and-tools/ptdb-tug-pitch-tracking-database-from-graz-university-of-technology.html . Speech not redistributed; independent laryngograph-derived reference, offset 6/16/26ms sensitivity. VocalSet (Wilkins et al., ISMIR 2018), CC BY 4.0 https://zenodo.org/records/1442513 ; pinned mirror "+REV+". Sustained vowels, not connected lyrics; processed latency-aligned shared peak-safe gain. No rap or subjective listening claim.\n")
    print("M7B_REAL_SUMMARY "+json.dumps(result),flush=True)
    # Gate the selected periodic-aware candidate at exact final source.
    assert not FAIL["m7b"],FAIL["m7b"]
    assert result["variants"]["m7b"]["edge_nrmse_16"]<=result["variants"]["m7a"]["edge_nrmse_16"]*1.01,"speech transition noninferiority"
    assert result["variants"]["m7b"]["dip_pct_mean"]<=result["variants"]["m7a"]["dip_pct_mean"],"real continuity noninferiority"
if __name__=="__main__":main()
