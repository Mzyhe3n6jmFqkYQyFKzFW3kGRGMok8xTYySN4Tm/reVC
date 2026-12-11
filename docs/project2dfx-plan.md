# 2D Effects Layer (Project2DFX): Survey and Phased Plan

## Overview

The game draws its light effects as additive billboards queued by the world and
flushed by `CCoronas`. The pass is small and correct, but it is built around a
56-slot table and one immediate-mode draw per sprite, so it drops most of the
map's lights and pays a draw call (and a texture bind) for every one that
survives. This document surveys what exists, says what a batched layer replaces,
fixes the data model, and splits the work into four phases that can be
implemented and accepted one at a time.

Phase (a) - a batched renderer with the same look - is the deliverable of this
task. Phases (b)-(d) are planned, not implemented.

| Phase | Title | Changes | Acceptance |
| :--- | :--- | :--- | :--- |
| **a** | Batched renderer, same look | `src/renderer/Coronas.cpp`, `Coronas.h`; setting `[Rendering] CoronaBatch` | Same picture at a fixed camera with the setting on and off; draw calls per frame fall from one per sprite to one per texture |
| **b** | Distance scaling and fade | Pool size, per-entry draw distance, registration decoupled from the render list | A street of lights stays visible to the camera's far clip, fades instead of popping |
| **c** | Occlusion and sorting | Amortised line-of-sight, depth-sorted batches | Lights behind walls do not leak; no per-sprite ray cost in the frame |
| **d** | New effect types | Sun glare pass, neon/window flicker | New look, old data still works unchanged |

---

## 1. What exists today

### 1.1 `CCoronas`: the live set

`src/renderer/Coronas.h` and `Coronas.cpp` own the whole pass.

- **Capacity.** `CRegisteredCorona aCoronas[NUMCORONAS]` with
  `NUMCORONAS = 56` (`src/core/config.h:113`). That is the *entire* live set for
  the frame: map lights, vehicle lights, weapon flashes, script coronas and the
  sun and its flare all compete for the same 56 entries. `RegisterCorona`
  silently gives up when the table is full (`Coronas.cpp:148`), so which street
  lights exist in a frame depends on registration order, not on what the camera
  can see.
- **Identity.** Each corona is keyed by a `uint32 id` the caller builds, usually
  `(uintptr)entity + effectIndex`. The id is what makes a registration an update
  of the entry from the last frame instead of a new one, and it is why a light
  whose entity stops being processed fades out instead of disappearing.
- **Registration** (`Coronas.cpp:118`). Rejects the entry outright when
  `sq(drawDist) < distance²` in 2D. With `useNearDist` (the map's
  `LIGHTFLAG_LONG_DIST`) it also rejects anything closer than 35 m and ramps
  alpha from 35 m to 50 m, which is how street lights avoid sitting in the
  player's face.
- **Per-entry state** (`Coronas.h:6`): position, colour, alpha, `size`,
  `drawDist`, `nearDist`, texture, `flareType`, road-reflection flag, LOS flag,
  streak flag, plus the six-entry history the streak renderer draws from.
- **Fade** (`CRegisteredCorona::Update`, `Coronas.cpp:716`). `alpha` is the
  target, `fadeAlpha` the value used for drawing; both ramp at 15 units per
  game-time unit. `fadeAlpha` falls when the entry is off screen, blocked, not
  registered this frame, or has `alpha == 0`; it rises when visible (`alpha >
  fadeAlpha`, with `bChangeBrightnessImmediately` snapping it after a camera
  look change). An entry whose `fadeAlpha` reaches 0 is freed on the next update,
  which is the only way a slot is returned.
- **Culling at draw time** (`Coronas.cpp:228`). `CSprite::CalcScreenCoors`
  projects the position; failure (behind the near plane, past the far plane)
  marks the entry off screen, as does a projected point outside the camera
  raster. Off screen means "not drawn this frame" and feeds the fade above.
- **Distance fade** (`Coronas.cpp:296`). Inside `drawDist` the entry is drawn;
  the alpha multiplier is 1 up to `drawDist / 2` and falls linearly to 0 at
  `drawDist`. There is no size scaling with distance beyond the projection, and
  map entries use their IDE `dist` verbatim, not the camera's LOD distance
  multiplier (`TheCamera.LODDistMultiplier` is applied by the vehicle code
  only). Corona size on screen is `size * spritew * fogscale`, i.e. an angular
  size, so it grows as the camera approaches and shrinks with distance.
- **Fog compensation.** `fogscale = Foggyness * min(z, 40) / 40 + 1`; the sprite
  is drawn with `size * fogscale` and colour divided by `fogscale`
  (`Coronas.cpp:312-341`), which keeps a light's brightness roughly constant
  through fog while letting it bloom. This is part of the look and must be
  preserved exactly.

### 1.2 The occlusion test

There are two line tests, both single rays:

1. `Render` re-tests every 2000 ms per entry with
   `CWorld::GetIsLineOfSightClear(coors, cam->Source, true, true, false, false, false, true, false)`
   (`Coronas.cpp:271`) and stores the result in `sightClear`, which drives the
   streak points.
2. `CRegisteredCorona::Update` tests **every frame** for any entry with the LOS
   flag (`Coronas.cpp:720`), against `TheCamera.GetPosition()`. The sun's corona
   is additionally blocked by cloud (`SunBlockedByClouds`).

The second one is the one that gates visibility: a blocked entry fades out over
about 17 game-time units. It is a single ray, so a light can be visible through
a one-metre gap between two walls and invisible when a lamp post clips the ray;
it also costs one collision ray per flagged entry per frame. In the shipped map
only 19 of 834 light entries set `LIGHTFLAG_LOSCHECK`, so the cost is small
today - but that is exactly the flag a wider-distance layer would want to use
much more, which is why phase (c) amortises it.

**Can the single ray be kept?** Yes, as the occlusion primitive: it answers the
question that matters ("is this point visible from the camera"), it costs one
ray, and it is already tuned by the game's data. What must change is *when* it
runs (round-robin over frames, with the 2 s cache the render pass already has,
instead of every frame) and *what it tests against* (see phase (c)). Replacing
it with a volumetric or sphere test is not needed for the look and would change
which lights fade.

### 1.3 Drawing

`CCoronas::Render` (`Coronas.cpp:228`) sets the additive state once:

```
ZWRITEENABLE   off
VERTEXALPHA    on
SRCBLEND       ONE
DESTBLEND      ONE
ZTEST          per entry: off when LIGHTFLAG_LOSCHECK, on otherwise
TEXTURERASTER  per entry
```

and then, per visible entry:

- **sprite**: `CSprite::RenderOneXLUSprite_Rotate_Aspect(x, y, z, w*fogscale,
  h*fogscale, r/fogscale, g/fogscale, b/fogscale, totalFade, recipz,
  20 * recipz, 255)` - a billboard rolled by `20 * recipz` rad, culled when all
  four corners are off screen, with an extra fade below 2.3 m camera depth;
- **`gpCoronaTexture[8]`** (`streek`): `CSprite::RenderOneXLUSprite`, the same
  quad without roll, clipped to the screen by adjusting UVs instead of culled,
  with a six-frame trail width/height from `someAngle`;
- **flares** (`flareType != FLARE_NONE`, `Coronas.cpp:347`): up to ten more
  `RenderOneXLUSprite` quads offset from the projector position by
  `flare->position` around the screen centre, with colour `(flare->c *
  corona->c) >> 8` and alpha `(totalFade * flare->alpha) >> 8`.

After the sprite loop the pass draws the streaks as `RwIm2DRenderLine` pairs
from the six-entry history (`Coronas.cpp:389`).

Every one of those calls is an immediate-mode primitive. With librw, an
`RwIm2DRenderPrimitive` is one vertex-buffer lock/copy and one `DrawPrimitive`
(`vendor/librw/src/d3d/d3dimmed.cpp`), and the texture raster is a render-state
change that flushes between them. A busy frame is therefore up to 56 texture
binds and 56 draw calls for the sprites alone, plus up to ten per flaring
corona.

**Ordering.** Nothing sorts. The blend is `ONE/ONE`, which is commutative, so
the picture does not depend on order today - including the per-entry depth
test, because no sprite writes depth. A sort is only needed once an effect is
alpha-blended (phase (d) windows will want `SRCALPHA/INVSRCALPHA`), and the
batch is the natural place to put it.

### 1.4 The map data

2dfx entries are **model-attached**, not world-placed: they live in the `2dfx`
section of an IDE and belong to the model the IDE defines.

```
2dfx
315, 14.1482, 0.0303955, 0.986919, 228, 145, 0, 200, 0, "coronastar", "shad_exp", 100, 0, 4, 0, 40, 1, 0, 0, 0
end
```

`CFileLoader::Load2dEffect` (`src/core/FileLoader.cpp:1295`) parses one row into
a `C2dEffect` (`src/renderer/2dEffect.h`):

| field | meaning |
| :--- | :--- |
| `pos` | offset in the model's own space |
| `col` | rgb + alpha |
| `type` | `EFFECT_LIGHT`, `EFFECT_PARTICLE`, `EFFECT_ATTRACTOR`, `EFFECT_PED_ATTRACTOR`, `EFFECT_SUNGLARE` |
| `light.dist` | draw distance |
| `light.range` | point-light radius (0 = no point light) |
| `light.size` | sprite size |
| `light.shadowSize`, `shadowIntensity`, `shadow` | additive ground shadow |
| `light.lightType` | `LIGHT_ON`, `LIGHT_ON_NIGHT`, `LIGHT_FLICKER`, `LIGHT_FLASH1..3`, `LIGHT_RANDOM_FLICKER`, `LIGHT_BRIDGE_FLASH1..2`, each with a `_NIGHT` variant |
| `light.roadReflection` | draws a wet-road reflection |
| `light.flareType` | `FLARE_NONE`, `FLARE_SUN`, `FLARE_HEADLIGHTS` |
| `light.corona` | the sprite texture, read by name from `particle.txd` |
| `light.flags` | `LOSCHECK`, `FOG_NORMAL`, `FOG_ALWAYS`, `HIDE_OBJECT`, `LONG_DIST` |

Effects are stored in one `CStore<C2dEffect, TWODFXSIZE>` (`TWODFXSIZE = 3000`,
`src/modelinfo/ModelInfo.cpp`), and a model keeps an index plus a count
(`CBaseModelInfo::Add2dEffect` / `Get2dEffect`). `ReInit2dEffects` clears the
store on a level reload and the IDEs are read again, so a mod that replaces an
IDE is picked up exactly like the game's own file.

Placement happens when an entity is pre-rendered:
`CEntity::PreRender` calls `ProcessLightsForEntity` when the model has effects
(`src/entities/Entity.cpp:287`). That function (`Coronas.cpp:754`) evaluates the
light type against the clock, `CTimer` and the entity's `m_randomSeed`, then:

- registers or unregisters the corona (a flickering light registers black, which
  fades it out rather than cutting it);
- feeds `CPointLights::AddLight` for the geometry light and the fog volume
  (32 slots, `NUM_POINTLIGHTS`);
- queues `CShadows::StoreStaticShadow` for the additive ground pool;
- for `EFFECT_SUNGLARE`, computes a camera-facing point on the model and
  registers a star corona whose size grows with `sqrt(distance)`.

**Which entities are processed** is decided by the renderer:
`CRenderer::PreRender` walks the visible entity list, the "invisible but wanted"
list (distance-limited entities kept for shadows), the alpha lists, the visible
building list and the valid vehicles (`src/renderer/Renderer.cpp:190`). So a
light is registered only if *its model* is in one of those lists this frame.
That is the real draw-distance limit for map lights, not `light.dist`: a
building culled at 300 m stops registering its coronas even when its `dist` is
2000.

### 1.5 Textures

`gpCoronaTexture[9]` is read from `particle.txd` in `CCoronas::Init`
(`Coronas.cpp:55`):

```
coronastar, corona, coronamoon, coronareflect, coronaheadlightline,
coronahex, coronacircle, coronaringa, streek
```

Map entries name their own texture in the IDE row (usually `coronastar`,
`corona`, `coronahex`), read once per row with `RwTextureRead` and destroyed with
the effect. That means the set of textures in the pass is open-ended: a mod can
introduce any texture from `particle.txd` and the renderer must not assume the
nine names. This is why the batch has to group by texture pointer at run time
rather than by an enum.

### 1.6 Where the frame draws them

- `RenderScene` -> `CCoronas::RenderReflections()` (`src/core/main.cpp:1071`)
  while the roads are still being drawn, then
  `CCoronas::RenderSunReflection()` (`main.cpp:1082`).
- `RenderEffects` -> `CCoronas::Render()` (`main.cpp:1120`), after the shadows,
  glass and particles, before `CParticle::Render`.
- The `NEW_RENDERER` path has the same three calls in `MattRenderScene` /
  `RenderEffects_new` (`main.cpp:945`, `1034`, `1041`).
- `CGame::Process` calls `CCoronas::DoSunAndMoon()` (`src/core/Game.cpp:928`)
  once per frame, which registers the sun core and, above the horizon, the sun
  corona with its flare.

`RenderReflections` is already buffered: it fills the shared 64-sprite
`CSprite` buffer and flushes once. `RenderSunReflection` builds an Im3D strip
and draws it in one call. Only the main sprite loop is one-draw-per-sprite.

### 1.7 Numbers from the shipped map

Counted over the `2dfx` sections of the IDE files of a plain Vice City install:

| | count |
| :--- | ---: |
| 2dfx rows | 1069 |
| `EFFECT_LIGHT` | 834 |
| `EFFECT_PARTICLE` | 63 |
| `EFFECT_PED_ATTRACTOR` | 162 |
| `EFFECT_SUNGLARE` | 10 |
| light draw distance min / mean / max | 3 / 101 / 2000 |
| lights with `dist >= 100` | 709 |
| lights with `LIGHTFLAG_LOSCHECK` | 19 |
| lights with a fog flag | 142 |
| lights with `roadReflection` | 7 |
| lights with a flare | 15 |
| point-light radius non-zero | 145 |

Against 56 slots, and with only the entities inside the render list registering
at all, a district at dusk drops most of its 700-odd nearby lights. That is the
gap this project closes.

---

## 2. What the batched layer replaces

| today | after phase (a) |
| :--- | :--- |
| one `RwIm2DRenderPrimitive` per sprite (one VB lock, one draw) | one primitive per (texture, depth-test) group, holding every sprite of that group |
| one `rwRENDERSTATETEXTURERASTER` set per sprite | one per group |
| per-sprite `rwRENDERSTATEZTESTENABLE` toggle | one per group, sprites grouped by the flag |
| no ordering | grouped by texture, then sorted by camera depth (the depth key is what phase (c) uses) |
| `CSprite::m_f2DNearScreenZ`/`Far` left over from whatever drew last | initialised by the pass itself |

What does **not** change in phase (a), on purpose:

- the blend (`ONE/ONE`, vertex alpha on, depth write off) and therefore the
  picture of overlapping lights;
- the per-sprite maths: projection through `CalcScreenCoors`, the `20 * recipz`
  roll, the 2.3 m near fade, screen clipping for the unrotated sprite, UV
  clipping, the fog scale, the flare colour and alpha shifts;
- registration, the 56 slots, the fade ramps, the LOS flags and the streaks.

The depth test flag stays per sprite because it is a look decision made by the
data (`LIGHTFLAG_LOSCHECK`), not by the draw order: a grouped batch with the
depth test forced on would hide the sun behind the horizon, and one forced off
would put every street light through a wall.

---

## 3. Data model

### 3.1 What a 2dfx entry is today

Nothing about placement changes. An entry is a `C2dEffect` owned by a model:
`pos` in model space, `col`, `type`, and the type-specific union. The world side
is the entity: `pos = GetMatrix() * effect->pos` every frame, so the effect
follows a moving vehicle and a static building equally. The identity used for
the live table is `(uintptr)entity + effectIndex`, which is stable for as long
as the entity lives.

### 3.2 What the new layer reads

The layer reads the same store, in the same way, and must keep doing so:

- `CModelInfo::GetModelInfo(index)->GetNum2dEffects()` /
  `Get2dEffect(i)` - the only access path, so a mod's `2dfx` section works
  unchanged and is reloaded with the level;
- `effect->type`, `effect->col`, `effect->light.*`, `effect->pos` - no
  parallel side table, no conversion step, no new file format;
- nothing may be flattened into a world-space list at level load, because
  effects follow entities and entities stream.

Phase (b) adds a *query on top of* that, not a copy: an index from effect
places to entities, so the pass can ask "which 2dfx entries are within N
metres of the camera" without waiting for the renderer's cull to admit the
model. It has to be rebuilt when a scene is rebuilt (the mod loader already
does that for the effect store) and has to tolerate an entity being removed.

Phase (d) adds effect kinds. The safe shape is a new `type` value that reuses
`pos`/`col` and the union, with the IDE row parsed into it, so old rows and old
builds keep working and a mod only gains a new type by naming it. Adding fields
to `C2dEffect` would change `VALIDATE_SIZE(C2dEffect, 0x34)` and every row
parser, so it is a last resort.

---

## 4. Phases

### Phase (a): batched renderer, same look

**Scope.** `src/renderer/Coronas.cpp` only. Collect each sprite and flare quad
into a small fixed arena, stamp the six `RwIm2DVertex` of each quad with the
same maths `CSprite::RenderOneXLUSprite[_Rotate_Aspect]` uses, then group the
quads by `(depth test, texture)` and draw one primitive per group. Sort key
ends with camera depth, far to near, which is inert under additive blending but
is the hook phase (c) needs. Add the setting `[Rendering] CoronaBatch`
(default on) with a debug-menu row so the old path stays available.

**Acceptance.**
- both MSBuild targets build;
- the game runs from a fixed camera at a fixed time and weather, and the shot
  with the setting on is the same picture as with it off (same camera, same
  clock, no traffic in the view): the corona count and placement are identical,
  the flares are identical, the streaks are identical;
- the pass reports "N sprites in M draws" and M falls from N to the number of
  textures in use (typically 1-4), including the frame where a mod texture is
  in play;
- with the setting off, `M == N` and the counter line proves the old path is
  the one that ran.

### Phase (b): distance scaling and fade

**Scope.**
- Give the live table room: replace the 56-slot array with a growable pool
  (the store pattern the rest of the tree uses) and a free list, keeping the
  56-entry behaviour only as the initial allocation so nothing that reads the
  array size breaks.
- Scale map entries' draw distance with the camera's `LODDistMultiplier` the
  way the vehicle lights already do, and keep the `dist/2` fade curve.
- Register from the 2dfx index of the phase above when the camera is within
  range, instead of waiting for the entity to enter the render list, so a
  building's lights do not disappear at the building's cull distance. The
  point lights and shadows stay tied to the render list: those cost geometry
  work and are capped separately.

**Acceptance.** A long straight street stays lit out to the camera's far clip;
a light that crosses the old cull boundary fades over the same distance curve
instead of popping; the frame's corona count is bounded (log line, no runaway
growth while driving); the visible set is unchanged at the old cull distance,
so no light is lost where the old path drew it.

### Phase (c): occlusion and sorting

**Scope.**
- Move the LOS test off the per-frame path: round-robin a fixed budget of rays
  per frame, cache the answer per entry (the render pass already caches for
  2000 ms), and keep the single-ray primitive and the same collision flags so
  the fade behaviour is unchanged.
- Test against the camera's actual eye point once per entry per check, and keep
  the sun's cloud block separate.
- Sort each batch back to front; harmless under additive, required once
  alpha-blended effects exist, and it provides the correct order for the
  reflection and window effects of phase (d).

**Acceptance.** No entry costs a ray more than once per cache window (counter
in the log); a light behind a wall is as hidden as it is today frame for frame;
a light that the old per-frame test would have flickered on a grazing wall is
either stably hidden or stably shown, never strobing; sorting changes nothing
in an additive-only frame (shot compare against phase (a)).

### Phase (d): new effect types

**Scope, in order of value.**
1. **Sun glare** as a screen-space pass: the 10 `EFFECT_SUNGLARE` entries place
   the point on the model; drawing every one of them as a star corona in the
   sprite pass is both expensive and inaccurate up close. A small set of
   screen-space streaks/ghosts computed from the sun's clamped screen position
   is what the effect is supposed to look like.
2. **Window and neon lighting**: a time-of-day driven emissive quad kind that
   reuses the 2dfx row's `pos`/`col` and a texture from `particle.txd`, with
   the flicker patterns the light types already define (`LIGHT_FLICKER`,
   `LIGHT_RANDOM_FLICKER`, `LIGHT_FLASH1..3`). This is where the batched,
   sorted, alpha-blended pass earns its keep.
3. **Corona variants**: per-entry size/alpha curves, so a mod can ask for a
   long-distance glow without inventing a new type.

**Acceptance.** Each new kind is additive to the data: a plain install and a
mod that only has `EFFECT_LIGHT` rows look and behave exactly as before; the
new kinds appear only where a row asks for them; the batch count stays within
one draw per texture per blend mode.

---

## 5. What can be verified without the game

- **Data**: the 2dfx parser, the store and the model index are pure functions
  of the IDE text. A dump of `model -> effects -> (pos, col, dist, size, flags)`
  for the shipped IDEs is a fixture that pins the data model through every
  phase, and it can be produced by a small tool that walks the IDE files.
- **Batch grouping and vertex stamping**: the quad maths is deterministic given
  a camera matrix and a list of coronas. A small harness that feeds a fixed set
  of entries through the batch and writes the vertex list out as text can be
  compared between the old and the new path; identical vertices for the same
  input proves "same look" without a frame.
- **Screenshots**: the test bridge (`src/extras/testbridge.cpp`, on with
  `[Debug] TestBridge`) can place the camera (`cam pos`, `cam look`,
  `cam angle`), set the clock (`time h m`) and the weather (`weather n`), and
  write `opencode-shot.png` on demand. `coronas batch on|off` flips the batched
  pass at run time and `coronas field <n>` lays a fixed field of test coronas in
  front of the camera, so two shots of one run differ in the renderer and in
  nothing else. The same camera, clock and weather with the setting on and off
  is the phase (a) acceptance shot.
- **Draw counts**: the pass counts sprites and draw calls itself and writes one
  line every couple of seconds (`coronas: N sprites in M draws (batched|per
  sprite)`), which is the number that has to fall.

### Phase (a): what was measured

One run, one camera, night, clear weather, the test field of 32 coronas on top of
the street lights of the view:

```
coronas: 47 sprites in 47 draws (per sprite)
coronas: 47 sprites in  2 draws (batched)
```

The two screenshots of that pair differ by less than two consecutive frames of
the same setting: mean absolute channel difference 0.19 over the frame, and in
the band that holds the corona sprites the largest difference (41) is under the
frame-to-frame noise of the per-sprite path itself (44). Nothing in the picture
moved except the traffic.

---

## 6. Non-goals

- No change to `CPointLights` (the fog volumes and geometry lights) in any
  phase: they are a different budget and a different look.
- No new file format, no converted map data, no cache. If a phase ever needs
  precomputation, it has to be derivable from the IDE text at load.
- No change to the corona textures or their names.
