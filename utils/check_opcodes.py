# Compares the command table in src/control/ScriptDebug.cpp with what the
# command bodies actually read.
#
# The table is what the debug output prints and what Utils/scm2lua.py decodes a
# script with, so a wrong entry there is a wrong conversion and a wrong Cmd.*
# call. Each body starts with CollectParameters(&m_nIp, N), and a text argument
# is read separately (GetTextByKeyFromScript), so:
#
#   table inputs == N + number of string inputs
#
#   python Utils/check_opcodes.py
#
# Prints the commands where the two disagree.

import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = os.path.join(ROOT, "src", "control", "Script*.cpp")
TABLE = os.path.join(ROOT, "src", "control", "ScriptDebug.cpp")

CASE = re.compile(r"case\s+(COMMAND_\w+)\s*:")
COLLECT = re.compile(r"CollectParameters\s*\(\s*&m_nIp\s*,\s*(\d+)\s*\)")
# a variable argument is read by these, not by CollectParameters
VARIABLE = re.compile(r"GetPointerToScriptVariable\s*\(")
NEXT_ARG = re.compile(r"CollectNextParameterWithoutIncreasingPC\s*\(")
ENTRY = re.compile(
    r"REGISTER_COMMAND\(\s*(COMMAND_\w+)\s*,\s*"
    r"INPUT_ARGUMENTS\(([^)]*)\)")


def table_entries():
    entries = {}
    with open(TABLE, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            match = ENTRY.search(line)
            if not match:
                continue
            command, inputs = match.groups()
            names = [t.strip() for t in inputs.split(",") if t.strip()]
            entries[command] = names
    return entries


def collected_counts():
    """The first CollectParameters in each case body."""
    counts = {}
    for path in sorted(glob.glob(SOURCES)):
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            text = f.read()
        # a case body starts at the case and ends at the next case
        positions = [(m.start(), m.group(1)) for m in CASE.finditer(text)]
        for index, (start, command) in enumerate(positions):
            end = positions[index + 1][0] if index + 1 < len(positions) else len(text)
            body = text[start:end]
            match = COLLECT.search(body)
            if match and command not in counts:
                # CollectNextParameterWithoutIncreasingPC reads the *result*
                # slot in the blip commands, not an input
                counts[command] = (int(match.group(1))
                                   + len(VARIABLE.findall(body)))
    return counts


def main():
    entries = table_entries()
    counts = collected_counts()

    missing = []
    mismatched = []
    for command, names in sorted(entries.items()):
        if command not in counts:
            missing.append(command)
            continue
        strings = sum(1 for n in names if n == "ARGTYPE_STRING")
        want = counts[command] + strings
        if want != len(names):
            mismatched.append((command, len(names), want, names))

    print("%d entries, %d with no CollectParameters in the sources, %d disagree"
          % (len(entries), len(missing), len(mismatched)))
    for command, have, want, names in mismatched:
        print("%-52s table %2d, body %2d  %s" % (command, have, want, " ".join(names)))
    if missing:
        print()
        print("no body found (or no CollectParameters):")
        for command in missing[:20]:
            print("  " + command)


if __name__ == "__main__":
    main()
