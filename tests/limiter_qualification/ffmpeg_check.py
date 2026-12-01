# SPDX-License-Identifier: AGPL-3.0-only
"""Cross-check actual lab output against FFmpeg ebur128; generated fixtures only."""
import array, json, math, pathlib, re, subprocess, sys
lab=pathlib.Path(sys.argv[1]).resolve()
out=pathlib.Path(sys.argv[2]);out.mkdir(parents=True,exist_ok=True)
print(subprocess.check_output(["ffmpeg","-version"],text=True).splitlines()[0])
presets=["balanced-live-stream","clean-peak-control","transparent-master","punchy-drums","smooth-vocal-speech","bass-control"]
rows=[]
for rate in [44100,48000,88200,96000,176400,192000]:
    pcm=array.array("f")
    for i in range(rate*8):
        t=i/rate
        level=0.07 if t<3 else 0.27 if t<6 else 0.13
        x=level*(math.sin(2*math.pi*997*t)+.3*math.sin(2*math.pi*73*t))
        # Shifted high-frequency component tests reconstructed peak estimation.
        y=.8*x+.05*math.sin(2*math.pi*(rate/4)*t+math.pi/4)
        pcm.extend((x,y))
    raw=out/f"input-{rate}.f32le";raw.write_bytes(pcm.tobytes())
    for preset in presets if rate==48000 else presets[:1]:
        wav=out/f"{rate}-{preset}.wav"
        args=[str(lab),"render",str(raw),str(wav),str(rate),preset,"12","-1"]
        native=json.loads(subprocess.check_output(args,text=True))
        ff=subprocess.run(["ffmpeg","-hide_banner","-nostats","-i",str(wav),"-af","ebur128=peak=true","-f","null","-"],capture_output=True,text=True,check=True).stderr
        summary=ff.rsplit("Summary:",1)[1]
        def value(pattern):return float(re.search(pattern,summary).group(1))
        i=value(r"\bI:\s*(-?[\d.]+) LUFS")
        tp=value(r"Peak:\s*(-?[\d.]+) dBFS")
        lra=value(r"\bLRA:\s*(-?[\d.]+) LU")
        di=native["lufs_i"]-i;dt=native["held_dbtp"]-tp
        # Independent meter is rounded to 0.1 dB. Not an EBU certification.
        ok=(native["analysis_gaps"]==0 and native["latency_samples"]==0 and native["lufs_i_valid"] and native["held_dbtp_valid"] and abs(di)<=.2 and abs(dt)<=.4)
        row={"rate":rate,"preset":preset,"native":native,"ffmpeg_i":i,"ffmpeg_tp":tp,"ffmpeg_lra":lra,"delta_i":di,"delta_tp":dt,"pass":ok}
        rows.append(row);print(json.dumps(row),flush=True)
        wav.unlink()
    raw.unlink()
(out/"ffmpeg-crosscheck.json").write_text(json.dumps(rows,indent=2))
if not all(x["pass"] for x in rows):sys.exit(1)
