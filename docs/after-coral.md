# After Coral: the work that survives it

Coral's own finish line lives in `docs/status.md`, which is the per-round log and
a local file. This is the other half: the work that was deliberately **ordered
after** Coral and the two backends, kept here so it survives a clean checkout.
One item per section, each with where the code is and what proves it done.

The ordering is the owner's, from the local notes it came from:

1. the lighting and the shadows roughly right on the old backend;
2. then the main line onto Direct3D 12 and Vulkan, both together;
3. then the list below - the custom shader manifest first among them, because it
   is a data format and a format designed before the reflection it needs exists
   would bake in a limitation that no longer applies.

Steps 1 and 2 are done: `build.bat` with no argument builds Direct3D 12 and
Vulkan, and d3d9/gl3 are deprecated. Everything below is still open unless it
says otherwise.

---

## 1. Custom shaders declared in the materials TOML

A material names a shader, the way a Unity material does, and the table sets that
shader's properties. This is the largest item and the one with the most written
about it, because the schema decides how much of it is generated later.

**What it needs, in the order that keeps it honest:**

1. **A shader manifest next to the source**, `shaders/<name>.toml`: entry points
   and profiles, the `#define` variants to precompile, and the property list
   (`name`, type, default). The variant list is not optional - the `coralPbr`
   family is already several vertex variants generated from defines, so "a
   shader" here means "a shader and its variant table".
2. **A fixed material constant block** every custom shader must accept
   (`c60..c63`, say: albedo tint, roughness/metalness, emissive, scrolling
   offset). D3D9 has no reflection that can be trusted at runtime without d3dx9,
   so properties cannot be discovered from the compiled program; a declared,
   fixed block is what lets a TOML set values without a compiler in the loop.
   OpenGL can look a uniform up by name and is the easy half.
3. **`shader = "<name>"` in `materials/<txd>.toml`**, plus a `[properties]`
   table for overrides. Unknown name, or a shader that fails to compile, falls
   back to the built-in PBR rather than drawing nothing.
4. **Render state declared in the manifest** (blend, depth write, cull,
   two-sided, alpha test). Without it a custom shader cannot do transparency at
   all, and the first request would be a neon sign or water.
5. **Hot reload for both levels**: materials already reload in about 20 ms; a
   shader reload means recompiling and re-uploading, fine as a deliberate
   action.

**Phasing:** manifest + fixed block + one example shader that is visibly
different in one frame; then variants from the TOML; then render state. The risk
to watch is variant explosion - every define combination costs a compile and a
byte array in the exe.

**Where:** `src/renderer/CoralMaterials.cpp` is the table parser, and it has no
`shader` key today; `gamefiles/materials/README.md` is the schema document that
has to grow the section.

**Acceptance:** one example shader compiled from its manifest draws a surface
that is visibly different in a described frame; a missing, unknown or
failing-to-compile shader falls back to the built-in PBR and says so once; a
table edit reloads without a restart.

---

## 2. Fonts (TrueType): two named items

**(a) The main menu's face is wider than the retail font.** Add a horizontal
scale (~0.92-0.95) **for that style only**, in the advance/width path of
`CTrueTypeFonts`, and leave body text alone. There is no per-style horizontal
scale today - only the global `CFont::Details.scaleX` and `SCREEN_SCALE_X`.

**(b) The vehicle name should use the same handwriting face as the zone name**,
keeping its size and baseline. The hook already exists: the zone label sets
`CFont::SetZoneText(true)` (`src/renderer/Hud.cpp:910`) and
`TrueTypeStyleFor` (`src/renderer/Font.cpp:212`) only picks `TTF_STYLE_ZONE`
when it is set. The vehicle name does not set it - it calls
`CFont::SetFontStyle(FONT_BANK)` at `src/renderer/Hud.cpp:1013` and prints at
line 1019.

**Acceptance:** the same menu string measures narrower by the chosen factor and
nothing else on that screen moves; the vehicle name draws in the zone face at
its old size and position, and body text, the zone name and the money counter
are unchanged.

---

## 3. Generated LOD near field

The chunk bake's close-up quality: seams between a tile and the real models,
texture blur, and near-field artefacts at the switch distance. This is why
`[Lod] Mode` still defaults to `original` (`src/renderer/LodGen.cpp:80`,
`ModeIndex = LOD_MODE_ORIGINAL`), and the switch is live, so the fix can be
measured against the map's own LOD models in one session.

**Where:** `src/renderer/LodGen.cpp`, the tile cache under `cache/lod/`, and the
`[Lod]` block in the README for the knobs that matter (`Detail1..4`,
`TextureLevels`, `AtlasSize`, `Fade`).

**Acceptance:** a described near-field pose (kerb, wall foot, a facade at the
hand-over distance) in `generated` mode, with no visible seam, no hole over the
switch distance and no blank where the real models stop; then the default flips
in the settings sample and the README.

---

## 4. Project2DFX phases b-d

Phase (a) shipped: the batched corona renderer took 47 draws to 2. What is left
is the layer the phase list names:

- **(b)** real draw-distance scaling and fade - the effects follow the far
  clip instead of stopping at a fixed distance;
- **(c)** occlusion and sorting - amortised occlusion rays across frames rather
  than per corona per frame;
- **(d)** new effect types - sun glare and neon.

Specification and numbers: `docs/project2dfx-plan.md`. Code: the live set is
`src/renderer/Coronas.cpp`.

**Acceptance:** per phase, a same-camera pair that isolates the change (distance
sweep for (b), occlusion hit rate and cost for (c), one described night frame
for (d)), with the frame time in the report.

---

## 5. The `stores-handles` chain, cherry-picked

A finished branch that was never merged. In order:

| commit | what |
| :--- | :--- |
| `393ec130` | stores/handles/limits |
| `aad91bd7` | reclaim chain |
| `d35b4190` | docs |
| `c475ee47` | accounting reclaim + streaming window from the budget |

Branch `stores-handles`, kept in the `stores` worktree and not in `miami`.

**Acceptance:** the branch's own docs commit states the accounting numbers; a
load/unload cycle returns the committed bytes to the budget (the log's per-phase
`load:` lines and the memory window are the instrument), the far field still
fills in, and `git grep` for machine paths is clean after the rebase.

---

## 6. Lamps, measured at night

`CoralLights` is written and wired (per world batch: `SelectForAtomic` then one
constant upload) and builds a light store from the map's 2dfx rows plus
`data/lights.toml`. What was never captured is the measurement: the `Lights = 0`
A/B, and the 8/32-light cost curve. The debug terms run put the lamps term
(view 11) at **0.00 on both backends** at a noon pose, which says nothing about
the path - it only says there are no lamps in that frame.

**Acceptance:** a night pose with lamps in frame, `Lights` on/off at one aim
with the clock frozen, a control pair under a level, the per-cell selection cost
and the frame time at 8 and 32 lights, and the night frame described.

---

## Closed, and why - do not reopen these

- **Vulkan HDR** - implemented; the frame is still owed. A
  `R16G16B16A16_SFLOAT` scene image per in-flight frame, the world drawn into
  it, and one resolve pass onto the swap chain: exposure, Coral's ACES or
  Reinhard curve with the white point, then the display encode. The HUD, radar
  and fonts keep drawing into the swap chain image after the resolve. Bloom and
  eye adaptation are absent on this backend by design (the shader comment says
  so), and the pixel probe is inert as on Direct3D 12. **Compile-verified only**
  - `build.bat Release vulkan` and `Release d3d12` both pass and no frame was
  taken, so the old acceptance (means within 20 % of the LDR frame at 12/15/18,
  nothing clipped with the HUD masked out) is still owed by whoever first wants
  a number.
- **The `[Coral] Hdr = 0` switch did nothing.** The line that reads it had been
  swallowed by a comment with a literal backslash-r backslash-n in it since the
  file was added, so the frame could not be turned off by the file; restored
  (`CoralHDR.cpp`).
- **The Vulkan coral pixel shader was a stale blob.** `coral.hlsl`'s view-1
  magenta marker (`1f9093a`) was never regenerated into `obj/coral_ps.inc` -
  exactly the "a debug view in the source and not in the module" trap. The blob
  is regenerated, and the other eleven `.inc` files reproduce byte-identically
  from the same generator, so the diff is the marker and nothing else.
- **VRAM formats declared per material.** Implemented, not pending:
  `src/renderer/CoralMaterials.cpp` parses `format` (line 382), accepts
  `normal`, `colour`, `colour-bc1` and `colour-bc3`, blocks in game (no d3dx9,
  no GL compressor) and caches to `materials/.cache/<file>-<format>.dds`. The
  sizes and the measured picture delta are in `gamefiles/materials/README.md`.
- **"The test install must stay in fullscreen for screenshots."** Superseded.
  Windowed is the standard now: 1280x720 lets several sessions run at once and
  makes d3d9 and d3d12 produce the same frame size. The one rule that survives
  from that section is coordination, and it lives in the local notes: do not
  edit `revc.toml` while another agent's game is running.
- **"D3D12/Vulkan is only a plan; phase 0 is the scaffold."** Both are the
  default build, `docs/d3d12-vulkan-plan.md` is now the design record rather
  than the roadmap.
- **The four Coral-finish defects** (white blowout, `ddx/ddy` in
  `coralPbr.frag`, the `VehiclePipeline` selector reading a number as text, the
  ground acne). Overtaken: gl3 is deprecated, and the rest closed in the rounds
  recorded in `docs/status.md`.
- **AO and the lights wired.** AO closed on Direct3D 12, one-sided and
  ambient-only, with the kerb strip as its record. The lamps are item 6 above,
  not this bullet.
- **"OpenGL looks more saturated than D3D9."** Explained, not ours: the
  difference is the colour-filter pass (+2.8 % chroma with it on, -4.1 % with it
  off), and the desktop looking different afterwards is exclusive fullscreen
  bypassing the compositor while the owner's system HDR saturation applies. A
  windowed comparison is the only comparable one, and gl3 is deprecated anyway.
