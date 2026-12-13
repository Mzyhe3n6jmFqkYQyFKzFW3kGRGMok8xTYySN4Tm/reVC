#ifndef __GTA_CORAL_H__
#define __GTA_CORAL_H__

#ifdef LIBRW
#ifdef EXTENDED_PIPELINES

// Coral: the shaded pipeline. Metallic/roughness shading for the world and the
// vehicles, a directional sun shadow and an HDR frame, off by default.
//
// Coral is not Neo. Neo lives in pipes.h with its own settings, its own
// shaders and its own look, and the two are never attached at the same time:
// [Graphics] VehiclePipeline selects MatFX, Neo or Coral, and the selected one
// owns every atomic. Neo's Attach* functions dispatch here when Coral is the
// selected pipeline, so the callers do not have to know there is a choice.

class CEntity;

namespace Coral {

extern bool Enabled;
extern bool SkyPassAvailable;
extern bool UsePbr;

// How much of a material's specular value becomes metalness, and the roughness
// floor per class. The game's material data has no metalness channel, so this
// is where the guess lives; a per-material entry in coral/materials.dat
// overrides both for one texture.
extern float VehicleMetalness;
extern float VehicleRoughness;
extern float WorldMetalness;
extern float WorldRoughness;

// Multiplier on the sun (the engine's directional light).
extern float SunIntensity;

// How much of the hour's ambient survives outdoors; the rest is handed to the
// sun, so a shadow costs most of the light instead of a few percent. 1.0 is
// the old ambient-heavy frame, 0.0 makes the sun the only daylight.
extern float AmbientShare;

// How much of the sky that comes down comes back up off the ground. The bounce
// is the lower half of the environment light: it is what an underside sees, and
// with the ground's own albedo on it, it is why an underside is warm while the
// pavement above it is cool. 0 flattens the ambient back to a sky-only gradient.
extern float GroundBounce;

// What the shaded model folds in instead of running as separate passes.
extern bool LightmapEnable;
extern float LightmapMult;
extern bool GlossEnable;
extern float GlossMult;

// Normal maps, from the material tables in materials/*.toml. Off is exactly the
// per-triangle derivative normal Coral has always used; the strength multiplies
// every table's own `strength`, so it is a master dial for a look pass.
extern bool NormalMaps;
extern float NormalStrength;

/*
 * The standard set, from the same tables: albedo, occlusion, roughness,
 * metalness, height and emissive. The four scalar maps arrive as one packed
 * RGBA texture (R occlusion, G roughness, B metalness, A height), which is what
 * keeps the set at one sampler; `MaterialMaps` is the master switch, and off is
 * the pipeline exactly as it was before these files: scalars only.
 *
 * `MaterialAO` is the dial the acceptance test needs: it scales how much of the
 * occlusion channel reaches the ambient, 1 as authored and 0 as if the map were
 * not there, so the same frame with AO forced to 1 is one number away.
 */
extern bool MaterialMaps;
extern float MaterialAO;

// Diagnostic: shade one term of the model instead of the whole thing. 0 off,
// 1 albedo, 2 normal, 3 sky irradiance, 4 specular, 5 prelit colour, 6 fog
// factor, 9..12 the world's terms, 13 the environment light, 14 the sky
// visibility, 15 the occlusion the ambient is multiplied by (CoralAO's term and
// the material's own channel combined). Only useful for a screenshot.
extern int32 DebugView;

// Diagnostic for the light-ownership test: forces the engine's ambient and
// directional colours to zero every frame, so a frame that changes proves the
// engine is still driving the picture.
extern int32 DebugZeroLights;

/*
 * The lights the frame is the sum of.
 *
 * Coral owns brightness: a surface is lit by the sun on its normal, the sky as
 * an ambient term, and the light records in data/lights.toml plus the map's
 * 2dfx lights. Nothing else contributes - no baked vertex colour as exposure,
 * no engine ambient, no engine directional colour. A surface no light reaches
 * is black, and that is the intended result.
 *
 * Everything the shaders need is here so a frame costs one upload.
 */
// How many lights reach the shader at once. Sixteen is what the pixel shader
// constants allow; CoralLights::Select thins a busy frame by distance.
#define CORAL_LIGHT_MAX 16

struct FrameLighting {
  float sunDir[4];     // xyz: unit vector towards the sun
  float sunColor[4];   // rgb: sunlight, already linear
  float sunCore[4];    // rgb: the disc's colour, w: its size (timecyc)
  float sunCorona[4];  // rgb: the glow's colour (timecyc)
  float skyTop[4];     // rgb: zenith radiance
  float skyHorizon[4]; // rgb: horizon radiance
  float ground[4];     // rgb: what the sky bounces off the ground
  float ambient[4];    // rgb: the hour's ambient, nearly nothing indoors
  /*
   * The ambient as two spherical harmonic bands, which is what "environment
   * light" means at this cost: ambient(n) = c0 + c1*n.y, evaluated per pixel.
   *
   * A single colour is a fill, and a fill is what the frame looked like. Two
   * bands already carry the three reads that matter: an up-facing surface sees
   * the sky (bright, cool), a wall sees half sky and half ground (mixed), and an
   * underside sees mostly the ground's bounce (dim, warm - its own albedo tints
   * it). The bands are built so the up-facing term is exactly `ambient`, so the
   * frame's exposure does not move; what moves is every surface that is not
   * pointing at the sky.
   */
  float ambientC0[4]; // rgb: the constant band
  float ambientC1[4]; // rgb: the band that follows the normal's height
  float fog[4];        // rgb: the fog's colour, the horizon's own
  // The camera the sky is drawn for: its axes and the view window, so the
  // fragment stage can turn a screen position into a direction.
  float camRight[4];
  float camUp[4];
  float camAt[4];
  float viewWindow[4]; // x, y: the frustum's half extents at z=1
  float skyParams[4];  // x daylight, y cloud cover, z time, w HDR target
  // The frame's lights, four float4 per light: position and 1/range^2, colour
  // and intensity, direction and cos(outer cone), type and the cone's slope.
  float lights[CORAL_LIGHT_MAX][16];
  int lightCount;
  float params[4];     // x daylight, y HDR target on, z shadow on, w unused
};
extern FrameLighting Lighting;
void UpdateLighting(void);

/*
 * The sky is Coral's when Coral owns the frame: the engine's clear gradient, its
 * horizon pass and its cloud sprites are not drawn, and RenderSky paints the
 * sky instead - a gradient from the hour's own colours, a sun disc and glow at
 * the same direction the world is lit from, drifting clouds and a night sky,
 * all through the same exposure as the ground. SkyOwned answers whether this
 * frame's sky is Coral's; RenderSky draws it and answers false if it could not.
 */
bool SkyOwned(void);
bool RenderSky(void);
// The coverage line for a frame that is not Coral's: how many entities per class
// the renderer was asked for and how many of their atomics reached a pipeline
// that will actually draw them. It prints from Coral::RenderSky, which runs
// whether or not Coral is enabled, and reports what the frames since the last
// report drew.
void ReportStockCoverage(void);
// The colours the caller should clear the frame with, as 8-bit display values.
bool SkyColours(int16 *top, int16 *bottom);

void Init(void);
void Shutdown(void);
void Register(void);

/*
 * Frame hooks, called from the top of the scene: PrepareFrame runs the sun
 * shadow map's depth pass for this camera, binds what the lit passes sample
 * and refreshes the frame's lighting; FinishFrame releases it. Both are
 * no-ops while Coral is off.
 */
void PrepareFrame(void);
void FinishFrame(void);

/*
 * The frame's size, as the three things that have to agree see it: the camera's
 * raster, the device's render target and the device's viewport, plus the camera's
 * view window. A frame that is submitted but never lands is usually one of these
 * disagreeing with another, and the picture cannot say which.
 */
void ProbeFrameSize(const char *where);

/*
 * One shaded draw, for the world batches that librw's pipelines do not own:
 * the new renderer's building list keeps its own instance headers, so it asks
 * Coral to set up the state for one atomic and then draws the meshes itself.
 * Begin returns false when Coral is off and the caller must use the stock
 * shader.
 */
enum {
  CORAL_DRAW_WORLD = 1,
  CORAL_DRAW_VEHICLE = 2,
  CORAL_DRAW_PED = 4,
  CORAL_DRAW_PROP = 8,
};

// Coverage: how many atomics of each class the frame drew, and how many of those
// were drawn by Coral. Indexed by CORAL_CLASS_*, reported once a second so a
// class that is silently on the stock path cannot be missed again.
enum { CORAL_CLASS_WORLD, CORAL_CLASS_VEHICLE, CORAL_CLASS_PED, CORAL_CLASS_PROP,
       CORAL_CLASS_SKY, NUM_CORAL_CLASSES };
extern int NumDrawn[NUM_CORAL_CLASSES];
extern int NumShaded[NUM_CORAL_CLASSES];
void CountDrawnEntity(CEntity *e);

/*
 * The coverage counters as a screenshot reports them. The numbers accumulate
 * since the last four-second report rather than over one frame, so the age of
 * that window is part of the answer: a shutter line that said "world 0" would
 * otherwise read as an empty frame even when the last report reset the counters
 * one millisecond earlier. `RefusedDraws` counts the draws the shaded pass
 * could not start at all, which is a different failure from "not Coral".
 */
uint32 CoverageWindowMs(void);
int RefusedDraws(void);
// The shadow caster pass's vertex ring, as the backend counts it: a pass whose
// vertices did not fit is a map drawn from the frame's geometry, not from the
// gather, and the shutter line says so beside the coverage.
int RingOverflows(void);

bool BeginAtomic(rw::Atomic *atomic, int flags, bool skinned = false);
void SetMaterialConstants(rw::Material *material, int flags);
void EndAtomic(void);

// True when the world pipe should be Coral's, which is when Coral is enabled
// and it is the selected pipeline.
bool WantsWorld(void);

/*
 * The material tables: materials/<txd>.toml, one file per texture dictionary,
 * one table per texture inside it, keyed by the texture's name. The shading
 * reads a material through these getters, which resolve the material once and
 * then keep the answer on its CustomMatExt until the tables are reloaded.
 *
 * GetMaterialSurface answers whether a table named this texture's metalness and
 * roughness; without a table line the caller keeps its class default, and
 * coral/materials.dat still overrides it as it always did.
 */
bool GetMaterialSurface(rw::Material *mat, float *metal, float *rough);

// The table's `specular`, when it names one. It replaces the material's own
// specular before the metalness/roughness guess is made, so a table can correct
// a texture the game data calls shiny but which should not be.
bool GetMaterialSpecular(rw::Material *mat, float *specular);

/*
 * The normal map, the strength it should be applied with (the table's own
 * `strength` times the global NormalStrength), the tiling it carries (the
 * table's `tiling`, two floats) and whether it is projected from world space
 * instead of riding the mesh's uv. All of the out parameters are optional.
 * Nil when the material has none, when NormalMaps is off, or when the file it
 * names is not there.
 */
rw::Texture *GetNormalTex(rw::Material *mat, float *strength, float *uvScale,
                          bool *worldProjection);

/*
 * The standard set's maps for one material, resolved from its table: one packed
 * RGBA texture (R occlusion, G roughness, B metalness, A height) plus the
 * emissive map that is not part of it. False when the table names none, which
 * is when the scalar metalness/roughness/emission are the whole answer.
 *
 * The uv, the tiling and the projection are the normal map's: a PBR set is one
 * set of maps, so they are sampled where the normal map is sampled.
 */
struct MaterialMapSet {
  rw::Texture *packed;   // R ao, G roughness, B metalness, A height
  rw::Texture *emissive; // the emission's colour, replacing the scalar
  bool ao;               // the packed texture carries the occlusion channel
  bool roughness;        // ... the roughness channel
  bool metalness;        // ... the metalness channel
  float aoStrength;      // 0..1, Coral::MaterialAO folded in
  // Where the maps are sampled: the same tiling and projection the normal map
  // uses, so a table's `tiling` / `projection` reaches a surface that has a
  // standard set and no normal map.
  float uvScale[2];
  bool worldProjection;
};
bool GetMaterialMaps(rw::Material *mat, MaterialMapSet *maps);

/*
 * The emission of an emissive material: a linear colour and the strength it is
 * multiplied by before exposure. False when the material is not emissive, which
 * is the default for a texture with no table.
 *
 * The shading side consumes this; the two backends also upload it, as
 *   D3D9: c52 = (emissive, strength, 0, 0), c53 = (r, g, b, 1)
 *   GL3:  u_emissiveParams, u_emissiveColor (the same two records)
 * so the shader change that adds the term is a read and nothing else.
 */
bool GetMaterialEmission(rw::Material *mat, float colour[3], float *strength);

/*
 * The gloss textures, from the material table's `gloss` key when it names one,
 * otherwise from coral/coral.txd: a texture called "<name>_gloss" is the baked
 * reflection of the material that uses <name>. Both are kept: Neo uses the TXD
 * form and the tables are how a single material opts out of it.
 */
extern rw::TexDictionary *coralTxd;
rw::Texture *GetGlossTex(rw::Material *mat);
bool HasLightmap(rw::Material *mat);

/*
 * The pipelines Coral builds. Created once at level load and attached by the
 * selector in pipes.cpp; destroyed with the level.
 */
void CreatePipes(void);
void DestroyPipes(void);
// The backend's shaders are registered before any of them is created, because
// a GL uniform is located by the name the registry knows.
void RegisterGL(void);
extern rw::ObjPipeline *vehiclePipe;
extern rw::ObjPipeline *worldPipe;
extern rw::ObjPipeline *propPipe;
// Peds: rigid peds take pedPipe, skinned ones pedSkinPipe. Both shade with the
// object path; the skinned one also uploads the bone palette.
extern rw::ObjPipeline *pedPipe;
extern rw::ObjPipeline *pedSkinPipe;
void AttachVehiclePipe(rw::Atomic *atomic);
void AttachVehiclePipe(rw::Clump *clump);
void AttachWorldPipe(rw::Atomic *atomic);
void AttachWorldPipe(rw::Clump *clump);
void AttachPropPipe(rw::Atomic *atomic);
void AttachPropPipe(rw::Clump *clump);
void AttachRimPipe(rw::Atomic *atomic);
void AttachRimPipe(rw::Clump *clump);

} // namespace Coral

#endif
#endif

#endif // __GTA_CORAL_H__
