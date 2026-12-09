# scm2lua: reads a GTA VC script (main.scm) and writes Lua that calls the
# cmd.* functions the engine registers.
#
#   python Utils/scm2lua.py data/main.scm > main.lua
#   python Utils/scm2lua.py data/main.scm --dump        # the decoded commands
#
# The layout of the file, as src/control/Script5.cpp reads it (all little
# endian). The game starts at offset 0 and jumps from block to block, so the
# real main script is not at 0; the jumps have to be followed to find it.
#
#   0            word 0x0002 (GOTO), byte 1 (an int32 follows), dword -> varSpace
#   varSpace     word 0x0002, byte 1, dword -> multiScriptTable
#   varSpace+8   word: used models, then 24 bytes each
#   table+8      dword main script size, dword largest mission, word missions,
#                word exclusive, then that many dword offsets (the missions)
#   main         the main script, ending where the main script size ends
#   missions     each offset starts a mission script, named after its offset
#
# The opcode numbers are the compiler's, so the names come from the table the
# game writes (Utils/opcodes.txt, `opcodes` in the test bridge):
#
#   84 GET_PLAYER_COORDINATES 0 int | float float float
#
# i.e. id, name, is a condition, inputs | results.
#
# The output is straight-line Lua with labels and goto, not a reconstruction of
# the original if/while: an scm jump becomes a jump, a condition becomes
# `if not (cond) then goto L end`. Locals become a Lua table (l); a global is a
# slot in the game's variable space (core/vars.lua), because a mission has to see
# what the main script put there.
#
# --sections writes every script in the file into one folder: the main script,
# the missions in the table, and the threads the code starts by offset. A
# START_NEW_SCRIPT or LAUNCH_MISSION becomes script.start("missions/<file>"),
# and a mission table index becomes the file at that offset.

import argparse
import os
import re
import struct
import sys

KEY_LENGTH = 8

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = os.path.join(ROOT, "Utils", "opcodes.txt")

ARG_INT32, ARG_GLOBAL, ARG_LOCAL, ARG_INT8, ARG_INT16, ARG_FLOAT = range(1, 7)

OP_NONE, OP_INT, OP_FLOAT, OP_STRING, OP_LABEL, OP_BOOL, OP_PED, \
    OP_VEHICLE, OP_OBJECT, OP_ANDOR = range(10)

# commands whose jump ends a block of conditions
GOTO = 2
GOTO_IF_FALSE = 77
ANDOR = 214



class Opcode:
    def __init__(self, number, name, cond, inputs, outputs):
        self.number = number
        self.name = name
        self.cond = cond
        self.inputs = inputs
        self.outputs = outputs


def load_opcodes():
    by_id = {}
    with open(TABLE, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            left, _, right = line.partition("|")
            parts = left.split()
            number = int(parts[0])
            name = parts[1]
            cond = parts[2] == "1"
            inputs = [{"int": OP_INT, "float": OP_FLOAT, "string": OP_STRING,
                       "label": OP_LABEL, "bool": OP_BOOL, "ped": OP_PED,
                       "vehicle": OP_VEHICLE, "object": OP_OBJECT,
                       "andor": OP_ANDOR}.get(t, OP_INT) for t in parts[3:]]
            outputs = [{"int": OP_INT, "float": OP_FLOAT, "string": OP_STRING,
                        "label": OP_LABEL, "bool": OP_BOOL, "ped": OP_PED,
                        "vehicle": OP_VEHICLE, "object": OP_OBJECT,
                        "andor": OP_ANDOR}.get(t, OP_INT) for t in right.split()]
            by_id[number] = Opcode(number, name, cond, inputs, outputs)
    return by_id


def script_start(data):
    """Where the main script's code starts: the game reaches it by jumping."""
    at = 0
    for _ in range(16):
        if struct.unpack_from("<H", data, at)[0] != GOTO:
            break
        target = struct.unpack_from("<i", data, at + 3)[0]
        if target <= at:
            break
        at = target
    return at


def read_header(data):
    header = {}
    header["var_space"] = struct.unpack_from("<I", data, 3)[0]
    table = struct.unpack_from("<I", data, header["var_space"] + 3)[0]
    header["table"] = table
    main_size, largest, missions, exclusive = struct.unpack_from("<IIHH", data, table + 8)
    header["main_start"] = script_start(data)
    header["main_end"] = main_size
    header["largest_mission"] = largest
    header["missions"] = missions
    header["exclusive"] = exclusive
    header["scripts"] = list(struct.unpack_from("<%dI" % missions, data, table + 20))
    return header


def read_arg(data, at):
    kind = data[at]
    at += 1
    if kind == ARG_INT32:
        return ("int", struct.unpack_from("<i", data, at)[0]), at + 4
    if kind == ARG_GLOBAL:
        return ("global", struct.unpack_from("<H", data, at)[0]), at + 2
    if kind == ARG_LOCAL:
        return ("local", struct.unpack_from("<H", data, at)[0]), at + 2
    if kind == ARG_INT8:
        return ("int", struct.unpack_from("<b", data, at)[0]), at + 1
    if kind == ARG_INT16:
        return ("int", struct.unpack_from("<h", data, at)[0]), at + 2
    if kind == ARG_FLOAT:
        return ("float", struct.unpack_from("<f", data, at)[0]), at + 4
    # not an argument we know: the rest of the command cannot be read
    return ("?", kind), at + 1


def decode(data, start, end, opcodes):
    """The commands, in order, with their arguments."""
    commands = []
    at = start
    while at + 2 <= end:
        offset = at
        opcode = struct.unpack_from("<H", data, at)[0]
        at += 2
        negate = (opcode & 0x8000) != 0
        number = opcode & 0x7FFF
        info = opcodes.get(number)
        args = []
        if info is None:
            commands.append({"offset": offset, "opcode": number, "info": None,
                             "args": [], "negate": negate, "next": at})
            break

        for index, kind in enumerate(info.inputs):
            if kind == OP_STRING:
                raw = data[at:at + KEY_LENGTH]
                at += KEY_LENGTH
                args.append(("string", raw.split(b"\0")[0].decode("latin-1")))
            else:
                arg, at = read_arg(data, at)
                args.append(arg)

        # A mission script is loaded at the mission area and its own labels are
        # negative offsets from there (script.cpp: SetIP(SIZE_MAIN_SCRIPT - t)),
        # so a negative jump target is relative to the start of the section.
        if info.name in ("GOTO", "GOTO_IF_FALSE", "GOSUB") and args \
                and args[0][0] == "int" and args[0][1] < 0:
            args[0] = ("int", start + abs(args[0][1]))

        # START_NEW_SCRIPT passes the new script's arguments as a list that
        # ends with a zero type byte (script.cpp reads it a byte at a time until
        # ARGUMENT_END). GOSUB does not: it only jumps.
        if info.name == "START_NEW_SCRIPT":
            while at < end and data[at] != 0:
                _, at = read_arg(data, at)
            at += 1

        # results come after the inputs, as variable slots; cmd.* returns them
        # instead, so only their names are kept
        outs = []
        for _ in info.outputs:
            out, at = read_arg(data, at)
            outs.append(out)

        commands.append({"offset": offset, "opcode": number, "info": info,
                         "args": args, "outs": outs, "negate": negate, "next": at})
    return commands


def number(value):
    if isinstance(value, float):
        text = "%.6g" % value
        if "." not in text and "e" not in text and "inf" not in text:
            text += ".0"
        return text
    return str(value)


def is_float(value):
    return isinstance(value, float)


def arg_text(arg, expected):
    kind, value = arg
    if kind == "string":
        return '"%s"' % value.replace("\\", "\\\\").replace('"', '\\"')
    if kind == "global":
        # a slot is an int or the bits of a float, and the opcode says which
        return "vars.%s(%d)" % ("float" if expected == OP_FLOAT else "int", value)
    if kind == "local":
        return "l[%d]" % value
    if kind == "float" or expected == OP_FLOAT:
        return number(float(value))
    return number(value)


# The opcodes that are not engine calls at all: they are how the byte code
# writes a variable, does arithmetic or compares. A Lua script writes those
# directly, so they never reach cmd.*.
ASSIGN = {
    "SET_VAR_INT": "vars.setInt(%d, %s)",
    "SET_VAR_FLOAT": "vars.setFloat(%d, %s)",
    "SET_LVAR_INT": "l[%d] = %s",
    "SET_LVAR_FLOAT": "l[%d] = %s",
    # the same assignment, with the slot spelled as a variable argument
    "SET_VAR_INT_TO_CONSTANT": "vars.setInt(%d, %s)",
    "SET_VAR_FLOAT_TO_CONSTANT": "vars.setFloat(%d, %s)",
    "SET_LVAR_INT_TO_CONSTANT": "l[%d] = %s",
    "SET_LVAR_FLOAT_TO_CONSTANT": "l[%d] = %s",
    "ADD_VAL_TO_INT_VAR": "vars.setInt(%d, vars.int(%d) + %s)",
    "ADD_VAL_TO_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) + %s)",
    "ADD_VAL_TO_INT_LVAR": "l[%d] = l[%d] + %s",
    "ADD_VAL_TO_FLOAT_LVAR": "l[%d] = l[%d] + %s",
    "ADD_INT_VAR_TO_INT_VAR": "vars.setInt(%d, vars.int(%d) + %s)",
    "ADD_FLOAT_VAR_TO_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) + %s)",
    "ADD_TIMED_VAL_TO_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) + %s * game.timeStep())",
    "SUB_VAL_FROM_INT_VAR": "vars.setInt(%d, vars.int(%d) - %s)",
    "SUB_VAL_FROM_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) - %s)",
    "SUB_VAL_FROM_INT_LVAR": "l[%d] = l[%d] - %s",
    "SUB_VAL_FROM_FLOAT_LVAR": "l[%d] = l[%d] - %s",
    "SUB_INT_VAR_FROM_INT_VAR": "vars.setInt(%d, vars.int(%d) - %s)",
    "SUB_FLOAT_VAR_FROM_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) - %s)",
    "SUB_FLOAT_LVAR_FROM_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) - %s)",
    "SUB_TIMED_VAL_FROM_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) - %s * game.timeStep())",
    "MULT_INT_VAR_BY_VAL": "vars.setInt(%d, vars.int(%d) * %s)",
    "MULT_FLOAT_VAR_BY_VAL": "vars.setFloat(%d, vars.float(%d) * %s)",
    "MULT_INT_LVAR_BY_VAL": "l[%d] = l[%d] * %s",
    "MULT_FLOAT_LVAR_BY_VAL": "l[%d] = l[%d] * %s",
    "MULT_INT_VAR_BY_INT_VAR": "vars.setInt(%d, vars.int(%d) * %s)",
    "MULT_FLOAT_VAR_BY_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) * %s)",
    "DIV_INT_VAR_BY_VAL": "vars.setInt(%d, vars.int(%d) / %s)",
    "DIV_FLOAT_VAR_BY_VAL": "vars.setFloat(%d, vars.float(%d) / %s)",
    "DIV_INT_LVAR_BY_VAL": "l[%d] = l[%d] / %s",
    "DIV_FLOAT_LVAR_BY_VAL": "l[%d] = l[%d] / %s",
    "DIV_INT_VAR_BY_INT_VAR": "vars.setInt(%d, vars.int(%d) / %s)",
    "DIV_FLOAT_VAR_BY_FLOAT_VAR": "vars.setFloat(%d, vars.float(%d) / %s)",
    "DIV_FLOAT_LVAR_BY_FLOAT_VAR": "l[%d] = l[%d] / %s",
    # cset: the value changes type on the way into the slot
    "CSET_VAR_INT_TO_VAR_FLOAT": "vars.setInt(%d, %s)",
    "CSET_VAR_FLOAT_TO_VAR_INT": "vars.setFloat(%d, %s)",
}

COMPARE = {
    "GREATER_THAN": ">",
    "GREATER_OR_EQUAL_TO": ">=",
    "LESS_THAN": "<",
    "LESS_OR_EQUAL_TO": "<=",
    "EQUAL_TO": "==",
    "NOT_EQUAL_TO": "~=",
}

# SET_VAR_FLOAT_TO_VAR_FLOAT and the rest of that family: one variable takes
# the value of another.
SET_FROM = re.compile(r"SET_(VAR|LVAR)_(?:INT|FLOAT)_TO_(VAR|LVAR)_(?:INT|FLOAT)$")

COMPARE_NAME = re.compile(
    r"IS_(?:INT|FLOAT)_(VAR|LVAR)_(GREATER_THAN|GREATER_OR_EQUAL_TO|LESS_THAN|"
    r"LESS_OR_EQUAL_TO|NOT_EQUAL_TO|EQUAL_TO)_(NUMBER|CONSTANT|INT_VAR|INT_LVAR|FLOAT_VAR|FLOAT_LVAR)")

# the constant on the left: IS_NUMBER_GREATER_THAN_INT_VAR etc.
NUMBER_COMPARE_NAME = re.compile(
    r"IS_NUMBER_(GREATER_THAN|GREATER_OR_EQUAL_TO)_(INT|FLOAT)_(VAR|LVAR)$")

# The byte code spells the variable slot itself as the first argument for these
# (the on-screen timer and counter commands). A cmd call passes the slot number,
# not the value the slot holds.
SLOT_FIRST = frozenset((
    "DISPLAY_ONSCREEN_TIMER",
    "DISPLAY_ONSCREEN_TIMER_WITH_STRING",
    "DISPLAY_ONSCREEN_COUNTER",
    "DISPLAY_ONSCREEN_COUNTER_WITH_STRING",
    "DISPLAY_NTH_ONSCREEN_COUNTER",
    "DISPLAY_NTH_ONSCREEN_COUNTER_WITH_STRING",
    "CLEAR_ONSCREEN_TIMER",
    "CLEAR_ONSCREEN_COUNTER",
    # the mission flag's slot is spelled the same way
    "DECLARE_MISSION_FLAG",
))


def variable(kind, value, is_float=False):
    """Read a variable slot: the game space for a global, a Lua table locally."""
    if kind == "local":
        return "l[%d]" % value
    return "vars.%s(%d)" % ("float" if is_float else "int", value)


def variable_set(kind, value, is_float=False):
    """Start of a write to a slot; the caller adds the value and the bracket."""
    if kind == "local":
        return "l[%d] = " % value
    return "vars.%s(%d, " % ("setFloat" if is_float else "setInt", value) + "%s)"


def write_slot(kind, index, is_float, value):
    """A command's result going into its slot: a local, or the shared space."""
    if kind == "local":
        return "l[%d] = %s" % (index, value)
    return "vars.%s(%d, %s)" % ("setFloat" if is_float else "setInt", index, value)


def compare(info, args):
    """IS_x_y_z as a Lua expression, or None when it is not a comparison."""
    # IS_NUMBER_GREATER_THAN_INT_VAR: the number is the first argument
    match = NUMBER_COMPARE_NAME.match(info.name)
    if match:
        op, kind, where = match.groups()
        is_float = kind == "FLOAT"
        value = number(args[0][1])
        # the name says VAR or LVAR, but the byte code decides: TIMERB is a
        # local even though it is compared with the VAR form of the command
        var = variable(args[1][0], args[1][1], is_float)
        return "%s %s %s" % (value, COMPARE[op], var)

    match = COMPARE_NAME.match(info.name)
    if not match:
        return None
    left_kind, op, right = match.groups()

    left = args[0]
    right_arg = args[1] if len(args) > 1 else ("int", 0)

    is_float = info.name.startswith("IS_FLOAT")
    lhs = variable(left[0], left[1], is_float)
    if right in ("NUMBER", "CONSTANT"):
        rhs = number(right_arg[1])
    else:
        rhs = variable(right_arg[0], right_arg[1], is_float)

    return "%s %s %s" % (lhs, COMPARE[op], rhs)


def section_file(offset, main_start, mission_offsets):
    """The file a section is written to: the main script, a table mission, or a
    script the main block starts by offset."""
    if offset == main_start:
        return "main.lua"
    if offset in mission_offsets:
        return "mission_%d.lua" % offset
    return "script_%d.lua" % offset


def section_starts(data, header, opcodes):
    """Every offset a script starts at.

    The main script, the missions in the table, and the scripts the code starts
    by offset (START_NEW_SCRIPT and LAUNCH_MISSION). A target found inside a
    section splits it, and the new section can start more scripts, so this runs
    until nothing new turns up.
    """
    main = header["main_start"]
    starts = set([main] + [o for o in header["scripts"] if o])
    while True:
        added = False
        ordered = sorted(starts)
        for index, start in enumerate(ordered):
            end = ordered[index + 1] if index + 1 < len(ordered) else len(data)
            for command in decode(data, start, end, opcodes):
                info = command["info"]
                if info is None or info.name not in ("START_NEW_SCRIPT", "LAUNCH_MISSION"):
                    continue
                if not command["args"]:
                    continue
                target = command["args"][0][1]
                if main <= target < len(data) and target not in starts:
                    starts.add(target)
                    added = True
        if not added:
            return sorted(starts)


def section_ranges(data, header, opcodes):
    starts = section_starts(data, header, opcodes)
    ranges = []
    for index, start in enumerate(starts):
        end = starts[index + 1] if index + 1 < len(starts) else len(data)
        ranges.append((start, end))
    return ranges


def decode_ranges(data, ranges, opcodes):
    """The whole file as one command list, decoded a section at a time.

    A mission's jumps are relative to the start of the mission, so a range has
    to be decoded from its own start; the results are then put in file order so
    a GOSUB can find a subroutine that lives in another section.
    """
    commands = []
    for start, end in ranges:
        commands.extend(decode(data, start, end, opcodes))
    return commands



MAX_GOSUB_DEPTH = 16      # a script never nests further; the limit stops a loop
MAX_GOSUB_COPIES = 20000  # a pathological file can still be read, just not copied


def emit_block(commands, index_of, start, end, out, name,
               suffix="", ret_label=None, depth=0, stack=(), section_end=None):
    """Emit commands[start:end] with the whole translation.

    The main body and a copied subroutine differ only in their labels (a copy
    gets a suffix so two copies can share an offset) and in what RETURN means,
    so they go through the same code. A GOSUB is copied out of line, one copy
    per call site, which is what gives RETURN a place to go back to.

    A subroutine may call another one, so a copy is emitted like any other
    body, with its own copies inside it. Dropping those inner calls is what
    made a converted script spin: the body that held the WAIT was gone, and
    the loop around it had nothing left to yield.
    """
    if section_end is None:
        section_end = end

    targets = set()
    for i in range(start, end):
        command = commands[i]
        info = command["info"]
        if info is None:
            continue
        if command["opcode"] in (GOTO, GOTO_IF_FALSE) and command["args"]:
            targets.add(command["args"][0][1])
        elif info.name == "GOSUB" and command["args"]:
            targets.add(command["args"][0][1])

    def label(offset):
        if start <= index_of.get(offset, -1) < end:
            return "L%d%s" % (offset, suffix)
        return "L%d" % offset

    pending = []

    def args_text(command, info):
        args = [arg_text(a, info.inputs[k] if k < len(info.inputs) else OP_INT)
                for k, a in enumerate(command["args"])]
        if info.name in SLOT_FIRST and command["args"]:
            args[0] = str(command["args"][0][1])
        return args

    def call_text(command, info):
        return "cmd.%s(%s)" % (info.name, ", ".join(args_text(command, info)))

    def condition_text(command, info):
        expr = compare(info, command["args"]) or call_text(command, info)
        if command["negate"]:
            expr = "not (%s)" % expr
        return expr

    # ANDOR comes before the conditions it combines, not after them: the count
    # is how many conditions follow (1..8 = and, 21..28 = or, 0 = a single
    # condition). Read the whole group here, so the conditions are written as
    # one Lua expression instead of being dropped or taken one at a time.
    group_of = {}
    members = set()

    def parse_condition(i):
        command = commands[i]
        info = command["info"]
        if info is None:
            return "true", i + 1
        if command["opcode"] == ANDOR:
            # The count is how many conditions follow, minus one: the engine
            # starts at the value, then counts down to 1 on the last one.
            count = command["args"][0][1] if command["args"] else 0
            if 1 <= count <= 8:
                joiner, n = " and ", count + 1
            elif 21 <= count <= 28:
                joiner, n = " or ", count - 19
            else:
                return "true", i + 1
            parts = []
            j = i + 1
            for _ in range(n):
                if j >= end or commands[j]["info"] is None:
                    break
                if not commands[j]["info"].cond and commands[j]["opcode"] != ANDOR:
                    break
                expr, j = parse_condition(j)
                parts.append(expr)
            if not parts:
                return "true", i + 1
            members.update(range(i + 1, j))
            group_of[i] = "(" + joiner.join(parts) + ")"
            return group_of[i], j
        if info.cond:
            return condition_text(command, info), i + 1
        return "true", i + 1

    i = start
    while i < end:
        if commands[i]["opcode"] == ANDOR and i not in members:
            i = parse_condition(i)[1]
            continue
        i += 1

    for i in range(start, end):
        command = commands[i]
        info = command["info"]
        if i in members:
            continue
        if info is None:
            out.append("-- unknown opcode %d at %d" % (command["opcode"], command["offset"]))
            break

        if command["offset"] in targets:
            out.append("")
            out.append("::%s::" % label(command["offset"]))

        call = call_text(command, info)

        if command["opcode"] == GOTO:
            out.append("goto %s" % label(command["args"][0][1]))
            continue

        if command["opcode"] == GOTO_IF_FALSE:
            expr = pending.pop() if pending else "true"
            out.append("if not (%s) then goto %s end" % (expr, label(command["args"][0][1])))
            continue

        if command["opcode"] == ANDOR:
            expr = group_of.get(i)
            if expr is not None:
                pending.append(expr)
            continue

        if info.name == "RETURN":
            out.append("goto %s" % ret_label if ret_label else "do return end")
            continue

        if info.name == "GOSUB" and command["args"]:
            target = command["args"][0][1]
            sub_start = index_of.get(target)
            if sub_start is None:
                out.append("-- GOSUB %d: not copied here" % target)
                continue
            if target in stack:
                out.append("-- GOSUB %d: recursive, not copied here" % target)
                continue
            if depth >= MAX_GOSUB_DEPTH:
                out.append("-- GOSUB %d: nested too deep, not copied here" % target)
                continue
            if emit_block.calls >= MAX_GOSUB_COPIES:
                out.append("-- GOSUB %d: too many copies, not copied here" % target)
                continue
            # A subroutine does not end at its first RETURN: the pass and fail
            # blocks after it are reached by jumps from inside it, and a RETURN
            # there has to come back to this call. Start at the first RETURN,
            # then take every jump target inside the section that the copy can
            # reach, and the block that target starts (up to its own RETURN), so
            # the whole body is copied and every exit returns here.
            sub_end = None
            for j in range(sub_start, section_end):
                if commands[j]["info"] and commands[j]["info"].name == "RETURN":
                    sub_end = j
                    break
            if sub_end is None:
                out.append("-- GOSUB %d: no RETURN" % target)
                continue

            def block_end(after):
                for j in range(after, section_end):
                    if commands[j]["info"] and commands[j]["info"].name == "RETURN":
                        return j
                return section_end - 1

            expanded = True
            while expanded:
                expanded = False
                for j in range(sub_start, min(sub_end + 1, section_end)):
                    entry = commands[j]
                    if entry["info"] is None or not entry["args"]:
                        continue
                    if entry["opcode"] not in (GOTO, GOTO_IF_FALSE) \
                            and entry["info"].name != "GOSUB":
                        continue
                    jump = index_of.get(entry["args"][0][1])
                    if jump is not None and sub_end < jump < section_end:
                        sub_end = max(sub_end, block_end(jump))
                        expanded = True
            number = emit_block.calls = getattr(emit_block, "calls", 0) + 1
            out.append("goto sub_%d" % number)
            out.append("::ret_%d::" % number)
            deferred.append((number, sub_start, sub_end, stack + (target,), section_end))
            continue

        if info.name in ("TERMINATE_THIS_SCRIPT", "END_THREAD"):
            out.append("do return end")
            continue

        if info.name == "LOAD_AND_LAUNCH_MISSION_INTERNAL" and command["args"]:
            # the argument is an index into the mission table, not an offset
            index = command["args"][0][1]
            if 0 <= index < len(_missions) and _missions[index] in _sections:
                out.append('script.startMission("missions/%s")' % _sections[_missions[index]])
            else:
                out.append("-- LAUNCH MISSION %d: no such mission" % index)
            continue

        if info.name in ("START_NEW_SCRIPT", "LAUNCH_MISSION") and command["args"]:
            target = command["args"][0][1]
            if _sections.get(target):
                # every section is written under scripts/missions/; LAUNCH_MISSION
                # starts a mission script, START_NEW_SCRIPT an ordinary one
                starter = "startMission" if info.name == "LAUNCH_MISSION" else "start"
                out.append('script.%s("missions/%s")' % (starter, _sections[target]))
            else:
                out.append("-- %s %d: not a section of this file" % (info.name, target))
            continue

        # variable writes, arithmetic and comparisons are Lua itself
        if SET_FROM.match(info.name):
            is_float = "FLOAT" in info.name
            dest = command["args"][0]
            src = arg_text(command["args"][1],
                           OP_FLOAT if is_float else OP_INT)
            if dest[0] == "local":
                out.append("l[%d] = %s" % (dest[1], src))
            else:
                out.append("vars.%s(%d, %s)" % (
                    "setFloat" if is_float else "setInt", dest[1], src))
            continue

        if info.name in ASSIGN:
            left = command["args"][0]
            value = arg_text(command["args"][1], info.inputs[1] if len(info.inputs) > 1 else OP_INT)
            index = left[1]
            template = ASSIGN[info.name]
            if template.count("%d") == 2:
                out.append(template % (index, index, value))
            else:
                out.append(template % (index, value))
            continue

        if info.name == "WAIT":
            out.append("wait(%s)" % arg_text(command["args"][0], OP_INT)
                       if command["args"] else "wait(0)")
            continue

        # The random opcodes write their result through a variable slot the
        # engine reads from the byte code, which a cmd call does not have; the
        # table says they return it, so the slot is filled from the result.
        if info.name in ("GENERATE_RANDOM_INT", "GENERATE_RANDOM_FLOAT"):
            if command["outs"]:
                slot, index = command["outs"][0]
                is_float = info.name.endswith("FLOAT")
                # the int form is GetRandomNumberInRange(0, 65535) in the
                # engine, not the bare 0..32767 game.randomInt
                value = ("game.randomFloat()" if is_float
                         else "game.randomIntInRange(0, 65535)")
                out.append(write_slot(slot, index, is_float, value))
            continue

        if info.cond:
            pending.append(condition_text(command, info))
            continue

        if info.outputs:
            if len(command["outs"]) == 1:
                slot, index = command["outs"][0]
                out.append(write_slot(slot, index, info.outputs[0] == OP_FLOAT, call))
            else:
                temp = ["v%d" % n for n in range(len(command["outs"]))]
                out.append("%s = %s" % (", ".join(temp), call))
                for n, (slot, index) in enumerate(command["outs"]):
                    kind = info.outputs[n] if n < len(info.outputs) else OP_INT
                    out.append(write_slot(slot, index, kind == OP_FLOAT, temp[n]))
            continue

        out.append(call)


deferred = []
_sections = {}	# the section offsets and their file names, for START_NEW_SCRIPT
_missions = []	# the mission table (an index, not an offset), in order


def emit(commands, index_of, start, end, name, sections=None, missions=None):
    out = []
    out.append("-- %s, converted from a .scm by utils/scm2lua.py" % name)
    out.append("-- every command is a cmd.* call; labels are the original jumps")
    out.append("-- vars is the variable space shared by every converted script")
    out.append("-- (scripts/core/vars.lua); locals stay private to this file")
    out.append("local vars = require(\"core.vars\")")
    out.append("local l = require(\"core.locals\").new()   -- script locals, 16/17 are TIMERA/TIMERB")
    out.append("")
    out.append("::Lstart::")

    global _sections, _missions
    _sections = sections or {}
    _missions = missions or []

    deferred.clear()
    emit_block.calls = 0
    emit_block(commands, index_of, start, end, out, name, "", None, 0)

    # the copied subroutine bodies, each with its own labels, and the copies of
    # the subroutines they call appended as they are written
    seen = set()
    while deferred:
        number, start, finish, stack, section_end = deferred.pop(0)
        if number in seen:
            continue
        seen.add(number)
        out.append("")
        out.append("::sub_%d::" % number)
        emit_block(commands, index_of, start, finish + 1, out, name,
                   "_c%d" % number, "ret_%d" % number, 1, stack, section_end)

    return "\n".join(out) + "\n"

def main():
    parser = argparse.ArgumentParser(description="Translate a VC script into Lua.")
    parser.add_argument("script")
    parser.add_argument("--dump", action="store_true",
                        help="print the decoded commands instead of Lua")
    parser.add_argument("--output", "-o", default=None)
    parser.add_argument("--all", action="store_true",
                        help="every script section (the main one and the missions)")
    parser.add_argument("--sections", action="store_true",
                        help="with -o: write every section as its own .lua")
    args = parser.parse_args()

    data = open(args.script, "rb").read()
    header = read_header(data)
    opcodes = load_opcodes()

    main_start = header["main_start"]
    main_end = header["main_end"]
    missions = sorted(set(o for o in header["scripts"] if o))
    ranges = section_ranges(data, header, opcodes)
    commands = decode_ranges(data, ranges, opcodes)
    index_of = {c["offset"]: i for i, c in enumerate(commands)}

    def range_end(offset):
        return index_of.get(offset, len(commands))

    if args.all:
        # Every script has to decode, not just the main one.
        failures = 0
        for start, end in ranges:
            section_commands = commands[index_of[start]:range_end(end)]
            starts_here = set(c["offset"] for c in section_commands)
            off = [c for c in section_commands
                   if c["info"] and c["opcode"] in (GOTO, GOTO_IF_FALSE) and c["args"]
                   and c["args"][0][1] < end
                   and c["args"][0][1] not in starts_here]
            unknown = [c for c in section_commands if c["info"] is None]
            if off or unknown:
                failures += 1
                print("section at %d: %d commands, %d off a boundary, %d unknown"
                      % (start, len(section_commands), len(off), len(unknown)),
                      file=sys.stderr)
        print("%d sections, %d commands, %d sections with a problem"
              % (len(ranges), len(commands), failures), file=sys.stderr)
        return

    if args.sections:
        # one file per section: the main script, the missions in the table and
        # the scripts the code starts by offset
        if not args.output:
            print("--sections needs --output (a directory)", file=sys.stderr)
            return
        sections = {}
        for start, _ in ranges:
            sections[start] = section_file(start, main_start, missions)
        os.makedirs(args.output, exist_ok=True)

        for start, end in ranges:
            text = emit(commands, index_of, index_of[start], range_end(end),
                        "%s at %d" % (os.path.basename(args.script), start), sections,
                        header["scripts"])
            path = os.path.join(args.output, sections[start])
            open(path, "w", encoding="utf-8", newline="\n").write(text)
        print("%d sections -> %s" % (len(sections), args.output), file=sys.stderr)
        return

    # the main script only
    commands = commands[index_of[main_start]:range_end(main_end)]
    name = os.path.basename(args.script)

    # A desync shows up as a jump that lands in the middle of a command: every
    # target has to be the offset of one.
    starts = set(c["offset"] for c in commands)
    bad = []
    for command in commands:
        if command["info"] and command["opcode"] in (GOTO, GOTO_IF_FALSE) and command["args"]:
            target = command["args"][0][1]
            if target not in starts and target < main_end:
                bad.append((command["offset"], target))
    unknown = [c for c in commands if c["info"] is None]

    print("%d commands, %d jump targets off a command boundary, %d unknown opcodes"
          % (len(commands), len(bad), len(unknown)), file=sys.stderr)
    for offset, target in bad[:5]:
        print("  jump at %d -> %d (not a command)" % (offset, target), file=sys.stderr)

    if args.dump:
        for command in commands:
            info = command["info"]
            shown = " ".join(
                ("s:" + v if k == "string" else "%s:%s" % (k, number(v)))
                for k, v in command["args"])
            print("%6d  %-28s %s" % (command["offset"],
                                     info.name if info else "?%d" % command["opcode"],
                                     shown))
        return

    text = emit(commands, {c["offset"]: i for i, c in enumerate(commands)},
                0, len(commands), name, None, header["scripts"])
    if args.output:
        open(args.output, "w", encoding="utf-8", newline="\n").write(text)
        print("%s -> %s (%d commands)" % (name, args.output, len(commands)))
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
