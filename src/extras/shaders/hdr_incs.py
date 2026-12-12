"""Rebuild obj/coralHDR_*_PS.inc from coralHDR.hlsl.

coralHDR.hlsl has four entry points and no `main`, so make_incs.py's generic pass
skips it (its file name does not end in _VS/_PS either). The arrays are committed,
so a change to the tone shader has to regenerate them by hand; this is that step,
through the same hlslc the rest of the tree uses so the bytes match the compiler
the committed arrays came from.
"""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "coralHDR.hlsl")
OUTDIR = os.path.join(HERE, "obj")
HLSLC = os.path.abspath(os.path.join(HERE, "..", "..", "..", "utils", "hlslc", "hlslc.py"))

ENTRIES = ["Bright", "Blur", "Average", "Tone"]


def load_hlslc():
    spec = importlib.util.spec_from_file_location("hlslc", HLSLC)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def main():
    hlslc = load_hlslc()
    fxc = hlslc.find_fxc(None) if hasattr(hlslc, "find_fxc") else None
    # The committed arrays came from fxc; asking for it keeps a change to one
    # entry point from rewriting the other three.
    engine = "fxc" if fxc else "auto"
    for entry in ENTRIES:
        data, used = hlslc.compile_shader(SRC, "ps_2_0", entry, (), (), engine, fxc)
        out = os.path.join(OUTDIR, "coralHDR_%s_PS.inc" % entry)
        hlslc.write_inc(data, out)
        print("  %-26s ps_2_0 %6d bytes  (%s)" % (os.path.basename(out), len(data), used))


main()
