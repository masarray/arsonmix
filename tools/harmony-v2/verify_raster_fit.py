"""Offline qualification of Harmony precision raster candidate (1040 x 612)."""
from pathlib import Path
import argparse
import hashlib
import json
from PIL import Image, ImageChops, ImageOps

SIZE = (1040, 612)
PLACEMENTS = {"left": (3, 62, 270, 351), "right": (767, 62, 270, 351),
              "top": (5, 2, 1030, 57), "bottom": (5, 400, 1030, 174), "footer": (5,577,1030,30)}
MOUNTS = {"top": (5, 3, 1030, 55), "bottom": (5, 418, 1030, 156)}
REGIONS = {
    "left": {"knob": (25,107,197,279), "lcd": (47,291,175,339), "label": (47,347,175,371)},
    "right": {"knob": (843,107,1015,279), "lcd": (865,291,993,339), "label": (865,347,993,371)},
    "top": {"brand": (24,10,214,46), "preset": (224,15,409,40), "compare": (424,15,490,40),
            "mode": (500,15,662,40), "key": (716,15,771,40), "scale": (847,15,1012,40),
            "key_caption": (676,15,712,40), "scale_caption": (790,15,843,40)},
    "bottom": {"drive": (71,436,139,504), "widener": (260,436,328,504),
               "mix": (718,436,786,504), "output": (897,436,965,504),
               "drive_lcd": (62,507,148,538), "widener_lcd": (251,507,337,538),
               "mix_lcd": (709,507,795,538), "output_lcd": (888,507,974,538),
               "drive_label": (40,543,170,562), "output_label": (866,543,996,562),
               "widener_label": (229,543,359,562), "mix_label": (687,543,817,562),
               "filter": (416,440,636,545)},
    "footer": {"bypass": (20,582,98,601), "output_meter": (764,579,1031,601)},
}


def load(path, size):
    with Image.open(path) as im:
        if im.format != "PNG" or im.size != size:
            raise ValueError(f"{path}: expected PNG {size}")
        # Lossless optimizers may store opaque RGB or indexed PNGs. Compare
        # decoded RGBA pixels, not the source PNG storage representation.
        return im.convert("RGBA")


def mask(image, placement):
    x, y, w, h = placement
    canvas = Image.new("L", SIZE)
    canvas.paste(image.getchannel("A"), (x, y))
    return canvas


def verify(directory):
    assets = {k: load(directory / f"{k}.png", v[2:]) for k, v in PLACEMENTS.items()}
    if assets["left"].tobytes() != ImageOps.mirror(assets["right"]).tobytes():
        raise ValueError("Side panels are not exact mirrored pixels")
    side_mask = ImageChops.lighter(mask(assets['left'], PLACEMENTS['left']), mask(assets['right'], PLACEMENTS['right']))
    for name, bounds in {'wave': (235,111,805,321), 'voices': (235,340,805,397)}.items():
        if sum(side_mask.crop(bounds).histogram()[129:]):
            raise ValueError(f"Side panel intrudes on {name}")
    chassis = load(directory / "chassis.png", SIZE)
    if chassis.getchannel("A").getextrema() != (255, 255):
        raise ValueError("Composite chassis must be opaque")
    result = {}
    for part, regions in REGIONS.items():
        support = mask(assets[part], PLACEMENTS[part])
        if part in MOUNTS:
            mount = load(directory / f"{part}-mount.png", MOUNTS[part][2:])
            support = ImageChops.lighter(support, mask(mount, MOUNTS[part]))
        for name, bounds in regions.items():
            histogram = support.crop(bounds).histogram()
            if sum(histogram[:129]):
                raise ValueError(f"Uncovered control pixels: {part}/{name}")
            result[f"{part}/{name}"] = 100
    return {"regions_passed": len(result), "mirror_exact": True, "coverage": result,
            "chassis_sha256": hashlib.sha256((directory / "chassis.png").read_bytes()).hexdigest()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(args.directory), indent=2))
