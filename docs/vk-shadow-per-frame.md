# The sun shadow map, per in-flight frame

## The defect this is for

The world is shredded into black/green fragments with a blue striped band for a
few seconds and then recovers; characters and the 2D stay intact. The leading
hypothesis is that **one shadow map camera texture is shared by both in-flight
frames**: frame N's light pass re-renders the map into its depth attachment while
frame N-1's world draws are still sampling that same image. World geometry reads
a map being written, the characters' and 2D's resources are separate, and the
picture recovers when the GPU catches up with the CPU.

The experiment that decides it is a pair of bursts at one pose, a frame a second:
`Coral.Shadow = 1` and `Coral.Shadow = 0`, counting the frames whose blue/green
mean is more than 15 levels above the burst's median (the corrupted frame read
105.9/109.6 against a clean 74.4/65.1). Corruption with the map on and not with
it off confirms the hypothesis; corruption in both means the map is not the cause
and the per-frame refactor would buy nothing.

## What owns the map today, and what each becomes

The map is one camera and one colour texture, owned by the game
(`src/renderer/CoralShadow.cpp`), not by a backend:

| function | today | per in-flight frame |
| :--- | :--- | :--- |
| `EnsureResources` | creates `ms_camera`, `ms_texture` (and the near pair) | one camera + texture per slot, indexed by the backend's in-flight slot |
| `RenderDepth` | one map, one light, its cache and settle window | the cache and the settle window are *per slot*, or shared with a per-slot render target: a frame must not reuse the other slot's map |
| `DrawMap` | `PlaceCamera` + `RwCameraBeginUpdate(camera)` into that camera | unchanged, handed the slot's camera |
| `BindForShading` | publishes `texelSize.w = 1` when the pass ran | unchanged; the slot's map is the one published |
| `DepthTexture`, `ShaderConstants` | one texture, one constant block | the slot's texture and block |
| near map (`ms_nearCamera`, `ms_nearTexture`, `near*` constants) | same singletons | same treatment; it is off by default but must not become a second exception |

The backend needs a way to say which slot it is on. `rw::Device` already has the
in-flight index for the rings; expose it (or call a per-slot begin) so the game
side can index its arrays without knowing Vulkan.

## The narrower alternative, if the game-side refactor is to be avoided

Only the **depth** of the camera texture is sampled by the shaded program; the
colour image is read by `RwRasterLock` for CoralShadow's probe. So per-frame
*depth* images on the camera texture are enough to remove the GPU race:
`RasterExt` gains `depthImage[2]`, `depthView[2]`, `depthFramebuffer[2]`
(`vkraster.cpp`, `vkdevice.cpp`'s `ensureOffscreenTarget`/`ensurePassOpen`/
`closePass`, and `vkcoral.cpp`'s shadow binding), and the shared colour image is
only a write-write target nobody samples.

## Invariants the change must keep

- **D3D9's shadow is the reference and must not move**: at a fixed eye, across
  eight yaws, the light rows are byte-identical (spread 0.000 m), and the factor
  at a fixed point under a parked car moves 0.001 across nine player positions
  10 m apart.
- **A backend with no in-flight frames must see exactly today's map.** Two
  copies must be indistinguishable when one is used; the cache/settle behaviour
  may not change the picture, only the timing.
- The near map's own contract (own box, own bias, rebuilt every frame) is
  unchanged by the slot split.
