#!/usr/bin/env python3
"""Copy the verified product landing assets, without touching /preview/ build."""
from pathlib import Path
import shutil
import sys
import json
import re
from hashlib import sha256
ROOT = Path(__file__).resolve().parents[1]
OUT = Path(sys.argv[1] if len(sys.argv)>1 else "dist-pages").resolve()
if not (OUT/"index.html").is_file() or not (OUT/"preview/index.html").is_file():
    raise SystemExit("Build approved Pages GUI before staging marketing assets")
if OUT == ROOT or OUT == ROOT/"site":
    raise SystemExit("Unsafe landing asset output path")
for name in ("landing.css","downloads.js","fx-detail.css","showcase.js","site-design.css"):
    source=ROOT/"site"/name
    if not source.is_file(): raise SystemExit("Missing landing asset "+name)
    shutil.copyfile(source,OUT/name)
# One local, upstream-pinned variable Inter font for public pages only.
font_source = ROOT/"site/fonts/InterVariable.woff2"
font_bytes = font_source.read_bytes()
from hashlib import sha1
if sha1(b"blob "+str(len(font_bytes)).encode()+b"\0"+font_bytes).hexdigest() != "5a8d3e72ad7ffb62af3b146e1b1f54ab5813a212":
    raise SystemExit("Inter font provenance mismatch")
(OUT/"fonts").mkdir(exist_ok=True)
shutil.copyfile(font_source, OUT/"fonts/InterVariable.woff2")
shutil.copyfile(ROOT/"web/assets/fonts/OFL-LICENSE-Inter.txt", OUT/"fonts/OFL-LICENSE-Inter.txt")
# Serve the exact AGPL-3.0 source license locally. Marketing pages do not
# navigate to GitHub UI, and the distributed license must be byte-identical
# to the authoritative repository root LICENSE.
license_source=ROOT/"LICENSE"
if not license_source.is_file() or license_source.stat().st_size<1000:
    raise SystemExit("Missing authoritative root AGPL license")
shutil.copyfile(license_source,OUT/"LICENSE.txt")
source_media=ROOT/"site/media"
target_media=OUT/"media"
if target_media.exists(): shutil.rmtree(target_media)
target_media.mkdir()
# This compact PNG depicts the shipped Audio Assistant, not a mixer capture.
assistant_icon = source_media / "audio-assistant.png"
if not assistant_icon.is_file() or not 0 < assistant_icon.stat().st_size <= 32768:
    raise SystemExit("Missing or oversized landing Audio Assistant PNG")
shutil.copyfile(assistant_icon, target_media / assistant_icon.name)
mixer_manifest_path = source_media / "console-capture-provenance.json"
if not mixer_manifest_path.is_file():
    raise SystemExit("Missing owner Windows console screenshot manifest")
mixer_manifest = json.loads(mixer_manifest_path.read_text(encoding="utf-8"))
if (mixer_manifest.get("schemaVersion") != 1 or
        mixer_manifest.get("captureMode") != "owner-provided-windows-console" or
        len(mixer_manifest.get("images", [])) != 2):
    raise SystemExit("Unrecognized native mixer screenshot provenance")
mixer_images = {x.get("file"): x for x in mixer_manifest["images"]}
if set(mixer_images) != {"console-overview.jpg", "console-routing.jpg"}:
    raise SystemExit("Console screenshot manifest file set mismatch")
for filename, item in mixer_images.items():
    original = source_media / filename
    if (item.get("sha256") != sha256(original.read_bytes()).hexdigest() or
            item.get("sizeBytes") != original.stat().st_size or
            not item.get("ownerProvidedNativeWindowsCapture") or
            item.get("audioHardwareVerifiedByScreenshot") is not False):
        raise SystemExit("Owner console screenshot provenance mismatch: " + filename)
# Select responsive JPEGs from the same trusted owner Windows screenshot,
# never browser re-creations. The manifest fails closed on unknown variants.
variants = mixer_manifest.get("responsiveVariants")
expected_variants = {
    "console-overview-960.jpg": ("console-overview.jpg", 960, 516),
    "console-overview-1440.jpg": ("console-overview.jpg", 1440, 774),
    "console-routing-640.jpg": ("console-routing.jpg", 640, 208),
}
if not isinstance(variants, list) or len(variants) != len(expected_variants):
    raise SystemExit("Responsive console manifest must list three derived sizes")
by_file = {r.get("file"): r for r in variants if isinstance(r, dict)}
if len(by_file) != len(expected_variants) or set(by_file) != set(expected_variants):
    raise SystemExit("Responsive console variant file set drift")
for name, (source_name, width, height) in expected_variants.items():
    record = by_file[name]
    original = source_media / name
    if (record.get("source") != source_name or
            (record.get("width"), record.get("height")) != (width, height) or
            not original.is_file() or original.stat().st_size < 15000 or
            original.read_bytes()[:3] != b"\xff\xd8\xff" or
            record.get("sizeBytes") != original.stat().st_size or
            record.get("sha256") != sha256(original.read_bytes()).hexdigest()):
        raise SystemExit("Responsive image integrity/geometry mismatch: " + name)
    shutil.copyfile(original, target_media / name)
shutil.copyfile(mixer_manifest_path, target_media / mixer_manifest_path.name)
mixer = ("console-overview.jpg","console-routing.jpg","console-faders.jpg")
editors = ("fx-editor-8d-sonku.jpg","fx-editor-vocal-delay.jpg",
           "fx-editor-harmonice.jpg","fx-editor-channel-eq.jpg",
           "fx-editor-compressor.jpg","fx-editor-graphic-eq31.jpg")
provenance_path = source_media / "fx-gallery-provenance.json"
if not provenance_path.is_file():
    raise SystemExit("Missing FX editor screenshot provenance manifest")
provenance = json.loads(provenance_path.read_text(encoding="utf-8"))
if (provenance.get("schemaVersion") != 1 or provenance.get("captureMode") !=
        "approved-native-webview-editor-chromium-offline-fixture"):
    raise SystemExit("Unrecognized FX editor screenshot source")
if (not isinstance(provenance.get("sourceCommit"), str) or
        len(provenance["sourceCommit"]) != 40):
    raise SystemExit("FX capture is missing its exact source commit")
listed = {image.get("file"):image for image in provenance.get("images",[])
          if isinstance(image,dict)}
if len(listed) != len(editors) or set(listed) != set(editors):
    raise SystemExit("FX gallery manifest does not match six approved editors")
for name in (*mixer,*editors):
    source = source_media / name
    if (not source.is_file() or source.stat().st_size < 12000 or
            source.read_bytes()[:3] != b"\xff\xd8\xff"):
        raise SystemExit("Missing/invalid original GUI screenshot: " + name)
    if name in listed:
        record = listed[name]
        if (record.get("actualWindowsScreenshot") is not False or
                record.get("audioOrHardwareVerifiedByImage") is not False):
            raise SystemExit("FX screenshot may not claim hardware test evidence")
        if (record.get("sizeBytes") != source.stat().st_size or
                record.get("sha256") != sha256(source.read_bytes()).hexdigest()):
            raise SystemExit("FX editor screenshot checksum/size mismatch: " + name)
    shutil.copyfile(source,target_media/name)
shutil.copyfile(provenance_path,target_media / provenance_path.name)
# Separate provenance: six Chromium WebView resources above are NOT Windows
# screenshots. The seven media files below are owner-supplied genuine Windows
# native JUCE windows, but they do NOT prove a qualified release/DSP signal.
native_files = (
    "fx-editor-immersib-front-row-power.jpg",
    "fx-editor-immersib-symphonic-palace.jpg",
    "fx-editor-immersib-velvet-cinema.jpg",
    "fx-editor-immersib-arena-thunder.jpg",
    "fx-editor-immersib-royal-concert-hall.jpg",
    "fx-editor-immersib-concert-front-row-xl.jpg",
    "fx-editor-guitar-rig-clean-studio.jpg",
)
native_manifest_file = "native-fx-capture-provenance.json"
native_manifest_path = source_media / native_manifest_file
if not native_manifest_path.is_file():
    raise SystemExit("Missing native Windows screenshot provenance manifest")
native_manifest = json.loads(native_manifest_path.read_text(encoding="utf-8"))
if (native_manifest.get("schemaVersion") != 1 or
        native_manifest.get("captureMode") != "owner-provided-windows-native-juce-screenshots" or
        native_manifest.get("verifiedReleaseTag") is not None or
        native_manifest.get("verifiedWindowsBinarySha") is not None):
    raise SystemExit("Unrecognized or overclaimed native screenshot provenance")
records = native_manifest.get("images")
if not isinstance(records, list) or len(records) != len(native_files):
    raise SystemExit("Native screenshot manifest must contain exactly seven captures")
native_by_name = {r.get("file"):r for r in records if isinstance(r, dict)}
if len(native_by_name) != len(native_files) or set(native_by_name) != set(native_files):
    raise SystemExit("Native Windows screenshot filename list mismatch")
for name in native_files:
    original = source_media / name
    rec = native_by_name[name]
    expected_size = (1062, 672) if "guitar" in name else (937, 610)
    if (rec.get("width"), rec.get("height")) != expected_size:
        raise SystemExit("Native screenshot dimension claim mismatch: " + name)
    if (rec.get("actualWindowsScreenshot") is not True or
            rec.get("releasedInstallerVersionVerified") is not False or
            rec.get("audioOrHardwareVerifiedByImage") is not False):
        raise SystemExit("Native screenshot must not claim verified release or DSP FAT")
    if "guitar" in name and "DSP OFFLINE" not in rec.get("capturedUiState", ""):
        raise SystemExit("Guitar screenshot must report the visible DSP OFFLINE status")
    source_digest = rec.get("originalSha256")
    if (not isinstance(source_digest, str) or len(source_digest) != 64 or
            any(c not in "0123456789abcdef" for c in source_digest)):
        raise SystemExit("Missing original Windows PNG checksum: " + name)
    if (not original.is_file() or original.stat().st_size < 50000 or
            original.read_bytes()[:3] != b"\xff\xd8\xff"):
        raise SystemExit("Missing/invalid native screenshot JPEG: " + name)
    if (rec.get("sizeBytes") != original.stat().st_size or
            rec.get("sha256") != sha256(original.read_bytes()).hexdigest()):
        raise SystemExit("Native screenshot checksum/size mismatch: " + name)
    shutil.copyfile(original, target_media / name)
shutil.copyfile(native_manifest_path, target_media / native_manifest_file)
print("ARSONMIX_LANDING_ASSETS_STAGED",
      sum(p.stat().st_size for p in target_media.iterdir()))

# Pinned upstream FactoryFX documentation capture; not installed host/PCM evidence.
factory_capture = source_media / "factory-arsoncomp-full.png"
factory_bytes = factory_capture.read_bytes()
if (sha1(b"blob "+str(len(factory_bytes)).encode()+b"\0"+factory_bytes).hexdigest() != "600cb9b91ee9761d704904fe7aeb465fcb5769d9" or
        factory_bytes[:8] != b"\x89PNG\r\n\x1a\n"):
    raise SystemExit("ArSonComp upstream documentation capture provenance mismatch")
shutil.copyfile(factory_capture, target_media / factory_capture.name)

# Upstream documented v1.0.1 GUI, not an installed ArSonMix capture.
verb_capture = source_media / "factory-arsonverb-v1.0.1.png"
verb_bytes = verb_capture.read_bytes()
if sha1(b"blob "+str(len(verb_bytes)).encode()+b"\0"+verb_bytes).hexdigest() != "34469e93150cc29affd4648f0e8668c55c753cdb":
    raise SystemExit("ArSonVerb documentation capture provenance mismatch")
shutil.copyfile(verb_capture,target_media/verb_capture.name)

# Verified public product pixels imported from exact-checkout Chromium QA.
academy_capture_manifest = source_media / "academy-editor-provenance.json"
for rec in json.loads(academy_capture_manifest.read_text("utf-8"))["images"]:
    name = rec["file"]
    if not re.fullmatch(r"academy-editor-[a-z0-9-]+\.jpg", name):
        raise SystemExit("Invalid Academy editor filename")
    data = (source_media/name).read_bytes()
    if len(data) != rec["bytes"] or sha256(data).hexdigest() != rec["sha256"] or data[:3] != b"\xff\xd8\xff":
        raise SystemExit("Academy editor capture checksum mismatch: "+name)
    shutil.copyfile(source_media/name,target_media/name)
shutil.copyfile(academy_capture_manifest,target_media/academy_capture_manifest.name)

# ArSonLink design-review images, explicitly not runtime or release evidence.
arsonlink_manifest = source_media / "arsonlink-design-provenance.json"
arsonlink = json.loads(arsonlink_manifest.read_text("utf-8"))
expected_arsonlink = {
    "arsonlink-consent.webp": ("1290:124", 472, 398),
    "arsonlink-invite.webp": ("1290:108", 472, 398),
    "arsonlink-mixer.webp": ("1296:222", 1254, 950),
    "arsonlink-session-status.webp": ("1296:1377", 1100, 95),
}
if (arsonlink.get("schemaVersion") != 1 or arsonlink.get("captureMode") != "approved-figma-design-preview"
        or arsonlink.get("designOnly") is not True or arsonlink.get("releasedFeature") is not False
        or arsonlink.get("actualWindowsScreenshot") is not False
        or arsonlink.get("audioOrHardwareVerifiedByImage") is not False):
    raise SystemExit("ArSonLink concept media must not claim a released feature")
arsonlink_rows = arsonlink["images"]
arsonlink_by_name = {r["file"]: r for r in arsonlink_rows}
if len(arsonlink_rows) != len(expected_arsonlink) or set(arsonlink_by_name) != set(expected_arsonlink):
    raise SystemExit("ArSonLink design media file set mismatch")
size_total = 0
for name, (node_id, width, height) in expected_arsonlink.items():
    rec = arsonlink_by_name[name]
    data = (source_media / name).read_bytes()
    if (rec["nodeId"], rec["width"], rec["height"]) != (node_id, width, height) or (
            data[:4] != b"RIFF" or data[8:12] != b"WEBP" or len(data) != rec["sizeBytes"]
            or sha256(data).hexdigest() != rec["sha256"]):
        raise SystemExit("ArSonLink design image provenance mismatch: " + name)
    size_total += len(data)
    shutil.copyfile(source_media / name, target_media / name)
if size_total > 200_000:
    raise SystemExit("ArSonLink documentation images exceed 200 KB budget")
shutil.copyfile(arsonlink_manifest, target_media / arsonlink_manifest.name)
