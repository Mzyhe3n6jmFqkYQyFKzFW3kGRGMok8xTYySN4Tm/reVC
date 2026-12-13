// Direct3D 12 half of the game's object renderer.
//
// The Direct3D 9 and GL3 files here are shader pipelines and a per-frame
// batching scheme built around them. This one is smaller on purpose: the
// atomic's own pipeline instances the geometry once and draws it with the
// backend's object shader, so the world path does not need to know about
// instance headers, transformed vertices or blend lists.
//
// The shading itself is Coral's, in coral_d3d12.cpp and the backend: an atomic
// that Coral selected carries Coral's pipeline, so this file only has to hand
// it the frame's states and let it render. A batch that asks to be blended is
// drawn where it stands (the blend state reaches the pipeline state), so it is
// present rather than sorted: the map's transparency order is the next phase.
#include "common.h"
#include "pipes.h"

#ifdef RW_D3D12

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

void AtomicFirstPass(RpAtomic *atomic, int) {
  DrawAtomic(atomic);
}

void AtomicFullyTransparent(RpAtomic *atomic, int, int) {
  // The blend passes are not sorted in this backend yet. Drawing the atomic
  // here keeps it on screen in the wrong order instead of leaving a hole in the
  // map.
  DrawAtomic(atomic);
}

void RenderBlendPass(int) {}

// A far-field tile: the same object path, with the mode's states. The depth
// push the other backends apply is a raster state the backend reads; on this
// one the mode picks the blend and the write mask.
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
// Neo's pipes are the shader family this backend does not run: every entry
// point exists so the shared start-up and shut-down link, and none of them
// creates anything.
namespace NeoPipes {
void DestroyVehiclePipe(void) {}
void DestroyWorldPipe(void) {}
void DestroyGlossPipe(void) {}
void DestroyRimLightPipes(void) {}
} // namespace NeoPipes
#endif

#endif // RW_D3D12
