# materials/ - what a texture means beyond its pixels

One file per texture dictionary, named after the TXD, with one table per
texture inside it. The **key is the texture's name as it appears in the TXD**,
so one row covers every model that uses that texture. The file name is only
organisation: a texture is still found if a mod ships it from another TXD.

```
materials/washbrk.toml          # the settings for washbrk.txd
materials/washbrk_brick_n.png   # a normal map it names
```

```toml
# materials/washbrk.toml - the material settings for washbrk.txd

[brickwall01]                      # the texture's name inside that TXD
normal   = "washbrk_brick_n.png"   # relative to this directory, never absolute
strength = 1.0                     # 0 = flat, 1 = as authored
tiling   = 1.0                     # repeats per albedo tile, or [u, v]
roughness = 0.55                   # 0..1, overrides the class default
metalness = 0.0
# specular = 0.3                   # overrides the material's own specular
# gloss    = "washbrk_brick_g.png" # replaces the coral.txd <name>_gloss lookup
# emissive         = 1             # 0 = not a light, 1 = emits
# emissiveColor    = [1.0, 0.82, 0.55]   # linear, default is the albedo
# emissiveStrength = 4.0           # before exposure; > 1 feeds bloom
```

## Tiling, and why most of Vice City needs `projection = "world"`

The map rides the albedo's uv by default. On a car or a prop that is right. On
the map's large ground quads it is not: many of them map a whole street onto one
tile, with one axis barely varying at all, so the map is metres per brick and the
surface's tangent frame collapses onto a line. Drawn anyway, that is a smear
along the perspective, not relief.

Two keys deal with it:

```toml
[kbpavement_testconc]
normal     = "brick_n.png"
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
exactly as it was without these files, and the log says it once.

Resolution order for one texture: this table, then the existing
`coral/coral.txd` `<name>_gloss` for gloss, then the pipeline's class defaults.

## Tuning without a restart

Edit a file, then either the debug menu's Coral page, **Reload material
tables**, or `coral materials` through the test bridge. The whole directory is
re-read and the textures it named are rebuilt, which takes about 20 ms, and the
next frame draws with the new values. A material that is not on screen costs
nothing: a reload only moves a generation, and each material re-resolves itself
on its own next draw.

`[Coral] NormalMaps = 0` in `revc.toml` is the master off switch, and
`NormalStrength` multiplies every table's own `strength`.
