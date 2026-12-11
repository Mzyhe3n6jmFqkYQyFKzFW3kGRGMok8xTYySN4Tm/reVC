#define WITHD3D
#include "common.h"

#ifdef EXTENDED_PIPELINES

#include "TxdStore.h"
#include "coral.h"
#include "neopipes.h"

#ifndef LIBRW
#error "Need librw for EXTENDED_PIPELINES"
#endif

// The part of the family that is not a pipeline: the material plugin the
// material table fills in, the selector, and the Attach* entry points that hand
// an atomic to whichever pipeline is selected. The pipelines themselves are
// neopipes.cpp and coral.cpp; nothing of either is repeated here.
namespace CustomPipes {

rw::int32 CustomMatOffset;

void *CustomMatCtor(void *object, int32, int32) {
  CustomMatExt *ext = GetCustomMatExt((rw::Material *)object);
  ext->glossTex = nil;
  ext->haveGloss = false;
  ext->normalTex = nil;
  ext->normalStrength = 0.0f;
  ext->haveNormal = false;
  ext->uvScale[0] = ext->uvScale[1] = 1.0f;
  ext->worldProjection = false;
  ext->emissive = false;
  ext->emissiveColor[0] = ext->emissiveColor[1] = ext->emissiveColor[2] = 1.0f;
  ext->emissiveStrength = 0.0f;
  ext->generation = 0;
  return object;
}

void *CustomMatCopy(void *dst, void *src, int32, int32) {
  CustomMatExt *srcext = GetCustomMatExt((rw::Material *)src);
  CustomMatExt *dstext = GetCustomMatExt((rw::Material *)dst);
  dstext->glossTex = srcext->glossTex;
  dstext->haveGloss = srcext->haveGloss;
  dstext->normalTex = srcext->normalTex;
  dstext->normalStrength = srcext->normalStrength;
  dstext->haveNormal = srcext->haveNormal;
  dstext->uvScale[0] = srcext->uvScale[0];
  dstext->uvScale[1] = srcext->uvScale[1];
  dstext->worldProjection = srcext->worldProjection;
  dstext->emissive = srcext->emissive;
  dstext->emissiveColor[0] = srcext->emissiveColor[0];
  dstext->emissiveColor[1] = srcext->emissiveColor[1];
  dstext->emissiveColor[2] = srcext->emissiveColor[2];
  dstext->emissiveStrength = srcext->emissiveStrength;
  dstext->generation = srcext->generation;
  return dst;
}

/*
 * The selector and its dispatch
 */

int32 VehiclePipeSwitch = VEHICLEPIPE_MATFX;

void AttachVehiclePipe(rw::Atomic *atomic) {
  if (VehiclePipeSwitch == VEHICLEPIPE_CORAL) {
    Coral::AttachVehiclePipe(atomic);
    return;
  }
  if (VehiclePipeSwitch != VEHICLEPIPE_NEO)
    return;
  NeoPipes::AttachVehiclePipe(atomic);
}

void AttachVehiclePipe(rw::Clump *clump) {
  FORLIST(lnk, clump->atomics)
  AttachVehiclePipe(rw::Atomic::fromClump(lnk));
}

void AttachWorldPipe(rw::Atomic *atomic) {
  if (VehiclePipeSwitch == VEHICLEPIPE_CORAL) {
    Coral::AttachWorldPipe(atomic);
    return;
  }
  if (VehiclePipeSwitch != VEHICLEPIPE_NEO)
    return;
  NeoPipes::AttachWorldPipe(atomic);
}

void AttachWorldPipe(rw::Clump *clump) {
  FORLIST(lnk, clump->atomics)
  AttachWorldPipe(rw::Atomic::fromClump(lnk));
}

void AttachGlossPipe(rw::Atomic *atomic) {
  // Coral shades the wet-road gloss inside its own pass, so the model only has
  // to reach the pipeline that draws it.
  if (VehiclePipeSwitch == VEHICLEPIPE_CORAL) {
    Coral::AttachWorldPipe(atomic);
    return;
  }
  if (VehiclePipeSwitch != VEHICLEPIPE_NEO)
    return;
  NeoPipes::AttachGlossPipe(atomic);
}

void AttachGlossPipe(rw::Clump *clump) {
  // The clump form has always gone through the world attach, not the gloss one.
  FORLIST(lnk, clump->atomics)
  AttachWorldPipe(rw::Atomic::fromClump(lnk));
}

void AttachRimPipe(rw::Atomic *atomic) {
  if (VehiclePipeSwitch == VEHICLEPIPE_CORAL) {
    Coral::AttachRimPipe(atomic);
    return;
  }
  if (VehiclePipeSwitch != VEHICLEPIPE_NEO)
    return;
  NeoPipes::AttachRimPipe(atomic);
}

void AttachRimPipe(rw::Clump *clump) {
  FORLIST(lnk, clump->atomics)
  AttachRimPipe(rw::Atomic::fromClump(lnk));
}

/*
 * High level stuff
 */

// The order the family starts and stops in. Everything created here is Neo's;
// Coral starts and stops from its own entry points.
void CustomPipeInit(void) {
  NeoPipes::CustomPipeInit();
}

void CustomPipeShutdown(void) {
  NeoPipes::CustomPipeShutdown();
}

void CustomPipeRegister(void) {
#ifdef RW_OPENGL
  NeoPipes::CustomPipeRegisterGL();
#endif

  CustomMatOffset = rw::Material::registerPlugin(
      sizeof(CustomMatExt), MAKECHUNKID(rwVENDORID_ROCKSTAR, 0x80),
      CustomMatCtor, nil, CustomMatCopy);
}

// Load textures from generic as fallback

rw::TexDictionary *genericTxd;
rw::Texture *(*defaultFindCB)(const char *name);

static rw::Texture *customFindCB(const char *name) {
  rw::Texture *res = defaultFindCB(name);
  if (res == nil)
    res = genericTxd->find(name);
  return res;
}

void SetTxdFindCallback(void) {
  int slot = CTxdStore::FindTxdSlot("generic");
  CTxdStore::AddRef(slot);
  // TODO: function for this
  genericTxd = CTxdStore::GetSlot(slot)->texDict;
  assert(genericTxd);
  if (defaultFindCB == nil)
    defaultFindCB = rw::Texture::findCB;
  rw::Texture::findCB = customFindCB;
}

} // namespace CustomPipes

#endif
