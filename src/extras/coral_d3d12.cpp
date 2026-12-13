// Direct3D 12 half of Coral.
//
// This is the same model coral_d3d9.cpp and coral_gl.cpp implement: the frame's
// sun, sky and lamps go into one record, a material's metalness, roughness,
// maps and emission into another, and every atomic is drawn through them. The
// arithmetic is not repeated here - it lives in UpdateLighting() and in the
// material tables - so the three backends agree about what a surface is; what
// this file owns is turning those records into the backend's calls and drawing
// the sky.
//
// The backend's shaded pass (librw d3d12/d3d12coral.cpp) is the other half: it
// holds the shader, the pipeline states, the constant ring and the sun shadow
// map's depth target.
#include "common.h"

#ifdef RW_D3D12

#include "CoralMaterials.h"
#include "CoralShadow.h"
#include "CoralAO.h"
#include "Renderer.h"
#include "RwHelper.h"
#include "Timer.h"
#include "Timecycle.h"
#include "coral.h"
#include "pipes.h"

#ifdef EXTENDED_PIPELINES

#ifndef LIBRW
#error "Need librw for EXTENDED_PIPELINES"
#endif

namespace Coral {

// The frame-size check the other halves run against their device: here the
// question is whether the camera, the window and the swap chain are the same
// size, because on this backend the scene target follows the swap chain and the
// swap chain follows the camera. One line a second, and only when they differ.
void ProbeFrameSize(const char *where) {
  static uint32 last;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (now - last < 1000)
    return;
  last = now;

  int32 cw = 0, ch = 0;
  if (rw::engine->currentCamera != nil &&
      rw::engine->currentCamera->frameBuffer != nil) {
    cw = rw::engine->currentCamera->frameBuffer->width;
    ch = rw::engine->currentCamera->frameBuffer->height;
  }
  if (cw != RsGlobal.width || ch != RsGlobal.height)
    LOGW(LOGCAT_RENDERER,
         "coral frame: camera %dx%d is not the window %dx%d at %s\n", cw, ch,
         RsGlobal.width, RsGlobal.height, where);
}

rw::ObjPipeline *vehiclePipe;
rw::ObjPipeline *worldPipe;
rw::ObjPipeline *propPipe;
rw::ObjPipeline *pedPipe;
rw::ObjPipeline *pedSkinPipe;

/*
 * The frame's lighting record, in the layout the backend's shader declares as
 * its b1: exactly coral_d3d9's c40..c124, field for field, so a value changed
 * in UpdateLighting() reaches this backend without a second translation.
 */
static void UploadFrameLighting(void) {
  rw::d3d12::ObjFrameLighting frame;
  memset(&frame, 0, sizeof(frame));

  memcpy(frame.sunDir, Lighting.sunDir, sizeof(frame.sunDir));
  memcpy(frame.sunColor, Lighting.sunColor, sizeof(frame.sunColor));
  memcpy(frame.skyTop, Lighting.skyTop, sizeof(frame.skyTop));
  memcpy(frame.skyHorizon, Lighting.skyHorizon, sizeof(frame.skyHorizon));
  memcpy(frame.ground, Lighting.ground, sizeof(frame.ground));
  memcpy(frame.ambient, Lighting.ambient, sizeof(frame.ambient));
  memcpy(frame.ambientC0, Lighting.ambientC0, sizeof(frame.ambientC0));
  memcpy(frame.ambientC1, Lighting.ambientC1, sizeof(frame.ambientC1));

  rw::V3d eye = rw::engine->currentCamera->getFrame()->getLTM()->pos;
  frame.eye[0] = eye.x;
  frame.eye[1] = eye.y;
  frame.eye[2] = eye.z;
  frame.eye[3] = 1.0f;

  // The Direct3D 9 uploader writes the LDR exposure, the HDR target flag, the
  // daylight and the debug view into c42. The exposure is 1 here because the
  // only frame this backend resolves is the LDR one.
  frame.misc[0] = 1.0f;
  frame.misc[1] = Lighting.params[1];
  frame.misc[2] = Lighting.params[0];
  frame.misc[3] = (float)DebugView;

  // CoralAO's sky visibility is the previous frame's buffer on this backend, as
  // it is on Direct3D 9; the ambient band is what it multiplies. The passes
  // themselves run at the end of the frame, in the backend, on the frame depth.
  // The occlusion is computed in the shaded program from this frame's depth,
  // multiplied into the ambient band; the old AO pass and its targets are not
  // used at all (see the backend's SkyVisibility).
  frame.occlusion[0] = CoralAO::Enabled() ? CoralAO::AOStrength : 0.0f;
  // y: the taps' radius in pixels. zw: one texel, so the program can turn the
  // pixel position into a uv - the field a test can see is written, not assumed.
  frame.occlusion[1] = 18.0f;
  {
    int32 w = 1280, h = 720;
    if (rw::engine->currentCamera != nil &&
        rw::engine->currentCamera->frameBuffer != nil) {
      if (rw::engine->currentCamera->frameBuffer->width > 0)
        w = rw::engine->currentCamera->frameBuffer->width;
      if (rw::engine->currentCamera->frameBuffer->height > 0)
        h = rw::engine->currentCamera->frameBuffer->height;
    }
    frame.occlusion[2] = 1.0f / (float)w;
    frame.occlusion[3] = 1.0f / (float)h;
  }
  // The old path is switched off rather than left running: its pass allocates
  // targets and moves the depth's state, and none of that is needed by the
  // program now that it does the work itself.
  rw::d3d12::aoSetParams(0.0f, CoralAO::AORadius, CoralAO::AOSkyRadius,
                         CoralAO::AOSamples, 0.0f);

  CoralShadow::Constants *shadow =
      (CoralShadow::Constants *)CoralShadow::ShaderConstants();
  memcpy(frame.shadowRows, shadow->worldToShadow, sizeof(frame.shadowRows));
  memcpy(frame.shadowDirection, shadow->lightDirection,
         sizeof(frame.shadowDirection));
  // A cast shadow blocks the sun; it is not a faded blob. The Direct3D 9
  // uploader publishes the strength as 1 for the same reason: the timecyc's
  // shadow alpha is meant for the engine's fake blobs, and with it the factor
  // could never fall below 1-strength and a shadow would read as a smudge.
  frame.shadowDirection[3] = 1.0f;
  memcpy(frame.shadowTexel, shadow->texelSize, sizeof(frame.shadowTexel));
  memcpy(frame.shadowDepth, shadow->depthRange, sizeof(frame.shadowDepth));
  memcpy(frame.shadowBias, shadow->bias, sizeof(frame.shadowBias));
  memcpy(frame.nearRows, shadow->nearWorldToShadow, sizeof(frame.nearRows));
  memcpy(frame.nearTexel, shadow->nearTexelSize, sizeof(frame.nearTexel));
  memcpy(frame.nearDepth, shadow->nearDepthRange, sizeof(frame.nearDepth));
  memcpy(frame.nearBias, shadow->nearBias, sizeof(frame.nearBias));

  int count = Lighting.lightCount;  if (count < 0)
    count = 0;
  if (count > CORAL_LIGHT_MAX)
    count = CORAL_LIGHT_MAX;
  if (count > 0)
    memcpy(frame.lights, Lighting.lights,
           (size_t)count * 16 * sizeof(float));
  frame.lightParams[0] = (float)count;
  frame.lightParams[1] = 1.0f; // gain: a light is a light, no global fudge

  rw::d3d12::objSetFrameLighting(&frame);
}

/*
 * What one material's draw found in the table, accumulated per atomic by
 * ShadedRender. The bits are the fields CoralMaterials::NoteAtomic takes; they
 * are tested together once the atomic has drawn, so an atomic counts once.
 */
enum {
  COV_MATCHED = 1,
  COV_MAPS = 2,
  COV_PACKED = 4,
  COV_ALBEDO = 8,
};

/*
 * One material, in the layout the backend's shader declares as its b2: c40..c59
 * of the Direct3D 9 pipeline. Every value comes from the same getters that
 * backend uses, so a table entry means the same thing on both.
 *
 * Returns which table answers this material took (COV_*), because a value the
 * shader cannot show is a value nobody can count: the coverage line is what says
 * the world reaches this function at all.
 */
static int BindMaterialConstants(rw::Material *material, int flags) {
  rw::d3d12::ObjMaterial m;
  memset(&m, 0, sizeof(m));

  float classMetal =
      (flags & CORAL_DRAW_VEHICLE) ? VehicleMetalness : WorldMetalness;
  float classRough =
      (flags & CORAL_DRAW_VEHICLE) ? VehicleRoughness : WorldRoughness;
  float s = material->surfaceProps.specular;
  GetMaterialSpecular(material, &s);
  s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
  float metal = classMetal * s;
  float rough = 1.0f - s * (1.0f - classRough);
  float overMetal, overRough;
  if (GetMaterialSurface(material, &overMetal, &overRough)) {
    metal = overMetal;
    rough = overRough;
  }
  if (rough < 0.03f)
    rough = 0.03f;

  m.coralMat[0] = metal;
  m.coralMat[1] = rough;
  m.coralMat[2] = LightmapEnable ? LightmapMult : 0.0f;
  m.coralMat[3] = GlossEnable ? GlossMult : 0.0f;

  rw::Texture *gloss = GlossEnable ? GetGlossTex(material) : nil;
  // The same four values the Direct3D 9 uploader writes: the class, whether the
  // material has a gloss texture, the game's ambient, and the lightmap flag.
  m.coralFlags[0] = (flags & CORAL_DRAW_VEHICLE) ? 1.0f : 0.0f;
  m.coralFlags[1] = gloss != nil ? 1.0f : 0.0f;
  m.coralFlags[2] = material->surfaceProps.ambient;
  m.coralFlags[3] = LightmapEnable && HasLightmap(material) ? 1.0f : 0.0f;

  m.matColour[0] = material->color.red / 255.0f;
  m.matColour[1] = material->color.green / 255.0f;
  m.matColour[2] = material->color.blue / 255.0f;
  m.matColour[3] = material->color.alpha / 255.0f;

  float uvScale[2] = {1.0f, 1.0f};
  bool worldProjection = false;
  rw::Texture *normal =
      GetNormalTex(material, &m.normal[1], uvScale, &worldProjection);

  MaterialMapSet maps;
  GetMaterialMaps(material, &maps);
  m.normal[2] = uvScale[0];
  m.normal[3] = uvScale[1];
  if (normal != nil) {
    m.normal[0] = 1.0f;
  } else {
    m.normal[1] = 0.0f;
    if (maps.packed != nil) {
      m.normal[2] = maps.uvScale[0];
      m.normal[3] = maps.uvScale[1];
      worldProjection = maps.worldProjection;
    } else {
      m.normal[2] = m.normal[3] = 1.0f;
    }
  }

  rw::Texture *gated = normal != nil ? normal : maps.packed;
  m.normalSize[0] =
      gated != nil && gated->raster != nil ? (float)gated->raster->width : 1.0f;
  m.normalSize[1] =
      gated != nil && gated->raster != nil ? (float)gated->raster->height : 1.0f;
  m.normalSize[2] = worldProjection ? 1.0f : 0.0f;

  m.maps[0] = maps.packed != nil ? 1.0f : 0.0f;
  m.maps[1] = maps.ao ? 1.0f : 0.0f;
  m.maps[2] = maps.roughness ? 1.0f : 0.0f;
  m.maps[3] = maps.metalness ? 1.0f : 0.0f;
  m.mapMisc[0] = maps.emissive != nil ? 1.0f : 0.0f;
  m.mapMisc[1] = maps.aoStrength;

  float emissionColour[3] = {1.0f, 1.0f, 1.0f};
  float emissionStrength = 0.0f;
  if (GetMaterialEmission(material, emissionColour, &emissionStrength)) {
    m.emissionParams[0] = 1.0f;
    m.emissionParams[1] = emissionStrength;
  }
  m.emissionColour[0] = emissionColour[0];
  m.emissionColour[1] = emissionColour[1];
  m.emissionColour[2] = emissionColour[2];
  m.emissionColour[3] = 1.0f;

  rw::d3d12::objSetMaterial(&m);

  rw::Texture *albedo = CoralMaterials::Albedo(material);
  const CoralMaterials::Entry *entry = CoralMaterials::Find(material);
  int coverage = entry != nil ? COV_MATCHED : 0;
  int bound = 0;
  if (albedo != nil) {
    coverage |= COV_ALBEDO;
    bound |= CoralMaterials::TEXMAP_ALBEDO;
  }
  if (normal != nil) {
    coverage |= COV_MAPS;
    bound |= CoralMaterials::TEXMAP_NORMAL;
  }
  if (maps.packed != nil) {
    coverage |= COV_MAPS | COV_PACKED;
    bound |= CoralMaterials::TEXMAP_PACKED;
  }
  if (maps.emissive != nil) {
    coverage |= COV_MAPS;
    bound |= CoralMaterials::TEXMAP_EMISSIVE;
  }
  if (gloss != nil && entry != nil && entry->hasGloss) {
    coverage |= COV_MAPS;
    bound |= CoralMaterials::TEXMAP_GLOSS;
  }
  // Only when the probe is on: one name compare per draw otherwise, and the
  // frame's cost is not worth paying for a question nobody is asking.
  if (CoralMaterials::TrackingDraws())
    CoralMaterials::NoteDraw(material->texture ? material->texture->name : nil,
                             entry ? entry->name : nil, bound);
  if (albedo == nil)
    albedo = material->texture;
  rw::d3d12::objSetTexture(rw::d3d12::OBJTEX_ALBEDO,
                           albedo ? albedo->raster : nil);
  rw::Texture *dual = nil;
  if (HasLightmap(material)) {
    rw::MatFX *matfx = rw::MatFX::get(material);
    if (matfx != nil)
      dual = matfx->getDualTexture();
  }
  rw::d3d12::objSetTexture(rw::d3d12::OBJTEX_LIGHTMAP,
                           dual ? dual->raster : nil);
  rw::d3d12::objSetTexture(rw::d3d12::OBJTEX_GLOSS,
                           gloss ? gloss->raster : nil);
  rw::d3d12::objSetTexture(rw::d3d12::OBJTEX_NORMAL,
                           normal ? normal->raster : nil);
  rw::d3d12::objSetTexture(rw::d3d12::OBJTEX_PACKED,
                           maps.packed ? maps.packed->raster : nil);
  rw::d3d12::objSetTexture(rw::d3d12::OBJTEX_EMISSIVE,
                           maps.emissive ? maps.emissive->raster : nil);
  return coverage;
}

/*
 * The material coverage line: one line a second, and the only number that says
 * whether the atomics a frame drew ever asked the material table anything.
 *
 * The populations are Coral's own draw classes, because on this backend an
 * atomic's class is the pipeline it was attached to and that is what decides
 * which materials it presents: a building is a simple model and takes the prop
 * pipe, only a generated LOD takes the world pipe, and a class that is drawn
 * through a path that never calls the material set-up would otherwise be
 * invisible.
 *
 * `matched` counts the atomics whose material found a table entry by name,
 * `maps` those that bound at least one of the entry's maps. `packed` and
 * `albedo` come from CoralMaterials' own counters and cover every class: they
 * say whether the packed sampler and the albedo override - the two paths that
 * can change a surface's look - are exercised at all.
 *
 * A class at zero is printed: a zero is the answer this line exists to make
 * visible, and a line that hid it would read as a healthy one.
 */
struct MaterialCoverage {
  int atomics[4];
  int matched[4];
  int maps[4];
};
static MaterialCoverage s_materialCoverage;
static uint32 s_materialCoverageLast;

// CORAL_DRAW_* is a bit, one per draw, in the order the line prints them.
static int CoverageSlot(int flags) {
  switch (flags) {
  case CORAL_DRAW_WORLD:
    return 0;
  case CORAL_DRAW_VEHICLE:
    return 1;
  case CORAL_DRAW_PED:
    return 2;
  case CORAL_DRAW_PROP:
    return 3;
  }
  return -1;
}

static void ReportMaterialCoverage(bool force) {
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (!force && now - s_materialCoverageLast < 1000)
    return;
  s_materialCoverageLast = now;
  CoralMaterials::Coverage mats = CoralMaterials::TakeCoverage();
  LOGD(LOGCAT_DEFAULT,
       "coral coverage: world %d (match %d, maps %d) vehicle %d (match %d, "
       "maps %d) ped %d (match %d, maps %d) prop %d (match %d, maps %d) | "
       "packed %d, albedo %d\n",
       s_materialCoverage.atomics[0], s_materialCoverage.matched[0],
       s_materialCoverage.maps[0], s_materialCoverage.atomics[1],
       s_materialCoverage.matched[1], s_materialCoverage.maps[1],
       s_materialCoverage.atomics[2], s_materialCoverage.matched[2],
       s_materialCoverage.maps[2], s_materialCoverage.atomics[3],
       s_materialCoverage.matched[3], s_materialCoverage.maps[3], mats.packed,
       mats.albedo);
  memset(&s_materialCoverage, 0, sizeof(s_materialCoverage));
}

// One atomic, after its meshes have been resolved: the class it was drawn as and
// the table answers its materials gave (see the COV_* bits).
static void CountMaterialCoverage(int flags, int coverage) {
  int slot = CoverageSlot(flags);
  if (slot >= 0) {
    s_materialCoverage.atomics[slot]++;
    if (coverage & COV_MATCHED)
      s_materialCoverage.matched[slot]++;
    if (coverage & COV_MAPS)
      s_materialCoverage.maps[slot]++;
  }
  CoralMaterials::NoteAtomic((coverage & COV_MATCHED) != 0,
                             (coverage & COV_MAPS) != 0,
                             (coverage & COV_PACKED) != 0,
                             (coverage & COV_ALBEDO) != 0);
}

/*
 * The shaded draw. The backend starts the atomic (pipeline state from the
 * blend and depth states the engine set, the frame record, the shadow map),
 * then each mesh brings its own material and textures.
 */
static bool BeginAtomic(rw::Atomic *atomic, int flags, bool skinned) {
  (void)skinned; // the palette is applied in the vertex ring, not in a shader
  if (!WantsWorld() && flags == CORAL_DRAW_WORLD)
    return false;
  if (!Enabled || atomic == nil || atomic->geometry == nil)
    return false;

  UploadFrameLighting();
  if (!rw::d3d12::objBeginAtomic(atomic))
    return false;

  rw::d3d12::InstanceDataHeader *header =
      (rw::d3d12::InstanceDataHeader *)atomic->geometry->instData;
  if (header == nil || header->platform != rw::PLATFORM_D3D12)
    return false;
  return true;
}

static void ShadedRender(rw::Atomic *atomic,
                         rw::d3d12::InstanceDataHeader *header, int flags) {
  if (!WantsWorld()) {
    rw::d3d12::defaultRenderCB(atomic, header);
    return;
  }
  if (!BeginAtomic(atomic, flags, false))
    return;

  rw::d3d12::InstanceMesh *mesh = header->meshes;
  int coverage = 0;
  for (uint32 i = 0; i < header->numMeshes; i++, mesh++) {
    rw::Material *material = mesh->material;
    if (material == nil)
      continue;
    coverage |= BindMaterialConstants(material, flags);
    rw::d3d12::objDrawMesh(header, mesh);
  }
  rw::d3d12::objEndAtomic();
  CountMaterialCoverage(flags, coverage);
  ReportMaterialCoverage(false);
}

/*
 * The skinned version of the same draw. A skinned ped keeps the stock skin
 * pipeline on the Direct3D 9 backend - a second vertex layout and a palette of
 * vertex constants - but this backend has no palette program: the backend
 * deforms the mesh on the CPU into the frame's vertex ring and this draws those
 * vertices through Coral's own state, so the ped gets the same shading as the
 * street. Without a skin or a hierarchy the mesh is drawn as it stands, which
 * is the bind pose the backend can always reach.
 */
static void ShadedRenderSkinned(rw::Atomic *atomic,
                                rw::d3d12::InstanceDataHeader *header,
                                int flags) {
  if (!WantsWorld() || !rw::d3d12::skinBeginAtomic(atomic, header)) {
    rw::d3d12::skinRenderCB(atomic, header);
    return;
  }
  if (!BeginAtomic(atomic, flags, true))
    return;

  rw::d3d12::InstanceMesh *mesh = header->meshes;
  int coverage = 0;
  for (uint32 i = 0; i < header->numMeshes; i++, mesh++) {
    rw::Material *material = mesh->material;
    if (material == nil)
      continue;
    uint32 offset;
    if (!rw::d3d12::skinUploadMesh(mesh, &offset))
      continue;
    coverage |= BindMaterialConstants(material, flags);
    rw::d3d12::objDrawMeshAt(header, mesh, offset);
  }
  rw::d3d12::objEndAtomic();
  CountMaterialCoverage(flags, coverage);
  ReportMaterialCoverage(false);
}

static void vehicleRenderCB(rw::Atomic *atomic,
                            rw::d3d12::InstanceDataHeader *header) {
  if (!Enabled) {
    rw::d3d12::defaultRenderCB(atomic, header);
    return;
  }
  ShadedRender(atomic, header, CORAL_DRAW_VEHICLE);
}

static void worldRenderCB(rw::Atomic *atomic,
                          rw::d3d12::InstanceDataHeader *header) {
  ShadedRender(atomic, header, CORAL_DRAW_WORLD);
}

static void propRenderCB(rw::Atomic *atomic,
                         rw::d3d12::InstanceDataHeader *header) {
  ShadedRender(atomic, header, CORAL_DRAW_PROP);
}

static void pedRenderCB(rw::Atomic *atomic,
                        rw::d3d12::InstanceDataHeader *header) {
  ShadedRender(atomic, header, CORAL_DRAW_PED);
}

static void pedSkinRenderCB(rw::Atomic *atomic,
                            rw::d3d12::InstanceDataHeader *header) {
  ShadedRenderSkinned(atomic, header, CORAL_DRAW_PED);
}

static rw::d3d12::ObjPipeline *CreatePipe(
    void (*renderCB)(rw::Atomic *, rw::d3d12::InstanceDataHeader *)) {
  rw::d3d12::ObjPipeline *pipe = rw::d3d12::ObjPipeline::create();
  pipe->instanceCB = rw::d3d12::defaultInstanceCB;
  pipe->uninstanceCB = rw::d3d12::defaultUninstanceCB;
  pipe->renderCB = renderCB;
  return pipe;
}

void CreatePipes(void) {
  vehiclePipe = CreatePipe(vehicleRenderCB);
  worldPipe = CreatePipe(worldRenderCB);
  propPipe = CreatePipe(propRenderCB);
  pedPipe = CreatePipe(pedRenderCB);
  // A skinned ped rides Coral's shading too, on vertices the backend deforms on
  // the CPU: there is no palette program here, so the pose is applied where the
  // ring is filled rather than in a vertex shader. The instancing is the stock
  // one, so the vertex buffer, index buffer and mesh ranges are the same as the
  // rest of the world.
  pedSkinPipe = CreatePipe(pedSkinRenderCB);
  pedSkinPipe->pluginID = rw::ID_SKIN;
  pedSkinPipe->pluginData = 1;
}

void DestroyPipes(void) {
  rw::ObjPipeline **pipes[5] = {&vehiclePipe, &worldPipe, &propPipe, &pedPipe,
                                &pedSkinPipe};
  for (int i = 0; i < 5; i++) {
    if (*pipes[i] != nil) {
      ((rw::d3d12::ObjPipeline *)*pipes[i])->destroy();
      *pipes[i] = nil;
    }
  }
}

/*
 * The sky: the same model, the same hour, the same camera axes as the Direct3D
 * 9 and GL passes. Drawn into the frame's own target before the world; depth is
 * off, so whatever the world draws later wins.
 */
bool RenderSky(void) {
  // Keeps the coverage line ticking on a frame that drew no atomic at all: a
  // zero has to be printed to be seen, and a silent line reads as a healthy one.
  ReportMaterialCoverage(false);
  if (!Enabled)
    return false;

  rw::d3d12::SkyRecord sky;
  memset(&sky, 0, sizeof(sky));
  memcpy(sky.sunDir, Lighting.sunDir, sizeof(sky.sunDir));
  memcpy(sky.sunCore, Lighting.sunCore, sizeof(sky.sunCore));
  memcpy(sky.sunCorona, Lighting.sunCorona, sizeof(sky.sunCorona));
  memcpy(sky.skyTop, Lighting.skyTop, sizeof(sky.skyTop));
  memcpy(sky.skyHorizon, Lighting.skyHorizon, sizeof(sky.skyHorizon));
  memcpy(sky.fog, Lighting.fog, sizeof(sky.fog));
  memcpy(sky.camRight, Lighting.camRight, sizeof(sky.camRight));
  memcpy(sky.camUp, Lighting.camUp, sizeof(sky.camUp));
  memcpy(sky.camAt, Lighting.camAt, sizeof(sky.camAt));
  memcpy(sky.viewWindow, Lighting.viewWindow, sizeof(sky.viewWindow));
  memcpy(sky.skyParams, Lighting.skyParams, sizeof(sky.skyParams));
  sky.misc[0] = 1.0f;                 // LDR exposure: there is only this frame
  sky.misc[1] = Lighting.params[1];   // the frame goes to an HDR target
  rw::d3d12::skyDraw(&sky);
  return true;
}

} // namespace Coral

#endif // EXTENDED_PIPELINES
#endif // RW_D3D12
