// Vulkan half of Coral.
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

// Declared here the way the rest of the tree declares them (see luaconsole.cpp):
// they read the engine's own settings table, which is loaded by the time a
// frame is drawn.
extern bool ReadIniIfExists(const char *cat, const char *key, int8 *out);
extern bool ReadIniIfExists(const char *cat, const char *key, float *out);

namespace Coral {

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
/*
 * Coral's ambient occlusion on this backend: the shaded pass reads the window
 * depth of the frame before and darkens the ambient where the depth says
 * something is close in front. Two numbers come from the file, because the
 * module that owns them (renderer/CoralAO.cpp) is the Direct3D 9 prepass and
 * compiles its switches on this platform:
 *
 *   [Coral] AO        0 turns the term off in the shader as well as in the file
 *   [Coral] AOStrength  how much of the twelve-tap occlusion reaches the picture
 */
static bool aoEnabled;
static float aoStrength;

static void ReadAOSettings(void) {
  static bool read;
  if (read)
    return;
  read = true;
  int8 ao = 0;
  if (ReadIniIfExists("Coral", "AO", &ao))
    aoEnabled = ao != 0;
  if (ReadIniIfExists("Coral", "AOStrength", &aoStrength))
    aoStrength = Clamp(aoStrength, 0.0f, 1.0f);
  LOGI(LOGCAT_RENDERER,
       "coral ao: %s, strength %.2f, on the previous frame's depth\n",
       aoEnabled ? "on" : "off", aoStrength);
}

static void UploadFrameLighting(void) {
  rw::vulkan::ObjFrameLighting frame;
  memset(&frame, 0, sizeof(frame));
  ReadAOSettings();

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

  // The screen-space AO the shader takes from the previous frame's depth: the
  // strength multiplies the ambient band only, which is what keeps a ceiling
  // lit while the join it meets darkens.
  frame.occlusion[0] = aoEnabled ? aoStrength : 0.0f;

  CoralShadow::Constants *shadow =
      (CoralShadow::Constants *)CoralShadow::ShaderConstants();
  memcpy(frame.shadowRows, shadow->worldToShadow, sizeof(frame.shadowRows));
  memcpy(frame.shadowDirection, shadow->lightDirection,
         sizeof(frame.shadowDirection));
  // The strength. The shader's factor is lerp(1, ring, this value), so zero is
  // "no shadow anywhere": it used to be written as 0 unconditionally, from the
  // time this backend had no light pass, and it is the single reason no Vulkan
  // frame has ever had a shadow in it - the map was drawn, sampled, and then
  // multiplied by nothing.
  //
  // It is the map's own "this frame has one" flag rather than 1: CoralShadow
  // publishes 1 there only once the pass has actually drawn into the depth
  // image, and sampling an image that was never drawn is undefined.
  frame.shadowDirection[3] = shadow->texelSize[3] > 0.5f ? 1.0f : 0.0f;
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

  rw::vulkan::objSetFrameLighting(&frame);
}

/*
 * One material, in the layout the backend's shader declares as its b2: c40..c59
 * of the Direct3D 9 pipeline. Every value comes from the same getters that
 * backend uses, so a table entry means the same thing on both.
 */
static void SetMaterialConstants(rw::Material *material, int flags) {
  rw::vulkan::ObjMaterial m;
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

  rw::vulkan::objSetMaterial(&m);

  rw::Texture *albedo = CoralMaterials::Albedo(material);
  rw::Texture *owned = material->texture;
  if (albedo == nil)
    albedo = material->texture;
  // Which raster the draw actually binds: a table that names an albedo and a
  // binding that still gets the material's own raster is an override that is
  // loaded, counted and never used - which is what 0.46 levels looks like.
  {
    static const void *seen[64];
    static const void *seenBound[64];
    static int numSeen;
    const char *name = owned && owned->name ? owned->name : "(none)";
    int i;
    for (i = 0; i < numSeen; i++)
      if (seen[i] == (const void *)material)
        break;
    const void *bound = albedo ? (const void *)albedo->raster : nil;
    if (i == numSeen && numSeen < 64) {
      seen[numSeen] = (const void *)material;
      seenBound[numSeen] = bound;
      numSeen++;
      rw::vulkan::objLogAlbedoBinding(name, (void *)bound,
                                      owned ? owned->raster : nil);
    } else if (i < numSeen && seenBound[i] != bound) {
      // The binding changed on a reload: that is the line to watch after a table
      // edit, because a state that binds the same raster changed nothing.
      seenBound[i] = bound;
      rw::vulkan::objLogAlbedoBinding(name, (void *)bound,
                                      owned ? owned->raster : nil);
    }
  }
  rw::vulkan::objSetTexture(rw::vulkan::OBJTEX_ALBEDO,
                           albedo ? albedo->raster : nil);
  rw::Texture *dual = nil;
  if (HasLightmap(material)) {
    rw::MatFX *matfx = rw::MatFX::get(material);
    if (matfx != nil)
      dual = matfx->getDualTexture();
  }
  rw::vulkan::objSetTexture(rw::vulkan::OBJTEX_LIGHTMAP,
                           dual ? dual->raster : nil);
  rw::vulkan::objSetTexture(rw::vulkan::OBJTEX_GLOSS,
                           gloss ? gloss->raster : nil);
  rw::vulkan::objSetTexture(rw::vulkan::OBJTEX_NORMAL,
                           normal ? normal->raster : nil);
  rw::vulkan::objSetTexture(rw::vulkan::OBJTEX_PACKED,
                           maps.packed ? maps.packed->raster : nil);
  rw::vulkan::objSetTexture(rw::vulkan::OBJTEX_EMISSIVE,
                           maps.emissive ? maps.emissive->raster : nil);
}

/*
 * The shaded draw. The backend starts the atomic (pipeline state from the
 * blend and depth states the engine set, the frame record, the shadow map),
 * then each mesh brings its own material and textures.
 */
static bool BeginAtomic(rw::Atomic *atomic, int flags, bool skinned) {
  (void)skinned; // no palette pipe on this backend yet
  if (!WantsWorld() && flags == CORAL_DRAW_WORLD)
    return false;
  if (!Enabled || atomic == nil || atomic->geometry == nil)
    return false;

  UploadFrameLighting();
  if (!rw::vulkan::objBeginAtomic(atomic))
    return false;

  rw::vulkan::InstanceDataHeader *header =
      (rw::vulkan::InstanceDataHeader *)atomic->geometry->instData;
  if (header == nil || header->platform != rw::PLATFORM_VULKAN)
    return false;
  return true;
}

static void ShadedRender(rw::Atomic *atomic,
                         rw::vulkan::InstanceDataHeader *header, int flags) {
  if (!WantsWorld()) {
    rw::vulkan::defaultRenderCB(atomic, header);
    return;
  }
  if (!BeginAtomic(atomic, flags, false))
    return;

  // The sun map this frame's light pass wrote: the light camera's depth
  // attachment, sampled as a depth texture. Nil when no pass ran, and the
  // shader's strength is zero then.
  {
    rw::Texture *depth = CoralShadow::DepthTexture();
    rw::vulkan::objSetShadowMap(depth ? depth->raster : nil);
  }

  rw::vulkan::InstanceMesh *mesh = header->meshes;
  for (uint32 i = 0; i < header->numMeshes; i++, mesh++) {
    rw::Material *material = mesh->material;
    if (material == nil)
      continue;
    SetMaterialConstants(material, flags);
    rw::vulkan::objDrawMesh(header, mesh);
  }
  rw::vulkan::objEndAtomic();
}

static void vehicleRenderCB(rw::Atomic *atomic,
                            rw::vulkan::InstanceDataHeader *header) {
  if (!Enabled) {
    rw::vulkan::defaultRenderCB(atomic, header);
    return;
  }
  ShadedRender(atomic, header, CORAL_DRAW_VEHICLE);
}

static void worldRenderCB(rw::Atomic *atomic,
                          rw::vulkan::InstanceDataHeader *header) {
  ShadedRender(atomic, header, CORAL_DRAW_WORLD);
}

static void propRenderCB(rw::Atomic *atomic,
                         rw::vulkan::InstanceDataHeader *header) {
  ShadedRender(atomic, header, CORAL_DRAW_PROP);
}

static void pedRenderCB(rw::Atomic *atomic,
                        rw::vulkan::InstanceDataHeader *header) {
  ShadedRender(atomic, header, CORAL_DRAW_PED);
}

static rw::vulkan::ObjPipeline *CreatePipe(
    void (*renderCB)(rw::Atomic *, rw::vulkan::InstanceDataHeader *)) {
  rw::vulkan::ObjPipeline *pipe = rw::vulkan::ObjPipeline::create();
  pipe->instanceCB = rw::vulkan::defaultInstanceCB;
  pipe->uninstanceCB = rw::vulkan::defaultUninstanceCB;
  pipe->renderCB = renderCB;
  return pipe;
}

void CreatePipes(void) {
  // Coral is the only renderer this backend has: there is no stock pipeline to
  // fall back to, so the selector is not a choice here. The variable is still
  // what the frame hooks read, so it is set rather than assumed.
  Enabled = true;
  // No sky pass on this backend yet: the engine keeps its horizon and clouds.
  SkyPassAvailable = false;
  // The backend half: its shader, the three descriptor sets and the dummy
  // textures the shaded program binds when a material has no map.
  rw::vulkan::coralOpen();
  vehiclePipe = CreatePipe(vehicleRenderCB);
  worldPipe = CreatePipe(worldRenderCB);
  propPipe = CreatePipe(propRenderCB);
  pedPipe = CreatePipe(pedRenderCB);
  // A skinned ped keeps the stock skin pipeline: this backend has no palette
  // variant of the shaded pipe yet.
  pedSkinPipe = nil;
  // Everything the game does not attach to one of the four draws through the
  // same shaded program: Coral is the renderer now, and a second (stock)
  // program for props and effects would be a second picture. Its lighting
  // record is set per frame by PrepareFrame, so a draw that arrives without one
  // draws black rather than something that is not Coral.
  rw::engine->driver[rw::PLATFORM_VULKAN]->defaultPipeline =
      CreatePipe(worldRenderCB);
}

void DestroyPipes(void) {
  rw::ObjPipeline **pipes[5] = {&vehiclePipe, &worldPipe, &propPipe, &pedPipe,
                                &pedSkinPipe};
  for (int i = 0; i < 5; i++) {
    if (*pipes[i] != nil) {
      ((rw::vulkan::ObjPipeline *)*pipes[i])->destroy();
      *pipes[i] = nil;
    }
  }
  rw::vulkan::coralClose();
}

/*
 * The sky. Coral's own sky pass is ported after the object pass: until
 * coralSky.hlsl compiles for this backend, the engine's sky draws (the gradient,
 * the horizon pass and the cloud sprites), which is the same picture the
 * Direct3D 9 backend had before Coral owned the sky. Answering false is what
 * tells the caller to use it.
 */
bool RenderSky(void) { return false; }

// The Direct3D 9 half uses this to prove a pass drew into the target it named.
// There is no target of Coral's own on this backend yet, so there is nothing to
// read back.
void ProbeFrameSize(const char *where) { (void)where; }

} // namespace Coral

#endif // EXTENDED_PIPELINES
#endif // RW_VULKAN
