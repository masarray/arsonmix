#!/usr/bin/env python3
"""Rank screenshot differences by region, with no Windows build or auto-pass."""
import argparse
import hashlib
import json
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load_png(path, background):
    with Image.open(path) as source:
        if source.format != "PNG":
            raise ValueError(f"{path}: expected lossless PNG")
        rgba = source.convert("RGBA")
        return Image.alpha_composite(Image.new("RGBA", rgba.size, background), rgba).convert("RGB")


def difference(reference, actual, regions, tolerance):
    delta = ImageChops.difference(reference, actual)
    r, g, b = delta.split()
    max_delta = ImageChops.lighter(ImageChops.lighter(r, g), b)
    heat = Image.merge("RGB", (max_delta.point(lambda n: min(255, n * 4)),
                              max_delta.point(lambda n: min(255, n * 2)), max_delta))
    ranks = []
    for name, bounds in regions.items():
        if not isinstance(bounds, list) or len(bounds) != 4 or not all(type(i) is int for i in bounds):
            raise ValueError(f"{name}: expected [left, top, right, bottom] in physical pixels")
        l, t, r, b = bounds
        if not (0 <= l < r <= reference.width and 0 <= t < b <= reference.height):
            raise ValueError(f"{name}: bounds outside the agreed reference canvas")
        histogram = max_delta.crop(bounds).histogram()
        pixels = (r - l) * (b - t)
        ranks.append({"region": name, "bounds": bounds,
                      "changed_pct": round(100 * sum(histogram[tolerance + 1:]) / pixels, 2),
                      "mean_max_channel_delta": round(sum(i * n for i, n in enumerate(histogram)) / pixels, 2)})
    return heat, sorted(ranks, key=lambda r: (-r["mean_max_channel_delta"], r["region"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--webview", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--figma", type=Path, help="Optional export of the same frame at the same scale and origin")
    parser.add_argument("--regions", type=Path, required=True, help="JSON object mapping region names to pixel bounds")
    parser.add_argument("--fixture", required=True, help="Name tested session, viewport, scale, tab and device state")
    parser.add_argument("--webview-ref", required=True, help="Exact reference revision")
    parser.add_argument("--native-ref", required=True, help="Exact source revision used for the native render")
    parser.add_argument("--figma-ref", help="Figma file/node/revision for the optional export")
    parser.add_argument("--background", default="#171e22", help="Same backing color for all transparent captures")
    parser.add_argument("--tolerance", type=int, default=16, choices=range(256), metavar="0-255",
                        help="Reporting threshold, not acceptance")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if bool(args.figma) != bool(args.figma_ref):
        parser.error("--figma and --figma-ref must be specified together")
    regions = json.loads(args.regions.read_text(encoding="utf-8"))
    if not isinstance(regions, dict) or not regions:
        parser.error("--regions must describe at least one named region")
    specs = {"WebView": (args.webview, args.webview_ref), "JUCE": (args.native, args.native_ref)}
    if args.figma:
        specs["Figma"] = (args.figma, args.figma_ref)
    images = {name: load_png(path, args.background) for name, (path, _) in specs.items()}
    reference = images["WebView"]
    if any(image.size != reference.size for image in images.values()):
        parser.error("Canvas mismatch: recapture the same physical dimensions, origin and scale; never resize to fit.")
    report = {"status": "REVIEW_ONLY", "fixture": args.fixture, "canvas": reference.size,
              "threshold": args.tolerance,
              "regions_sha256": digest(args.regions),
              "sources": {name: {"revision": rev, "sha256": digest(path)}
                          for name, (path, rev) in specs.items()}, "comparisons": {}}
    args.out.mkdir(parents=True, exist_ok=True)
    for name in ("Figma", "JUCE"):
        if name not in images:
            continue
        heat, report["comparisons"][name] = difference(reference, images[name], regions, args.tolerance)
        board = Image.new("RGB", (reference.width * 3, reference.height + 26), args.background)
        labels = ImageDraw.Draw(board)
        for index, (label, frame) in enumerate(zip(("WebView", name, "Difference"), (reference, images[name], heat))):
            x = index * reference.width
            board.paste(frame, (x, 26))
            labels.text((x + 8, 7), label, fill="white")
        board.save(args.out / f"webview-vs-{name.lower()}.png")
    (args.out / "parity-report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    for row in report["comparisons"]["JUCE"]:
        print(f'{row["region"]}: {row["changed_pct"]:.2f}% above threshold; mean Δ {row["mean_max_channel_delta"]:.2f}')


if __name__ == "__main__":
    main()
