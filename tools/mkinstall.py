#!/usr/bin/env python3
"""Make a private copy of the game install for one session.

Several sessions run the game on this host, and two of them sharing one install
directory is the failure the lock cannot prevent: the command file, the state
file, the screenshot path and `revc.toml` are all single-copy. Each session
therefore gets its own install. The big asset directories are junctions, so a
copy costs a few hundred megabytes rather than the whole tree, and everything
small - including the configuration - is a real copy, because settings are the
thing that kept leaking between sessions.

    python tools/mkinstall.py --from <install> --to <new install> [--name <tag>]
                              [--windowed 1] [--width 1280] [--height 720]
                              [--mcp]

`--mcp` prints a JSON block to paste into an MCP client's server list, one entry
per install: the revc MCP server already reads `REVC_DIR`, so several installs
are several entries and nothing else has to change.

Nothing here knows any absolute path of a particular machine; the caller names
the source and the destination.
"""
import argparse
import json
import os
import shutil
import sys

# shared read-only content: a junction is enough and keeps the copy small
SHARED = (".other", "anim", "audio", "data", "lang", "models", "movies",
          "mss", "neo", "scripts", "skins", "txd", "modloader")
# the game writes here, so each install needs its own
PRIVATE = ("logs", "saves", "cache", "mods", "materials", "mp3")

# never copied: the bridge's own handshake, and a binary that may be mid-build
SKIP_FILES = ("opencode-cmd.txt", "opencode-state.json", "opencode-shot.png",
              "reVC.exe", "reVCgl.exe")


def make_junction(link, target):
    if os.path.exists(link):
        return "exists"
    if os.name == "nt":
        import subprocess
        r = subprocess.run(["cmd", "/c", "mklink", "/J", link, target],
                           capture_output=True, text=True)
        return "junction" if r.returncode == 0 else "failed: " + r.stdout.strip()
    os.symlink(target, link, target_is_directory=True)
    return "symlink"


def patch_video_mode(toml_path, windowed, width, height):
    """Rewrite only the keys asked for, keeping the file's own layout."""
    import re
    with open(toml_path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    if "[VideoMode]" not in text:
        text += "\n[VideoMode]\n"
    changed = []
    for key, value in (("Windowed", windowed), ("Width", width), ("Height", height)):
        if value is None:
            continue
        pattern = re.compile(r"(?m)^(\s*%s\s*=\s*)([^\r\n#]*)" % key)
        head, sep, tail = text.partition("[VideoMode]")
        tail_new, n = pattern.subn(lambda m: m.group(1) + str(value), tail, count=1)
        if n == 0:
            tail_new = tail.rstrip("\n") + "\n%s = %s\n" % (key, value)
        text = head + sep + tail_new
        changed.append("%s=%s" % (key, value))
    with open(toml_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return changed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--from", dest="src", required=True)
    ap.add_argument("--to", dest="dst", required=True)
    ap.add_argument("--name", default=None)
    ap.add_argument("--windowed", default=None, choices=["0", "1"])
    ap.add_argument("--width", default=None)
    ap.add_argument("--height", default=None)
    ap.add_argument("--mcp", action="store_true")
    a = ap.parse_args()

    src, dst = os.path.abspath(a.src), os.path.abspath(a.dst)
    if not os.path.isdir(src):
        sys.exit("source install does not exist: %s" % src)
    if os.path.abspath(src) == dst:
        sys.exit("refusing to copy an install onto itself")
    os.makedirs(dst, exist_ok=True)

    for name in SHARED:
        s = os.path.join(src, name)
        if os.path.isdir(s):
            print("%-12s %s" % (name, make_junction(os.path.join(dst, name), s)))
    for name in PRIVATE:
        os.makedirs(os.path.join(dst, name), exist_ok=True)

    copied = 0
    for entry in os.listdir(src):
        if entry in SHARED or entry in PRIVATE or entry in SKIP_FILES:
            continue
        s = os.path.join(src, entry)
        d = os.path.join(dst, entry)
        if os.path.isfile(s):
            shutil.copy2(s, d)
            copied += 1
    print("copied %d files (settings, data, dlls)" % copied)

    toml = os.path.join(dst, "revc.toml")
    if os.path.isfile(toml):
        changed = patch_video_mode(toml, a.windowed, a.width, a.height)
        print("revc.toml: " + (", ".join(changed) if changed else "unchanged"))
    else:
        print("warning: no revc.toml in the source - the copy will start with defaults")

    if a.mcp:
        name = a.name or os.path.basename(dst)
        here = os.path.dirname(os.path.abspath(__file__))
        entry = {
            "mcp": {
                "revc-" + name: {
                    "type": "local",
                    "command": [sys.executable, os.path.join(here, "revc-mcp.py")],
                    "environment": {"REVC_DIR": dst},
                    "enabled": True,
                }
            }
        }
        print("\nMCP entry (merge into the client's server list):")
        print(json.dumps(entry, indent=2))


main()
