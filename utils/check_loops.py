"""Find converted scripts that can spin without giving the game a frame back.

A Lua script yields only at a WAIT; the thread system then runs it again on a
later tick. A loop whose body never reaches a wait therefore never returns to
the game, and the Lua VM stops it with "script ran too long without yielding".

The converter copies a GOSUB body out of line, so the wait is often in the
subroutine rather than between the labels; a loop that calls one is left alone.

Usage: python Utils/check_loops.py scripts/missions/*.lua
"""
import re
import sys

LABEL = re.compile(r'^::(L\d+(?:_c\d+)?)::')
GOTO = re.compile(r'goto (L\d+(?:_c\d+)?)')
WAIT = re.compile(r'\bwait\s*\(')
GOSUB = re.compile(r'\bgoto sub_\d+')


def loops_without_wait(path):
    lines = open(path, encoding='utf-8').read().splitlines()
    labels = {}
    for i, line in enumerate(lines):
        match = LABEL.match(line.strip())
        if match:
            labels[match.group(1)] = i

    found = []
    for i, line in enumerate(lines):
        for target in GOTO.findall(line):
            start = labels.get(target)
            if start is None or start >= i:
                continue                        # forward jump, not a loop
            body = lines[start:i]
            if any(WAIT.search(b) or GOSUB.search(b) for b in body):
                continue
            found.append('loop without wait: %s at line %d -> line %d (%d lines)'
                         % (target, start + 1, i + 1, len(body)))
    return found


def main():
    for path in sys.argv[1:]:
        for issue in loops_without_wait(path):
            print("%s: %s" % (path, issue))


if __name__ == '__main__':
    main()
