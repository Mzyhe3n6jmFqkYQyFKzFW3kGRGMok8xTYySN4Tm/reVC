"""hlslc - compile HLSL into the byte-array .inc the D3D9 shaders include.

A shader in this tree is a source plus a generated header holding its compiled
byte code as a C array:

    static unsigned char neoRim_VS_cso[] = {
        0x00, 0x02, 0xfe, 0xff, ... };

This tool produces that header, and the compiler it uses is selectable because
the two engines that can do it on a normal Windows install do not emit the same
bytes (see README.md):

    fxc     fxc.exe from the Windows SDK. The current compiler; it is what the
            project uses from now on.
    d3dx9   D3DXCompileShader from d3dx9_43.dll, which is d3dcompiler_43
            (9.29.952.3111) - the compiler that produced every D3D9 .inc already
            committed here. Byte-identical regeneration of those files.

    python hlslc.py <source.hlsl> <profile> <out.inc> [options]

    -e, --entry NAME     entry point (default: main)
    -d, --define DEF     preprocessor define, NAME or NAME=VALUE; repeatable
    -I, --include DIR    extra include directory
    -o, --cso PATH       also write the raw compiled object here
    --engine ENGINE      auto (default), fxc or d3dx9
    --fxc PATH           fxc.exe to use (see find_fxc for the search order)
    --dll PATH           d3dx9 DLL to use (default d3dx9_43.dll)
    --print-compiler     print the compiler that would be used and exit
    -q, --quiet          no per-file line
    -v, --verbose        show compiler output even on success

The module is importable: compile_shader() returns the compiled bytes.
"""
import ctypes
import os
import re
import shutil
import subprocess
import sys
import tempfile

INC_BYTES_PER_LINE = 12
DEFAULT_D3DX9_DLL = "d3dx9_43.dll"
WINDOWS_KITS = ("Windows Kits", "10", "bin")


class CompileError(Exception):
    """The compiler ran and rejected the input; .message is its own text."""

    def __init__(self, message, engine):
        Exception.__init__(self, message)
        self.message = message
        self.engine = engine


class CompilerNotFound(Exception):
    pass


# --------------------------------------------------------------------------
# the .inc format
# --------------------------------------------------------------------------

def format_inc(data, stem):
    """The layout of every committed .inc: twelve bytes a line, four spaces of
    indent, the closing brace on the last data line, LF endings."""
    lines = ["static unsigned char %s_cso[] = {" % stem]
    for i in range(0, len(data), INC_BYTES_PER_LINE):
        chunk = ", ".join("0x%02x" % b for b in data[i:i + INC_BYTES_PER_LINE])
        lines.append("    " + chunk + ("," if i + INC_BYTES_PER_LINE < len(data) else "};"))
    return "\n".join(lines) + "\n"


def write_inc(data, path):
    stem = os.path.splitext(os.path.basename(path))[0]
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(format_inc(data, stem))


# --------------------------------------------------------------------------
# finding fxc
# --------------------------------------------------------------------------

def _fixed_drive_roots():
    """Every fixed drive, so an SDK outside Program Files is still found
    without naming a drive letter in this file."""
    if not sys.platform.startswith("win"):
        return []
    k32 = ctypes.windll.kernel32
    mask = k32.GetLogicalDrives()
    roots = []
    for i in range(26):
        if mask & (1 << i):
            root = "%s:\\" % chr(ord("A") + i)
            if k32.GetDriveTypeW(ctypes.c_wchar_p(root)) == 3:  # DRIVE_FIXED
                roots.append(root)
    return roots


def _version_key(name):
    parts = []
    for piece in name.split("."):
        parts.append(int(piece) if piece.isdigit() else -1)
    return parts


def _kits_bin_dirs():
    """Every ...\\Windows Kits\\10\\bin directory worth looking in, newest kit
    first: the two Program Files trees, then the other fixed drives."""
    roots = []
    for var in ("ProgramFiles(x86)", "ProgramFiles", "ProgramW6432"):
        pf = os.environ.get(var)
        if pf:
            roots.append(os.path.join(pf, *WINDOWS_KITS))
    roots += [os.path.join(d, *WINDOWS_KITS) for d in _fixed_drive_roots()]
    return [r for r in roots if os.path.isdir(r)]


def _fxc_in_kit_bin(bin_dir):
    """<bin_dir>\\<version>\\<arch>\\fxc.exe, newest version, x64 preferred."""
    try:
        versions = [v for v in os.listdir(bin_dir)
                    if os.path.isdir(os.path.join(bin_dir, v))]
    except OSError:
        return []
    versions.sort(key=_version_key, reverse=True)
    found = []
    for version in versions:
        for arch in ("x64", "x86"):
            exe = os.path.join(bin_dir, version, arch, "fxc.exe")
            if os.path.isfile(exe):
                found.append(exe)
    return found


def _from_search_list(text):
    """HLSLC_FXC_PATHS: os.pathsep separated files, directories or globs."""
    out = []
    for entry in re.split(r"[;\n]", text or ""):
        entry = entry.strip()
        if not entry:
            continue
        entry = os.path.expandvars(os.path.expanduser(entry))
        if os.path.isdir(entry):
            out += _fxc_in_kit_bin(entry) or [entry]
            out.append(os.path.join(entry, "x64", "fxc.exe"))
            out.append(os.path.join(entry, "fxc.exe"))
        elif any(c in entry for c in "*?"):
            import glob
            out += sorted(glob.glob(entry), reverse=True)
        else:
            out.append(entry)
    return out


def fxc_candidates(explicit=None):
    """The search order, as (where it came from, path) pairs. First existing
    file wins, so the order is the priority."""
    order = []
    for env in ("HLSLC_FXC",):
        if os.environ.get(env):
            order.append((env, os.environ[env]))
    if explicit:
        order.append(("--fxc", explicit))
    for path in _from_search_list(os.environ.get("HLSLC_FXC_PATHS")):
        order.append(("HLSLC_FXC_PATHS", path))
    sdk = os.environ.get("WINDOWS_SDK_BIN")
    if sdk:
        sdk = os.path.expandvars(sdk)
        order.append(("WINDOWS_SDK_BIN", os.path.join(sdk, "x64", "fxc.exe")))
        order.append(("WINDOWS_SDK_BIN", os.path.join(sdk, "fxc.exe")))
        for exe in _fxc_in_kit_bin(sdk):
            order.append(("WINDOWS_SDK_BIN", exe))
    for bin_dir in _kits_bin_dirs():
        for exe in _fxc_in_kit_bin(bin_dir):
            order.append(("Windows Kits", exe))
    which = shutil.which("fxc")
    if which:
        order.append(("PATH", which))
    dxsdk = os.environ.get("DXSDK_DIR")
    if dxsdk:
        for arch in ("x86", "x64"):
            order.append(("DXSDK_DIR", os.path.join(dxsdk, "Utilities", "bin", arch, "fxc.exe")))
    return order


def find_fxc(explicit=None):
    """The fxc.exe to use, or CompilerNotFound with the whole search list."""
    tried = fxc_candidates(explicit)
    for where, path in tried:
        if path and os.path.isfile(path):
            return path
    lines = ["no fxc.exe found; looked at:"]
    for where, path in tried:
        lines.append("    %-16s %s" % (where, path))
    if not tried:
        lines.append("    (nothing to look at: no Windows SDK environment variable)")
    lines.append("pass --fxc <path>, set HLSLC_FXC or HLSLC_FXC_PATHS "
                 "(os.pathsep separated), or use --engine d3dx9")
    raise CompilerNotFound("\n".join(lines))


# --------------------------------------------------------------------------
# the two engines
# --------------------------------------------------------------------------

def compile_with_fxc(source, profile, entry="main", defines=(), includes=(),
                     fxc=None, verbose=False):
    """Run fxc.exe. The source is compiled from its own directory so quoted
    #include paths resolve as they do in the tree."""
    exe = find_fxc(fxc)
    source = os.path.abspath(source)
    handle, cso = tempfile.mkstemp(suffix=".cso", prefix="hlslc-")
    os.close(handle)
    try:
        cmd = [exe, "/nologo", "/T", profile, "/E", entry]
        for name in defines:
            cmd.append("/D" + name)
        for path in includes:
            cmd.append("/I" + os.path.abspath(path))
        cmd += ["/Fo" + cso, source]
        done = subprocess.run(cmd, cwd=os.path.dirname(source),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        text = done.stdout.decode("utf-8", "replace").strip()
        if done.returncode != 0:
            raise CompileError(text or "fxc failed with exit code %d" % done.returncode, "fxc")
        if verbose and text:
            print(text)
        with open(cso, "rb") as f:
            return f.read()
    finally:
        if os.path.isfile(cso):
            os.remove(cso)


class _Com(object):
    """Just enough of a COM interface to call an ID3DXBuffer's vtable."""

    def __init__(self, ptr):
        self.ptr = ptr
        self.fns = ctypes.cast(ctypes.cast(ptr, ctypes.POINTER(ctypes.c_void_p))[0],
                               ctypes.POINTER(ctypes.c_void_p))

    def data(self):
        get_pointer = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p)(self.fns[3])
        get_size = ctypes.CFUNCTYPE(ctypes.c_size_t, ctypes.c_void_p)(self.fns[4])
        return ctypes.string_at(get_pointer(self.ptr), get_size(self.ptr))

    def release(self):
        ctypes.CFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(self.fns[2])(self.ptr)


class _Macro(ctypes.Structure):
    _fields_ = [("Name", ctypes.c_char_p), ("Definition", ctypes.c_char_p)]


def d3dx9_available(dll=DEFAULT_D3DX9_DLL):
    try:
        ctypes.WinDLL(dll)
        return True
    except OSError:
        return False


def compile_with_d3dx9(source, profile, entry="main", defines=(), includes=(),
                       dll=DEFAULT_D3DX9_DLL, verbose=False):
    """D3DXCompileShader, i.e. d3dcompiler 9.29.952.3111. Include paths are
    resolved by the compiler relative to the working directory, so the call is
    made from the source's own directory and the file is passed unmodified;
    that keeps the file and line numbers in the diagnostics real."""
    try:
        library = ctypes.WinDLL(dll)
    except OSError as e:
        raise CompilerNotFound("cannot load %s: %s" % (dll, e))
    source = os.path.abspath(source)
    with open(source, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()
    body = text.encode("latin-1", "replace")
    macro = (_Macro * (len(defines) + 1))()
    for i, define in enumerate(defines):
        name, _, value = define.partition("=")
        macro[i].Name = name.encode()
        macro[i].Definition = value.encode()
    previous = os.getcwd()
    os.chdir(os.path.dirname(source))
    try:
        shader, errors, table = ctypes.c_void_p(), ctypes.c_void_p(), ctypes.c_void_p()
        fn = library.D3DXCompileShader
        fn.restype = ctypes.c_long
        fn.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.POINTER(_Macro), ctypes.c_void_p,
                       ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint,
                       ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_void_p),
                       ctypes.POINTER(ctypes.c_void_p)]
        hr = fn(body, len(body), macro, None, entry.encode(), profile.encode(), 0,
                ctypes.byref(shader), ctypes.byref(errors), ctypes.byref(table))
    finally:
        os.chdir(previous)
    message = ""
    if errors.value:
        buffer = _Com(errors.value)
        message = buffer.data().decode("latin-1", "replace").strip()
        buffer.release()
    if table.value:
        _Com(table.value).release()
    if hr & 0xFFFFFFFF:
        raise CompileError(message or "D3DXCompileShader failed with 0x%08x" % (hr & 0xFFFFFFFF),
                           "d3dx9")
    if verbose and message:
        print(message)
    if not shader.value:
        raise CompileError(message or "D3DXCompileShader returned no byte code", "d3dx9")
    buffer = _Com(shader.value)
    data = buffer.data()
    buffer.release()
    return data


ENGINES = ("auto", "fxc", "d3dx9")


def compile_shader(source, profile, entry="main", defines=(), includes=(),
                   engine="auto", fxc=None, dll=DEFAULT_D3DX9_DLL, verbose=False):
    """Compile one shader and return (byte code, engine that produced it).

    auto prefers the d3dx9 engine, because that is the compiler every .inc
    committed to this tree came from, and regenerating an unchanged shader then
    leaves its header untouched. fxc is used when d3dx9 is not installed, and
    on request."""
    if engine not in ENGINES:
        raise ValueError("unknown engine %r, one of %s" % (engine, ", ".join(ENGINES)))
    if engine == "auto":
        if d3dx9_available(dll):
            return compile_with_d3dx9(source, profile, entry, defines, includes, dll,
                                      verbose), "d3dx9"
        return compile_with_fxc(source, profile, entry, defines, includes, fxc,
                                verbose), "fxc"
    if engine == "d3dx9":
        return compile_with_d3dx9(source, profile, entry, defines, includes, dll,
                                  verbose), "d3dx9"
    return compile_with_fxc(source, profile, entry, defines, includes, fxc, verbose), "fxc"


# --------------------------------------------------------------------------
# command line
# --------------------------------------------------------------------------

def main(argv):
    args = list(argv)
    if not args or args[0] in ("-h", "--help"):
        print(__doc__.strip())
        return 0 if args else 2
    options = {"entry": "main", "defines": [], "includes": [], "engine": "auto",
               "fxc": None, "dll": DEFAULT_D3DX9_DLL, "cso": None, "quiet": False,
               "verbose": False, "print_compiler": False}
    positional = []
    rest = args
    i = 0
    while i < len(rest):
        flag = rest[i]
        if not flag.startswith("-"):
            positional.append(flag)
            i += 1
            continue

        def value():
            if i + 1 >= len(rest):
                raise SystemExit("%s needs a value" % flag)
            return rest[i + 1]
        if flag in ("-e", "--entry"):
            options["entry"] = value(); i += 2
        elif flag in ("-d", "--define"):
            options["defines"].append(value()); i += 2
        elif flag in ("-I", "--include"):
            options["includes"].append(value()); i += 2
        elif flag == "--engine":
            options["engine"] = value(); i += 2
        elif flag == "--fxc":
            options["fxc"] = value(); i += 2
        elif flag == "--dll":
            options["dll"] = value(); i += 2
        elif flag in ("-o", "--cso"):
            options["cso"] = value(); i += 2
        elif flag == "--print-compiler":
            options["print_compiler"] = True; i += 1
        elif flag in ("-q", "--quiet"):
            options["quiet"] = True; i += 1
        elif flag in ("-v", "--verbose"):
            options["verbose"] = True; i += 1
        else:
            raise SystemExit("unknown option %s" % flag)
    source = positional[0] if positional else None
    profile = positional[1] if len(positional) > 1 else None
    out = positional[2] if len(positional) > 2 else None
    if options["print_compiler"]:
        try:
            print(find_fxc(options["fxc"]))
        except CompilerNotFound:
            if not d3dx9_available(options["dll"]):
                raise
            print("%s (d3dx9 engine only, no fxc found)" % options["dll"])
        return 0
    if not profile or not out:
        raise SystemExit("usage: hlslc.py <source.hlsl> <profile> <out.inc> [options]")
    try:
        data, used = compile_shader(source, profile, options["entry"], options["defines"],
                                    options["includes"], options["engine"], options["fxc"],
                                    options["dll"], options["verbose"])
    except CompileError as error:
        sys.stderr.write("%s: %s failed\n%s\n" % (os.path.basename(source), error.engine,
                                                  error.message))
        return 1
    except (CompilerNotFound, ValueError) as error:
        sys.stderr.write("%s\n" % error)
        return 2
    write_inc(data, out)
    if options["cso"]:
        with open(options["cso"], "wb") as f:
            f.write(data)
    if not options["quiet"]:
        print("  %-28s %-8s %6d bytes  (%s)" % (os.path.basename(out), profile, len(data), used))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
