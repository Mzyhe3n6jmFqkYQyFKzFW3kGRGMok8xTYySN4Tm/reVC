"""Inspect or compare compiled D3D9 shader byte code.

The point of this script is to answer two questions about a generated .inc:
is it still the byte code of its source, and if a build differs from the file
in the tree, what exactly differs? A DXSO binary is a version token, the
instruction stream, and a CTAB comment; the CTAB carries the string of the
compiler that produced it, so two compilers can agree on every instruction and
still differ there.

    python dxso.py show <file.inc|file.cso>
    python dxso.py compare <a.inc> <b.cso>

compare exits 0 when the two are byte identical, 1 when they are not, and says
whether the instruction streams still match.
"""
import re
import struct
import sys

OP_END = 0x0000FFFF
OP_COMMENT = 0xFFFE


def load(path):
    with open(path, "rb") as f:
        raw = f.read()
    if raw[:1] == b"\x00" and len(raw) > 8:
        return raw  # already a compiled object
    text = raw.decode("utf-8", "replace")
    values = [int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", text)]
    return bytes(values)


def split(binary):
    """(version, ctab comment payloads, code) - the code is everything after
    the leading comment block, which is where the CTAB sits."""
    if len(binary) < 8:
        raise SystemExit("too short to be shader byte code")
    version = struct.unpack("<I", binary[0:4])[0]
    comments = []
    pos = 4
    code = b""
    while pos + 4 <= len(binary):
        token = struct.unpack("<I", binary[pos:pos + 4])[0]
        opcode = token & 0xFFFF
        if opcode == OP_END:
            code = binary[pos:]
            break
        if opcode == OP_COMMENT:
            words = (token >> 16) & 0x3FFF
            comments.append(binary[pos + 4:pos + 4 + words * 4])
            pos += 4 + words * 4
            continue
        # first instruction before any comment: everything from here is code
        code = binary[pos:]
        break
    return version, comments, code


def creator(comment):
    """The compiler version string a CTAB comment carries, if any."""
    if comment[:4] != b"CTAB":
        return None
    start = comment.find(b"Microsoft")
    if start < 0:
        return None
    end = comment.find(b"\0", start)
    return comment[start:end].decode("latin-1")


PROFILES = {0xFFFE0101: "vs_1_1", 0xFFFE0200: "vs_2_0", 0xFFFE0201: "vs_2_a",
            0xFFFE0300: "vs_3_0", 0xFFFF0101: "ps_1_1", 0xFFFF0102: "ps_1_2",
            0xFFFF0103: "ps_1_3", 0xFFFF0104: "ps_1_4", 0xFFFF0200: "ps_2_0",
            0xFFFF0201: "ps_2_a", 0xFFFF0202: "ps_2_b", 0xFFFF0300: "ps_3_0"}


def describe(path):
    binary = load(path)
    version, comments, code = split(binary)
    print("%s: %d bytes, %s, code %d bytes"
          % (path, len(binary), PROFILES.get(version, "0x%08x" % version), len(code)))
    for comment in comments:
        name = comment[:4].decode("latin-1", "replace")
        print("  comment %r, %d bytes" % (name, len(comment)))
        version_string = creator(comment)
        if version_string:
            print("  compiled by %s" % version_string)
    return binary, version, comments, code


def compare(path_a, path_b):
    a, _, a_comments, a_code = describe(path_a)
    b, _, b_comments, b_code = describe(path_b)
    same_bytes = a == b
    print("byte identical: %s" % same_bytes)
    print("same instructions: %s" % (a_code == b_code))
    a_ctab = [c for c in a_comments if c[:4] == b"CTAB"]
    b_ctab = [c for c in b_comments if c[:4] == b"CTAB"]
    if a_ctab and b_ctab and a_ctab != b_ctab:
        ca, cb = creator(a_ctab[0]), creator(b_ctab[0])
        stripped_a = a_ctab[0].replace(ca.encode(), b"") if ca else a_ctab[0]
        stripped_b = b_ctab[0].replace(cb.encode(), b"") if cb else b_ctab[0]
        # the string sits in heap space the compiler leaves uninitialised, and
        # that filler is 0xAB in both builds, only its length follows the name
        stripped_a = stripped_a.replace(b"\xab", b"")
        stripped_b = stripped_b.replace(b"\xab", b"")
        print("constant tables equal apart from the compiler string: %s"
              % (stripped_a == stripped_b))
    if not same_bytes:
        limit = min(len(a), len(b))
        first = next((i for i in range(limit) if a[i] != b[i]), None)
        print("first differing byte: %s" % ("none (one is a prefix)" if first is None else first))
        if first is not None:
            print("  %s: %s" % (path_a, a[max(0, first - 8):first + 16].hex(" ")))
            print("  %s: %s" % (path_b, b[max(0, first - 8):first + 16].hex(" ")))
    return 0 if same_bytes else 1


def main(argv):
    if len(argv) < 2 or argv[0] not in ("show", "compare"):
        print(__doc__.strip())
        return 2
    if argv[0] == "show":
        describe(argv[1])
        return 0
    if len(argv) < 3:
        print(__doc__.strip())
        return 2
    return compare(argv[1], argv[2])


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
