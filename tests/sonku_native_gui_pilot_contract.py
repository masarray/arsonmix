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
h=(ROOT/"src/SonKuNativeFaceplate.h").read_text(encoding="utf-8")
main=(ROOT/"src/Main.cpp").read_text(encoding="utf-8")
js=(ROOT/"site/preview-v2/assets/mixer-native-sonku.js").read_text(encoding="utf-8")
assert "class SonKuNativeStage" in h and "drawImage(speaker_" in h
assert "queueSettings(" not in h and "pollCompletion(" not in h and "WebBrowserComponent" not in h
assert "ARSONMIX_SONKU_NATIVE_GUI" in main and "nativeSonKuEditorOpen" in main
assert "safe->onAction(current.context)" in main
bridge=(ROOT/"web/approved-native-bridge.js").read_text(encoding="utf-8")
assert 'getEnvironmentVariable("ARSONMIX_SONKU_NATIVE_GUI","1")!="0"' in main
assert 'withInitialisationData("arMixSonKuRenderer"' in main
assert 'if(data)return data.arMixSonKuRenderer?.[0]!=="WEBVIEW2_AB"' in bridge
assert 'sonkuNativeRequired(view))' in bridge
assert 'data.arMixSonKuRenderer?.[0]!=="WEBVIEW2_AB"' in js
assert 'SONKU_NATIVE_EDITOR_PRESENTED' in main
assert 'action:"nativeSonKuEditorOpen"' in bridge and "requestSonKuNativeEditor(view,fresh)" in bridge
assert 'reply.renderer==="JUCE_SVG_PNG"' in bridge and 'ack->setProperty("renderer","JUCE_SVG_PNG")' in main
assert "nativeSonKuEditorOpen" not in js and "nativePilotOpen" not in js
assert "const auto limit=std::abs(speed)*.2*dt" in h
assert "juce::jlimit(-limit,limit,correction)" in h
assert "LEGACY_DSP_MODE_NOT_SUPPORTED" not in main
assert "void upgradeLegacy()" in h and 'o->setProperty("renderMode",9)' in h
assert 'preset_.setItemEnabled(8,upgradeAvailable)' in h
assert '((i!=4&&i!=7&&i!=8)||room!=0)' in h
assert bridge.index("requestSonKuNativeEditor(view,fresh)") < bridge.index("const host=window[surface.windowKey]")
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
assert "getUnion(displayed_[i].rect)" in pose and "repaint(dirty)" in pose and "repaint();" not in pose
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
assert "dialBase_=juce::Image" in h and 'sonkuArtwork("sonku_v12_listener_preview_png")' in h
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

# Owner-approved Flagship V12, NOT the stale legacy SVG branch.
APPROVED_V12={
    "sonku_v12_pan_slider.png": "f9f9699de7fb312b282553d138701017546775bf",
    "sonku_v12_brushed_graphite.jpg": "a5400c767444b44ee2ce9e5683be59dfc46d14b7",
    "sonku_v12_fastener.svg": "97685d0770e94e7db2187d66e5425b4bb4d60b2c",
    "sonku_v12_knob.png": "7bae3ba396c9c952d7e549e7236bf4ece257d147",
    "sonku_v12_listener_preview.png": "039becc58b034553bbfac22a942cc928f309523a",
    "sonku_v12_room_3d.png": "9407b19ace271883e87b8746ce2a3aa6d8a3cd76",
    "sonku_v12_speaker_approved.png": "9311055a21e2fc48cb4dcc734e569337842661e6"
}
for name,expected in APPROVED_V12.items():
    data=(art/name).read_bytes()
    assert hashlib.sha1(b"blob "+str(len(data)).encode()+b"\0"+data).hexdigest()==expected,name
    assert name in (ROOT/"CMakeLists.txt").read_text(encoding="utf-8"),name
assert 'stage_.setBounds(20,77,534,301)' in h
assert 'const int cx=84+135*i' in h and 'sliders_[i].setBounds(cx-34,416,68,70)' in h
stage=h.split("class SonKuNativeStage final",1)[1].split("class SonKuNativeLook final",1)[0]
assert 'getPixelAt' not in stage and 'setPixelAt' not in stage
assert 'azimuth_-yaw_' in stage and '1./(1.+.22*d)' in stage
assert '64.64*halfScale' in stage and 't*t*(3.-2.*t)' in stage
assert 'sonku_v12_brushed_graphite_jpg' in h and 'sonku_v12_pan_slider_png' in h
assert 'sonku_v12_fastener_svg' in h and 'geq31_brushed_metal_jpg' not in h.split('void buildChassis(){',1)[1]
print("Flagship V12 exact seven asset blobs and native source geometry guard PASS (not actual render)")

# The original 40px thumb must not be cropped by the older 32px component.
assert 'sliders_[i+4].setBounds(583,y+4,288,40)' in h
assert 'pos-9,cy-20,18,40' in h
assert 'screenState_.setBounds(451,46,103,22)' in h
assert 'chassisArtworkReady_&&fastenerReady_' in h
for i in range(5):
    y=235+i*58
    assert y+4+40<=518
    if i<4: assert y+4+40<=y+58-14
print("V12 full thumb containment and asset readiness source guard PASS")


# Flagship V2 opt-in: independently embedded raster assets; design preview is never a runtime texture.
import json
v2=json.loads((art/"flagship-v2/layout.json").read_text(encoding="utf-8"))
skin=(ROOT/"src/SonKuFlagshipV2Skin.h").read_text(encoding="utf-8")
cm=(ROOT/"CMakeLists.txt").read_text(encoding="utf-8")
for asset in v2["assets"]:
    filename=asset["file"]
    data=(art/"flagship-v2"/filename).read_bytes()
    assert hashlib.sha1(b"blob "+str(len(data)).encode()+b"\0"+data).hexdigest()==asset["gitBlob"],filename
    assert struct.unpack(">II",data[16:24])==(asset["width"],asset["height"]),filename
    if filename.startswith("preview-") or filename=="slider.png":
        assert "flagship-v2/"+filename not in cm
    else:
        assert "flagship-v2/"+filename in cm
        assert filename.replace(".","_") in skin+h
for kind,width in (("transport",752),("compact",354)):
    for state in ("idle","hover","pressed","selected","disabled"):
        filename=kind+"_"+state+".png"
        data=(art/"photo-v6"/filename).read_bytes()
        assert data[:8]==b"\x89PNG\r\n\x1a\n"
        assert struct.unpack(">IIBB",data[16:26])==(width,156,8,6)
        assert "photo-v6/"+filename in cm and filename.replace(".","_") in skin
assert 'ARSONMIX_SONKU_FLAGSHIP_V2","1")=="1"' in skin
assert "width=900,height=537" in skin
assert "stage_.setBounds(20,76,540,304)" in h
assert "shadowPadding(h)" in h and "sourceEnd=64" in skin
assert 'ack->setProperty("skin",skin)' in main
assert 'flagship_->drawKey' in h and 'flagship_->drawRotary' in h and 'flagship_->drawFader' in h
assert "preview-large" not in h+skin and "preview-small" not in h+skin
assert "queueSettings(" not in skin and "WebBrowserComponent" not in skin
print("Flagship V2 artwork, geometry and skin selection source contract PASS (not runtime qualification)")

# V2.1 visual refinement: same owner-supplied PAN bytes, full thumb containment,
# native Doto font and cached recesses. No animated blur or new timer.
assert 'sonku_v12_pan_slider_png' in skin and 'thumbWidth=18,thumbHeight=40' in skin
assert 'sliders_[i].setBounds(SonKuFlagshipV2Geometry::faderBounds(y))' in h
assert 'thumbTop=23,railLeft=2,railTop=33,railWidth=276,railHeight=9' in skin
assert 'activeLeft=3,activeWidth=274,activeHeight=2' in skin
assert 'activeWidth+thumbWidth,thumbHeight' in skin
assert 'railTop-G::thumbTop' in skin and 'activeTop-G::thumbTop' in skin
assert 'sonku.lcd' in h and 'InterSemiBold_otf' in skin and 'InterItalic_otf' in skin
assert 'Doto_ttf' not in skin
assert 'source.rescaled(132,132,juce::Graphics::highResamplingQuality)' in skin
assert 'makeWell(82,24)' in skin and 'makeWell(70,20)' in skin
assert 'stroke(7.f)' in skin and 'stroke(3.2f)' in skin
# SonKu uses Inter. The optional RappSon target legitimately embeds Doto.
sonku_artwork = cm.split("set(ARMIX_SONKU_NATIVE_ARTWORK", 1)[1].split("endif()", 1)[0]
assert "flagship-v2/Doto.ttf" not in sonku_artwork
assert "flagship-v2/Inter-SemiBold.otf" in cm and "flagship-v2/Inter-Italic.otf" in cm
assert (art/"flagship-v2/Doto.ttf").read_bytes()[:4] == b"\x00\x01\x00\x00"
print("V2.1 native PAN, rotary and LCD source guard PASS (not render proof)")

font=(art/"flagship-v2/Doto.ttf").read_bytes()
assert hashlib.sha1(b"blob "+str(len(font)).encode()+b"\0"+font).hexdigest()=="cecf379275ab521274d5fb5e63076ca5518370bf"
assert 'semiBold_->getName().startsWithIgnoreCase("Inter")' in skin
for name,sha in (("Inter-SemiBold.otf","52c84550ba03fa5543f14c5cb215b9b2c72946cb"),("Inter-Italic.otf","f78848b9877115dd9512c085aedd5c26e34dc7f6")):
    data=(art/"flagship-v2"/name).read_bytes()
    assert hashlib.sha1(b"blob "+str(len(data)).encode()+b"\0"+data).hexdigest()==sha

# V2.3 owner visual refinements; keep the approved Doto and knob paint unchanged.
assert 'getSliderLayout(juce::Slider& slider)' in h and 's.setLookAndFeel(&look_)' in h
assert '0xa5e8f4' in skin
assert 'cy=h*.5f;' in skin and 'left)+10,0,textW,h' in skin
assert 'drawHeaderSurface' in skin and 'drawHeaderCombo' in skin
assert 'ARMixReverbInter::InterRegular_ttf' in skin
assert 'geq31_brushed_metal_jpg' in h and 'fillRoundedRectangle(578.f,123.f' not in h
assert '0xb3e5ed' in h
print("V2.3 flat photo panel, ice blue rails, optical alignment and modern Inter header source guard PASS")

# V2.4 machined slot and true photographic face heights, shadow padding separate.
assert 'transportFaceHeight=40,roomFaceHeight=35' in skin
assert 'key(motion_,577,74,151,SonKuFlagshipV2Geometry::transportFaceHeight)' in h
assert 'key(rooms_[i],587+72*i,159,70,SonKuFlagshipV2Geometry::roomFaceHeight)' in h
assert 'track.reduced(1.f)' in skin and '0x030506' in skin and '0xa2aaa7' in skin
assert 'activeTop=36.5f' in skin
assert 74+40+math.ceil(40*24/132)<=123
assert 159+35+math.ceil(35*24/132)<212
assert 23<=33 and 33+9<=23+40
print("V2.4 machined slot and photographic face geometry source guard PASS")

# V2.5 owner refinement: four existing arc passes, no new blur, same icon footprint.
assert '0x63d5ee).withAlpha(.18f)' in skin and '0x54bfda).withAlpha(.46f)' in skin
assert '0xe0fbff).withAlpha(.72f)' in skin
chrome=(ROOT/"src/ArSonFloatingCloseButton.h").read_text(encoding="utf-8")
approved=(ROOT/"site/preview-v2/assets/mixer-contextual-buttons.css").read_text(encoding="utf-8")
icon=chrome.split('svgPath="',1)[1].split('"',1)[0]
assert icon in approved and 'center / 22px 22px' in approved
assert 'FloatingCloseButton closeButton_' in h and 'sonku.close' not in skin
assert 'g.strokePath(icon,juce::PathStrokeType(1.7f' in skin
assert 'headerIconButtonSize=26' in skin and 'closeButton_.setBounds(856+(iconSize-FloatingCloseButton::extent)/2' in h
assert 'baselineTop' not in skin and '0x78bfce' not in skin
assert 'italicFont(13.f)' in h
print("V2.5 bounded LED arc and vector header icon source guard PASS")

# V2.6 final visual freeze: shared corner radius and WebView semantic chrome.
assert 'panelCornerRadius=7.f' in skin and 'panel.addRoundedRectangle(578.f,123.f,304.f,400.f,radius)' in h
assert 'g.reduceClipRegion(panel)' in h
assert 'PowerVisualState' in skin and 'state_.rackOff?PowerState::rackOff' in h
assert all('0xff'+value in chrome and '#'+value in approved.replace('%23','#') for value in ('ef3e50','c52d40','ee8b93','633840','48292f','b27078','f4f8fa'))
assert '0x335c51,0x204539,0x428969,0x76f0b9' in skin
print("V2.6 restrained LED, shared rounded panel and semantic header source guard PASS")

# Native qualification: approved V2 is the FIELD default on this independent branch.
assert 'return running_||drag_>=0||visualMoving_?60:(pending_.isNotEmpty()||powerPollUntil_>0)?12:4;' in h
assert 'powerExpectedBypass_=!state_.bypassed;' in h
assert 'power_(powerExpectedBypass_);' in h and 'powerPollUntil_=0;powerExpectedBypass_=false;' in h
assert 'if(azimuthDegrees!=lastDisplayedAzimuth_)' in h
assert 'g.clipRegionIntersects(listenerBounds.getSmallestIntegerContainer().expanded(2))' in h
assert 'if(!verifyOwnedFloatingPresentation(*this,mixer_)){closeButtonPressed();return false;}' in h
print("SonKu native FX qualification cadence/lifecycle source contracts PASS")

# V2.7: owner WebView-inspired materials and Figma Inter reconciliation.
assert 'juce::Colour(0x3d282725)' in h and 'juce::Colour(0x9e141616)' in h
assert 'finish.addColour(.55,juce::Colour(0x29282725))' in h
assert 'sonkuColour(0x41413f),0,1,sonkuColour(0x181b1c)' in h
assert 'juce::Colour(0xd1181c18)' in h and 'sonkuColour(0x101412)' in h
assert 'semiBoldFont(i<4?13.f:12.f)' in h and 'g.setFont(label.getFont())' in skin
assert 'semiBoldFont(keyRow(b)==0?11.f:9.f)' in skin
print("V2.7 Figma material and Inter typography source contract PASS (not runtime render)")

# Native title chrome follows the logical faceplate width; control bounds (not
# an x cutoff or a renderer-specific coordinate list) own interaction first.
title_hit=h.split("bool isWindowDragPoint(",1)[1].split("void setSmallMode(",1)[0]
assert "getLocalBounds().toFloat().withHeight" in title_hit
for control in ("preset_", "small_", "large_", "powerButton_", "closeButton_"):
    assert "!"+control+".getBounds().toFloat().contains(point)" in title_hit
window=h.split("class SonKuNativeWindow final",1)[1]
assert "e.getEventRelativeTo(editor_).position" in window
assert "dragWindow_=editor_->isWindowDragPoint(p)" in window
assert "if(!editor_||!e.mods.isLeftButtonDown())return" in window
assert "if(dragWindow_&&e.mods.isLeftButtonDown())dragger_.dragComponent" in window
print("SonKu native title drag routing and control exclusions PASS (source guard)")
