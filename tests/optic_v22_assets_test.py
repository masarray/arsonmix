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
print("OPTIC approved Figma SVG and lossless layer cache identity PASS")
