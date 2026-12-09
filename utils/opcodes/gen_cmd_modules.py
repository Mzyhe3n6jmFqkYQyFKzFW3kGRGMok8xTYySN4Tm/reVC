#!/usr/bin/env python3
"""Generate the module names for the opcode table, and the Lua Cmd wrappers.

Every opcode needs a home in the engine API: a module (peds, vehicles, player,
... ) and a method on it. Cmd.NAME is a Lua function that calls that method, so
the cmd table itself is pure Lua and no script reaches the opcode bridge
directly.

This script writes:

  gamefiles/scripts/core/cmd/builtin.lua
                                   name, module, method for every opcode;
                                   core/cmd.lua turns each into Cmd.NAME

It reads the command dictionary next to it (OpcodeTable.inc, generated from
OpcodeTable.def by gen_opcodes.py); nothing in src/ includes either file, and
utils/check_cmd_methods.py is the other reader.

An opcode whose Lua implementation is written by hand keeps the hand-written
function: the body loads after the table and takes the name over.

The mapping is a starting point, not law. Moving an opcode to a better module
or a better name is an edit to the rules here and a regeneration; writing its
body in Lua is an edit to the generated file, and the method behind it is then
unused.
"""
import collections
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
INC = os.path.join(HERE, "OpcodeTable.inc")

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

    # A name a module already has by hand is not a collision: the engine adds
    # a generated method only when the name is still missing, so a module that
    # implements peds.isDead gets to keep it and Cmd calls the real one.
    used = collections.defaultdict(set)
    mods = {}
    for op in ops:
        module, own = assign(op["name"])
        name = method_name(op["name"], own)
        if name in used[module]:
            name = camel(split_words(op["name"]))
        if name in used[module]:
            name = camel(split_words(op["name"])) + "Op"
        used[module].add(name)
        mods[op["name"]] = (module, name)

    # The opcode's number is its place in the enum, and the table is not a
    # complete copy of the enum: read the number from the header.
    # The opcode's number is the number the game gives it, and the enum in
    # ScriptCommands.h is not the whole story: it has #ifdef arms (the ginput
    # commands) that the build drops, so counting names shifts every id after
    # them. utils/opcodes.txt is the table the game itself dumped, id and name
    # per line; use it, and fall back to the enum only when it is missing.
    numbers = {}
    numbers_path = os.path.join(ROOT, "utils", "opcodes.txt")
    if os.path.exists(numbers_path):
        for line in open(numbers_path, encoding="utf-8", errors="replace"):
            parts = line.split()
            if len(parts) >= 3 and parts[1].isupper():
                try:
                    numbers[parts[1]] = int(parts[0])
                except ValueError:
                    pass
    for op in ops:
        op["id"] = numbers.get(op["name"], -1)
    if any(op["id"] < 0 for op in ops):
        raise SystemExit("opcodes.txt does not name every opcode; regenerate it "
                         "with the game's `opcodes` command")

    out_dir = os.path.join(ROOT, "gamefiles", "scripts", "core", "cmd", "generated")
    os.makedirs(out_dir, exist_ok=True)
    # the generated folder is ours: remove whatever a previous run wrote, so a
    # renamed or removed module cannot linger
    for name in os.listdir(out_dir):
        if name.endswith(".lua"):
            os.remove(os.path.join(out_dir, name))
    if not os.listdir(out_dir):
        os.rmdir(out_dir)

    # One table, not one file per module: an entry is the five words that name
    # the command and the method it calls, and core/cmd.lua turns it into
    # Cmd.NAME. The bodies that Lua writes itself live in core/cmd/<module>.lua
    # and load after this, so they keep the name.
    table = os.path.join(ROOT, "gamefiles", "scripts", "core", "cmd", "builtin.lua")
    with open(table, "w", encoding="utf-8", newline="\r\n") as f:
        f.write("-- Generated by utils/opcodes/gen_cmd_modules.py from the opcode\n")
        f.write("-- dictionary next to it. Do not edit: run the script again instead.\n")
        f.write("--\n")
        f.write("-- One { name, module, method } per opcode whose body is a method on a\n")
        f.write("-- module. core/cmd.lua turns each into Cmd.NAME; a body in\n")
        f.write("-- core/cmd/<module>.lua loads after it and keeps the name.\n")
        f.write("return {\n")
        for op in ops:
            module, method = mods[op["name"]]
            f.write('    { "%s", "%s", "%s" },\n' % (op["name"], module, method))
        f.write("}\n")

    print("opcodes %d, modules %d, one table of %d"
          % (len(ops), len(used), len(ops)))


if __name__ == "__main__":
    main()
