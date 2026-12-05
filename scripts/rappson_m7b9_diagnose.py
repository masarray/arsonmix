# SPDX-License-Identifier: AGPL-3.0-only
"""Attribute old gross errors without changing the tested points or musical mask."""
import array,bisect,csv,hashlib,io,json,math,pathlib,statistics,subprocess,sys,zipfile
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/rappson"))
from qualify_connected_singing import URL,MD5,TRACKS,select,table,decode,points,down,f0,midi
from qualify_speech import get
from qualify_vocals import continuity_metrics
def yin(x,fs,t,diagnostic=False):
    # Fixed same-length difference, independent of target and engine trace.
    c=round(t*fs);w=round(fs*.026);lo=max(2,int(fs/1400));hi=math.ceil(fs/65)
    if c-w-hi-1<0 or c+w>=len(x):return (0.,None,None) if diagnostic else 0.
    a=x[c-w:c+w];d=[0.]*(hi+2);s=0.
    for lag in range(1,hi+2):
        b=x[c-w-lag:c+w-lag];v=sum((u-v)**2 for u,v in zip(a,b));s+=v;d[lag]=v*lag/max(s,1.e-20)
    for i in range(lo,hi+1):
        if d[i]<.12 and d[i]<=d[i-1] and d[i]<=d[i+1]:
            l,m,r=d[i-1:i+2];den=l-2*m+r;off=max(-.5,min(.5,.5*(l-r)/den)) if abs(den)>1.e-9 else 0.
            hz=fs/(i+off)
            return (hz,d[i],i) if diagnostic else hz
    best=min(range(lo,hi+1),key=lambda k:d[k])
    return (0.,d[best],best) if diagnostic else 0.
def cents(h,n):return 100*(midi(h)-n) if h>0 else None
def analyze(exe,out,n,x,rate,f,pts,input_type=3,mask=4095,h=70,variant="base"):
    src=out/"input.f32";dst=out/"output.f32";tr=out/"trace.csv";src.write_bytes(x.tobytes())
    subprocess.run([str(exe),str(rate),"64",str(input_type),str(mask),str(h),str(src),str(dst),str(tr),variant],check=True,timeout=90)
    y=array.array("f");y.frombytes(dst.read_bytes());assert len(y)==len(x)
    cont=continuity_metrics(x,y,rate)
    print('M7B9_CONT '+json.dumps(dict(track=n,variant=variant,**cont)),flush=True)
    ticks=list(csv.DictReader(tr.open()));times=[int(q["sample"])/rate for q in ticks];ft=[q[0] for q in f]
    a,fs=down(x,rate);b,bs=down(y,rate);assert fs==bs
    rows=[]
    for t,note in pts:
        i=bisect.bisect_left(ft,t-.025);j=bisect.bisect_right(ft,t+.025)
        reference=statistics.median(midi(hz) for _,hz in f[i:j] if hz>0)
        k=bisect.bisect_left(times,t);k=min(k,len(ticks)-1);q=ticks[k]
        region=ticks[bisect.bisect_left(times,t-.025):bisect.bisect_right(times,t+.025)]
        voiced=[z for z in region if int(z["voiced"])]
        det=statistics.median(midi(float(z["hz"])) for z in voiced) if voiced else None
        targets=[int(z["target"]) for z in voiced]
        target=statistics.mode(targets) if targets else None
        cmd=statistics.median(midi(float(z["hz"]))+float(z["cents"])/100 for z in voiced) if voiced else None
        ah,bh=f0(a,fs,t),f0(b,fs,t);ay,by=yin(a,fs,t,True),yin(b,fs,t,True)
        row=dict(track=n,t=round(t,6),note=note,reference=round(reference,3),dry_acf=cents(ah,note),wet_acf=cents(bh,note),dry_yin=cents(ay[0],note),wet_yin=cents(by[0],note),dry_cmnd=ay[1],wet_cmnd=by[1],dry_lag=ay[2],wet_lag=by[2],detector=det,target=target,command=cmd,voiced=len(voiced),ticks=len(region),limited=sum(int(z["limited"]) for z in region),input=input_type,mask=mask,humanize=h,variant=variant)
        rows.append(row)
        if row["wet_acf"] is None or abs(row["wet_acf"])>100 or abs(row["dry_acf"] or 0)>100 or row["wet_yin"] is None or abs(row["wet_yin"])>100:
            print("M7B9_OUTLIER "+json.dumps(row),flush=True)
    return rows,cont
def main():
    exe,out=pathlib.Path(sys.argv[1]).resolve(),pathlib.Path(sys.argv[2]).resolve();out.mkdir(parents=True,exist_ok=True)
    raw=get(URL,65_000_000);assert hashlib.md5(raw).hexdigest()==MD5
    rows=[];conts=[];fail=[]
    holdout=(2,7,12,17,22,27,32,37)
    # Fixed before first render of this candidate; no point selection changes.
    fresh=(3,8,13,18,23,28,33,38)
    assert len(set((*TRACKS,*holdout,*fresh)))==24
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        for n in (*TRACKS,*holdout,*fresh):
            rate,x=decode(select(z,f"vocadito_{n}.wav"));f=table(select(z,f"vocadito_{n}_f0.csv"),2);pts=points(f,table(select(z,f"vocadito_{n}_notesA1.csv"),3),table(select(z,f"vocadito_{n}_notesA2.csv"),3))
            split="development" if n in TRACKS else "holdout" if n in holdout else "fresh";metrics={}
            for variant in ("base","accuracy"):
                q,c=analyze(exe,out,n,x,rate,f,pts,variant=variant)
                rows.extend(dict(split=split,**v) for v in q);metrics[variant]=c
                conts.append(dict(split=split,track=n,variant=variant,**c))
            a,b=metrics["base"],metrics["accuracy"]
            if b["dip_pct"]>a["dip_pct"]+.5:fail.append((n,"dip_pct",a["dip_pct"],b["dip_pct"]))
            if b["p05_db"]<a["p05_db"]-.75:fail.append((n,"p05_db",a["p05_db"],b["p05_db"]))
            if b["max_second_diff"]>a["max_second_diff"]*1.15+1.e-6:fail.append((n,"second_diff",a["max_second_diff"],b["max_second_diff"]))
    assert sum(q["split"]=="development" and q["variant"]=="base" for q in rows)==193
    for k in ("input.f32","output.f32","trace.csv"):(out/k).unlink(missing_ok=True)
    (out/"points.json").write_text(json.dumps(rows,indent=2));(out/"continuity.json").write_text(json.dumps(conts,indent=2))
    summary=[]
    for split in ("development","holdout","fresh"):
        for variant in ("base","accuracy"):
            for key in ("dry_acf","wet_acf","dry_yin","wet_yin"):
                rr=[q for q in rows if q["variant"]==variant and q["split"]==split]
                v=[abs(q[key]) for q in rr if q[key] is not None]
                record=dict(split=split,variant=variant,method=key,total=len(rr),paired=len(v),missing=len(rr)-len(v),gross=sum(a>100 for a in v),mean=statistics.mean(v) if v else None,penalized_mean=(sum(v)+1200*(len(rr)-len(v)))/max(1,len(rr)))
                summary.append(record);print("M7B9_DIAG "+json.dumps(record),flush=True)
    (out/"summary.json").write_text(json.dumps(dict(metrics=summary,continuity_failures=fail),indent=2))
    print("M7B9_CONTINUITY_FAILURES "+json.dumps(fail),flush=True)
    def getrow(split,variant,method):return next(q for q in summary if (q["split"],q["variant"],q["method"])==(split,variant,method))
    # Original ACF oracle unchanged. Missing output receives a full-octave
    # penalty; no credit for dropping difficult observations. Holdout
    # thresholds and independent estimator coverage must be reported even
    # when an experimental variant fails. No annotations enter the DSP.
    assert sum(q["split"]=="fresh" and q["variant"]=="base" for q in rows)>=80
    for split in ("development","holdout","fresh"):
        for method in ("acf","yin"):
            dry=getrow(split,"base","dry_"+method);a=getrow(split,"base","wet_"+method);b=getrow(split,"accuracy","wet_"+method)
            if b["missing"]>a["missing"] or b["gross"]>a["gross"] or b["penalized_mean"]>=dry["penalized_mean"]:fail.append((split,"absolute "+method+" accuracy",dry,a,b))
            # No new gross output error when the corresponding dry
            # estimator and annotation agree within 100 cents.
            added=[(q["track"],q["t"]) for q in rows if q["split"]==split and q["variant"]=="accuracy" and q["dry_"+method] is not None and abs(q["dry_"+method])<=100 and (q["wet_"+method] is None or abs(q["wet_"+method])>100)]
            if added:fail.append((split,"introduced "+method+" errors",added))
    (out/"summary.json").write_text(json.dumps(dict(metrics=summary,continuity_failures=[v for v in fail if isinstance(v[0],int)],acceptance_failures=fail),indent=2))
    print("M7B9_ACCEPTANCE_FAILURES "+json.dumps(fail),flush=True)
    assert not fail,fail
if __name__=="__main__":main()
