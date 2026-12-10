#!/usr/bin/env python3
"""Snapshot a test install that is a git repository.

The install under test is its own repository: the build, the scripts, the mods
list, the settings and the saves are all versioned there, which is why a copy of
the exe (or a .bak of anything) is not worth making - a commit is the snapshot.

    python tools/test_snapshot.py --dir /path/to/install
    python tools/test_snapshot.py --dir /path/to/install -m "before the LOD pass"

The install can also come from REVC_TEST. Nothing else is needed: the script
stages everything the install's own .gitignore allows, and if there is nothing
to stage it says so and exits 0.

A file that the install's .gitignore does not cover and that is only noise for a
snapshot (a log, a dump, a scratch file) belongs in that .gitignore, not in this
script.
"""

import argparse
import datetime
import os
import subprocess
import sys


def git(directory, *args, check=True):
    result = subprocess.run(
        ["git", *args],
        cwd=directory,
        capture_output=True,
        text=True,
    )
    if check and result.returncode != 0:
        sys.exit(f"git {' '.join(args)} failed:\n{result.stderr.strip()}")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--dir", default=os.environ.get("REVC_TEST", "."),
                        help="the install to snapshot (default: REVC_TEST, else the working directory)")
    parser.add_argument("-m", "--message", default="",
                        help="what the snapshot is for; the time is added to it")
    args = parser.parse_args()

    install = os.path.abspath(args.dir)
    if not os.path.isdir(install):
        sys.exit(f"{install} is not a directory")

    inside = git(install, "rev-parse", "--is-inside-work-tree", check=False)
    if inside.returncode != 0 or inside.stdout.strip() != "true":
        sys.exit(f"{install} is not a git repository - snapshot it with git init first")

    top = git(install, "rev-parse", "--show-toplevel").stdout.strip()
    git(top, "add", "--all")

    staged = git(top, "diff", "--cached", "--name-only").stdout.split()
    if not staged:
        print(f"{top}: nothing to snapshot, the tree is already committed")
        return

    stamp = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    subject = f"snapshot: {stamp}" + (f" - {args.message}" if args.message else "")
    git(top, "-c", "user.name=opencode",
        "-c", "user.email=opencode-agent[bot]@users.noreply.github.com",
        "-c", "commit.gpgsign=false",
        "commit", "-m", subject)

    short = git(top, "rev-parse", "--short", "HEAD").stdout.strip()
    print(f"{top}: {len(staged)} file(s) in {short} - {subject}")


if __name__ == "__main__":
    main()
