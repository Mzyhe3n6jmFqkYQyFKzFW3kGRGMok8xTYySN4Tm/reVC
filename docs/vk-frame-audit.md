# The frame and present path, audited

Every row is a resource or a piece of state that a frame touches, the class it
falls in, and what is wrong with it if anything. The class matters more than the
detail: a resource that a frame writes while another in-flight frame reads it is
the one defect shape that explains all three symptoms seen so far - an empty
frame for a few frames, shredded world geometry for a few seconds, and the world
missing while the 2D survives.

Three symptoms, one class:

| symptom | what it means |
| :--- | :--- |
| flat clear over flat black, a few frames | a frame presented with nothing drawn into its image, or everything discarded |
| world and sky shredded for seconds | geometry or a map read while it is being written |
| world absent, characters and 2D correct | the world's draws lost a resource the skin and 2D paths do not share |

## Evidence gathered

* **8617 frames traced** (every frame, one line each: index, swap chain
  generation, image, slot, extent, window pass open, draws, triangles, snapshot
  ready) over a 60-shot run that resized the window five times between 1920x1080
  and 640x480.
* Of those 8617 frames **exactly one submitted no draws**:
  `frame 90: gen 1 image 2 slot 0 extent 640x480 window 0 draws 0 tris 0`. That
  is a frame presented without ever opening the window pass: the acquired image
  keeps whatever it held, and on its first use after a swap chain create that is
  undefined. It is the empty frame, and it is a *frame the game chose not to
  render*, not a resource being misused.
* **0 of 60 shots** had a bottom half under 5 levels, across the five resizes.
* Validation: **0 errors, 0 warnings** in every run quoted here.

## The audit

| # | Resource / state | Class | Verdict |
| :-- | :--- | :--- | :--- |
| 1 | Swap chain images, acquire and present semaphores | image-available per in-flight slot (2), render-finished per swap image (up to 8) | **Correct.** A semaphore is never reused before its own wait has been consumed. |
| 2 | Frame command buffers and fences | one command buffer and one fence per in-flight slot | **Correct.** `beginFrameFor` waits the slot's fence, then resets that slot's buffer. The reset can never touch a buffer the GPU is executing. |
| 3 | Window colour attachment layout | tracked per swap image (`imageLayout[imageIndex]`) | **Correct**, because the swap chain image, not the frame slot, is the identity that matters. |
| 4 | Window **depth** attachment layout | **assumed**, never tracked | **Fragile.** Every pass declares its own initial/final layout, and the AO copy hard-codes `DEPTH_STENCIL_ATTACHMENT_OPTIMAL` as the old layout. It is correct today only because every pass leaves the depth as an attachment - the assumption is not checked anywhere. |
| 5 | Offscreen (camera texture) colour | one image, shared | **Racy in principle, harmless in practice**: nothing samples it on the GPU; only the CPU probe reads it, and that read waits for the device. |
| 6 | Offscreen (camera texture) **depth** = the sun shadow map | **one image shared by both in-flight slots** | **Racy.** The light pass writes it; the shaded pass of the other in-flight frame samples it. There is no barrier between the two submissions. This is the shredding class. |
| 7 | The AO depth snapshot | one image, written by a submission of its own after present, read by the next frame | **Fixed this session.** The copy used to be recorded into the frame's own command buffer and its guard required a frame that was not yet open, so it never ran at all; it now runs in its own submission, fenced. |
| 8 | Descriptor sets | pool per in-flight slot, reset when that slot's fence has passed | **Correct.** |
| 9 | Vertex and constant rings | region per in-flight slot, offset chosen from `vk.frame` | **Correct**, and the reset counter stayed 0/0 in every run. |
| 10 | Texture uploads | own command buffer, own fence, staging freed after the fence | **Correct.** |
| 11 | Pipeline selection (depth test/write, blend, cull) | baked into the pipeline key from the state cache at draw time | **Correct**, and it is why the shadow pass writes depth now that the depth is stored. |
| 12 | Present | FIFO, image index from acquire, swap chain recreated on out-of-date | **One hole**: a frame that opens no pass presents its image without clearing it (row 13). |
| 13 | A frame with no draws | presented as-is | **Broken on first use of an image.** `window 0, draws 0` presents an image that was never written this frame; after a swap chain create that is undefined memory. |
| 14 | Depth attachment `storeOp` | was `DONT_CARE` for both the window and the offscreen pass | **Was wrong**, and it was the shadow bug: an attachment that is sampled afterwards must be stored. Every surface lost its sun (frame mean 32.5 against 91.8). Now `STORE`. |

## What the row-14 defect looked like

The shadow map's depth is written by the light pass and sampled by the shaded
pass. `storeOp = DONT_CARE` says the contents are undefined the moment the pass
ends, so the sampler read zeros - a caster at the near plane covering the whole
map - and every lit surface lost its sun. The frame was **32.5/29.8/25.1** with
the casters present in the CPU copy of the map and absent from the picture.

With the depth stored the same pose reads **71.7/72.0/67.2** at the street, and
the map now reports `1.00` on open ground and `0.00` under the car, which is the
D3D9 contract.

## Verdict

* Rows 6 and 13 are the two real defects left in this path. Row 6 is the
  per-in-flight-frame depth for camera textures; row 13 is a frame that must be
  cleared (or not presented) when the game draws nothing.
* Rows 3, 4 and 12 are the assumption set that makes an occasionally wrong frame
  possible: the layouts are right by induction rather than by tracking.
* Everything else is per-frame or fenced, and the counters agree: 0 validation
  errors and 0 ring resets across 8617 traced frames.

## The harness's own pins, audited

The missing HUD was not the renderer: `neoshot.py` pinned `[Display] ShowHud = 0`
so comparison frames had no HUD pixels, the game saved it, and every later run
started with the top-right HUD gated off. It cost the user hours of asking for
it. Every other pin was read the same way, and two more were doing the same kind
of damage:

| pin | what it turns off | does a test frame need it off? |
| :--- | :--- | :--- |
| `Display.ShowHud`, `ShowLegends` | the whole top-right HUD | **No.** Flipped to 1: a test frame shows every element on purpose, because an element that is silently off is an element never tested. |
| `Coral.Enabled=0` | **the renderer under test** | **No.** Pinned whenever the key existed, so every frame those scripts took was measured with Coral disabled. |
| `Display.PedDensity=0`, `CarDensity=0` | every ped and car in the world | **No.** A frame with no peds and no cars can never show a ped's or a car's shadow, which is exactly what has been asked for repeatedly. |
| `Rendering.NewRenderer=0` | the Neo renderer | Only for Coral frames; it means a "Coral" test frame never exercises Neo. |
| `Debug.DebugWindow=0` | the debug overlay | Yes - it covers the picture. |
| `VideoMode.Width/Height` | nothing, but **each change is a swap chain recreate** | **No.** The size now lives in the config; a run that writes it recreates the swap chain for no reason. |

## The sky alternation, measured

With the config at 1920x1080 and no resize in the run, one small view turn
followed by **24 consecutive rendered frames** (`shot burst 24`) gave a top-third
mean of **32.7 on every frame**, even 32.7 and odd 32.7, and **0 frames with a
black sky**. The one bad frame in 8617 traced frames was at `extent 640x480`,
the small window every install used to open at, which is also the size in the
user's photograph: the alternation is the early small-window frames, and the
config size is the cure. Row 13 stays as the reason those frames were black at
all - a frame that opens no pass presents an image nobody wrote.

