#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Offline recorded-voice M2 evidence and matched audition files.
No runtime download, neural model, or fabricated listening scores.
"""
import array
import csv
import hashlib
import math
import pathlib
import random
import shutil
import subprocess
import sys
import urllib.request
import wave
from harmony_vocalset_qualification import CLIPS, ATTRIBUTION, download

SPEECH = {
    "speech_male": ("5703-47212-0000.ogg", "a284612b46af0535f7e1873758c4387bb8369f6dbbe192ffdec1f171108f98dd", "Garth Comira, The Ashiel Mystery"),
    "speech_female": ("198-209-0000.ogg", "0473ba9613befa1026db5e254546f105aeffba8366b5468fc5e8d474d844ca1d", "Heather Barnett, Sense and Sensibility"),
}
RATE = 48000
def floats(path):
    data = array.array("f")
    data.frombytes(path.read_bytes())
    if sys.byteorder != "little":
        data.byteswap()
    return data
def save_float(path, data):
    values = array.array("f", data)
    if sys.byteorder != "little":
        values.byteswap()
    path.write_bytes(values.tobytes())
def rms(data):
    return math.sqrt(sum(x*x for x in data)/len(data))
def normalize(data, peak):
    gain = peak/max(abs(x) for x in data)
    return array.array("f", (x*gain for x in data))
def write_wav(path, data, gain):
    samples = array.array("h", (round(max(-1., min(1., x*gain))*32767) for x in data))
    if sys.byteorder != "little":
        samples.byteswap()
    with wave.open(str(path), "wb") as w:
        w.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        w.writeframes(samples.tobytes())
def read_clip(source, raw):
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-i", str(source), "-t", "6", "-ac", "1", "-ar", str(RATE), "-f", "f32le", str(raw)], check=True, timeout=30)
    data = floats(raw)
    if len(data)<RATE or not all(math.isfinite(x) for x in data):
        raise RuntimeError("invalid corpus clip")
    return normalize(data,.5)
def articulation(dry,wet):
    # Diagnostic only: 20 ms log-band-energy contour, no F0 label or
    # listener score. Downshift maps source 2–5 kHz into 1–2.5 kHz.
    def bands(samples,low,high):
        a=1-math.exp(-2*math.pi*low/RATE);b=1-math.exp(-2*math.pi*high/RATE)
        l1=l2=h1=h2=0.;e=t=0.;out=[]
        for j,x in enumerate(samples):
            l1+=a*(x-l1);z=x-l1;l2+=a*(z-l2);z-=l2
            h1+=b*(z-h1);h2+=b*(h1-h2)
            e+=h2*h2;t+=x*x
            if (j+1)%960==0:
                out.append((e/960,t/960));e=t=0.
        return out
    x=bands(dry,2000,5000);y=bands(wet,1000,2500);z=bands(wet,2000,5000)
    xg=max(1e-12,rms(dry)**2);yg=max(1e-12,rms(wet)**2)
    pairs=[(10*math.log10(max(a/xg,1e-9)),10*math.log10(max(b/yg,1e-9))) for (a,t),(b,u) in zip(x,y) if t>1e-5]
    if len(pairs)<3: raise RuntimeError("insufficient articulation frames")
    mx=sum(a for a,b in pairs)/len(pairs);my=sum(b for a,b in pairs)/len(pairs)
    xx=sum((a-mx)**2 for a,b in pairs);yy=sum((b-my)**2 for a,b in pairs)
    corr=sum((a-mx)*(b-my) for a,b in pairs)/math.sqrt(max(xx*yy,1e-12))
    rich=[(a,b) for (a,t),(b,u) in zip(x,y) if t>1e-5 and a/t>.025]
    dips=sum(b/yg<a/xg*.0625 for a,b in rich)
    presence=10*math.log10(max(1e-12,sum(a for a,t in z)/max(1e-12,sum(t for a,t in z))))
    return [len(rich),dips,round(corr,6),round(presence,6)]

def qualify_pairs(rows,evidence):
    by={(r[0],r[1],r[2]):r[3:] for r in rows}
    failures=[]
    with (evidence/"paired-m2i.csv").open("w",newline="",encoding="utf-8") as f:
        w=csv.writer(f)
        w.writerow(["clip","preset","input_frames","baseline_target","candidate_target","baseline_dry","candidate_dry","baseline_unresolved","candidate_unresolved","baseline_max_bad_run","candidate_max_bad_run","baseline_dips","candidate_dips"])
        for clip in [*SPEECH,"f1_long_straight_a.wav","f1_long_straight_i.wav","m1_long_straight_a.wav","m2_long_straight_i.wav"]:
            for preset in ("banana-crew","chipmunk","demon"):
                n,t,d,u,run,bad,dips=by[(clip,preset,6)]
                nn,tt,dd,uu,rr,bb,ee=by[(clip,preset,5)]
                if n!=nn: raise RuntimeError("unpaired input")
                w.writerow([clip,preset,n,t,tt,d,dd,u,uu,bad,bb,dips,ee])
                print("paired_m2i",clip,preset,n,t,tt,d,dd,u,uu,bad,bb,dips,ee,flush=True)
                margin=math.ceil(.02*n)
                if tt<t-margin or uu>u+margin or dd>d+margin or bb>bad+2 or ee>dips+2:
                    failures.append(clip+"/"+preset)
    if failures: raise RuntimeError("paired M2i regression: "+", ".join(failures))

def main():
    exe, work, sha, baseline, diagnostic = sys.argv[1:]
    continuity=[]
    wave_speech=[]
    wide_rows=[]
    articulation_rows=[]
    if not shutil.which('ffmpeg'):
        raise RuntimeError('FFmpeg is required only for offline corpus conversion')
    work = pathlib.Path(work)
    evidence = work/"evidence"; evidence.mkdir(parents=True, exist_ok=True)
    (evidence/"head.txt").write_text(sha+"\n", encoding="utf-8")
    (evidence/"attribution.txt").write_text(
        "LibriSpeech / OpenSLR 12, Vassil Panayotov and Daniel Povey et al.\n"
        "https://www.openslr.org/12/ — CC BY 4.0 https://creativecommons.org/licenses/by/4.0/\n"
        + "\n".join(f"{name}: {desc}; https://librosa.org/data/audio/{file}; SHA256 {digest}" for name,(file,digest,desc) in SPEECH.items())
        + "\nChecksum registry: https://github.com/librosa/librosa/blob/main/librosa/util/example_data/registry.txt\n"
        + ATTRIBUTION.replace("Harmonice processing", "OPTIC processing")
        + "\nAudition files are trimmed/resampled/peak-normalized or OPTIC-processed and RMS-matched derivatives. No endorsement implied.\n", encoding="utf-8")
    raw=work/"input.f32"; wet=work/"output.f32"
    rng=random.Random(1076)
    with (evidence/"recorded.csv").open("w", newline="", encoding="utf-8") as f, (evidence/"blind-key.csv").open("w", newline="", encoding="utf-8") as key, (evidence/"pitch-pcm.csv").open("w", newline="", encoding="utf-8") as pitch, (evidence/"continuity.csv").open("w", newline="", encoding="utf-8") as cont:
        out=csv.writer(f); mapping=csv.writer(key)
        out.writerow(["clip","source_hash","preset","profile","rate","aligned_delay","input_rms","output_rms","peak","delta_rms_ratio","correlation","tracked_fraction","accepted_fits","wall_ratio","p99_budget","max_budget"])
        mapping.writerow(["file","clip","preset","profile"])
        pitch_writer=csv.writer(pitch)
        pitch_writer.writerow(["clip","preset","profile","voiced_input_frames","target_within_100c","dry_within_100c","unresolved_output","median_abs_target_error_cents"])
        cw=csv.writer(cont)
        cw.writerow(["clip","preset","profile","voiced_frames","max_dry_run_20ms","max_off_target_run_20ms","energy_dips_below_minus12dB"])
        for name in [*SPEECH,"f1_long_straight_a.wav","f1_long_straight_i.wav","m1_long_straight_a.wav","m2_long_straight_i.wav"]:
            if name in SPEECH:
                file,digest,_=SPEECH[name]; source=work/file
                with urllib.request.urlopen("https://librosa.org/data/audio/"+file, timeout=30) as r:
                    data=r.read(4*1024*1024+1)
                if len(data)>4*1024*1024 or hashlib.sha256(data).hexdigest()!=digest:
                    raise RuntimeError("speech source checksum mismatch")
                source.write_bytes(data)
            else:
                digest,size=CLIPS[name];source=work/name;download(name,digest,size,source)
            dry=read_clip(source,raw);save_float(raw,dry)
            stem=pathlib.Path(name).stem
            # All 18 presets on speech; pitch stress and audition A/B on all six recordings.
            tasks=[(i,5) for i in (range(18) if name in SPEECH else (0,1,12))]
            tasks += [(i,p) for i in (0,1,12) for p in (1,6)]
            recordings=[("dry","dry",dry)]
            for i,p in tasks:
                actual=5 if p==6 else p
                result=subprocess.run([exe if p==5 else baseline,str(raw),str(RATE),str(i),str(actual),str(wet)],check=True,text=True,capture_output=True,timeout=30)
                lines=result.stdout.strip().splitlines()
                row=lines[0].split(",")
                if len(row)!=15 or row[0]!="recorded":
                    raise RuntimeError("invalid renderer evidence")
                if int(row[3])!=RATE or int(row[2])!=actual or int(row[4])!=(1152 if p==1 else 1536):
                    raise RuntimeError("wrong renderer or reported delay")
                row[2]=str(p)
                pcm=floats(wet)
                if len(pcm)!=len(dry) or not all(math.isfinite(x) for x in pcm):
                    raise RuntimeError("invalid rendered audio")
                out.writerow([name,digest,*row[1:]]);f.flush()
                if i==12 and name in SPEECH:
                    metrics=articulation(dry,pcm)
                    articulation_rows.append([name,p,*metrics])
                    print("articulation",name,p,*metrics,flush=True)
                print(name+","+lines[0],flush=True)
                if i in (0,1,12):
                    if len(lines)!=3:
                        raise RuntimeError("missing independent PCM pitch/continuity diagnostic")
                    values=lines[1].split(",")
                    if len(values)!=8 or values[0]!="pitch_pcm" or values[1]!=row[1] or int(values[2])!=actual:
                        raise RuntimeError("invalid independent PCM pitch evidence")
                    values[2]=str(p)
                    voiced,target,original,unresolved=map(int,values[3:7])
                    if voiced<=0 or max(target,original,unresolved)>voiced:
                        raise RuntimeError("invalid pitch frame counts")
                    pitch_writer.writerow([name,*values[1:]]);pitch.flush()
                    print(name+","+lines[1],flush=True)
                    c=lines[2].split(",")
                    if len(c)!=7 or c[0]!="continuity" or c[1]!=values[1] or int(c[2])!=actual or c[3]!=values[3]:
                        raise RuntimeError("invalid continuity evidence")
                    c[2]=str(p)
                    dry_run,bad_run,dips=map(int,c[4:])
                    cw.writerow([name,*c[1:]]);cont.flush()
                    print(name+","+lines[2],flush=True)
                    continuity.append((name,values[1],p,voiced,target,original,unresolved,dry_run,bad_run,dips))
                    wide=subprocess.run([diagnostic,str(raw),str(wet),str({0:6,1:12,12:-12}[i])],check=True,text=True,capture_output=True,timeout=45).stdout.strip().split(",")
                    if len(wide)!=7 or wide[0]!="wide_pcm" or int(wide[1])<=0:
                        raise RuntimeError("invalid wide pitch diagnostic")
                    wide_rows.append([name,values[1],p,*wide[1:]])
                    print(name+","+values[1]+","+str(p)+","+",".join(wide),flush=True)
                    if p==5 and name in SPEECH and i==0:
                        wave_speech.append((name,voiced,target,original,unresolved,dry_run,bad_run,dips))
                elif len(lines)!=1:
                    raise RuntimeError("unexpected renderer evidence")
                # Only signature and extreme voice A/B/C plus all speech voices.
                recordings.append((row[1],str(p),pcm))
            # A single common RMS target, lowered when any sample would clip.
            target=min(.08,min(.9*rms(x)/max(abs(v) for v in x) for _,_,x in recordings))
            rng.shuffle(recordings)
            for k,(preset,profile,pcm) in enumerate(recordings):
                file=f"{stem}-{k+1:02d}.wav";write_wav(evidence/file,pcm,target/rms(pcm))
                mapping.writerow([file,name,preset,profile])
    with (evidence/"articulation.csv").open("w",newline="",encoding="utf-8") as f:
        w=csv.writer(f);w.writerow(["clip","profile","highband_rich_frames","mapped_energy_dips_below_minus12dB","mapped_log_envelope_corr","output_presence_share_db"]);w.writerows(articulation_rows)
    with (evidence/"pitch-wide-pcm.csv").open("w",newline="",encoding="utf-8") as f:
        w=csv.writer(f);w.writerow(["clip","preset","profile","voiced_input_frames","target_within_100c","dry_within_100c","unresolved_output","max_dry_run_20ms","median_abs_target_error_cents"]);w.writerows(wide_rows)
    # Preserve the earlier paired gate. Additional absolute wide-register
    # speech admission is not a substitute for the historical estimator.
    low=[r for r in wide_rows if r[1]=="demon" and r[2]==5 and r[0] in SPEECH]
    if len(low)!=2: raise RuntimeError("missing low-register speech evidence")
    for clip,preset,profile,n,t,d,u,run,err in low:
        n,t,d,u,run=map(int,(n,t,d,u,run))
        print("phase_absolute",clip,n,t,d,u,run,flush=True)
        if d>0 or (clip=="speech_male" and (t<.65*n or u>.30*n)) or (clip=="speech_female" and t<.80*n):
            raise RuntimeError("absolute low-register speech gate: "+clip)
    qualify_pairs(continuity,evidence)
    (evidence/"LISTENING.md").write_text(
        "# OPTIC blind audition — human panel pending\n\n"
        "Profile 1=historical 24 ms, 5=current waveform 32 ms, 6=pinned M2i waveform 32 ms. "
        "Do not open blind-key.csv until ratings are recorded. Files within a clip share RMS target; "
        "delay-aligned to source. These are not commercial character references.\n\n"
        "For each file: identify character unaided, rate similarity to intended archetype, fun, intelligibility, "
        "naturalness and artifacts on 1–5 scale. Record source/character/score and comments. "
        "Include separately authorized Minion reference and live laughter/singing tests before likeness admission. "
        "At least 5 independent listeners; target >=80% correct archetype recognition, median >=4/5 fun and intelligibility. "
        "No scores have been collected by this script.\n", encoding="utf-8")
    # Fail closed on signature speech. Not a listener score: this guards
    # the reported alternating original voice and prolonged transform loss.
    if len(wave_speech)!=2:
        raise RuntimeError("missing waveform signature speech")
    failures=[]
    for name,n,t,d,u,run,bad,dips in wave_speech:
        print("wave_signature",name,n,t,d,u,run,bad,dips,flush=True)
        if t<.85*n or d>2 or run>1 or u>.15*n or dips>.05*n:
            failures.append(name)
    if failures:
        raise RuntimeError("waveform signature continuity gate: "+", ".join(failures))
if __name__=="__main__":main()
