#!/usr/bin/env python3
"""The albedo a material table is tested with, and how to make it.

An `albedo` entry replaces a texture's own pixels at draw time, and the point of
a test is that nobody can mistake the result for the original art, so this
writes a pattern with nothing in common with a Vice City surface: a two-colour
checker with a bold border, which at any distance reads as "this is not the
pavement".

    python tools/make_test_albedo.py --out materials/textures/test_checker.png

`--alpha` cuts a hole in the middle and writes it with an alpha channel, for
checking what a transparent PNG does and does not do (see materials/README.md).
`--alpha-clear` makes the whole image transparent while keeping the checker in
the colour channels, which is the decisive test: a surface that shows through is
one the engine is blending, a surface that still shows the checker is not.

The output is deterministic, so regenerating it changes nothing: no timestamps,
no randomness.
"""
import argparse

import numpy as np
from PIL import Image

# Deliberately ugly: nothing the game ships is magenta and yellow.
COLOR_A = (255, 0, 200)
COLOR_B = (255, 220, 0)
BORDER = (0, 90, 255)


def make(size=512, cells=8, border=16, alpha=None):
    """A checker with a solid border; alpha is None, "hole" or "clear"."""
    yy, xx = np.mgrid[0:size, 0:size]
    checker = ((xx // (size // cells)) + (yy // (size // cells))) % 2
    rgb = np.where(checker[..., None] == 0, np.array(COLOR_A), np.array(COLOR_B))
    rgb = rgb.astype(np.uint8)

    edge = (xx < border) | (yy < border) | (xx >= size - border) | (yy >= size - border)
    rgb[edge] = np.array(BORDER, dtype=np.uint8)

    if alpha is None:
        return Image.fromarray(rgb, "RGB")

    a = np.full((size, size), 255, dtype=np.uint8)
    if alpha == "clear":
        a[:] = 0
    else:
        hole = (abs(xx - size // 2) < size // 8) & (abs(yy - size // 2) < size // 8)
        a[hole] = 0
    return Image.fromarray(np.dstack([rgb, a]), "RGBA")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default="materials/textures/test_checker.png")
    ap.add_argument("--size", type=int, default=512)
    ap.add_argument("--cells", type=int, default=8,
                    help="checkers per side (default 8)")
    ap.add_argument("--border", type=int, default=16,
                    help="border width in pixels (default 16)")
    ap.add_argument("--alpha", action="store_true",
                    help="cut a transparent hole and write RGBA")
    ap.add_argument("--alpha-clear", action="store_true",
                    help="write RGBA with every pixel fully transparent")
    args = ap.parse_args()

    alpha = None
    if args.alpha_clear:
        alpha = "clear"
    elif args.alpha:
        alpha = "hole"
    image = make(args.size, args.cells, args.border, alpha)
    image.save(args.out)
    print("wrote %s (%dx%d, %s)" % (args.out, image.width, image.height,
                                    image.mode))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
