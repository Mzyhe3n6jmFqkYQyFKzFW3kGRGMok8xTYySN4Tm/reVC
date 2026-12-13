# materials/ - what a texture means beyond its pixels

One file per texture dictionary, named after the TXD, with one table per
texture inside it. The **key is the texture's name as it appears in the TXD**,
so one row covers every model that uses that texture. The file name is only
organisation: a texture is still found if a mod ships it from another TXD.

```
materials/washbrk.toml                   # the settings for washbrk.txd
materials/normals/washbrk_brick_n.png    # a normal map it names
materials/textures/washbrk_brick_d.png   # an albedo it replaces the pixels with
```

```toml
# materials/washbrk.toml - the material settings for washbrk.txd

[brickwall01]                             # the texture's name inside that TXD
albedo   = "textures/washbrk_brick_d.png" # replaces the texture's pixels
normal   = "normals/washbrk_brick_n.png"  # relative to this directory, never absolute
strength = 1.0                            # 0 = flat, 1 = as authored
tiling   = 1.0                            # repeats per albedo tile, or [u, v]
roughness = 0.55                          # 0..1, overrides the class default
metalness = 0.0
# specular = 0.3                          # overrides the material's own specular
# gloss    = "textures/washbrk_brick_g.png" # replaces the coral.txd <name>_gloss lookup
# emissive         = 1                    # 0 = not a light, 1 = emits
# emissiveColor    = [1.0, 0.82, 0.55]    # linear, default is the albedo
# emissiveStrength = 4.0                  # before exposure; > 1 feeds bloom
# format   = "normal"                     # VRAM format: normal, colour,
                                          # colour-bc1, colour-bc3
```

`roughness`, `metalness`, `ao`, `height` and `emissive` also accept the path of
a map instead of a number (`roughness = "rough/x_r.png"`, `ao = "ao/x_ao.png"`).
The four grayscale ones - occlusion, roughness, metalness and height - are
packed into a single RGBA texture at load (R occlusion, G roughness, B
metalness, A height), so a full set costs one sampler rather than four, and a
channel a table does not name keeps the scalar. `height` is decoded and packed
and nothing displaces a surface with it yet. Every path obeys the rules below.

## Replacing a texture's pixels: `albedo`

`albedo` substitutes a PNG for the material's diffuse texture. Nothing is
written to a TXD and none is read: the game's texture is loaded as always, and
the backend simply binds the file's texture for the draw instead of it.

* **It is keyed by texture name like every other key**, so every material that
  uses that texture gets the new look at once - that is the point: it is the
  equivalent of overwriting the texture, without an editor or a TXD.
* **The replacement keeps the original texture name.** As far as a `normal`
  entry, the `gloss` lookup (`coral.txd`'s `<name>_gloss`) or anything else that
  resolves a material by name is concerned it is the same material it always
  was.
* **The loaded TXD is left alone.** This is an override at draw time, so
  deleting the `albedo` line (or the whole table) and reloading puts the game's
  own art back in the next frame, with no restart and no file to restore.
* **`format` (and every other decode rule) applies unchanged.** An `albedo` PNG
  goes through the same stb_image decoder and the same librw texture upload as
  `normal` and `gloss`: it is just another texture, so whatever a map file may
  say about its format says the same thing here.
* The map rides the mesh's own uv; `tiling` and `projection` are about the
  normal map's tangent space and do not move the albedo.

### Alpha

If the PNG has an alpha channel, the channel is uploaded and reaches the
shader, which multiplies it into what it writes:

    alpha = vertex colour alpha * material colour alpha * texture alpha

The table adds nothing to that - no blend state of its own, no cut-out switch -
and what happens next is the engine's own handling of a texture that carries
alpha, the same path a TXD texture with alpha takes. In practice:

* **A transparent PNG does show through.** On the test pavement, an `albedo`
  whose every pixel is transparent reveals what is behind the pavement; the
  surface is still drawn, its depth is still written, and the frame blends it
  with the background. That is librw switching the blend states on because the
  stage-0 texture has alpha, not the material table deciding anything.
* **An opaque PNG changes nothing.** The decoder only keeps an alpha channel
  when the file has one, so an RGB PNG is uploaded as a 24-bit texture and the
  blend states are left exactly as they were.
* **There is no alpha test.** Coral's shader has no `clip`/discard, so alpha
  alone never *removes* a fragment: a half-transparent pixel darkens or lightens
  what is behind it rather than cutting geometry out of the depth buffer. Where
  a hole should really be a hole, that is still material data's business.

The short version: the alpha in a replacement behaves like the alpha in a TXD
texture, because it is one. Nothing here invents a second convention.

## The standard set: five maps, and the one sampler they cost

A free PBR material ships its channels as separate files - colour, normal,
roughness, metalness, ambient occlusion, often a height or displacement map -
and a table names each of them:

```toml
[kbpavement_testconc]
albedo    = "textures/pwmetal_d.png"     # the texture's pixels
normal    = "normals/pwmetal_n.png"      # the tangent-space normal
roughness = "rough/pwmetal_r.png"        # grayscale, 0 = mirror, 1 = matte
metalness = "metal/pwmetal_m.png"        # grayscale, 0 = dielectric, 1 = metal
ao        = "ao/pwmetal_ao.png"          # grayscale, 1 = open, darker = crevice
height    = "height/pwmetal_h.png"       # grayscale, packed and reserved
# emissive = "emissive/lamp_e.png"       # the emission's colour per pixel
projection = "world"
tiling     = 0.5
```

Each key is optional, and `roughness` / `metalness` take either a number or a
path: a table can be all scalars, all maps, or one of each. A map wins where it
is sampled; the scalar stays the fallback for a material that names no map and
for a surface so far away that the map would only alias.

### One RGBA texture, not four samplers

Roughness, metalness, occlusion and height are four single-channel images and
they are packed into **one RGBA texture at load**, because samplers are the
scarce resource, not texture memory:

| channel | holds | range |
| --- | --- | --- |
| **R** | ambient occlusion | 1 in the open, lower in a crevice |
| **G** | roughness | 0 mirror .. 1 matte |
| **B** | metalness | 0 dielectric .. 1 metal |
| **A** | height | the map's own range, 1 = tallest |

That is the glTF packing order (occlusion, roughness, metalness) with height in
alpha, since glTF has no height channel and this pipeline carries one anyway.
A channel the table does not name is written as 1 and its flag is false, so the
shader keeps that scalar and nothing that worked before moves.

The four source images do not have to be the same resolution: the first one
found sets the size, the rest are resampled by nearest neighbour onto it, and
the log says so when they differ. The pack happens on the first draw that needs
it, once per reload, and is shared by every material whose table names it.

### The sampler budget

D3D9 shader model 3 allows sixteen samplers; here is where they sit:

| stage (D3D9) | stage (GL3) | use |
| --- | --- | --- |
| s0 | unit 0 | albedo (the TXD's texture, or the table's `albedo`) |
| s1 | unit 1 | MatFX dual texture / lightmap |
| s2 | unit 2 | gloss |
| s3 | unit 4 | normal map |
| s4 | - | CoralAO's sky visibility (screen space) |
| - | unit 3 | sun shadow map |
| s6 | unit 5 | the shadow map's near cascade |
| s7 | - | sun shadow map (D3D9 keeps it at 7) |
| **s5** | **unit 6** | **the packed set: R ao, G rough, B metal, A height** |
| **s8** | **unit 7** | **the emissive map** |

So a material with the whole set costs **one** extra sampler beyond albedo and
normal, and a second only when it also names an emissive map. Eight of the
sixteen stages are in use with a full set; the rest are free.

### `height` is reserved, and this file will not pretend otherwise

The height map is decoded and its channel is in the packed texture's alpha, and
nothing displaces anything with it: no parallax offset, no relief in the
framework's silhouette. A single-step parallax offset is cheap to write and
expensive to get right - the offset has to be applied before the tangent frame
takes its derivatives, and with derivative-built tangents a wobbling uv makes
the frame wobble with it - so it is a piece of work with its own test, not a
line smuggled into this one. `heightScale` is accepted and stored for it.

### Occlusion, and the ambient it multiplies

The occlusion channel multiplies the **ambient** - the sky and ground bands -
and nothing else: the sun and the lamps are not occluded by a crevice, they are
shadowed by the sun shadow map. `[Coral] MaterialAO` (0..1, default 1) scales
how much of the channel reaches it, so forcing it to 1 is one number:
`coral materialao 0` through the test bridge, or the debug menu's **Material
AO**.

The screen-space sky visibility CoralAO computes is the *same quantity* at a
coarser scale, so the two are combined with `min`, once, in one expression:

    occlusion = min(skyvisibility, materialOcclusion)
    ambient   = bands(normal) * occlusion

Multiplying them one after the other would darken a crevice under an awning
twice for one reason. The two halves of the shader both do this, and the GL
half's expression is where the sky term joins when it lands there.

### Roughness and metalness in the BRDF

The object path (a car, a ped, a prop with normals) has always run a
metallic/roughness BRDF; it now reads roughness and metalness per pixel from the
packed texture instead of one scalar for the whole material.

The world path (the map's own geometry, which carries no normals) has always
been diffuse-only, because the map's surfaces carry no roughness to drive a
specular lobe with. A table that names a **roughness or metalness map** supplies
that number per pixel, and the same BRDF then runs there too - the metal loses
its diffuse term, the dielectric gets its 4 % reflection, and the sky is what a
smooth patch reflects. A surface whose table names neither keeps exactly the
shading it had, which is what makes state A of the acceptance test below the
same picture as before these files existed.

## Paths and subdirectories

Every path in a table is relative to this directory and is written with forward
slashes:

```toml
normal = "normals/brick_n.png"     # materials/normals/brick_n.png
albedo = "textures/cobble.png"     # materials/textures/cobble.png
gloss  = "cobble_g.png"            # materials/cobble_g.png, the top level
```

One level, several levels, or none at all - the whole path is kept, so
`textures/cobble.png` resolves to `materials/textures/cobble.png` and never to
anything outside it. What is refused, with one line in the log and the key
ignored, is anything that is not a name inside this directory:

| written | why it is refused |
| --- | --- |
| `C:/games/vc/materials/x.png` | absolute: a drive letter |
| `/materials/x.png` | absolute |
| `textures\cobble.png` | a backslash, which is not a separator here |
| `../data/x.png` | a `..` step |
| `textures//x.png`, `./x.png` | an empty or `.` segment |

This is data from a mod, not an address: a path in a table cannot make the game
read outside its own install. A path that points at a file which is present but
will not decode is reported once as well, and the material keeps its plain
shading.

## Tiling, and why most of Vice City needs `projection = "world"`

The map rides the albedo's uv by default. On a car or a prop that is right. On
the map's large ground quads it is not: many of them map a whole street onto one
tile, with one axis barely varying at all, so the map is metres per brick and the
surface's tangent frame collapses onto a line. Drawn anyway, that is a smear
along the perspective, not relief.

Two keys deal with it:

```toml
[kbpavement_testconc]
normal     = "normals/brick_n.png"
projection = "world"   # tile in metres, ignore the mesh's uv
tiling     = 0.5       # repeats per metre -> one 512 map over 2 m
strength   = 1.0
```

* `tiling` alone brings a badly scaled uv to a sane scale, but it cannot fix a
  mapping whose two axes are nearly parallel.
* `projection = "world"` tiles the map across the surface's dominant plane in
  metres and never looks at the mesh's uv. That is what the pavement, the road
  and the pavement kerbs want.

The shader also protects itself: it measures, per fragment, how far the uv
mapping is from two independent axes and how many texels of the map land on one
pixel, and fades the perturbation out when either is degenerate. A surface whose
uv cannot carry a normal map therefore stays flat instead of showing a smear, and
the log needs no line about it.

Every key is optional. A texture with no table, a table with no such name, a
path that is not there and a value that does not parse all leave the material
exactly as it was without these files. A path that is not there is reported at
load, once, naming the table, the key and the file: that is one line per missing
map, not one per frame.

Resolution order for one texture: this table, then the existing
`coral/coral.txd` `<name>_gloss` for gloss, then the pipeline's class defaults.

## VRAM formats: the `format` key

`format` says what a table's maps are stored as in VRAM. It is an **intent**,
not a container, because the two backends cannot store the same thing:

```toml
[kbpavement_testconc]
normal = "normals/pwmetal_n.png"
format = "normal"      # 2 channels, z reconstructed in the shader
                       #   D3D9 -> DXT5 with x in A and y in G (no BC5 on D3D9)
                       #   GL3  -> BC5 / RGTC2
# format = "colour"    # the default: RGBA8, exactly as today
# format = "colour-bc1"  # opaque albedo: DXT1, a quarter, no alpha
# format = "colour-bc3"  # albedo with alpha: DXT5, a quarter, alpha kept
```

`normal` is about the normal map and the `colour-*` values are about the albedo:
compressing a normal as colour throws away the two channels it is made of, and a
two-channel albedo means nothing. A second table that names the same file with a
different format is told once and does not move it - a file has one format,
because the texture is shared.

### Sizes

One 512² map and one 1024² map, measured from the raster the driver receives
(the cache file is 128 bytes of DDS header more):

| map | format | VRAM | against RGBA8 |
| --- | --- | --- | --- |
| 512² | `colour` (RGBA8) | 1 048 576 B (1.00 MiB) | - |
| 512² | `normal` (DXT5 / BC5) | 262 144 B (256 KiB) | **25 %** |
| 1024² | `colour` (RGBA8) | 4 194 304 B (4.00 MiB) | - |
| 1024² | `normal` (DXT5 / BC5) | 1 048 576 B (1.00 MiB) | **25 %** |
| 512² | `colour-bc1` | 131 072 B (128 KiB) | 12.5 % |
| 512² | `colour-bc3` | 262 144 B (256 KiB) | 25 % |

A hundred 512² normal maps go from 100 MiB to 25 MiB.

### The cache, and who pays the encode

Block compression is not free to produce, and OpenGL has no runtime compressor
at all. So the compressed payload is produced **once per file per format** and
cached:

```
materials/.cache/pwmetal_n-dxt5-v1.dds      # D3D9 normal   (fourCC DXT5)
materials/.cache/pwmetal_n-bc5-v1.dds       # GL3 normal    (fourCC ATI2)
materials/.cache/pwmetal_d-bc1-v1.dds       # an opaque albedo
```

A plain DDS with one mip level, so any external tool can read it. The game reads
it on every load after the first, and a packer that ships `materials/.cache/`
ships the encode: no install has to pay for it. The `-v1` is the encoder's
version - a better encoder changes the name rather than serving old blocks.

**This build encodes in the game**, with a small range-fit encoder in
`CoralMaterials.cpp`, and writes the cache itself. Not d3dx9: d3dx9 has no BC5
encoder, GL3 has no compressor, and one encoder is what makes both backends
produce their blocks from the same source with nothing extra to load at runtime.
The price is paid on the first load of a file, measured on this machine (Debug,
D3D9):

| map | first load (decode + encode + upload) | later loads (cache read + upload) |
| --- | --- | --- |
| 512² normal, DXT5 | 55.9 ms | 171-182 µs |
| 1024² normal, DXT5 | 214.2 ms | 475 µs |
| 512² albedo, BC1 | 33.2 ms | 148 µs |
| 512² albedo, BC3 | 39.3 ms | 179 µs |

So a first run over a hundred 512² normals costs about six seconds of encode,
spread over the frames that first draw each surface; after that it is a file read.
That is why the cache is worth shipping.

### How the shader reads all three

No flag is uploaded per draw: `format` is a property of the file, and the draw
never knows it. The two compressed layouts differ from the RGB one in the two
channels they cannot store, so the decode reads those:

```
RGBA8   x, y, z in RGB          blue is the height of z
BC5     x in R, y in G          blue is 0, alpha is 1 (BC5 has no alpha)
DXT5    y in G, x in A          blue is 0
```

* `blue * 2 - 1 < 0` means z was not stored: `z = sqrt(1 - x² - y²)`.
* `alpha < 1` means x was put in the alpha block (DXT5): read x from there,
  otherwise from red. An 8-bit normal's alpha is 1, and so is BC5's.

### What this does to the picture

The same surface, one camera, one clock, `format = "normal"` against
`format = "colour"` (D3D9 Debug, 16:20, weather 0), comparing the second frame of
each state so the scene is settled:

| change | whole frame | pavement crop | pixels off by more than 8/255 |
| --- | --- | --- | --- |
| 512² normal, DXT5 vs RGBA8 | 0.79 / 255 | 0.31 / 255 | 1.4 % of the frame, 0.27 % of the crop |
| 1024² normal, DXT5 vs RGBA8 | 1.42 / 255 | - | 3.5 % |
| 512² albedo, BC1 vs RGBA8 | 1.16 / 255 | - | 3.9 % |
| 512² albedo, BC3 vs RGBA8 | 1.39 / 255 | - | 1.2 % |

The noise floor for the same test - two frames of one state, nothing changed -
is 0.86 / 255 on the whole frame. So the 512 normal map is within the noise, and
what is left at 1024 is the relief's own aliasing: the map is twice as dense, the
texel-to-pixel ratio moves, and there is no mip chain to hide it. It is not a
colour shift and not a change in the shading. The albedo at BC1 is above the
noise by design (4x colour with 5/6/5 endpoints), which is why it is documented
as the format for surfaces where a texture's VRAM matters more than its
gradients.

### The packed set: not compressed, on purpose

The R/G/B/A packed set (AO, roughness, metalness, height) stays RGBA8. DXT5
would destroy it - one BC1 colour block for three unrelated channels plus a BC4
alpha block, and the three readings bleed into each other. BC1 is worse: 5/6/5
colour and a 1-bit alpha. The format that *is* right is **BC7** (8 bpp, 4:1,
independent channel pairs, and it is what glTF/Unreal use for exactly this), but
BC7 needs D3D11 or GL 4.2, so it belongs on the D3D12/Vulkan backend rather than
here. The C++ alternative on this backend is two BC4 textures - (AO, roughness)
and (metalness, height) - which is 1 byte per pixel instead of 4 but costs a
second sampler; that trade is worth making only if the sampler budget is the
constraint rather than bandwidth, and it needs its own before/after.

There is no `format` value for the packed set yet, and adding one should wait for
the backend that can do it properly.

## Tuning without a restart

Edit a file, then either the debug menu's Coral page, **Reload material
tables**, or `coral materials` through the test bridge. The whole directory is
re-read and the textures it named are rebuilt, and the next frame draws with the
new values. A material that is not on screen costs nothing: a reload only moves
a generation, and each material re-resolves itself on its own next draw.

The reload logs its own wall time, so the number is measured rather than
remembered. For the table in this directory - seven textures, eight maps,
including the `albedo` replacement - the log reads:

```
coral materials: files 1, textures 7, maps 8, albedo 1, packed 0, emissive 0
coral materials: reloaded, generation 2 in 1483 us (1.48 ms)
```

That is 1-2 ms for most reloads of this directory, 6-10 ms for the ones that
land while a frame is being prepared (the reload runs on the game thread), and
the 20 ms quoted for four maps earlier was the round trip through the test
bridge - command file written, read by the game, frame drawn, log line flushed -
not the reload itself.

The PNGs are decoded on the draw that first needs them, not by the reload, so
the reload stays a file read even when a table names a dozen images. A
subdirectory costs the same as a file in the top level: the path is kept whole
and opened once, and a file that is not there is a single `fopen` that fails.

`[Coral] NormalMaps = 0` in `revc.toml` is the master off switch for the normal
maps, and `NormalStrength` multiplies every table's own `strength`. It has no
effect on `albedo`: replacing the pixels is not a normal map.

`[Coral] MaterialMaps = 0` is the master off switch for the packed set and the
emissive map - the scalars take over again and the two samplers are not bound -
and `MaterialAO` scales the occlusion channel as above. The bridge words are
`coral materialmaps on|off` and `coral materialao <0..1>`, and the debug menu's
Coral page has both.

## What has been measured

One CC0 set ([Poly Haven `metal_plate`](https://polyhaven.com/a/metal_plate),
CC0 1.0; recorded with the other test assets in the install's own
`materials/README.md`), applied to one pavement table, one camera, one clock,
three states of that one entry (Debug, D3D9, 16:20, weather 0):

| the table says | frame mean | fps, median of 6 |
| --- | --- | --- |
| no maps | 72.2 | 310 |
| albedo + normal | 63.5 | 328 |
| all five | 64.8 | 226 |

* **albedo + normal against no maps** is the plate art and its relief: 63.8 % of
  the surface's pixels change, by up to 104 levels.
* **all five against albedo + normal** is the metal: with roughness and
  metalness per pixel the plate stops scattering the sunlight as a warm diffuse
  surface and starts reflecting the sky as steel, and the polished and rough
  parts of the same plate take different highlights. Mean difference 24.4
  levels over the crop, 63.8 % of pixels changed.
* **fps**: the two-map state is the fastest, and the five-map state costs about
  a third of the frame rate - 328 down to 226 - because the world's new
  metallic/roughness lobe is real shading work on every world pixel. That is
  the number to watch if the world's look is kept: a cheaper sky reflection, or
  running the lobe only where a table asks for it, are both open.

The occlusion channel, as a picture (debug view 15) and as a number, on the
same surface with the dial at 1 and at 0:

| occlusion view | as authored | forced to 1 |
| --- | --- | --- |
| mean over the surface | 235.5 | 255.0 |
| darkest crevice | 156 | 255 |

19.5 levels darker on average and 99 in the rivet seams, so the channel is
being read and it does darken the crevices. On the shaded frame at 16:20 the
difference is small (67.3 against 67.1) because the sun is 91 % of the light
and the ambient is the term the occlusion multiplies - the same reason AO reads
as a shadow-hour effect rather than a noon one.

The reload with all five maps, from the game's own log:

```
coral materials: reloaded, generation 4 in 1835 us (1.84 ms)
coral materials: [kbpavement_testconc] packed 4 maps into one 512x512 RGBA (R ao, G rough, B metal, A height)
```

1.4-1.8 ms for the table, and about 90 ms once on the next draw for the six
PNGs it names (four of them packed into the one texture) - decoding, packing
and upload, once, not per frame.

### Taking a comparable measurement

A table's effect is a number only if the frame is pinned, because each of these
was measured to move the same surface by more than most table changes do:

* **the clock and the sun.** The game clock runs a game-minute a second, so the
  hour must be re-sent **in the same command file as the shot** - a pin written
  in one file and the shutter in the next was shot four game-minutes late. The
  sun is a filtered function of the clock: wait until its printed elevation has
  settled (both backends settle at 50.19 deg for a 12:00 clock) and **check that
  the pair shares the elevation**, not just that each shot moved little.
* **the light in frame.** The same table moves the same pavement **19.89 levels
  when the courtyard is sunlit and 7.28 when it is shadowed** (12:18 against
  12:00). A shaded surface has little range for a map to move; a lit one has
  plenty. Two rows taken at different hours are different measurements.
* **the cloud layer.** Pinning it (`clouds 0 0`, or the bridge's `clouds x y`)
  took a control pair from **32.25 levels to 5.41** - larger than the material's
  own share.
* **the player.** Put him *behind* the camera, not far from it: at the camera his
  idle animation was the whole residual (4.09 levels, all in the two central
  cells), and 48 m away he changed the *drawn* view.
* **the settings.** `NormalMaps`, `MaterialMaps` and `MaterialAO` decide what the
  table is allowed to do, and a run with `NormalMaps = 0` read as "this backend
  does not apply normal maps" for a whole afternoon. Print them with the frame.
* **what the surface is called.** A building can be drawn from its LOD shells
  (`lod_*`, `*LOD`): 139 of the 218 textures in one facade frame were LOD-named,
  so a table of full-detail names does not touch it.

With all of those, the five-map set's contribution measures **7.24 levels /
33.65 % of pixels** on one backend and **7.37 / 34.62 %** on another - within
2 %, which is what a comparable pair looks like.

* **the UI.** A rect that overlaps the HUD measures the HUD. The debug window
  sits at x 22-395, y 266-942 and prints the frame rate, which changes every
  frame - so two shots of an identical state differ there by saturated amounts.
  It was the "brightest pixel" once and the "full-height strip" of a control
  difference image another time. Turn it off for measurement shots
  (`Debug.DebugWindow = 0`, and `ShowHud`/`ShowLegends` with it) or mask it out;
  with it off, two shots of one state read **0.00 levels**.

### The settle chain

Before a pair is a measurement, three conditions, in this order, each with a
number that says it holds:

1. **the scene is still** - the player out of the frame (his idle animation was
   4.09 levels, all in two cells) and the UI off (the debug window prints the
   frame rate; two shots of one state differed there by saturated amounts until
   it was turned off, after which they read 0.00).
2. **the shadows are still** - `casters N sum HHHHHHHH`, printed per second and
   per shot. Two shots must carry the same pair: a caster set that is merely not
   changing right now is not the same as the set the other shot was built from,
   and one pose moved 173 -> 178 -> 177 over forty seconds.
3. **the light is still** - the sun's elevation, settled to 0.05 degrees and
   checked against the hour (12:00 50.3, 15:00 36.1, 18:00 7.5). The hour is
   re-sent in the shot's own command file, and the shutter line is the record of
   what the frame was actually drawn under.

* **a shader that cannot hold its own instrumentation.** `coralPbr_PS.hlsl`
  (the Direct3D 9 pixel shader) is at `ps_3_0`'s 32 temp registers with the debug
  chain in it: adding the three albedo views gives
  `error X4505: maximum temp register index exceeded`, twice, for a full block
  and for a compact one. The probe that worked dropped the terms chain and spent
  its registers on one view per build. Any future work on that path - a new map,
  a better BRDF - has to buy registers first.
* **the Direct3D 9 shader is a compiled `.inc`, not the `.hlsl`.** The source is
  `src/extras/shaders/coralPbr_PS.hlsl`; what runs is
  `src/extras/shaders/obj/coralPbr_PS.inc`, a checked-in byte-code blob that only
  `python utils/hlslc/hlslc.py <source> ps_3_0 <out.inc>` regenerates. Editing the
  `.hlsl` alone changes nothing in the module - the same false negative as the
  embedded-versus-mirror case on the other backend, from the other direction.
* **a debug view is trusted only after a marker.** A view in the source and not in
  the module reads as "the scene is dark", and so does a view whose *command* name
  is wrong: on this install `shadow view N` sets the debug channel (the bridge's
  `coral debug view N` does not exist, and the frame comes back looking ordinary).
  `view 30` paints magenta for exactly this reason, and it is the first thing to
  take in any new debug-view measurement.

### What a frame-level delta is not

A material table's effect over a frame is `|light x (texture_override -
texture_plain)|`. The material factor was measured **identical** on two backends
(override/plain 0.42 / 0.38 / 0.32 for the texture sample and 0.60 / 0.56 / 0.45
for the product, to two decimals on both), while the same frame pair's level
delta read **11.90 against 8.99**. The 30 % was **in the light**, not in the
table: the two backends' ambient bands matched to 0.01 levels and their **sun
terms differed by a factor of sixty** (0.04 / 0.02 / 0.00 against 2.34 / 1.77 /
1.50) - one frame's pavement was in shadow and the other's was not. So a
material row is only a material row once the terms have been compared; the level
delta alone will happily name the table for something the shadows did.
