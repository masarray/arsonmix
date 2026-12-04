#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""V2 exact-source, pinned singer evidence; no source or derivative audio published."""
import array
import pathlib
import subprocess
import sys
import wave
from harmony_vocalset_qualification import CLIPS, ATTRIBUTION, download

def main():
    if len(sys.argv)!=4:
        raise SystemExit("renderer workdir commit")
    renderer, work, sha = sys.argv[1:]
    work=pathlib.Path(work)
    work.mkdir(parents=True,exist_ok=True)
    evidence=work/"evidence"
    evidence.mkdir(exist_ok=True)
    (evidence/"attribution.txt").write_text(ATTRIBUTION.replace("Harmonice processing","Harmony V2 processing"),encoding="utf-8")
    (evidence/"head.txt").write_text(sha+"\n",encoding="utf-8")
    oracle=subprocess.run([renderer],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90)
    (evidence/"oracle.csv").write_text(oracle.stdout,encoding="utf-8")
    print(oracle.stdout,flush=True)
    # Always collect independent singer evidence even if the oracle fails.
    failed=oracle.returncode!=0
    with (evidence/"singers.csv").open("w",encoding="utf-8") as out:
        out.write("clip,blob_sha,variant,rate,input_rms,output_rms,peak,side_rms,voiced_fraction,wall_over_audio,worst_callback_ratio\n")
        for name in ("f1_long_straight_a.wav","f1_long_straight_i.wav","m1_long_straight_a.wav","m2_long_straight_i.wav"):
            blob,size=CLIPS[name]
            source=work/name
            download(name,blob,size,source)
            with wave.open(str(source),"rb") as w:
                rate=w.getframerate()
                if w.getsampwidth()!=2 or w.getnchannels()!=1:
                    raise RuntimeError("unexpected PCM format")
                w.setpos(rate)
                samples=array.array("h",w.readframes(min(4*rate,w.getnframes()-rate)))
            if sys.byteorder!="little":samples.byteswap()
            peak=max(abs(x) for x in samples)
            pcm=array.array("f",(float(x)*.25/peak for x in samples))
            raw=work/"input.f32"
            raw.write_bytes(pcm.tobytes())
            result=subprocess.run([renderer,str(raw),str(rate)],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90)
            print(name+"\n"+result.stdout,flush=True)
            for line in result.stdout.splitlines():
                if line.startswith("singer,"):
                    out.write(name+","+blob+","+line[len("singer,"):]+"\n")
            if result.returncode or sum(line.startswith("singer,") for line in result.stdout.splitlines())!=4:
                failed=True
    if failed:raise SystemExit("M2 oracle or singer stability gate failed")

if __name__=="__main__":main()
