# Poses

A pose is chosen and **described** once, here, and then used by name. Coordinates
alone are not a pose: the same numbers mean different views through different
bridges, and a pose is only worth measuring from when a frame has been opened and
described.

Rules this file exists to keep:

- **state the convention**: `hold` is `cam pos` + `cam angle` through the free
  camera's own orbit; `aim` is a camera target point through the matrix override.
  The two are not interchangeable, and a coordinate copied from the other line is
  not the same view until it is described on this one.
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
