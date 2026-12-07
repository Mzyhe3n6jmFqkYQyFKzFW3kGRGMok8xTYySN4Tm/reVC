#!/usr/bin/env python3
"""List the opcodes the engine does not implement.

A converted .scm calls every opcode through Cmd, and a command with no body
falls to the switch's default, which is `script_assert(0)` - a no-op in a
release build. A mission that depends on one of those silently does nothing, so
before a mission is written by hand it is worth knowing which commands are in
that state.

Only the ProcessCommandsNNNToNNN functions are read: an opcode table also
appears inside other switches in these files, and a case there is not the opcode
implementation.

Two kinds are reported:

    missing     the case label is commented out, or no case exists for it
    empty       the case has no statements, only comments or a bare assert

`case A: case B: body` is a fallthrough group, not an empty case: A and B run
the same body. A case whose whole body is `return 0;` is implemented: the
original command was a no-op and the engine says so.

Usage:
    python utils/dead_opcodes.py            # summary, then every name
    python utils/dead_opcodes.py --file     # also write docs/opcodes-dead.md
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src", "control")

FUNC = re.compile(r'int8\s+CRunningScript::ProcessCommands\d+To\d+\s*\([^)]*\)\s*\{')
LABEL = re.compile(r'^\s*(case\s+(COMMAND_[A-Z0-9_]+)\s*:|default\s*:)', re.M)
CASE_COMMENTED = re.compile(r'^\s*//\s*case\s+(COMMAND_[A-Z0-9_]+)\s*:', re.M)


def function_bodies(text):
    """The text between the outer braces of every ProcessCommands function."""
    for m in FUNC.finditer(text):
        depth = 1
        i = m.end()
        while i < len(text) and depth:
            if text[i] == '{':
                depth += 1
            elif text[i] == '}':
                depth -= 1
            i += 1
        yield text[m.end():i - 1]


def strip_comments(body):
    body = re.sub(r'//[^\n]*', '', body)
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    return body.strip()


def block_comments(text):
    """The /* ... */ spans of a file, and the case labels inside them."""
    spans = []
    labels = set()
    for m in re.finditer(r'/\*.*?\*/', text, flags=re.S):
        spans.append((m.start(), m.end()))
        for c in re.finditer(r'\bcase\s+(COMMAND_[A-Z0-9_]+)\s*:', m.group(0)):
            labels.add(c.group(1))
    return spans, labels


def without(text, spans):
    out = []
    at = 0
    for start, end in spans:
        out.append(text[at:start])
        out.append("\n")
        at = end
    out.append(text[at:])
    return "".join(out)


def main():
    commented = set()
    result = {}
    for name in sorted(os.listdir(SRC)):
        if not re.fullmatch(r'Script\d*\.cpp', name):
            continue
        text = open(os.path.join(SRC, name), encoding="utf-8", errors="replace").read()
        commented.update(CASE_COMMENTED.findall(text))
        spans, labels = block_comments(text)
        commented.update(labels)
        text = without(text, spans)

        for body in function_bodies(text):
            labels = list(LABEL.finditer(body))
            for n, m in enumerate(labels):
                command = m.group(2)
                if command is None:
                    continue
                end = labels[n + 1].start() if n + 1 < len(labels) else len(body)
                code = strip_comments(body[m.end():end])
                if code == "":
                    # a label with no code of its own falls through to the next
                    # label's body
                    for k in range(n + 1, len(labels)):
                        stop = labels[k + 1].start() if k + 1 < len(labels) else len(body)
                        candidate = strip_comments(body[labels[k].end():stop])
                        if candidate:
                            code = candidate
                            break
                        if labels[k].group(2) is None:
                            break
                if code == "":
                    result[command] = "empty"
                elif code.startswith("script_assert(0)") and len(code) < 40:
                    result[command] = "assert"
                else:
                    result.setdefault(command, "ok")

    missing = sorted(c for c in commented if result.get(c) != "ok")
    empty = sorted(c for c, state in result.items() if state in ("empty", "assert"))

    print("no case at all: %d" % len(missing))
    print("empty case: %d" % len(empty))
    print()
    print("commented out / no case:")
    for c in missing:
        print("  " + c)
    print()
    print("empty case:")
    for c in empty:
        print("  " + c)

    if "--file" in sys.argv:
        out = os.path.join(ROOT, "docs", "opcodes-dead.md")
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            f.write("# Opcodes the engine does not implement\n\n")
            f.write("Generated by `utils/dead_opcodes.py` from the `ProcessCommands*`\n")
            f.write("switches. A converted script that calls one of these does nothing\n")
            f.write("(the default is an assert that a release build compiles out), so a\n")
            f.write("mission that depends on it has to wait for the body.\n\n")
            f.write("## No case at all (%d)\n\n" % len(missing))
            for c in missing:
                f.write("- `%s`\n" % c)
            f.write("\n## Empty case (%d)\n\n" % len(empty))
            for c in empty:
                f.write("- `%s`\n" % c)
        print("\nwrote " + out)


if __name__ == "__main__":
    main()
