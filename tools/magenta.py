#!/usr/bin/env python3
"""Count the void fill in a screenshot of the map, and measure the blobs.

`void on` (the test bridge) makes CClouds paint the below-horizon background
magenta, so magenta means "nothing was drawn here". Small holes are a building
without a top face seen from above; a large contiguous field is a region of the
map that was never built, and that is the failure.

    python tools/magenta.py shot.png [more.png ...]

The largest blob is reported by pixel area, bounding box and the share of the
scene it covers, because the acceptance is about the blob and not the sum.
"""

import sys
from PIL import Image
import numpy as np

FILL = dict(red=240, green=40, blue=195)

EXCLUDED = [
    (0, 260, 1400, 2560),    # radar, health, weapon, wanted level
    (600, 1080, 0, 330),     # radar disc
    (630, 800, 0, 320),      # debug window
    (490, 1010, 1450, 2560), # memory window
]

# What a blob can be on screen and still read as a hole rather than a missing
# region: a roof interior or a sliver between two surfaces. The acceptance says
# "nothing bigger than a handful of metres", which at the acceptance camera is
# about this many pixels across.
SMALL_BLOB = 64 * 64


def mask_of(path):
    image = np.asarray(Image.open(path).convert("RGB")).astype(int)
    mask = ((image[:, :, 0] >= FILL["red"]) & (image[:, :, 1] <= FILL["green"])
            & (image[:, :, 2] >= FILL["blue"]))
    for top, bottom, left, right in EXCLUDED:
        mask[top:bottom, left:right] = False
    return mask


def blobs(mask):
    """Connected magenta regions, largest first, by flood fill over runs.

    No scipy here, and 3.7M pixels of pure Python is too slow: the mask is
    scanned a row at a time and adjacent runs are unioned, which is a few
    thousand operations for a screenshot.
    """
    height, width = mask.shape
    parent = []

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    def union(a, b):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[rb] = ra

    runs = []        # (y, x0, x1, id)
    row_runs = []    # runs of the previous row
    for y in range(height):
        line = mask[y]
        if not line.any():
            row_runs = []
            continue
        edges = np.flatnonzero(np.diff(np.concatenate(([0], line.view(np.int8), [0]))))
        current = []
        for i in range(0, len(edges), 2):
            x0, x1 = int(edges[i]), int(edges[i + 1])
            idx = len(parent)
            parent.append(idx)
            current.append((x0, x1, idx))
            # Union with every run of the previous row that overlaps this one.
            for px0, px1, pidx in row_runs:
                if px0 < x1 and x0 < px1:
                    union(pidx, idx)
        runs.extend((y, x0, x1, idx) for x0, x1, idx in current)
        row_runs = current

    areas = {}
    boxes = {}
    for y, x0, x1, idx in runs:
        root = find(idx)
        areas[root] = areas.get(root, 0) + (x1 - x0)
        box = boxes.get(root)
        if box is None:
            boxes[root] = [x0, y, x1, y]
        else:
            box[0] = min(box[0], x0)
            box[1] = min(box[1], y)
            box[2] = max(box[2], x1)
            box[3] = max(box[3], y)
    order = sorted(areas, key=lambda r: -areas[r])
    return [(areas[r], boxes[r]) for r in order]


def main():
    if not sys.argv[1:]:
        sys.exit(__doc__)
    worst = 0
    for path in sys.argv[1:]:
        mask = mask_of(path)
        found = blobs(mask)
        total = int(mask.sum())
        scene = int(mask.size)
        if found and found[0][0] >= SMALL_BLOB:
            worst = max(worst, found[0][0])
            verdict = "FAIL (a contiguous field)"
        else:
            verdict = "pass (small holes only)"
        print(f"{path}: {total} magenta pixels ({100.0 * total / scene:.3f}% of the "
              f"frame), {len(found)} blobs, largest {found[0][0] if found else 0} "
              f"px{'' if not found else f' at {tuple(found[0][1])}'} - {verdict}")
        for area, box in found[:4]:
            if area < 200:
                break
            width = box[2] - box[0]
            height = box[3] - box[1]
            print(f"    blob {area:7d} px, {width}x{height} box at "
                  f"({box[0]},{box[1]})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
