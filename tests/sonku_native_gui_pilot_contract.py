# SPDX-License-Identifier: AGPL-3.0-only
"""Source guard only, not a Windows GUI/PCM qualification."""
from pathlib import Path
import base64
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[1]
art=ROOT/"assets/fx/sonku-native"
svg=ET.parse(art/"faceplate.svg").getroot()
assert svg.attrib["viewBox"]=="0 0 898 535"
by_id={n.attrib.get("id"):n for n in svg.iter()}
for name,node in {"sonku_room.png":"room-and-listener-cached",
    "sonku_speaker.png":"speaker-left-near","sonku_thumb.png":"slider-thumb-0",
    "sonku_knob_reference.png":"knob-cap-art-1"}.items():
    data=by_id[node].attrib["{http://www.w3.org/1999/xlink}href"]
    assert base64.b64decode(data.split(",",1)[1])==(art/name).read_bytes(),name
metal=by_id["brushed-metal-texture"].attrib["{http://www.w3.org/1999/xlink}href"]
assert base64.b64decode(metal.split(",",1)[1])==(ROOT/"assets/fx/graphic-eq31/geq31_brushed_metal.jpg").read_bytes()
h=(ROOT/"src/SonKuNativeFaceplate.h").read_text()
main=(ROOT/"src/Main.cpp").read_text()
js=(ROOT/"site/preview-v2/assets/mixer-native-sonku.js").read_text()
assert "class SonKuNativeStage" in h and "drawImage(speaker_" in h
assert "queueSettings(" not in h and "pollCompletion(" not in h and "WebBrowserComponent" not in h
assert "ARSONMIX_SONKU_NATIVE_GUI" in main and "nativeSonKuEditorOpen" in main
assert "safe->onAction(current.context)" in main
assert "s?.raw?.sonkuNativeGuiPilot===true" in js and "api.open(p.track,p.slot,true)" in js
print("SonKu native GUI pilot source/asset contract PASS (not runtime qualification)")
