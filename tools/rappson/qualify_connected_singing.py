# SPDX-License-Identifier: AGPL-3.0-only
"""Predetermined vocadito singing subset, independent note/F0 oracle; no audio redistribution."""
import array,bisect,csv,hashlib,io,json,math,pathlib,statistics,subprocess,sys,zipfile
from qualify_speech import get
from qualify_m7b import rendered
from qualify_vocals import continuity_metrics
URL="https://zenodo.org/records/5578807/files/vocadito.zip?download=1"
MD5="dea40fd18f14d899643c4ba221b33a46"
TRACKS=(1,6,11,16,21,26,31,36)
RATE=48000
def select(z,suffix):
    names=[n for n in z.namelist() if n.endswith(suffix) and not n.startswith("__MACOSX/")]
    assert len(names)==1,(suffix,names)
    return z.read(names[0])
def table(b,n):
    rows=[]
    for line in csv.reader(io.StringIO(b.decode("utf-8-sig"))):
        if not line:continue
        try:v=tuple(float(x) for x in line)
        except ValueError:continue
        if len(v)==n and all(math.isfinite(x) for x in v):rows.append(v)
    assert rows
    return rows
def decode(raw):
    # Offline resampling only. Same source for baseline and candidate.
    p=subprocess.run(["ffmpeg","-hide_banner","-loglevel","error","-f","wav","-i","pipe:0","-ac","1","-ar",str(RATE),"-f","f32le","pipe:1"],input=raw,capture_output=True,check=True,timeout=30)
    x=array.array("f");x.frombytes(p.stdout)
    assert len(x)>RATE and len(x)<RATE*120 and all(math.isfinite(v) for v in x)
    return x
def midi(hz):return 69+12*math.log2(hz/440.)
def down(x):
    return [sum(x[i:i+6])/6 for i in range(0,len(x)-5,6)]
def f0(x,t):
    # No target-frequency prior, full 65–1400Hz search.
    c=round(t*8000);w=240;lo=5;hi=124
    if c-w-hi-1<0 or c+w>=len(x):return 0.
    a=x[c-w:c+w];aa=sum(q*q for q in a)
    if aa<1.e-8:return 0.
    corr=[0.]*(hi+2)
    for lag in range(lo-1,hi+2):
        b=x[c-w-lag:c+w-lag];bb=sum(q*q for q in b)
        corr[lag]=sum(u*v for u,v in zip(a,b))/math.sqrt(aa*bb+1.e-20)
    peak=max(corr[lo:hi+1])
    if peak<.72:return 0.
    for i in range(lo,hi+1):
        if corr[i]>=max(.72,peak*.92) and corr[i]>=corr[i-1] and corr[i]>=corr[i+1]:
            a,b,c=corr[i-1:i+2];d=a-2*b+c;offset=max(-.5,min(.5,.5*(a-c)/d)) if abs(d)>1.e-9 else 0.
            return 8000/(i+offset)
    return 0.
def points(f,n1,n2):
    times=[x[0] for x in f];result=[]
    for start,hz,duration in n1:
        if hz<=0 or duration<.16:continue
        end=start+duration;t=(start+end)/2
        matches=[(s,h,d) for s,h,d in n2 if h>0 and s+.055<=t<=s+d-.055 and round(midi(h))==round(midi(hz))]
        if not matches:continue
        i=bisect.bisect_left(times,t-.025);j=bisect.bisect_right(times,t+.025)
        span=[h for _,h in f[i:j] if h>0]
        if len(span)<3 or len(span)!=j-i:continue
        m=[midi(h) for h in span];target=round(midi(hz))
        if max(m)-min(m)>.45 or abs(statistics.median(m)-target)>.8:continue
        result.append((t,target))
    return result
def metric(x,y,pts,f):
    z=down(y);err=[];missing=0
    for t,n in pts:
        h=f0(z,t)
        if h<=0:missing+=1
        else:err.append(abs(100*(midi(h)-n)))
    e=p=0.;frames=0
    # F0 reference-unvoiced core, not phoneme labels.
    for i in range(1,len(f)-1):
        if any(f[j][1]>0 for j in (i-1,i,i+1)):continue
        c=round(f[i][0]*RATE)
        if c<96 or c+96>len(x):continue
        e+=sum((x[j]-y[j])**2 for j in range(c-96,c+96));p+=sum(x[j]**2 for j in range(c-96,c+96));frames+=1
    return {"points":len(pts),"paired":len(err),"missing":missing,"sum_abs_cents":sum(err),"gross":sum(q>100 for q in err),"unvoiced_error":e,"unvoiced_power":p,"unvoiced_frames":frames}
def main():
    exe=pathlib.Path(sys.argv[1]).resolve();out=pathlib.Path(sys.argv[2]).resolve();out.mkdir(parents=True,exist_ok=True)
    raw=get(URL,65_000_000);assert hashlib.md5(raw).hexdigest()==MD5,"archive provenance"
    rows=[];fail=[]
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        for n in TRACKS:
            audio=select(z,f"/vocadito_{n}.wav") if any(q.endswith(f"/vocadito_{n}.wav") for q in z.namelist()) else select(z,f"vocadito_{n}.wav")
            fraw=select(z,f"vocadito_{n}_f0.csv");a1=select(z,f"vocadito_{n}_notesA1.csv");a2=select(z,f"vocadito_{n}_notesA2.csv")
            f=table(fraw,2);pts=points(f,table(a1,3),table(a2,3));x=decode(audio)
            res={"dry":metric(x,x,pts,f)};cont={}
            for v in ("m7a","m7b"):
                y,m=rendered(exe,out,x,RATE,v,70)
                res[v]=metric(x,y,pts,f);cont[v]=continuity_metrics(x,y,RATE)
            a,b=cont["m7a"],cont["m7b"]
            if b["dip_pct"]>a["dip_pct"]+.5:fail.append((n,"dip_pct",a["dip_pct"],b["dip_pct"]))
            if b["p05_db"]<a["p05_db"]-.75:fail.append((n,"p05_db",a["p05_db"],b["p05_db"]))
            if b["max_second_diff"]>a["max_second_diff"]*1.15+1.e-6:fail.append((n,"second_diff",a["max_second_diff"],b["max_second_diff"]))
            row={"track":n,"sha256_audio":hashlib.sha256(audio).hexdigest(),"sha256_f0":hashlib.sha256(fraw).hexdigest(),"sha256_notesA1":hashlib.sha256(a1).hexdigest(),"sha256_notesA2":hashlib.sha256(a2).hexdigest(),"metrics":res,"continuity":cont}
            rows.append(row);print("M7B_CONNECTED "+json.dumps(row),flush=True)
    for n in ("source.f32","render.f32"):(out/n).unlink(missing_ok=True)
    summary={"tracks":len(rows),"archive_md5":MD5,"variants":{},"failures":fail}
    for v in ("dry","m7a","m7b"):
        q={k:sum(row["metrics"][v][k] for row in rows) for k in rows[0]["metrics"][v]}
        q["mean_abs_cents"]=q["sum_abs_cents"]/max(1,q["paired"]);q["unvoiced_nrmse"]=math.sqrt(q["unvoiced_error"]/max(1.e-20,q["unvoiced_power"]))
        summary["variants"][v]=q
    (out/"metrics.json").write_text(json.dumps(rows,indent=2));(out/"summary.json").write_text(json.dumps(summary,indent=2))
    (out/"ATTRIBUTION.txt").write_text("vocadito, Bittner et al. 2021, DOI 10.5281/zenodo.5578807; CC BY 4.0 per mirdata loader. No audio or lyrics redistributed. Predetermined 8 tracks; both note annotators agree on target at stable interior windows; broad independent ACF without expected-F0 prior. This is not a subjective score or rap evaluation.\n")
    print("M7B_CONNECTED_SUMMARY "+json.dumps(summary),flush=True)
    a,b=summary["variants"]["m7a"],summary["variants"]["m7b"]
    assert a["points"]>=20 and a["paired"]>=15,"insufficient independent note evidence"
    assert not fail,fail
    assert b["missing"]<=a["missing"]+1 and b["gross"]<=a["gross"]+1 and b["mean_abs_cents"]<=a["mean_abs_cents"]+3.,"annotated note noninferiority"
if __name__=="__main__":main()
