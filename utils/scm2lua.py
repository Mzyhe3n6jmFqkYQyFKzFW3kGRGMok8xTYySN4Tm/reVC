# scm2lua: reads a GTA VC script (main.scm) and writes Lua that runs on the
# Cmd.* functions the engine registers.
#
#   python Utils/scm2lua.py data/main.scm           # the header, and the code
#   python Utils/scm2lua.py data/main.scm --hex 64  # the first 64 bytes of it
#
# The file layout (all little endian), as src/control/Script5.cpp reads it:
#
#   0            word 0x0002 (GOTO), byte 1 (an int32 follows), dword -> varSpace
#   varSpace     word 0x0002 (GOTO), byte 1, dword -> multiScriptTable
#   varSpace+8   word: number of used models, then that many 24-byte names
#   table+8      dword mainScriptOffset, dword largestMissionSize,
#                word missions, word exclusive, then that many dword offsets
#   mainScript.. the commands
#
# Strings are eight bytes (KEY_LENGTH_IN_SCRIPT); every other argument is a one
# byte type tag followed by its value: 1 int32, 2 global variable, 3 local
# variable, 4 int8, 5 int16, 6 float.

import argparse
import struct

KEY_LENGTH = 8


def read_header(data):
    header = {}
    header["var_space"] = struct.unpack_from("<I", data, 3)[0]

    table = struct.unpack_from("<I", data, header["var_space"] + 3)[0]
    header["table"] = table
    header["objects"] = struct.unpack_from("<H", data, header["var_space"] + 8)[0]

    main, largest, missions, exclusive = struct.unpack_from("<IIHH", data, table + 8)
    header["main"] = main
    header["largest_mission"] = largest
    header["missions"] = missions
    header["exclusive"] = exclusive
    header["scripts"] = list(struct.unpack_from("<%dI" % missions, data, table + 20))
    return header


def main():
    parser = argparse.ArgumentParser(description="Read a VC script file.")
    parser.add_argument("script")
    parser.add_argument("--hex", type=int, default=32,
                        help="how many bytes of the code to show")
    args = parser.parse_args()

    data = open(args.script, "rb").read()
    header = read_header(data)

    print("size       %d" % len(data))
    for key in ("var_space", "table", "objects", "main", "largest_mission",
                "missions", "exclusive"):
        print("%-10s %d" % (key, header[key]))
    print("scripts    %s" % header["scripts"])

    start = header["main"]
    ends = [o for o in header["scripts"] if o > start]
    end = min(ends) if ends else len(data)
    print("code       %d .. %d (%d bytes)" % (start, end, end - start))

    shown = data[start:start + args.hex]
    print("first      %s" % " ".join("%02X" % b for b in shown))

    # The first command is an opcode word; the model names of the object table
    # are the other thing that can be read without the opcode table.
    objects_at = header["var_space"] + 10
    names = []
    for i in range(min(header["objects"], 8)):
        raw = data[objects_at + i * 24: objects_at + (i + 1) * 24]
        names.append(raw.split(b"\0")[0].decode("ascii", "replace"))
    print("models     %s%s" % (", ".join(names),
                               " ..." if header["objects"] > 8 else ""))


if __name__ == "__main__":
    main()
