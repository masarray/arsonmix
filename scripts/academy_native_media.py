"""Static, verified native learning media. No compiler in Pages builds."""
import hashlib
import json
import re
import shutil
import wave
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
MEDIA=ROOT/"site/academy-native"
AUDIO_KEYS=("native-compression","native-expansion","native-echo")
def verify_media():
    rows=json.loads((MEDIA/"manifest.json").read_text("utf-8"))
    items={x["name"]:x for x in rows}
    expected={key+"-"+side+".wav" for key in AUDIO_KEYS for side in ("dry","wet")}
    expected.update(("first-mix-walkthrough.webm","first-mix.smix","vocal-compressor.smix"))
    if len(rows)!=len(items) or set(items)!=expected:
        raise ValueError("Incomplete native audio evidence")
    for name,row in items.items():
        if Path(name).name!=name or not name.endswith((".wav",".webm",".smix")):
            raise ValueError("Invalid media filename")
        if not re.fullmatch(r"[a-f0-9]{40}",row["source"]) or not re.fullmatch(r"[a-f0-9]{64}",row["sha256"]) or type(row["run"]) is not int or type(row["job"]) is not int:
            raise ValueError("Invalid media provenance: "+name)
        data=(MEDIA/name).read_bytes()
        if len(data)!=row["size"] or hashlib.sha256(data).hexdigest()!=row["sha256"]:
            raise ValueError("Native learning media integrity failure: "+name)
    for key in AUDIO_KEYS:
        for side in ("dry","wet"):
            with wave.open(str(MEDIA/(key+"-"+side+".wav"))) as f:
                if (f.getnchannels(),f.getsampwidth(),f.getframerate(),f.getnframes())!=(2 if key=="native-echo" else 1,2,16000,48000):
                    raise ValueError("Unexpected native WAV format")
        if items[key+"-dry.wav"]["sha256"]==items[key+"-wet.wav"]["sha256"]:
            raise ValueError("Unchanged native demo")
    video=items["first-mix-walkthrough.webm"]
    if video["kind"]!="actual-screenshot-slideshow" or video["durationSeconds"]!=20 or not (MEDIA/video["name"]).read_bytes().startswith(bytes.fromhex("1a45dfa3")):
        raise ValueError("Invalid tutorial video evidence")
    for name in ("first-mix.smix","vocal-compressor.smix"):
        row=items[name]
        doc=json.loads((MEDIA/name).read_text("utf-8"))
        if row["kind"]!="native-windows-session-roundtrip" or doc.get("logicalOnly") is not True or doc.get("pluginState")!={} or doc.get("binding",{}).get("backend") or doc.get("binding",{}).get("playback") or doc.get("outputs",{}).get("active")!=0 or doc.get("outputs",{}).get("monitorEnabled") is not False or doc.get("master",{}).get("mute") is not True or doc.get("binding",{}).get("inputMask")!="0" or doc.get("binding",{}).get("outputMask")!="0" or doc.get("binding",{}).get("capture") or doc.get("inserts")!=[]:
            raise ValueError("Unsafe sample session: "+name)
    return items
def build_native_media(out):
    items=verify_media()
    out.mkdir(parents=True,exist_ok=True)
    for name in items:
        shutil.copyfile(MEDIA/name,out/name)
    shutil.copyfile(MEDIA/"manifest.json",out/"native-provenance.json")
