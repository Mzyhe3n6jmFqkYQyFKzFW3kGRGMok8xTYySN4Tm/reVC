// Vulkan half of Coral.
//
// Coral is the game's shaded pipeline: the frame's sun, sky and lamps go into
// one record, a material's metalness, roughness, maps and emission into another,
// and every atomic is drawn through them. The Direct3D 9, GL3 and Direct3D 12
// halves turn those records into their backend's calls; this one does not have
// them yet, because the backend's shaded object pass arrives with the map.
//
// So this file answers the shared interface honestly rather than pretending:
// the pipes are the stock ones (an atomic Coral selects draws the way the
// engine has always drawn it), and RenderSky declines so the engine paints its
// own sky. When the shaded pass lands, this file becomes the Direct3D 12 file
// with the backend's names, which is exactly what that one is to Direct3D 9's.
#include "common.h"

#ifdef RW_VULKAN

#include "CoralMaterials.h"
#include "CoralShadow.h"
#include "Renderer.h"
#include "Timecycle.h"
#include "coral.h"
#include "pipes.h"

#ifdef EXTENDED_PIPELINES

#ifndef LIBRW
#error "Need librw for EXTENDED_PIPELINES"
#endif

namespace Coral {

rw::ObjPipeline *vehiclePipe;
rw::ObjPipeline *worldPipe;
rw::ObjPipeline *propPipe;
rw::ObjPipeline *pedPipe;
rw::ObjPipeline *pedSkinPipe;

void CreatePipes(void) {
  // The stock pipeline of this platform: the game's renderer calls instance()
  // and render() on whatever is attached, and until the shaded pass exists that
  // is the pipeline the engine made for the backend.
  rw::ObjPipeline *stock = rw::engine->driver[rw::PLATFORM_VULKAN]->defaultPipeline;
  vehiclePipe = stock;
  worldPipe = stock;
  propPipe = stock;
  pedPipe = stock;
  pedSkinPipe = nil;
  if (stock == nil)
    LOGD(LOGCAT_DEFAULT, "coral: the vulkan backend has no stock pipeline yet\n");
}

void DestroyPipes(void) {
  // The stock pipeline belongs to the engine; there is nothing of Coral's to
  // destroy while the shaded pass is missing.
  vehiclePipe = nil;
  worldPipe = nil;
  propPipe = nil;
  pedPipe = nil;
  pedSkinPipe = nil;
}

// Nothing here draws into a target of its own, so there is no frame size to
// probe; the Direct3D 9 half uses this to prove a pass drew where it should.
void ProbeFrameSize(const char *where) { (void)where; }

bool RenderSky(void) {
  // The engine's own sky, drawn the way the Direct3D 9 path draws it without
  // Coral. False is the answer Coral::RenderSky exists to be able to give.
  return false;
}

} // namespace Coral

#endif // EXTENDED_PIPELINES
#endif // RW_VULKAN
