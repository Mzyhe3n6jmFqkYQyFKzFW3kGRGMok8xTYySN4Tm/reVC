#!/usr/bin/env python3
"""Extend water.dat for a duplicated map.

water.dat lines look like

    level, left, bottom, right, top,

One line per water rectangle. This tool appends a shifted copy of every
rectangle so a map copy placed at (dx, dy) gets its own water, plus one very
large rectangle so the gap between the original map and the copy is ocean as
well (otherwise a boat falls through the void on the way there).

Usage:
    python wateroffset.py in.dat out.dat DX DY
"""

import sys


def parse(line):
    text = line.split(';')[0]
    parts = [p.strip() for p in text.split(',')]
    parts = [p for p in parts if p]
    if len(parts) != 5:
        return None
    try:
        return [float(p) for p in parts]
    except ValueError:
        return None


def emit(values):
    return '%.1f,\t%.1f,\t\t%.1f,\t\t%.1f,\t\t%.1f,\t\t\n' % tuple(values)


def main():
    if len(sys.argv) != 5:
        print(__doc__)
        return 1
    src, dst = sys.argv[1], sys.argv[2]
    dx, dy = float(sys.argv[3]), float(sys.argv[4])

    with open(src, 'r', encoding='latin-1') as f:
        lines = f.readlines()

    out = list(lines)
    out.append('\n; shifted copies for the duplicated map\n')
    for line in lines:
        values = parse(line)
        if values is None:
            continue
        level, left, bottom, right, top = values
        out.append(emit([level, left + dx, bottom + dy, right + dx, top + dy]))

    out.append('\n; ocean covering the gap between the two maps\n')
    out.append(emit([6.0, -20000.0, -20000.0, 20000.0, 20000.0]))

    with open(dst, 'w', encoding='latin-1', newline='') as f:
        f.writelines(out)
    print('%s -> %s' % (src, dst))
    return 0


if __name__ == '__main__':
    sys.exit(main())
