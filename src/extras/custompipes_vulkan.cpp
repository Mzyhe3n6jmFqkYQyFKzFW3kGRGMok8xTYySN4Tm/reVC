// Vulkan half of the game's object renderer.
//
// The Direct3D 9 and GL3 files here are shader pipelines and a per-frame
// batching scheme built around them. This one is small for the same reason the
// Direct3D 12 one is: the atomic's own pipeline instances the geometry once and
// draws it with the backend's object shader, so the world path does not need to
// know about instance headers, transformed vertices or blend lists.
//
// What it does not have yet is the shade itself. The backend's object pipeline
// arrives with the map (the first atomic and the first sector), so until then
// the state this file sets reaches a pipeline that draws the stock way.
#include "common.h"
#include "pipes.h"
#include "neopipes.h"

#ifdef RW_VULKAN

namespace WorldRender {
int numBlendInsts[3];

// State the map's opaque geometry needs, set once per atomic. The backend reads
// these from its own cache; what matters is that depth testing and writing are
// on and that a cut-out's alpha is tested rather than blended.
static void SetWorldState(void) {
  rw::SetRenderState(rw::ZTESTENABLE, 1);
  rw::SetRenderState(rw::ZWRITEENABLE, 1);
  rw::SetRenderState(rw::ALPHATESTFUNC, rw::ALPHAGREATEREQUAL);
  rw::SetRenderState(rw::ALPHATESTREF, 1);
  rw::SetRenderState(rw::CULLMODE, rw::CULLNONE);
  // Fog is left as the frame set it: the object shader applies the camera's fog
  // range, and the horizon has to come out of it the way the Direct3D 9 shader
  // does.
}

static void DrawAtomic(RpAtomic *atomic) {
  if (atomic == nil || atomic->geometry == nil)
    return;
  SetWorldState();
  atomic->getPipeline()->instance(atomic);
  atomic->getPipeline()->render(atomic);
}

void AtomicFirstPass(RpAtomic *atomic, int) { DrawAtomic(atomic); }

void AtomicFullyTransparent(RpAtomic *atomic, int, int) {
  // The blend passes are not sorted in this backend yet. Drawing the atomic
  // here keeps it on screen in the wrong order instead of leaving a hole in the
  // map.
  DrawAtomic(atomic);
}

void RenderBlendPass(int) {}

// A far-field tile: the same object path, with the mode's states.
void DrawTileAtomic(RpAtomic *atomic, int mode, int) {
  if (atomic == nil || atomic->geometry == nil)
    return;
  rw::SetRenderState(rw::ZTESTENABLE, 1);
  rw::SetRenderState(rw::ZWRITEENABLE, mode != WORLD_TILE_BLEND &&
                                           mode != WORLD_TILE_ADD);
  rw::SetRenderState(rw::ALPHATESTFUNC,
                     mode == WORLD_TILE_CUTOUT ? rw::ALPHAGREATEREQUAL
                                               : rw::ALPHAALWAYS);
  rw::SetRenderState(rw::ALPHATESTREF, 1);
  rw::SetRenderState(rw::CULLMODE, rw::CULLNONE);
  if (mode == WORLD_TILE_ADD) {
    rw::SetRenderState(rw::SRCBLEND, rw::BLENDONE);
    rw::SetRenderState(rw::DESTBLEND, rw::BLENDONE);
  } else if (mode == WORLD_TILE_BLEND) {
    rw::SetRenderState(rw::SRCBLEND, rw::BLENDSRCALPHA);
    rw::SetRenderState(rw::DESTBLEND, rw::BLENDINVSRCALPHA);
  } else {
    rw::SetRenderState(rw::SRCBLEND, rw::BLENDONE);
    rw::SetRenderState(rw::DESTBLEND, rw::BLENDZERO);
  }
  atomic->getPipeline()->instance(atomic);
  atomic->getPipeline()->render(atomic);
  rw::SetRenderState(rw::SRCBLEND, rw::BLENDSRCALPHA);
  rw::SetRenderState(rw::DESTBLEND, rw::BLENDINVSRCALPHA);
}
} // namespace WorldRender

#ifdef EXTENDED_PIPELINES
// Neo's pipes on Vulkan. Only the vehicle pipe exists as a shaded pass so far:
// it draws the engine's lit program with the reflection the frame rendered.
// The world, gloss and rim families stay the stock pipeline (their attach
// points leave the atomic's own pipeline in place when they are nil), which is
// what this backend has always drawn with.
namespace NeoPipes {
void CreateVehiclePipe(void) {
  vehiclePipe = rw::vulkan::makeNeoVehiclePipeline();
}
void CreateWorldPipe(void) {}
void CreateGlossPipe(void) {}
void CreateRimLightPipes(void) {}
void DestroyVehiclePipe(void) {
  if (vehiclePipe) {
    vehiclePipe->destroy();
    vehiclePipe = nil;
  }
}
void DestroyWorldPipe(void) {}
void DestroyGlossPipe(void) {}
void DestroyRimLightPipes(void) {}
} // namespace NeoPipes
#endif

#endif // RW_VULKAN
