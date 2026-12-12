# The sky's alternation, instrumented

## What the user reported

Turning the view slightly makes the **sky** alternate between blue and black,
back and forth, while the world stays. That is a different defect from the world
shredding and from the empty frame: the world is drawn, the sky is not, and it
alternates.

## Why the bursts so far could not see it

Every burst on this line takes one shot a second. With two frames in flight, a
one-per-second sample lands on the same slot each time - the series is aliased -
so an alternation of two frames is invisible in it. Measured over 60 consecutive
frames taken back to back at the car park pose, the luminance went
**30.07 -> 30.25 -> 30.18**: a 0.2 level drift over 60 frames and no
alternation at all. Either the pose does not produce it or the sample did.

## The instrument

`shot burst N` in the bridge writes N consecutive **rendered** frames from inside
the frame loop, `opencode-burstNNN.png`, one per frame. That is the only way to
count "every other frame" instead of watching it. The files are written next to
the executable, like the single shot.

## The two experiments that separate the candidates

1. **A magenta clear.** If the sky flashes blue/magenta, the sky draw is being
   *dropped* on those frames; if it flashes blue/black, something is *drawing*
   black - a null texture or a degenerate mesh. The clear colour is set by the
   camera's own `RwCameraClear`, and `ensurePassOpen` falls back to black when
   the frame has no clear colour pending, which is the cheapest black on this
   path and the first thing to rule out.
2. **No sky at all** for one run. The background must then be a constant clear
   colour with no flicker. If the flicker survives, the alternating resource is
   shared with the world and the sky is the symptom.

## The candidates that fit a sky-only, alternating, view-change-triggered loss

| # | candidate | why the symptom fits |
| :-- | :--- | :--- |
| 1 | the sky's geometry in the per-frame vertex ring | a slot that is never written, or an offset taken from the frame index, draws an empty mesh and the frame falls through to the clear |
| 2 | the sky's texture or descriptor set | a set written for one slot only samples nothing, and nothing reads black |
| 3 | state left over from the shadow pass | the dome seen from inside is culled by the pass's cull mode; whether it survives depends on whether the map was rebuilt that frame - which alternates with the cache |
| 4 | the clear colour not yet set when the pass opens | `haveClearColour` is reset every frame and consumed by the first pass; a frame whose scene pass opens before the scene camera's clear shows black behind the world |

Candidate 3 is the one that would alternate with the shadow map's cache: the
map is rebuilt for a run of frames after a cell or light change and then served
from the cache, and the pass that leaves cull state behind runs only in the
rebuild frames.

## Where the sky is drawn

`Coral::RenderSky()` is the game-side hook, and on Vulkan it returns `false`
(`src/extras/coral_vulkan.cpp`), so the sky in a Vulkan frame comes from
somewhere else: either the engine's own sky geometry or **the clear colour**.
That is what the magenta experiment settles in one run - paint the clear
magenta, and a sky that flashes blue/magenta is a missing draw over a good
clear, while blue/black is either a drawn black or a clear that was not
applied. If it is the clear, the alternation is a frame that opens the scene's
pass before the camera's clear colour is pending, which is a single-frame state
and exactly the shape reported.
