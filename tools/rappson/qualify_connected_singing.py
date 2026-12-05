# SPDX-License-Identifier: AGPL-3.0-only
"""Predetermined vocadito singing subset, independent note/F0 oracle; no audio redistribution."""
import array,bisect,csv,hashlib,io,json,math,pathlib,statistics,sys,wave,zipfile
from qualify_speech import get
from qualify_m7b import rendered
from qualify_vocals import continuity_metrics
URL="https://zenodo.org/records/5578807/files/vocadito.zip?download=1"
MD5="dea40fd18f14d899643c4ba221b33a46"
TRACKS=(1,6,11,16,21,26,31,36)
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
    # Decode only PCM WAV, preserve native sample rate whenever supported.
    # Do not install FFmpeg or another runtime dependency on the CI runner.
    with wave.open(io.BytesIO(raw),"rb") as f:
        rate,channels,width,n=f.getframerate(),f.getnchannels(),f.getsampwidth(),f.getnframes()
        assert 8000<=rate<=192000 and 1<=channels<=2 and 1<=width<=4 and n<=rate*120
        data=f.readframes(n)
    assert len(data)==n*channels*width
    if width in (2,4):
        q=array.array("h" if width==2 else "i");q.frombytes(data)
        if sys.byteorder!="little":q.byteswap()
    elif width==1:q=[v-128 for v in data]
    else:q=[int.from_bytes(data[i:i+3],"little",signed=True) for i in range(0,len(data),3)]
    scale=float(1<<(width*8-1))*channels
    x=array.array("f",(sum(q[i:i+channels])/scale for i in range(0,len(q),channels)))
    # Unusual low-rate files: integral interpolation only to satisfy the
    # engine's prepare range. No change to rate of supported files.
    if rate<32000:
        k=math.ceil(32000/rate)
        x=array.array("f",(a+(b-a)*j/k for i,a in enumerate(x) for b in (x[min(i+1,len(x)-1)],) for j in range(k)))
        rate*=k
    assert len(x)>rate and all(math.isfinite(v) for v in x)
    return rate,x
def midi(hz):return 69+12*math.log2(hz/440.)
def down(x,rate):
    stride=max(1,round(rate/8000))
    return [sum(x[i:i+stride])/stride for i in range(0,len(x)-stride+1,stride)],rate/stride
def f0(x,fs,t):
    # No target-frequency prior, full 65–1400Hz search.
    c=round(t*fs);w=round(fs*.030);lo=max(2,int(fs/1400));hi=math.ceil(fs/65)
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
            return fs/(i+offset)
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
def metric(x,y,pts,f,rate):
    z,fs=down(y,rate);err=[];missing=0
    for t,n in pts:
        h=f0(z,fs,t)
        if h<=0:missing+=1
        else:err.append(abs(100*(midi(h)-n)))
    e=p=0.;frames=0
    # F0 reference-unvoiced core, not phoneme labels.
    for i in range(1,len(f)-1):
        if any(f[j][1]>0 for j in (i-1,i,i+1)):continue
        c=round(f[i][0]*rate);w=max(1,round(rate*.002))
        if c<w or c+w>len(x):continue
        e+=sum((x[j]-y[j])**2 for j in range(c-w,c+w));p+=sum(x[j]**2 for j in range(c-w,c+w));frames+=1
    return {"points":len(pts),"paired":len(err),"missing":missing,"sum_abs_cents":sum(err),"gross":sum(q>100 for q in err),"unvoiced_error":e,"unvoiced_power":p,"unvoiced_frames":frames}
def main():
    exe=pathlib.Path(sys.argv[1]).resolve();out=pathlib.Path(sys.argv[2]).resolve();out.mkdir(parents=True,exist_ok=True)
    raw=get(URL,65_000_000);assert hashlib.md5(raw).hexdigest()==MD5,"archive provenance"
    rows=[];fail=[]
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        for n in TRACKS:
            audio=select(z,f"/vocadito_{n}.wav") if any(q.endswith(f"/vocadito_{n}.wav") for q in z.namelist()) else select(z,f"vocadito_{n}.wav")
            fraw=select(z,f"vocadito_{n}_f0.csv");a1=select(z,f"vocadito_{n}_notesA1.csv");a2=select(z,f"vocadito_{n}_notesA2.csv")
            f=table(fraw,2);pts=points(f,table(a1,3),table(a2,3));rate,x=decode(audio)
            res={"dry":metric(x,x,pts,f,rate)};cont={}
            for v in ("m7a","m7b"):
                y,m=rendered(exe,out,x,rate,v,70)
                res[v]=metric(x,y,pts,f,rate);cont[v]=continuity_metrics(x,y,rate)
            a,b=cont["m7a"],cont["m7b"]
            if b["dip_pct"]>a["dip_pct"]+.5:fail.append((n,"dip_pct",a["dip_pct"],b["dip_pct"]))
            if b["p05_db"]<a["p05_db"]-.75:fail.append((n,"p05_db",a["p05_db"],b["p05_db"]))
            if b["max_second_diff"]>a["max_second_diff"]*1.15+1.e-6:fail.append((n,"second_diff",a["max_second_diff"],b["max_second_diff"]))
            row={"track":n,"sample_rate":rate,"sha256_audio":hashlib.sha256(audio).hexdigest(),"sha256_f0":hashlib.sha256(fraw).hexdigest(),"sha256_notesA1":hashlib.sha256(a1).hexdigest(),"sha256_notesA2":hashlib.sha256(a2).hexdigest(),"metrics":res,"continuity":cont}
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
