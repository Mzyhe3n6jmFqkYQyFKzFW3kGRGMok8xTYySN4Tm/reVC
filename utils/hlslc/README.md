# hlslc — build the D3D9 shader byte arrays

Every D3D9 shader in this project is a source plus a generated header holding
its compiled byte code as a C array:

```c
static unsigned char neoRim_VS_cso[] = {
    0x00, 0x02, 0xfe, 0xff, ... };
```

`fxc.exe` and `dxc.exe` are not on `PATH` here, so this directory carries the
front end that produces such a header from a `.hlsl` file, plus a small script
that explains two compiled objects that do not match.

```
python utils/hlslc/hlslc.py <source.hlsl> <profile> <out.inc> [options]
python utils/hlslc/dxso.py show    <file.inc|file.cso>
python utils/hlslc/dxso.py compare <a> <b>
```

`<profile>` is the shader model and stage, `vs_2_0`, `ps_2_0`, `vs_3_0`,
`ps_3_0`, and so on. The C array is named after the output file, so
`obj/neoRim_VS.inc` always contains `neoRim_VS_cso`, whatever the source is
called.

## Options

| option | meaning |
| --- | --- |
| `-e`, `--entry NAME` | entry point, default `main` |
| `-d`, `--define DEF` | preprocessor define, `NAME` or `NAME=VALUE`, repeatable |
| `-I`, `--include DIR` | extra include directory |
| `-o`, `--cso PATH` | also write the raw compiled object there |
| `--engine ENGINE` | `auto` (default), `fxc` or `d3dx9` |
| `--fxc PATH` | the `fxc.exe` to use |
| `--dll PATH` | the d3dx9 runtime to use, default `d3dx9_43.dll` |
| `--print-compiler` | print the compiler that would be used and exit |
| `-q`, `--quiet` | no per-file line |
| `-v`, `--verbose` | print compiler output even on success |

Exit codes: `0` compiled, `1` the shader is wrong (the compiler's own text is
printed, unedited), `2` no compiler or a bad command line.

As a module, `compile_shader()` returns `(bytes, engine_name)` and
`write_inc()` writes the header; `src/extras/shaders/make_incs.py` uses it that
way.

## Two engines, and why they do not agree

`fxc` runs the compiler from the Windows SDK. `d3dx9` calls
`D3DXCompileShader` in `d3dx9_43.dll`, which is the same compiler engine as the
June 2010 SDK, `d3dcompiler_43`, version `9.29.952.3111`.

They are not interchangeable at the byte level, and that is measurable rather
than a matter of taste:

```
$ python utils/hlslc/dxso.py compare committed/neoRim_VS.inc built/neoRim_VS.inc
byte identical: False
same instructions: True
constant tables equal apart from the compiler string: True
```
The instruction stream is identical; the difference is the 8 bytes of the
shader's constant table that hold the string `Microsoft (R) HLSL Shader
Compiler <version>` and the filler after it. For `ps_3_0` they also differ in
code generation: `coralPbr_PS.hlsl` is 10724 bytes of instructions from 9.29 and
10468 from the SDK compiler, with immediates ordered differently. That is not a
flag problem - `/O0`, `/O1`, `/O3`, `/Gfa`, `/Gfp`, `/Zi` and `/Od` were all
tried, and none of them reproduces 9.29's output.

Every `.inc` committed to this tree was produced by 9.29, so:

* `auto` (the default) prefers `d3dx9` while it is installed. Regenerating an
  unchanged shader then leaves its header byte for byte as it was, so
  `make_incs.py --hlsl` on a clean tree changes nothing.
* `--engine fxc` asks for the SDK compiler. Its output is correct and the game
  accepts it, but every SM2 header gains the 8-byte version-string difference
  and `ps_3_0` code generation shifts.
* If `d3dx9_43.dll` is missing, `auto` falls back to `fxc`.

`d3dx9_43.dll` ships with the DirectX 9.0c runtime. Nothing here installs
anything, and no path to an SDK or a DLL is baked into the scripts: `--fxc`,
`--dll`, `HLSLC_FXC`, `HLSLC_FXC_PATHS` and `WINDOWS_SDK_BIN` name them when the
defaults do not fit.

## Where fxc is looked for

In order, first existing file wins:

1. `HLSLC_FXC`, then `--fxc`.
2. `HLSLC_FXC_PATHS`: `;`-separated files, directories or globs.
3. `WINDOWS_SDK_BIN`: a `bin` root, a version directory inside one, or a
   directory holding `fxc.exe`.
4. `%ProgramFiles(x86)%\Windows Kits\10\bin`, then `%ProgramFiles%` and
   `%ProgramW6432%`: newest `10.0.*` version directory, `x64` before `x86`.
5. The same `Windows Kits\10\bin` tree on every fixed drive, so a kit installed
   outside `Program Files` is still found without naming a drive.
6. `fxc` on `PATH`.
7. `%DXSDK_DIR%\Utilities\bin\x86\fxc.exe` and `x64`, for an old SDK.

If none of them exists, the error lists every location it tried and says how to
point it somewhere else.

```
$ python utils/hlslc/hlslc.py --print-compiler
G:\Windows Kits\10\bin\10.0.28000.0\x64\fxc.exe
```

## Regenerating the shaders in this tree

```
python src/extras/shaders/make_incs.py --hlsl
```

compiles every `*_VS.hlsl` and `*_PS.hlsl` in `src/extras/shaders` into
`src/extras/shaders/obj/<name>.inc`; `--glsl` regenerates the GLSL string
headers. Shader model defaults to `vs_2_0`/`ps_2_0` by suffix and is `3_0` for
the `coralPbr` set; variants such as `coralPbrWorldTEX1_VS.hlsl` are ordinary
files that `#define` and `#include` the base source, so they need no table here.
`--engine fxc` and `--fxc PATH` are passed through to the tool.

One shader on its own:

```
python utils/hlslc/hlslc.py src/extras/shaders/neoRim_VS.hlsl vs_2_0 src/extras/shaders/obj/neoRim_VS.inc
```

A source with several entry points, one header per pass - `coralHDR.hlsl` is
built this way, and it is not in `make_incs.py` because whoever changes it
should name the passes:

```
for pass in Bright Blur Average Tone; do
  python utils/hlslc/hlslc.py src/extras/shaders/coralHDR.hlsl ps_2_0 \
      src/extras/shaders/coralHDR_${pass}_PS.inc --entry $pass --engine fxc
done
```

Sources the game compiles itself at startup (`coralwater_VS.hlsl`,
`coralwater_PS.hlsl`) are skipped: their `.inc` is the shader text as a C
string, not byte code.

## Checking a header by hand

The committed content of a header is what `git show` prints, so compare against
that rather than against the worktree file, whose line endings depend on the
checkout:

```
git show HEAD:src/extras/shaders/obj/neoRim_VS.inc > build/neoRim_VS.committed.inc
python utils/hlslc/hlslc.py src/extras/shaders/neoRim_VS.hlsl vs_2_0 \
    build/neoRim_VS.inc -o build/neoRim_VS.cso
fc /b build/neoRim_VS.committed.inc build/neoRim_VS.inc
```

`fc /b` prints `FC: no differences encountered` and exits 0 when the bytes
match, which they do for the 9.29 engine and every SM2 shader in the tree. The
same command against the `.cso` the tree keeps in `obj/` checks the object
itself.

When `fc` reports a difference, `dxso.py compare` says what moved - the version
token, the constant table comment, or the instruction stream:

```
python utils/hlslc/dxso.py compare build/neoRim_VS.inc \
    built-with-fxc/neoRim_VS.inc
byte identical: False
same instructions: True
constant tables equal apart from the compiler string: True
```

## Notes

* Includes are resolved by the compiler from the source file's own directory,
  so `#include "lighting.h"` works from any working directory, and line numbers
  in diagnostics are the real ones. In `fxc` runs that is an explicit `/I`.
* `--engine d3dx9` reports the compiler's errors without the file name (the
  interface has no place to pass one), but with the real line and column; the
  tool prefixes the source name it was asked to compile.
* The header writer emits LF, twelve bytes a line, four spaces of indent and the
  closing brace on the last data line. That is the layout of the committed
  headers, and with `core.autocrlf` in effect git sees no change from it.
