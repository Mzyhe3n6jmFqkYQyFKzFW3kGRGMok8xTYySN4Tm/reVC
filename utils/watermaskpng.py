#!/usr/bin/env python3
"""Turn a water mask into a PNG and back, so it can be painted.

watermask.bin is one byte per cell (NO_WATER or a water level index) in the
order it is looked up in: index = x * height + y. That is fine for the engine
and painful for a human, so this writes the same cells as an image:

    black           land, no water
    white           water level 0 (the sea)
    (255, 255-32i)  water level i, i >= 1

The image is the mask's own grid, not a north-up map: pixel (0,0) is the first
cell, the same one the origin in watermask.dat points at.

Usage:
    python watermaskpng.py export [--data data] [--png data/watermask.png]
    python watermaskpng.py import data/watermask.png [--data data]

Import takes the size from the PNG and rewrites the size line in
watermask.dat; the origin and the levels are left alone. A pixel that is not
one of the colours above is read as land when it is dark and as level 0
otherwise, so a drawing done with a plain black/white brush still works.
"""

import argparse
import os
import sys

NO_WATER = 0x80


def level_colour(level):
    if level == 0:
        return (255, 255, 255)
    return (255, max(0, 255 - 32 * level), 0)


def colour_level(rgb):
    r, g, b = rgb
    if (r, g, b) == (0, 0, 0):
        return NO_WATER
    if (r, g, b) == (255, 255, 255):
        return 0
    for level in range(1, 8):
        if (r, g, b) == level_colour(level):
            return level
    # not one of ours: a drawn image, go by brightness
    return NO_WATER if (r + g + b) / 3 < 128 else 0


def read_dat(path):
    values = {'origin': None, 'size': None, 'levels': []}
    with open(path, 'r') as f:
        for line in f:
            line = line.strip()
            if not line or line[0] in ';#':
                continue
            word, _, rest = line.partition(' ')
            if word == 'origin':
                values['origin'] = rest.split()
            elif word == 'size':
                values['size'] = [int(v) for v in rest.split()]
            elif word == 'level':
                values['levels'].append(rest.strip())
    if values['size'] is None:
        raise SystemExit('%s has no size line' % path)
    return values


def write_dat(path, size, source_dat):
    with open(source_dat, 'r') as f:
        lines = f.read().splitlines()

    out = []
    done = False
    for line in lines:
        word = line.strip().split(' ')[0] if line.strip() else ''
        if word == 'size':
            out.append('size %d %d' % size)
            done = True
        else:
            out.append(line)
    if not done:
        out.insert(0, 'size %d %d' % size)

    with open(path, 'w', newline='\n') as f:
        f.write('\n'.join(out) + '\n')


def export(args):
    from PIL import Image

    dat = os.path.join(args.data, 'watermask.dat')
    binary = os.path.join(args.data, 'watermask.bin')
    values = read_dat(dat)
    width, height = values['size']

    with open(binary, 'rb') as f:
        cells = f.read()

    if len(cells) != width * height:
        raise SystemExit('%s is %d bytes, watermask.dat says %d cells'
                         % (binary, len(cells), width * height))

    img = Image.new('RGB', (width, height))
    pixels = img.load()
    for x in range(width):
        for y in range(height):
            value = cells[x * height + y]
            if value >= NO_WATER:
                pixels[x, y] = (0, 0, 0)
            else:
                pixels[x, y] = level_colour(value)

    png = args.png or os.path.join(args.data, 'watermask.png')
    img.save(png)
    print('%s: %dx%d -> %s' % (binary, width, height, png))


def do_import(args):
    from PIL import Image

    dat = os.path.join(args.data, 'watermask.dat')
    binary = os.path.join(args.data, 'watermask.bin')
    values = read_dat(dat)

    img = Image.open(args.png).convert('RGB')
    width, height = img.size
    pixels = img.load()

    cells = bytearray(width * height)
    for x in range(width):
        for y in range(height):
            cells[x * height + y] = colour_level(pixels[x, y])

    with open(binary, 'wb') as f:
        f.write(cells)

    if values['size'] != [width, height]:
        write_dat(dat, [width, height], dat)
        print('%s: size %s -> %dx%d' % (dat, values['size'], width, height))

    land = sum(1 for v in cells if v >= NO_WATER)
    print('%s: %dx%d, %d land cells' % (binary, width, height, land))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='command', required=True)

    e = sub.add_parser('export')
    e.add_argument('--data', default='data', help='directory with the mask')
    e.add_argument('--png', help='output image (default data/watermask.png)')
    e.set_defaults(func=export)

    i = sub.add_parser('import')
    i.add_argument('png', help='image to read the mask from')
    i.add_argument('--data', default='data', help='directory with the mask')
    i.set_defaults(func=do_import)

    args = ap.parse_args()
    args.func(args)


if __name__ == '__main__':
    main()
