#define WITHD3D
#include "common.h"

#ifdef RW_D3D9
#include "Clock.h"
#include "CoralAO.h"
#include "CoralMaterials.h"
#include "CoralShadow.h"
#include "FileMgr.h"
#include "Lights.h"
#include "Renderer.h"
#include "RwHelper.h"
#include "Timer.h"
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

extern RwTexture *gpWhiteTexture; // from vehicle model info

namespace Coral {

rw::ObjPipeline *vehiclePipe;
rw::ObjPipeline *worldPipe;
rw::ObjPipeline *propPipe;
rw::ObjPipeline *pedPipe;
rw::ObjPipeline *pedSkinPipe;

enum {
  // The shaded pipe's pixel shader constants, in the order coralPbr_PS.hlsl
  // declares them. The vertex side is librw's (matrices) and CoralShadow's own
  // include keeps c24..c30 and sampler s7.
  PSLOC_coralMat = 40,
  PSLOC_coralFlags,   // 41
  PSLOC_coralMisc,    // 42
  PSLOC_sunDir,       // 43
  PSLOC_sunColor,     // 44
  PSLOC_skyTop,       // 45
  PSLOC_skyHorizon,   // 46
  PSLOC_ground,       // 47
  PSLOC_matColour,    // 48
  PSLOC_eye,          // 49
  PSLOC_ambient,      // 50: the sky's ambient, nearly nothing indoors

  // The material tables' per-texture values. c51 is the normal map: x says the
  // material has one, y how far it bends the shading. c52 and c53 are the
  // emission contract shared with the shading side: c52 (emissive, strength),
  // c53 the linear colour. A material with no table uploads zeros and the
  // shader's term is simply not taken.
  PSLOC_coralNormal,     // 51
  PSLOC_emissiveParams,  // 52: emissive on, strength, unused, unused
  PSLOC_emissiveColour,  // 53: linear rgb, w = 1
  PSLOC_coralNormalSize, // 54: the normal map's width, height
  // The environment light: c55 the constant band, c56 the one that follows the
  // normal's height, so the shader evaluates ambient(n) = c55 + c56*n.y, and c57
  // x is how much of CoralAO's sky visibility reaches it.
  PSLOC_ambientC0,    // 55
  PSLOC_ambientC1,    // 56
  PSLOC_occlusion,    // 57
  // The standard set, from the material tables: c58 says which channels of the
  // one packed RGBA texture (s5: R ao, G roughness, B metalness, A height) this
  // material actually filled, c59 carries the emissive map's flag (s6) and the
  // occlusion dial.
  PSLOC_materialMaps,  // 58: has packed, has ao, has roughness, has metalness
  PSLOC_materialMisc,  // 59: has emissive map, ao strength, unused, unused
  // The frame's lights: sixteen of them, four registers each (position and
  // 1/range^2, colour and intensity, direction and cos(outer), type and the
  // cone's slope), then the count and the gain.
  PSLOC_lights = 60,  // 60..123
  PSLOC_lightParams = 124,
};

static void *pbr_VS;
static void *pbrWorld_VS;
static void *pbrWorldTEX1_VS;
static void *pbrNoCol_VS;
static void *pbrNoColTEX1_VS;
static void *pbrSkin_VS;
static void *pbr_PS;

// The sky pass: its own pair of shaders, a full-screen triangle in clip space
// and the declaration it is read with. Coral draws the sky itself, so none of
// the engine's sky calls reach the backbuffer when Coral owns the frame.
static void *sky_VS;
static void *sky_PS;
static void *skyDecl;
static void *skyVB;

// A skinned atomic (a ped) carries the skin plugin on its geometry and takes the
// palette vertex shader; a rigid one takes the ordinary object path.
static bool IsSkinned(rw::Atomic *atomic) {
  return atomic != nil && atomic->geometry != nil &&
         RpSkinGeometryGetSkin(atomic->geometry) != nil;
}

static bool HasNormals(rw::Atomic *atomic) {
  return atomic != nil && atomic->geometry != nil &&
         (atomic->geometry->flags & rw::Geometry::NORMALS) != 0;
}

// Everything Coral draws has a position and at least one texture coordinate
// set; a vertex colour and a second set are what the variants exist for.
static bool CanShade(rw::Atomic *atomic) {
  return atomic != nil && atomic->geometry != nil;
}

static void uploadFrame() {
  using namespace rw;
  using namespace rw::d3d;

  V3d eyePos = rw::engine->currentCamera->getFrame()->getLTM()->pos;
  d3ddevice->SetPixelShaderConstantF(PSLOC_eye, (float *)&eyePos, 1);

  d3ddevice->SetPixelShaderConstantF(PSLOC_sunDir, Lighting.sunDir, 1);
  d3ddevice->SetPixelShaderConstantF(PSLOC_sunColor, Lighting.sunColor, 1);
  d3ddevice->SetPixelShaderConstantF(PSLOC_skyTop, Lighting.skyTop, 1);
  d3ddevice->SetPixelShaderConstantF(PSLOC_skyHorizon, Lighting.skyHorizon, 1);
  d3ddevice->SetPixelShaderConstantF(PSLOC_ground, Lighting.ground, 1);
  d3ddevice->SetPixelShaderConstantF(PSLOC_ambient, Lighting.ambient, 1);
  d3ddevice->SetPixelShaderConstantF(PSLOC_ambientC0, Lighting.ambientC0, 1);
  d3ddevice->SetPixelShaderConstantF(PSLOC_ambientC1, Lighting.ambientC1, 1);
  {
    // How much of the sky occlusion buffer this frame's lighting uses. Zero when
    // AO is off or this frame has no buffer, and the shader then leaves the
    // ambient exactly as the bands say.
    float occlusion[4] = {CoralAO::OcclusionStrength(), 0.0f, 0.0f, 0.0f};
    d3ddevice->SetPixelShaderConstantF(PSLOC_occlusion, occlusion, 1);
  }

  // The frame's lights. They are the whole of the brightness that is not the
  // sun or the sky: authored records and the map's 2dfx lights.
  int lightRegs = Lighting.lightCount * 4;
  if (lightRegs > 0)
    d3ddevice->SetPixelShaderConstantF(PSLOC_lights, &Lighting.lights[0][0],
                                       lightRegs);
  float lightParams[4];
  lightParams[0] = (float)Lighting.lightCount;
  lightParams[1] = 1.0f; // gain: a light is a light, no global fudge
  lightParams[2] = 0.0f;
  lightParams[3] = 0.0f;
  d3ddevice->SetPixelShaderConstantF(PSLOC_lightParams, lightParams, 1);

  // The sun shadow map, as CoralShadow published it for this frame: its include
  // reads the rows from c24, and the map from s7.
  CoralShadow::Constants *sc =
      (CoralShadow::Constants *)CoralShadow::ShaderConstants();
  d3ddevice->SetPixelShaderConstantF(24, sc->worldToShadow, 3);
  // A cast shadow blocks the sun; it is not a faded blob. The timecyc's shadow
  // alpha - the strength the engine gives its own fake shadows - is not applied
  // to it, or the factor could never fall below 1-strength and a shadow would
  // read as a smudge. The factor goes to 0 where the map says the sun is blocked.
  {
    float shadowDir[4] = {sc->lightDirection[0], sc->lightDirection[1],
                          sc->lightDirection[2], 1.0f};
    d3ddevice->SetPixelShaderConstantF(27, shadowDir, 1);
  }
  d3ddevice->SetPixelShaderConstantF(28, sc->texelSize, 1);
  d3ddevice->SetPixelShaderConstantF(29, sc->depthRange, 1);
  d3ddevice->SetPixelShaderConstantF(30, sc->bias, 1);

  // The near map's copies: its rows, its texel size, its depth range and its
  // bias. The direction and the sun's colour above are shared, because it is the
  // same sun.
  d3ddevice->SetPixelShaderConstantF(31, sc->nearWorldToShadow, 3);
  d3ddevice->SetPixelShaderConstantF(34, sc->nearTexelSize, 1);
  d3ddevice->SetPixelShaderConstantF(35, sc->nearDepthRange, 1);
  d3ddevice->SetPixelShaderConstantF(36, sc->nearBias, 1);
}

/*
 * One material's metalness and roughness, the same rule the GL side uses: a
 * material that asks for no specular is fully rough and not a metal, one that
 * asks for a lot approaches the class defaults, and coral/materials.dat can
 * name a texture and settle it by hand.
 */
static void materialSurface(rw::Material *material, int flags, float *metal,
                            float *rough) {
  float classMetal =
      (flags & CORAL_DRAW_VEHICLE) ? VehicleMetalness : WorldMetalness;
  float classRough =
      (flags & CORAL_DRAW_VEHICLE) ? VehicleRoughness : WorldRoughness;
  float s = material->surfaceProps.specular;
  // A material table's own specular replaces the game data's before the guess,
  // which is how a texture that the data calls shiny stays rough.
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
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;

  // matCol and surfProps at c12/c13 are what the vertex shader builds the lit
  // colour from, so they have to be this material's and not the last draw's.
  setMaterial(material->color, material->surfaceProps);

  float metal, rough;
  materialSurface(material, flags, &metal, &rough);

  float mat[4];
  mat[0] = metal;
  mat[1] = rough;
  mat[2] = LightmapEnable ? LightmapMult : 0.0f;
  mat[3] = GlossEnable ? GlossMult : 0.0f;
  d3ddevice->SetPixelShaderConstantF(PSLOC_coralMat, mat, 1);

  rw::Texture *gloss = GlossEnable ? GetGlossTex(material) : nil;
  float flags4[4];
  flags4[0] = (flags & CORAL_DRAW_VEHICLE) ? 1.0f : 0.0f;
  flags4[1] = gloss != nil ? 1.0f : 0.0f;
  flags4[2] = material->surfaceProps.ambient;
  flags4[3] = LightmapEnable && HasLightmap(material) ? 1.0f : 0.0f;
  d3ddevice->SetPixelShaderConstantF(PSLOC_coralFlags, flags4, 1);

  float colour[4];
  colour[0] = material->color.red / 255.0f;
  colour[1] = material->color.green / 255.0f;
  colour[2] = material->color.blue / 255.0f;
  colour[3] = material->color.alpha / 255.0f;
  d3ddevice->SetPixelShaderConstantF(PSLOC_matColour, colour, 1);

  // The material table's normal map: whether there is one, how strong, how it
  // tiles, and how many pixels it has. The pixel size is what lets the shader
  // weigh a texel against a pixel and skip a map that is minified into noise.
  float normalParams[4] = {0.0f, 0.0f, 1.0f, 1.0f};
  float uvScale[2] = {1.0f, 1.0f};
  bool worldProjection = false;
  rw::Texture *normal =
      GetNormalTex(material, &normalParams[1], uvScale, &worldProjection);

  // The standard set: one packed texture for occlusion, roughness, metalness
  // and height, and the emissive map on its own stage. Both are sampled with
  // the normal map's uv, so a material with no normal map takes the tiling and
  // the projection from here instead.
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
  d3ddevice->SetPixelShaderConstantF(PSLOC_coralNormal, normalParams, 1);
  // The map that decides whether a fragment's footprint is large enough to be
  // filtered: the normal map when there is one, the packed set otherwise. Both
  // share the uv, so one number serves both.
  rw::Texture *gated = normal != nil ? normal : maps.packed;
  float normalSize[4] = {
      gated != nil && gated->raster != nil ? (float)gated->raster->width : 1.0f,
      gated != nil && gated->raster != nil ? (float)gated->raster->height : 1.0f,
      worldProjection ? 1.0f : 0.0f,
      0.0f};
  d3ddevice->SetPixelShaderConstantF(PSLOC_coralNormalSize, normalSize, 1);

  // Which channels of the packed texture this material filled. A channel the
  // table did not name keeps the scalar in c40, so turning a map off is the
  // same picture as before the map existed.
  float mapFlags[4];
  mapFlags[0] = maps.packed != nil ? 1.0f : 0.0f;
  mapFlags[1] = maps.ao ? 1.0f : 0.0f;
  mapFlags[2] = maps.roughness ? 1.0f : 0.0f;
  mapFlags[3] = maps.metalness ? 1.0f : 0.0f;
  d3ddevice->SetPixelShaderConstantF(PSLOC_materialMaps, mapFlags, 1);
  float mapMisc[4] = {maps.emissive != nil ? 1.0f : 0.0f, maps.aoStrength, 0.0f,
                      0.0f};
  d3ddevice->SetPixelShaderConstantF(PSLOC_materialMisc, mapMisc, 1);

  // The emission contract (see coral.h): c52 says whether and how hard, c53 the
  // linear colour. A table with no `emissive` uploads zeros.
  float emissionParams[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float emissionColour[3] = {1.0f, 1.0f, 1.0f};
  float emissionStrength = 0.0f;
  if (GetMaterialEmission(material, emissionColour, &emissionStrength)) {
    emissionParams[0] = 1.0f;
    emissionParams[1] = emissionStrength;
  }
  d3ddevice->SetPixelShaderConstantF(PSLOC_emissiveParams, emissionParams, 1);
  float emissionRGBA[4] = {emissionColour[0], emissionColour[1],
                           emissionColour[2], 1.0f};
  d3ddevice->SetPixelShaderConstantF(PSLOC_emissiveColour, emissionRGBA, 1);

  d3d::setTexture(2, gloss);
  d3d::setTexture(3, normal);
  /*
   * One sampler for the four scalar maps, one for the emissive map. Both are
   * nil when the table names none, and the shader's flags then say not to use
   * them, so an install without these files samples nothing extra.
   *
   * The slots are what is left after everything else: s0 albedo, s1 MatFX
   * dual/lightmap, s2 gloss, s3 normal, s4 CoralAO's sky visibility, s6 the
   * shadow map's near cascade, s7 the shadow map. s5 and s8 are the two this
   * set adds, which is one more than the four maps would have cost.
   */
  d3d::setTexture(5, maps.packed);
  d3d::setTexture(8, maps.emissive);
}

// The lightmap is a second texture coordinate set, so a material that has one
// needs the vertex shader that reads it.
static void useLightmapShader(rw::Atomic *atomic) {
  using namespace rw;
  if (atomic->geometry->numTexCoordSets < 2)
    return;
  bool prelit = (atomic->geometry->flags & Geometry::PRELIT) != 0;
  if (prelit && pbrWorldTEX1_VS)
    rw::d3d::setVertexShader(pbrWorldTEX1_VS);
  else if (!prelit && pbrNoColTEX1_VS)
    rw::d3d::setVertexShader(pbrNoColTEX1_VS);
}

bool BeginAtomic(rw::Atomic *atomic, int flags, bool skinned) {
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;

  if (!WantsWorld() && flags == CORAL_DRAW_WORLD)
    return false;
  if (!Enabled || pbr_PS == nil || !CanShade(atomic))
    return false;

  rw::d3d9::InstanceDataHeader *header =
      (rw::d3d9::InstanceDataHeader *)atomic->geometry->instData;
  if (header == nil || header->platform != PLATFORM_D3D9)
    return false;

  setStreamSource(0, header->vertexStream[0].vertexBuffer, 0,
                  header->vertexStream[0].stride);
  setIndices(header->indexBuffer);
  setVertexDeclaration(header->vertexDeclaration);

  uploadMatrices(atomic->getFrame()->getLTM());

  // The world path's colour term is built the way the engine builds it, so the
  // ambient it multiplies in has to be this frame's: the stock building path
  // sets it right here, and Coral would otherwise read whatever the last pass
  // left behind.
  if (flags == CORAL_DRAW_WORLD && pAmbient)
    setAmbient(pAmbient->color);
  // Opaque: the world passes leave vertex alpha on for their blend batches, and
  // much of Vice City prelit geometry carries alpha 0, so inheriting it here
  // would blend the world away into whatever is behind it.
  if (flags == CORAL_DRAW_WORLD)
    SetRenderState(VERTEXALPHA, FALSE);

  bool normals = HasNormals(atomic);
  bool prelit = (atomic->geometry->flags & rw::Geometry::PRELIT) != 0;
  bool tex1 = atomic->geometry->numTexCoordSets >= 2;
  if (skinned && pbrSkin_VS && normals) {
    // A ped: its own normals, skinned by the palette the caller just uploaded.
    setVertexShader(pbrSkin_VS);
  } else if (normals && prelit)
    setVertexShader(pbr_VS);
  else if (prelit)
    setVertexShader(tex1 && pbrWorldTEX1_VS ? pbrWorldTEX1_VS : pbrWorld_VS);
  else
    setVertexShader(tex1 && pbrNoColTEX1_VS ? pbrNoColTEX1_VS : pbrNoCol_VS);
  setPixelShader(pbr_PS);
  uploadFrame();

  float misc[4];
  misc[0] = 1.0f;                 // LDR exposure: the HDR resolve owns it
  misc[1] = Lighting.params[1];   // the frame is going to an HDR target
  misc[2] = Lighting.params[0]; // how much of the bake is still daylight
  misc[3] = (float)DebugView;
  d3ddevice->SetPixelShaderConstantF(PSLOC_coralMisc, misc, 1);

  // The debug channel, reported once a second: the value the uniform actually
  // carries and the pass it was uploaded for. A view that does not change on
  // screen has to be told apart from one that never arrived.
  {
    static uint32 lastDbg;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastDbg > 1000) {
      lastDbg = now;
      CoralShadow::Constants *sc =
          (CoralShadow::Constants *)CoralShadow::ShaderConstants();
      // The far map's depth row is c26 (rows go to c24..c26) and the near map's
      // is c33, so the two numbers beside each other say the attributes were
      // filled from their own light and not once for both.
      LOGD(LOGCAT_DEFAULT,
           "coral debug: coralMisc.w %.1f (DebugView %d) pass %d | "
           "shadow map flag %.1f strength %.2f depthTex %s | near flag %.1f "
           "nearTex %s | c26 %.4f %.4f %.4f %.4f c33 %.4f %.4f %.4f %.4f\n",
           misc[3], (int32)DebugView, flags, sc->texelSize[3],
           sc->lightDirection[3],
           CoralShadow::DepthTexture() ? "bound" : "nil",
           sc->nearTexelSize[3],
           CoralShadow::NearDepthTexture() ? "bound" : "nil",
           sc->worldToShadow[8], sc->worldToShadow[9], sc->worldToShadow[10],
           sc->worldToShadow[11], sc->nearWorldToShadow[8],
           sc->nearWorldToShadow[9], sc->nearWorldToShadow[10],
           sc->nearWorldToShadow[11]);
    }
  }

  rw::d3d::setTexture(7, CoralShadow::DepthTexture());
  // The near map: what moves. Its own sampler, one step down from the shadow's,
  // and cleared by EndAtomic like the rest.
  rw::d3d::setTexture(6, CoralShadow::NearDepthTexture());
  // The sky visibility CoralAO built for this camera, half resolution, in screen
  // space: the ambient term is multiplied by it, so a wall under an awning is
  // darker than the same wall in the open without a second depth pass. It is a
  // render target rather than a texture object, so it is bound as a raster.
  rw::d3d::setRasterStage(4, CoralAO::SkyOcclusion());
  return true;
}

void EndAtomic(void) {
  using namespace rw::d3d;
  rw::d3d::setTexture(7, nil);
  rw::d3d::setTexture(6, nil);
  rw::d3d::setRasterStage(4, nil);
  rw::d3d::setTexture(8, nil);
  rw::d3d::setTexture(5, nil);
  rw::d3d::setTexture(3, nil);
  rw::d3d::setTexture(2, nil);
}

static void vehicleRenderCB(rw::Atomic *atomic,
                            rw::d3d9::InstanceDataHeader *header) {
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;

  if (!Enabled ||
      CustomPipes::VehiclePipeSwitch != CustomPipes::VEHICLEPIPE_CORAL) {
    matFXGlobals.pipelines[rw::platform]->render(atomic);
    return;
  }

  if (!BeginAtomic(atomic, CORAL_DRAW_VEHICLE))
    return;

  InstanceData *inst = header->inst;
  for (rw::uint32 i = 0; i < header->numMeshes; i++) {
    Material *m = inst->material;

    SetMaterialConstants(m, CORAL_DRAW_VEHICLE);

    // A table's `albedo` replaces the texture for this draw; the TXD keeps its
    // own pixels and the material keeps pointing at it.
    rw::Texture *albedo = CoralMaterials::Albedo(m);
    if (albedo)
      d3d::setTexture(0, albedo);
    else if (m->texture)
      d3d::setTexture(0, m->texture);
    else
      d3d::setTexture(0, gpWhiteTexture);

    drawInst(header, inst);
    inst++;
  }

  EndAtomic();
}

/*
 * The world, a prop and a ped are the same draw with different bookkeeping, so
 * one function does the shading and the flag says which class the coverage line
 * counts it as.
 */
static void shadedRenderCB(rw::Atomic *atomic,
                           rw::d3d9::InstanceDataHeader *header, int flags) {
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;

  if (!WantsWorld() || !CanShade(atomic)) {
    defaultRenderCB_Shader(atomic, header);
    return;
  }

  // Diagnostic: what the world batch actually hands the shader, once per
  // atomic for the first few, so a black world can be told apart from a black
  // texture.
  if (flags == CORAL_DRAW_WORLD) {
    static int logged;
    if (logged < 6) {
      Material *m = header->numMeshes ? header->inst[0].material : nil;
      Geometry *g = atomic->geometry;
      RGBA *c = g->colors;
      LOGD(LOGCAT_DEFAULT,
           "coral world %d: tex %s meshes %u uv %d normals %d prelit %d "
           "colour %u,%u,%u,%u mat %u,%u,%u,%u ambient %.2f %.2f %.2f\n",
           logged, m && m->texture ? m->texture->name : "(none)",
           header->numMeshes, g->numTexCoordSets,
           !!(g->flags & Geometry::NORMALS), !!(g->flags & Geometry::PRELIT),
           c ? c[0].red : 0, c ? c[0].green : 0, c ? c[0].blue : 0,
           c ? c[0].alpha : 0, m ? m->color.red : 0, m ? m->color.green : 0,
           m ? m->color.blue : 0, m ? m->color.alpha : 0, Lighting.ambient[0],
           Lighting.ambient[1], Lighting.ambient[2]);
      logged++;
    }
  }

  if (!BeginAtomic(atomic, flags))
    return;

  InstanceData *inst = header->inst;
  for (rw::uint32 i = 0; i < header->numMeshes; i++) {
    Material *m = inst->material;

    SetMaterialConstants(m, flags);

    MatFX *matfx = HasLightmap(m) ? MatFX::get(m) : nil;
    if (matfx) {
      useLightmapShader(atomic);
      d3d::setTexture(1, matfx->getDualTexture());
    } else {
      bool normals = HasNormals(atomic);
      bool prelit = (atomic->geometry->flags & Geometry::PRELIT) != 0;
      if (normals && prelit)
        setVertexShader(pbr_VS);
      else if (prelit)
        setVertexShader(pbrWorld_VS);
      else
        setVertexShader(pbrNoCol_VS);
      d3d::setTexture(1, nil);
    }

    rw::Texture *albedo = CoralMaterials::Albedo(m);
    if (albedo)
      d3d::setTexture(0, albedo);
    else if (m->texture)
      d3d::setTexture(0, m->texture);
    else
      d3d::setTexture(0, gpWhiteTexture);

    drawInst(header, inst);
    inst++;
  }
  d3d::setTexture(1, nil);
  EndAtomic();
}

static void worldRenderCB(rw::Atomic *atomic,
                          rw::d3d9::InstanceDataHeader *header) {
  shadedRenderCB(atomic, header, Coral::CORAL_DRAW_WORLD);
}

static void propRenderCB(rw::Atomic *atomic,
                         rw::d3d9::InstanceDataHeader *header) {
  shadedRenderCB(atomic, header, Coral::CORAL_DRAW_PROP);
}

/*
 * Peds: a clump of atomics, rigid in Vice City and skinned when the model says
 * so. Both take the object path with their own normals; the skinned one needs
 * its bone palette uploaded before the draw, which is the only difference.
 */
static void pedRenderCB(rw::Atomic *atomic,
                        rw::d3d9::InstanceDataHeader *header) {
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;

  bool skinned = IsSkinned(atomic);
  if (!WantsWorld()) {
    if (skinned)
      rw::skinGlobals.pipelines[rw::platform]->render(atomic);
    else
      defaultRenderCB_Shader(atomic, header);
    return;
  }

  if (!BeginAtomic(atomic, CORAL_DRAW_PED, skinned))
    return;
  if (skinned)
    rw::d3d9::uploadSkinMatrices(atomic);

  InstanceData *inst = header->inst;
  for (rw::uint32 i = 0; i < header->numMeshes; i++) {
    Material *m = inst->material;
    SetMaterialConstants(m, CORAL_DRAW_PED);
    rw::Texture *albedo = CoralMaterials::Albedo(m);
    if (albedo)
      d3d::setTexture(0, albedo);
    else if (m->texture)
      d3d::setTexture(0, m->texture);
    else
      d3d::setTexture(0, gpWhiteTexture);
    drawInst(header, inst);
    inst++;
  }
  EndAtomic();
}

/*
 * The sky.
 *
 * Drawn once per frame, at the start of the scene, over the cleared camera: a
 * full-screen triangle whose fragment stage turns the screen position into a
 * direction with the camera's own axes, then paints the gradient, the sun, the
 * clouds and the stars from the hour's timecycle values. Depth test and write
 * are off, so it is behind everything and costs one draw call.
 */
/*
 * The frame's size, from the three places that have to agree: the camera's raster,
 * the device's render target and the device's viewport.
 *
 * They disagree when the device is not the mode's size - librw resets its
 * backbuffer to the window's client rect on every camera begin-update, so a
 * window left at the size it was created with (it is made before the settings are
 * read) gives a device larger than the camera's raster. At 640x480 that was a
 * 1920x1080 target with a 640x480 viewport: the world was submitted - 85 draws,
 * 23 visible - and landed nowhere, while the sky and the HUD, which set their own
 * target, still drew. A frame that is submitted and never lands is worth a line
 * in the log rather than a picture to notice, so this speaks only when they
 * disagree and stays quiet when they do not.
 */
void ProbeFrameSize(const char *where) {
  if (rw::d3d::d3ddevice == nil)
    return;
  static uint32 last;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (now - last < 1000)
    return;
  last = now;

  int32 targetW = 0, targetH = 0;
  IDirect3DSurface9 *rt = nil;
  rw::d3d::d3ddevice->GetRenderTarget(0, &rt);
  if (rt != nil) {
    D3DSURFACE_DESC desc;
    if (SUCCEEDED(rt->GetDesc(&desc))) {
      targetW = (int32)desc.Width;
      targetH = (int32)desc.Height;
    }
    rt->Release();
  }

  D3DVIEWPORT9 vp;
  rw::d3d::d3ddevice->GetViewport(&vp);

  int32 camW = 0, camH = 0;
  float winX = 0.0f, winY = 0.0f;
  rw::Camera *cam = rw::engine->currentCamera;
  if (cam != nil) {
    rw::Raster *ras = RwCameraGetRaster(cam);
    if (ras != nil) {
      camW = ras->width;
      camH = ras->height;
    }
    winX = cam->viewWindow.x;
    winY = cam->viewWindow.y;
  }

  int32 clientW = 0, clientH = 0;
  {
    D3DDEVICE_CREATION_PARAMETERS cp;
    if (SUCCEEDED(rw::d3d::d3ddevice->GetCreationParameters(&cp)) &&
        cp.hFocusWindow != nil) {
      RECT r;
      if (GetClientRect(cp.hFocusWindow, &r)) {
        clientW = (int32)r.right;
        clientH = (int32)r.bottom;
      }
    }
  }

  if (targetW == camW && targetH == camH &&
      (int32)vp.Width == camW && (int32)vp.Height == camH)
    return;

  LOGW(LOGCAT_RENDERER,
       "frame size [%s]: target %dx%d viewport %dx%d at %d %d camera raster "
       "%dx%d window client %dx%d viewWindow %.4f %.4f - the world will be drawn "
       "into a frame that is not its own\n",
       where, targetW, targetH, (int32)vp.Width, (int32)vp.Height, (int32)vp.X,
       (int32)vp.Y, camW, camH, clientW, clientH, winX, winY);
}

bool RenderSky(void) {
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;
  if (!Enabled || sky_VS == nil || sky_PS == nil || skyVB == nil)
    return false;

  SetRenderState(ZTESTENABLE, FALSE);
  SetRenderState(ZWRITEENABLE, FALSE);
  SetRenderState(CULLMODE, CULLNONE);
  SetRenderState(FOGENABLE, FALSE);
  // librw has no blend-enable state: ONE/ZERO is the same as blending off.
  SetRenderState(SRCBLEND, BLENDONE);
  SetRenderState(DESTBLEND, BLENDZERO);
  SetRenderState(VERTEXALPHA, FALSE);
  SetRenderState(STENCILENABLE, FALSE);

  setVertexShader(sky_VS);
  setPixelShader(sky_PS);
  setVertexDeclaration(skyDecl);
  setStreamSource(0, skyVB, 0, 16);
  setIndices(nil);

  d3ddevice->SetPixelShaderConstantF(0, Lighting.sunDir, 1);
  d3ddevice->SetPixelShaderConstantF(1, Lighting.sunCore, 1);
  d3ddevice->SetPixelShaderConstantF(2, Lighting.skyTop, 1);
  d3ddevice->SetPixelShaderConstantF(3, Lighting.skyHorizon, 1);
  d3ddevice->SetPixelShaderConstantF(4, Lighting.fog, 1);
  d3ddevice->SetPixelShaderConstantF(5, Lighting.camRight, 1);
  d3ddevice->SetPixelShaderConstantF(6, Lighting.camUp, 1);
  d3ddevice->SetPixelShaderConstantF(7, Lighting.camAt, 1);
  d3ddevice->SetPixelShaderConstantF(8, Lighting.viewWindow, 1);
  d3ddevice->SetPixelShaderConstantF(9, Lighting.skyParams, 1);
  float misc[4] = {1.0f, Lighting.skyParams[3], 0.0f, 0.0f};
  d3ddevice->SetPixelShaderConstantF(10, misc, 1);
  d3ddevice->SetPixelShaderConstantF(11, Lighting.sunCorona, 1);

  // What the sky's own math receives. A warm wash over the middle of the frame
  // and correct sky at the edges can be a wrong view window, a wrong camera basis
  // or a sun disc with a radius in the wrong units, and those three make the same
  // picture. One line, so the next run names it.
  {
    static uint32 lastSkyLog;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastSkyLog >= 3000) {
      lastSkyLog = now;
      D3DVIEWPORT9 vp;
      d3ddevice->GetViewport(&vp);
      LOGD(LOGCAT_DEFAULT,
           "coral sky: at %.3f %.3f %.3f up %.3f %.3f %.3f right %.3f %.3f "
           "%.3f win %.4f %.4f indoor %.0f hdr %.0f vp %dx%d\n",
           Lighting.camAt[0], Lighting.camAt[1], Lighting.camAt[2],
           Lighting.camUp[0], Lighting.camUp[1], Lighting.camUp[2],
           Lighting.camRight[0], Lighting.camRight[1], Lighting.camRight[2],
           Lighting.viewWindow[0], Lighting.viewWindow[1], Lighting.viewWindow[2],
           misc[1], (int)vp.Width, (int)vp.Height);
      LOGD(LOGCAT_DEFAULT,
           "coral sky: sunDir %.3f %.3f %.3f core %.3f %.3f %.3f size %.3f "
           "radius %.3f corona %.3f %.3f %.3f top %.3f %.3f %.3f horizon %.3f "
           "%.3f %.3f daylight %.3f\n",
           Lighting.sunDir[0], Lighting.sunDir[1], Lighting.sunDir[2],
           Lighting.sunCore[0], Lighting.sunCore[1], Lighting.sunCore[2],
           Lighting.sunCore[3],
           Clamp(Lighting.sunCore[3] * 0.013f, 0.004f, 0.06f),
           Lighting.sunCorona[0], Lighting.sunCorona[1],
           Lighting.sunCorona[2], Lighting.skyTop[0], Lighting.skyTop[1],
           Lighting.skyTop[2], Lighting.skyHorizon[0], Lighting.skyHorizon[1],
           Lighting.skyHorizon[2], Lighting.skyParams[0]);
    }
  }

  // The states above live in librw's cache until a flush, and DrawPrimitive does
  // not flush. Without this the sky draws with whatever the device last had -
  // and after the shadow map's pass that is ZWRITE on, so the sky's quad writes
  // depth over the whole frame and every world draw behind it loses a depth test
  // it should have won. The frame then reads as sky and HUD with no world in it,
  // which is what the near map looked like before this line.
  d3d::flushCache();
  d3ddevice->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 1);

  // Back to what the world passes expect to find.
  SetRenderState(ZTESTENABLE, TRUE);
  SetRenderState(ZWRITEENABLE, TRUE);
  SetRenderState(CULLMODE, CULLBACK);
  SetRenderState(FOGENABLE, TRUE);

  NumDrawn[CORAL_CLASS_SKY]++;
  NumShaded[CORAL_CLASS_SKY]++;
  return true;
}

static bool CreateSky(void) {
  using namespace rw;
  using namespace rw::d3d;
  using namespace rw::d3d9;

  static const float verts[3][4] = {
      {-1.0f, -1.0f, 0.0f, 1.0f},
      {3.0f, -1.0f, 0.0f, 1.0f},
      {-1.0f, 3.0f, 0.0f, 1.0f}};

  VertexElement dcl[2];
  dcl[0].stream = 0;
  dcl[0].offset = 0;
  dcl[0].type = D3DDECLTYPE_FLOAT4;
  dcl[0].method = D3DDECLMETHOD_DEFAULT;
  dcl[0].usage = D3DDECLUSAGE_POSITION;
  dcl[0].usageIndex = 0;
  dcl[1] = D3DDECL_END();

  skyDecl = createVertexDeclaration(dcl);
  skyVB = createVertexBuffer(sizeof(verts), 0, false);
  if (skyDecl == nil || skyVB == nil)
    return false;
  uint8 *locked = lockVertices(skyVB, 0, sizeof(verts), 0);
  if (locked == nil)
    return false;
  memcpy(locked, verts, sizeof(verts));
  unlockVertices(skyVB);

  return sky_VS != nil && sky_PS != nil;
}

void CreatePipes(void) {
  using namespace rw;

#include "shaders/obj/coralPbr_VS.inc"
  pbr_VS = rw::d3d::createVertexShader(coralPbr_VS_cso);

#include "shaders/obj/coralPbrWorld_VS.inc"
  pbrWorld_VS = rw::d3d::createVertexShader(coralPbrWorld_VS_cso);

#include "shaders/obj/coralPbrWorldTEX1_VS.inc"
  pbrWorldTEX1_VS = rw::d3d::createVertexShader(coralPbrWorldTEX1_VS_cso);

#include "shaders/obj/coralPbrNoCol_VS.inc"
  pbrNoCol_VS = rw::d3d::createVertexShader(coralPbrNoCol_VS_cso);

#include "shaders/obj/coralPbrNoColTEX1_VS.inc"
  pbrNoColTEX1_VS = rw::d3d::createVertexShader(coralPbrNoColTEX1_VS_cso);

#include "shaders/obj/coralPbrSkin_VS.inc"
  pbrSkin_VS = rw::d3d::createVertexShader(coralPbrSkin_VS_cso);

#include "shaders/obj/coralPbr_PS.inc"
  pbr_PS = rw::d3d::createPixelShader(coralPbr_PS_cso);

#include "shaders/obj/coralSky_VS.inc"
  sky_VS = rw::d3d::createVertexShader(coralSky_VS_cso);

#include "shaders/obj/coralSky_PS.inc"
  sky_PS = rw::d3d::createPixelShader(coralSky_PS_cso);

  if (pbr_VS == nil || pbrWorld_VS == nil || pbrWorldTEX1_VS == nil ||
      pbrNoCol_VS == nil || pbrNoColTEX1_VS == nil ||
      pbrSkin_VS == nil || pbr_PS == nil) {
    // Shader model 3 is what this needs; without it there is no Coral to draw
    // with, and the frame keeps running on the stock pipelines.
    printf("Error: Coral's shaded shaders did not build, Coral stays off\n");
    Enabled = false;
  }

  rw::d3d9::ObjPipeline *pipe = rw::d3d9::ObjPipeline::create();
  pipe->instanceCB = rw::d3d9::defaultInstanceCB;
  pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
  pipe->renderCB = vehicleRenderCB;
  vehiclePipe = pipe;

  pipe = rw::d3d9::ObjPipeline::create();
  pipe->instanceCB = rw::d3d9::defaultInstanceCB;
  pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
  pipe->renderCB = worldRenderCB;
  worldPipe = pipe;

  // Props ride the same shading with their own class flag, so the coverage line
  // can tell a street bench from a building.
  pipe = rw::d3d9::ObjPipeline::create();
  pipe->instanceCB = rw::d3d9::defaultInstanceCB;
  pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
  pipe->renderCB = propRenderCB;
  propPipe = pipe;

  // Peds, rigid and skinned. The skinned one reuses librw's skin instancing, so
  // the vertex declaration and the bone palette are the ones the skin plugin
  // already knows how to build and upload.
  pipe = rw::d3d9::ObjPipeline::create();
  pipe->instanceCB = rw::d3d9::defaultInstanceCB;
  pipe->uninstanceCB = rw::d3d9::defaultUninstanceCB;
  pipe->renderCB = pedRenderCB;
  pedPipe = pipe;

  pipe = rw::d3d9::ObjPipeline::create();
  pipe->instanceCB = rw::d3d9::skinInstanceCB;
  pipe->uninstanceCB = nil;
  pipe->renderCB = pedRenderCB;
  pipe->pluginID = rw::ID_SKIN;
  pipe->pluginData = 1;
  pedSkinPipe = pipe;

  if (!CreateSky())
    printf("Error: Coral's sky did not build, the sky stays the engine's\n");
}

void DestroyPipes(void) {
  if (pbr_VS)
    rw::d3d::destroyVertexShader(pbr_VS);
  pbr_VS = nil;
  if (pbrWorld_VS)
    rw::d3d::destroyVertexShader(pbrWorld_VS);
  pbrWorld_VS = nil;
  if (pbrWorldTEX1_VS)
    rw::d3d::destroyVertexShader(pbrWorldTEX1_VS);
  pbrWorldTEX1_VS = nil;
  if (pbrNoCol_VS)
    rw::d3d::destroyVertexShader(pbrNoCol_VS);
  pbrNoCol_VS = nil;
  if (pbrNoColTEX1_VS)
    rw::d3d::destroyVertexShader(pbrNoColTEX1_VS);
  pbrNoColTEX1_VS = nil;
  if (sky_VS)
    rw::d3d::destroyVertexShader(sky_VS);
  sky_VS = nil;
  if (sky_PS)
    rw::d3d::destroyPixelShader(sky_PS);
  sky_PS = nil;
  if (skyDecl)
    rw::d3d9::destroyVertexDeclaration(skyDecl);
  skyDecl = nil;
  if (skyVB)
    rw::d3d::destroyVertexBuffer(skyVB);
  skyVB = nil;
  if (pbrSkin_VS)
    rw::d3d::destroyVertexShader(pbrSkin_VS);
  pbrSkin_VS = nil;
  if (pbr_PS)
    rw::d3d::destroyPixelShader(pbr_PS);
  pbr_PS = nil;

  if (vehiclePipe) {
    ((rw::d3d9::ObjPipeline *)vehiclePipe)->destroy();
    vehiclePipe = nil;
  }
  if (worldPipe) {
    ((rw::d3d9::ObjPipeline *)worldPipe)->destroy();
    worldPipe = nil;
  }
  if (propPipe) {
    ((rw::d3d9::ObjPipeline *)propPipe)->destroy();
    propPipe = nil;
  }
  if (pedPipe) {
    ((rw::d3d9::ObjPipeline *)pedPipe)->destroy();
    pedPipe = nil;
  }
  if (pedSkinPipe) {
    ((rw::d3d9::ObjPipeline *)pedSkinPipe)->destroy();
    pedSkinPipe = nil;
  }
}

void RegisterGL(void) {}

} // namespace Coral

#endif
#endif
