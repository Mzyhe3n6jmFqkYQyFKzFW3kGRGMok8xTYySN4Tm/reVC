#!/usr/bin/env python3
"""The normal maps the material pipeline is tested with, and how to make them.

Two ways to get a normal map for a test:

  * convert a CC0 map that was downloaded from AmbientCG, so the picture is of
    real brick and real corrugated steel:

        python tools/make_test_normals.py --from-jpg Bricks075A_1K-JPG_NormalGL.jpg \\
               --out brick_n.png --size 512 --flip-green

  * generate one from scratch, with no network at all, so the pipeline can be
    proved anywhere:

        python tools/make_test_normals.py --out-dir build/materials

Conventions. A normal map stores a tangent-space normal as RGB = (x, y, z)*0.5
+ 0.5, with z towards the viewer. The green channel is the one that differs
between the two families in use: OpenGL maps (the "+GL" file AmbientCG ships)
put +Y up the image, DirectX maps put it down. `--flip-green` converts one to
the other. Which one Coral wants is decided by the tangent frame its shader
builds from the screen-space derivatives of the world position and of the uv;
the brick pattern makes the wrong choice obvious, because the bricks look
carved instead of raised.

The generated set:

  brick_n.png      running bond brickwork, bricks proud of the mortar, with the
                   per-brick shift and the grit a real wall has.
  metal_n.png      corrugated sheet: a sine across U with a seam and a little
                   denting, which reads as a ridge under a raking sun.

Both are 512x512, tileable, and generated from a height field so the normals are
consistent with the shape instead of being noise.
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image


def normal_from_height(height, strength=1.0):
    """A height field (float array) to a tangent space normal map (uint8 RGB).

    The gradient is central-differenced with wraparound, so the result tiles
    exactly like the height does. +X of the normal follows +U of the image
    (right), +Y follows +V *down the image* - the DirectX convention; flip the
    green channel for an OpenGL map.
    """
    dy, dx = np.gradient(height * strength)
    nx = -dx
    ny = dy
    nz = np.ones_like(height)
    length = np.sqrt(nx * nx + ny * ny + nz * nz)
    r = nx / length
    g = ny / length
    b = nz / length
    rgb = np.stack([r, g, b], axis=-1) * 0.5 + 0.5
    return (np.clip(rgb, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)


def brick_height(size, seed=7):
    rng = np.random.default_rng(seed)
    # Mortar joints run on a 64px pitch: 4 bricks across and 8 courses down,
    # with every other course shifted by half a brick.
    rows, cols = 8, 4
    brick_h = size // rows
    brick_w = size // cols
    mortar = max(2, size // 128)

    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    course = (y // brick_h).astype(int)
    shift = (course % 2) * (brick_w // 2)
    u = (x + shift) % brick_w
    v = y % brick_h

    # The face of a brick: flat, a little rounded at the edges.
    edge = np.minimum(np.minimum(u, brick_w - u), np.minimum(v, brick_h - v))
    face = np.clip(edge / mortar, 0.0, 1.0)
    face = face * face * (3.0 - 2.0 * face)

    # Every brick sits a little differently in its bed.
    brick_id = (course * 37 + ((x + shift) // brick_w).astype(int) * 11) % 97
    offset = (brick_id.astype(np.float32) / 97.0 - 0.5) * 0.22

    height = 0.55 + 0.45 * face + offset * face

    # Grit: fine noise that only survives on the brick faces.
    grit = rng.normal(0.0, 1.0, (size, size)).astype(np.float32)
    grit = np.clip(grit, -3.0, 3.0) / 3.0
    height += grit * 0.05 * face

    # Trowel marks in the mortar: a slow ridge along the joints.
    height += 0.03 * np.sin(x / 9.0 + y / 21.0) * (1.0 - face)
    return height


def corrugated_height(size, seed=11):
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    # 8 corrugations across, so the profile is visible from close and from far.
    period = size / 8.0
    profile = np.sin(2.0 * np.pi * x / period)
    height = 0.5 + 0.35 * profile

    # The lap seam where two sheets overlap, plus the bolts holding it down.
    seam = (x % size) < 3
    height -= np.where(seam, 0.35, 0.0)
    bolts = ((y - size * 0.5) ** 2 + ((x % period) - period * 0.5) ** 2) < 20
    height += np.where(bolts, 0.3, 0.0)

    # Dents and the general unevenness of thin sheet.
    dent = rng.normal(0.0, 1.0, (size, size)).astype(np.float32)
    dent = np.clip(dent, -2.5, 2.5) / 2.5
    height += dent * 0.06
    return height


def write(path, rgb):
    Image.fromarray(rgb, "RGB").save(path, optimize=True)
    print("  %-28s %s" % (os.path.basename(path), "%dx%d" % Image.open(path).size))


def convert(jpg, out, size, flip_green):
    img = Image.open(jpg).convert("RGB")
    if size and img.size != (size, size):
        img = img.resize((size, size), Image.LANCZOS)
    pixels = np.asarray(img).astype(np.int16)
    if flip_green:
        pixels[..., 1] = 255 - pixels[..., 1]
    write(out, pixels.astype(np.uint8))


def generate(outdir, size):
    os.makedirs(outdir, exist_ok=True)
    write(os.path.join(outdir, "brick_n.png"), normal_from_height(brick_height(size), 6.0))
    write(os.path.join(outdir, "metal_n.png"),
          normal_from_height(corrugated_height(size), 10.0))


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out-dir", default="build/materials",
                    help="where the generated pair is written")
    ap.add_argument("--size", type=int, default=512)
    ap.add_argument("--from-jpg", help="convert this map instead of generating")
    ap.add_argument("--out", help="the png to write when converting")
    ap.add_argument("--flip-green", action="store_true",
                    help="OpenGL to DirectX green, or back")
    args = ap.parse_args()

    if args.from_jpg:
        if not args.out:
            sys.exit("--from-jpg needs --out")
        convert(args.from_jpg, args.out, args.size, args.flip_green)
        return
    generate(args.out_dir, args.size)


if __name__ == "__main__":
    main()
