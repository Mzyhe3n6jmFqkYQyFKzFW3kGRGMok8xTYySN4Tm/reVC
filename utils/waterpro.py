#!/usr/bin/env python3
"""Convert waterpro.dat into the water mask the engine reads.

Water is one world-space raster of land, and everything outside it is open sea.
This tool makes that raster from the classic waterpro.dat page, stamped once per
map copy, and writes it as a picture:

    python waterpro.py                          # just the one map
    python waterpro.py --offset 0 0 --offset 8000 8000   # plus a copy

    data/watermask.toml                placement and levels
    data/waters/defaultmask.png        the picture, black land / white sea

The engine compiles the picture into data/waters/defaultmask.bin on the next
level load and recompiles it whenever the picture is newer, so the .bin is not
written here. Offsets must be multiples of the 32 unit cell; the map builder
already works in those units (see iploffset.py).

waterpro.dat itself is only an input now: the engine does not read it, and the
converted files are required for water to exist at all.
"""

import argparse
import os
import struct

# The classic page's frame: cell 0 of the water grid starts here.
PAGE_ORIGIN_X = -2448.0
PAGE_ORIGIN_Y = -2048.0
CELL = 32
PAGE = 128

WATERPRO_SIZE = 4 + 48 * 4 + 48 * 16 + 64 * 64 + 128 * 128


def read_waterpro(path):
    with open(path, 'rb') as f:
        data = f.read()

    if len(data) != WATERPRO_SIZE:
        raise SystemExit('%s is %d bytes, expected waterpro.dat (%d)'
                         % (path, len(data), WATERPRO_SIZE))

    count = struct.unpack_from('<i', data, 0)[0]
    levels = list(struct.unpack_from('<48f', data, 4))[:count]
    page = data[4 + 48 * 4 + 48 * 16 + 64 * 64:]
    return levels, page


def stamp(mask, width, height, page, cell_x, cell_y):
    for x in range(PAGE):
        row = x * PAGE
        mx = cell_x + x
        if mx < 0 or mx >= width:
            continue
        for y in range(PAGE):
            my = cell_y + y
            if 0 <= my < height:
                mask[mx * height + my] = page[row + y]


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--waterpro', default=os.path.join('data', 'waterpro.dat'))
    ap.add_argument('--offset', nargs=2, type=float, action='append',
                    metavar=('DX', 'DY'), default=[],
                    help='world offset of a copy; repeatable')
    ap.add_argument('--out', default='data', help='the game data directory')
    ap.add_argument('--levels', help='level table from this file instead '
                                     '(defaults to --waterpro)')
    args = ap.parse_args()

    levels, page = read_waterpro(args.levels or args.waterpro)

    offsets = args.offset or [(0.0, 0.0)]
    cells = []
    for dx, dy in offsets:
        cx = dx / CELL
        cy = dy / CELL
        if cx != int(cx) or cy != int(cy):
            raise SystemExit('offset %g %g is not a multiple of the %d unit cell'
                             % (dx, dy, CELL))
        cells.append((int(cx), int(cy)))

    min_x = min(c[0] for c in cells)
    min_y = min(c[1] for c in cells)
    max_x = max(c[0] + PAGE for c in cells)
    max_y = max(c[1] + PAGE for c in cells)

    width = max_x - min_x
    height = max_y - min_y

    # sea everywhere, then each copy's page (land included) on top
    mask = bytearray(width * height)
    for cx, cy in cells:
        stamp(mask, width, height, page, cx - min_x, cy - min_y)

    origin_x = PAGE_ORIGIN_X + min_x * CELL
    origin_y = PAGE_ORIGIN_Y + min_y * CELL

    waters = os.path.join(args.out, 'waters')
    os.makedirs(waters, exist_ok=True)

    dat = os.path.join(args.out, 'watermask.toml')
    with open(dat, 'w', newline='\n') as f:
        f.write('# Written by utils/waterpro.py. The cells are in waters/defaultmask.png.\n')
        f.write('origin = [%.0f, %.0f]\n' % (origin_x, origin_y))
        f.write('size = [%d, %d]\n' % (width, height))
        f.write('levels = [%s]\n' % ', '.join('%g' % z for z in levels))

    from PIL import Image

    img = Image.new('RGB', (width, height))
    pixels = img.load()
    for x in range(width):
        for y in range(height):
            value = mask[x * height + y]
            if value >= 0x80:
                pixels[x, y] = (0, 0, 0)
            elif value == 0:
                pixels[x, y] = (255, 255, 255)
            else:
                pixels[x, y] = (255, max(0, 255 - 32 * value), 0)

    png = os.path.join(waters, 'defaultmask.png')
    img.save(png)

    land = sum(1 for v in mask if v >= 0x80)	# NO_WATER is -128
    print('%s: %dx%d cells at (%.0f,%.0f), %d levels, %d land cells'
          % (png, width, height, origin_x, origin_y, len(levels), land))


if __name__ == '__main__':
    main()
