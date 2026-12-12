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
