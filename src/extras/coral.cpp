#define WITHD3D
#include "common.h"
#include "crossplatform.h"

#ifdef EXTENDED_PIPELINES

#include "Clock.h"
#include "Coronas.h"
#include "CoralLights.h"
#include "CoralMaterials.h"
#include "Entity.h"
#include "Game.h"
#include "Timer.h"
#include "CoralShadow.h"
#include "CoralHDR.h"
#include "FileMgr.h"
#include "Lights.h"
#include "Renderer.h"
#include "RwHelper.h"
#include "Timecycle.h"
#include "TxdStore.h"
#include "Weather.h"
#include "World.h"
#include "coral.h"

#ifdef RW_VULKAN
// The backend's own refusal count. Declared here the way this tree declares
// backend entry points: the header that owns it is librw's, and this file is
// compiled for every platform.
namespace rw {
namespace vulkan {
uint64 coralRefusedDraws(void);
uint64 casterRingOverflows(void);
}
} // namespace rw
#endif
#include "pipes.h"
#include "main.h"

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);
bool ReadSettingStringFromFile(const char *file, const char *cat,
                               const char *key, char *out, int size);

#ifndef LIBRW
#error "Need librw for EXTENDED_PIPELINES"
#endif

namespace Coral {

bool Enabled;
// Whether this backend draws a sky of its own. Vulkan does not yet: the object
// pass is what landed first, so the engine keeps its horizon and clouds.
bool SkyPassAvailable = true;
bool UsePbr;
float VehicleMetalness = 0.6f;
float VehicleRoughness = 0.25f;
float WorldMetalness = 0.0f;
float WorldRoughness = 0.85f;
float SunIntensity = 1.0f;
float AmbientShare = 0.30f;
float GroundBounce = 0.35f;

bool LightmapEnable;
float LightmapMult = 1.0f;
bool GlossEnable;
float GlossMult = 1.0f;

bool NormalMaps = true;
float NormalStrength = 1.0f;

// The standard set: on means the tables' albedo, occlusion, roughness,
// metalness, height and emissive maps are used; off is the pipeline with only
// what it had before the files existed, which is what makes an A/B honest.
bool MaterialMaps = true;
float MaterialAO = 1.0f;

int32 DebugView;
int32 DebugZeroLights;

FrameLighting Lighting;

rw::TexDictionary *coralTxd;

/*
 * The per-material override table.
 *
 * The game's material data has an ambient, a specular and a diffuse value and
 * nothing that means "metal" or "rough", so the pipeline has to guess. The
 * guess is a class default (VehicleMetalness and the rest) and two files are how
 * a single texture says better:
 *
 *   materials/<txd>.toml   the material table: normal map, metalness,
 *                          roughness, gloss, emission. Keyed by texture name,
 *                          so one row is the whole material.
 *   coral/materials.dat    the older "name metalness roughness" line format,
 *                          kept for installs that already have it.
 *
 * Neither is required, and a texture that appears in neither keeps the class
 * default.
 */
struct MaterialSurface {
  char name[32];
  float metalness;
  float roughness;
};
static const int NumMaterialSurfaces = 256;
static MaterialSurface materialSurfaces[NumMaterialSurfaces];
static int numMaterialSurfaces;

static void LoadMaterialSurfaces(void) {
  numMaterialSurfaces = 0;
  if (CFileMgr::LoadFile("coral/materials.dat", work_buff, sizeof(work_buff),
                         "r") <= 0) {
    // Not an error: without the file every material uses its class default.
    return;
  }
  char *line = (char *)work_buff;
  while (*line != '\0' && numMaterialSurfaces < NumMaterialSurfaces) {
    char *end = line;
    while (*end != '\0' && *end != '\n')
      end++;
    char saved = *end;
    *end = '\0';
    if (*line != '\0' && *line != '#') {
      char name[32];
      float metal, rough;
      if (sscanf(line, "%31s %f %f", name, &metal, &rough) == 3) {
        MaterialSurface &entry = materialSurfaces[numMaterialSurfaces++];
        strncpy(entry.name, name, sizeof(entry.name) - 1);
        entry.name[sizeof(entry.name) - 1] = '\0';
        entry.metalness = metal;
        entry.roughness = rough;
      }
    }
    *end = saved;
    if (saved == '\0')
      break;
    line = end + 1;
  }
}

bool GetMaterialSurface(rw::Material *mat, float *metal, float *rough) {
  if (mat == nil || mat->texture == nil)
    return false;
  // The material tables are the present; materials.dat is what was here first.
  // A texture in both is described by its table, with the .dat entry filling a
  // value the table does not name.
  const CoralMaterials::Entry *entry = CoralMaterials::Find(mat);
  bool found = false;
  if (entry != nil) {
    if (entry->hasMetalness) {
      *metal = entry->metalness;
      found = true;
    }
    if (entry->hasRoughness) {
      *rough = entry->roughness;
      found = true;
    }
    if (entry->hasMetalness && entry->hasRoughness)
      return true;
  }
  for (int i = 0; i < numMaterialSurfaces; i++)
    if (strcmp(materialSurfaces[i].name, mat->texture->name) == 0) {
      if (!entry || !entry->hasMetalness)
        *metal = materialSurfaces[i].metalness;
      if (!entry || !entry->hasRoughness)
        *rough = materialSurfaces[i].roughness;
      return true;
    }
  return found;
}

// A table's specular, when it names one, replaces the material's own: the
// surface props the game data carries are a guess about a texture's polish and
// the file is where that guess is corrected.
bool GetMaterialSpecular(rw::Material *mat, float *specular) {
  const CoralMaterials::Entry *entry = CoralMaterials::Find(mat);
  if (entry == nil || !entry->hasSpecular)
    return false;
  *specular = entry->specular;
  return true;
}

/*
 * The normal map, from the material table.
 *
 * The texture is borrowed from CoralMaterials' cache, which owns it and drops it
 * on a reload; the material only remembers the pointer and the generation it
 * was resolved in, and ResolveMaterial below is what makes a stale pointer
 * unreachable: every getter resolves first.
 */
static CustomPipes::CustomMatExt *ResolveMaterial(rw::Material *mat) {
  using namespace CustomPipes;
  CustomMatExt *ext = GetCustomMatExt(mat);
  rw::uint32 generation = CoralMaterials::Generation();
  if (ext->generation == generation)
    return ext;

  ext->generation = generation;
  ext->normalTex = nil;
  ext->normalStrength = 0.0f;
  ext->haveNormal = true; // the lookup happens now; "no map" is an answer too
  ext->uvScale[0] = ext->uvScale[1] = 1.0f;
  ext->worldProjection = false;
  ext->mapTex = nil;
  ext->hasMapAO = ext->hasMapRough = ext->hasMapMetal = false;
  ext->emissiveTex = nil;
  ext->emissive = false;
  ext->emissiveStrength = 0.0f;
  ext->emissiveColor[0] = ext->emissiveColor[1] = ext->emissiveColor[2] = 1.0f;
  // haveGloss goes back to false so the coral.txd fallback runs again: the
  // table may have taken the gloss away as well as given it.
  ext->glossTex = nil;
  ext->haveGloss = false;

  const CoralMaterials::Entry *entry = CoralMaterials::Find(mat);
  if (entry == nil)
    return ext;

  if (NormalMaps && entry->hasNormal) {
    ext->normalTex = CoralMaterials::Texture(entry->normal);
    ext->normalStrength = entry->normalStrength * NormalStrength;
    ext->uvScale[0] = entry->uvScale[0];
    ext->uvScale[1] = entry->uvScale[1];
    ext->worldProjection = entry->worldProjection;
  }
  if (MaterialMaps) {
    // One texture for the four scalar maps, built on the first draw that needs
    // it and shared by every material whose table names the same files. A table
    // that names only a height map builds nothing: its channel would be packed
    // and never read, so it costs no sampler until something reads it.
    ext->hasMapAO = entry->hasAO;
    ext->hasMapRough = entry->hasRoughMap;
    ext->hasMapMetal = entry->hasMetalMap;
    if (ext->hasMapAO || ext->hasMapRough || ext->hasMapMetal) {
      ext->mapTex = CoralMaterials::Packed(entry);
      if (ext->mapTex == nil)
        ext->hasMapAO = ext->hasMapRough = ext->hasMapMetal = false;
    }
    // The maps all ride one uv: a PBR set is one set, so the normal map, the
    // packed set and the emissive map are sampled where the table's tiling and
    // projection put them, whether or not a normal map is present.
    if (entry->hasNormal || entry->hasAO || entry->hasRoughMap ||
        entry->hasMetalMap || entry->hasHeight) {
      ext->uvScale[0] = entry->uvScale[0];
      ext->uvScale[1] = entry->uvScale[1];
      ext->worldProjection = entry->worldProjection;
    }
    if (entry->hasEmissiveMap)
      ext->emissiveTex = CoralMaterials::Texture(entry->emissiveMap);
  }
  if (entry->hasGloss) {
    ext->glossTex = CoralMaterials::Texture(entry->gloss);
    ext->haveGloss = true;
  }
  ext->emissive = entry->emissive;
  if (entry->emissive) {
    ext->emissiveColor[0] = entry->emissiveColor[0];
    ext->emissiveColor[1] = entry->emissiveColor[1];
    ext->emissiveColor[2] = entry->emissiveColor[2];
    ext->emissiveStrength = entry->emissiveStrength;
  }
  return ext;
}

rw::Texture *GetNormalTex(rw::Material *mat, float *strength,
                          float *uvScale, bool *worldProjection) {
  if (strength)
    *strength = 0.0f;
  if (uvScale) {
    uvScale[0] = 1.0f;
    uvScale[1] = 1.0f;
  }
  if (worldProjection)
    *worldProjection = false;
  if (mat == nil || mat->texture == nil || !NormalMaps)
    return nil;
  CustomPipes::CustomMatExt *ext = ResolveMaterial(mat);
  if (ext->normalTex == nil)
    return nil;
  if (strength)
    *strength = ext->normalStrength;
  if (uvScale) {
    uvScale[0] = ext->uvScale[0];
    uvScale[1] = ext->uvScale[1];
  }
  if (worldProjection)
    *worldProjection = ext->worldProjection;
  return ext->normalTex;
}

/*
 * The standard set's maps for one material. The packed texture carries four
 * grayscale channels; which of them the shader reads is the table's answer, and
 * a channel the table did not name is left to the scalar the material already
 * has - so a roughness map alone changes roughness and nothing else.
 */
bool GetMaterialMaps(rw::Material *mat, MaterialMapSet *maps) {
  if (maps != nil) {
    maps->packed = nil;
    maps->emissive = nil;
    maps->ao = maps->roughness = maps->metalness = false;
    maps->aoStrength = 0.0f;
    maps->uvScale[0] = maps->uvScale[1] = 1.0f;
    maps->worldProjection = false;
  }
  if (mat == nil || mat->texture == nil || !MaterialMaps)
    return false;
  CustomPipes::CustomMatExt *ext = ResolveMaterial(mat);
  if (maps != nil) {
    maps->packed = ext->mapTex;
    maps->emissive = ext->emissiveTex;
    maps->uvScale[0] = ext->uvScale[0];
    maps->uvScale[1] = ext->uvScale[1];
    maps->worldProjection = ext->worldProjection;
    // The flags only mean something with a texture behind them: a map that did
    // not load leaves the scalars in charge, not a flag the shader would read as
    // "sample an unbound stage".
    if (ext->mapTex != nil) {
      maps->ao = ext->hasMapAO;
      maps->roughness = ext->hasMapRough;
      maps->metalness = ext->hasMapMetal;
      // The dial is read per draw, not cached with the material: it is a switch
      // on the term, and a switch that only moves after a reload is not one.
      maps->aoStrength =
          MaterialAO < 0.0f ? 0.0f : (MaterialAO > 1.0f ? 1.0f : MaterialAO);
    }
  }
  return ext->mapTex != nil || ext->emissiveTex != nil;
}

bool GetMaterialEmission(rw::Material *mat, float colour[3], float *strength) {
  if (mat == nil || mat->texture == nil)
    return false;
  CustomPipes::CustomMatExt *ext = ResolveMaterial(mat);
  if (!ext->emissive)
    return false;
  if (colour) {
    colour[0] = ext->emissiveColor[0];
    colour[1] = ext->emissiveColor[1];
    colour[2] = ext->emissiveColor[2];
  }
  if (strength)
    *strength = ext->emissiveStrength;
  return true;
}

// The timecycle stores colours as bytes in display space; the shading is done
// with radiance, so what comes out of here has been through the sRGB curve once
// and is not clamped afterwards.
static float LinearFromByte(float v) {
  float c = v / 255.0f;
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

/*
 * Coverage.
 *
 * The frame counts what it drew and what of that Coral shaded, per class, and
 * logs one line every four seconds. It is the only honest answer to "is this
 * class lit": a class that is drawn but never shaded is on a stock path, and
 * the counter says so instead of the picture quietly looking unchanged.
 *
 * The count is taken where the entity's atomics are handed to RenderWare, and
 * "shaded" means the atomic's pipeline is one of Coral's - which is also what
 * guarantees the draw goes through Coral::BeginAtomic. Counting any deeper
 * (per batch, per mesh) counts the same atomic twice and makes the table lie.
 */
int NumDrawn[NUM_CORAL_CLASSES];
int NumShaded[NUM_CORAL_CLASSES];
// When the counters above were last reset: the shot line quotes them, and a
// number without the age of its window is a number that can mean "one frame ago"
// or "four seconds ago" and be read as either.
static uint32 ms_coverageSince;

uint32 CoverageWindowMs(void) {
  return CTimer::GetTimeInMilliseconds() - ms_coverageSince;
}

int RefusedDraws(void) {
#ifdef RW_VULKAN
  return (int)rw::vulkan::coralRefusedDraws();
#else
  return 0;
#endif
}

int RingOverflows(void) {
#ifdef RW_VULKAN
  return (int)rw::vulkan::casterRingOverflows();
#else
  return 0;
#endif
}

static bool IsCoralPipeline(rw::Atomic *atomic) {
  if (atomic == nil)
    return false;
  rw::ObjPipeline *pipe = (rw::ObjPipeline *)atomic->pipeline;
  return pipe == vehiclePipe || pipe == worldPipe || pipe == propPipe ||
         pipe == pedPipe || pipe == pedSkinPipe;
}

// Whether this backend will draw the atomic at all. A pipeline object exists
// for every platform slot whether or not a backend filled it: the plugin's
// dummy pipeline has a render trampoline like any other, and the trampoline
// finds no callback and draws nothing. So the test is the slot, not the
// pointer: an atomic still on a dummy pipeline is one nobody installed, and it
// is silently skipped.
static bool WillDraw(rw::Atomic *atomic) {
  if (atomic == nil || atomic->pipeline == nil)
    return false;
  rw::ObjPipeline *pipe = (rw::ObjPipeline *)atomic->pipeline;
  if (pipe == rw::matFXGlobals.dummypipe || pipe == rw::skinGlobals.dummypipe)
    return false;
  return pipe->impl.render != nil;
}

void CountDrawnEntity(CEntity *e) {
  if (e == nil)
    return;
  int c = CORAL_CLASS_PROP;
  if (e->IsPed())
    c = CORAL_CLASS_PED;
  else if (e->IsVehicle())
    c = CORAL_CLASS_VEHICLE;
  else if (e->IsBuilding())
    c = CORAL_CLASS_WORLD;

  if (e->m_rwObject == nil) {
    NumDrawn[c]++;
    return;
  }
  if (RwObjectGetType(e->m_rwObject) == rpATOMIC) {
    rw::Atomic *atomic = (rw::Atomic *)e->m_rwObject;
    NumDrawn[c]++;
    if (WillDraw(atomic))
      NumShaded[c]++;
    return;
  }
  FORLIST(lnk, ((RpClump *)e->m_rwObject)->atomics) {
    rw::Atomic *atomic = rw::Atomic::fromClump(lnk);
    NumDrawn[c]++;
    if (WillDraw(atomic))
      NumShaded[c]++;
  }
}

/*
 * The coverage line for a frame that is not Coral's.
 *
 * `peds N (M shaded)` is the one number that says whether a class is drawn or
 * silently skipped: the entity asked to be rendered N times, and M of those
 * atomics were handed to a pipeline that has a render callback. With Coral on,
 * "shaded" means Coral's own pass; with it off - the stock picture every other
 * backend is compared against - it means any pipeline a backend actually
 * installed, so a class on a pipeline nobody built shows up as M < N instead of
 * as an empty street nobody notices.
 *
 * It prints from Coral::RenderSky, which main.cpp calls every frame whatever
 * the pipeline is, and the counters are reset whether or not it printed: a
 * frame's numbers must not leak into the next one's.
 */
void ReportStockCoverage(void) {
  static uint32 lastReport;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (now - lastReport < 4000)
    return;
  lastReport = now;
  LOGD(LOGCAT_DEFAULT,
       "coverage: world %d (%d shaded) vehicles %d (%d shaded) peds %d "
       "(%d shaded) props %d (%d shaded)\n",
       NumDrawn[CORAL_CLASS_WORLD], NumShaded[CORAL_CLASS_WORLD],
       NumDrawn[CORAL_CLASS_VEHICLE], NumShaded[CORAL_CLASS_VEHICLE],
       NumDrawn[CORAL_CLASS_PED], NumShaded[CORAL_CLASS_PED],
       NumDrawn[CORAL_CLASS_PROP], NumShaded[CORAL_CLASS_PROP]);
  for (int i = 0; i < NUM_CORAL_CLASSES; i++) {
    NumDrawn[i] = 0;
    NumShaded[i] = 0;
  }
  ms_coverageSince = now;
}

static uint8 DisplayByte(float linear) {
  if (linear <= 0.0f)
    return 0;
  if (linear >= 1.0f)
    return 255;
  float s = linear <= 0.0031308f ? linear * 12.92f
                                 : 1.055f * powf(linear, 1.0f / 2.4f) - 0.055f;
  if (s <= 0.0f)
    return 0;
  if (s >= 1.0f)
    return 255;
  return (uint8)(s * 255.0f + 0.5f);
}

/*
 * The frame's lights, computed from the game's clock and nothing the engine
 * shaded with.
 *
 * The sun's place in the sky is the game's own: the clock and the weather build
 * that vector and the shadows use it, so Coral follows the day instead of
 * inventing one. Its brightness is Coral's, from its altitude. The sky is a
 * gradient Coral derives from the same altitude, and the ambient is that sky's
 * colour - an outdoor light, so an interior keeps almost none of it. The rest
 * is data/lights.toml and the map's 2dfx lights.
 *
 * There is no bake here on purpose. Vice City's vertex colours are a daylight
 * bake, and using them as exposure is what made a Coral frame look like the old
 * renderer under a new shader. They survive only as a tint on the albedo.
 */
void UpdateLighting(void) {
  if (!Enabled)
    return;

  /*
   * The light-ownership test: whatever the engine thinks the frame is lit by,
   * Coral must not care. Zeroing the colours here, at the top of the frame and
   * before anything is drawn, is what makes the A/B honest.
   */
  if (DebugZeroLights) {
    if (pAmbient)
      pAmbient->color.red = pAmbient->color.green = pAmbient->color.blue = 0.0f;
    if (pDirect)
      pDirect->color.red = pDirect->color.green = pDirect->color.blue = 0.0f;
  }

  CVector &sunPos = CTimeCycle::GetSunDirection();
  Lighting.sunDir[0] = sunPos.x;
  Lighting.sunDir[1] = sunPos.y;
  Lighting.sunDir[2] = sunPos.z;
  float len = sqrtf(Lighting.sunDir[0] * Lighting.sunDir[0] +
                    Lighting.sunDir[1] * Lighting.sunDir[1] +
                    Lighting.sunDir[2] * Lighting.sunDir[2]);
  if (len > 1e-4f) {
    Lighting.sunDir[0] /= len;
    Lighting.sunDir[1] /= len;
    Lighting.sunDir[2] /= len;
  }
  Lighting.sunDir[3] = 0.0f;
  Lighting.sunColor[3] = 1.0f;

  float up = Lighting.sunDir[2];
  if (up < -1.0f)
    up = -1.0f;
  else if (up > 1.0f)
    up = 1.0f;

  // 0 with the sun under the horizon, 1 with it well above: the only "how much
  // daylight" number left, and it decides the sun's strength and the sky's
  // colour, not a bake.
  float daylight = (up + 0.02f) / 0.22f;
  if (daylight < 0.0f)
    daylight = 0.0f;
  else if (daylight > 1.0f)
    daylight = 1.0f;
  daylight = daylight * daylight * (3.0f - 2.0f * daylight);

  /*
   * The hour's palette, from timecyc.dat: the sun's core colour and size, the
   * sky's top and bottom, the fog and the ambient. Coral does not invent a
   * palette - the map's art direction is the data, and a timecyc mod still
   * changes the look. What Coral owns is the drawing: the same numbers light
   * the ground and paint the sky, so the two cannot disagree.
   *
   * The engine interpolates the table between hours itself, which is what keeps
   * the sky continuous while the clock moves; this reads the interpolated
   * values, not the raw entries.
   */
  {
    float above = up / 0.30f;
    if (above < 0.0f)
      above = 0.0f;
    else if (above > 1.0f)
      above = 1.0f;
    above = above * above * (3.0f - 2.0f * above);

    // Dir is the light the world is lit by - the artists' choice, and white at
    // noon. SunCore and SunCorona are the sun sprite's own colours, which is
    // what the disc and its glow are drawn with.
    // GetDirectional* is already 0..1 - the value the engine's own light uses -
    // so it only needs the display curve undone.
    float sun[3] = {powf(CTimeCycle::GetDirectionalRed(), 2.2f),
                    powf(CTimeCycle::GetDirectionalGreen(), 2.2f),
                    powf(CTimeCycle::GetDirectionalBlue(), 2.2f)};
    float core[3] = {LinearFromByte(CTimeCycle::GetSunCoreRed()),
                     LinearFromByte(CTimeCycle::GetSunCoreGreen()),
                     LinearFromByte(CTimeCycle::GetSunCoreBlue())};
    float corona[3] = {LinearFromByte(CTimeCycle::GetSunCoronaRed()),
                       LinearFromByte(CTimeCycle::GetSunCoronaGreen()),
                       LinearFromByte(CTimeCycle::GetSunCoronaBlue())};
    float top[3] = {LinearFromByte(CTimeCycle::GetSkyTopRed()),
                    LinearFromByte(CTimeCycle::GetSkyTopGreen()),
                    LinearFromByte(CTimeCycle::GetSkyTopBlue())};
    float bottom[3] = {LinearFromByte(CTimeCycle::GetSkyBottomRed()),
                       LinearFromByte(CTimeCycle::GetSkyBottomGreen()),
                       LinearFromByte(CTimeCycle::GetSkyBottomBlue())};
    float fog[3] = {LinearFromByte(CTimeCycle::GetFogRed()),
                    LinearFromByte(CTimeCycle::GetFogGreen()),
                    LinearFromByte(CTimeCycle::GetFogBlue())};
    float amb[3] = {CTimeCycle::GetAmbientRed(),
                    CTimeCycle::GetAmbientGreen(),
                    CTimeCycle::GetAmbientBlue()};
    // What the sky's own light lands on: the pavement, the road, the dust
    // between them. Warm and a third of the sky's brightness.
    static const float groundAlbedo[3] = {0.42f, 0.34f, 0.25f};
    // The ambient is a light from the sky, so an interior keeps almost none of
    // it: a room with no light record in data/lights.toml is black until one is
    // added, which is the workflow this is built for.
    float indoor = CGame::IsInInterior() ? 0.04f : 1.0f;

    /*
     * The daylight balance.
     *
     * Outdoors the sun has to carry the daylight and the sky only a minor part,
     * or a shadow is invisible: removing the sun from a patch that draws most of
     * its light from the ambient costs a few percent, not a shadow. The ambient
     * that is taken away is handed to the sun - so a surface facing it stays as
     * bright as it was, while a surface in shade falls by the share that moved -
     * and only in proportion to daylight, so the night keeps the ambient it was
     * tuned with. An interior gets neither: it is not under this sky.
     */
    float moved = (1.0f - AmbientShare) * daylight;
    if (CGame::IsInInterior())
      moved = 0.0f;

    for (int i = 0; i < 3; i++) {
      Lighting.sunColor[i] = sun[i] * above * SunIntensity + amb[i] * moved;
      Lighting.sunCore[i] = core[i];
      Lighting.sunCorona[i] = corona[i];
      Lighting.skyTop[i] = top[i];
      Lighting.skyHorizon[i] = bottom[i];
      // The fog is the sky's own horizon: the fog accessors in this build return
      // white at night, and a white fog turns the whole far field white. The sky
      // bottom is the authored colour the horizon is drawn with, so the two meet.
      Lighting.fog[i] = bottom[i];
      // Ground bounce: whatever the sky sends down comes back up, dimmed by the
      // albedo of what it landed on. Asphalt, dust and brick are not grey - they
      // are warm and they eat the blue - and that is the whole difference
      // between an underside reading as an underside and the same fill colour as
      // the pavement above it.
      Lighting.ground[i] = GroundBounce * 0.5f * (top[i] + bottom[i]) *
                           groundAlbedo[i];
      Lighting.ambient[i] = amb[i] * (1.0f - moved) * indoor;
    }
    Lighting.sunCore[3] = CTimeCycle::GetSunSize();
    Lighting.sunCorona[3] = 1.0f;
    Lighting.skyTop[3] = 1.0f;
    Lighting.skyHorizon[3] = 1.0f;
    Lighting.ground[3] = 1.0f;
    Lighting.ambient[3] = 1.0f;
    Lighting.fog[3] = 1.0f;
    Lighting.skyParams[0] = daylight;
    Lighting.skyParams[1] =
        Clamp(0.22f + CWeather::CloudCoverage * 0.8f + CWeather::Rain * 0.5f,
              0.2f, 0.95f);
    Lighting.skyParams[2] = (float)(CClock::GetHours() * 3600 +
                                    CClock::GetMinutes() * 60 +
                                    CClock::GetSeconds());
    Lighting.skyParams[3] = CoralHDR::Enabled() ? 1.0f : 0.0f;

    /*
     * The ambient as two bands.
     *
     * The sky's own light is not uniform: it is a gradient from the horizon
     * colour to the zenith one, and an up-facing surface sees the cosine-weighted
     * mean of that over the upper hemisphere. With this sky's profile - horizon
     * to top on up^2 - that mean is closed form, 0.708*top + 0.292*horizon, so
     * no integral runs here.
     *
     * Then the environment is two hemispheres: the sky above, the bounce below.
     * Convolving that with the cosine lobe gives exactly a constant and a term
     * that follows the normal's height (the L1 spherical harmonic fit of a step
     * is exact), which is ambient(n) = c0 + c1*n.y with
     *
     *     c0 = (sky + bounce)/2,  c1 = (sky - bounce)/2.
     *
     * The level is normalised so an up-facing surface gets exactly the ambient
     * the hour had before this - the pavement does not change exposure - and
     * everything not facing up falls away from it toward the bounce. Per channel,
     * because that is what makes the fall-off a hue as well as a level.
     */
    // Hue from the sky, level from the hour. The timecycle's ambient is warm at
    // noon (0.15 0.14 0.10), so taking the shade's colour from it left a shadow
    // the same warmth as the sun - brightness fell, the hue did not move, and the
    // frame read like a flashlight. A shade is lit by the sky, so its colour is
    // the sky's: the cosine-weighted mean of the gradient, scaled to the hour's
    // own ambient *luminance*, so the exposure does not change, only the tint.
    float upLum = 0.0f, ambLum = 0.0f;
    {
      static const float lum[3] = { 0.2126f, 0.7152f, 0.0722f };
      for (int i = 0; i < 3; i++) {
        float up = 0.708f * Lighting.skyTop[i] + 0.292f * Lighting.skyHorizon[i];
        upLum += lum[i] * up;
        ambLum += lum[i] * Lighting.ambient[i];
      }
    }
    float skyGain = upLum > 1e-4f ? ambLum / upLum : 0.0f;
    skyGain = Clamp(skyGain, 0.0f, 8.0f);

    for (int i = 0; i < 3; i++) {
      float up = 0.708f * Lighting.skyTop[i] + 0.292f * Lighting.skyHorizon[i];
      float level = Lighting.ambient[i];
      // The gain is the key between the hour's ambient level and this sky's own
      // radiance. A channel the sky barely emits (a red zenith at dusk) would
      // divide by almost nothing, so it is clamped rather than trusted.
      float gain = up > 1e-3f ? level / up : 0.0f;
      gain = Clamp(gain, 0.0f, 8.0f);
      float bounce = gain * Lighting.ground[i];
      float sky = up * skyGain;
      Lighting.ambientC0[i] = 0.5f * (sky + bounce);
      Lighting.ambientC1[i] = 0.5f * (sky - bounce);
    }
    Lighting.ambientC0[3] = 1.0f;
    Lighting.ambientC1[3] = 0.0f;
  }

  // The camera the sky is drawn for: its axes and the view window, so a screen
  // position turns into a direction in the sky shader.
  {
    rw::Camera *cam = rw::engine->currentCamera;
    rw::Matrix *ltm = cam->getFrame()->getLTM();
    Lighting.camRight[0] = ltm->right.x;
    Lighting.camRight[1] = ltm->right.y;
    Lighting.camRight[2] = ltm->right.z;
    Lighting.camRight[3] = 0.0f;
    Lighting.camUp[0] = ltm->up.x;
    Lighting.camUp[1] = ltm->up.y;
    Lighting.camUp[2] = ltm->up.z;
    Lighting.camUp[3] = 0.0f;
    Lighting.camAt[0] = ltm->at.x;
    Lighting.camAt[1] = ltm->at.y;
    Lighting.camAt[2] = ltm->at.z;
    Lighting.camAt[3] = 0.0f;
    Lighting.viewWindow[0] = cam->viewWindow.x;
    Lighting.viewWindow[1] = cam->viewWindow.y;
    Lighting.viewWindow[2] = CGame::IsInInterior() ? 1.0f : 0.0f;
    Lighting.viewWindow[3] = 0.0f;
  }

  // The lights this frame is the sum of: the authored records and the map's
  // 2dfx lights, the nearest to the eye.
  {
    rw::V3d eyePos = rw::engine->currentCamera->getFrame()->getLTM()->pos;
    float eye[3] = {eyePos.x, eyePos.y, eyePos.z};
    CoralLights::Select(eye, Lighting.lights, &Lighting.lightCount,
                        CORAL_LIGHT_MAX);
  }

  Lighting.params[0] = daylight;
  Lighting.params[1] = CoralHDR::Enabled() ? 1.0f : 0.0f;
  Lighting.params[2] = CoralShadow::Ready() ? 1.0f : 0.0f;
  Lighting.params[3] = 0.0f;

  // The fog's colour is the horizon's: the same sky the world is lit by, so the
  // far end of a street and the sky above it agree at every hour.
  {
    RwRGBA colour(DisplayByte(Lighting.fog[0]), DisplayByte(Lighting.fog[1]),
                  DisplayByte(Lighting.fog[2]), 255);
    RwRenderStateSet(rwRENDERSTATEFOGCOLOR, &colour);
  }

  {
    static uint32 last;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - last > 2000) {
      last = now;
      float ambMean = (Lighting.ambient[0] + Lighting.ambient[1] +
                       Lighting.ambient[2]) / 3.0f;
      float sunMean = (Lighting.sunColor[0] + Lighting.sunColor[1] +
                       Lighting.sunColor[2]) / 3.0f;
      float sunShare = ambMean + sunMean > 1e-4f ? sunMean / (ambMean + sunMean)
                                                 : 0.0f;
      // The share a surface actually receives: the sun only delivers sun*NoL,
      // so on an up-facing face at a low sun the ambient is a much bigger part
      // of the picture than the two uniform magnitudes suggest.
      float up = Lighting.sunDir[2] < 0.0f ? 0.0f : Lighting.sunDir[2];
      float sunOnGround = sunMean * up;
      float groundShare = sunOnGround + ambMean > 1e-4f
                              ? sunOnGround / (sunOnGround + ambMean)
                              : 0.0f;
      LOGD(LOGCAT_DEFAULT,
           "coral balance: ambient %.3f sun %.3f sun share %.0f%% "
           "(on the ground %.0f%%) (daylight %.2f, ambient share setting %.2f)\n",
           ambMean, sunMean, sunShare * 100.0f, groundShare * 100.0f,
           Lighting.params[0], AmbientShare);
      LOGD(LOGCAT_DEFAULT,
           "coral light: sun %.4f %.4f %.4f dir %.1f %.1f %.1f pd %.2f %.2f %.2f "
           "colour %.2f %.2f %.2f sky %.2f %.2f %.2f amb %.2f %.2f %.2f "
           "lights %d\n",
           Lighting.sunDir[0], Lighting.sunDir[1], Lighting.sunDir[2],
           CTimeCycle::GetDirectionalRed(), CTimeCycle::GetDirectionalGreen(),
           CTimeCycle::GetDirectionalBlue(),
           pDirect ? pDirect->color.red : -1.0f,
           pDirect ? pDirect->color.green : -1.0f,
           pDirect ? pDirect->color.blue : -1.0f,
           Lighting.sunColor[0], Lighting.sunColor[1], Lighting.sunColor[2],
           Lighting.skyTop[0], Lighting.skyTop[1], Lighting.skyTop[2],
           Lighting.ambient[0], Lighting.ambient[1], Lighting.ambient[2],
           Lighting.lightCount);
      // The environment light at the three orientations that matter, as the
      // numbers the shader evaluates: up is the pavement, side a wall, down an
      // underside. One line, so a frame's ambient can be read instead of guessed.
      LOGD(LOGCAT_DEFAULT,
           "coral env: up %.3f %.3f %.3f side %.3f %.3f %.3f down %.3f %.3f "
           "%.3f bounce %.2f\n",
           Lighting.ambientC0[0] + Lighting.ambientC1[0],
           Lighting.ambientC0[1] + Lighting.ambientC1[1],
           Lighting.ambientC0[2] + Lighting.ambientC1[2],
           Lighting.ambientC0[0], Lighting.ambientC0[1], Lighting.ambientC0[2],
           Lighting.ambientC0[0] - Lighting.ambientC1[0],
           Lighting.ambientC0[1] - Lighting.ambientC1[1],
           Lighting.ambientC0[2] - Lighting.ambientC1[2], GroundBounce);
    }
  }

  {
    static uint32 lastReport;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastReport > 4000) {
      lastReport = now;
      LOGD(LOGCAT_DEFAULT,
           "coral coverage: world %d (%d shaded) vehicles %d (%d shaded) "
           "peds %d (%d shaded) props %d (%d shaded) sky %d (%d shaded) | "
           "lights %d daylight %.2f | refused %d\n",
           NumDrawn[CORAL_CLASS_WORLD], NumShaded[CORAL_CLASS_WORLD],
           NumDrawn[CORAL_CLASS_VEHICLE], NumShaded[CORAL_CLASS_VEHICLE],
           NumDrawn[CORAL_CLASS_PED], NumShaded[CORAL_CLASS_PED],
           NumDrawn[CORAL_CLASS_PROP], NumShaded[CORAL_CLASS_PROP],
           NumDrawn[CORAL_CLASS_SKY], NumShaded[CORAL_CLASS_SKY],
           Lighting.lightCount, daylight, RefusedDraws());
      for (int i = 0; i < NUM_CORAL_CLASSES; i++) {
        NumDrawn[i] = 0;
        NumShaded[i] = 0;
      }
      ms_coverageSince = now;
    }
  }
}

/*
 * The sky and the fog are part of the light model, not a background: Coral's
 * sky is derived from the sun's altitude, so it cannot be brighter than the
 * street it lights. Called before the frame's clear; a false answer means Coral
 * is not selected and the caller keeps the timecycle's colours.
 */
bool SkyOwned(void) { return WantsWorld() && SkyPassAvailable; }

bool SkyColours(int16 *top, int16 *bottom) {
  if (!WantsWorld())
    return false;
  UpdateLighting();
  top[0] = DisplayByte(Lighting.skyTop[0]);
  top[1] = DisplayByte(Lighting.skyTop[1]);
  top[2] = DisplayByte(Lighting.skyTop[2]);
  bottom[0] = DisplayByte(Lighting.skyHorizon[0]);
  bottom[1] = DisplayByte(Lighting.skyHorizon[1]);
  bottom[2] = DisplayByte(Lighting.skyHorizon[2]);
  return true;
}

/*
 * The frame hooks. The shadow map is CoralShadow's: it draws the depth pass for
 * this camera, ends the scene camera for the length of it and begins it again,
 * and publishes the matrix and the map that the lit passes sample.
 */
void PrepareFrame(void) {
#ifdef RW_VULKAN
  // The world's atomics are not attached to Coral by the game (only LODGen
  // attaches), so on this backend the shaded pipe has to *be* the default one.
  // It is set here rather than at CreatePipes because the driver opens after
  // that call and its default pipeline replaces anything set before.
  if (worldPipe != nil && rw::engine != nil &&
      rw::engine->driver[rw::PLATFORM_VULKAN] != nil)
    rw::engine->driver[rw::PLATFORM_VULKAN]->defaultPipeline = worldPipe;
#endif
  {
    static bool once;
    if (!once) {
      once = true;
      LOGD(LOGCAT_RENDERER,
           "coral: prepare ran (coral %d, shadow %d, camera %p)\n",
           (int)Enabled, (int)CoralShadow::Enabled(), (void *)Scene.camera);
    }
  }
  if (!Enabled)
    return;
  if (DebugZeroLights) {
    // The light-ownership test: whatever the engine thinks this frame is lit
    // by, Coral must not care.
    if (pAmbient)
      pAmbient->color.red = pAmbient->color.green = pAmbient->color.blue = 0.0f;
    if (pDirect)
      pDirect->color.red = pDirect->color.green = pDirect->color.blue = 0.0f;
  }
  // Read the hour's sun before the pass. BeginFrame had no caller, so the sun
  // was read once - on the first frame, when its cached direction was still
  // zero - and the map kept that light for the whole session: at 15:00 and
  // 18:00 it still cast noon's shadow while the shading followed the clock.
  CoralShadow::BeginFrame();
  CoralShadow::RenderDepth();
  CoralShadow::BindForShading();
  UpdateLighting();
}

void FinishFrame(void) {
  if (!Enabled)
    return;
  CoralShadow::ReleaseAfterShading();
}

bool WantsWorld(void) {
  return Enabled && CustomPipes::VehiclePipeSwitch == CustomPipes::VEHICLEPIPE_CORAL;
}

rw::Texture *GetGlossTex(rw::Material *mat) {
  if (mat == nil || mat->texture == nil)
    return nil;
  // The material table's own `gloss` wins when it names one; without it the
  // dictionary keeps answering, which is what Neo's and the install's existing
  // coral.txd do.
  CustomPipes::CustomMatExt *ext = ResolveMaterial(mat);
  if (ext->haveGloss)
    return ext->glossTex;
  if (coralTxd != nil) {
    char glossname[128];
    strncpy(glossname, mat->texture->name, sizeof(glossname) - 8);
    glossname[sizeof(glossname) - 8] = '\0';
    strcat(glossname, "_gloss");
    ext->glossTex = coralTxd->find(glossname);
  }
  ext->haveGloss = true;
  return ext->glossTex;
}

// A material takes part in the lightmap term when it carries a second texture
// set and MatFX says that set is a lightmap.
bool HasLightmap(rw::Material *mat) {
  if (!LightmapEnable || mat == nil)
    return false;
  if (rw::MatFX::getEffects(mat) != rw::MatFX::DUAL)
    return false;
  rw::MatFX *matfx = rw::MatFX::get(mat);
  return matfx != nil && matfx->getDualTexture() != nil;
}

/*
 * Attaching. Every one of these is reached for three pipelines, so each asks
 * WantsWorld - Coral enabled *and* selected - and does nothing otherwise. That
 * is what keeps MatFX, Neo and Coral exclusive instead of two of them sharing
 * the same atomic.
 */
void AttachVehiclePipe(rw::Atomic *atomic) {
  if (WantsWorld())
    atomic->pipeline = vehiclePipe;
}

void AttachVehiclePipe(rw::Clump *clump) {
  if (!WantsWorld())
    return;
  FORLIST(lnk, clump->atomics)
  AttachVehiclePipe(rw::Atomic::fromClump(lnk));
}

void AttachWorldPipe(rw::Atomic *atomic) {
  if (WantsWorld())
    atomic->pipeline = worldPipe;
}

void AttachWorldPipe(rw::Clump *clump) {
  if (!WantsWorld())
    return;
  FORLIST(lnk, clump->atomics)
  AttachWorldPipe(rw::Atomic::fromClump(lnk));
}

// A prop is a simple model drawn on its own, not through the world batch: same
// shading, its own class flag so the coverage line can count it.
void AttachPropPipe(rw::Atomic *atomic) {
  if (WantsWorld())
    atomic->pipeline = propPipe;
}

void AttachPropPipe(rw::Clump *clump) {
  if (!WantsWorld())
    return;
  FORLIST(lnk, clump->atomics)
  AttachPropPipe(rw::Atomic::fromClump(lnk));
}

/*
 * Peds. Vice City's are clumps of atomics, some rigid and some skinned, and both
 * have their own normals - which is what makes a ped light properly instead of
 * keeping the stock bake. The skinned ones take the palette pipe, the rigid ones
 * the ordinary object pipe.
 */
void AttachRimPipe(rw::Atomic *atomic) {
  if (!WantsWorld())
    return;
  if (atomic->geometry != nil &&
      RpSkinGeometryGetSkin(atomic->geometry) != nil) {
    // A skinned ped only takes Coral's palette pipe where the backend has one;
    // otherwise it takes Coral's ordinary ped pipe. Leaving it on the stock
    // skin pipeline is what made "peds N (0 shaded)" true on this backend: the
    // ped is then drawn by a renderer that is not Coral at all, or by nothing.
    // The pose is bind pose until the palette pipe exists, but a ped that is in
    // the frame and shaded beats a ped that is invisible - and the coverage
    // line is only honest if it counts what can be seen.
    atomic->pipeline = pedSkinPipe != nil ? pedSkinPipe : pedPipe;
  } else
    atomic->pipeline = pedPipe;
}

void AttachRimPipe(rw::Clump *clump) {
  if (!WantsWorld())
    return;
  FORLIST(lnk, clump->atomics)
  AttachRimPipe(rw::Atomic::fromClump(lnk));
}

void Init(void) {
  RwStream *stream =
      RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, "coral/coral.txd");
  if (stream == nil) {
    // Gloss textures are optional: without the dictionary a material simply
    // has no gloss map and the shaded model carries the reflection itself.
    LOGD(LOGCAT_DEFAULT, "coral: no coral/coral.txd, gloss maps are off\n");
  } else {
    if (RwStreamFindChunk(stream, rwID_TEXDICTIONARY, nil, nil))
      coralTxd = RwTexDictionaryGtaStreamRead(stream);
    RwStreamClose(stream, nil);
  }

  LoadMaterialSurfaces();
  CoralMaterials::Init();
  CoralLights::Init();
  CoralShadow::Init();
  CreatePipes();
}

void Shutdown(void) {
  DestroyPipes();

  CoralShadow::Shutdown();

  // The material textures are Coral's own (nothing in a TXD owns them), so they
  // go last, after the material tables have no material left to answer for.
  CoralMaterials::Shutdown();

  if (coralTxd) {
    coralTxd->destroy();
    coralTxd = nil;
  }
}

void Register(void) {
  /*
   * The selector and the master switch have to be known before the first model
   * attaches a pipeline, and the settings proper are only read when the frontend
   * loads them - which is after the menu has streamed its own models. Reading
   * the two keys that decide the pipeline here is what keeps an early model from
   * keeping the stock pipeline for the rest of the session.
   */
  bool on = false;
  uint32 value = 0;
  if (ReadSettingFromFile("revc.toml", "Coral", "Enabled", &value))
    on = value != 0;
  Enabled = on;

  char name[16];
  if (ReadSettingStringFromFile("revc.toml", "Graphics", "VehiclePipeline",
                                name, sizeof(name))) {
    char *end = nil;
    long number = strtol(name, &end, 0);
    if (end != name && *end == '\0')
      CustomPipes::VehiclePipeSwitch = (int32)number;
    else if (cpstricmp(name, "neo") == 0)
      CustomPipes::VehiclePipeSwitch = CustomPipes::VEHICLEPIPE_NEO;
    else if (cpstricmp(name, "coral") == 0)
      CustomPipes::VehiclePipeSwitch = CustomPipes::VEHICLEPIPE_CORAL;
    else
      CustomPipes::VehiclePipeSwitch = CustomPipes::VEHICLEPIPE_MATFX;
  }
  if (CustomPipes::VehiclePipeSwitch == CustomPipes::VEHICLEPIPE_CORAL && !on)
    CustomPipes::VehiclePipeSwitch = CustomPipes::VEHICLEPIPE_MATFX;

#ifdef RW_OPENGL
  RegisterGL();
#endif
}

} // namespace Coral

#endif
