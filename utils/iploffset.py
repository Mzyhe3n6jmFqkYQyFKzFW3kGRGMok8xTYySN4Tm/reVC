#!/usr/bin/env python3
"""Duplicate a Vice City IPL at a world offset.

The map data is plain text, so a second copy of an area is the same file with
the horizontal coordinates shifted. Model definitions (IDE), model geometry
(DFF/TXD) and collision (COL) are shared and do not need touching: instances
carry their own placement matrix, so collision follows the entity.

Sections handled: inst, cull, pick, zone. path/occl are copied unchanged.

Usage:
    python iploffset.py in.ipl out.ipl DX DY
"""

import re
import sys

NUMBER = re.compile(r'^(\s*)(-?\d+(?:\.\d+)?(?:[eE][-+]?\d+)?)(\s*)$')

# comma separated field indexes that belong to the X / Y axis
FIELDS = {
    'inst': {'x': (3,), 'y': (4,)},          # id, model, interior, x, y, z, ...
    'cull': {'x': (0, 1), 'y': (2, 3)},      # xmin, xmax, ymin, ymax, zmin, zmax, flags
    'pick': {'x': (0,), 'y': (1,)},          # x, y, z, id, ...
    'zone': {'x': (0, 3), 'y': (1, 4)},      # xmin, ymin, zmin, xmax, ymax, zmax, level, name
}

KNOWN_SECTIONS = set(FIELDS) | {'path', 'occl'}


def fmt(value):
    text = '%.6f' % value
    if '.' in text:
        text = text.rstrip('0').rstrip('.')
    return '0' if text in ('-0', '') else text


def shift_line(line, spec, dx, dy):
    fields = line.split(',')
    for axis, delta in (('x', dx), ('y', dy)):
        for index in spec[axis]:
            if index >= len(fields):
                continue
            m = NUMBER.match(fields[index])
            if not m:
                continue
            fields[index] = m.group(1) + fmt(float(m.group(2)) + delta) + m.group(3)
    return ','.join(fields)


def main():
    if len(sys.argv) != 5:
        print(__doc__)
        return 1
    src, dst = sys.argv[1], sys.argv[2]
    dx, dy = float(sys.argv[3]), float(sys.argv[4])

    section = None
    out = []
    with open(src, 'r', encoding='latin-1') as f:
        for line in f:
            stripped = line.strip()
            spec = FIELDS.get(section) if section else None
            if section is None:
                if stripped in KNOWN_SECTIONS:
                    section = stripped
            elif stripped == 'end':
                section = None
            elif stripped and not stripped.startswith('#') and spec:
                # IslandLOD models describe the whole map silhouette once, not a
                # per-area object; duplicating them puts a second set of giant
                # LOD shells on top of the copy.
                model = line.split(',')[1].strip() if ',' in line else ''
                if model.lower().startswith('islandlod'):
                    continue
                line = shift_line(line, spec, dx, dy)
            out.append(line)

    with open(dst, 'w', encoding='latin-1', newline='') as f:
        f.writelines(out)
    print('%s -> %s (offset %g, %g)' % (src, dst, dx, dy))
    return 0


if __name__ == '__main__':
    sys.exit(main())
