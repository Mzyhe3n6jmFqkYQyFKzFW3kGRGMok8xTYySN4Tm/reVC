// Direct3D 12 stand-in for the platform half of the extended pipelines.
//
// The WorldRender passes and the custom object pipelines are shader work that
// belongs to a backend that can draw objects. The D3D12 backend draws
// immediate-mode geometry only, so these entries do nothing: the world is not
// drawn, which is exactly what this phase promises, and the engine's own draw
// calls stay valid instead of failing to link.
//
// The file is inert on every other platform; the real ones are
// custompipes_d3d9.cpp and custompipes_gl.cpp.
#include "common.h"
#include "custompipes.h"

#ifdef RW_D3D12

namespace WorldRender {
int numBlendInsts[3];

void AtomicFirstPass(RpAtomic *, int) {}
void AtomicFullyTransparent(RpAtomic *, int, int) {}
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
