# SPDX-License-Identifier: AGPL-3.0-only
import hashlib, json, pathlib, struct
import xml.etree.ElementTree as ET
D = pathlib.Path(__file__).resolve().parents[1] / "assets/fx/optic-v22"
M = json.loads((D / "manifest.json").read_text())
assert M["frame"] == {"id": "3:210", "width": 900, "height": 590}
def blob(b):
    return hashlib.sha1(b"blob " + str(len(b)).encode() + b"\0" + b).hexdigest()
for a in M["assets"]:
    svg = (D / "source" / (a["name"] + ".svg")).read_bytes()
    assert blob(svg) == a["svgBlob"], a["name"]
    root = ET.fromstring(svg)
    assert root.tag.endswith("svg"), a["name"]
    assert int(float(root.attrib["width"])) == a["width"], a["name"]
    assert int(float(root.attrib["height"])) == a["height"], a["name"]
    if a["pngBlob"]:
        png = (D / (a["name"] + ".png")).read_bytes()
        assert png[:8] == b"\x89PNG\r\n\x1a\n" and len(png) == a["bytes"], a["name"]
        assert blob(png) == a["pngBlob"], a["name"]
        assert struct.unpack(">II", png[16:24]) == (a["width"], a["height"]), a["name"]
# V2.4 replaces only the chrome composition, not the original asset inventory.
chrome = M["precisionChrome"]
svg = (D / "source" / chrome["file"]).read_bytes()
assert blob(svg) == chrome["svgBlob"]
chassis = ET.fromstring(svg)
assert (chassis.attrib["width"], chassis.attrib["height"]) == ("900", "590")
assert not any(n.tag.endswith("filter") for n in chassis.iter()), "No external blur"
assert b'M900 0H0V590H900V0Z' in svg, "Full-bleed base"
root = D.parents[2]
editor = (root / "engine/builtin_fx/optic/OpticV22Editor.h").read_text()
assert "close_.setBounds(closeBounds)" in editor
assert "captionGap=6" in editor
assert "captionGap-power_.extent" in editor
art = (root / "engine/builtin_fx/optic/OpticV22Art.h").read_text()
assert "put(g,power_key," not in art, "Shared Power owns its complete face"
assert "litLenses[i]=images[lens].createCopy()" in art
assert "if(on&&a.litLenses[i].isValid())" in art
assert 'close_.setComponentID("optic.close")' in editor
assert "put(g,shell,3,3)" not in (root / "engine/builtin_fx/optic/OpticV22Art.h").read_text()
registry = (root / "src/NativeBuiltInFx.h").read_text()
processor = (root / "engine/builtin_fx/OpticProcessor.h").read_text()
assert 'OpticProcessor::catalogIdentity,"Voice Changer","Utility",true' in registry
assert 'catalogIdentity="armix.builtin.optic.v1"' in processor
assert 'return "Voice Changer";' in processor
assert "OPTIC Voice Changer" not in registry + processor
popup = (root / "engine/builtin_fx/optic/OpticV22ModulePopup.h").read_text()
assert 'list_{"Voice Changer module library",nullptr}' in popup
assert '"OPTIC module library"' not in popup
print("Voice Changer catalog naming, stable identity and Figma assets PASS")
