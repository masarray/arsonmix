#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Regenerate the native instrument atlas. Maintainer-only; never run by CMake.

Requires Cairo, librsvg and Pillow. The checked-in PNG uses the same 24px
instrument paths, stroke, cap and join as the native vector fallback.
"""
import argparse
import ctypes as c
import ctypes.util
import io
from pathlib import Path
import re
import sys

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
CELL, COLS, ROWS, SS = 48, 7, 3, 4
CATALOG = re.compile(r'InstrumentIcon\{"inst:[^"]+","[^"]+","([^"]+)"\}')


def render_svg(svg, width, height):
    cairo = c.CDLL(ctypes.util.find_library("cairo"))
    rsvg = c.CDLL(ctypes.util.find_library("rsvg-2"))
    gobj = c.CDLL(ctypes.util.find_library("gobject-2.0"))
    ptr, int_ = c.c_void_p, c.c_int

    class Rect(c.Structure):
        _fields_ = [(k, c.c_double) for k in ("x", "y", "width", "height")]

    def sig(lib, name, restype, *argtypes):
        fun = getattr(lib, name)
        fun.restype, fun.argtypes = restype, argtypes
        return fun

    image = sig(cairo, "cairo_image_surface_create", ptr, int_, int_, int_)(0, width, height)
    ctx = sig(cairo, "cairo_create", ptr, ptr)(image)
    handle = sig(rsvg, "rsvg_handle_new_from_data", ptr, c.c_char_p, c.c_size_t, ptr)(svg, len(svg), None)
    try:
        rect = Rect(0, 0, width, height)
        render = sig(rsvg, "rsvg_handle_render_document", int_, ptr, ptr, c.POINTER(Rect), ptr)
        if not handle or not render(handle, ctx, c.byref(rect), None):
            raise ValueError("Unable to rasterize instrument atlas")
        sig(cairo, "cairo_surface_flush", None, ptr)(image)
        stride = sig(cairo, "cairo_image_surface_get_stride", int_, ptr)(image)
        addr = sig(cairo, "cairo_image_surface_get_data", ptr, ptr)(image)
        raw = c.string_at(addr, stride * height)
        # Cairo ARGB32 is premultiplied and native-endian; only alpha is used.
        channel = 3 if sys.byteorder == "little" else 0
        alpha = b"".join(raw[y * stride + channel:y * stride + width * 4:4] for y in range(height))
        return Image.frombytes("L", (width, height), alpha)
    finally:
        if handle:
            sig(gobj, "g_object_unref", None, ptr)(handle)
        sig(cairo, "cairo_destroy", None, ptr)(ctx)
        sig(cairo, "cairo_surface_destroy", None, ptr)(image)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT / "src/ChannelInstrumentIcons.h")
    parser.add_argument("--out", type=Path, default=ROOT / "design-references/native-svg-mixer/instrument_icons.png")
    args = parser.parse_args()
    paths = CATALOG.findall(args.source.read_text(encoding="utf-8"))
    if not COLS * (ROWS - 1) < len(paths) <= COLS * ROWS:
        raise ValueError("Expected three rows of instrument paths")
    w, h = COLS * CELL * SS, ROWS * CELL * SS
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}">']
    for i, path in enumerate(paths):
        cell = CELL * SS
        svg.append(f'<svg x="{i % COLS * cell}" y="{i // COLS * cell}" width="{cell}" height="{cell}" viewBox="0 0 24 24">'
                   f'<path d="{path}" fill="none" stroke="white" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round"/></svg>')
    svg.append("</svg>")
    alpha = render_svg("".join(svg).encode(), w, h)
    # Downsample each cell separately; filtering must not leak between cells.
    atlas = Image.new("RGBA", (COLS * CELL, ROWS * CELL))
    resampling = getattr(Image, "Resampling", Image)
    for i in range(len(paths)):
        x, y = i % COLS * CELL, i // COLS * CELL
        mask = alpha.crop((x * SS, y * SS, (x + CELL) * SS, (y + CELL) * SS)).resize((CELL, CELL), resampling.LANCZOS)
        if mask.getextrema() != (0, 255):
            raise ValueError(f"Empty or solid instrument glyph at slot {i}")
        glyph = Image.new("RGBA", (CELL, CELL), "white")
        glyph.putalpha(mask)
        atlas.paste(glyph, (x, y))
    encoded = io.BytesIO()
    atlas.save(encoded, format="PNG", compress_level=9)
    if str(args.out) == "-":
        sys.stdout.buffer.write(encoded.getvalue())
    else:
        args.out.write_bytes(encoded.getvalue())


if __name__ == "__main__":
    main()
