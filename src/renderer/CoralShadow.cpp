#include "common.h"

#include <chrono>
#include <vector>

#include "debugmenu.h"
#include "Entity.h"
#include "FileMgr.h"
#include "Game.h"
#include "Lights.h"
#include "main.h"
#include "Ped.h"
#include "PlayerPed.h"
#include "Shadows.h"
#include "Timer.h"
#include "Timecycle.h"
#include "World.h"

#include "CoralShadow.h"

// One value straight from revc.toml, the same read the rest of the engine does
// for a setting it needs before the menu has loaded its table.
bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

namespace CoralShadow {

// 1024 over 150 m is one texel per 15 cm, an edge the eye does not see the
// stairs in; the depth range leaves room for a tower on top of the square.
static const uint32 DEFAULT_RESOLUTION = 1024;
static const uint32 DEFAULT_DISTANCE = 150;
static const uint32 MIN_RESOLUTION = 256;
static const uint32 MAX_RESOLUTION = 2048;
static const uint32 MIN_DISTANCE = 50;
static const uint32 MAX_DISTANCE = 600;

// Metres of depth bias: a constant part for the step of the stored depth and a
// slope part for a surface the sun grazes. The shader uses the same two
// numbers in the same units, so the test below checks what the shader will do.
static const float BIAS = 0.02f;
static const float SLOPE_BIAS = 0.12f;

// The stored depth is 16 bits over the whole range, so two texels of the same
// surface can differ by this much; the bias has to swallow it.
static const float DEPTH_STEPS = 65535.0f;

// librw's immediate-mode vertex buffer holds 10000 vertices per transform, and
// a batch is always whole triangles.
static const int32 MAX_BATCH = 9000;

// How many vertices one frame of the depth pass may hand to the device. The
// pass costs roughly a microsecond per thousand vertices on top of the
// per-atomic work, so this is the frame's ceiling: 120k keeps it near a
// millisecond and drops the farthest casters when a mod's map asks for more.
static const int32 MAX_PASS_VERTICES = 120000;

struct Light {
  CVector at;    // the direction the light travels
  CVector right; // the axes of the map's own image plane
  CVector up;
  CVector eye; // where the light camera stands
  float halfSize;
  float depth;    // metres along `at`, from the eye
  float eyeAlong; // dot(eye, at), the zero of the depth
  float vSign;    // which way the raster's v axis runs, per backend
  float matrix[16];
};

static bool ms_settingsRead;
static bool ms_enabled; // the switch: [Coral] Shadow, or the menu row
static uint32 ms_resolution = DEFAULT_RESOLUTION;
static uint32 ms_distance = DEFAULT_DISTANCE;

static RwCamera *ms_camera;
static RwTexture *ms_texture;

static bool ms_rendered;   // the depth pass ran for this frame
static bool ms_probe;      // [Debug] ShadowProbe: log what reached the map
static float ms_boundFlag; // texelSize[3] as the last bind published it
static Constants ms_constants;

// This frame's sun, straight out of CTimeCycle.
static CVector ms_sunDir;    // towards the sun
static CVector ms_sunColour; // the directional light's colour
static float ms_sunStrength; // 0..1, the alpha the engine gives its own shadows

// The light of the pass, rebuilt every RenderDepth.
static Light ms_light;
static CVector ms_cachedCell; // the cell the cached map was built for
static bool ms_haveCell;
static int32 ms_framesInCell;   // frames since the cell changed
static int32 ms_cachedAtomics;  // casters the cached map was built from
static int32 ms_cachedVertices; // vertices the cached map was built from

// The batch the pass draws through and the scratch the transform needs. Static
// because the pass is single threaded and runs once a frame.
static RwIm3DVertex ms_batch[MAX_BATCH];
static int32 ms_batchCount;
static std::vector<RwV3d> ms_world; // one atomic's vertices, in world space
static std::vector<RwMatrix> ms_bones;

// What the last pass cost and what it drew. The vertex budget is the frame
// time's ceiling: past it a caster is dropped, because a shadow map that costs
// a millisecond is worth a distant roof that is missing from its edge.
static int32 ms_passVertices;
static int32 ms_passAtomics;
static int32 ms_passMicros;
static int32 ms_droppedVertices;
static int32 ms_vehiclesSeen, ms_vehiclesEmitted, ms_vehiclesDropped;
static int32 ms_bigBuildings; // big buildings in the list this pass
static int32 ms_bigDrawn;     // ... and how many of them were drawn
static int32 ms_cacheHits;    // frames that reused the previous map
static int32 ms_cacheMisses;  // frames that rebuilt it
static uint32 ms_lastBuild;   // when the map was last rebuilt, ms
static uint32 ms_lastRate;    // when the hit/miss line was last printed

// The map only changes when the light does: the sun moves about a degree a
// minute and the area is snapped to whole texels, so at a standing camera the
// pass is redone once and then skipped.
static Light ms_cachedLight;
static bool ms_cached;

// Who the pass drew, biggest first: the answer to "did the hotel make it in".
static const char *ms_currentName;
struct BigCaster {
  const char *name;
  int32 vertices;
};
static BigCaster ms_biggest[6];

//
// Settings
//

static void ReadSettings(void) {
  if (ms_settingsRead)
    return;
  ms_settingsRead = true;

  uint32 value;
  if (ReadSettingFromFile("revc.toml", "Coral", "Shadow", &value))
    ms_enabled = value != 0;
  if (ReadSettingFromFile("revc.toml", "Coral", "ShadowResolution", &value))
    ms_resolution = Clamp(value, MIN_RESOLUTION, MAX_RESOLUTION);
  if (ReadSettingFromFile("revc.toml", "Coral", "ShadowDistance", &value))
    ms_distance = Clamp(value, MIN_DISTANCE, MAX_DISTANCE);
  if (ReadSettingFromFile("revc.toml", "Debug", "ShadowProbe", &value))
    ms_probe = value != 0;

  if (ms_probe)
    LOGD(LOGCAT_RENDERER,
         "coral shadow: built %s %s in %s shadow %d probe %d resolution %u "
         "distance %u\n",
         __DATE__, __TIME__, CFileMgr::GetRootDirName(), ms_enabled ? 1 : 0,
         ms_probe ? 1 : 0, (uint32)ms_resolution, (uint32)ms_distance);
}

// A raster size the device will take: a power of two inside the range.
static uint32 RasterSize(void) {
  uint32 size = MIN_RESOLUTION;
  while (size < ms_resolution && size < MAX_RESOLUTION)
    size <<= 1;
  return size;
}

//
// The maths
//
// Everything a shader needs to know is in Light::matrix: three rows that turn a
// world position into a texture coordinate and a linear depth. The depth pass
// rasterises through the same numbers, so what a sampler compares against is
// what was written, and SelfTest can run the whole thing without a device.
//

// The sun's direction becomes a light the map can be rendered from. False when
// there is no shadow to cast: a sun at or under the horizon, or one travelling
// level, lights nothing this pass.
static bool BuildLight(const CVector &centre, const CVector &toSun,
                       float halfSize, float depth, uint32 resolution,
                       Light &light) {
  if (toSun.MagnitudeSqr() < 0.5f)
    return false;
  // The sun moves about a quarter of a degree a minute and the map does not
  // need finer than a texel, so snapping the direction is what lets a standing
  // camera keep its map instead of repainting 120k vertices every frame while
  // the sun creeps. ~0.11 degrees.
  static const float SUN_STEP = 0.002f;
  CVector sun = toSun;
  sun.x = Floor(sun.x / SUN_STEP + 0.5f) * SUN_STEP;
  sun.y = Floor(sun.y / SUN_STEP + 0.5f) * SUN_STEP;
  sun.z = Floor(sun.z / SUN_STEP + 0.5f) * SUN_STEP;
  light.at = -sun;
  light.at.Normalise();
  if (light.at.z > -0.02f)
    return false;

  // The image plane's axes. This world's up is z, but a light coming straight
  // down is parallel to it, and then a different reference is needed.
  CVector reference = Abs(light.at.z) > 0.9f ? CVector(0.0f, 1.0f, 0.0f)
                                             : CVector(0.0f, 0.0f, 1.0f);
  light.right = CrossProduct(light.at, reference);
  light.right.Normalise();
  light.up = CrossProduct(light.right, light.at);
  light.up.Normalise();

  light.halfSize = halfSize;
  light.depth = depth;

  // Snap the centre to a whole texel: the map then stands still in the world as
  // the camera walks, instead of every edge crawling by a fraction of a texel
  // each frame.
  float texel = 2.0f * halfSize / (float)resolution;
  float alongRight = DotProduct(centre, light.right);
  float alongUp = DotProduct(centre, light.up);
  CVector snapped =
      centre +
      light.right * (Floor(alongRight / texel + 0.5f) * texel - alongRight) +
      light.up * (Floor(alongUp / texel + 0.5f) * texel - alongUp);
  light.eye = snapped - light.at * (depth * 0.5f);
  light.eyeAlong = DotProduct(light.eye, light.at);

  // Which way the raster's v axis runs, measured rather than assumed: with the
  // probe on, a point on the street compares its own depth against the stored
  // one and the matching variant says whether v has to be flipped. On D3D9 in
  // this engine it does - row 0 is the world's up - and GL3 renders the other
  // way round, which is the same reason the engine's GLSL flips v when it
  // samples a camera texture. Either way the sign lives here, once, so no
  // shader has to know which backend built the texture.
#ifdef RW_GL3
  light.vSign = -1.0f;
#else
  light.vSign = 1.0f;
#endif

  float invSpan = 1.0f / (2.0f * halfSize);
  float invDepth = 1.0f / depth;
  float *m = light.matrix;

  m[0] = light.right.x * invSpan;
  m[1] = light.right.y * invSpan;
  m[2] = light.right.z * invSpan;
  m[3] = 0.5f - DotProduct(light.eye, light.right) * invSpan;

  m[4] = light.up.x * light.vSign * invSpan;
  m[5] = light.up.y * light.vSign * invSpan;
  m[6] = light.up.z * light.vSign * invSpan;
  m[7] = 0.5f - light.vSign * DotProduct(light.eye, light.up) * invSpan;

  m[8] = light.at.x * invDepth;
  m[9] = light.at.y * invDepth;
  m[10] = light.at.z * invDepth;
  m[11] = -light.eyeAlong * invDepth;

  m[12] = 0.0f;
  m[13] = 0.0f;
  m[14] = 0.0f;
  m[15] = 1.0f;
  return true;
}

static void Project(const Light &light, const CVector &p, float *u, float *v,
                    float *d) {
  const float *m = light.matrix;
  *u = m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3];
  *v = m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7];
  *d = m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11];
}

// The way back: a texture coordinate plus the depth along the light axis is a
// world position again, which is what makes the matrix checkable.
static CVector Unproject(const Light &light, float u, float v, float d) {
  float alongRight =
      (u - 0.5f) * 2.0f * light.halfSize + DotProduct(light.eye, light.right);
  float alongUp = (v - 0.5f) * 2.0f * light.halfSize / light.vSign +
                  DotProduct(light.eye, light.up);
  float alongAt = d * light.depth + light.eyeAlong;
  return light.right * alongRight + light.up * alongUp + light.at * alongAt;
}

// The stored depth of one texel, as the shader decodes it: red is the high byte
// and green the low one.
static float DecodeDepth(uint16 texel) { return (float)texel / DEPTH_STEPS; }

static uint16 QuantiseDepth(float d) {
  if (d < 0.0f)
    d = 0.0f;
  if (d > 1.0f)
    d = 1.0f;
  return (uint16)(d * DEPTH_STEPS + 0.5f);
}

// The factor the shader computes, step for step, so the test and the probe
// measure the picture and not a neighbour of it: the same one-and-a-half-texel
// step along the normal, the same bias, and the same rotated 12-tap ring. `n`
// is the receiver's normal; the bias grows with the angle between it and the
// sun. The two bias numbers are arguments because the pass derives them from
// the texel size every frame, so the shader's values are not constants.
static float ShadowFactor(const Light &light, const uint16 *map, uint32 res,
                          const CVector &p, const CVector &n,
                          float biasConstant, float slopeBias) {
  // One and a half texels along the normal, before the projection: the shader
  // moves the sample point, it does not bias the depth for this.
  float texelWorld = 2.0f * light.halfSize / (float)res;
  CVector offset = p + n * (texelWorld * 1.5f);

  float u, v, d;
  Project(light, offset, &u, &v, &d);
  if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f || d < 0.0f || d > 1.0f)
    return 1.0f; // outside the map nothing is known, so nothing is taken away

  float cosSun = Clamp(-DotProduct(n, light.at), 0.0f, 1.0f);
  float bias = (biasConstant + slopeBias * (1.0f - cosSun)) / light.depth;
  float depth = d - bias;

  // The shader's own hash, on the same coordinate, so a probe reading and the
  // pixel at that place turn the ring by the same angle.
  static const float TWO_PI = 6.2831853f;
  float hash = Sin(u * 12.9898f + v * 78.233f) * 43758.5453f;
  hash -= Floor(hash);
  float angle0 = hash * TWO_PI;

  float invRes = 1.0f / (float)res;
  int32 lit = 0;
  for (int32 i = 0; i < 12; i++) {
    float a = (float)i / 12.0f * TWO_PI + angle0;
    float su = u + Cos(a) * 1.5f * invRes;
    float sv = v + Sin(a) * 1.5f * invRes;
    int32 tx = Clamp((int32)(su * res), 0, (int32)res - 1);
    int32 ty = Clamp((int32)(sv * res), 0, (int32)res - 1);
    float stored = DecodeDepth(map[ty * res + tx]);
    lit += depth > stored ? 0 : 1;
  }
  return (float)lit / 12.0f;
}

//
// The resources
//

static void DestroyResources(void) {
  if (ms_camera != nil) {
    RwRaster *z = RwCameraGetZRaster(ms_camera);
    RwRaster *colour = RwCameraGetRaster(ms_camera);
    RwFrame *frame = RwCameraGetFrame(ms_camera);

    if (z != nil)
      RwCameraSetZRaster(ms_camera, nil);
    if (colour != nil)
      RwCameraSetRaster(ms_camera, nil);
    if (frame != nil) {
      RwCameraSetFrame(ms_camera, nil);
      RwFrameDestroy(frame);
    }
    if (ms_texture != nil) {
      RwTextureSetRaster(ms_texture, nil);
      RwTextureDestroy(ms_texture);
      ms_texture = nil;
    }
    if (colour != nil)
      RwRasterDestroy(colour);
    if (z != nil)
      RwRasterDestroy(z);

    RwCameraDestroy(ms_camera);
    ms_camera = nil;
  }

  ms_rendered = false;
  ms_cached = false;
}

static bool EnsureResources(void) {
  if (ms_camera != nil)
    return true;

  uint32 size = RasterSize();

  RwCamera *camera = RwCameraCreate();
  if (camera == nil)
    return false;
  RwFrame *frame = RwFrameCreate();
  if (frame == nil) {
    RwCameraDestroy(camera);
    return false;
  }
  RwCameraSetFrame(camera, frame);

  RwRaster *z = RwRasterCreate(size, size, 0, rwRASTERTYPEZBUFFER);
  RwRaster *colour = RwRasterCreate(
      size, size, 0, rwRASTERTYPECAMERATEXTURE | rwRASTERFORMAT8888);
  RwTexture *texture = colour != nil ? RwTextureCreate(colour) : nil;
  if (z == nil || colour == nil || texture == nil) {
    if (texture != nil)
      RwTextureDestroy(texture);
    if (colour != nil)
      RwRasterDestroy(colour);
    if (z != nil)
      RwRasterDestroy(z);
    RwCameraSetFrame(camera, nil);
    RwFrameDestroy(frame);
    RwCameraDestroy(camera);
    return false;
  }

  RwCameraSetZRaster(camera, z);
  RwCameraSetRaster(camera, colour);
  RwCameraSetProjection(camera, rwPARALLEL);

  RwTextureSetAddressing(texture, rwTEXTUREADDRESSCLAMP);
  // Depth is packed into the channels, so a filtered tap would average two
  // depths into a third that belongs to neither: nearest is part of the
  // encoding, not a quality choice. The 3x3 PCF takes its nine taps itself.
  RwTextureSetFilterMode(texture, rwFILTERNEAREST);

  ms_camera = camera;
  ms_texture = texture;

  ms_constants.texelSize[0] = 1.0f / (float)size;
  ms_constants.texelSize[1] = 1.0f / (float)size;
  ms_constants.texelSize[2] = (float)size;
  ms_constants.texelSize[3] = 0.0f;
  ms_constants.bias[0] = BIAS;
  ms_constants.bias[1] = SLOPE_BIAS;
  ms_rendered = false;
  return true;
}

//
// The depth pass
//

static void FlushBatch(void) {
  if (ms_batchCount == 0)
    return;
  if (RwIm3DTransform(ms_batch, ms_batchCount, nil,
                      rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA) != nil) {
    // Indexed, because the compatibility layer declares the plain primitive
    // call but only implements this one.
    static uint16 indices[MAX_BATCH];
    static bool indicesReady;
    if (!indicesReady) {
      for (int32 i = 0; i < MAX_BATCH; i++)
        indices[i] = (uint16)i;
      indicesReady = true;
    }
    RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, indices, ms_batchCount);
    RwIm3DEnd();
  }
  ms_batchCount = 0;
}

static void PushVertex(const CVector &p) {
  float d = (DotProduct(p, ms_light.at) - ms_light.eyeAlong) / ms_light.depth;
  uint16 q = QuantiseDepth(d);

  RwIm3DVertexSetPos(&ms_batch[ms_batchCount], p.x, p.y, p.z);
  RwIm3DVertexSetRGBA(&ms_batch[ms_batchCount], (uint8)(q >> 8),
                      (uint8)(q & 0xFF), 0, 255);
  ms_batchCount++;
}

static void PushTriangle(int32 a, int32 b, int32 c) {
  if (ms_batchCount + 3 > MAX_BATCH)
    FlushBatch();
  ms_passVertices += 3;
  PushVertex(CVector(ms_world[a].x, ms_world[a].y, ms_world[a].z));
  PushVertex(CVector(ms_world[b].x, ms_world[b].y, ms_world[b].z));
  PushVertex(CVector(ms_world[c].x, ms_world[c].y, ms_world[c].z));
}

// The RenderWare matrix product, kept here because the compatibility layer
// declares RwMatrixMultiply but nothing implements it: the rows are the axes,
// and the second matrix's origin is added last, which is what makes
// `a * b` mean "a, then b".
static void MultiplyMatrices(RwMatrix *out, const RwMatrix *a,
                             const RwMatrix *b) {
  RwMatrix result;
  result.right.x =
      a->right.x * b->right.x + a->right.y * b->up.x + a->right.z * b->at.x;
  result.right.y =
      a->right.x * b->right.y + a->right.y * b->up.y + a->right.z * b->at.y;
  result.right.z =
      a->right.x * b->right.z + a->right.y * b->up.z + a->right.z * b->at.z;
  result.up.x = a->up.x * b->right.x + a->up.y * b->up.x + a->up.z * b->at.x;
  result.up.y = a->up.x * b->right.y + a->up.y * b->up.y + a->up.z * b->at.y;
  result.up.z = a->up.x * b->right.z + a->up.y * b->up.z + a->up.z * b->at.z;
  result.at.x = a->at.x * b->right.x + a->at.y * b->up.x + a->at.z * b->at.x;
  result.at.y = a->at.x * b->right.y + a->at.y * b->up.y + a->at.z * b->at.y;
  result.at.z = a->at.x * b->right.z + a->at.y * b->up.z + a->at.z * b->at.z;
  result.pos.x = a->pos.x * b->right.x + a->pos.y * b->up.x +
                 a->pos.z * b->at.x + b->pos.x;
  result.pos.y = a->pos.x * b->right.y + a->pos.y * b->up.y +
                 a->pos.z * b->at.y + b->pos.y;
  result.pos.z = a->pos.x * b->right.z + a->pos.y * b->up.z +
                 a->pos.z * b->at.z + b->pos.z;
  result.flags = 0;
  *out = result;
}

// A skinned atomic's vertices are in the bind pose until the bone matrices are
// applied, and the raster is built from the vertices, not from the draw the
// pipelines make of them. Repeat what the skinning shader does, so a ped's
// shadow has the pose it is standing in.
static const RwMatrix *BuildBones(RpAtomic *atomic, RpSkin *skin,
                                  RwMatrix *ltm) {
  RpHAnimHierarchy *hier = RpSkinAtomicGetHAnimHierarchy(atomic);
  if (hier == nil)
    return nil;

  uint32 numBones = RpSkinGetNumBones(skin);
  if (numBones == 0 || numBones > (uint32)hier->numNodes)
    return nil;

  const RwMatrix *bind = RpSkinGetSkinToBoneMatrices(skin);
  if (bind == nil)
    return nil;

  RwMatrix *hierMatrices = RpHAnimHierarchyGetMatrixArray(hier);
  if (hierMatrices == nil)
    return nil;

  ms_bones.resize(numBones);
  bool local = (hier->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) != 0;
  RwMatrix invAtomic;
  if (!local)
    RwMatrixInvert(&invAtomic, ltm);

  for (uint32 i = 0; i < numBones; i++) {
    // The bind matrices come out of the file with whatever was in the flags
    // field; the arithmetic below does not use it, but keep it clean.
    RwMatrix bone = bind[i];
    bone.flags = 0;
    if (local) {
      MultiplyMatrices(&ms_bones[i], &bone, &hierMatrices[i]);
    } else {
      RwMatrix inAtomicSpace;
      MultiplyMatrices(&inAtomicSpace, &hierMatrices[i], &invAtomic);
      MultiplyMatrices(&ms_bones[i], &bone, &inAtomicSpace);
    }
  }
  return ms_bones.empty() ? nil : &ms_bones[0];
}

// Is any of this atomic inside the box the map covers? The pass pays for every
// vertex it hands to the immediate-mode path, and most of a 137 m gather lies
// outside a 75 m box when the sun is low, so it is worth a sphere test first.
static bool CasterVisible(RwMatrix *ltm, RwSphere *sphere) {
  if (sphere == nil)
    return true;
  RwV3d centre;
  RwV3dTransformPoints(&centre, &sphere->center, 1, ltm);
  float sx = ltm->right.x, sy = ltm->right.y, sz = ltm->right.z;
  float scale = Sqrt(sx * sx + sy * sy + sz * sz);
  float radius = sphere->radius * (scale > 1e-4f ? scale : 1.0f);

  CVector c(centre.x, centre.y, centre.z);
  float alongRight =
      DotProduct(c, ms_light.right) - DotProduct(ms_light.eye, ms_light.right);
  float alongUp =
      DotProduct(c, ms_light.up) - DotProduct(ms_light.eye, ms_light.up);
  float alongAt = DotProduct(c, ms_light.at) - ms_light.eyeAlong;

  float limit = ms_light.halfSize + radius;
  if (Abs(alongRight) > limit || Abs(alongUp) > limit)
    return false;
  return alongAt > -radius && alongAt < ms_light.depth + radius;
}

// 76 models in the shipped map data exist only to be a fake shadow: a flat dark
// quad laid on the ground under a tree, a fence or a wall, named
// "<something>shad<digit>" (51 of them "treeshad*"). They are ordinary map
// objects, so no shadow code draws them - the world renderer does - and the
// only way to switch them off is to skip them by name. The answer is cached per
// model index because the name test is a string search.
// The name is necessary, the geometry decides: a shadow quad is a flat slab,
// and the collision box under a tree belongs to the tree (23 m), not to the
// quad. The state per model index is -1 unknown, 0 not named, 1 hidden (flat
// geometry), 2 named but no geometry seen yet, 3 named but the geometry is too
// tall.
static const float SHADOW_QUAD_HEIGHT = 0.5f;
static std::vector<int8> ms_modelState;
static int32 ms_quadsHidden;
static int32 ms_quadsRejected;

static int8 &ModelState(int32 modelIndex) {
  if (ms_modelState.empty())
    ms_modelState.assign(MODELINFOSIZE, -1);
  return ms_modelState[modelIndex];
}

static const char *ModelName(int32 modelIndex) {
  CBaseModelInfo *info = CModelInfo::GetModelInfo(modelIndex);
  return info != nil ? info->GetModelName() : nil;
}

static bool NameSaysShadow(const char *name) {
  if (name == nil)
    return false;
  for (const char *p = name; *p != 0; p++)
    if (tolower((unsigned char)p[0]) == 's' &&
        tolower((unsigned char)p[1]) == 'h' &&
        tolower((unsigned char)p[2]) == 'a' &&
        tolower((unsigned char)p[3]) == 'd' && p[4] != 0)
      return true;
  return false;
}

// The height of the model's own geometry along z: a flat quad is a few
// centimetres, a real object is metres. The collision box cannot answer this.
static bool GeometryHeight(RpAtomic *atomic, float *height) {
  if (atomic == nil)
    return false;
  RpGeometry *geo = RpAtomicGetGeometry(atomic);
  if (geo == nil)
    return false;
  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  if (morph == nil)
    return false;
  RwV3d *vertices = RpMorphTargetGetVertices(morph);
  int32 count = RpGeometryGetNumVertices(geo);
  if (vertices == nil || count <= 0)
    return false;
  float lo = vertices[0].z;
  float hi = vertices[0].z;
  for (int32 i = 1; i < count; i++) {
    if (vertices[i].z < lo)
      lo = vertices[i].z;
    if (vertices[i].z > hi)
      hi = vertices[i].z;
  }
  *height = hi - lo;
  return true;
}

bool HidesAtomic(RpAtomic *atomic, int32 modelIndex) {
  if (modelIndex < 0 || modelIndex >= MODELINFOSIZE)
    return false;

  int8 &state = ModelState(modelIndex);
  if (state == 0 || state == 1 || state == 3)
    return state == 1;

  const char *name = ModelName(modelIndex);
  if (state < 0) {
    if (!NameSaysShadow(name)) {
      state = 0;
      return false;
    }
    state = 2;
  }

  float height;
  if (!GeometryHeight(atomic, &height))
    return true; // no geometry yet: hidden, and asked again when it is drawn

  if (height <= SHADOW_QUAD_HEIGHT) {
    state = 1;
    ms_quadsHidden++;
    LOGD(LOGCAT_RENDERER,
         "coral shadow: \"%s\" is a shadow quad (%.2f m thick)", name, height);
  } else {
    state = 3;
    ms_quadsRejected++;
    LOGD(LOGCAT_RENDERER,
         "coral shadow: \"%s\" looks like a shadow but is %.1f m tall, kept",
         name, height);
  }
  return state == 1;
}

bool HidesModel(int32 modelIndex) { return HidesAtomic(nil, modelIndex); }

// How many models the geometry test hid, still waits for its geometry, and
// rejected: the audit line's numbers.
void QuadModelCounts(int32 *hidden, int32 *pending, int32 *rejected) {
  *hidden = *pending = *rejected = 0;
  for (size_t i = 0; i < ms_modelState.size(); i++) {
    if (ms_modelState[i] == 1)
      (*hidden)++;
    else if (ms_modelState[i] == 2)
      (*pending)++;
    else if (ms_modelState[i] == 3)
      (*rejected)++;
  }
}

static void RecordCaster(const char *name, int32 vertices) {
  if (name == nil)
    return;
  for (int32 i = 0; i < 6; i++) {
    if (vertices > ms_biggest[i].vertices) {
      for (int32 j = 5; j > i; j--)
        ms_biggest[j] = ms_biggest[j - 1];
      ms_biggest[i].name = name;
      ms_biggest[i].vertices = vertices;
      return;
    }
  }
}

static void EmitAtomic(RpAtomic *atomic) {
  if (atomic == nil)
    return;
  if (ms_passVertices >= MAX_PASS_VERTICES)
    return; // the frame's budget is spent
  RpGeometry *geo = RpAtomicGetGeometry(atomic);
  if (geo == nil)
    return;
  if (RpGeometryGetFlags(geo) & rpGEOMETRYNATIVE)
    return; // the vertices are not in memory to read

  int32 numVertices = RpGeometryGetNumVertices(geo);
  int32 numTriangles = RpGeometryGetNumTriangles(geo);
  if (numVertices <= 0 || numTriangles <= 0)
    return;

  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *vertices = morph != nil ? RpMorphTargetGetVertices(morph) : nil;
  RpTriangle *triangles = RpGeometryGetTriangles(geo);
  if (vertices == nil || triangles == nil)
    return;

  RwMatrix *ltm = RwFrameGetLTM(RpAtomicGetFrame(atomic));
  if (ltm == nil)
    return;

  RwSphere *sphere = RpAtomicGetBoundingSphere(atomic);
  if (!CasterVisible(ltm, sphere))
    return;

  ms_passAtomics++;

  RpSkin *skin = RpSkinGeometryGetSkin(geo);
  const RwMatrix *bones = nil;
  const RwMatrixWeights *weights = nil;
  const uint8 *indices = nil;
  if (skin != nil) {
    bones = BuildBones(atomic, skin, ltm);
    if (bones != nil) {
      weights = RpSkinGetVertexBoneWeights(skin);
      indices = (const uint8 *)RpSkinGetVertexBoneIndices(skin);
      if (weights == nil || indices == nil)
        bones = nil;
    }
  }

  ms_world.resize(numVertices);
  for (int32 v = 0; v < numVertices; v++) {
    RwV3d p = vertices[v];
    if (bones != nil) {
      const RwMatrixWeights &w = weights[v];
      const uint8 *bone = indices + v * 4;
      RwV3d skinned = {0.0f, 0.0f, 0.0f};
      float w0[4] = {w.w0, w.w1, w.w2, w.w3};
      for (int32 k = 0; k < 4; k++) {
        if (w0[k] == 0.0f)
          continue;
        RwV3d t;
        RwV3dTransformPoints(&t, &p, 1, &bones[bone[k]]);
        skinned.x += t.x * w0[k];
        skinned.y += t.y * w0[k];
        skinned.z += t.z * w0[k];
      }
      p = skinned;
    }
    RwV3dTransformPoints(&ms_world[v], &p, 1, ltm);
  }

  // The frame's vertex budget: draw what fits, count what does not.
  int32 budget = MAX_PASS_VERTICES - ms_passVertices;
  int32 tris = numTriangles;
  if (tris * 3 > budget) {
    tris = budget > 0 ? budget / 3 : 0;
    ms_droppedVertices += (numTriangles - tris) * 3;
  }
  if (tris <= 0)
    return;
  RecordCaster(ms_currentName, tris * 3);

  for (int32 t = 0; t < tris; t++) {
    const RpTriangle &tri = triangles[t];
    if (tri.v[0] >= numVertices || tri.v[1] >= numVertices ||
        tri.v[2] >= numVertices)
      continue;
    PushTriangle(tri.v[0], tri.v[1], tri.v[2]);
  }
}

static RpAtomic *EmitAtomicCB(RpAtomic *atomic, void *data) {
  EmitAtomic(atomic);
  return atomic;
}

// One entity of the world, whether or not the frame's own draw reaches it: a
// body outside the camera still puts a shadow inside it when the sun is low.
static void DrawEntity(CEntity *ent, const CVector &centre, float reach) {
  if (ent == nil || ent->m_rwObject == nil)
    return;
  if (!ent->IsBuilding() && !ent->IsVehicle() && !ent->IsPed() &&
      !ent->IsObject())
    return;
  if (HidesModel(ent->GetModelIndex()))
    return; // a fake shadow quad is not a caster

  // The map only covers `reach` around the camera, and a model's own size is
  // the margin that decides whether it can reach into it.
  float radius = 0.0f;
  CBaseModelInfo *info = CModelInfo::GetModelInfo(ent->GetModelIndex());
  CColModel *col = info != nil ? info->GetColModel() : nil;
  if (col != nil)
    radius = col->boundingSphere.radius;
  // A big building's coll model is coarse or missing and its origin is one
  // corner of it, so the margin cannot come from the model: give the big list a
  // floor of its own so a hotel still casts.
  if (ent->bIsBIGBuilding && radius < 80.0f)
    radius = 80.0f;
  float dx = ent->GetPosition().x - centre.x;
  float dy = ent->GetPosition().y - centre.y;
  float limit = reach + radius;
  if (dx * dx + dy * dy > limit * limit)
    return;

  uint32 type = RwObjectGetType(ent->m_rwObject);
  ms_currentName = info != nil ? info->GetModelName() : nil;
  bool vehicle = ent->IsVehicle();
  int32 before = ms_passVertices;
  if (type == rpCLUMP)
    RpClumpForAllAtomics(ent->GetClump(), EmitAtomicCB, nil);
  else if (type == rpATOMIC)
    EmitAtomic(ent->GetAtomic());
  if (vehicle) {
    ms_vehiclesSeen++;
    if (ms_passVertices > before)
      ms_vehiclesEmitted++;
    else
      ms_vehiclesDropped++;
  }
}

// The world's bodies, taken from the sector lists the renderer scans and from
// the big buildings, which live in their own lists. The generated far field is
// not here: those chunks are not entities and the map does not need them.
static void GatherEntities(const CVector &centre, float reach) {
  float span = reach;

  int32 x0 = CWorld::GetSectorIndexX(centre.x - span);
  int32 x1 = CWorld::GetSectorIndexX(centre.x + span);
  int32 y0 = CWorld::GetSectorIndexY(centre.y - span);
  int32 y1 = CWorld::GetSectorIndexY(centre.y + span);

  for (int32 y = y0; y <= y1; y++) {
    for (int32 x = x0; x <= x1; x++) {
      CSector *sector = CWorld::FindSector(x, y);
      if (sector == nil)
        continue;
      // Every second list is the overlap list of the one before it, and an
      // entity that spans two sectors is in both. The reach above is larger
      // than the map, so an entity whose centre has not been reached yet
      // cannot put a shadow inside it: walking the plain lists visits every
      // entity once.
      for (int32 list = 0; list < NUMSECTORENTITYLISTS; list += 2) {
        for (CPtrNode *node = sector->m_lists[list].first; node != nil;
             node = node->next)
          DrawEntity((CEntity *)node->item, centre, reach);
      }
    }
  }

  for (int32 level = 0; level < NUM_LEVELS; level++) {
    for (CPtrNode *node = CWorld::GetBigBuildingList((eLevelName)level).first;
         node != nil; node = node->next) {
      int32 before = ms_passVertices;
      DrawEntity((CEntity *)node->item, centre, reach);
      ms_bigBuildings++;
      if (ms_passVertices > before)
        ms_bigDrawn++;
    }
  }
}

static void PlaceCamera(const Light &light) {
  RwFrame *frame = RwCameraGetFrame(ms_camera);
  RwMatrix *matrix = RwFrameGetMatrix(frame);

  matrix->right.x = light.right.x;
  matrix->right.y = light.right.y;
  matrix->right.z = light.right.z;
  matrix->up.x = light.up.x;
  matrix->up.y = light.up.y;
  matrix->up.z = light.up.z;
  matrix->at.x = light.at.x;
  matrix->at.y = light.at.y;
  matrix->at.z = light.at.z;
  matrix->pos.x = light.eye.x;
  matrix->pos.y = light.eye.y;
  matrix->pos.z = light.eye.z;
  RwMatrixUpdate(matrix);
  RwFrameUpdateObjects(frame);

  RwV2d window;
  window.x = light.halfSize;
  window.y = light.halfSize;
  RwCameraSetViewWindow(ms_camera, &window);
  RwCameraSetNearClipPlane(ms_camera, 0.05f);
  RwCameraSetFarClipPlane(ms_camera, light.depth);
}

// What the depth pass changes, and what it puts back: the world's own draw
// resumes right after it.
struct PassState {
  bool zTest;
  bool zWrite;
  bool vertexAlpha;
  bool fog;
  RwBlendFunction srcBlend;
  RwBlendFunction destBlend;
  RwCullMode cullMode;
  RwShadeMode shadeMode;
  RwRaster *texture;
};

static void SaveState(PassState &state) {
  // The scalar states are read back as a 32-bit value and the texture as a
  // pointer, which is why the two locals are not one.
  uint32 value = 0;
  RwRenderStateGet(rwRENDERSTATEZTESTENABLE, &value);
  state.zTest = value != 0;
  RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &value);
  state.zWrite = value != 0;
  RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &value);
  state.vertexAlpha = value != 0;
  RwRenderStateGet(rwRENDERSTATEFOGENABLE, &value);
  state.fog = value != 0;
  RwRenderStateGet(rwRENDERSTATESRCBLEND, &value);
  state.srcBlend = (RwBlendFunction)value;
  RwRenderStateGet(rwRENDERSTATEDESTBLEND, &value);
  state.destBlend = (RwBlendFunction)value;
  RwRenderStateGet(rwRENDERSTATECULLMODE, &value);
  state.cullMode = (RwCullMode)value;
  RwRenderStateGet(rwRENDERSTATESHADEMODE, &value);
  state.shadeMode = (RwShadeMode)value;

  void *texture = nil;
  RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &texture);
  state.texture = (RwRaster *)texture;
}

static void RestoreState(const PassState &state) {
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)(uintptr)state.zTest);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)(uintptr)state.zWrite);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE,
                   (void *)(uintptr)state.vertexAlpha);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)(uintptr)state.fog);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)(uintptr)state.srcBlend);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)(uintptr)state.destBlend);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)(uintptr)state.cullMode);
  RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)(uintptr)state.shadeMode);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, state.texture);
}

static void SetPassState(void) {
  // No texture, no blending, no fog: the only thing that reaches the raster is
  // the vertex colour, which carries the depth, and the z-test decides which
  // surface's depth that is.
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)nil);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);
  RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
  RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEGOURAUD);
}

/*
 * What actually reached the map, for the frame that just rendered it. A black
 * world is either a map that was never written or a shader that reads it
 * wrongly, and this says which: the clear value, how much of the raster holds
 * geometry, the span of stored depths, and the stored depth at a few known
 * places, next to the depth a receiver there would be compared against.
 *
 * [Debug] ShadowProbe = 1. Throttled, because reading a render target back
 * costs a copy of the whole surface.
 */
static void Probe(const CVector &centre) {
  if (!ms_probe || ms_camera == nil)
    return;
  static uint32 last;
  uint32 now = CTimer::GetTimeInMilliseconds();
  if (now - last < 500)
    return;
  last = now;

  RwRaster *raster = RwCameraGetRaster(ms_camera);
  if (raster == nil)
    return;
  int32 size = RwRasterGetWidth(raster);
  int32 height = RwRasterGetHeight(raster);
  int32 stride = raster->stride; // 8888, so four bytes a texel
  if (stride < size * 4)
    stride = size * 4;

  uint8 *pixels = RwRasterLock(raster, 0, rwRASTERLOCKREAD);
  if (pixels == nil) {
    LOGD(LOGCAT_RENDERER, "coral shadow probe: 0x%x lock failed", (uint32)size);
    return;
  }

  // The stored depth of one texel, decoded the way the shader's include does:
  // red is the high byte and green the low one.
  auto texel = [pixels, stride](int32 x, int32 y) -> float {
    uint8 *p = pixels + y * stride + x * 4;
#ifdef RW_GL3
    uint32 r = p[0];
    uint32 g = p[1];
#else
    uint32 r = p[2]; // D3D9 A8R8G8B8 lays a pixel out B, G, R, A
    uint32 g = p[1];
#endif
    return (float)(r * 256 + g) / DEPTH_STEPS;
  };

  float lo = 1.0f;
  float hi = 0.0f;
  int32 drawn = 0;
  int32 total = 0;
  for (int32 y = 0; y < height; y += 4) {
    for (int32 x = 0; x < size; x += 4) {
      float d = texel(x, y);
      if (d < 0.995f)
        drawn++;
      total++;
      if (d < lo)
        lo = d;
      if (d > hi)
        hi = d;
    }
  }

  // The owner's three points: open ground under the camera, a point ahead of
  // it, and the edge of the map, where only the clear reaches. For each, the
  // depth a receiver would compare and the depth stored there.
  struct Point {
    const char *name;
    CVector world;
  } points[2] = {
      {"ground", CVector(centre.x, centre.y, 0.0f)},
      {"ahead", CVector(centre.x + 20.0f, centre.y, 0.0f)},
  };
  char what[3][160];
  for (int32 i = 0; i < 2; i++) {
    float u, v, d;
    Project(ms_light, points[i].world, &u, &v, &d);
    // The four ways a raster can be read against the same matrix. The receiver
    // itself is what the map holds when the orientation is right, so the
    // variant whose stored depth matches `d` is the one the sampler must use.
    float m[4];
    for (int32 k = 0; k < 4; k++) {
      float s = (k & 1) ? 1.0f - u : u;
      float t = (k & 2) ? 1.0f - v : v;
      m[k] = 1.0f;
      if (s >= 0.0f && s < 1.0f && t >= 0.0f && t < 1.0f) {
        int32 tx = Clamp((int32)(s * size), 0, size - 1);
        int32 ty = Clamp((int32)(t * height), 0, height - 1);
        m[k] = texel(tx, ty);
      }
    }
    snprintf(what[i], sizeof(what[i]),
             "%s uvd %.3f,%.3f,%.3f stored uv %.3f / Mu %.3f / Mv %.3f / MM "
             "%.3f",
             points[i].name, u, v, d, m[0], m[1], m[2], m[3]);
  }

  // The factor at two specific points, computed the way the shader does it and
  // read from the raster the shader is handed: one is the point an outside test
  // measured 0.00 at, the other is the player's own feet, because "does the
  // player take the shadow" is the question every photograph has failed to
  // answer.
  CVector up(0.0f, 0.0f, 1.0f);
  auto factorAt = [&](const CVector &p, float *storedMetres, float *ownMetres) {
    // The same step and the same ring as ShadowFactor and the shader: the
    // probe's factor is only worth printing if it is the picture's factor.
    float texelWorld = 2.0f * ms_light.halfSize / (float)size;
    CVector offset = p + up * (texelWorld * 1.5f);
    float u, v, d;
    Project(ms_light, offset, &u, &v, &d);
    *ownMetres = d * ms_light.depth;
    *storedMetres = 1.0f * ms_light.depth;
    if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f || d < 0.0f || d > 1.0f)
      return 1.0f;
    float cosSun = Clamp(-DotProduct(up, ms_light.at), 0.0f, 1.0f);
    float bias =
        (ms_constants.bias[0] + ms_constants.bias[1] * (1.0f - cosSun)) /
        ms_light.depth;
    float depth = d - bias;
    static const float TWO_PI = 6.2831853f;
    float hash = Sin(u * 12.9898f + v * 78.233f) * 43758.5453f;
    hash -= Floor(hash);
    float invRes = 1.0f / (float)size;
    int32 lit = 0;
    for (int32 i = 0; i < 12; i++) {
      float a = (float)i / 12.0f * TWO_PI + hash * TWO_PI;
      int32 tx = Clamp((int32)((u + Cos(a) * 1.5f * invRes) * size), 0, size - 1);
      int32 ty =
          Clamp((int32)((v + Sin(a) * 1.5f * invRes) * height), 0, height - 1);
      float s = texel(tx, ty);
      if (i == 0)
        *storedMetres = s * ms_light.depth;
      lit += depth > s ? 0 : 1;
    }
    return (float)lit / 12.0f;
  };

  CVector testPoint(100.0f, -890.0f, 9.9f);
  float testStored, testOwn;
  float testFactor = factorAt(testPoint, &testStored, &testOwn);

  CPed *player = FindPlayerPed();
  float playerFactor = 1.0f, playerStored = 0.0f, playerOwn = 0.0f;
  CVector playerPos;
  if (player != nil) {
    playerPos = player->GetPosition();
    playerFactor = factorAt(playerPos, &playerStored, &playerOwn);
  }

  float edge = texel(1, height / 2);
  float edge2 = texel(size / 2, 1);

  RwRasterUnlock(raster);

  LOGD(
      LOGCAT_RENDERER,
      "coral shadow probe: top casters %s %d | %s %d | %s %d | %s %d | %s %d | "
      "%s %d\n",
      ms_biggest[0].name, ms_biggest[0].vertices, ms_biggest[1].name,
      ms_biggest[1].vertices, ms_biggest[2].name, ms_biggest[2].vertices,
      ms_biggest[3].name, ms_biggest[3].vertices, ms_biggest[4].name,
      ms_biggest[4].vertices, ms_biggest[5].name, ms_biggest[5].vertices);

  LOGD(
      LOGCAT_RENDERER,
      "coral shadow probe: %dx%d box %.1f m texel %.3f m depth %.1f m sun %.2f "
      "%.2f %.2f dir %.2f "
      "%.2f %.2f strength %.2f light %.2f %.2f %.2f | clear %.3f "
      "drawn %.1f%% stored %.3f..%.3f | %s | %s | edges %.3f %.3f | map %s | "
      "pass %d us, %d vertices, %d atomics, dropped %d | vehicles seen %d "
      "emitted %d dropped %d\n",
      (int32)size, (int32)height, ms_light.halfSize * 2.0f,
      ms_light.halfSize * 2.0f / (float)size, ms_light.depth, ms_light.at.x,
      ms_light.at.y, ms_light.at.z, CTimeCycle::GetDirectionalRed(),
      CTimeCycle::GetDirectionalGreen(), CTimeCycle::GetDirectionalBlue(),
      ms_sunStrength, pDirect ? pDirect->color.red : -1.0f,
      pDirect ? pDirect->color.green : -1.0f,
      pDirect ? pDirect->color.blue : -1.0f, hi,
      100.0f * (float)drawn / (float)total, lo, hi, what[0], what[1], edge,
      edge2, ms_rendered ? "written" : "stale", ms_passMicros, ms_passVertices,
      ms_passAtomics, ms_droppedVertices, ms_vehiclesSeen, ms_vehiclesEmitted,
      ms_vehiclesDropped);

  // The three things that must agree: the light camera the map was built for,
  // the flag the lit passes trust, and the constants the shader actually got.
  // When the CPU factor and the shader disagree about one map, one of these
  // differs.
  LOGD(
      LOGCAT_RENDERER,
      "coral shadow agree: eye %.1f %.1f %.1f rendered %d texel.w(bound) %.1f "
      "| depth row %.4f %.4f %.4f %.4f | bias %.3f %.3f | tex %p raster %p "
      "same %d | factor %.2f at %.1f %.1f %.1f (stored %.1f m vs own %.1f m) | "
      "factor %.2f at player %.1f %.1f %.1f (stored %.1f m vs own %.1f m)\n",
      ms_light.eye.x, ms_light.eye.y, ms_light.eye.z, ms_rendered ? 1 : 0,
      ms_boundFlag, ms_constants.worldToShadow[8],
      ms_constants.worldToShadow[9], ms_constants.worldToShadow[10],
      ms_constants.worldToShadow[11], ms_constants.bias[0],
      ms_constants.bias[1], (void *)ms_texture,
      (void *)(ms_camera ? RwCameraGetRaster(ms_camera) : nil),
      (ms_camera != nil && ms_texture != nil &&
       ms_texture->raster == RwCameraGetRaster(ms_camera))
          ? 1
          : 0,
      testFactor, testPoint.x, testPoint.y, testPoint.z, testStored, testOwn,
      playerFactor, playerPos.x, playerPos.y, playerPos.z, playerStored,
      playerOwn);
}

static void UpdateSun(void) {
  ms_sunDir = CTimeCycle::GetSunDirection();
  ms_sunColour = CVector(CTimeCycle::GetDirectionalRed(),
                         CTimeCycle::GetDirectionalGreen(),
                         CTimeCycle::GetDirectionalBlue());
  // The depth of the engine's own cast shadows for this hour, in the same
  // 0..255 the timecycle stores it in.
  ms_sunStrength =
      Clamp((float)CTimeCycle::GetShadowStrength() / 255.0f, 0.0f, 1.0f);
}

//
// The public interface
//

// The maths check the build can run by itself: [Debug] ShadowTest starts the
// game, runs SelfTest and logs the verdict, which is the only way to see the
// matrix and the bias behave without a shader sampling them. The menu row does
// the same on demand.
static bool ms_testRun;
static void StartupTest(void) {
  if (ms_testRun)
    return;
  ms_testRun = true;
  uint32 value;
  if (ReadSettingFromFile("revc.toml", "Debug", "ShadowTest", &value) &&
      value != 0)
    SelfTest();
}

void Init(void) {
  ReadSettings();
  StartupTest();
}

void Shutdown(void) {
  DestroyResources();
  ms_rendered = false;
}

void SetEnabled(bool on) {
  ReadSettings();
  if (ms_enabled == on)
    return;
  ms_enabled = on;
  // Off is free: the raster and the camera go, not just the draws.
  if (!on)
    DestroyResources();
}

bool Enabled(void) {
  ReadSettings();
  return ms_enabled;
}

void BeginFrame(void) {
  ms_rendered = false;
  if (!Enabled())
    return;
  UpdateSun();
}

void RenderDepth(RwCamera *cam) {
  if (!Enabled())
    return;
  if (cam == nil)
    cam = Scene.camera;
  if (cam == nil)
    return;
  if (!EnsureResources())
    return;
  if (ms_sunDir.MagnitudeSqr() == 0.0f)
    UpdateSun(); // BeginFrame was not called; the sun is cheap to read

  RwFrame *camFrame = RwCameraGetFrame(cam);
  if (camFrame == nil)
    return;
  float halfSize = (float)ms_distance * 0.5f;

  // The map is centred on the render camera again, with the texel snap inside
  // BuildLight. The coarse 75 m lattice that replaced this made a map built
  // during streaming stick for a whole cell and cost a visible shadow at a
  // camera that had one; the crawl the lattice was meant to fix is at most one
  // texel, and that is measured with the 8-yaw test rather than assumed.
  const RwV3d &position = RwFrameGetLTM(camFrame)->pos;
  CVector centre(position.x, position.y, position.z);
  float depth = (float)ms_distance * 2.0f + 100.0f;
  if (!BuildLight(centre, ms_sunDir, halfSize, depth, RasterSize(), ms_light)) {
    ms_rendered = false;
    return;
  }

  memcpy(ms_constants.worldToShadow, ms_light.matrix,
         sizeof(ms_constants.worldToShadow));
  // The bias has to cover one texel of the map, projected along the sun: at a
  // low sun a texel of 15 cm is 0.7 m of light-space depth on the ground, and a
  // fixed 12 cm slope term leaves acne that reads as metre-scale blocks. One
  // texel, scaled by (1 - N.L) in the shader, is the physical number.
  {
    float texel = 2.0f * ms_light.halfSize / (float)RasterSize();
    float sunHeight = ms_light.at.z < 0.0f ? -ms_light.at.z : 0.0f;
    // Never more than a couple of texels: an unbounded 1/sin at a low sun lifts
    // a thin caster (a pole, a wall edge) out of the compare entirely. A metre
    // of acne is worse than a metre of penumbra, but no shadow at all is worse
    // than both, and the shader's normal offset is what absorbs grazing acne
    // now.
    ms_constants.bias[1] = Min(texel / Max(sunHeight, 0.15f), 2.0f * texel);
    // The shader needs the world size of a texel for its normal offset: it has
    // 1/resolution and the box width, so it can multiply them.
    ms_constants.depthRange[2] = ms_light.halfSize * 2.0f;
  }
  ms_constants.depthRange[0] = 0.0f;
  ms_constants.depthRange[1] = ms_light.depth;
  ms_constants.depthRange[2] = 0.0f;
  ms_constants.depthRange[3] = 0.0f;
  ms_constants.lightDirection[0] = ms_light.at.x;
  ms_constants.lightDirection[1] = ms_light.at.y;
  ms_constants.lightDirection[2] = ms_light.at.z;
  ms_constants.lightDirection[3] = ms_sunStrength;
  ms_constants.sunColour[0] = ms_sunColour.x;
  ms_constants.sunColour[1] = ms_sunColour.y;
  ms_constants.sunColour[2] = ms_sunColour.z;
  ms_constants.sunColour[3] = 1.0f;

  // The same light as last frame means the same picture: the sun direction is
  // snapped and the centre sits on a coarse lattice. But a cell's map is built
  // once, so a build that happened while the area was still streaming would
  // stick as an empty map for the whole cell - that is exactly what the first
  // lattice-anchored run showed (a uniformly white factor view, then perfect
  // shadows in a cell whose build came after the world had arrived). So the
  // cache is only trusted when the build it holds looked populated and the cell
  // has had a second to settle.
  static const int32 CACHE_SETTLE_FRAMES = 60;
  static const int32 CACHE_MIN_ATOMICS = 20;

  uint32 now = CTimer::GetTimeInMilliseconds();
  // The settle window is the only thing that still looks at a coarse cell: it
  // exists so a map built immediately after a teleport (world still streaming)
  // is not trusted. It does not move the anchor.
  float cell = halfSize;
  float cellX = Floor(centre.x / cell + 0.5f) * cell;
  float cellY = Floor(centre.y / cell + 0.5f) * cell;
  bool cellChanged =
      !ms_haveCell || cellX != ms_cachedCell.x || cellY != ms_cachedCell.y;
  if (cellChanged) {
    ms_haveCell = true;
    ms_cachedCell.x = cellX;
    ms_cachedCell.y = cellY;
    ms_framesInCell = 0;
  } else if (ms_framesInCell < CACHE_SETTLE_FRAMES) {
    ms_framesInCell++;
  }

  bool settled = ms_framesInCell >= CACHE_SETTLE_FRAMES &&
                 ms_cachedAtomics >= CACHE_MIN_ATOMICS;
  bool cached = settled && ms_cached &&
                memcmp(&ms_light, &ms_cachedLight, sizeof(Light)) == 0;
  if (!cached && settled && ms_lastBuild != 0 && now - ms_lastBuild < 50)
    cached = true;

  if (now - ms_lastRate >= 1000) {
    LOGD(LOGCAT_RENDERER,
         "coral shadow: cache hit %d / miss %d (cell frames %d, casters %d, "
         "vertices %d)\n",
         ms_cacheHits, ms_cacheMisses, ms_framesInCell, ms_cachedAtomics,
         ms_cachedVertices);
    ms_cacheHits = 0;
    ms_cacheMisses = 0;
    ms_lastRate = now;
  }

  if (cached) {
    ms_rendered = true;
    ms_passMicros = 0;
    ms_cacheHits++;
    return;
  }
  ms_cacheMisses++;

  PlaceCamera(ms_light);

  RwRGBA clear;
  clear.red = clear.green = clear.blue = clear.alpha = 255;

  // The frame is in the middle of its own camera's pass; the depth pass takes
  // the device for a while and hands it back the way it found it, which is what
  // the engine already does for its environment map.
  PassState state;
  SaveState(state);
  RwCameraEndUpdate(cam);
  RwCameraClear(ms_camera, &clear, rwCAMERACLEARZ | rwCAMERACLEARIMAGE);
  if (RwCameraBeginUpdate(ms_camera) != nil) {
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
    SetPassState();

    ms_batchCount = 0;
    ms_passVertices = 0;
    ms_passAtomics = 0;
    ms_droppedVertices = 0;
    // Per pass, not cumulative: the probe line answers "what did this pass see",
    // and a counter that kept yesterday's vehicles would say 3 seen / 0 emitted
    // while the car in front of the camera was never looked for.
    ms_vehiclesSeen = ms_vehiclesEmitted = ms_vehiclesDropped = 0;
    memset(ms_biggest, 0, sizeof(ms_biggest));
    auto started = std::chrono::steady_clock::now();
    GatherEntities(centre, halfSize * 1.5f + 25.0f);
    FlushBatch();
    ms_passMicros =
        (int32)std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started)
            .count();

    RwCameraEndUpdate(ms_camera);
    ms_rendered = true;
    ms_cachedLight = ms_light;
    ms_cached = true;
    ms_lastBuild = now;
    ms_cachedAtomics = ms_passAtomics;
    ms_cachedVertices = ms_passVertices;
  }
  RwCameraBeginUpdate(cam);
  RestoreState(state);

  if (ms_rendered)
    Probe(centre);
}

/*
 * The engine's own "shadows" are stored blobs: a dark polygon painted at a
 * fixed spot under a car or a ped, with no light behind it. They are not
 * shadows, and with the sun map on they would sit next to a real one, so the
 * engine stops drawing them; CShadows::RenderStoredShadows and
 * CShadows::RenderStaticShadows ask here.
 */
void ReleaseAfterShading(void) {}

void BindForShading(void) {
  // The matrix and the uniforms are already the frame's; what this publishes is
  // that the map below is the one they describe.
  if (!ms_rendered)
    ms_constants.texelSize[3] = 0.0f;
  else
    ms_constants.texelSize[3] = 1.0f;
  ms_boundFlag = ms_constants.texelSize[3];
}

void *ShaderConstants(void) { return &ms_constants; }

RwTexture *DepthTexture(void) { return ms_rendered ? ms_texture : nil; }

bool Ready(void) { return ms_rendered && ms_texture != nil; }

bool ProbeEnabled(void) { return ms_probe; }

void SetProbe(bool on) { ms_probe = on; }

/*
 * Classify every model the game knows about, once. `HidesModel` is lazy per
 * model index, so a single camera only ever classifies the models it draws;
 * this makes the audit line report the whole map (76 hidden, 0 rejected on the
 * shipped data) from the first second anywhere. Collision models stream, so
 * this is run again from the first audit tick of a loaded game; models that
 * arrive after that are still caught by the lazy path.
 */
void ClassifyAll(void) {
  for (int32 i = 0; i < MODELINFOSIZE; i++)
    if (CModelInfo::GetModelInfo(i) != nil)
      HidesModel(i);
}

int32 HiddenQuadModels(void) { return ms_quadsHidden; }

int32 RejectedShadowModels(void) { return ms_quadsRejected; }

//
// The debug menu
//

static void ApplyTuning(void) {
  // A different size or area makes the current raster wrong; the next frame
  // builds the new one.
  DestroyResources();
}

void AddDebugMenu(void) {
  ReadSettings();
  StartupTest();
  // The switch is the same `ms_enabled` SetEnabled() writes, so the trigger
  // has to free what turning it off would free.
  DebugMenuAddVarBool8("Coral", "Shadow", (int8 *)&ms_enabled, []() {
    if (!ms_enabled)
      DestroyResources();
  });
  DebugMenuAddVar("Coral", "Shadow resolution", &ms_resolution, ApplyTuning,
                  256, MIN_RESOLUTION, MAX_RESOLUTION, nil);
  DebugMenuAddVar("Coral", "Shadow distance", &ms_distance, ApplyTuning, 25,
                  MIN_DISTANCE, MAX_DISTANCE, nil);
  DebugMenuAddCmd("Coral", "Run shadow test", []() { SelfTest(); });
}

//
// The test
//

// A triangle of the test's own blocker, rasterised the way the hardware would:
// nearest surface wins, depth is linear in the light's space.
static void RasteriseTriangle(uint16 *map, uint32 res, const Light &light,
                              const CVector &a, const CVector &b,
                              const CVector &c) {
  float u[3], v[3], d[3];
  Project(light, a, &u[0], &v[0], &d[0]);
  Project(light, b, &u[1], &v[1], &d[1]);
  Project(light, c, &u[2], &v[2], &d[2]);

  float x[3] = {u[0] * res, u[1] * res, u[2] * res};
  float y[3] = {v[0] * res, v[1] * res, v[2] * res};

  float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
  if (Abs(area) < 1e-6f)
    return;

  int32 x0 = Max(0, (int32)Floor(Min(x[0], Min(x[1], x[2]))));
  int32 x1 = Min((int32)res - 1, (int32)Ceil(Max(x[0], Max(x[1], x[2]))));
  int32 y0 = Max(0, (int32)Floor(Min(y[0], Min(y[1], y[2]))));
  int32 y1 = Min((int32)res - 1, (int32)Ceil(Max(y[0], Max(y[1], y[2]))));

  for (int32 py = y0; py <= y1; py++) {
    for (int32 px = x0; px <= x1; px++) {
      float cx = px + 0.5f;
      float cy = py + 0.5f;
      float w0 = ((x[1] - cx) * (y[2] - cy) - (x[2] - cx) * (y[1] - cy)) / area;
      float w1 = ((x[2] - cx) * (y[0] - cy) - (x[0] - cx) * (y[2] - cy)) / area;
      float w2 = 1.0f - w0 - w1;
      if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f)
        continue;
      float depth = w0 * d[0] + w1 * d[1] + w2 * d[2];
      uint16 stored = QuantiseDepth(depth);
      uint16 &texel = map[py * res + px];
      if (stored < texel)
        texel = stored;
    }
  }
}

static bool Check(bool condition, const char *what, float got, float expected) {
  if (condition) {
    LOGI(LOGCAT_RENDERER, "coral shadow test: %s (%.4f)", what, got);
    return true;
  }
  LOGW(LOGCAT_RENDERER, "coral shadow test: %s failed, got %.4f, expected %.4f",
       what, got, expected);
  return false;
}

bool FactorAt(const CVector &pos, const CVector &normal, float *factor,
              float *stored, float *own) {
  if (!ms_rendered || ms_camera == nil)
    return false;
  RwRaster *raster = RwCameraGetRaster(ms_camera);
  if (raster == nil)
    return false;
  uint32 res = (uint32)RwRasterGetWidth(raster);
  if ((int32)res <= 0)
    return false;

  uint8 *pixels = RwRasterLock(raster, 0, rwRASTERLOCKREAD);
  if (pixels == nil)
    return false;
  int32 stride = raster->stride;
  if (stride < (int32)res * 4)
    stride = res * 4;
  std::vector<uint16> map(res * res);
  for (uint32 y = 0; y < res; y++)
    for (uint32 x = 0; x < res; x++) {
      uint8 *p = pixels + y * stride + x * 4;
#ifdef RW_GL3
      uint32 r = p[0];
      uint32 g = p[1];
#else
      uint32 r = p[2]; // D3D9 A8R8G8B8 lays a pixel out B, G, R, A
      uint32 g = p[1];
#endif
      map[y * res + x] = (uint16)(r * 256 + g);
    }
  RwRasterUnlock(raster);

  *factor = ShadowFactor(ms_light, &map[0], res, pos, normal,
                        ms_constants.bias[0], ms_constants.bias[1]);

  float u, v, d;
  Project(ms_light, pos, &u, &v, &d);
  *own = d * ms_light.depth;
  if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
    *stored = -1.0f;
  } else {
    int32 tx = Clamp((int32)(u * res), 0, (int32)res - 1);
    int32 ty = Clamp((int32)(v * res), 0, (int32)res - 1);
    *stored = DecodeDepth(map[ty * res + tx]) * ms_light.depth;
  }
  return true;
}

bool SelfTest(void) {
  const uint32 res = 256;
  std::vector<uint16> map(res * res);

  // A sun straight overhead over the origin, so the maths below can be read
  // without a timecycle in the way.
  CVector toSun(0.0f, 0.0f, 1.0f);
  Light light;
  if (!BuildLight(CVector(0.0f, 0.0f, 0.0f), toSun, 40.0f, 100.0f, res,
                  light)) {
    LOGE(LOGCAT_RENDERER, "coral shadow test: no light from straight overhead");
    return false;
  }

  bool ok = true;

  // A point in the world goes through the matrix and comes back where it was.
  CVector probe(12.5f, -7.25f, -3.0f);
  float u, v, d;
  Project(light, probe, &u, &v, &d);
  CVector back = Unproject(light, u, v, d);
  CVector error = back - probe;
  ok &= Check(error.Magnitude() < 0.01f, "world position survives the matrix",
              error.Magnitude(), 0.0f);
  ok &= Check(u > 0.0f && u < 1.0f && v > 0.0f && v < 1.0f,
              "the probe is in the map", u, 0.5f);

  // The stored depth is what the shader decodes, so it has to come back within
  // its own step: red is the high byte and green the low one.
  uint16 quantised = QuantiseDepth(0.42f);
  ok &= Check(Abs(DecodeDepth(quantised) - 0.42f) < 1.5f / DEPTH_STEPS,
              "a stored depth decodes to the depth that was stored",
              DecodeDepth(quantised), 0.42f);

  // Nothing in the map: the ground is lit, everywhere.
  map.assign(res * res, QuantiseDepth(1.0f));
  CVector ground(0.0f, 0.0f, 0.0f);
  CVector up(0.0f, 0.0f, 1.0f);
  ok &= Check(ShadowFactor(light, &map[0], res, ground, up, BIAS, SLOPE_BIAS) == 1.0f,
              "a flat surface with nothing over it is lit",
              ShadowFactor(light, &map[0], res, ground, up, BIAS, SLOPE_BIAS), 1.0f);

  // A blocker box, 12 m across, hovering from 4 m to 14 m over the origin. The
  // sun is overhead, so the box's top face is what the map keeps.
  const float bx = 6.0f;
  CVector corner[8];
  for (int32 i = 0; i < 8; i++)
    corner[i] =
        CVector((i & 1) ? bx : -bx, (i & 2) ? bx : -bx, (i & 4) ? 14.0f : 4.0f);

  static const int32 faces[12][3] = {
      {0, 1, 3}, {0, 3, 2}, // bottom
      {4, 7, 5}, {4, 6, 7}, // top
      {0, 4, 5}, {0, 5, 1}, // -y
      {2, 3, 7}, {2, 7, 6}, // +y
      {0, 2, 6}, {0, 6, 4}, // -x
      {1, 5, 7}, {1, 7, 3}, // +x
  };
  for (int32 t = 0; t < 12; t++)
    RasteriseTriangle(&map[0], res, light, corner[faces[t][0]],
                      corner[faces[t][1]], corner[faces[t][2]]);

  ok &= Check(ShadowFactor(light, &map[0], res, ground, up, BIAS, SLOPE_BIAS) == 0.0f,
              "the ground under the blocker is shadowed",
              ShadowFactor(light, &map[0], res, ground, up, BIAS, SLOPE_BIAS), 0.0f);
  // A point on the ground well clear of the box is lit.
  CVector beside(20.0f, 0.0f, 0.0f);
  ok &= Check(ShadowFactor(light, &map[0], res, beside, up, BIAS, SLOPE_BIAS) == 1.0f,
              "the ground beside the blocker is lit",
              ShadowFactor(light, &map[0], res, beside, up, BIAS, SLOPE_BIAS), 1.0f);
  // The box's own top face is right at the stored depth, so the bias has to
  // keep it out of its own shadow.
  CVector top(0.0f, 0.0f, 14.0f);
  ok &= Check(ShadowFactor(light, &map[0], res, top, up, BIAS, SLOPE_BIAS) == 1.0f,
              "the blocker's lit face is not shadowed by itself",
              ShadowFactor(light, &map[0], res, top, up, BIAS, SLOPE_BIAS), 1.0f);
  // Outside the map nothing is known, so nothing is taken away.
  CVector far(200.0f, 0.0f, 0.0f);
  ok &= Check(ShadowFactor(light, &map[0], res, far, up, BIAS, SLOPE_BIAS) == 1.0f,
              "a receiver outside the map is lit",
              ShadowFactor(light, &map[0], res, far, up, BIAS, SLOPE_BIAS), 1.0f);
  // A ground face that is not flat to the sun gets the slope-scaled bias, and
  // must still be dark: the bias must not stretch a shadow away.
  CVector tilted(0.7071f, 0.0f, 0.7071f);
  ok &= Check(ShadowFactor(light, &map[0], res, ground, tilted, BIAS, SLOPE_BIAS) == 0.0f,
              "a slope-scaled receiver under the blocker is still shadowed",
              ShadowFactor(light, &map[0], res, ground, tilted, BIAS, SLOPE_BIAS), 0.0f);

  // A sun that travels level or upwards is no sun at all for a shadow pass.
  Light unused;
  ok &= Check(!BuildLight(CVector(0.0f, 0.0f, 0.0f), CVector(1.0f, 0.0f, 0.0f),
                          40.0f, 100.0f, res, unused),
              "a sun at the horizon casts nothing", 0.0f, 0.0f);

  LOGI(LOGCAT_RENDERER, "coral shadow test: %s", ok ? "passed" : "FAILED");
  return ok;
}

// This module reads its keys straight from the settings file, so it has to put
// them back: a save that only writes the keys re3.cpp knows would drop the
// switch, the two numbers and the probe, and the next run would come up with
// the defaults.
} // namespace CoralShadow

// re3.cpp's settings writer, the same global declaration CoralWater uses. In
// the namespace it would name CoralShadow::StoreIni, which nothing defines.
extern void StoreIni(const char *cat, const char *key, int32 val);

namespace CoralShadow {

void SaveSettings(void) {
  StoreIni("Coral", "Shadow", (int32)(ms_enabled ? 1 : 0));
  StoreIni("Coral", "ShadowDistance", (int32)ms_distance);
  StoreIni("Coral", "ShadowResolution", (int32)ms_resolution);
  StoreIni("Debug", "ShadowProbe", (int32)(ms_probe ? 1 : 0));
}

} // namespace CoralShadow
