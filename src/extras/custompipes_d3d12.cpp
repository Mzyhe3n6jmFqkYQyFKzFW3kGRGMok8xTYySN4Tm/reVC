// Direct3D 12 half of the game's object renderer.
//
// The Direct3D 9 and GL3 files here are shader pipelines and a per-frame
// batching scheme built around them. This one is smaller on purpose: the
// atomic's own pipeline instances the geometry once and draws it with the
// backend's object shader, so the world path does not need to know about
// instance headers, transformed vertices or blend lists.
//
// What is deliberately not here yet: Coral's and Neo's shading, the sky, the
// sun shadow, and transparency. Opaque and alpha-tested geometry is drawn where
// it stands, with its prelight colour and its texture; a batch that asks to be
// blended is drawn in the same pass, so it is present but not sorted.
#include "common.h"
#include "custompipes.h"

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
void DrawTileAtomic(RpAtomic *, int, int) {}
} // namespace WorldRender

#ifdef EXTENDED_PIPELINES
namespace CustomPipes {

void CreateVehiclePipe(void) {}
void DestroyVehiclePipe(void) {}
void CreateWorldPipe(void) {}
void DestroyWorldPipe(void) {}
void CreateGlossPipe(void) {}
void DestroyGlossPipe(void) {}
void CreateRimLightPipes(void) {}
void DestroyRimLightPipes(void) {}

} // namespace CustomPipes
#endif

#endif // RW_D3D12
