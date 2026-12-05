# SPDX-License-Identifier: AGPL-3.0-only
"""Attribute old gross errors without changing the tested points or musical mask."""
import array,bisect,csv,hashlib,io,json,math,pathlib,statistics,subprocess,sys,zipfile
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/rappson"))
from qualify_connected_singing import URL,MD5,TRACKS,select,table,decode,points,down,f0,midi
from qualify_speech import get
def yin(x,fs,t):
    # Fixed same-length difference, independent of target and engine trace.
    c=round(t*fs);w=round(fs*.026);lo=max(2,int(fs/1400));hi=math.ceil(fs/65)
    if c-w-hi-1<0 or c+w>=len(x):return 0.
    a=x[c-w:c+w];d=[0.]*(hi+2);s=0.
    for lag in range(1,hi+2):
        b=x[c-w-lag:c+w-lag];v=sum((u-v)**2 for u,v in zip(a,b));s+=v;d[lag]=v*lag/max(s,1.e-20)
    for i in range(lo,hi+1):
        if d[i]<.12 and d[i]<=d[i-1] and d[i]<=d[i+1]:
            l,m,r=d[i-1:i+2];den=l-2*m+r;off=max(-.5,min(.5,.5*(l-r)/den)) if abs(den)>1.e-9 else 0.
            return fs/(i+off)
    return 0.
def cents(h,n):return 100*(midi(h)-n) if h>0 else None
def analyze(exe,out,n,x,rate,f,pts,input_type=3,mask=4095,h=70,variant="base"):
    src=out/"input.f32";dst=out/"output.f32";tr=out/"trace.csv";src.write_bytes(x.tobytes())
    subprocess.run([str(exe),str(rate),"64",str(input_type),str(mask),str(h),str(src),str(dst),str(tr),variant],check=True,timeout=90)
    y=array.array("f");y.frombytes(dst.read_bytes());assert len(y)==len(x)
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
        ah,bh=f0(a,fs,t),f0(b,fs,t);ay,by=yin(a,fs,t),yin(b,fs,t)
        row=dict(track=n,t=round(t,6),note=note,reference=round(reference,3),dry_acf=cents(ah,note),wet_acf=cents(bh,note),dry_yin=cents(ay,note),wet_yin=cents(by,note),detector=det,target=target,command=cmd,voiced=len(voiced),ticks=len(region),limited=sum(int(z["limited"]) for z in region),input=input_type,mask=mask,humanize=h,variant=variant)
        rows.append(row)
        if row["wet_acf"] is None or abs(row["wet_acf"])>100 or abs(row["dry_acf"] or 0)>100:
            print("M7B9_OUTLIER "+json.dumps(row),flush=True)
    return rows
def main():
    exe,out=pathlib.Path(sys.argv[1]).resolve(),pathlib.Path(sys.argv[2]).resolve();out.mkdir(parents=True,exist_ok=True)
    raw=get(URL,65_000_000);assert hashlib.md5(raw).hexdigest()==MD5
    rows=[]
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        for n in TRACKS:
            rate,x=decode(select(z,f"vocadito_{n}.wav"));f=table(select(z,f"vocadito_{n}_f0.csv"),2);pts=points(f,table(select(z,f"vocadito_{n}_notesA1.csv"),3),table(select(z,f"vocadito_{n}_notesA2.csv"),3))
            for variant in ("base","harmonic","epoch","unity","accuracy"):
                rows+=analyze(exe,out,n,x,rate,f,pts,variant=variant)
    assert len(rows)==193*5
    for k in ("input.f32","output.f32","trace.csv"):(out/k).unlink(missing_ok=True)
    (out/"points.json").write_text(json.dumps(rows,indent=2))
    for variant in ("base","harmonic","epoch","unity","accuracy"):
        for key in ("dry_acf","wet_acf","dry_yin","wet_yin"):
            v=[abs(q[key]) for q in rows if q["variant"]==variant and q[key] is not None];print("M7B9_DIAG "+json.dumps(dict(variant=variant,method=key,paired=len(v),gross=sum(a>100 for a in v),mean=statistics.mean(v))),flush=True)
if __name__=="__main__":main()
