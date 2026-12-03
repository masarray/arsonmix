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
bridge=(ROOT/"web/approved-native-bridge.js").read_text()
assert 'getEnvironmentVariable("ARSONMIX_SONKU_NATIVE_GUI","1")=="1"' in main
assert 'action:"nativeSonKuEditorOpen"' in bridge and "requestSonKuNativeEditor(view,editor)" in bridge
assert 'reply.renderer==="JUCE_SVG_PNG"' in bridge and 'ack->setProperty("renderer","JUCE_SVG_PNG")' in main
assert "nativeSonKuEditorOpen" not in js and "nativePilotOpen" not in js
assert "const auto limit=std::abs(speed)*.2*dt" in h
assert "juce::jlimit(-limit,limit,correction)" in h
assert "LEGACY_DSP_MODE_NOT_SUPPORTED" not in main
assert "void upgradeLegacy()" in h and 'o->setProperty("renderMode",9)' in h
assert 'preset_.setItemEnabled(8,upgradeAvailable)' in h
assert '((i!=4&&i!=7&&i!=8)||room!=0)' in h
assert bridge.index("requestSonKuNativeEditor(view,editor)") < bridge.index("const host=window[surface.windowKey]")
# Native preset constants must not silently drift from the established web table.
import re
p=re.search(r"factory_\[\]=\{(.*?)\};",h,re.S).group(1)
native=re.findall(r"\{([^{}]+)\}",p)
assert len(native)==6
keys=("moving","revolutionSeconds","stereoSpreadDegrees","outputTrim",
      "sourceDistanceMeters","roomAmount","ambience","sceneVoicing")
for name,values in zip(("orbitStage","music","studio","wide","deep","orbit"),native):
    web=re.search(r"\b"+name+r":Object\.freeze\(\{([^}]+)\}",js).group(1)
    fields=dict(part.strip().split(":",1) for part in web.split(","))
    def value(s):
        s=s.strip()
        return s if s in ("true","false") else float(s)
    assert [value(x) for x in values.split(",")]==[value(fields[k]) for k in keys],name
print("SonKu native GUI pilot source/asset/preset contract PASS (not runtime qualification)")

# Premium metal atlas is the source for both reference faceplate and native cache.
atlas=ET.parse(art/"sonku_button_skin.svg").getroot()
assert atlas.attrib["viewBox"]=="0 0 775 128"
cells={n.attrib.get("id"):n for n in atlas.iter()}
for row,(x,y) in enumerate(((572,76),(587,170),(732,7),(783,7))):
    for state in ("idle","hover","pressed","selected","disabled"):
        assert "metal-"+str(row)+"-"+state in cells
    face=by_id["premium-key-"+str(x)+"-"+str(y)]
    source=cells["metal-"+str(row)+"-"+("selected" if row in (0,3) else "idle")]
    for a,b in zip(source,face):
        assert a.tag==b.tag and a.attrib==b.attrib
assert 'sonku_button_skin_clean_svg' in h and 'atlas.getClippedImage' in h
assert 'motion_.setToggleState(state_.valid' in h
assert 'direction_.setToggleState(state_.valid' in h
print("SonKu premium metal atlas, visual source parity and readback projection PASS")

# All existing close calls keep their established lifecycle sequence; SonKu is
# also destroyed before shared WebView cleanup, never left with a stale target.
close_all=main.split("void closeAllPluginEditors() noexcept {",1)[1].split("void closeEditorsForNativeRackEdit",1)[0]
assert close_all.index("closeLimiterWeb(true);") < close_all.index("closePluginEditor();") < close_all.index("closeImmerSIBEditor();") < close_all.index("sonkuNativeWindow_.reset();") < close_all.index("floatingBuiltinFx_.clear();")

pose=h.split("void setPose(",1)[1].split("std::array<Point,2> displayed_",1)[0]
assert "getUnion(displayed_[i].rect)" in pose and "repaint(dirty)" in pose and "repaint();" not in pose
assert "clipRegionIntersects" in h and "controlChanged" in h
assert "stage_.cancelGesture()" in h and "pending_.clear()" in h

# Win32 headers define legacy near/far macros. Never use them as C++ identifiers.
assert not re.search(r"\b(?:near|far|small)\b",h)
assert "const int backIndex=" in h and "frontIndex=1-backIndex" in h

# Small/Large use the approved header atlas, a single logical faceplate and
# the same live DSP/identity path. This is a source guard, not a DPI test.
assert 'w[]={151,69,48,46}' in h and 'y[]={0,39,72,100}' in h
assert 'small_.setBounds(732,7,48,24)' in h and 'large_.setBounds(783,7,46,24)' in h
assert 'std::array<std::array<juce::Image,5>,4>' in h
assert 'class ScaledContent final' in h and 'editor.setTransform(juce::AffineTransform::scale(scale))' in h
assert 'setContentComponentSize(w,h)' in h and 'getEventRelativeTo(editor_)' in h
assert 'small_.setToggleState(compactMode,juce::dontSendNotification)' in h
print('SonKu Small/Large native presentation source contract PASS (not Windows DPI qualification)')

# FIELD visual correction: preserve original V2 source; clean production assets are independent.
import struct
cap=(art/"sonku_knob_gold_clean.png").read_bytes()
assert cap[:8]==b"\x89PNG\r\n\x1a\n" and struct.unpack(">IIBB",cap[16:26])==(192,192,8,6)
clean=ET.parse(art/"sonku_button_skin_clean.svg").getroot()
assert clean.attrib["viewBox"]=="0 0 775 128"
assert len([n for n in clean.iter() if n.attrib.get("id","").startswith("clean-")])==20
assert 'cap_=sonkuArtwork("sonku_knob_gold_clean_png")' in h and 'drawImageTransformed(cap_' not in h
assert 'sonkuVisualPosition' in h and 'void animateReadback(double dt)' in h
assert 'slider.setEnabled(editable&&supported);' in h and 'const bool editable=state_.valid;' in h
assert 'running_=wantsMotion&&(moved||(running_&&now-lastMotionAt_<1000.0))' in h
assert 'void updateStage(bool enabled,double dt)' in h and 'sonku.power' in h and 'sonku.close' in h
print("SonKu clean assets and stable presentation source guard PASS (not runtime)")
