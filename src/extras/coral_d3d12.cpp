// Direct3D 12 stand-in for Coral's platform half.
//
// Coral's pipes are shader pipelines; the D3D12 backend has no object pipeline
// yet, so the pipes are nil and the sky is not Coral's. RenderSky answering
// false is the engine's signal to paint the cleared gradient it already owns,
// which keeps the frame well defined instead of leaving a hole.
#include "common.h"
#include "coral.h"

#ifdef RW_D3D12

namespace Coral {

rw::ObjPipeline *vehiclePipe;
rw::ObjPipeline *worldPipe;
rw::ObjPipeline *propPipe;
rw::ObjPipeline *pedPipe;
rw::ObjPipeline *pedSkinPipe;

void CreatePipes(void) {}
void DestroyPipes(void) {}

bool RenderSky(void) { return false; }

} // namespace Coral

#endif // RW_D3D12
