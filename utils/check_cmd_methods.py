#!/usr/bin/env python3
"""Check that an opcode case was only deleted when its method exists.

The opcode switch is being deleted one case at a time: a case moves to a named
C++ method on a module (`peds.setWaitState`), registered with AddCmdExport. A
case may only be deleted when that method exists - deleting it while the only
thing behind `peds.createChar` is the generated bridge leaves a command that
does nothing.

The original cases are read from git HEAD, so a case that was live and is gone
now can be told apart from one that never had a body.

For each opcode:

    method            AddCmdExport(L, "module", "method", ...) in
                      src/script/LuaCmdExports*.cpp, or "method" in a luaL_Reg
                      table of src/script/Lua*.cpp

and for the opcodes whose case was live in HEAD and is gone now: the method has
to exist, or the command silently does nothing.

Usage:
    python utils/check_cmd_methods.py
"""
import collections
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src")
CONTROL = os.path.join(SRC, "control")
SCRIPT = os.path.join(SRC, "script")
OPCODES = os.path.join(ROOT, "utils", "opcodes")

CASE = re.compile(r'^\s*case\s+(COMMAND_[A-Z0-9_]+)\s*:', re.M)
EXPORT = re.compile(r'AddCmdExport\s*\(\s*L\s*,\s*"([A-Za-z0-9_]+)"\s*,\s*"([A-Za-z0-9_]+)"')
REG = re.compile(r'\{\s*"([A-Za-z0-9_]+)"\s*,')


def read(path):
    return open(path, encoding="utf-8", errors="replace").read()


def without_block_comments(text):
    out, at = [], 0
    for m in re.finditer(r'/\*.*?\*/', text, flags=re.S):
        out.append(text[at:m.start()])
        out.append("\n")
        at = m.end()
    out.append(text[at:])
    return "".join(out)


def cases(text):
    return {m.group(1)[len("COMMAND_"):]
            for m in CASE.finditer(without_block_comments(text))}


def git_show(path):
    try:
        return subprocess.run(["git", "-C", ROOT, "show", "HEAD:" + path],
                              capture_output=True, text=True, check=True).stdout
    except (subprocess.CalledProcessError, FileNotFoundError):
        return ""


def main():
    # The dictionary is data (utils/opcodes); the module-method pairs are the
    # generated Lua table the cmd layer reads (core/cmd/builtin.lua).
    table = read(os.path.join(OPCODES, "OpcodeTable.inc"))
    builtin = read(os.path.join(ROOT, "gamefiles", "scripts", "core", "cmd",
                                "builtin.lua"))
    names = re.findall(r'\{\s*COMMAND_[A-Z0-9_]+,\s*"([A-Z0-9_]+)"', table)
    pairs = re.findall(r'\{\s*"([A-Z0-9_]+)",\s*"([A-Za-z0-9_]+)",\s*"([A-Za-z0-9_]+)"\s*\}',
                       builtin)
    if len(names) != len(pairs):
        raise SystemExit("the opcode table and builtin.lua have %d and %d entries"
                         % (len(names), len(pairs)))
    named = {name: (module, method) for name, module, method in pairs}

    live_now = set()
    live_before = set()
    for name in sorted(os.listdir(CONTROL)):
        if not re.fullmatch(r'Script\d*\.cpp', name):
            continue
        live_now |= cases(read(os.path.join(CONTROL, name)))
        live_before |= cases(git_show("src/control/" + name))

    registered = collections.defaultdict(set)
    for name in os.listdir(SCRIPT):
        if name.startswith("LuaCmdExports") and name.endswith(".cpp"):
            for module, method in EXPORT.findall(read(os.path.join(SCRIPT, name))):
                registered[module].add(method)
    module_files = {
        "LuaPeds.cpp": "peds", "LuaVehicles.cpp": "vehicles", "LuaObjects.cpp": "objects",
        "LuaRadar.cpp": "radar", "LuaMessages.cpp": "messages", "LuaAudio.cpp": "audio",
        "LuaPlayer.cpp": "player", "LuaStats.cpp": "stats", "LuaStreaming.cpp": "streaming",
        "LuaScript.cpp": "script", "LuaMissions.cpp": "missions", "LuaPickups.cpp": "pickups",
        "LuaPlayback.cpp": "playback", "LuaClock.cpp": "clock",
    }
    for fname, module in module_files.items():
        path = os.path.join(SCRIPT, fname)
        if os.path.exists(path):
            registered[module].update(REG.findall(read(path)))
    # the same file can open more than one table: LuaPlayback has playback and
    # camera, LuaAPI has game and the hand-written input methods
    playback = os.path.join(SCRIPT, "LuaPlayback.cpp")
    if os.path.exists(playback):
        registered["camera"].update(REG.findall(read(playback)))
    api = os.path.join(SCRIPT, "LuaAPI.cpp")
    if os.path.exists(api):
        for module in ("game", "input", "script"):
            registered[module].update(REG.findall(read(api)))

    # commands the Lua side defines itself (cmd.NAME = ..., function cmd.NAME,
    # or a table of cmd methods); a generated wrapper is never used for those
    lua_cmd = set()
    for base, _, files in os.walk(os.path.join(ROOT, "gamefiles", "scripts")):
        for f in files:
            if not f.endswith(".lua"):
                continue
            path = os.path.join(base, f).replace("\\", "/")
            if "/types/" in path or "/cmd/generated/" in path:
                continue
            text = read(path)
            lua_cmd.update(re.findall(r'function\s+cmd\.([A-Z0-9_]+)', text))
            lua_cmd.update(re.findall(r'cmd\.([A-Z0-9_]+)\s*=', text))
            lua_cmd.update(re.findall(r'^\s*([A-Z][A-Z0-9_]{2,})\s*=', text, re.M))

    # methods a module adds by name with lua_setfield rather than a luaL_Reg
    # table (camera.shake, input.*, game.world.*): the literal is the method
    literals = set()
    for f in os.listdir(SCRIPT):
        if f.startswith("Lua") and f.endswith(".cpp"):
            literals.update(re.findall(r'lua_setfield\(L, -2, "([A-Za-z0-9_]+)"\)',
                                       read(os.path.join(SCRIPT, f))))

    def has_method(name):
        module, method = named[name]
        return method in registered.get(module, set()) or method in literals

    moved = sorted(live_before - live_now)
    missing = [n for n in moved if not has_method(n)]
    dead = sorted(n for n in named if n not in live_now and n not in moved and not has_method(n))

    known = set(named.values())
    stray = [(m, mm) for m, methods in registered.items() for mm in methods
             if (m, mm) not in known]

    print("opcodes with a live case now: %d (was %d)" % (len(live_now & set(names)), len(live_before & set(names))))
    print("cases moved this change: %d" % len(moved))
    print("methods registered: %d" % sum(len(v) for v in registered.values()))
    print()
    if missing:
        print("!! CASES REMOVED WITH NO METHOD (%d) - these commands do nothing:" % len(missing))
        for n in missing:
            print("   %-40s %s.%s" % (n, named[n][0], named[n][1]))
    else:
        print("every removed case has a method")
    print()
    print("opcodes with no case and no method (dead in the engine, %d)" % len(dead))

    # Which of those the scripts actually call, so the dead list can be worked
    # from the top: --used <directory> scans the generated .lua files for
    # cmd.NAME( and intersects.
    used = set()
    args = sys.argv[1:]
    while "--used" in args:
        at = args.index("--used")
        if at + 1 >= len(args):
            break
        root = args[at + 1]
        del args[at:at + 2]
        for dirpath, _, files in os.walk(root):
            # the cmd definitions themselves (core/cmd, types) are not callers
            parts = dirpath.lower().replace("\\", "/").split("/")
            if "cmd" in parts or "types" in parts:
                continue
            for f in files:
                if f.endswith(".lua"):
                    text = open(os.path.join(dirpath, f), encoding="utf-8", errors="replace").read()
                    used.update(re.findall(r'cmd\.([A-Z0-9_]+)\s*\(', text))
    if used:
        hot = [n for n in dead if n in used]
        print()
        print("of those, the scripts call %d:" % len(hot))
        for n in sorted(hot):
            print("   %-40s %s.%s" % (n, named[n][0], named[n][1]))

    if stray:
        print()
        print("methods no opcode names (%d):" % len(stray))
        for module, method in sorted(stray):
            print("  %s.%s" % (module, method))

    # --file writes the list the documentation keeps, so the names that are not
    # a command are on record instead of being discovered by a nil call.
    if "--file" in sys.argv:
        at = sys.argv.index("--file")
        if at + 1 < len(sys.argv):
            out = sys.argv[at + 1]
            os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
            with open(out, "w", encoding="utf-8", newline="\n") as fh:
                fh.write("# Script commands this build has no body for\n\n")
                fh.write("Generated by `utils/check_cmd_methods.py --file`. The opcode\n")
                fh.write("switch is gone: a command is a method on a module. A name\n")
                fh.write("listed here has no method and never had a switch body that\n")
                fh.write("this build compiled, so calling it raises a Lua error.\n\n")
                fh.write("Most of them are the compiler's own opcodes (GOTO, the\n")
                fh.write("variable-slot arithmetic, IF/WHILE markers) which\n")
                fh.write("`utils/scm2lua.py` writes as Lua and no script calls through\n")
                fh.write("`cmd`. The rest are commands whose behaviour is absent from\n")
                fh.write("this engine (collective peds, weather store, gambling stats)\n")
                fh.write("and were checked against the re3 miami/lcs branches.\n\n")
                for n in dead:
                    if n in lua_cmd:
                        continue
                    fh.write("- `%s` (`%s.%s`)\n" % (n, named[n][0], named[n][1]))
            print("\nwrote " + out)


if __name__ == "__main__":
    main()
