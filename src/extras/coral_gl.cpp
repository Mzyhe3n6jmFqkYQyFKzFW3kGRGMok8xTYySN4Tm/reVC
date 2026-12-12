#include "common.h"

#ifdef RW_OPENGL
#include "Clock.h"
#include "CoralMaterials.h"
#include "CoralShadow.h"
#include "FileMgr.h"
#include "Lights.h"
#include "Renderer.h"
#include "RwHelper.h"
#include "Timecycle.h"
#include "TxdStore.h"
#include "Weather.h"
#include "World.h"
#include "coral.h"
#include "pipes.h"
#include "main.h"

#ifdef EXTENDED_PIPELINES

#ifndef LIBRW
#error "Need librw for EXTENDED_PIPELINES"
#endif

namespace Coral {

rw::ObjPipeline *vehiclePipe;
rw::ObjPipeline *worldPipe;
rw::ObjPipeline *propPipe;
rw::ObjPipeline *pedPipe;
// GL3 peds are skinned by librw's own skin program, which Coral has no variant
// of yet; the pointer stays nil and a skinned ped keeps the stock pipeline.
rw::ObjPipeline *pedSkinPipe;

// librw keeps a fixed-size registry of the uniforms it uploads itself
// (MAX_UNIFORMS in rwgl3shader.h, and it is nearly full), so the shaded
// pipeline asks the program for its own locations instead of adding to it.
struct ShadedLocations {
  GLint eye;
  GLint material;
  GLint flags;
  GLint misc;
  GLint normal;
  GLint normalSize;
  GLint emissiveParams;
  GLint emissiveColour;
  GLint sunDir;
  GLint sunColor;
  GLint skyTop;
  GLint skyHorizon;
  GLint ground;
  GLint ambient;
  GLint lights;
  GLint lightParams;
  GLint shadowMap;
  GLint shadowRow[3];
  GLint shadowDirection;
  GLint shadowTexel;
  GLint shadowDepthRange;
  GLint shadowBias;
  GLint nearMap;
  GLint nearRow[3];
  GLint nearTexel;
  GLint nearDepthRange;
  GLint nearBias;
  GLint materialMaps;
  GLint materialMisc;
};
static ShadedLocations shaded;

static rw::gl3::InstanceDataHeader *currentHeader;

// The one shaded shader, used by both the vehicle and the world pipe: the
// material constants tell it which it is.
static rw::gl3::Shader *pbrShader;

// The sky pass: its own program, an empty vertex array for the full-screen
// triangle (the shader builds the corners from gl_VertexID) and the locations
// of its uniforms.
static rw::gl3::Shader *skyShader;
static GLuint skyVao;
struct SkyLocations {
  GLint sunDir;
  GLint sunCore;
  GLint skyTop;
  GLint skyHorizon;
  GLint fog;
  GLint camRight;
  GLint camUp;
  GLint camAt;
  GLint viewWindow;
  GLint skyParams;
  GLint misc;
  GLint sunCorona;
} skyLocs;

// Prelit geometry has no normals at all; the shading needs to know, because a
// surface with no normal keeps its bake instead of being lit by a made-up one.
static bool AtomicHasNormals(rw::Atomic *atomic) {
  return atomic != nil && atomic->geometry != nil &&
         (atomic->geometry->flags & rw::Geometry::NORMALS) != 0;
}

/*
 * The frame state every Coral draw shares. Uploaded once per atomic: the shader
 * lights per pixel, so there is no per-vertex lighting to set up, only the
 * world matrix, the eye and the sun and sky the shading reads.
 */
static void uploadFrame(void) {
  rw::V3d eyePos = rw::engine->currentCamera->getFrame()->getLTM()->pos;
  glUniform3fv(shaded.eye, 1, (float *)&eyePos);
  glUniform4fv(shaded.sunDir, 1, Lighting.sunDir);
  glUniform4fv(shaded.sunColor, 1, Lighting.sunColor);
  glUniform4fv(shaded.skyTop, 1, Lighting.skyTop);
  glUniform4fv(shaded.skyHorizon, 1, Lighting.skyHorizon);
  glUniform4fv(shaded.ground, 1, Lighting.ground);
  glUniform4fv(shaded.ambient, 1, Lighting.ambient);
  // The frame's lights: the whole of the brightness that is not sun or sky.
  if (Lighting.lightCount > 0)
    glUniform4fv(shaded.lights, Lighting.lightCount*4, &Lighting.lights[0][0]);
  float lightParams[2] = {(float)Lighting.lightCount, 1.0f};
  glUniform2fv(shaded.lightParams, 1, lightParams);

  // The sun shadow map, as CoralShadow published it for this frame (bound once
  // per frame in PrepareFrame). A map that did not run leaves texelSize.w at 0,
  // which its own shader code reads as "lit".
  CoralShadow::Constants *sc =
      (CoralShadow::Constants *)CoralShadow::ShaderConstants();
  glUniform4fv(shaded.shadowRow[0], 3, sc->worldToShadow);
  // A cast shadow blocks the sun; the timecyc's blob-shadow alpha is not applied
  // to it, so the factor can reach 0 where the map says the sun is blocked.
  {
    float shadowDir[4] = {sc->lightDirection[0], sc->lightDirection[1],
                          sc->lightDirection[2], 1.0f};
    glUniform4fv(shaded.shadowDirection, 1, shadowDir);
  }
  glUniform4fv(shaded.shadowTexel, 1, sc->texelSize);
  glUniform4fv(shaded.shadowDepthRange, 1, sc->depthRange);
  glUniform4fv(shaded.shadowBias, 1, sc->bias);
  // The near map's records: its own rows, texel size, depth range and bias. The
  // direction and the sun's colour above are shared, because it is one sun.
  glUniform4fv(shaded.nearRow[0], 3, sc->nearWorldToShadow);
  glUniform4fv(shaded.nearTexel, 1, sc->nearTexelSize);
  glUniform4fv(shaded.nearDepthRange, 1, sc->nearDepthRange);
  glUniform4fv(shaded.nearBias, 1, sc->nearBias);

  float misc[4];
  misc[0] = 1.0f;                 // LDR exposure: the HDR resolve owns it
  misc[1] = Lighting.params[1];   // the frame is going to an HDR target
  misc[2] = Lighting.params[0]; // how much of the bake is still daylight
  misc[3] = (float)DebugView;
  glUniform4fv(shaded.misc, 1, misc);
}

/*
 * One material's metalness and roughness. The game's materials carry ambient,
 * diffuse and specular and nothing that means metal or rough: a material that
 * asks for no specular is fully rough and not a metal, one that asks for a lot
 * approaches the class defaults, and coral/materials.dat can name a texture and
 * settle it by hand.
 */
static void materialSurface(rw::Material *material, int flags, float *metal,
                            float *rough) {
  float classMetal =
      (flags & CORAL_DRAW_VEHICLE) ? VehicleMetalness : WorldMetalness;
  float classRough =
      (flags & CORAL_DRAW_VEHICLE) ? VehicleRoughness : WorldRoughness;
  float s = material->surfaceProps.specular;
  // A material table's own specular replaces the game data's before the guess.
  GetMaterialSpecular(material, &s);
  s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
  *metal = classMetal * s;
  *rough = 1.0f - s * (1.0f - classRough);

  float overMetal, overRough;
  if (GetMaterialSurface(material, &overMetal, &overRough)) {
    *metal = overMetal;
    *rough = overRough;
  }
  if (*rough < 0.03f)
    *rough = 0.03f;
}

void SetMaterialConstants(rw::Material *material, int flags) {
  using namespace rw::gl3;

  setMaterial(material->color, material->surfaceProps);

  float metal, rough;
  materialSurface(material, flags, &metal, &rough);

  float mat[4];
  mat[0] = metal;
  mat[1] = rough;
  mat[2] = LightmapEnable ? LightmapMult : 0.0f;
  mat[3] = GlossEnable ? GlossMult : 0.0f;
  glUniform4fv(shaded.material, 1, mat);

  rw::Texture *gloss = GlossEnable ? GetGlossTex(material) : nil;
  float flags4[4];
  flags4[0] = (flags & CORAL_DRAW_VEHICLE) ? 1.0f : 0.0f;
  flags4[1] = gloss != nil ? 1.0f : 0.0f;
  flags4[2] = material->surfaceProps.ambient;
  flags4[3] = LightmapEnable && HasLightmap(material) ? 1.0f : 0.0f;
  glUniform4fv(shaded.flags, 1, flags4);

  // The material table's normal map: whether there is one, how strong, how it
  // tiles, and how many pixels it has. All of it is uploaded for every
  // material: the shader skips the frame when x is 0, so a material without a
  // map costs one comparison.
  float normalParams[4] = {0.0f, 0.0f, 1.0f, 1.0f};
  float uvScale[2] = {1.0f, 1.0f};
  bool worldProjection = false;
  rw::Texture *normal =
      GetNormalTex(material, &normalParams[1], uvScale, &worldProjection);

  // The standard set: one packed RGBA texture for occlusion, roughness,
  // metalness and height, and the emissive map on its own unit. Both are
  // sampled with the normal map's uv, so a material with a set and no normal
  // map takes the tiling and the projection from here.
  MaterialMapSet maps;
  GetMaterialMaps(material, &maps);
  normalParams[2] = uvScale[0];
  normalParams[3] = uvScale[1];
  if (normal != nil) {
    normalParams[0] = 1.0f;
  } else {
    normalParams[1] = 0.0f;
    if (maps.packed != nil) {
      normalParams[2] = maps.uvScale[0];
      normalParams[3] = maps.uvScale[1];
      worldProjection = maps.worldProjection;
    } else
      normalParams[2] = normalParams[3] = 1.0f;
  }
  glUniform4fv(shaded.normal, 1, normalParams);
  // The map that decides whether a fragment's footprint is small enough to be
  // filtered: the normal map when there is one, the packed set otherwise.
  rw::Texture *gated = normal != nil ? normal : maps.packed;
  float normalSize[4] = {
      gated != nil && gated->raster != nil ? (float)gated->raster->width : 1.0f,
      gated != nil && gated->raster != nil ? (float)gated->raster->height : 1.0f,
      worldProjection ? 1.0f : 0.0f,
      0.0f};
  glUniform4fv(shaded.normalSize, 1, normalSize);

  // Which channels of the packed texture this material filled; the rest keep
  // the scalars in u_coralMat.
  float mapFlags[4];
  mapFlags[0] = maps.packed != nil ? 1.0f : 0.0f;
  mapFlags[1] = maps.ao ? 1.0f : 0.0f;
  mapFlags[2] = maps.roughness ? 1.0f : 0.0f;
  mapFlags[3] = maps.metalness ? 1.0f : 0.0f;
  glUniform4fv(shaded.materialMaps, 1, mapFlags);
  float mapMisc[4] = {maps.emissive != nil ? 1.0f : 0.0f, maps.aoStrength, 0.0f,
                      0.0f};
  glUniform4fv(shaded.materialMisc, 1, mapMisc);

  // The emission contract, the same two records as the D3D9 side (c52/c53).
  float emissionParams[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float emissionColour[3] = {1.0f, 1.0f, 1.0f};
  float emissionStrength = 0.0f;
  if (GetMaterialEmission(material, emissionColour, &emissionStrength)) {
    emissionParams[0] = 1.0f;
    emissionParams[1] = emissionStrength;
  }
  glUniform4fv(shaded.emissiveParams, 1, emissionParams);
  float emissionRGBA[4] = {emissionColour[0], emissionColour[1],
                           emissionColour[2], 1.0f};
  glUniform4fv(shaded.emissiveColour, 1, emissionRGBA);

  setTexture(2, gloss);
  setTexture(4, normal);
  /*
   * One unit for the four scalar maps, one for the emissive map. Units here are
   * not D3D9's: 3 is the sun shadow, 4 the normal map, 5 the near shadow
   * cascade, so the two this set adds are 6 and 7.
   */
  setTexture(6, maps.packed);
  setTexture(7, maps.emissive);

  /*
   * Creating a texture binds it to whatever unit is active, and the unit active
   * here is the shadow map's (3): a PNG decoded on this material's first draw
   * would take the sun shadow away for one draw. The load count is the cheapest
   * way to know it happened, and rebinding is two calls.
   */
  static int loaded;
  if (CoralMaterials::LoadAttempts() != loaded) {
    loaded = CoralMaterials::LoadAttempts();
    setTexture(3, CoralShadow::DepthTexture());
    setTexture(5, CoralShadow::NearDepthTexture());
  }
}

bool BeginAtomic(rw::Atomic *atomic, int flags, bool skinned) {
  (void)skinned; // GL3 has no Coral skin variant yet
  using namespace rw;
  using namespace rw::gl3;

  if (!WantsWorld() && flags == CORAL_DRAW_WORLD)
    return false;
  if (!Enabled || atomic == nil || atomic->geometry == nil || pbrShader == nil)
    return false;

  rw::gl3::InstanceDataHeader *header =
      (rw::gl3::InstanceDataHeader *)atomic->geometry->instData;
  if (header == nil)
    return false;

  pbrShader->use();
  setWorldMatrix(atomic->getFrame()->getLTM());
  // The colour term the fragment stage multiplies in is the engine's, so the
  // ambient it uses must be this frame's light state: the stock building path
  // sets it here, and Coral would otherwise read the last pass's.
  if (flags == CORAL_DRAW_WORLD)
    lightingCB(atomic);
  setupVertexInput(header);
  currentHeader = header;
  uploadFrame();
  setTexture(3, CoralShadow::DepthTexture());
  setTexture(5, CoralShadow::NearDepthTexture());
  return true;
}

void EndAtomic(void) {
  using namespace rw::gl3;
  teardownVertexInput(currentHeader);
  currentHeader = nil;
  setTexture(3, nil);
  setTexture(4, nil);
  setTexture(6, nil);
  setTexture(7, nil);
  setTexture(5, nil);
  setTexture(2, nil);
}

static void afterFrameInit(void) {}

static void vehicleRenderCB(rw::Atomic *atomic,
                            rw::gl3::InstanceDataHeader *header) {
  using namespace rw;
  using namespace rw::gl3;

  if (!Enabled ||
      CustomPipes::VehiclePipeSwitch != CustomPipes::VEHICLEPIPE_CORAL) {
    matFXGlobals.pipelines[rw::platform]->render(atomic);
    return;
  }

  if (!BeginAtomic(atomic, CORAL_DRAW_VEHICLE))
    return;

  InstanceData *inst = header->inst;
  rw::int32 n = header->numMeshes;

  while (n--) {
    Material *m = inst->material;

    SetMaterialConstants(m, CORAL_DRAW_VEHICLE);

    rw::Texture *albedo = CoralMaterials::Albedo(m);
    setTexture(0, albedo ? albedo : m->texture);

    rw::SetRenderState(VERTEXALPHA,
                       inst->vertexAlpha || m->color.alpha != 0xFF);

    drawInst(header, inst);
    inst++;
  }

  EndAtomic();
}

/*
 * The world, a prop and a ped are the same draw with different bookkeeping, so
 * one function shades them and the flag says which class the coverage line
 * counts it as.
 */
static void shadedRenderCB(rw::Atomic *atomic,
                           rw::gl3::InstanceDataHeader *header, int flags) {
  using namespace rw;
  using namespace rw::gl3;

  if (!WantsWorld()) {
    gl3::defaultRenderCB(atomic, header);
    return;
  }

  if (!BeginAtomic(atomic, flags))
    return;

  InstanceData *inst = header->inst;
  rw::int32 n = header->numMeshes;

  while (n--) {
    Material *m = inst->material;

    SetMaterialConstants(m, flags);

    rw::MatFX *matfx = HasLightmap(m) ? rw::MatFX::get(m) : nil;
    if (matfx)
      setTexture(1, matfx->getDualTexture());
    else
      setTexture(1, nil);
    rw::Texture *albedo = CoralMaterials::Albedo(m);
    setTexture(0, albedo ? albedo : m->texture);

    // No VERTEXALPHA here: the world passes drive blending themselves, and much
    // of Vice City prelit geometry carries alpha 0, so turning vertex alpha on
    // for an opaque world batch blends it away into the background.
    drawInst(header, inst);
    inst++;
  }

  setTexture(1, nil);
  EndAtomic();
}

static void worldRenderCB(rw::Atomic *atomic,
                          rw::gl3::InstanceDataHeader *header) {
  shadedRenderCB(atomic, header, Coral::CORAL_DRAW_WORLD);
}

static void propRenderCB(rw::Atomic *atomic,
                         rw::gl3::InstanceDataHeader *header) {
  shadedRenderCB(atomic, header, Coral::CORAL_DRAW_PROP);
}

// A rigid ped is a plain object with its own normals, so it takes the same
// shading. A skinned ped never reaches here: it keeps librw's skin pipeline.
static void pedRenderCB(rw::Atomic *atomic,
                        rw::gl3::InstanceDataHeader *header) {
  shadedRenderCB(atomic, header, Coral::CORAL_DRAW_PED);
}

/*
 * The sky, drawn once per frame over the cleared camera. Depth and blend are
 * off; one triangle covers the screen and the fragment stage paints it from the
 * hour's values and the camera's own axes.
 */
void ProbeFrameSize(const char *where) { (void)where; }

bool RenderSky(void) {
  if (!Enabled || skyShader == nil)
    return false;

  glDisable(GL_DEPTH_TEST);
  glDepthMask(GL_FALSE);
  glDisable(GL_CULL_FACE);
  glDisable(GL_BLEND);
  glDisable(GL_STENCIL_TEST);

  skyShader->use();
  glUniform4fv(skyLocs.sunDir, 1, Lighting.sunDir);
  glUniform4fv(skyLocs.sunCore, 1, Lighting.sunCore);
  glUniform4fv(skyLocs.skyTop, 1, Lighting.skyTop);
  glUniform4fv(skyLocs.skyHorizon, 1, Lighting.skyHorizon);
  glUniform4fv(skyLocs.fog, 1, Lighting.fog);
  glUniform4fv(skyLocs.camRight, 1, Lighting.camRight);
  glUniform4fv(skyLocs.camUp, 1, Lighting.camUp);
  glUniform4fv(skyLocs.camAt, 1, Lighting.camAt);
  glUniform4fv(skyLocs.viewWindow, 1, Lighting.viewWindow);
  glUniform4fv(skyLocs.skyParams, 1, Lighting.skyParams);
  float misc[4] = {1.0f, Lighting.skyParams[3], 0.0f, 0.0f};
  glUniform4fv(skyLocs.misc, 1, misc);
  glUniform4fv(skyLocs.sunCorona, 1, Lighting.sunCorona);

  glBindVertexArray(skyVao);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glBindVertexArray(0);

  glEnable(GL_DEPTH_TEST);
  glDepthMask(GL_TRUE);
  glEnable(GL_CULL_FACE);

  NumDrawn[CORAL_CLASS_SKY]++;
  NumShaded[CORAL_CLASS_SKY]++;
  return true;
}

static void setupSkyShader(void) {
  using namespace rw::gl3;

#include "shaders/obj/coralSky_vert.inc"
#include "shaders/obj/coralSky_frag.inc"
  const char *vs[] = {shaderDecl, coralSky_vert_src, nil};
  const char *fs[] = {shaderDecl, coralSky_frag_src, nil};
  skyShader = Shader::create(vs, fs);
  if (skyShader == nil) {
    printf("Error: Coral's sky shader did not build, the sky stays the engine's\n");
    return;
  }
  skyLocs.sunDir = skyShader->location("u_sunDir");
  skyLocs.sunCore = skyShader->location("u_sunCore");
  skyLocs.skyTop = skyShader->location("u_skyTop");
  skyLocs.skyHorizon = skyShader->location("u_skyHorizon");
  skyLocs.fog = skyShader->location("u_fogColour");
  skyLocs.camRight = skyShader->location("u_camRight");
  skyLocs.camUp = skyShader->location("u_camUp");
  skyLocs.camAt = skyShader->location("u_camAt");
  skyLocs.viewWindow = skyShader->location("u_viewWindow");
  skyLocs.skyParams = skyShader->location("u_skyParams");
  skyLocs.misc = skyShader->location("u_skyMisc");
  skyLocs.sunCorona = skyShader->location("u_sunCorona");

  glGenVertexArrays(1, &skyVao);
}

static void setupShader(void) {
  using namespace rw::gl3;

#include "shaders/obj/coralPbr_vert.inc"
#include "shaders/obj/coralPbr_frag.inc"
  const char *vs[] = {shaderDecl, header_vert_src, coralPbr_vert_src, nil};
  const char *fs[] = {shaderDecl, header_frag_src, coralPbr_frag_src, nil};
  pbrShader = Shader::create(vs, fs);

  if (pbrShader == nil) {
    // Without the shaded shader there is no Coral to draw with; the frame keeps
    // running on the stock pipelines instead of half-initialised.
    printf("Error: Coral's shaded shader did not build, Coral stays off\n");
    Enabled = false;
    return;
  }

  shaded.eye = pbrShader->location("u_eye");
  shaded.material = pbrShader->location("u_coralMat");
  shaded.flags = pbrShader->location("u_coralFlags");
  shaded.misc = pbrShader->location("u_coralMisc");
  shaded.normal = pbrShader->location("u_coralNormal");
  shaded.normalSize = pbrShader->location("u_coralNormalSize");
  shaded.emissiveParams = pbrShader->location("u_emissiveParams");
  shaded.emissiveColour = pbrShader->location("u_emissiveColor");
  shaded.materialMaps = pbrShader->location("u_coralMaps");
  shaded.materialMisc = pbrShader->location("u_coralMapsMisc");
  shaded.sunDir = pbrShader->location("u_sunDir");
  shaded.sunColor = pbrShader->location("u_sunColor");
  shaded.skyTop = pbrShader->location("u_skyTop");
  shaded.skyHorizon = pbrShader->location("u_skyHorizon");
  shaded.ground = pbrShader->location("u_ground");
  shaded.ambient = pbrShader->location("u_ambient");
  shaded.lights = pbrShader->location("u_lights");
  shaded.lightParams = pbrShader->location("u_lightParams");
  shaded.shadowRow[0] =
      pbrShader->location("coralShadowRow0");
  shaded.shadowRow[1] =
      pbrShader->location("coralShadowRow1");
  shaded.shadowRow[2] =
      pbrShader->location("coralShadowRow2");
  shaded.shadowDirection =
      pbrShader->location("coralShadowDirection");
  shaded.shadowTexel =
      pbrShader->location("coralShadowTexel");
  shaded.shadowDepthRange =
      pbrShader->location("coralShadowDepthRange");
  shaded.shadowBias =
      pbrShader->location("coralShadowBias");
  // The shadow map is sampled from the stage CoralShadow's texture is bound to
  // in BeginAtomic, not from a slot librw names.
  shaded.shadowMap = pbrShader->location("coralShadowMap");
  glUniform1i(shaded.shadowMap, 3);
  // The near map sits on unit 5, the next free one after the normal map's 4.
  shaded.nearMap = pbrShader->location("coralNearMap");
  glUniform1i(shaded.nearMap, 5);
  shaded.nearRow[0] = pbrShader->location("coralNearRow0");
  shaded.nearRow[1] = pbrShader->location("coralNearRow1");
  shaded.nearRow[2] = pbrShader->location("coralNearRow2");
  shaded.nearTexel = pbrShader->location("coralNearTexel");
  shaded.nearDepthRange = pbrShader->location("coralNearDepthRange");
  shaded.nearBias = pbrShader->location("coralNearBias");
  // The normal map likewise: librw names tex0..tex3 as units 0..3, so a fifth
  // sampler is named here and put on unit 4.
  GLint normalMap = pbrShader->location("tex4");
  glUniform1i(normalMap, 4);

  /*
   * Say once what the near map resolved to. A name GL did not find leaves -1, and
   * glUniform on -1 is silently ignored: the shader would then read zeros for the
   * near rows and the near factor would be a constant, which on screen is
   * indistinguishable from a map that is not there. The six uniforms plus the
   * sampler are the whole of the near path, so one line at startup answers
   * "did the near sample ever have its numbers".
   */
  LOGD(LOGCAT_RENDERER,
       "coral gl: near uniforms rows %d %d %d texel %d depth %d bias %d map "
       "%d | far rows %d %d %d texel %d depth %d bias %d map %d | normal %d\n",
       shaded.nearRow[0], shaded.nearRow[1], shaded.nearRow[2],
       shaded.nearTexel, shaded.nearDepthRange, shaded.nearBias, shaded.nearMap,
       shaded.shadowRow[0], shaded.shadowRow[1], shaded.shadowRow[2],
       shaded.shadowTexel, shaded.shadowDepthRange, shaded.shadowBias,
       shaded.shadowMap, normalMap);
}

void CreatePipes(void) {
  using namespace rw;

  setupShader();
  setupSkyShader();

  rw::gl3::ObjPipeline *pipe = rw::gl3::ObjPipeline::create();
  pipe->instanceCB = rw::gl3::defaultInstanceCB;
  pipe->uninstanceCB = nil;
  pipe->renderCB = vehicleRenderCB;
  vehiclePipe = pipe;

  pipe = rw::gl3::ObjPipeline::create();
  pipe->instanceCB = rw::gl3::defaultInstanceCB;
  pipe->uninstanceCB = nil;
  pipe->renderCB = worldRenderCB;
  worldPipe = pipe;

  pipe = rw::gl3::ObjPipeline::create();
  pipe->instanceCB = rw::gl3::defaultInstanceCB;
  pipe->uninstanceCB = nil;
  pipe->renderCB = propRenderCB;
  propPipe = pipe;

  pipe = rw::gl3::ObjPipeline::create();
  pipe->instanceCB = rw::gl3::defaultInstanceCB;
  pipe->uninstanceCB = nil;
  pipe->renderCB = pedRenderCB;
  pedPipe = pipe;
}

void DestroyPipes(void) {
  if (skyShader) {
    skyShader->destroy();
    skyShader = nil;
  }
  if (skyVao) {
    glDeleteVertexArrays(1, &skyVao);
    skyVao = 0;
  }
  if (pbrShader) {
    pbrShader->destroy();
    pbrShader = nil;
  }

  if (vehiclePipe) {
    ((rw::gl3::ObjPipeline *)vehiclePipe)->destroy();
    vehiclePipe = nil;
  }
  if (worldPipe) {
    ((rw::gl3::ObjPipeline *)worldPipe)->destroy();
    worldPipe = nil;
  }
  if (propPipe) {
    ((rw::gl3::ObjPipeline *)propPipe)->destroy();
    propPipe = nil;
  }
  if (pedPipe) {
    ((rw::gl3::ObjPipeline *)pedPipe)->destroy();
    pedPipe = nil;
  }
}

void RegisterGL(void) {}

} // namespace Coral

#endif
#endif
