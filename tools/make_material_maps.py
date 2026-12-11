#!/usr/bin/env python3
"""Turns one PBR set into the map files the material tables name.

A free PBR material ships its channels as separate files - colour, normal,
roughness, metalness, ambient occlusion, often displacement - and the material
table wants one path per channel, relative to `materials/` and usually in its
own subdirectory:

    [pavement]
    albedo    = "textures/paving_d.png"
    normal    = "normals/paving_n.png"
    roughness = "rough/paving_r.png"
    metalness = "metal/paving_m.png"
    ao        = "ao/paving_ao.png"
    height    = "height/paving_h.png"

This tool takes a directory of that set and writes those six files, so the
paths in a table are made by a command instead of by hand:

    python tools/make_material_maps.py --src downloads/metal_plate --out materials \\
        --prefix paving --size 512 --key pavement

The channel of each source file is decided by its name: `diff`/`color`/`albedo`
is the colour, `nor_gl`/`normal` the normal, `rough` the roughness, `metal` the
metalness, `ao`/`ambientocclusion` the occlusion, `disp`/`height`/`bump` the
height. Naming a file explicitly with `--albedo`, `--normal`, ... overrides the
guess, for a set whose files are named something else.

Conventions:

  * Colour is written as it is: it is authored in display space and the shader
    linearises it.
  * A normal map from an OpenGL set (`nor_gl`) is flipped to the DirectX
    convention, which is the one Coral's derivative tangent frame matches; a
    `nor_dx` file is passed through. See `tools/make_test_normals.py` for why.
  * Roughness, metalness, occlusion and height are single channels. They are
    written as RGB with the same value in all three, because the loader reads
    one channel and a PNG decoder should not have to guess a layout.
  * Nothing is packed here. Roughness, metalness, occlusion and height are
    packed into one RGBA texture at load, which is why they stay separate files
    on disk.

With `--key` it also prints the table to paste into `materials/<txd>.toml`.
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

# channel: (subdirectory, file suffix, is it a colour image, flip green)
CHANNELS = {
    "albedo": ("textures", "d", True, False),
    "normal": ("normals", "n", True, None),  # None: decided by the source
    "roughness": ("rough", "r", False, False),
    "metalness": ("metal", "m", False, False),
    "ao": ("ao", "ao", False, False),
    "height": ("height", "h", False, False),
}

# How the tail of a file name says what it is, after the set's own name and the
# resolution are removed: `metal_plate_nor_gl_1k.jpg` is `nor_gl`, not "metal".
# Two-word tails are tried first so a convention suffix is not read as the map.
TAILS = {
    "nor_gl": ("normal", "gl"),
    "nor_dx": ("normal", "dx"),
    "normal": ("normal", None),
    "diff": ("albedo", None),
    "albedo": ("albedo", None),
    "color": ("albedo", None),
    "colour": ("albedo", None),
    "basecolor": ("albedo", None),
    "rough": ("roughness", None),
    "roughness": ("roughness", None),
    "metal": ("metalness", None),
    "metalness": ("metalness", None),
    "ao": ("ao", None),
    "ambientocclusion": ("ao", None),
    "occlusion": ("ao", None),
    "disp": ("height", None),
    "displacement": ("height", None),
    "height": ("height", None),
    "bump": ("height", None),
}
RESOLUTION = ("1k", "2k", "4k", "8k", "16k", "512", "1024", "2048", "4096")


def classify(name):
    """The channel a file name says it holds, and its normal convention."""
    stem = os.path.splitext(name.lower())[0]
    tokens = [t for t in stem.split("_") if t]
    while tokens and (tokens[-1] in RESOLUTION or tokens[-1].isdigit()):
        tokens.pop()
    if not tokens:
        return None, None
    pair = "_".join(tokens[-2:])
    if pair in TAILS:
        return TAILS[pair]
    tail = tokens[-1]
    if tail in TAILS:
        return TAILS[tail]
    # `ambient_occlusion` survives as two tokens, `ambientocclusion` as one.
    if len(tokens) >= 2 and (tokens[-2] + tail) in TAILS:
        return TAILS[tokens[-2] + tail]
    return None, None


def scan(src, explicit):
    found = {}
    flip = None
    for name in sorted(os.listdir(src)):
        path = os.path.join(src, name)
        if not os.path.isfile(path):
            continue
        if not name.lower().endswith((".jpg", ".jpeg", ".png", ".tga", ".tif",
                                      ".tiff")):
            continue
        channel, convention = classify(name)
        if channel is None:
            print("  skip %-42s no channel in the name" % name)
            continue
        if channel in found:
            print("  skip %-42s it already has a %s" % (name, channel))
            continue
        found[channel] = path
        if convention is not None:
            flip = convention == "gl"
        print("  %-9s %-42s" % (channel, name))
    for channel, path in explicit.items():
        found[channel] = path
        if channel == "normal":
            flip = True  # a named map gets the common convention unless it says
        print("  %-9s %-42s (named)" % (channel, os.path.basename(path)))
    return found, flip


def load(path, size, colour):
    img = Image.open(path)
    img = img.convert("RGB" if colour else "L")
    if img.size != (size, size):
        img = img.resize((size, size), Image.LANCZOS)
    if colour:
        return np.asarray(img).astype(np.int16)
    value = np.asarray(img)
    return np.stack([value, value, value], axis=-1).astype(np.int16)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--src", required=True, help="the downloaded set's directory")
    ap.add_argument("--out", required=True, help="the materials/ directory")
    ap.add_argument("--prefix", default="material",
                    help="the file name every map is written under")
    ap.add_argument("--size", type=int, default=512)
    ap.add_argument("--key", help="print the table for this texture name")
    ap.add_argument("--txd", default="", help="the table's file name, for the dump")
    for channel in CHANNELS:
        ap.add_argument("--" + channel, help="use this file for " + channel)
    args = ap.parse_args()

    explicit = {c: getattr(args, c) for c in CHANNELS if getattr(args, c)}
    print("reading %s" % args.src)
    found, flip = scan(args.src, explicit)
    if found.get("normal") and flip is None:
        flip = True  # an unmarked normal map is assumed OpenGL, as most sets are
    if not found:
        sys.exit("no map in %s is named after a channel" % args.src)

    written = {}
    print("writing %s" % args.out)
    for channel, (sub, suffix, colour, flip_this) in CHANNELS.items():
        path = found.get(channel)
        if path is None:
            print("  %-9s -" % channel)
            continue
        pixels = load(path, args.size, colour)
        if channel == "normal" and flip:
            pixels[..., 1] = 255 - pixels[..., 1]
        rel = os.path.join(sub, "%s_%s.png" % (args.prefix, suffix))
        out = os.path.join(args.out, rel)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        Image.fromarray(pixels.astype(np.uint8), "RGB").save(out, optimize=True)
        written[channel] = rel.replace(os.sep, "/")
        band = np.asarray(Image.open(out).convert("L"))
        print("  %-9s %-34s mean %5.1f min %3d max %3d"
              % (channel, written[channel], band.mean(), band.min(), band.max()))

    if args.key:
        keys = [("%-9s" % c, written[c]) for c in CHANNELS if c in written]
        width = max(len(k) for k, _ in keys) + 2
        print("")
        if args.txd:
            print("# materials/%s.toml" % args.txd)
        print("[%s]" % args.key)
        for key, path in keys:
            print("%s = \"%s\"" % (key, path))


if __name__ == "__main__":
    main()
