# Poses

A pose is chosen and **described** once, here, and then used by name. Coordinates
alone are not a pose: the same numbers mean different views through different
bridges, and a pose is only worth measuring from when a frame has been opened and
described.

Rules this file exists to keep:

- **state the convention**: `hold` is `cam pos` + `cam angle` through the free
  camera's own orbit; `aim` is `cam raw on` + `cam pos` + `cam look` through the
  matrix override. **`hold` obeys the game's camera collision and lands where the
  game allows, not where it was asked; `aim` writes the matrix after the game has
  processed its own camera and lands where it is asked** - proved by the shutter's
  `cam 70.70 -852.20 13.40 at ...` on 13 Dec. A registry entry that does not say
  which path took the frame is recording half a pose.
- **state what the frame shows**, in one line, with the date it was opened.
- **state the disqualifiers**: water, foliage, a moving ped, a shadow over the
  measured surface - anything that makes a delta unreadable.

## P1 - beach / hotel front (stress pose)

- convention: `aim`; camera `70.700 -852.200 17.500`, target `82.000 -862.000 9.500`
- clock 12:00-12:20, weather 0
- 13 Dec: hotel front, palms at the left, the sea plane sweeping the lower right,
  radar and HUD normal. The pavement in this frame is a small strip; the frame is
  dominated by the sea and the hotel wall.
- use: rotating stress runs, whole-frame means.
- not for: material deltas - the sea animates.

## P2 - hotel pool, straight down (disqualified for materials)

- convention: `hold`; camera `67.000 -864.000 12.700`, angle `0 -70`
- clock 12:18, weather 0
- 13 Dec: **the hotel swimming pool seen from 2.7 m above** - teal rippled water
  with caustic streaks filling the frame. Two consecutive frames differ by
  **9.32 levels / 24.02 %>16** with the sun pinned at 50.18 deg.
- not for: anything. Water moves every frame.

## P3 - inside the hotel geometry (disqualified)

- convention: `hold`; camera `70.700 -852.200 17.500`, angles `0 -40` and
  `180 -40`, and `67.000 -864.000 12.700` angle `90 -40`
- 13 Dec: enormous flat surfaces in close-up - a blue-grey slab with the pool below
  it, and a mustard slab over black shapes. The free camera sits inside or behind
  the hotel's surfaces, not on the forecourt.
- not for: anything; there is no recognisable surface to attribute a delta to.

## P4 - courtyard, camera at 14.5 m and at 3.2 m (both disqualified)

- convention: `hold`; camera `36.000 -860.000 14.500` angle `0 -35` and
  `36.000 -860.000 3.200` angle `0 -22`; player `36.000 -860.000 11.500`
- 13 Dec, clock 12:18: **large flat slabs in close-up** - a black face with a green
  slab and a dark brown slab at 14.5 m, and a dark brown slab beside an olive face
  at 3.2 m. No cobbles, no kerb, no recognisable surface; the free camera is inside
  or behind the buildings that stand there.
- not for: materials, at either height.

## P4b - courtyard (shadow work; description owed)

- convention: `aim`; camera asked `36.000 -860.000 13.000` in the shadow runs
- 13 Dec: used for the shadow contact measurements; the aim as asked was not the
  aim that was drawn once (`33.800 -858.520 11.720`), which is why the shutter
  states the render camera.
- use: shadows. For a material delta it needs its own described frame first.

## Owed

- **a pavement pose that a frame proves**: cobbles or kerb, one material, sunlit,
  no water, no foliage, no moving ped. The candidates above all failed; the next
  attempts should be taken on the open street, described, and added here before any
  material measurement is made.

## Tools owed

- **texture naming**: `coral textures dump all` names the rasters a frame drew, and
  this build does not have the command (the Direct3D 12 checkout does). Until it is
  ported, a crop is qualified by its description and the coverage line
  (`coral coverage: world N (match M, maps K) | packed P, albedo A`), not by name.

## P5 - beach front, eye height, aim (disqualified: inside the building)

- convention: `aim`; camera `70.700 -852.200 13.400`, target `80.000 -857.000 12.600`
- 13 Dec, clock 12:18: the shutter proves the camera landed exactly (`cam 70.70
  -852.20 13.40 at 0.886 -0.457 -0.076`), and the frame is a **dark interior** -
  a blue-grey field, a thin light shaft, and a maroon slab at the bottom. At 17.5 m
  the same x,y is above the roof and shows the sea; at 13.4 m it is inside.
- not for: materials. `aim` is not the problem here - the coordinates are.

## P1-rect - the cobble corner of the beach pose (a region, not a view)

- pose: P1 (`aim`, camera `70.700 -852.200 17.500`, target `82.000 -862.000 9.500`)
- rect: **x 0..384, y 270..1080** - the left column of the frame, which the cell
  scan put at 2.58-3.39 levels between two frames ten seconds apart while the
  top-centre cell (the horizon) moved by 42.78.
- 13 Dec: the frame at this pose is **dark** (whole-frame means 15.9-37.6 across
  runs at the same clock and sun), and its brightness moved **37.6 -> 30.0 between
  two consecutive frames** in one run and **0.04** in another. So the scene is not
  settled when the gates run: the sky/weather blend is still moving several
  seconds after the launch, and it dominates everything a material delta would be.
- status: rect chosen, gates not yet passed. The next attempt waits for the sky to
  settle (two frames of the same state agreeing first), then runs the gates **on the
  rect**, then the four stages.

## P1-rect, first measured row (no material effect - the rect is not the covered surface)

- 13 Dec, all proofs passed in one run: scene settled on the whole frame
  (1.11 then **0.79** levels, budget 90 s), gate (b) on the rect **0.07**, gate (a)
  on the rect **1.34 / 0.00 %>16**, reload proof **0.31**, sun elevation
  **50.18 .. 50.18 (spread 0.00)**, table generation moved on every state.
- the four stages over the rect came out **flat**: albedo 0.93, five maps 0.08,
  full vs plain **0.96**, restored full vs full 0.96 - while the **control pair is
  3.91**, i.e. bigger than every delta.
- so the rect is not the surface the table covers, or it is in shadow: the frame is
  dark (whole-frame means 15.9-21.1). The instrument is complete; the region is
  wrong. Next: choose the rect from the **coverage line** (which atomics matched the
  table) or after porting `coral textures dump all`, and prefer a sunlit patch.

## Why P1-rect measured nothing: the view is in shade

- 13 Dec, P1's pose, clock 12:18: the frame is **still** (whole-frame 0.05 levels
  between two frames) and **completely shaded** - Coral's sun term (debug view 10)
  is above 200 in **1 %** of the frame, and 0.00 in every cell but one (0.04-0.16 in
  the corners).
- so every material delta over that rect had no range to move on, which is the
  same effect the reference line measured as **19.89 lit against 7.28 shaded**.
  The flat row was the surface, not the instrument.
- criterion for the next pose, from the instrument: **the rect's sun term must be
  above 200 in >= 90 % of its pixels**, checked with `coral debug view 10` before
  any delta. A pose is sunlit or it is not, and the debug view says which without
  a picture.

## Correction: the sun-term reading was the HUD, not the scene

- 13 Dec, P1's pose, clock swept 12:00 -> 15:00 in `coral debug view 10`:
  **>200 in exactly 1.03 % of the frame and >128 in exactly 1.7 %, at every hour**,
  while the frame's own mean rose from 16.7 to 28.5. A constant mask is the HUD.
- so **the debug view does not reach the world surfaces in this build**: the debug
  branch is in Coral's shaded shader, and this view's world is drawn by the
  LodGen "world" pipe, which carries a different shader. The earlier claim "P1's
  view is in shade" is **withdrawn** - the instrument was not reading the scene.
- consequence: ">90 % sunlit" cannot be checked with `coral debug view 10` until the
  world pipe's shader carries the same debug branch. Until then the only sunlit
  evidence is the frame's own response to the hour (16.7 at 12:00 -> 28.5 at 15:00
  at this pose), which says the view does receive the sun but not where.

## The world permutation already has the debug branch - so the question moves

- `coral.hlsl` carries the debug branch inside the `derived > 0.5` (world) path, and
  this view's coverage line says `world 41616 (41616 shaded)` - every world atomic
  goes through Coral's shaded path. So the constant 1.03 % mask is **not** a missing
  shader branch.
- what this build lacks is the **instrumentation**, not the branch: its coverage line
  has no `match M, maps K` and no `packed P, albedo A`, and there is no
  `coral textures dump all`. The Direct3D 12 checkout has both.
- so the next probe is one line: print `misc[3]` (the value the shader reads as
  `debugView`) in the shutter, and send `coral debug view 10` - if the record says 0,
  the bridge sets `Coral::DebugView` but the frame record is written from another
  value, which is a two-line fix; if it says 10, the shader's branch is being taken
  and the mask is telling the truth about a scene whose sun term really is ~1 %.

## The debug view is inert on the world: two frames, one with `debug view 12`, identical

- 13 Dec, one pose, one clock, four seconds apart: plain **15.9 / 19.7 / 14.2**,
  `coral debug view 12` **15.9 / 19.7 / 14.2**, difference **0.00 levels / 0.0 %>16**.
- the shader branch exists (inside the world path of `coral.hlsl`) and the frame
  record is written with `frame.misc[3] = (float)DebugView` per frame, so the break
  is between that record and what the shader reads as `misc.w` - the world's lighting
  record is uploaded somewhere else, or `coral debug view` sets a different variable
  from the one the record uses.
- until that is found, **no debug view can decide a pose** on this build, and the
  sunlit criterion waits for the porting notes on `match/maps` and
  `coral textures dump all` from the Direct3D 12 line.

## R1 - open road, sunlit (the material pose)

- convention: `aim`; camera `70.000 -860.000 17.000`, target `82.120 -867.000 11.000`
  (yaw ~120), clock 15:00, weather 0. Player parked at `70.7 -900 11`.
- 13 Dec: **sunlit by the instrument** - `coral debug view 10` gives **p50 87.3,
  p90 91.0** inside the centre crop, against 12-18 on the shaded forecourt. Frame
  mean 99.8/82.8/75.0.
- this is the pose a material row should use: an open road, the surface the table
  covers (`road2_256`), and the sun reaches it.

## The defect this pose exposes: the lighting alternates frame to frame

- at R1, with the shutter proving **`time 15:00`**, **`cam 70.00 -860.00 17.00`** and
  **`casters 655 verts 15804`** on every line, consecutive frames come out at
  **29.6/34.4/21.9** and **92.3/79.3/72.3** - **55.87 levels apart, 100 %>16**.
- so a fixed pose, a pinned clock and an identical caster set still produce two
  different pictures on alternate frames: **the sun/shadow term flips between
  shaded and sunlit per frame**. That is a new and sharp entry, and it is why no
  pair on a sunlit surface has held still yet.

## R1 - the material row (13 Dec, one run, every proof passed)

| proof | result |
| :--- | ---: |
| settle (whole frame, budget 90 s) | 13.39 -> **0.38** |
| gate (b), consecutive, on the rect | **0.13** |
| gate (a), 10 s apart, clock pinned | **0.80** |
| reload proof (same table, forced reload) | **0.39** |
| sun elevation over the states | 36.06 .. 36.26, **spread 0.19** |
| control: plain vs plain2 | **0.09** |

| stage | levels | %>16 | %>32 |
| :--- | ---: | ---: | ---: |
| albedo override vs plain | **0.46** | 0.00 | 0.00 |
| five maps vs albedo+normal (packed) | **7.07** | 13.06 | 3.14 |
| full vs plain | **7.01** | 12.61 | 2.95 |
| restored full vs full | 7.01 | 12.64 | 2.95 |

Beside the other two lines at their matched poses:

| stage | Vulkan | D3D12 | reference |
| :--- | ---: | ---: | ---: |
| full vs plain | **7.01** | 7.28 | 4.52 |
| packed | **7.07** | 7.24 | 7.37 |
| albedo | **0.46** | 11.90 | 8.99 |

**The row answers the question it was for**: the **packed stage is identical within 2 %**
on all three lines (7.07 / 7.24 / 7.37), so the table is read the same way everywhere;
the totals differ **only** in the albedo stage, where Vulkan moves **0.46 levels** against
8.99 and 11.90 - i.e. **the albedo replacement is not reaching the surface on this
backend**, and that is now a named defect with a number rather than an impression.

The %>16 share differs from the other lines because the crop and pose differ; the
level deltas are the comparable quantity, and they agree where the mechanism does.

## R1 crop identity: the overridden material is at the frame's right edge, not in the rect

- the albedo override for `kbpavement_testconc` is **bound with its own view and a
  valid image** (`bound view ...B950 image ...90D0 | owned view ...1ED0 image ...2AFD`
  - different view), so the binding is real.
- and it changes exactly the pixels where that material is drawn: whole-frame
  `albedo vs plain` = 0.60 levels, 0.15 % >16, **bounding box x 1476..1919,
  y 545..1016** - the right edge of the frame.
- the row's rect was `x 480..1440, y 270..810`, which **contains none of it**: the
  albedo stage's 0.46 levels is that material being outside the crop, and
  `road2_256` going flat confirmed the road is not what moves the rect either.
- so the row's next rect is **x 1476..1919, y 545..1016** - chosen by the albedo
  delta itself, the instrument naming the pixels.

## The alternation had a cause: `weather 0` in every shot restarts the blend

- every shot in the settle/gate chain carried `time h m` **and `weather 0`** in its own
  command file. `ForceWeatherNow` starts a transition, so a pin repeated once a
  second restarts the blend once a second: the scene can never settle and a pair ten
  seconds apart measures the blend.
- that is what 55.87 levels between two "consecutive" frames, 13.39 in a settle pair
  and the transient 72.04 were - not a per-frame resource.
- the rule: **pin the weather once at setup and pin only the clock in the shot's own
  file.** The clock needs to travel with the shot because it advances a minute a
  second; the weather must not travel with it because it is a transition.

## The frozen row (15:00, clock frozen, rect = the albedo delta's own bbox)

| proof | result |
| :--- | ---: |
| aim asked vs drawn | `70.000 -860.000 17.000` / same, **delta 0.000 m** |
| settle (whole frame) | 44.76 (blend) -> **0.00** |
| gate (b), consecutive, on the rect | **passes** |
| sun elevation over every state | **36.72 .. 36.72, spread 0.00** |
| control: plain vs plain2 | **0.91 / 1.53 %>16** |

| stage | Vulkan | D3D12 | reference |
| :--- | ---: | ---: | ---: |
| albedo override vs plain | **13.12 / 40.11 %>16** | 11.90 / 43.91 | 8.99 / 39.76 |
| five maps vs albedo+normal | 13.20 / 40.32 | 7.24 / 33.65 | 7.37 / 34.62 |
| full vs plain (shipped table) | 0.22 / 0.55 | 7.28 / 16.53 | 4.52 / 10.23 |
| restored full vs full | 0.51 / 1.03 | 0.64 | 0.21 |

- **the albedo stage is now measured and agrees**: 13.12 levels against 11.90 and
  8.99, with a 40.11 % share against 43.91 and 39.76 - all three within a few
  percent, on a control of 0.91.
- the shipped table does nothing for *this* material (`full vs plain` 0.22): its
  entry carries no albedo and no packed map, so on this crop the test entry is what
  moves and the shipped table is the control it is compared against.
- the earlier packed figure (7.07 against 7.24 / 7.37) was measured on the wide
  rect where the shipped table's own materials are; both rows are needed and both
  are now on record with their rects.
- the clock freeze is what made it possible: zero sun movement across the run, and
  a whole-frame settle of 0.00 - before it, gate (a) refused at 11-15 levels.
