"""Regenerates the .inc shader sources the C++ includes.

GLSL: every .vert/.frag becomes a "const char *name_vert_src = "...";" with one
quoted C string per line, the same shape makeinc_glsl.sh produces.

HLSL: every .hlsl is compiled to shader byte code and written as the C array
makeinc_hlsl.sh would produce. The compiler comes from utils/hlslc, which takes
either fxc.exe from the Windows SDK or d3dx9_43.dll's D3DXCompileShader; see
utils/hlslc/README.md for which of the two reproduces the committed .inc.

    python make_incs.py [--glsl] [--hlsl] [--fxc PATH] [--engine ENGINE]
                        [--print-compiler]

A shader is compiled once for every _VS.hlsl and _PS.hlsl in this directory,
into obj/<name>.inc. A source that needs several entry points is compiled once
per entry point with utils/hlslc/hlslc.py directly; the README there shows how.
"""
import importlib.util
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OBJ = os.path.join(HERE, "obj")
HLSLC = os.path.join(HERE, os.pardir, os.pardir, os.pardir, "utils", "hlslc", "hlslc.py")

# Shader model by suffix. The D3D9 renderer is a 2.0 target; Coral's PBR set
# loops and branches per pixel and needs 3, which is why it is named here.
HLSL_PROFILE = {
    "_VS": "vs_2_0",
    "_PS": "ps_2_0",
}
HLSL_PROFILE_PREFIX = {
    "coralPbr": ("vs_3_0", "ps_3_0"),
    "coralSky": ("vs_3_0", "ps_3_0"),
}

# Sources the game compiles itself at runtime (their .inc is the text, not byte
# code), so there is nothing here to build for them.
RUNTIME = ("coralwater_VS", "coralwater_PS")


def load_hlslc():
    spec = importlib.util.spec_from_file_location("hlslc", os.path.abspath(HLSLC))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def external_compiler():
    """HLSLC: an outside compiler with the same <source> <profile> <out> command
    line, for whoever has one they prefer."""
    exe = os.environ.get("HLSLC")
    if not exe:
        return None
    if not os.path.isfile(exe):
        raise SystemExit("HLSLC points at %s, which does not exist" % exe)
    return exe


def inline_includes(path, depth=0):
    """The GLSL side has no preprocessor of its own: named includes are
    resolved here, the same way the HLSL compiler resolves them."""
    out = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            stripped = line.strip()
            if depth < 8 and stripped.startswith("#include"):
                name = stripped.split('"')[1]
                full = os.path.join(os.path.dirname(os.path.abspath(path)), name)
                if not os.path.isfile(full):
                    raise SystemExit("missing include %s" % full)
                out.append(inline_includes(full, depth + 1))
                continue
            out.append(line)
    return "".join(out)


def glsl(name, ext):
    src = os.path.join(HERE, name + "." + ext)
    out = os.path.join(OBJ, "%s_%s.inc" % (name, ext))
    text = ["const char *%s_%s_src =" % (name, ext)]
    for line in inline_includes(src).splitlines():
        if not line:
            continue
        text.append('    "%s\\n"' % line.replace("\\", "\\\\").replace('"', '\\"'))
    text[-1] += ";"
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(text) + "\n")
    print("  %s" % os.path.basename(out))


def profile_of(name):
    for prefix, (vertex, pixel) in HLSL_PROFILE_PREFIX.items():
        if name.startswith(prefix):
            return pixel if name.endswith("_PS") else vertex
    return HLSL_PROFILE["_" + name.rsplit("_", 1)[-1]]


def hlsl(hlslc, name, engine, fxc, external=None):
    src = os.path.join(HERE, name + ".hlsl")
    out = os.path.join(OBJ, name + ".inc")
    if external:
        subprocess.run([external, src, profile_of(name), out], check=True)
        print("  %-28s %-8s (HLSLC)" % (name + ".inc", profile_of(name)))
        return
    data, used = hlslc.compile_shader(src, profile_of(name), "main", (), (), engine, fxc)
    hlslc.write_inc(data, out)
    print("  %-28s %-8s %6d bytes  (%s)" % (name + ".inc", profile_of(name), len(data), used))


# Sources with several entry points instead of one `main`, one .inc per entry
# point. The AO pass is five pixels and two vertex entries in one file, which is
# what made `--hlsl` stop at it: a file like that has no `main` to compile, and
# skipping it silently is how a stale .inc gets committed. The names here are the
# ones the C++ includes, so this table is the contract.
MULTI = {
    "coralao_PS": [("Depth", "ps_3_0"), ("DepthClip", "ps_3_0"), ("AO", "ps_3_0"),
                   ("Blur", "ps_3_0"), ("Composite", "ps_3_0")],
    "coralao_VS": [("Depth", "vs_3_0"), ("DepthUV", "vs_3_0")],
}

# Sources whose name is not `<name>_VS`/`<name>_PS` and which hold several entry
# points: stem -> [(entry, profile, output stem)]. The HDR resolve is four pixel
# programs in one file, and its arrays used to sit beside the source where this
# script never wrote - so an edit to `coralHDR.hlsl` left the old bytecode in
# place and the pass kept running the previous version. Same class of bug as the
# AO pass, fixed the same way: one generator, one location.
EXTRA = {
    "coralHDR": [("Bright", "ps_3_0", "coralHDR_Bright_PS"),
                 ("Blur", "ps_3_0", "coralHDR_Blur_PS"),
                 ("Average", "ps_3_0", "coralHDR_Average_PS"),
                 ("Tone", "ps_3_0", "coralHDR_Tone_PS")],
}


def hlsl_extra(hlslc, stem, entry, profile, outstem, engine, fxc):
    src = os.path.join(HERE, stem + ".hlsl")
    out = os.path.join(OBJ, outstem + ".inc")
    data, used = hlslc.compile_shader(src, profile, entry, (), (), engine, fxc)
    hlslc.write_inc(data, out)
    print("  %-28s %-8s %6d bytes  (%s)" % (os.path.basename(out), profile,
                                            len(data), used))


def hlsl_entry(hlslc, name, entry, profile, engine, fxc):
    src = os.path.join(HERE, name + ".hlsl")
    base = name.rsplit("_", 1)[0]                 # coralao
    kind = name.rsplit("_", 1)[1]                 # PS / VS
    out = os.path.join(OBJ, "%s_%s_%s.inc" % (base, entry, kind))
    data, used = hlslc.compile_shader(src, profile, entry, (), (), engine, fxc)
    hlslc.write_inc(data, out)
    print("  %-28s %-8s %6d bytes  (%s)" % (os.path.basename(out), profile, len(data), used))


def main():
    argv = sys.argv[1:]
    engine = "auto"
    fxc = None
    if "--engine" in argv:
        engine = argv[argv.index("--engine") + 1]
    if "--fxc" in argv:
        fxc = argv[argv.index("--fxc") + 1]
    hlslc = load_hlslc()
    if "--print-compiler" in argv:
        try:
            print(hlslc.find_fxc(fxc))
        except hlslc.CompilerNotFound:
            print("no fxc; the d3dx9 engine is %s"
                  % ("available" if hlslc.d3dx9_available() else "missing too"))
        return

    if "--glsl" in argv or "--hlsl" not in argv:
        for entry in sorted(os.listdir(HERE)):
            if entry.endswith(".vert") or entry.endswith(".frag"):
                if entry.startswith("coral"):
                    name, ext = entry.split(".")
                    glsl(name, ext)

    if "--hlsl" in argv:
        external = external_compiler()
        for entry in sorted(os.listdir(HERE)):
            if entry.endswith("_VS.hlsl") or entry.endswith("_PS.hlsl"):
                if entry[:-5] in RUNTIME:
                    continue
                name = entry[:-5]
                if name in MULTI:
                    # Several entry points in one source: one .inc per entry, and
                    # the names are the ones the C++ includes.
                    for point, profile in MULTI[name]:
                        hlsl_entry(hlslc, name, point, profile, engine, fxc)
                    continue
                hlsl(hlslc, name, engine, fxc, external)
        for stem, entries in EXTRA.items():
            for entry, profile, outstem in entries:
                hlsl_extra(hlslc, stem, entry, profile, outstem, engine, fxc)


if __name__ == "__main__":
    main()
