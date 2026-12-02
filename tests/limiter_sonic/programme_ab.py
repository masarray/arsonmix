# SPDX-License-Identifier: AGPL-3.0-only
"""Real programme A/B: exact production CLI, no changes to the DSP.
All source files individually verified against immutable Git blobs.
Only CC-BY-4.0 or PDM recordings; output attribution accompanies derivatives.
"""
import array, hashlib, json, math, pathlib, subprocess, sys, urllib.parse, urllib.request, tomllib, re, tempfile
lab=pathlib.Path(sys.argv[1]).resolve()
out=pathlib.Path(sys.argv[2]).resolve()
out.mkdir(parents=True,exist_ok=True)
root="https://raw.githubusercontent.com/librosa/data/5285c94e33c74bbe97501f5c9fa95e5e2ce55d48/audio/"
cases=[
 ("speech","198-209-0000","198-209-0000.hq.ogg","a71ced1d5f0420e3021377583232a95072737df4","smooth-vocal-speech",-2,0),
 ("drums","snare-accelerate","snare-accelerate.ogg","ca8873aeb16c81f2b5f6e72352d298705f54709f","punchy-drums",-1,0),
 ("acoustic","Hungarian_Dance_number_5_-_Allegro_in_F_sharp_minor_(string_orchestra)","Hungarian_Dance_number_5_-_Allegro_in_F_sharp_minor_(string_orchestra).hq.ogg","70418df143b5ebf5c85a9ec8888caf4ab3642c18","transparent-master",-1,0),
 ("bass_mix","Kevin_MacLeod_-_Vibe_Ace","Kevin_MacLeod_-_Vibe_Ace.hq.ogg","0bd03628b43547874f967a7a0edeeedb6781f679","bass-control",-1,30),
 ("dense_mix","Kevin_MacLeod_-_P_I_Tchaikovsky_Dance_of_the_Sugar_Plum_Fairy","Kevin_MacLeod_-_P_I_Tchaikovsky_Dance_of_the_Sugar_Plum_Fairy.hq.ogg","8d8646ae69d7f2a78071d9c97f9b7317804d6a5d","balanced-live-stream",-1,20)]
def download(name):
    req=urllib.request.Request(root+urllib.parse.quote(name),headers={"User-Agent":"ArSonMix-internal-qualification"})
    with urllib.request.urlopen(req,timeout=60) as f:return f.read()
def ff(*args):return subprocess.run(["ffmpeg","-hide_banner","-nostats","-loglevel","error",*map(str,args)],capture_output=True,check=True)
def measured(path):
    x=subprocess.run(["ffmpeg","-hide_banner","-nostats","-i",str(path),"-af","ebur128=peak=true","-f","null","-"],capture_output=True,text=True,check=True).stderr.rsplit("Summary:",1)[1]
    return float(re.search(r"\bI:\s*(-?[\d.]+) LUFS",x).group(1))
records=[]; credits=[]
with tempfile.TemporaryDirectory() as temp:
    tmp=pathlib.Path(temp)
    for label,stem,name,blob,preset,ceiling,offset in cases:
        meta=tomllib.loads(download(stem+".toml").decode())
        assert meta["license"] in ("CC-BY-4.0","CC-PDM-1.0"),meta
        audio=download(name)
        assert hashlib.sha1(b"blob "+str(len(audio)).encode()+b"\0"+audio).hexdigest()==blob
        src=tmp/(label+".ogg");src.write_bytes(audio)
        credits.append(dict(label=label,git_blob=blob,sha256=hashlib.sha256(audio).hexdigest(),source=root+urllib.parse.quote(name),**meta))
        decoded=ff("-ss",offset,"-i",src,"-t",10,"-ar",48000,"-ac",2,"-f","f32le","-").stdout
        pcm=array.array("f");pcm.frombytes(decoded)
        assert len(pcm)>=48000*2 and max(abs(v) for v in pcm)>0
        factor=10**(-6/20)/max(abs(v) for v in pcm)
        for i in range(len(pcm)):pcm[i]*=factor
        raw=tmp/(label+".f32le");raw.write_bytes(pcm.tobytes())
        for gr in (1,3,6,10):
            gain=ceiling+gr+6
            results=[]
            for kind,extra in (("A_candidate",[]),("B_fixed180",["180"])):
                dst=tmp/f"{label}-{gr}-{kind}.wav"
                res=json.loads(subprocess.check_output([str(lab),"render",str(raw),str(dst),"48000",preset,str(gain),str(ceiling),*extra],text=True))
                assert res["latency_samples"]==0 and res["invalid_samples"]==0 and res["analysis_gaps"]==0
                assert abs(res["max_gr_db"]-gr)<=.03 and res["output_dbfs"]<=ceiling+.00001,(label,gr,res)
                assert res["lufs_i_valid"]
                results.append((kind,dst,res))
            target=min(res["lufs_i"] for _,_,res in results)
            pair=[]
            for kind,dst,res in results:
                match=target-res["lufs_i"]
                dest=out/f"{label}-{gr:02d}dBGR-{kind}.wav"
                ff("-i",dst,"-af",f"volume={match:.9f}dB","-c:a","pcm_s24le",dest)
                actual=measured(dest)
                pair.append({"file":dest.name,"native":res,"offline_gain_db":match,"matched_ffmpeg_lufs":actual,"sha256":hashlib.sha256(dest.read_bytes()).hexdigest()})
                dst.unlink()
            delta=abs(pair[0]["matched_ffmpeg_lufs"]-pair[1]["matched_ffmpeg_lufs"])
            assert delta<=.200001,(label,gr,delta)
            row=dict(source=label,preset=preset,target_gr_db=gr,ceiling_dbfs=ceiling,match_delta_lu=delta,pair=pair)
            records.append(row);print(json.dumps(row),flush=True)
(out/"ATTRIBUTION.json").write_text(json.dumps(credits,indent=2,ensure_ascii=False),encoding="utf-8")
(out/"results.json").write_text(json.dumps(records,indent=2),encoding="utf-8")
(out/"README.txt").write_text("Real recorded programme candidate vs fixed 180 ms release; source attribution in ATTRIBUTION.json. Audio transformed by excerpting, resampling, peak calibration, limiting and offline level matching; CC-BY-4.0: https://creativecommons.org/licenses/by/4.0/ ; public domain mark: https://creativecommons.org/publicdomain/mark/1.0/ . No original source recording distributed separately. Actual measured GR and independent post-match loudness in results.json. Bass_mix contains bass within a mixed recording, not an isolated bass stem. Comparison is not a listening pass or Pro-L 2 parity claim. Listen at comfortable level; randomized or blind compare, judge transient impact, pumping, bass distortion, vocal clarity, fatigue. No hidden gain in production DSP.\n",encoding="utf-8")
print("PASS",len(records),"real programme level-matched pairs; subjective listening pending")
