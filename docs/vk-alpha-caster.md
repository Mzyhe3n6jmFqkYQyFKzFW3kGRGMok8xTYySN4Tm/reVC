# An alpha-tested caster pass

## The defect

`CoralShadow::DrawMap` gathers every atomic's triangles into **one** immediate-mode
batch and draws it with `SetPassState`: no texture, no blending, no alpha test,
cull pinned, depth write on. A building is opaque, so that is exactly right for
it. A vegetation or decoration billboard is **not**: its quad is mostly
transparent, and the picture only shows the leaves inside it. Drawn without an
alpha test, the whole quad becomes a caster, and a billboard a few metres across
becomes a **solid lid** over every street under it.

Measured at 12:00 over the Hotel Harrison car park, 1920x1080:

| map | drawn | top caster | courtyard mean |
| :--- | ---: | :--- | ---: |
| everything | 100.0 % | `washpshoutveg` 4176 | 32.5 |
| `ShadowSkip=veg` | 98.5 % | `wash_deco01` 5313, `washskyplant2` 5112 | 33.5 |

One lid removed, the map still full of casters, the courtyard still dark: the
lid is a **family** of billboards. Widening the name list is not the fix - it
cannot know which model is a billboard next week - so `ShadowSkip` stays as the
instrument that names a lid and is **emptied** for any acceptance run.

## What the pass needs

1. **The batch must carry its texture.** One Im3D batch has one texture, so the
   gather has to flush per material: `FlushBatch()` when the next atomic's
   texture, addressing or alpha reference differs from the current one, and
   `RwRenderStateSet(rwRENDERSTATETEXTURERASTER, ...)` with it. Cost: a draw call
   per material instead of one; on a city block that is tens, not thousands.
2. **An alpha reference in the depth pipeline.** `rwRENDERSTATEALPHATESTFUNCTION`
   and `...ALPHATESTFUNCTIONREF` are already in the state cache the pipeline key
   reads for the shaded pass; the key needs the same two fields so a pipeline
   with the reference baked is selected. The reference is the one the material's
   `PS2AlphaTest` path uses, not a new constant.
3. **The same channel the shaded pass reads.** A billboard's alpha is in the
   texture's alpha channel; a packed material (the test table's R/G/B/A set) puts
   it elsewhere. The pass must ask the same accessor the shaded pass asks, or a
   leaf is discarded against a roughness value.
4. **Gated**: only atomics with alpha test on bind a texture and a reference.
   Everything else keeps today's single batch, so opaque geometry pays nothing.

## The two numbers that prove it

* **Caster percentage with `ShadowSkip` empty**: strictly between the opaque-lid
  figure (100.0 %) and the family-removed figure (98.5 %) - a leaf's silhouette
  is most of its quad but not all of it. Near 100 % means the test is not
  discarding; a collapse means the reference is inverted or the wrong channel.
* **The noon courtyard**: frame mean back in the 70s, the vertical profile no
  longer shaded to 38 m, and the map dump described.

## The second payoff, same change

Foliage's hard black edges in the **colour** pass are the same defect one step
over: if the leaves are drawn as opaque quads there too, the quad's unlit
interior or its alpha fringe is written to the depth buffer, and everything
behind it is punched out. The alpha-tested **depth write** is the thing to check
in the same run, and one change fixes the courtyard and the foliage edges
together.

## Order

1. Bind the texture per material in the gather and flush on a change.
2. Give the depth pipeline the alpha reference from the state cache.
3. Empty `ShadowSkip`, take the caster percentage and the courtyard frame.
4. Then the depth write for alpha-tested geometry in the colour pass.
5. Then ped and car shadow crops - a false lid hides exactly what they test.


## What the four measured attempts established

`ShadowSkip` empty, 12:00, car park, 1920x1080, validation 0 errors 0 warnings.

| attempt | map drawn | courtyard | alpha path | probe |
| :--- | ---: | ---: | ---: | :--- |
| no test | 100.0 % | 32.5 / 29.8 / 25.1 | - | valid |
| test on every texture | 63.7 % | 57.0 / 52.7 / 45.8 | 2716 atomics | valid |
| gated on `RasterExt::hasAlpha` | 96.7 % | 33.0 / 31.3 / 27.0 | 0 atomics | valid |
| gated + BC1 + `Raster::C8888` | 100.0 % | 33.2 / 31.5 / 27.2 | 69 atomics | **invalid** (`clear 0.302`) |

Three facts from that table:

* `hasAlpha` is not set for the caster rasters; BC1 and `C8888` together select
  **69 atomics** - the right set, leaves and little else.
* Binding a texture **destroys the depth**: `obj.hlsl` multiplies the vertex
  colour by the sampled texel, and the caster pass packs its depth into that
  colour. The probe's `clear` fell from `1.000` to `0.302` the moment the test
  switched on, and the courtyard did not move. This is the blocker, and it is a
  mechanism, not a tuning problem.
* A lid that neither the alpha test nor a name exclusion removes is not a leaf
  card: the profile says whatever it is, it is big and above the courtyard.

## The fix: sample alpha only, never modulate the colour

In `obj.hlsl`, behind a per-draw constant (`alphaParams` already exists):

```hlsl
if (casterAlphaOnly) {
    if (tex.a < ref) discard;
    col = vertexColour;          // the packed depth survives
} else
    col = vertexColour * tex;    // the shaded pass, unchanged
```

The pipeline key gains the flag only for the caster pass, the reference stays
0x80, and the channel is the one the town's leaf textures carry their mask in.
The colour image then keeps both the depth and the mask, so the CPU probe stays
valid and the depth the shader samples stays correct.

### Acceptance, in this order

1. **percentage** 98.5-100;
2. **alpha-path count** near **69**;
3. **probe validity**: the colour's packed depth reads back sane, `clear` back
   to `1.000`, not `0.302`;
4. **courtyard** in the 70s.

If the courtyard still does not light with the 69 fixed, re-run `ShadowSkip=veg`
and then `deco,skyplant` with the fixed pass: a lid that neither the alpha test
nor the exclusions remove is something else in the pass, and the vertical profile
("shaded to 38 m, lit above") says it is big and above the yard.

The same flag is the colour pass's alpha test, and the alpha-tested **depth
write** goes with it - a leaf quad writing depth punches out everything behind it.
One commit, two crops: the shadow map's lid and the foliage's black edges.


## Where the pass runs, and why the sprite family is impossible

`CoralShadow::RenderDepth()` is called from `Coral::PrepareFrame` (coral.cpp), at
scene begin, **before the world draws**. The game's sprite passes come later, and
under Coral they do not run at all: `RenderScene_new` draws `CClouds::Render()`
only `if(!Coral::SkyOwned())`, and on this backend Coral owns the sky. So the
moon, the clouds, the coronas and the horizon pass cannot be in the caster batch,
and the lid - big, smooth, ~40 to 70 m above the yard, and removed by neither the
alpha gate nor a name exclusion - is **world geometry from a sector or
big-building list**.

## The general shape of this bug, for the next person

**A depth-only pass ignores every render state the colour pass used to hide a
quad.** `ZTEST` off, `ZWRITE` off, blending, a camera anchor, a sprite group - all
of them are invisible to a pass that only cares about geometry, so anything the
frame arranges not to show can still cast. The corollaries are sprites, coronas,
sky, clouds and screen-space quads, and the rule is that a caster gather takes
**world geometry only**, selected by whatever predicate the game itself uses to
put something in the world rather than in the 2D or sprite group.

For this pass that predicate is now `Coral::SkyOwned()` + the scene-begin
position + the sector and big-building lists, which is why the search for the
remaining lid belongs in those two lists and not in the frame's sprites.


## The reference frame, and what it closes

D3D9, Coral on, 1920x1080, the same car-park pose, hour 12, weather 0, measured on
the same rect (rows 55-85%, columns 20-80%):

| frame | courtyard | top band |
| :--- | ---: | ---: |
| D3D9 Coral on (reference) | 75.4 / 71.5 / 60.1 | 58.9 / 55.4 / 52.8 |
| Vulkan, impostor excluded | 29.0 / 29.3 / 25.6 | 49.8 / 43.7 / 37.7 |
| Vulkan, before the exclusion | 28.8 / 28.8 / 24.6 | 35.5 / 32.6 / 27.5 |

Two conclusions:

* The courtyard is lit in the reference and the Vulkan number is **46 levels
  short in red**, while the **top band is within nine**. The light is missing
  from the *ground*, not from the frame.
* **The diagonal band across the near ground is in the reference too.** The same
  dark olive surface with regular diagonal stripes appears in d9-court.png at the
  identical pose, so it is the world's own road texture or the engine's stock
  fake shadow, on both backends. It is not a Coral defect and is no longer
  tracked as one; if it ever *differs* from that frame, the difference is the bug.

## What can still reject the named candidates

cdseabed03 (radius 352, centred 136 m below ground) and wshbuildws312
(radius 88, at the camera's own position) both survive every sphere test,
including CasterVisible: an inflated sphere intersects the light's box by
construction. The predicate that can reject them is a **per-geometry vertex
bounds** test - transform the geometry's own min/max, not its model sphere - or
splitting the big-building list by what it is for.


## The gap's sign: a real caster, not self-shadow

Probe on the courtyard ground, 12:00, after the impostor exclusion:

    shadow factor 0.00 at 66.7 -861.7 9.7  (stored 142.9 m vs own 212.1 m)
    shadow factor 0.00 at 45.6 -867.8 9.4  (stored 102.3 m vs own 216.2 m)

The map holds a surface 69 m and 114 m **nearer the sun** than the receiver, so
the ground is not shadowing itself: the front-face/back-face hypothesis and the
cull side are both innocent. There is geometry between the sun and the yard, and
a per-geometry vertex-bounds test - not the model sphere, which an inflated box
defeats - is the predicate that will name it.

Reference numbers to measure against, same rect, same pose: courtyard
75.4 / 71.5 / 60.1, top band 58.9 / 55.4 / 52.8 (D3D9, Coral on). Vulkan today:
courtyard 29.0 / 29.3 / 25.6, top 49.8 / 43.7 / 37.7.


## A/B across two launches is not a measurement

Two runs, same pose, the hour pinned before every shot, three shots each:

| frame | courtyard | top band |
| :--- | ---: | ---: |
| launch A, no skip | 37.1 / 37.1 / 36.7 | 56.3 / 56.3 / 56.3 |
| launch B, `ShadowSkip=BillBd` | 27.8 / 28.5 / 27.8 | 35.6 / 35.6 / 35.6 |

**Within a run the spread is at most 0.4 levels, so the per-shot hour pin works.**
Across two launches the whole frame moves by up to 20 levels, and skipping a
billboard cannot darken the sky. Now that `PedDensity` and `CarDensity` are 1 the
scene itself differs per launch - traffic, pedestrians, weather interpolation -
and that difference is larger than any caster under test.

The consequence for this unit, and it explains several contradictory numbers
earlier tonight: **a caster A/B must be taken inside one launch.** The bridge can
do it - `shadow on` / `shadow off` at runtime gives the same frame with and
without the map - so "how many levels is the map eating" is one run instead of
two. The reference frame the user took is also a different launch, so its 75.4
has to be read with that in mind.


## A rebuild is a no-op: the invariant holds

Four rebuilds in one launch, unchanged pose, hour pinned, nothing set between
them (shadow skip with no argument clears the list and forces a rebuild):

    b0 29.3   b1 29.7   b2 29.3   b3 30.1     spread 0.8 levels

No drift, no alternation, no settle, so a rebuild is idempotent and the earlier
41.3 -> 30.0 reading was a first-shot transient - that claim is withdrawn. The
invariant to quote with every shadow report: **a rebuild must be a no-op on an
unchanged pose, and here it is within 0.8 of a level.**

## What the map costs, in one launch

    map on (steady)   29.3 / 28.4 / 23.6
    map off           95.7 / 90.8 / 78.2
    on, one frame later 87.9 / 83.0 / 70.4

The third row is the frame immediately after the toggle, published strength 0
because the pass had not drawn yet - not a measurement of the map, and a reminder
that a switch needs a settle before its frame is read.

So the map eats **66 levels** of this courtyard, against a D3D9 reference that
keeps 69-75 *with its map on*. The room for a lid is large, and no exclusion
tested so far has moved it by more than a level.


## The map's depth attachment, read back

    shadow depth readback 1024x1024:
      (q,q) 0.275   (3q,q) 0.513   (q/2,q/2) 0.313   (q,3q) 0.119
      clear 1.000, near 0.000
    receiver at 76.0 -858.0 10.4: stored 65.7 m vs own 209.2 m   (0.157 vs 0.523)

Three facts, and they eliminate the whole clip-space family:

* the clear is the **far** value (1.000), not 0;
* the texels **vary**, so the attachment is neither a plane of zeros nor a plane
  of ones - the `z = 2d-1` mapping and the strength are both fine;
* every texel is far **nearer** than the receiver: 0.119 of a 400 m range is 48 m
  along the light from an eye about 171 m up, i.e. geometry at roughly **130 m
  altitude** spread across the whole 300 m box.

So the map contains something very high that covers everything, and it is none of
the named candidates: not a leaf card (alpha gate), not an insert or the LOD
family (exclusions were within a level), not the seabed (that is 136 m *below*).
The model sphere cannot describe it - the same inflated-box problem that made
cdseabed03 un-rejectable - so the predicate that will name it is a per-geometry
vertex-bounds test: log each atomic's own min/max z, not its sphere.


## The world-space bounds, and the one that matched 130 m

Top of the table at the courtyard pose, from the pass's own transformed vertices:

    LODhnewsky1    232 verts  x 160.7..198.1  y -920.9..-872.2  z 11.4..129.8
    wshbuildws19  1659 verts  x  58.0..105.8  y -825.2..-769.7  z  9.4..89.4
    LODbuildws19   226 verts  x  58.2..105.6  y -825.1..-769.8  z  9.5..89.3
    LODh_deco01    476 verts  x 121.7..249.4  y -938.7..-836.5  z  8.7..34.1
    BillBd3        672 verts  x  33.5..57.9   y -855.2..-847.5  z  9.2..31.0

LODhnewsky1 reaches the 129.8 m the depth readback put the lid at, so it is a lid
- but it spans x 160..198, about 100 m east of the yard at x 76, and excluding the
whole LOD family (now case-insensitively, which the first test was not) left the
courtyard at 29.1. So it is not the surface over this courtyard.

The ±130 m pair is still worth remembering: LODhnewsky1 at +129.8 and cdseabed03
at -136.7 are a matched pair of district-sized planes, and a plane whose height is
wrong by a sign reads as a lid over everything.

Two rules from this pass: **the world-space bound is the instrument** (a model
sphere cannot describe a 300 m lid), and **a name test must be case-insensitive**
- the LOD family went unexcluded for four passes on 	olower alone.


## Filtered to the yard, and the two switches

The bounds table ranks casters whose own x/y box contains (76, -858), by z:

    wshbuildws09   z  9.4..24.9   (the tallest thing over this square)
    wshbuildws312  z  7.6..14.1
    wshnrthroad02  z  7.2..9.4
    wshnrthroad21  z  9.3..9.4
    cdseabed03     z -33.2..6.3

**Nothing gathered over the yard reaches even 25 m**, so the 66-level loss cannot
come from a caster above this square. Two switches in the same launch say where
part of it does come from:

    base (water on)   30.1 / 29.2 / 24.8
    water off         38.9 / 37.9 / 33.1     +8.8  water is part of it
    ShadowSkip=sky    29.2 / 28.3 / 23.5     -0.9  the sky mesh is not
    base again        30.1 / 29.2 / 24.8     the switch is reversible

So roughly nine of the sixty-six levels are the water plane, the LOD sky mesh is
innocent over this square, and **about fifty-seven levels are not explained by any
gathered caster**. That points into the pass or the sampling rather than the
gather: the map's depth over the yard holds something nearer than the ground, and
nothing the gather offered is nearer - which is the signature of the yard sampling
another region's texels (matrix/uv) rather than of a caster above it.
