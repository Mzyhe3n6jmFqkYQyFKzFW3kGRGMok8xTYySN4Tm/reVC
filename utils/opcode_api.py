# Lists the engine methods the opcode bodies call, which is the list that has
# to be reachable from Lua before Cmd.* itself can be written in Lua.
#
#   python Utils/opcode_api.py                 # by class, the whole picture
#   python Utils/opcode_api.py --opcode CREATE_CAR
#   python Utils/opcode_api.py --write Utils/opcode_api.txt
#
# Note: this reads the sources as text, so a call inside an #ifdef the build
# does not take is counted too. REGISTER_LONGEST_DODO_FLIGHT is such an entry:
# its body calls a method that does not exist here, and the opcode does nothing.
#
# Only class qualified calls are counted (CMessages::AddBigMessage), because
# that is the shape an export takes: one function per class, named
# Messages.addBig or messages:addBig. Free functions and calls through a
# pointer (ped->Teleport) are counted separately at the end, since they need a
# different answer (a helper, or an object that is already exposed).

import argparse
import collections
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = os.path.join(ROOT, "src", "control", "Script*.cpp")

CASE = re.compile(r"case\s+(COMMAND_\w+)\s*:")
STATIC_CALL = re.compile(r"\b(C[A-Z]\w*|The[A-Z]\w*|g[A-Z]\w*)::(\w+)\s*\(")
POINTER_CALL = re.compile(r"\b(\w+)\s*->\s*(\w+)\s*\(")


def opcode_bodies():
    """{opcode name: body text} for every case in the command sources."""
    bodies = {}
    for path in sorted(glob.glob(SOURCES)):
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            text = f.read()
        cases = [(m.start(), m.group(1)) for m in CASE.finditer(text)]
        for index, (start, command) in enumerate(cases):
            end = cases[index + 1][0] if index + 1 < len(cases) else len(text)
            body = text[start:end]
            if command not in bodies:
                bodies[command] = body
    return bodies


def collect(bodies):
    """{class: {method: set(opcodes)}} and {method: set(opcodes)} for pointers."""
    classes = collections.defaultdict(lambda: collections.defaultdict(set))
    pointer = collections.defaultdict(set)

    for command, body in bodies.items():
        for cls, method in STATIC_CALL.findall(body):
            classes[cls][method].add(command)
        for _, method in POINTER_CALL.findall(body):
            pointer[method].add(command)

    return classes, pointer


def main():
    parser = argparse.ArgumentParser(description="The engine calls behind the opcodes.")
    parser.add_argument("--opcode", default=None,
                        help="only what this opcode calls")
    parser.add_argument("--write", default=None,
                        help="write the full list to this file")
    args = parser.parse_args()

    bodies = opcode_bodies()
    classes, pointer = collect(bodies)

    total_methods = sum(len(m) for m in classes.values())
    total_uses = sum(len(o) for m in classes.values() for o in m.values())

    def report(out):
        print("%d opcode bodies, %d classes, %d methods, %d class calls"
              % (len(bodies), len(classes), total_methods, total_uses), file=out)
        print(file=out)

        if args.opcode:
            command = args.opcode.upper()
            if not command.startswith("COMMAND_"):
                command = "COMMAND_" + command
            print("%s calls:" % command, file=out)
            found = collections.defaultdict(list)
            for cls, methods in classes.items():
                for method, opcodes in methods.items():
                    if command in opcodes:
                        found[cls].append(method)
            for cls in sorted(found):
                print("  %-16s %s" % (cls, ", ".join(sorted(found[cls]))), file=out)
            return

        for cls in sorted(classes, key=lambda c: -sum(len(v) for v in classes[c].values())):
            methods = classes[cls]
            uses = sum(len(o) for o in methods.values())
            print("%s  (%d methods, %d calls)" % (cls, len(methods), uses), file=out)
            for method in sorted(methods, key=lambda m: -len(methods[m])):
                print("    %-34s %3d opcodes" % (method, len(methods[method])), file=out)
            print(file=out)

        print("through a pointer (ped->Teleport, ...): %d methods" % len(pointer),
              file=out)
        for method in sorted(pointer, key=lambda m: -len(pointer[m]))[:40]:
            print("    %-34s %3d opcodes" % (method, len(pointer[method])), file=out)

    if args.write:
        with open(args.write, "w", encoding="utf-8", newline="\n") as f:
            report(f)
        print("%s written" % args.write)
    else:
        report(sys.stdout)


if __name__ == "__main__":
    main()
