# Drive the reVC test bridge from a shell script.
#
# The bridge reads `<game>/opencode-cmd.txt`, one command per line, and deletes
# the file when it has taken it. This module writes one command and waits for
# the file to disappear, which is the same handshake the MCP server uses; it
# exists so a whole sweep of camera positions can run as one script instead of a
# round trip per command.

import os
import time

GAME_DIR = os.environ.get("REVC_DIR", os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "test")))
CMD = os.path.join(GAME_DIR, "opencode-cmd.txt")
SHOT = os.path.join(GAME_DIR, "opencode-shot.png")


def send(command, timeout=20.0):
    """Send one bridge command and wait until the game has taken it."""
    deadline = time.time() + timeout
    while os.path.exists(CMD):
        if time.time() > deadline:
            raise RuntimeError("the bridge is not taking commands")
        time.sleep(0.01)
    with open(CMD, "w", encoding="ascii") as f:
        f.write(command + "\n")
    while os.path.exists(CMD):
        if time.time() > deadline:
            raise RuntimeError(f"the bridge did not take {command!r}")
        time.sleep(0.01)


def shot(path, settle=0.6):
    """Take a screenshot from the back buffer and copy it to `path`."""
    if os.path.exists(SHOT):
        os.remove(SHOT)
    send("shot")
    deadline = time.time() + 20.0
    last = -1
    while True:
        if time.time() > deadline:
            raise RuntimeError("no screenshot came back")
        if os.path.exists(SHOT):
            size = os.path.getsize(SHOT)
            # The game writes the PNG as it goes; a size that has stopped
            # changing twice is a finished file, not half of one.
            if size > 100000 and size == last:
                break
            last = size
        time.sleep(0.05)
    time.sleep(settle)
    with open(SHOT, "rb") as src, open(path, "wb") as dst:
        dst.write(src.read())
    return path


def state(timeout=20.0):
    """Ask the game for its state and return it as a dict."""
    import json
    path = os.path.join(GAME_DIR, "opencode-state.json")
    before = os.path.getmtime(path) if os.path.exists(path) else 0.0
    send("state")
    deadline = time.time() + timeout
    while time.time() < deadline:
        if os.path.exists(path) and os.path.getmtime(path) > before:
            try:
                with open(path, encoding="utf-8-sig") as f:
                    return json.load(f)
            except (ValueError, OSError):
                # The game is still writing the file: it appears empty or half
                # written for a frame, so a parse failure is a retry.
                time.sleep(0.05)
                continue
        time.sleep(0.05)
    raise RuntimeError("no state came back")


def wait_lod_settled(timeout=180.0, quiet=3.0):
    """Wait until the far field is whole and the chain has stopped changing.

    The chain is never completely idle: a chunk standing on silhouettes is merged
    again whenever a model of it arrives, and the tiles under the camera are never
    built at all. What says the far field is there is the coarsest level's tile
    count, plus nothing in view missing and nothing drawn coarser than its band -
    and, because a shot taken while a rebuild is in flight is a different picture,
    that those numbers have stopped moving for `quiet` seconds.

    Returns (state, settled, reason). `reason` names the condition that was not
    met, so a view that cannot settle says which one instead of blaming the tile
    count it already has.
    """
    deadline = time.time() + timeout
    seen = None
    seen_since = 0.0
    last = {}
    while time.time() < deadline:
        st = state()
        lod = st["lod"]
        l4 = (lod.get("perLevel") or [0, 0, 0, 0])[3]
        missing = lod.get("missingInView", 1)
        coarser = lod.get("coarserInView", 1)
        built = lod.get("builtTiles", -1)
        last = dict(l4=l4, missing=missing, coarser=coarser, built=built,
                    perLevel=lod.get("perLevel"))
        moving = (l4, built) != seen
        if moving:
            seen = (l4, built)
            seen_since = time.time()
        if l4 >= 240 and missing == 0 and coarser == 0 and not moving:
            if time.time() - seen_since >= quiet:
                return state(), True, ""
        time.sleep(0.5)
    unmet = []
    if last.get("l4", 0) < 240:
        unmet.append(f"L4 tiles {last.get('l4')}")
    if last.get("missing"):
        unmet.append(f"{last['missing']} tiles in view missing")
    if last.get("coarser"):
        unmet.append(f"{last['coarser']} tiles in view coarser than their band")
    if not unmet:
        unmet.append("the chain was still rebuilding")
    return state(), False, ", ".join(unmet)
