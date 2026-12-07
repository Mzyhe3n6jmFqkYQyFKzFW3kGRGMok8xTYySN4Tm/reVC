#!/usr/bin/env python3
"""Generate the module names for the opcode table, and the Lua Cmd wrappers.

Every opcode needs a home in the engine API: a module (peds, vehicles, player,
...) and a method on it. Cmd.NAME is a Lua function that calls that method, so
the cmd table itself is pure Lua and no script reaches the opcode bridge
directly.

This script writes:

  src/script/OpcodeModules.inc     one { module, method } per opcode, in the
                                   table's order, read by LuaOpcodes.cpp
  gamefiles/scripts/core/cmd/NNN_MMM.lua
                                   cmd.NAME wrappers for one block of ids

An opcode whose Lua implementation is written by hand keeps the hand-written
function: the generated wrapper only defines the name when it is still nil.

The mapping is a starting point, not law. Moving an opcode to a better module
or a better name is an edit to the rules here and a regeneration; writing its
body in Lua is an edit to the generated file, and the C++ function behind it is
then unused.
"""
import collections
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INC = os.path.join(ROOT, "src", "script", "OpcodeTable.inc")

OPCODE_RE = re.compile(
    r'\{\s*COMMAND_([A-Z0-9_]+),\s*"([A-Z0-9_]+)",\s*(true|false),\s*\{([^}]*)\},\s*\{([^}]*)\}\s*\}'
)

# module, pattern on the opcode name, the module's own words to drop
RULES = [
    ("radar",     r'(^|_)(BLIP|RADAR)(_|$)', ["BLIP", "RADAR"]),
    ("objects",   r'(^|_)(OBJECT|DUMMY)(_|$)', ["OBJECT", "DUMMY"]),
    ("player",    r'(^|_)(PLAYER)(_|$)', ["PLAYER"]),
    ("peds",      r'(^|_)(CHAR|PED|COP|GANG)(_|$)', ["CHAR", "PED"]),
    ("vehicles",  r'(^|_)(CAR|BOAT|BIKE|HELI|PLANE|TRAIN|VEHICLE|SUBMARINE|TYRE|WHEEL)(_|$)', ["CAR", "BOAT", "BIKE", "HELI", "PLANE", "TRAIN", "VEHICLE", "SUBMARINE", "TYRE", "WHEEL"]),
    ("weapons",   r'(WEAPON|AMMO|TARGET|AIM|SHOOT)', ["WEAPON"]),
    ("input",     r'(BUTTON|KEY|PAD|MOUSE|JOYSTICK)', []),
    ("fx",        r'(PARTICLE|EXPLOSION|SMOKE|FIRE|SPARK|CORONA|SHADOW|TRAIL|LIGHT)', []),
    ("messages",  r'(PRINT|TEXT|MESSAGE|SUBTITLE|HELP|CLEAR_PRINTS)', ["TEXT", "MESSAGE", "SUBTITLE"]),
    ("audio",     r'(AUDIO|SOUND|MUSIC|RADIO|SPEECH|BEAT)', ["AUDIO", "SOUND", "MUSIC"]),
    ("cutscene",  r'(CUTSCENE|ANIM|SCROLL|FADE|WIDESCREEN)', ["CUTSCENE"]),
    ("camera",    r'(^|_)(CAMERA|CAM)(_|$)', ["CAMERA", "CAM"]),
    ("streaming", r'(MODEL|STREAMING|SCENE|TXD|SPRITE|IPL|LOD)', ["MODEL"]),
    ("clock",     r'(TIME_OF_DAY|CLOCK|WEATHER)', ["CLOCK"]),
    ("stats",     r'(STAT|SCORE|MONEY)', ["STAT"]),
    ("pickups",   r'(PICKUP|COLLECT)', ["PICKUP"]),
    ("game",      r'(^(SIN|COS|SQRT|ABS|GET_DISTANCE|GET_ANGLE|GENERATE_RANDOM|COMPARE)|GAME|WANTED|TIMER)', []),
    ("world",     r'(ZONE|AREA|INTERIOR|GARAGE|BUILDING|COLLISION|GROUND|PATH|SCM)', []),
]

# words that say nothing once the module's own word is gone
FILLER = {"FOR", "TO", "FROM", "OF", "THE", "A", "IN", "ON", "AT", "WITH", "BY"}

# what each generated Lua block is called (ids / 100, matching the C++ switch)
BLOCK = 100


def split_words(name):
    return [w for w in name.split("_") if w]


def camel(words):
    out = []
    for i, w in enumerate(words):
        lw = w.lower()
        out.append(lw if i == 0 else lw[:1].upper() + lw[1:])
    return "".join(out)


def assign(name):
    for module, pattern, own in RULES:
        if re.search(pattern, name):
            return module, own
    return "script", []


def method_name(name, own):
    words = split_words(name)
    kept = [w for w in words if w not in own]
    while len(kept) > 1 and kept[-1] in FILLER:
        kept.pop()
    if not kept:
        kept = words
    return camel(kept)


def main():
    src = open(INC, encoding="utf-8", errors="replace").read()
    ops = [
        dict(enum=m.group(1), name=m.group(2), cond=m.group(3) == "true")
        for m in OPCODE_RE.finditer(src)
    ]
    if not ops:
        raise SystemExit("no opcodes found in %s" % INC)

    # names a module already has by hand must not be taken by a generated
    # method: the generated one would quietly replace a real implementation
    reserved = collections.defaultdict(set)
    lua_sources = {
        "LuaPeds.cpp": "peds",
        "LuaVehicles.cpp": "vehicles",
        "LuaObjects.cpp": "objects",
        "LuaRadar.cpp": "radar",
        "LuaMessages.cpp": "messages",
        "LuaAudio.cpp": "audio",
        "LuaPlayer.cpp": "player",
        "LuaStats.cpp": "stats",
        "LuaStreaming.cpp": "streaming",
        "LuaScript.cpp": "script",
        "LuaMissions.cpp": "missions",
        "LuaPickups.cpp": "pickups",
        "LuaPlayback.cpp": "playback",
        "LuaClock.cpp": "clock",
    }
    for fname, module in lua_sources.items():
        path = os.path.join(ROOT, "src", "script", fname)
        if not os.path.exists(path):
            continue
        text = open(path, encoding="utf-8", errors="replace").read()
        reserved[module].update(re.findall(r'\{\s*"([A-Za-z0-9_]+)"\s*,', text))

    used = collections.defaultdict(set)
    mods = {}
    for op in ops:
        module, own = assign(op["name"])
        name = method_name(op["name"], own)
        if name in used[module] or name in reserved[module]:
            name = camel(split_words(op["name"]))
        if name in used[module]:
            name = camel(split_words(op["name"])) + "Op"
        used[module].add(name)
        mods[op["name"]] = (module, name)

    inc = os.path.join(ROOT, "src", "script", "OpcodeModules.inc")
    with open(inc, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Generated by utils/gen_cmd_modules.py from OpcodeTable.inc.\n")
        f.write("// One { module, method } per opcode, in the table's order. The\n")
        f.write("// engine makes module.method a function that runs the opcode, and\n")
        f.write("// scripts/core/cmd/*.lua wraps it as Cmd.NAME.\n")
        for op in ops:
            module, name = mods[op["name"]]
            f.write('\t{ "%s", "%s" },\n' % (module, name))

    # The opcode's number is its place in the enum, and the table is not a
    # complete copy of the enum: read the number from the header.
    header = open(os.path.join(ROOT, "src", "control", "ScriptCommands.h"),
                  encoding="utf-8", errors="replace").read()
    enum_index = {}
    for i, m in enumerate(re.finditer(r'\b(COMMAND_[A-Z0-9_]+)\b', header)):
        enum_index.setdefault(m.group(1), i)
    for op in ops:
        op["id"] = enum_index.get("COMMAND_" + op["enum"], 0xFFFF)
    if any(op["id"] == 0xFFFF for op in ops):
        raise SystemExit("some opcodes are not in ScriptCommands.h")

    out_dir = os.path.join(ROOT, "gamefiles", "scripts", "core", "cmd", "generated")
    os.makedirs(out_dir, exist_ok=True)
    # the hand-written bodies live next to the generated ones and take their
    # names: regenerating must never rewrite a body somebody wrote
    hand_dir = os.path.join(ROOT, "gamefiles", "scripts", "core", "cmd")
    os.makedirs(hand_dir, exist_ok=True)
    # remove stale blocks so a renamed/removed range cannot linger
    for name in os.listdir(out_dir):
        if re.fullmatch(r"\d{4}_\d{4}\.lua", name):
            os.remove(os.path.join(out_dir, name))

    written = 0
    for block_start in range(0, 1500, BLOCK):
        entries = [op for op in ops if block_start <= op["id"] < block_start + BLOCK]
        if not entries:
            continue
        block_name = "%04d_%04d" % (block_start, block_start + BLOCK - 1)
        path = os.path.join(out_dir, block_name + ".lua")
        hand = os.path.join(hand_dir, block_name + ".lua")
        if not os.path.exists(hand):
            with open(hand, "w", encoding="utf-8", newline="\r\n") as h:
                h.write("-- Cmd: opcodes %d..%d, written by hand.\n" % (block_start, block_start + BLOCK - 1))
                h.write("--\n")
                h.write("-- A function here takes the name over from the generated wrapper\n")
                h.write("-- (core/cmd/generated/%s.lua) and is loaded after it.\n" % block_name)
                h.write("-- The generated file calls the module method, this file says what the\n")
                h.write("-- command is: a few lines of arithmetic, or a shorter call.\n\n")
                h.write("return true\n")
        with open(path, "w", encoding="utf-8", newline="\r\n") as f:
            f.write("-- Cmd: opcodes %d..%d.\n" % (block_start, block_start + BLOCK - 1))
            f.write("--\n")
            f.write("-- Generated by utils/gen_cmd_modules.py. Each function is the Lua\n")
            f.write("-- name of one opcode and calls the module method behind it. A body\n")
            f.write("-- that Lua can write itself belongs in core/cmd/%s.lua, which is\n" % block_name)
            f.write("-- loaded after this file and keeps the name.\n\n")
            for op in entries:
                module, name = mods[op["name"]]
                f.write("if cmd.%s == nil then\n" % op["name"])
                f.write("    function cmd.%s(...)\n" % op["name"])
                f.write('        return %s["%s"](...)\n' % (module, name))
                f.write("    end\n")
                f.write("end\n\n")
            f.write("return true\n")
        written += 1

    print("opcodes %d, modules %d, cmd blocks %d" % (len(ops), len(used), written))


if __name__ == "__main__":
    main()
