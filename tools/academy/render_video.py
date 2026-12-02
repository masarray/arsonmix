"""Silent visual walkthrough from checked-in actual mixer screenshots.
No simulated screen recording; subtitle and transcript are separate.
"""
from pathlib import Path
import subprocess, sys
root=Path(__file__).resolve().parents[2]
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
# Each frame is a genuine screenshot. Keep the complete editor visible.
inputs=[]
for name in ("console-overview-960.jpg","console-routing.jpg","console-faders.jpg","academy-editor-vocal-delay-v2.jpg"):
    inputs += ["-loop","1","-framerate","2","-t","5","-i",str(root/"site/media"/name)]
filters=";".join(f"[{i}:v]scale=640:360:force_original_aspect_ratio=decrease,pad=640:360:(ow-iw)/2:(oh-ih)/2:color=0x10141b,setsar=1,format=yuv420p[v{i}]" for i in range(4))
filters+=";"+"".join(f"[v{i}]" for i in range(4))+"concat=n=4:v=1:a=0[v]"
subprocess.run(["ffmpeg","-hide_banner","-loglevel","error","-y",*inputs,"-filter_complex_threads","1","-filter_complex",filters,"-map","[v]","-an","-c:v","libvpx-vp9","-crf","38","-b:v","0","-threads","2",str(out/"first-mix-walkthrough.webm")],check=True)
subprocess.run(["ffprobe","-v","error","-show_entries","format=duration,size","-of","json",str(out/"first-mix-walkthrough.webm")],check=True)
