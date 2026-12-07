"""Generate LuaLS annotations for Cmd from the opcode table.

The converted scripts call Cmd.NAME(...) for every opcode, and the table says
what each argument is: int, float, string (a text key), and what the command
answers. That is exactly what a ---@param/---@return line needs, so it is
generated once instead of written by hand 1457 times.

    python Utils/gen_cmd_types.py > scripts/types/cmd.lua
"""
import os
import sys

TYPES = {
    "int": "integer",
    "float": "number",
    "string": "string",
    "bool": "boolean",
    "ped": "integer",
    "vehicle": "integer",
    "object": "integer",
}


def parse(path):
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        left, _, right = line.partition("|")
        fields = left.split()
        if len(fields) < 3:
            continue
        ident, name, cond = fields[0], fields[1], fields[2]
        inputs = fields[3:]
        outputs = right.split()
        yield name, cond == "1", inputs, outputs


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "utils/opcodes.txt"
    out = [
        "---@meta",
        "-- Generated from %s by Utils/gen_cmd_types.py; do not edit." % os.path.basename(path),
        "--",
        "-- One function per script command. A condition answers a boolean, the",
        "-- rest answer whatever the command produces.",
        "",
        "---@class CmdImpl",
        "CmdImpl = {}",
        "",
        "---@class Cmd : CmdImpl",
        "Cmd = {}",
        "",
    ]

    for name, cond, inputs, outputs in parse(path):
        lines = []
        args = []
        for i, kind in enumerate(inputs):
            luaType = TYPES.get(kind)
            if luaType is None:
                continue
            arg = "a%d" % (i + 1) if i else "arg"
            args.append(arg)
            lines.append("---@param %s %s" % (arg, luaType))
        for kind in outputs:
            luaType = TYPES.get(kind)
            if luaType is not None:
                lines.append("---@return %s" % luaType)
        if cond:
            lines.append("---@return boolean")
        out.append("-- %s" % name)
        out.extend(lines)
        out.append("function Cmd.%s(%s) end" % (name, ", ".join(args)))
        out.append("")

    print("\n".join(out))


if __name__ == "__main__":
    main()
