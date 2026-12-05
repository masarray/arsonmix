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
def qualify_pairs(pairs,evidence):
    # Keep the baseline immutable. Compare on the very same decoded PCM
    # rather than hardcoding results from a different FFmpeg/runner version.
    expected={(clip,preset) for clip in [*SPEECH,"f1_long_straight_a.wav","f1_long_straight_i.wav","m1_long_straight_a.wav","m2_long_straight_i.wav"] for preset in ("banana-crew","chipmunk","demon")}
    if len(pairs)!=18 or {(c,p) for c,p,_,_ in pairs}!=expected:
        raise RuntimeError("incomplete paired fidelity corpus")
    failures=[]
    with (evidence/"paired-m2d.csv").open("w",newline="",encoding="utf-8") as f:
        w=csv.writer(f)
        w.writerow(["preset","subset","input_frames","baseline_target","candidate_target","baseline_dry","candidate_dry","baseline_unresolved","candidate_unresolved"])
        for preset in ("banana-crew","chipmunk","demon"):
            for subset in ("speech","singing","all"):
                rows=[(a,b) for c,p,a,b in pairs if p==preset and (subset=="all" or (c in SPEECH)==(subset=="speech"))]
                a=[sum(row[0][j] for row in rows) for j in range(4)]
                b=[sum(row[1][j] for row in rows) for j in range(4)]
                w.writerow([preset,subset,a[0],a[1],b[1],a[2],b[2],a[3],b[3]])
                print("paired_m2d",preset,subset,a,b,flush=True)
                # Aggregate 2 percentage point noninferiority margin.
                # Subsets are diagnostic except Banana signature speech.
                margin=math.ceil(.02*a[0])
                if subset=="all" and (b[1]<a[1]-margin or b[3]>a[3]+margin):
                    failures.append(preset+": target or unresolved regression")
                if preset=="banana-crew" and subset=="speech" and (b[1]<a[1] or b[2]>a[2]):
                    failures.append("signature speech regression")
    if failures:
        raise RuntimeError("; ".join(failures))

def main():
    exe, work, sha, *baseline = sys.argv[1:]
    if len(baseline)>1:
        raise RuntimeError('expected at most one pinned baseline renderer')
    pairs=[]
    continuity=[]
    wave_speech=[]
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
            tasks=[(i,1) for i in (range(18) if name in SPEECH else (0,1,12))]
            tasks += [(i,p) for i in (0,1,12) for p in (0,2,3,4)]
            tasks += [(i,5) for i in (range(18) if name in SPEECH else (0,1,12))]
            recordings=[("dry","dry",dry)]
            for i,p in tasks:
                result=subprocess.run([exe,str(raw),str(RATE),str(i),str(p),str(wet)],check=True,text=True,capture_output=True,timeout=30)
                lines=result.stdout.strip().splitlines()
                row=lines[0].split(",")
                if len(row)!=15 or row[0]!="recorded":
                    raise RuntimeError("invalid renderer evidence")
                if (p<3 and int(row[4])!=(1920,1152,480)[p]) or (3<=p<=4 and not 1500<=int(row[4])<=2400) or (p==5 and int(row[4])!=1536):
                    raise RuntimeError("wrong reported delay")
                pcm=floats(wet)
                if len(pcm)!=len(dry) or not all(math.isfinite(x) for x in pcm):
                    raise RuntimeError("invalid rendered audio")
                out.writerow([name,digest,*row[1:]]);f.flush()
                print(name+","+lines[0],flush=True)
                if i in (0,1,12):
                    if len(lines)!=3:
                        raise RuntimeError("missing independent PCM pitch/continuity diagnostic")
                    values=lines[1].split(",")
                    if len(values)!=8 or values[0]!="pitch_pcm" or values[1:3]!=row[1:3]:
                        raise RuntimeError("invalid independent PCM pitch evidence")
                    voiced,target,original,unresolved=map(int,values[3:7])
                    if voiced<=0 or max(target,original,unresolved)>voiced:
                        raise RuntimeError("invalid pitch frame counts")
                    pitch_writer.writerow([name,*values[1:]]);pitch.flush()
                    print(name+","+lines[1],flush=True)
                    c=lines[2].split(",")
                    if len(c)!=7 or c[0]!="continuity" or c[1:4]!=values[1:4]:
                        raise RuntimeError("invalid continuity evidence")
                    dry_run,bad_run,dips=map(int,c[4:])
                    cw.writerow([name,*c[1:]]);cont.flush()
                    print(name+","+lines[2],flush=True)
                    continuity.append((name,values[1],p,voiced,target,original,unresolved,dry_run,bad_run,dips))
                    if p==5 and name in SPEECH and i==0:
                        wave_speech.append((name,voiced,target,original,unresolved,dry_run,bad_run,dips))
                    if p==1 and baseline:
                        old=subprocess.run([baseline[0],str(raw),str(RATE),str(i),"1",str(wet)],check=True,text=True,capture_output=True,timeout=30)
                        old_lines=old.stdout.strip().splitlines()
                        if len(old_lines)!=2:
                            raise RuntimeError("incomplete pinned baseline")
                        prior=old_lines[1].split(",")
                        if prior[:4]!=values[:4] or len(prior)!=8:
                            raise RuntimeError("unpaired baseline input/pitch evidence")
                        old_counts=tuple(map(int,prior[3:7]))
                        if old_counts[0]!=voiced:
                            raise RuntimeError("baseline input F0 mismatch")
                        pairs.append((name,values[1],old_counts,(voiced,target,original,unresolved)))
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
    if baseline:
        qualify_pairs(pairs,evidence)
    (evidence/"LISTENING.md").write_text(
        "# OPTIC blind audition — human panel pending\n\n"
        "Profile 0=40 ms reference, 1=24 ms live, 2=10 ms experimental, 3=continuous spectral with adaptive formant correction, 4=coupled spectral, 5=waveform replacement with coupled pitch/formant, 32 ms nominal source delay (reported delay in recorded.csv). "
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
