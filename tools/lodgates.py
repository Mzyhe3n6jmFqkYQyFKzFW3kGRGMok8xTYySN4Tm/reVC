#!/usr/bin/env python3
"""Coverage, layering and opacity of the chunked LOD rings, measured from the game.

The far field is now the coarsest level everywhere with finer levels as rings on
top of it, so the acceptance is about coverage and layering instead of a per-tile
table. For every view this takes screenshots from the same camera and measures:

  coverage   `void on` paints the below-horizon background magenta, so magenta is
             "nothing was drawn here". The count and the *largest connected blob*
             are both reported: a blob over 0.1% of the scene is a hole, anything
             smaller is a roof hole or a sliver between two surfaces. The four
             `ring-*` views sit 315 m from the player's own position, one per
             compass direction, each turned back at the city; `ground` stands at
             the player's feet at eye height.

  layering   each level alone (`lod show ... on|off`, the switch names are probed
             from the bridge so the reduced `Level 1..4` form works as well as
             today's `l1 .. l4`), then all four together. `due` is the magenta
             with every level switch off - the area only the per-level geometry
             can fill - and a level's percentage is how much of that it covers
             alone. The floor, the merged buildings and the stage-0 cover keep
             whatever switch they ship with; only the four level switches change,
             so the subtraction is between frames that differ in one thing. The
             union must not leave a bigger blob than the largest single-level
             hole. A seam between two rings arrives as a band, so the blob is what
             is compared and not the count. Note what this rule can and cannot
             see: a level alone still leaves every other band empty, so its blob
             is usually that out-of-band field and the rule is a lower bound. The
             gate that really bites is the union's own blob against the coverage
             threshold, and the per-level column shows which ring carries the
             frame.

  opacity    the far city against the sky, from the same camera. The sky colour is
             the median of the top rows of the authored view (the clock and the
             weather are forced, so it is one colour), and a leak is a pixel that
             is sky-like in the generated view but not sky-like in the authored
             one: a face the authored LOD draws and the chain leaves open. Haze,
             cloud and a low sun do not have to be modelled, because both frames
             see the same sky.

  bake       the bake line of the run's log (chunks, instances, seconds, MB per
             level), with the per-level `lod levels` numbers and the state's phase
             timings as the fallback while the rebuild has no bake line yet.

Commands:

    # the whole acceptance, one command, ends with the tables
    python tools/lodgates.py --out shots

    # a subset of the views
    python tools/lodgates.py --out shots --views ring-n ring-e ground

    # what it would send, without touching the game
    python tools/lodgates.py --out shots --no-game

    # measure screenshots that are already on disk, no game and no bridge
    python tools/lodgates.py --out shots --measure

    # the image maths, the log parser and the tables, on a synthetic set
    python tools/lodgates.py --selftest

The views are built from the anchor, which is the player's position from the
bridge state unless `--anchor` says otherwise, and `--radius`, `--altitude` and
`--pitch` place the ring. The fixed cameras of the first pass (`city-s`,
`bay-in`, `city-e`, `air-n`, ...) are still available by name for comparability.

Exit code 0 is a pass: no view has a hole, no seam, and nothing see-through.
"""

import argparse
import glob
import hashlib
import math
import os
import re
import sys
import tempfile
import time

import numpy as np
from PIL import Image

import magenta as mag
import revcbridge

LEVELS = 4

# The acceptance camera: one ring around the player, `--radius` out at
# `--altitude`, each view turned back at the city. 315 m is the height and the
# distance the first pass measured at, so the frames stay comparable.
ALTITUDE = 315.0
RADIUS = 315.0
PITCH = -20.0
GROUND_PITCH = -6.0
DEFAULT_ANCHOR = (-800.0, 800.0, 12.0)

# Compass bearing of the *camera* from the anchor, and the name the table uses.
RING = (("ring-n", 0.0), ("ring-e", 90.0), ("ring-s", 180.0), ("ring-w", 270.0))
COMPASS = {"n": "north", "e": "east", "s": "south", "w": "west"}

# The first pass's cameras, kept by name so an old shot can be repeated. The
# street-level view is not one of them: it stands at the anchor, so `ground`
# moves with `--anchor` instead of staying at a hardcoded point.
LEGACY = {
    "city-s": (-800.0, 300.0, ALTITUDE, 0.0, PITCH),
    "bay-in": (-800.0, 2400.0, ALTITUDE, 180.0, PITCH),
    "city-e": (200.0, 1200.0, ALTITUDE, 270.0, PITCH),
    "air-n": (-800.0, 1200.0, ALTITUDE, 0.0, PITCH),
    "air-e": (-800.0, 1200.0, ALTITUDE, 90.0, PITCH),
    "air-s": (-800.0, 1200.0, ALTITUDE, 180.0, PITCH),
    "air-w": (-800.0, 1200.0, ALTITUDE, 270.0, PITCH),
}

DEFAULT_VIEWS = [name for name, _ in RING] + ["ground"]
KNOWN_VIEWS = set(LEGACY) | set(DEFAULT_VIEWS)

# A blob of magenta wider than this share of the scene is a region that was never
# built, not a roof hole. 0.1% of a 2560x1440 frame is about 3700 pixels.
HOLE_SHARE = 0.001
# Two level sets do not draw the same pixels at their edges, so a seam is a blob
# clearly bigger than the largest single-level hole, not one pixel over it.
SEAM_TOLERANCE = 0.10
# Per-channel tolerance of the sky test, and the share of the frame a leak has to
# reach before it is called see-through instead of edge noise.
SKY_TOLERANCE = 24
LEAK_SHARE = 0.0005
# The top of the frame, which is above the horizon at the acceptance pitch.
SKY_ROWS = 0.08

MAGENTA = (255, 0, 255)
GREY = (90, 90, 90)


# ---------------------------------------------------------------- the pictures

def scene_mask(shape):
    """Everything but the HUD windows, like `magenta.py` counts it."""
    mask = np.ones(shape[:2], dtype=bool)
    for top, bottom, left, right in mag.EXCLUDED:
        mask[top:bottom, left:right] = False
    return mask


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(int)


def magenta(path):
    """The magenta count alone, for callers that want what `magenta.py` gives."""
    return int(mag.mask_of(path).sum())


def white(path, baseline_path):
    """Pixels the chain made flat white that were not white without it.

    A stand-in with no material draws flat white; that is not magenta, so the
    void count does not see it and this is the number that does.
    """
    image = load(path)
    base = load(baseline_path)
    near_white = (image[:, :, 0] >= 250) & (image[:, :, 1] >= 250) & (image[:, :, 2] >= 250)
    was_white = (base[:, :, 0] >= 250) & (base[:, :, 1] >= 250) & (base[:, :, 2] >= 250)
    return int((near_white & ~was_white & scene_mask(image.shape)).sum())


def coverage(path):
    """Magenta pixels, and the largest connected one, in one `void on` frame."""
    mask = mag.mask_of(path)
    scene = scene_mask(mask.shape)
    area = int(scene.sum())
    found = mag.blobs(mask)
    total = int(mask.sum())
    largest, box = found[0] if found else (0, None)
    return dict(path=path, magenta=total, largest=int(largest), box=box,
                blob_share=(largest / area) if area else 0.0,
                share=(total / area) if area else 0.0,
                blobs=len(found), scene=area)


def maybe_coverage(path):
    return coverage(path) if path and os.path.exists(path) else None


def sky_colour(image, rows=SKY_ROWS):
    """The sky's colour, from the top of the frame.

    At the acceptance pitch the horizon is well below the top rows, so their
    median is sky and haze without asking the game for a colour that the next
    weather change would invalidate.
    """
    band = image[:max(1, int(image.shape[0] * rows))]
    return np.median(band.reshape(-1, 3), axis=0)


def sky_like(image, sky, tolerance=SKY_TOLERANCE):
    return np.abs(image - sky).max(axis=2) <= tolerance


def opacity(gen_path, orig_path, tolerance=SKY_TOLERANCE, leak_path=None):
    """Pixels that show sky where the authored LOD has something drawn.

    The two frames are the same camera and the same sky, so a pixel that is
    sky-like in the generated frame and not in the authored one is a face the
    chain left open. That is a differential measurement: no horizon has to be
    estimated, and a legitimate gap between two buildings is not a leak.
    """
    gen = load(gen_path)
    orig = load(orig_path)
    if gen.shape != orig.shape:
        return dict(gen=gen_path, orig=orig_path, sky=None, sky_px=None, leak=None,
                    face=None, share=None, note="the two frames have different sizes")
    scene = scene_mask(gen.shape)
    sky = sky_colour(orig)
    gen_sky = sky_like(gen, sky, tolerance) & scene
    orig_sky = sky_like(orig, sky, tolerance) & scene
    leak = gen_sky & ~orig_sky
    face = ~orig_sky & scene
    count = int(leak.sum())
    area = max(1, int(scene.sum()))
    if leak_path:
        # The generated frame, dimmed, with every leaking pixel marked: the shape
        # of the leak says "a wall is missing" or "a whole chunk is missing".
        out = (gen * 0.2).astype(np.uint8)
        out[leak] = (255, 40, 40)
        Image.fromarray(out).save(leak_path)
    return dict(gen=gen_path, orig=orig_path, sky=[int(v) for v in sky],
                sky_px=int(gen_sky.sum()), leak=count, face=int(face.sum()),
                share=count / area, note="")


def contribution(gen_path, orig_path, out_path):
    """What the chain added to the view, as an image to look at.

    Pixels the chain changed are kept and everything else is dimmed, so a
    crossed-card tree or a ghosted surface is the only thing that stays bright.
    """
    gen = load(gen_path)
    orig = load(orig_path)
    changed = np.abs(gen - orig).sum(axis=2) > 30
    out = (gen * 0.15).astype(np.uint8)
    out[changed] = gen[changed].astype(np.uint8)
    Image.fromarray(out).save(out_path)
    return int(changed.sum())


# ------------------------------------------------------------------- the views

def choose_anchor(args):
    """The point the ring is built around, and where it came from."""
    if args.anchor:
        return tuple(args.anchor), "--anchor"
    if not args.no_game:
        try:
            st = revcbridge.state(timeout=10.0)
        except (RuntimeError, OSError, ValueError):
            st = {}
        player = (st or {}).get("player") or {}
        if "x" in player and "y" in player and "z" in player:
            return ((float(player["x"]), float(player["y"]), float(player["z"])),
                    "the player")
    return DEFAULT_ANCHOR, "the fallback position"


def make_views(args, anchor, names):
    """The camera poses, one dict per view.

    The yaw is the one `cam player` takes: the engine's forward is
    (sin yaw, cos yaw, sin pitch), so a camera that stands `bearing` from the
    anchor and looks back at it has yaw = bearing + 180. That is the same
    expression the bridge uses to report the direction a view really has.
    """
    views = []
    for name in names:
        if name in LEGACY:
            x, y, z, yaw, pitch = LEGACY[name]
            views.append(dict(name=name, x=x, y=y, z=z, yaw=yaw, pitch=pitch,
                              ground=False, note="fixed view"))
        elif name in dict(RING):
            bearing = dict(RING)[name]
            rad = math.radians(bearing)
            views.append(dict(
                name=name,
                x=anchor[0] + args.radius * math.sin(rad),
                y=anchor[1] + args.radius * math.cos(rad),
                z=args.altitude,
                yaw=(bearing + 180.0) % 360.0,
                pitch=args.pitch,
                ground=False,
                note=f"{args.radius:.0f} m {COMPASS[name[5:]]} of the anchor, "
                     f"turned at it"))
        elif name == "ground":
            # Eye height on the map. Never above 12 m, so a run that was left
            # hovering at the acceptance height does not turn the ground test
            # into a second air view.
            views.append(dict(name=name, x=anchor[0], y=anchor[1],
                              z=min(anchor[2] + 1.0, 12.0),
                              yaw=args.ground_yaw, pitch=args.ground_pitch, ground=True,
                              note="standing on the map at the anchor"))
        else:
            raise KeyError(name)
    return views


def cam_command(view):
    return (f"cam player {view['x']:.1f} {view['y']:.1f} {view['z']:.1f} "
            f"{view['yaw']:.1f} {view['pitch']:.1f}")


def shot_path(out, tag, name, suffix):
    return os.path.join(out, f"{tag}{name}-{suffix}.png")


# --------------------------------------------------------- the layer switches

class LayerSwitches:
    """The four per-level draw switches, asked from the bridge, not assumed.

    The rebuild reduces `lod show` to `Level 1..4`, so the spelling a level's
    switch carries is not fixed: each candidate is sent with `off` and the
    bridge's own `lod show` echo decides. A level reads back as 0 when the
    candidate was taken and as 1 when it was not, which is a stronger test than
    looking for an error message - and a bridge whose echo cannot be read leaves
    the switches marked unverified instead of silently wrong.
    """

    def __init__(self, log_path=None, probe=True):
        self.log = log_path
        self.names = {}
        self.verified = False
        self.probe = probe

    @staticmethod
    def candidates(level):
        # The reduced form the rebuild is moving to first, then the one the
        # bridge carries today.
        return (f"lod show level {level}", f"lod show l{level}")

    def discover(self):
        if not self.probe or not self.log:
            self.names = {n: f"lod show l{n}" for n in range(1, LEVELS + 1)}
            self.all_on()
            return False
        verified = True
        for level in range(1, LEVELS + 1):
            chosen = None
            for candidate in self.candidates(level):
                offset = log_size(self.log)
                revcbridge.send(candidate + " off")
                echo = wait_for_log(self.log, offset, "lod show")
                reading = switch_reading(echo, level)
                if reading == 0:
                    chosen = candidate
                    break
                if reading == 1 or rejected(echo):
                    continue
                # Nothing said either way: take the first candidate and say so.
                chosen = candidate
                verified = False
                break
            if chosen is None:
                chosen = self.candidates(level)[-1]
                verified = False
            self.names[level] = chosen
        self.verified = verified
        self.all_on()
        return self.verified

    def set(self, level, on):
        revcbridge.send(f"{self.names[level]} {'on' if on else 'off'}")

    def only(self, level):
        for n in range(1, LEVELS + 1):
            self.set(n, n == level)

    def all_on(self):
        for n in range(1, LEVELS + 1):
            self.set(n, True)

    def all_off(self):
        for n in range(1, LEVELS + 1):
            self.set(n, False)


def switch_reading(echo, level):
    """What the echo says one level's switch is: 1, 0, or None when unreadable."""
    for line in reversed(echo):
        if "no layer" in line.lower():
            return 1
        # The reduced form reads as `level 1 0`, today's as `l1 0`.
        match = re.search(rf"\blevel\s+{level}\s+([01])\b", line)
        if match:
            return int(match.group(1))
        for name, value in re.findall(r"\b([a-z]+\d?)\s+([01])\b", line):
            if name == f"l{level}":
                return int(value)
    return None


def rejected(echo):
    low = " ".join(echo).lower()
    return any(word in low for word in ("no layer", "unknown layer", "not a layer",
                                        "wants on or off"))


def log_size(path):
    try:
        return os.path.getsize(path)
    except OSError:
        return 0


def wait_for_log(path, offset, want, timeout=3.0):
    """The bridge's own lines that appeared after `offset`, one poll at a time."""
    deadline = time.time() + timeout
    while True:
        try:
            with open(path, "rb") as f:
                f.seek(offset)
                text = f.read().decode("utf-8", "replace")
        except OSError:
            text = ""
        hits = [line for line in text.splitlines() if want in line]
        if hits or time.time() >= deadline:
            return hits
        time.sleep(0.1)


# ------------------------------------------------------------------- the log

LOG_TAIL = 512 * 1024
BAKE_NUMBER = {
    "chunks": re.compile(r"(\d+)\s+chunks?\b"),
    "instances": re.compile(r"(\d+)\s+instances?\b"),
    "seconds": re.compile(r"([\d.]+)\s*(?:s\b|sec\b|secs\b|seconds?\b)"),
}
LEVEL_OF_LINE = re.compile(r"\bL([1-4])\b")
LEVEL_FIELD = {
    "tiles": re.compile(r"(\d+)\s+tiles\b"),
    "instances": re.compile(r"holding\s+(\d+)\s+instances\b"),
    "mb": re.compile(r"([\d.]+)\s*MB\b"),
}


def newest_log(explicit=""):
    """The log of the run, or the newest one the game wrote."""
    if explicit:
        return explicit if os.path.exists(explicit) else None
    directory = os.path.join(revcbridge.GAME_DIR, "logs")
    candidates = glob.glob(os.path.join(directory, "revc_*.log"))
    candidates += glob.glob(os.path.join(directory, "revc.log"))
    if not candidates:
        return None
    return max(candidates, key=os.path.getmtime)


def tail_lines(path, limit=LOG_TAIL):
    if not path or not os.path.exists(path):
        return []
    with open(path, "rb") as f:
        f.seek(0, os.SEEK_END)
        size = f.tell()
        f.seek(max(0, size - limit))
        data = f.read()
    return data.decode("utf-8", "replace").splitlines()


def parse_bake(lines):
    """The bake line's numbers, by label, plus the per-level `lod levels` ones.

    The rebuild's bake line is not written yet, so nothing here depends on its
    wording: a line that says "bake" and carries two of chunks/instances/seconds
    is the bake line, and the per-level numbers come from whichever `L1..L4`
    lines the same log has.
    """
    bake_line = None
    for line in lines:
        if "bake" not in line.lower():
            continue
        hits = [rx.search(line) for rx in BAKE_NUMBER.values()]
        if sum(hit is not None for hit in hits) >= 2:
            bake_line = line

    report = dict(line=bake_line, chunks=None, instances=None, seconds=None,
                  levels={}, source="none")
    if bake_line:
        report["source"] = "the log's bake line"
        for name, rx in BAKE_NUMBER.items():
            hit = rx.search(bake_line)
            if hit:
                report[name] = (float(hit.group(1)) if name == "seconds"
                                else int(hit.group(1)))

    for line in lines:
        found = LEVEL_OF_LINE.search(line)
        if not found:
            continue
        entry = report["levels"].setdefault(int(found.group(1)), {})
        for key, rx in LEVEL_FIELD.items():
            hit = rx.search(line)
            if hit:
                # The last block in the log wins: it is the state the run ended in.
                entry[key] = float(hit.group(1)) if key == "mb" else int(hit.group(1))

    if report["levels"] and report["source"] == "none":
        report["source"] = "the per-level `lod levels` lines"
    if report["instances"] is None:
        for line in reversed(lines):
            hit = re.search(r"(\d+)\s+instances in \d+ (?:tiles|chunks)", line)
            if hit:
                report["instances"] = int(hit.group(1))
                break
    return report


def bake_report(log_path, lod_state=None):
    """The bake table's numbers, from the log and, when it answers, the state."""
    report = parse_bake(tail_lines(log_path))
    report["log"] = log_path
    report["state"] = None
    if lod_state:
        keys = ("coverTiles", "timeToCoverMs", "timeToCoarseMs", "timeToFineMs",
                "geomMB", "texPixelsMB", "atlasMB", "perLevel")
        report["state"] = {k: lod_state[k] for k in keys if k in lod_state}
        if report["seconds"] is None and lod_state.get("timeToFineMs"):
            report["seconds"] = lod_state["timeToFineMs"] / 1000.0
            report["seconds_source"] = "the state's timeToFineMs"
    if report["seconds"] is not None and "seconds_source" not in report:
        report["seconds_source"] = "the log"
    return report


# --------------------------------------------------------------- the measuring

def build_rows(out, tag, names):
    """One row per view, with the path of every screenshot it needs."""
    rows = []
    for name in names:
        row = dict(name=name, levels={}, shots={})
        for key, suffix in (("cov", "gen-void"), ("none", "none-void"),
                            ("gen", "gen"), ("orig", "orig")):
            path = shot_path(out, tag, name, suffix)
            row["shots"][key] = path if os.path.exists(path) else None
        for level in range(1, LEVELS + 1):
            path = shot_path(out, tag, name, f"l{level}-void")
            row["levels"][level] = path if os.path.exists(path) else None
        rows.append(row)
    return rows


def measure_rows(rows, out, tag, limits):
    """Fill each row in from its images: coverage, layers, seam, opacity."""
    for row in rows:
        name = row["name"]
        row["cov"] = maybe_coverage(row["shots"]["cov"])
        row["cov_verdict"] = coverage_verdict(row["cov"], limits["hole"])

        none = maybe_coverage(row["shots"]["none"])
        row["due"] = none["magenta"] if none else None
        layers = {}
        for level, path in row["levels"].items():
            found = maybe_coverage(path)
            cover = ((row["due"] - found["magenta"]) / row["due"]
                     if found and row["due"] else None)
            layers[level] = dict(cov=found, cover=cover)
        row["layers"] = layers

        row["union_cover"] = ((row["due"] - row["cov"]["magenta"]) / row["due"]
                              if row["due"] and row["cov"] else None)

        singles = [layer["cov"]["largest"] for layer in layers.values() if layer["cov"]]
        row["seam_limit"] = max(singles) if singles else None
        if row["cov"] is None or not singles:
            row["seam_ok"] = None
        else:
            row["seam_ok"] = row["cov"]["largest"] <= row["seam_limit"] * (1.0 + limits["seam"])

        row["switch_effect"] = switch_effect(row)

        gen, orig = row["shots"]["gen"], row["shots"]["orig"]
        if gen and orig:
            row["opacity"] = opacity(gen, orig, limits["sky"],
                                     shot_path(out, tag, name, "leak"))
            row["opacity"]["verdict"] = ("ok" if (row["opacity"]["share"] or 0.0)
                                         <= limits["leak"] else "see-through")
            row["white"] = white(gen, orig)
            contribution(gen, orig, shot_path(out, tag, name, "lod-only"))
        else:
            row["opacity"] = None
            row["white"] = None
    return rows


def digest(path):
    try:
        with open(path, "rb") as f:
            return hashlib.sha1(f.read()).hexdigest()
    except OSError:
        return None


def switch_effect(row):
    """Which level shots came back byte-identical to the all-on frame.

    A level switch that does nothing makes the whole ring table a lie, and the
    probe cannot always see that through the bridge's echo: `l1-void` equal to
    `gen-void` means turning three levels off changed not one pixel.
    """
    full = digest(row["shots"]["cov"]) if row["shots"]["cov"] else None
    if full is None:
        return None
    return dict(
        same_as_all=[n for n, path in row["levels"].items()
                     if path and digest(path) == full],
        none_same=bool(row["shots"]["none"]
                       and digest(row["shots"]["none"]) == full))


def coverage_verdict(found, hole):
    if found is None:
        return "no shot"
    if found["magenta"] == 0:
        return "clear"
    return "HOLE" if found["blob_share"] > hole else "roof holes"


# ------------------------------------------------------------------- printing

def number(value, spec):
    return "-" if value is None else format(value, spec)


def share_cell(value, width=9, spec=".3f"):
    """A percentage with the `%` inside the column, or a dash when unmeasured."""
    return f"{'-':>{width}}" if value is None else f"{value * 100:>{width - 1}{spec}}%"


def print_tables(rows, bake, limits, switch_note=""):
    print()
    print(f"coverage  (void on: magenta is nothing drawn; a blob over "
          f"{limits['hole'] * 100:.3f}% of the scene is a hole)")
    print(f"{'view':10} {'magenta':>9} {'largest':>9} {'blob %':>9} {'blobs':>6} "
          f"{'white':>7}  verdict")
    for row in rows:
        cov = row["cov"] or {}
        print(f"{row['name']:10} {number(cov.get('magenta'), 'd'):>9} "
              f"{number(cov.get('largest'), 'd'):>9} "
              f"{share_cell(cov.get('blob_share'))} "
              f"{number(cov.get('blobs'), 'd'):>6} "
              f"{number(row['white'], 'd'):>7}  {row['cov_verdict']}")

    print()
    print("layers  (each level alone, then all four; % is the share of the chain's "
          "own due area)")
    heads = " ".join(f"{f'L{n} %':>7}" for n in range(1, LEVELS + 1))
    print(f"{'view':10} {'due px':>9} {heads} {'all %':>7} {'union blob':>10}  seam")
    for row in rows:
        covers = " ".join(share_cell(row['layers'].get(n, {}).get('cover'), 7, '.1f')
                          for n in range(1, LEVELS + 1))
        seam = "-" if row["seam_ok"] is None else ("ok" if row["seam_ok"] else "SEAM")
        print(f"{row['name']:10} {number(row['due'], 'd'):>9} {covers} "
              f"{share_cell(row['union_cover'], 7, '.1f')} "
              f"{number((row['cov'] or {}).get('largest'), 'd'):>10}  {seam}")
    for row in rows:
        effect = row.get("switch_effect")
        if effect and effect["none_same"]:
            print(f"  warning: {row['name']}: the frame with every level off is "
                  f"identical to the all-on frame - the level switches did nothing")
        elif effect and len(effect["same_as_all"]) >= LEVELS:
            print(f"  warning: {row['name']}: every single-level frame equals the "
                  f"all-on frame - the level switches did nothing")
        elif not any(layer["cov"] for layer in row["layers"].values()):
            print(f"  warning: {row['name']}: no single-level shot, the ring is unmeasured")

    print()
    print("opacity  (a leak is sky-like in the generated view and not sky-like in "
          "the authored one)")
    print(f"{'view':10} {'sky px':>9} {'leak px':>8} {'leak %':>9} {'face px':>9}  verdict")
    for row in rows:
        leak = row["opacity"] or {}
        print(f"{row['name']:10} {number(leak.get('sky_px'), 'd'):>9} "
              f"{number(leak.get('leak'), 'd'):>8} "
              f"{share_cell(leak.get('share'))} "
              f"{number(leak.get('face'), 'd'):>9}  {leak.get('verdict', '-')}")

    print()
    print("bake  (" + (bake.get("log") or "no log found") + ")")
    if bake.get("line"):
        print("line: " + bake["line"].strip()[:170])
    print(f"{'level':6} {'tiles':>7} {'instances':>10} {'atlas MB':>9}")
    for level in range(1, LEVELS + 1):
        entry = bake["levels"].get(level, {})
        print(f"L{level:<5} {number(entry.get('tiles'), 'd'):>7} "
              f"{number(entry.get('instances'), 'd'):>10} "
              f"{number(entry.get('mb'), '.1f'):>9}")
    print(f"total: {number(bake['chunks'], 'd')} chunks, "
          f"{number(bake['instances'], 'd')} instances, "
          f"{number(bake['seconds'], '.1f')} s  (source: {bake['source']}"
          + (f", seconds from {bake['seconds_source']}"
             if bake.get("seconds_source") else "") + ")")
    state = bake.get("state") or {}
    memory = [f"{name} {state[key]:.1f} MB" for name, key in
              (("geometry", "geomMB"), ("texture pixels", "texPixelsMB"),
               ("atlas", "atlasMB")) if key in state]
    if memory:
        print("memory: " + ", ".join(memory))
    if switch_note:
        print(switch_note)

    problems = []
    for row in rows:
        if row["cov_verdict"] == "HOLE":
            problems.append(f"{row['name']}: hole")
        if row["seam_ok"] is False:
            problems.append(f"{row['name']}: seam")
        if row["opacity"] and row["opacity"]["verdict"] == "see-through":
            problems.append(f"{row['name']}: see-through")
    print()
    print("RESULT: " + ("pass - no hole, no seam, nothing see-through" if not problems
                        else "FAIL - " + "; ".join(problems)))
    return problems


# ------------------------------------------------------------------- live run

def settle(args):
    """Wait for the chain, or for the clock when its state no longer answers.

    The chunked rebuild is replacing the counters `wait_lod_settled` reads, so a
    state that no longer has them is a plain wait and a note, not a crash.
    """
    try:
        return revcbridge.wait_lod_settled(timeout=args.settle_timeout)
    except (RuntimeError, KeyError, IndexError, TypeError, OSError) as exc:
        time.sleep(args.settle)
        return {}, False, f"the chain did not answer its state ({type(exc).__name__})"


def state_note(st):
    lod = (st or {}).get("lod") or {}
    parts = []
    if "builtTiles" in lod:
        parts.append(f"{lod['builtTiles']} tiles")
    if "perLevel" in lod:
        parts.append("per level " + "/".join(str(v) for v in lod["perLevel"]))
    if "missingInView" in lod:
        parts.append(f"{lod['missingInView']} missing in view")
    if "coarserInView" in lod:
        parts.append(f"{lod['coarserInView']} coarser in view")
    return ", ".join(parts)


def shoot_view(view, args, switches):
    """Put the camera where the view is and take every screenshot it needs."""
    print(f"== {view['name']}: {view['x']:.0f},{view['y']:.0f},{view['z']:.0f} "
          f"yaw {view['yaw']:.0f} pitch {view['pitch']:.0f} ({view['note']})",
          flush=True)
    revcbridge.send("lod mode generated")
    revcbridge.send("player hover " + ("off" if view["ground"] else "on"))
    revcbridge.send(cam_command(view))
    revcbridge.send("time " + args.time)
    revcbridge.send(f"weather {args.weather}")
    st, settled, unmet = settle(args)
    note = state_note(st)
    print(f"   {'settled' if settled else 'NOT SETTLED'}"
          + (f": {unmet}" if unmet else "") + (f" [{note}]" if note else ""),
          flush=True)
    time.sleep(args.settle)

    switches.all_on()
    revcbridge.send("void on")
    revcbridge.shot(shot_path(args.out, args.tag, view["name"], "gen-void"))
    for level in range(1, LEVELS + 1):
        switches.only(level)
        revcbridge.shot(shot_path(args.out, args.tag, view["name"], f"l{level}-void"))
    switches.all_off()
    revcbridge.shot(shot_path(args.out, args.tag, view["name"], "none-void"))
    switches.all_on()

    revcbridge.send("void off")
    revcbridge.shot(shot_path(args.out, args.tag, view["name"], "gen"))
    revcbridge.send("lod mode original")
    time.sleep(args.settle)
    revcbridge.shot(shot_path(args.out, args.tag, view["name"], "orig"))
    revcbridge.send("lod mode generated")
    revcbridge.send("void off")


def run(args, limits, log):
    anchor, source = choose_anchor(args)
    print(f"anchor {anchor[0]:.0f} {anchor[1]:.0f} {anchor[2]:.0f} ({source})")
    print(f"log    {log or 'no log found'}")
    views = make_views(args, anchor, args.views)
    switches = LayerSwitches(log)
    if switches.discover():
        note = "layer switches: " + ", ".join(f"L{n} {switches.names[n]}"
                                              for n in range(1, LEVELS + 1))
    else:
        note = ("layer switches NOT verified: the bridge's `lod show` echo did not say "
                "which spelling it took")
    print(note, flush=True)

    for view in views:
        shoot_view(view, args, switches)

    try:
        st = revcbridge.state(timeout=20.0)
    except (RuntimeError, OSError, ValueError):
        st = {}
    bake = bake_report(log, (st or {}).get("lod"))
    rows = build_rows(args.out, args.tag, [v["name"] for v in views])
    measure_rows(rows, args.out, args.tag, limits)
    problems = print_tables(rows, bake, limits, note)
    return 0 if not problems else 1


def measured_views(out, tag):
    """The view names a directory of screenshots already carries, in table order."""
    names = []
    for path in sorted(glob.glob(os.path.join(out, f"{tag}*-gen-void.png"))):
        names.append(os.path.basename(path)[len(tag):-len("-gen-void.png")])
    rank = {name: i for i, name in enumerate(DEFAULT_VIEWS)}
    return sorted(names, key=lambda name: (rank.get(name, len(rank)), name))


def measure_main(args, limits, log):
    names = args.views if args.views_explicit else measured_views(args.out, args.tag)
    if not names:
        print(f"no {args.tag}*-gen-void.png in {args.out}", file=sys.stderr)
        return 1
    bake = bake_report(log)
    rows = build_rows(args.out, args.tag, names)
    measure_rows(rows, args.out, args.tag, limits)
    problems = print_tables(rows, bake, limits)
    return 0 if not problems else 1


def dry_run(args, log):
    """Print every command the real run would send, and send nothing."""
    anchor, source = choose_anchor(args)
    views = make_views(args, anchor, args.views)
    print("dry run: nothing is sent to the game")
    print(f"anchor   {anchor[0]:.0f} {anchor[1]:.0f} {anchor[2]:.0f} ({source})")
    print(f"command  {revcbridge.CMD}")
    print(f"log      {log or 'no log found'}")
    print(f"out      {args.out}")
    print("layer switch probe, per level: " + ", then ".join(LayerSwitches.candidates(1))
          + "  (the bridge's own `lod show` echo decides)")
    for view in views:
        print()
        print(f"== {view['name']} ({view['note']})")
        for command in ("lod mode generated",
                        "player hover " + ("off" if view["ground"] else "on"),
                        cam_command(view),
                        "time " + args.time,
                        f"weather {args.weather}",
                        "state / wait for the chain"):
            print(f"   {command}")
        names = {n: LayerSwitches.candidates(n)[0] for n in range(1, LEVELS + 1)}
        print("   " + ", ".join(f"{names[n]} on" for n in range(1, LEVELS + 1)))
        print("   void on")
        print(f"   shot {shot_path(args.out, args.tag, view['name'], 'gen-void')}")
        for level in range(1, LEVELS + 1):
            print(f"   only {names[level]} on")
            print(f"   shot {shot_path(args.out, args.tag, view['name'], f'l{level}-void')}")
        print("   every level off, shot "
              + shot_path(args.out, args.tag, view["name"], "none-void"))
        print("   every level on, void off, shot "
              + shot_path(args.out, args.tag, view["name"], "gen"))
        print("   lod mode original, shot "
              + shot_path(args.out, args.tag, view["name"], "orig"))
    print()
    print("then: measure the eight images of each view and print the tables")
    return 0


# ------------------------------------------------------------------ self test

SYNTH_SIZE = (360, 640)     # (height, width); clear of the HUD exclusions
SYNTH_SKY = (150, 180, 220)


def synth(path, rects):
    """A fake frame: the sky, then rectangles of (colour, (x, y, w, h))."""
    height, width = SYNTH_SIZE
    image = np.empty((height, width, 3), dtype=np.uint8)
    image[:, :] = SYNTH_SKY
    for colour, (x, y, w, h) in rects:
        image[y:y + h, x:x + w] = colour
    Image.fromarray(image).save(path)
    return path


def selftest_cases():
    """Five synthetic views, one per verdict the tables can reach."""
    box = (0, 0, 300, 300)
    city = [(GREY, (100, 100, 40, 40))]
    return {
        # A 20x20 hole in an otherwise full frame, and a face the chain misses.
        "ring-n": dict(cov=[(MAGENTA, (10, 10, 20, 20))],
                       none=[(MAGENTA, box)],
                       levels=[(MAGENTA, (0, 0, 260, 300)), (MAGENTA, (0, 0, 200, 300)),
                               (MAGENTA, (0, 0, 100, 300)), (MAGENTA, (10, 10, 20, 20))],
                       gen=[], orig=city),
        # Nothing missing, nothing see-through.
        "ring-e": dict(cov=[], none=[(MAGENTA, box)],
                       levels=[(MAGENTA, (0, 0, 280, 300))] * 4,
                       gen=city, orig=city),
        # Two slivers: roof holes, not a region.
        "ring-s": dict(cov=[(MAGENTA, (50, 50, 10, 10)), (MAGENTA, (300, 200, 10, 10))],
                       none=[(MAGENTA, box)],
                       levels=[(MAGENTA, (0, 0, 280, 300))] * 4,
                       gen=city, orig=city),
        # The union leaves a bigger blob than any single level: a seam.
        "ring-w": dict(cov=[(MAGENTA, (0, 0, 100, 100))],
                       none=[(MAGENTA, (0, 0, 200, 200))],
                       levels=[(MAGENTA, (0, 0, 30, 30))] * 4,
                       gen=city, orig=city),
        "ground": dict(cov=[], none=[(MAGENTA, box)],
                       levels=[(MAGENTA, (0, 0, 280, 300))] * 4,
                       gen=city, orig=city),
    }


SELFTEST_LOG = """\
[D][lod] lod: 412 chunks, 24800 instances baked in 3.8 s, 84.0 MB of geometry
[D][lod] lod: L1 500+ m: cell 4.0 m, atlas 256 texels, 1024 tiles with geometry (0 of them apron only, holding 6200 instances, 0 on silhouettes), 0 missing, 2048 draws, 123456 triangles (op/cut/blend/add 1/2/3/4), 12.4 MB of atlas, 3 without one
[D][lod] lod: L2 1200+ m: cell 9.0 m, atlas 256 texels, 512 tiles with geometry (0 of them apron only, holding 3100 instances, 0 on silhouettes), 0 missing, 1024 draws, 100000 triangles (op/cut/blend/add 1/2/3/4), 8.2 MB of atlas, 1 without one
[D][lod] lod: L3 2000+ m: cell 15.0 m, atlas 128 texels, 256 tiles with geometry (0 of them apron only, holding 1500 instances, 0 on silhouettes), 0 missing, 512 draws, 90000 triangles (op/cut/blend/add 1/2/3/4), 6.0 MB of atlas, 0 without one
[D][lod] lod: L4 3000+ m: cell 24.0 m, atlas 128 texels, 128 tiles with geometry (0 of them apron only, holding 800 instances, 0 on silhouettes), 0 missing, 256 draws, 80000 triangles (op/cut/blend/add 1/2/3/4), 4.1 MB of atlas, 0 without one
"""

SELFTEST_LOG_NO_BAKE = """\
[D][lod] lod: 900 instances in 64 tiles: L1 500+ (1.00), L2 1200+ (0.50), L3 2000+ (0.25), L4 3000+ (0.12), world draw 3000 m
[D][lod] lod: L4 3000+ m: cell 24.0 m, atlas 128 texels, 128 tiles with geometry (0 of them apron only, holding 800 instances, 0 on silhouettes), 0 missing, 256 draws, 80000 triangles (op/cut/blend/add 1/2/3/4), 4.1 MB of atlas, 0 without one
"""


def probe_selftest():
    """The layer-switch probe against both echo dialects, without the game.

    The switches are the one part of this harness that talks back, and the one
    that would give a silently wrong table if the spelling were assumed, so the
    probe is worth testing even when the game cannot be run: `l1 .. l4` and the
    reduced `Level 1..4` are both known spellings, and a bridge that says nothing
    has to end up marked unverified instead of quietly wrong.
    """
    global log_size, wait_for_log
    keep = revcbridge.send, log_size, wait_for_log
    bridge = dict(spelling="l", state=[1, 1, 1, 1], reject=False)

    def send(command, timeout=20.0):
        if not command.startswith("lod show "):
            return
        parts = command[len("lod show "):].split()
        value = 0 if parts[-1] == "off" else 1
        layer = " ".join(parts[:-1])
        bridge["reject"] = False
        if bridge["spelling"] == "l" and re.fullmatch(r"l[1-4]", layer):
            bridge["state"][int(layer[1:]) - 1] = value
        elif bridge["spelling"] == "level" and re.fullmatch(r"level [1-4]", layer):
            bridge["state"][int(layer.split()[1]) - 1] = value
        else:
            bridge["reject"] = True

    def echo(path, offset, want, timeout=3.0):
        if bridge["reject"]:
            return ["[D]testbridge: no layer called that"]
        pairs = " ".join(f"{name} {value}" for name, value in
                         zip(("cover", "l1", "l2", "l3", "l4"), [1] + bridge["state"]))
        return [f"[D]testbridge: lod show {pairs} floor 1 sea 0"]

    results = []
    try:
        revcbridge.send = send
        log_size = lambda path: 0
        wait_for_log = echo
        for spelling in ("l", "level"):
            label = "l1..l4" if spelling == "l" else "the reduced Level 1..4"
            bridge.update(spelling=spelling, state=[1, 1, 1, 1], reject=False)
            switches = LayerSwitches("log")
            discovered = switches.discover()
            names = [switches.names[n] for n in range(1, LEVELS + 1)]
            wanted = [f"lod show {spelling}{n}" if spelling == "l"
                      else f"lod show level {n}" for n in range(1, LEVELS + 1)]
            results.append((discovered and names == wanted
                            and bridge["state"] == [1] * LEVELS,
                            f"the probe takes {label}, and puts all four back on",
                            names, wanted))
        wait_for_log = lambda path, offset, want, timeout=3.0: []
        switches = LayerSwitches("log")
        discovered = switches.discover()
        results.append((discovered is False and sorted(switches.names) == [1, 2, 3, 4],
                        "the probe marks a silent bridge unverified", discovered, False))
    finally:
        revcbridge.send, log_size, wait_for_log = keep
    return results


def selftest(args, limits):
    out = args.out if args.out_explicit else tempfile.mkdtemp(prefix="lodgates-selftest-")
    os.makedirs(out, exist_ok=True)
    cases = selftest_cases()
    for name, case in cases.items():
        synth(shot_path(out, args.tag, name, "gen-void"), case["cov"])
        synth(shot_path(out, args.tag, name, "none-void"), case["none"])
        for level, rects in enumerate(case["levels"], start=1):
            synth(shot_path(out, args.tag, name, f"l{level}-void"), [rects])
        synth(shot_path(out, args.tag, name, "gen"), case["gen"])
        synth(shot_path(out, args.tag, name, "orig"), case["orig"])
    log = os.path.join(out, "selftest.log")
    with open(log, "w", encoding="utf-8", newline="\n") as f:
        f.write(SELFTEST_LOG)
    log_no_bake = os.path.join(out, "selftest-no-bake.log")
    with open(log_no_bake, "w", encoding="utf-8", newline="\n") as f:
        f.write(SELFTEST_LOG_NO_BAKE)

    rows = build_rows(out, args.tag, list(cases))
    measure_rows(rows, out, args.tag, limits)
    row = {r["name"]: r for r in rows}
    bake = bake_report(log)
    bake2 = bake_report(log_no_bake)

    checks = []

    def check(name, got, want, tolerance=0.0):
        ok = (abs(got - want) <= tolerance
              if isinstance(want, float) and isinstance(got, (int, float))
              else got == want)
        checks.append((ok, name, got, want))

    area = SYNTH_SIZE[0] * SYNTH_SIZE[1]
    check("every view found on disk", len(measured_views(out, args.tag)), len(cases))
    check("ring-n magenta", row["ring-n"]["cov"]["magenta"], 400)
    check("ring-n largest blob", row["ring-n"]["cov"]["largest"], 400)
    check("ring-n verdict", row["ring-n"]["cov_verdict"], "HOLE")
    check("ring-e verdict", row["ring-e"]["cov_verdict"], "clear")
    check("ring-s magenta", row["ring-s"]["cov"]["magenta"], 200)
    check("ring-s largest blob", row["ring-s"]["cov"]["largest"], 100)
    check("ring-s verdict", row["ring-s"]["cov_verdict"], "roof holes")
    check("ring-w blob share", row["ring-w"]["cov"]["blob_share"], 10000 / area, 1e-9)
    check("due is the none frame", row["ring-n"]["due"], 90000)
    check("ring-n L1 covers 1333 bp", row["ring-n"]["layers"][1]["cover"],
          1 - 78000 / 90000, 1e-9)
    check("ring-n L4 covers all but the hole", row["ring-n"]["layers"][4]["cover"],
          1 - 400 / 90000, 1e-9)
    check("ring-n union covers all but the hole", row["ring-n"]["union_cover"],
          1 - 400 / 90000, 1e-9)
    check("ring-n seam limit", row["ring-n"]["seam_limit"], 78000)
    check("ring-n seam ok", row["ring-n"]["seam_ok"], True)
    check("ring-e seam ok", row["ring-e"]["seam_ok"], True)
    check("ring-w seam", row["ring-w"]["seam_ok"], False)
    check("ring-n leak", row["ring-n"]["opacity"]["leak"], 1600)
    check("ring-n opacity verdict", row["ring-n"]["opacity"]["verdict"], "see-through")
    check("ring-e leak", row["ring-e"]["opacity"]["leak"], 0)
    check("ring-e opacity verdict", row["ring-e"]["opacity"]["verdict"], "ok")
    check("ring-n white", row["ring-n"]["white"], 0)
    check("bake chunks", bake["chunks"], 412)
    check("bake instances", bake["instances"], 24800)
    check("bake seconds", bake["seconds"], 3.8, 1e-9)
    check("bake L1 atlas MB", bake["levels"][1]["mb"], 12.4, 1e-9)
    check("bake L4 atlas MB", bake["levels"][4]["mb"], 4.1, 1e-9)
    check("bake L2 tiles", bake["levels"][2]["tiles"], 512)
    check("bake L3 instances", bake["levels"][3]["instances"], 1500)
    check("bake without a bake line", bake2["source"],
          "the per-level `lod levels` lines")
    check("bake without a bake line has no chunks", bake2["chunks"], None)
    check("bake instances fall back to the seed line", bake2["instances"], 900)
    for ok, name, got, want in probe_selftest():
        checks.append((ok, name, got, want))

    print("selftest  (" + out + ")")
    failed = 0
    for ok, name, got, want in checks:
        if not ok:
            failed += 1
        print(f"  {'ok  ' if ok else 'FAIL'} {name}: {got!r}"
              + ("" if ok else f"  (wanted {want!r})"))

    problems = print_tables(rows, bake, limits, "selftest: synthetic frames, no game")
    expected = ["ring-n: hole", "ring-n: see-through", "ring-w: hole", "ring-w: seam"]
    if problems != expected:
        failed += 1
        print(f"  FAIL the table's problems are {problems}, wanted {expected}")
    else:
        print("  ok   the table fails exactly the two broken views")
    print()
    print(f"selftest: {'pass' if not failed else f'{failed} FAILED'}")
    return 0 if not failed else 1


# ---------------------------------------------------------------------- main

def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        description="Coverage, layering and opacity of the chunked LOD rings.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="Writes <out>/<tag><view>-{gen-void,none-void,l1-void..l4-void,"
               "gen,orig}.png, plus -leak and -lod-only images to look at.")
    parser.add_argument("--out", default=None,
                        help="where the screenshots and tables go (default: shots)")
    parser.add_argument("--views", nargs="*", default=None,
                        help="view names; ring-n/e/s/w and ground by default")
    parser.add_argument("--tag", default="", help="prefix for the shot names")
    parser.add_argument("--settle", type=float, default=6.0,
                        help="seconds to let the chain build after each move")
    parser.add_argument("--settle-timeout", type=float, default=60.0,
                        help="seconds to wait for the chain to say it is whole")
    parser.add_argument("--time", default="12 0", help="in-game clock, hour minute")
    parser.add_argument("--weather", type=int, default=0, help="weather id for the sky")
    parser.add_argument("--anchor", nargs=3, type=float, metavar=("X", "Y", "Z"),
                        help="the point the ring is built around, not the player")
    parser.add_argument("--radius", type=float, default=RADIUS,
                        help="metres from the anchor to each ring view")
    parser.add_argument("--altitude", type=float, default=ALTITUDE,
                        help="camera height of the ring views")
    parser.add_argument("--pitch", type=float, default=PITCH,
                        help="pitch of the ring views")
    parser.add_argument("--ground-yaw", type=float, default=0.0,
                        help="heading of the ground view")
    parser.add_argument("--ground-pitch", type=float, default=GROUND_PITCH)
    parser.add_argument("--hole-share", type=float, default=HOLE_SHARE,
                        help="largest blob, as a share of the scene, still a roof hole")
    parser.add_argument("--seam-tolerance", type=float, default=SEAM_TOLERANCE,
                        help="how much bigger than the widest single-level hole a seam may be")
    parser.add_argument("--sky-tolerance", type=float, default=SKY_TOLERANCE,
                        help="per-channel distance from the sky colour that is still sky")
    parser.add_argument("--leak-share", type=float, default=LEAK_SHARE,
                        help="share of the frame a leak has to reach to be see-through")
    parser.add_argument("--log", default="",
                        help="the run's log; the newest logs/revc_*.log by default")
    parser.add_argument("--no-game", action="store_true",
                        help="print the commands, send nothing")
    parser.add_argument("--measure", action="store_true",
                        help="measure the screenshots in --out, no game")
    parser.add_argument("--selftest", action="store_true",
                        help="the image maths and the log parser on a synthetic set")
    args = parser.parse_args(argv)

    args.views_explicit = args.views is not None
    if args.views is None:
        args.views = list(DEFAULT_VIEWS)
    args.out_explicit = args.out is not None
    if args.out is None:
        args.out = "shots"
    unknown = [name for name in args.views if name not in KNOWN_VIEWS]
    if unknown:
        parser.error(f"unknown view(s) {', '.join(unknown)}; known: "
                     f"{', '.join(sorted(KNOWN_VIEWS))}")
    if not args.views:
        parser.error("no views")
    return args


def main(argv=None):
    args = parse_args(argv)
    limits = dict(hole=args.hole_share, seam=args.seam_tolerance,
                  sky=args.sky_tolerance, leak=args.leak_share)
    if args.selftest:
        return selftest(args, limits)
    log = newest_log(args.log)
    if args.no_game:
        return dry_run(args, log)
    os.makedirs(args.out, exist_ok=True)
    if args.measure:
        return measure_main(args, limits, log)
    try:
        return run(args, limits, log)
    except RuntimeError as exc:
        print(f"lodgates: {exc}\nlodgates: is the game running with "
              f"[Debug] TestBridge = 1?", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
