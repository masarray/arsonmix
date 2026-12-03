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
assert 'getEnvironmentVariable("ARSONMIX_SONKU_NATIVE_GUI","1")!="0"' in main
assert 'withInitialisationData("arMixSonKuRenderer"' in main
assert 'if(data)return data.arMixSonKuRenderer?.[0]!=="WEBVIEW2_AB"' in bridge
assert 'sonkuNativeRequired(view))' in bridge
assert 'data.arMixSonKuRenderer?.[0]!=="WEBVIEW2_AB"' in js
assert 'SONKU_NATIVE_EDITOR_PRESENTED' in main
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
assert 'sonku_v12_knob_png' in h and '0x797a75' in h and '0x72736d' in h
assert 'motion_.setToggleState(state_.valid' in h
assert 'direction_.setToggleState(state_.valid' in h
print("SonKu premium metal atlas, visual source parity and readback projection PASS")

# All existing close calls keep their established lifecycle sequence; SonKu is
# also destroyed before shared WebView cleanup, never left with a stale target.
close_all=main.split("void closeAllPluginEditors() noexcept {",1)[1].split("void closeEditorsForNativeRackEdit",1)[0]
assert close_all.index("closeLimiterWeb(true);") < close_all.index("closePluginEditor();") < close_all.index("closeImmerSIBEditor();") < close_all.index("sonkuNativeWindow_.reset();") < close_all.index("floatingBuiltinFx_.clear();")

pose=h.split("void setPose(",1)[1].split("std::array<Point,2> displayed_",1)[0]
assert "getUnion(dirtyBounds(displayed_[i]))" in pose and "repaint(dirty)" in pose and "repaint();" not in pose
assert "clipRegionIntersects" in h and "controlChanged" in h
assert "stage_.cancelGesture()" in h and "pending_.clear()" in h

# Win32 headers define legacy near/far macros. Never use them as C++ identifiers.
assert not re.search(r"\b(?:near|far|small)\b",h)
assert "const int backIndex=" in h and "frontIndex=1-backIndex" in h

# Small/Large use the approved header atlas, a single logical faceplate and
# the same live DSP/identity path. This is a source guard, not a DPI test.
assert 'w[]={151,69,48,46}' in h and 'height[]={35,29,24,24}' in h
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
assert 'cap_=sonkuArtwork("sonku_v12_knob_png").createCopy()' in h and 'drawImageTransformed(cap_' not in h
assert 'sonkuVisualPosition' in h and 'void animateReadback(double dt)' in h
assert 'slider.setEnabled(editable&&supported);' in h and 'const bool editable=state_.valid;' in h
assert 'running_=wantsMotion&&(moved||(running_&&now-lastMotionAt_<1000.0))' in h
assert 'void updateStage(bool enabled,double dt)' in h and 'sonku.power' in h and 'sonku.close' in h
print("SonKu clean assets and stable presentation source guard PASS (not runtime)")

# Pixel interpolation is presentation-only. Check monotonic non-overshooting
# response over irregular frame pacing and convergence in 0.5 s at 60 Hz.
import math,zlib
for begin,end in ((0.,260.),(260.,0.),(31.,31.)):
    for dt in (1/240,1/120,1/60,1/30,.1):
        v=begin
        for _ in range(math.ceil(.5/dt)):
            v_next=v+(end-v)*(1-math.exp(-dt/.045))
            assert min(v,end)-1e-9<=v_next<=max(v,end)+1e-9
            v=v_next
        assert abs(v-end)<.01
# Check PNG pixel payload, not just the header. New asset is filter 0 RGBA.
chunks=[];p=8
while p<len(cap):
    n=struct.unpack(">I",cap[p:p+4])[0]
    if cap[p+4:p+8]==b"IDAT":chunks.append(cap[p+8:p+8+n])
    p+=12+n
rgba=zlib.decompress(b"".join(chunks));stride=192*4+1
assert len(rgba)==192*stride and all(rgba[y*stride]==0 for y in range(192))
assert rgba[4]==0 and rgba[96*stride+1+96*4+3]==255
assert 'visualActive_[i]=false;sliders_[i].getProperties().remove("sonkuVisualPosition")' in h
assert 'if(controlChanged||finished||' in h
print("SonKu presentation interpolation arithmetic and clean RGBA payload PASS")

# Authoritative WebView V12 asset pinned from read-only PR #1034.
import hashlib
original=(art/"sonku_v12_knob.png").read_bytes()
assert hashlib.sha1(b"blob "+str(len(original)).encode()+b"\0"+original).hexdigest()=="7bae3ba396c9c952d7e549e7236bf4ece257d147"
assert struct.unpack(">II",original[16:24])==(96,96)
assert "sonku_artist_" not in h
assert "tickGeometry_[21][4]" in h and "const bool bipolar=slider.getName()" in h
assert "sonkuPassiveSnapshot_={};" not in main
assert "dialBase_=juce::Image" in h and "sonku_listener_top_png" in h and "g.drawImage(foreground_,area" in h
assert "sonkuSettingsEqual(next.settings,state_.settings)" in h
assert "const auto snap=reuse?sonkuPassiveSnapshot_:approvedNativeSnapshot();" in main
assert "now-sonkuPassiveSnapshotAt_<=200." in main
assert "if(reuse)return readNativeSonKuPilot(channel,instance,epoch,slot,true);" in main
assert "const auto submit=[safe,readFresh]" in main and "const auto power=[safe,readFresh]" in main
assert "sonkuPassiveSnapshot_=snapshot;" in main
print("SonKu original V12 artwork and passive snapshot reuse source guard PASS (not measured runtime)")

# Multi-control gestures must survive a pending DSP ACK independently.
# Source guard, not a runtime input/ACK qualification.
assert "std::deque<Edit> queued_" in h
assert "std::erase_if(queued_,[&](const Edit& e){return e.key==key;});" in h
assert "queued_.push_back(Edit{key,std::move(value),stopMotion,hold})" in h
assert "queued_.front());queued_.pop_front()" in h
assert "std::any_of(queued_.begin(),queued_.end()" in h
assert "queued_.reset()" not in h
assert "drag_=-1;forceProjection_=true;stage_.cancelGesture()" in h
assert "if(getTimerInterval()!=1000/desiredHz)startTimerHz(desiredHz)" in h
print("SonKu multi-control ACK queue and idle lifecycle source guard PASS (not runtime)")

# V12 original alpha and source SVG geometry; no heuristic pixel mask.
listener=(ROOT/"site/preview-v2/assets/sonku-listener-top.png").read_bytes()
assert hashlib.sha1(b"blob "+str(len(listener)).encode()+b"\0"+listener).hexdigest()=="31de77d1126d318d81ff43297d97adb2187bccfa"
for name,ids in {"sonku_v12_stage_back.svg":("skBg","skFloor","skShadow","skRail"),"sonku_v12_stage_front.svg":("skRail",),"sonku_v12_stage_glass.svg":("skGlass",),"sonku_v12_cabinet.svg":("skCabinet","skBaffle","skCone","skDome")}.items():
    svg_source=(art/name).read_text()
    parsed=ET.fromstring(svg_source)
    for id_ in ids:
        gradient=re.search(r'<(?:radialGradient|linearGradient) id="'+id_+r'"[^>]*>.*?</(?:radialGradient|linearGradient)>',js).group(0)
        assert gradient in svg_source,(name,id_)
    assert name in (ROOT/"CMakeLists.txt").read_text()
assert 'sonkuArtwork("sonku_listener_top_png")' in h
stage=h.split("class SonKuNativeStage final",1)[1].split("class SonKuNativeLook final",1)[0]
assert "getPixelAt" not in stage and "setPixelAt" not in stage
assert "juce::Drawable::createFromSVG" in stage and "M52 174" in (art/"sonku_v12_stage_back.svg").read_text()
assert "stage_.setBounds(20,77,534,440)" in h
assert "46.f*s-gap" in stage and ".96-.20*d" in stage
assert "148.f*static_cast<float>(std::cos(mid))" in stage
assert stage.index("if(p[backIndex].depth>=0)draw(backIndex)") < stage.index("g.drawImage(foreground_,area") < stage.index("if(p[backIndex].depth<0)draw(backIndex)")
print("SonKu V12 original listener alpha, cached SVG stage, geometry and layout source guard PASS (not runtime)")
