#!/usr/bin/env python3
"""Convert waterpro.dat into the water mask the engine reads.

Water is one world-space raster of land, and everything outside it is open sea.
This tool turns the classic waterpro.dat page into the picture the engine uses,
and writes the placement file that says where that picture sits:

    python waterpro.py                          # just the one map
    python waterpro.py --offset 0 0 --offset 8000 8000   # plus a copy

    data/watermask.toml                one [[mask]] per placement
    data/waters/defaultmask.png        the picture, black land / white sea

The same picture is reused for every offset, so copies of the map do not make
bigger pictures. The engine compiles each picture into a .bin next to it and
rebuilds that when the picture is newer. Offsets must be multiples of the 32
unit cell; the map builder already works in those units (see iploffset.py).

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

IMAGE = 'waters/defaultmask.png'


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
    placements = []
    for dx, dy in offsets:
        if dx % CELL or dy % CELL:
            raise SystemExit('offset %g %g is not a multiple of the %d unit cell'
                             % (dx, dy, CELL))
        placements.append((PAGE_ORIGIN_X + dx, PAGE_ORIGIN_Y + dy))

    waters = os.path.join(args.out, 'waters')
    os.makedirs(waters, exist_ok=True)

    from PIL import Image

    img = Image.new('RGB', (PAGE, PAGE))
    pixels = img.load()
    for x in range(PAGE):
        for y in range(PAGE):
            value = page[x * PAGE + y]
            if value >= 0x80:
                pixels[x, y] = (0, 0, 0)
            elif value == 0:
                pixels[x, y] = (255, 255, 255)
            else:
                pixels[x, y] = (255, max(0, 255 - 32 * value), 0)

    png = os.path.join(waters, 'defaultmask.png')
    img.save(png)

    with open(os.path.join(args.out, 'watermask.toml'), 'w', newline='\n') as f:
        f.write('# Written by utils/waterpro.py. The picture can be edited;\n')
        f.write('# its cells are rebuilt when it is newer than the .bin.\n')
        f.write('levels = [%s]\n' % ', '.join('%g' % z for z in levels))
        for ox, oy in placements:
            f.write('\n[[mask]]\n')
            f.write('image = "%s"\n' % IMAGE)
            f.write('origin = [%.0f, %.0f]\n' % (ox, oy))

    print('%s: %d placements, %d levels' % (png, len(placements), len(levels)))


if __name__ == '__main__':
    main()
