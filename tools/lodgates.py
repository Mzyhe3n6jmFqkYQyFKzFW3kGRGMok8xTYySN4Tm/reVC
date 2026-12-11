#!/usr/bin/env python3
"""The four LOD gates plus the scene comparison, measured from the game.

For every view this takes three screenshots from the same camera:

  generated + void on    the magenta count (gate 3)
  generated + void off   the white count (gate 2), against the same view with the
                         chain off
  original  + void off   the authored LODs, which gate 5 compares against and
                         which is the baseline the white count is taken from

and writes the pairs so the scene comparison (gate 5), the crossed-card check
(gate 1) and the transparency check (gate 4) can be looked at as images.

    python tools/lodgates.py --out shots
    python tools/lodgates.py --out shots --views air-n air-e ground

Views are (name, x, y, z, yaw, pitch). The air views are the 315 m acceptance
camera in the four cardinal directions; `ground` is the 500 m boundary at street
level.
"""

import argparse
import os
import sys
import time

import numpy as np
from PIL import Image

import revcbridge

PLAYER_Z = 315.0
VIEWS = [
    # The city-facing views are the primary acceptance: a full district in
    # front, the shore at its foot and 1-2 km of far field behind it, so a hole
    # and a sheet of ground are both visible in the same frame. The four old
    # axis views stay for comparability - air-n is the one the shore plate was
    # first measured on.
    ("city-s", -800.0, 300.0, PLAYER_Z, 0.0, -20.0),
    ("bay-in", -800.0, 2400.0, PLAYER_Z, 180.0, -20.0),
    ("city-e", 200.0, 1200.0, PLAYER_Z, 270.0, -20.0),
    ("air-n", -800.0, 1200.0, PLAYER_Z, 0.0, -20.0),
    ("air-e", -800.0, 1200.0, PLAYER_Z, 90.0, -20.0),
    ("air-s", -800.0, 1200.0, PLAYER_Z, 180.0, -20.0),
    ("air-w", -800.0, 1200.0, PLAYER_Z, 270.0, -20.0),
    # The 500 m switch distance at street level, looking across the boundary the
    # chain has to cover: the player stands at the edge of the detail range.
    # Standing on the street: the camera is at eye height and the 500 m
    # boundary is in view. A hovering player is not a ground test - the debug
    # fill covers the frame when there is no ground under the camera.
    ("ground", -800.0, 800.0, 12.0, 0.0, -6.0),
]

# The HUD and the debug windows, which must not be mistaken for scenery.
EXCLUDED = [
    (0, 260, 1400, 2560),
    (600, 1080, 0, 330),
    (630, 800, 0, 320),
    (490, 1010, 1450, 2560),
]


def scene_mask(shape):
    mask = np.ones(shape[:2], dtype=bool)
    for top, bottom, left, right in EXCLUDED:
        mask[top:bottom, left:right] = False
    return mask


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(int)


def magenta(path):
    image = load(path)
    mask = ((image[:, :, 0] >= 240) & (image[:, :, 1] <= 40)
            & (image[:, :, 2] >= 195)) & scene_mask(image.shape)
    return int(mask.sum())


def white(path, baseline_path):
    """Pixels the chain made flat white that were not white without it."""
    image = load(path)
    base = load(baseline_path)
    near_white = (image[:, :, 0] >= 250) & (image[:, :, 1] >= 250) & (image[:, :, 2] >= 250)
    was_white = (base[:, :, 0] >= 250) & (base[:, :, 1] >= 250) & (base[:, :, 2] >= 250)
    mask = near_white & ~was_white & scene_mask(image.shape)
    return int(mask.sum())


def contribution(gen_path, orig_path, out_path):
    """What the chain added to the view, as an image to look at.

    Pixels that the generated chain changed are kept; everything else is dimmed,
    so a crossed-card tree or a ghosted surface added by the chain is the only
    thing that stays bright.
    """
    gen = load(gen_path)
    orig = load(orig_path)
    changed = (np.abs(gen - orig).sum(axis=2) > 30)
    out = (gen * 0.15).astype(np.uint8)
    out[changed] = gen[changed].astype(np.uint8)
    Image.fromarray(out).save(out_path)
    return int(changed.sum())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="shots")
    parser.add_argument("--views", nargs="*", default=[v[0] for v in VIEWS])
    parser.add_argument("--settle", type=float, default=6.0,
                        help="seconds to let the chain build after each move")
    parser.add_argument("--time", default="12 0", help="in-game clock, hour minute")
    parser.add_argument("--tag", default="", help="prefix for the shot names")
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)

    report = []
    for name, x, y, z, yaw, pitch in VIEWS:
        if name not in args.views:
            continue
        print(f"== {name}: {x:.0f},{y:.0f},{z:.0f} yaw {yaw:.0f} pitch {pitch:.0f}",
              flush=True)
        revcbridge.send(f"lod mode generated")
        if name == "ground":
            revcbridge.send("player hover off")
        else:
            revcbridge.send("player hover on")
        # `cam angle` does not turn the picture while the mouse third-person
        # camera is on: the follow-ped camera outranks the override, so all four
        # views came out as the same direction and the chain kept culling for a
        # camera nobody was looking through. `cam player` drives the engine's own
        # camera, so a view is a direction and the cull agrees with the frame.
        revcbridge.send(f"cam player {x:.0f} {y:.0f} {z:.0f} {yaw:.0f} {pitch:.0f}")
        revcbridge.send("time " + args.time)
        st, settled, unmet = revcbridge.wait_lod_settled()
        print(f"   {'settled' if settled else 'NOT SETTLED'}: built {st['lod']['builtTiles']} "
              f"per level {st['lod']['perLevel']} "
              f"merged/silh/apron {st['lod']['merged']}/{st['lod']['silhouette']}/"
              f"{st['lod']['apron']}"
              + ("" if settled else f" - {unmet}"), flush=True)
        time.sleep(args.settle)

        revcbridge.send("void on")
        gen = os.path.join(args.out, f"{args.tag}{name}-gen-void.png")
        revcbridge.shot(gen)

        revcbridge.send("void off")
        gen_off = os.path.join(args.out, f"{args.tag}{name}-gen.png")
        revcbridge.shot(gen_off)

        revcbridge.send("lod mode original")
        time.sleep(args.settle)
        orig = os.path.join(args.out, f"{args.tag}{name}-orig.png")
        revcbridge.shot(orig)
        revcbridge.send("lod mode generated")
        time.sleep(0.5)

        contrib = os.path.join(args.out, f"{args.tag}{name}-lod-only.png")
        changed = contribution(gen_off, orig, contrib)
        report.append(dict(name=name, magenta=magenta(gen),
                           white=white(gen_off, orig), changed=changed,
                           settled=settled, unmet=unmet,
                           gen=gen, gen_off=gen_off, orig=orig, contrib=contrib))
        row = report[-1]
        print(f"   magenta {row['magenta']}  white {row['white']}  "
              f"changed {row['changed']}", flush=True)

    print()
    print(f"{'view':8} {'settled':>8} {'magenta':>8} {'white':>6} {'changed':>10}  note")
    for row in report:
        note = "" if row["settled"] else row["unmet"]
        print(f"{row['name']:8} {str(row['settled']):>8} {row['magenta']:8d} "
              f"{row['white']:6d} {row['changed']:10d}  {note}")
    # A view that cannot settle is reported, not fatal: the sweep is worth more
    # with the picture it did reach than with nothing at all, and an unsettled
    # view says in the table which condition it missed.
    return 0 if all(r["magenta"] == 0 and r["white"] == 0 for r in report) else 1


if __name__ == "__main__":
    sys.exit(main())
