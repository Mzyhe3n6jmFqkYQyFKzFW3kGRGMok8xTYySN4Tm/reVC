#include "common.h"

#include <algorithm>
#include <chrono>
#include <errno.h>
#include <stdio.h>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "Building.h"
#include "Camera.h"
#include "Draw.h"
#include "DummyObject.h"
#include "FileMgr.h"
#include "Lights.h"
#include "LodGen.h"
#include "ModelInfo.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Renderer.h"
#include "Streaming.h"
#include "Timer.h"
#include "Treadable.h"
#include "TxdStore.h"
#include "custompipes.h"

// How far the world is drawn at all, before [Display] DrawDistance scales it.
// The chain has to reach across a map several times bigger than Vice City, so
// this is far past the authored range; [Display] FarClipScale decides how much
// of it the camera actually shows.
#define WORLD_DRAW_DISTANCE_BASE 3000.0f

// A model smaller than this is a prop, not scenery: it keeps its own draw
// distance and never gets a stand-in. 10 m of radius is a 20 m wide object.
#define MIN_LOD_RADIUS 10.0f

// Bump when the clusterer or the file format changes. It is part of the cache
// hash, so old files are ignored instead of misread.
#define LOD_GENERATOR_VERSION 3u

// The background pass: at most this many blocks per tick and this much wall
// clock time (whichever runs out first). The game keeps its frame time.
#define MAX_FRAME_BUILDS 2
#define FRAME_BUDGET_MS 3.0f

// How many models a block may ask for in one tick.
#define MAX_PROXY_REQUESTS_PER_TICK 4

// A block that cannot get its models is retried this many times and then built
// with what it has, so nothing stays a hole.
#define MAX_BLOCK_RETRIES 240

// The loading-time sweep may push harder, because nothing is being drawn, but
// never so hard that a broken model keeps the loading screen forever.
#define LOAD_SWEEP_BATCH 64
#define LOAD_SWEEP_CAP_MS 60000

// Blocks per axis of the map, counted from the world origin in both directions.
// 32 blocks of 250 m is 8 km either way, which covers any map that fits.
#define BLOCK_RANGE 32
#define BLOCK_CELLS (2 * BLOCK_RANGE)
#define NUM_BLOCK_SLOTS (BLOCK_CELLS * BLOCK_CELLS)

namespace LodGen {
int8 ModeIndex = LOD_MODE_GENERATED;
int8 ActiveMode = LOD_MODE_GENERATED;
bool Started = false;

bool Enabled = true;
// Descending detail: L1 keeps nearly the whole model, L4 is a silhouette. The
// distances are the start of each band; the coarsest has no upper bound. The
// detail distance is the one that costs frame time (it is full models drawn per
// entity), so it is the one that decides the frame rate.
float Detail[LEVELS] = {1.0f, 0.6f, 0.35f, 0.2f};
float Distance = 500.0f;
float FarDistance = 1200.0f;
float CoarseDistance = 2000.0f;
float Fade = 40.0f;
int SkippedStandIns = 0;
float LastFrameMs = 0.0f;
int LastFrameDraws = 0;

bool Generated(void) { return ActiveMode == LOD_MODE_GENERATED; }

bool Wanted(void) { return Generated() && Enabled; }

float WorldDrawDistance(void) {
  float scale = CRenderer::ms_lodDistScale;
  if (scale <= 0.0f)
    scale = 1.0f;
  return WORLD_DRAW_DISTANCE_BASE * scale;
}

float SwitchDistance(void) {
  float d = Distance;
  if (d < 50.0f)
    d = 50.0f;
  if (d > 2000.0f)
    d = 2000.0f;
  return d;
}

float FarDistanceClamped(void) {
  float far = FarDistance;
  float floor = SwitchDistance() + 50.0f;
  if (far < floor)
    far = floor;
  if (far > 5000.0f)
    far = 5000.0f;
  return far;
}

float CoarseDistanceClamped(void) {
  float d = CoarseDistance;
  float floor = FarDistanceClamped() + 50.0f;
  if (d < floor)
    d = floor;
  if (d > 5000.0f)
    d = 5000.0f;
  return d;
}

void ClampDistances(void) {
  Distance = SwitchDistance();
  FarDistance = FarDistanceClamped();
  CoarseDistance = CoarseDistanceClamped();
}

void BandOf(int level, float *start, float *end) {
  float l1 = SwitchDistance();
  float l2 = FarDistanceClamped();
  float l3 = CoarseDistanceClamped();
  float edge = WorldDrawDistance();
  if (edge <= l3)
    edge = l3 + 1.0f;
  switch (level) {
  case LEVEL_L1:
    *start = l1;
    *end = l2;
    break;
  case LEVEL_L2:
    *start = l2;
    *end = l3;
    break;
  case LEVEL_L3:
    *start = l3;
    *end = edge;
    break;
  default:
    *start = edge;
    *end = 0.0f; // no upper bound
    break;
  }
}

int LevelAt(float dist) {
  for (int level = 0; level < LEVELS; level++) {
    float start, end;
    BandOf(level, &start, &end);
    if (dist >= start && (end <= start || dist < end))
      return level;
  }
  return LEVEL_L4;
}

/*
 * Data
 */

// One model's stand-in at one level. Only the source the block batches are
// merged from; nothing draws it directly, and it is dropped as soon as the
// level it belongs to has no blocks left to build.
struct CLodProxy {
  RpGeometry *geometry;
  uint32 numTriangles;
  uint32 numVertices;
  CVector bmin, bmax;   // model space
  CVector avgPrelit;    // 0..1, the source's baked lighting and tint
  uint8 level;
};

// Takes the model space box of a proxy, for the levels that are drawn as one
// box per building.
static void CalcProxyBox(CLodProxy *proxy) {
  proxy->bmin = CVector(1e30f, 1e30f, 1e30f);
  proxy->bmax = CVector(-1e30f, -1e30f, -1e30f);
  proxy->avgPrelit = CVector(1.0f, 1.0f, 1.0f);
  RpGeometry *geo = proxy->geometry;
  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *verts = morph ? RpMorphTargetGetVertices(morph) : nil;
  int nv = RpGeometryGetNumVertices(geo);
  if (verts == nil)
    return;
  RwRGBA *colours = RpGeometryGetPreLightColors(geo);
  float sr = 0.0f, sg = 0.0f, sb = 0.0f;
  for (int v = 0; v < nv; v++) {
    if (colours) {
      sr += (float)colours[v].red;
      sg += (float)colours[v].green;
      sb += (float)colours[v].blue;
    }
    const RwV3d &p = verts[v];
    if (p.x < proxy->bmin.x)
      proxy->bmin.x = p.x;
    if (p.y < proxy->bmin.y)
      proxy->bmin.y = p.y;
    if (p.z < proxy->bmin.z)
      proxy->bmin.z = p.z;
    if (p.x > proxy->bmax.x)
      proxy->bmax.x = p.x;
    if (p.y > proxy->bmax.y)
      proxy->bmax.y = p.y;
    if (p.z > proxy->bmax.z)
      proxy->bmax.z = p.z;
  }
  if (colours && nv > 0)
    proxy->avgPrelit = CVector(sr / (255.0f * nv), sg / (255.0f * nv),
                               sb / (255.0f * nv));
}

// One placed building: what the merge needs, taken once at level load.
struct Instance {
  int32 model;
  uint8 area; // CEntity::m_area: an interior is only visible from inside it
  CVector right, forward, up, pos;
};

struct Batch {
  uint8 state; // BATCH_*
  uint8 retries;
  uint16 missing; // models it could not get last time
  uint32 tris;
  uint32 draws;
  RpAtomic *atomic;
  RpGeometry *geometry;
  CVector centre;
  float radius;
  std::vector<int32> pending;
};

enum {
  BATCH_EMPTY = 0, // nothing to draw here
  BATCH_WANTED,    // a frame asked for it
  BATCH_WORKING,   // building, waiting for models
  BATCH_BUILT,
  BATCH_GAVEUP,
};

// One grid for the whole chain: every level is a set of the same 500 m tiles,
// so a tile of the map is drawn at exactly one level and never twice - the
// level its distance selects, or the next coarser one that exists. The tiles
// also keep the merge cheap and the geometry cullable.
// 250 m, so that the tile the camera stands in is always smaller than the
// detail distance (its diagonal is 354 m): that whole tile is drawn by the real
// models and never by a stand-in, and a stand-in is a little fatter than the
// model it stands for, which at arm's length would cover it.
static const float BLOCK_SIZE = 250.0f;
// The cell a tile's triangles are clustered into, in metres, per level. It
// follows the band: the farther a level is drawn, the more a cell is worth on
// screen.
static const float s_cellSize[LEVELS] = {1.5f, 4.0f, 8.0f, 16.0f};
// The levels that are drawn as one box per building instead of its geometry.
// A box is twelve triangles and costs nothing to merge, and at the far bands a
// building is a handful of pixels: this is what makes the whole map affordable
// to draw. Level 0 (the real model, within the detail distance) and L1 keep
// their surfaces.
static inline bool BoxLevel(int level) { return level >= LEVEL_L2; }

// No level keeps its textures. A texture per material is a draw call per
// texture per tile, and a city tile has about a hundred of them: measured at
// 100 draws and 1.2-2.3 ms for the tiles on screen, which is the whole frame
// budget. Every surface is drawn in the average colour of its material and its
// texture instead, sixteen times cheaper, and at these distances a facade is
// a few pixels anyway.
static inline bool TexturedLevel(int level) {
  return false;
}

static std::vector<Instance> s_instances;
static std::vector<Batch> s_batches[LEVELS];
static uint16 s_blockInstances[NUM_BLOCK_SLOTS];

// Per model, per level: the merge source, kept only while that level builds.
static std::vector<CLodProxy *> s_proxy[LEVELS];
static std::vector<uint8> s_gaveUp;

// Shared materials, so a batch never carries a copy of anything: one white
// material for the untextured levels and one per texture for the textured one.
static RpMaterial *s_whiteMaterial;
static std::unordered_map<RwTexture *, RpMaterial *> s_materialByTexture;
static std::unordered_map<RwTexture *, CVector> s_averageColour;
static std::vector<RpMaterial *> s_ownedMaterials;

// Authored stand-ins whose models still have to be streamed after a switch to
// original mode, so the far map fills in without waiting for the round robin.
static std::vector<int32> s_warmup;

static uint32 s_budgetFrame;
static float s_budgetSpent;
static bool s_seedPending;
static uint32 s_seedStart;
static int s_seedInstances;
static int s_seedBlocks[LEVELS];
static int s_builtBlocks[LEVELS];
static int s_builtTris[LEVELS];
static int s_builtDraws[LEVELS];

static int s_interiorInstances;

static float NowMs(void) {
  using namespace std::chrono;
  static steady_clock::time_point base = steady_clock::now();
  return duration_cast<microseconds>(steady_clock::now() - base).count() /
         1000.0f;
}

static inline int BlockCoord(float v) {
  return (int)floorf(v / BLOCK_SIZE);
}

static inline int SlotIndex(int bx, int by) {
  return (by + BLOCK_RANGE) * BLOCK_CELLS + (bx + BLOCK_RANGE);
}

static inline bool SlotInRange(int bx, int by) {
  return bx >= -BLOCK_RANGE && bx < BLOCK_RANGE && by >= -BLOCK_RANGE &&
         by < BLOCK_RANGE;
}

static Batch *FindBatch(int level, int bx, int by) {
  if (!SlotInRange(bx, by))
    return nil;
  return &s_batches[level][SlotIndex(bx, by)];
}

/*
 * Cache. One file per model per level, hashed on the source geometry, the
 * level's detail and the generator version, so a model or a setting change
 * regenerates and nothing stale is ever read.
 */

static std::string CacheDir(void) {
  std::string root = CFileMgr::GetRootDirName();
  if (!root.empty() && root.back() != '\\' && root.back() != '/')
    root += '\\';
  return root + "cache\\lod";
}

static bool EnsureCacheDir(void) {
  std::string dir = CacheDir();
  std::string parent = dir.substr(0, dir.find_last_of("\\/"));
#ifdef _WIN32
  _mkdir(parent.c_str());
  return _mkdir(dir.c_str()) == 0 || errno == EEXIST;
#else
  mkdir(parent.c_str(), 0755);
  return mkdir(dir.c_str(), 0755) == 0 || errno == EEXIST;
#endif
}

static std::string CachePath(const char *model, int level, uint32 hash) {
  char name[96];
  snprintf(name, sizeof(name), "%s-l%d-%08x.lod", model, level + 1, hash);
  return CacheDir() + "\\" + name;
}

struct SourceStats {
  CVector min, max;
  uint32 numVertices;
  uint32 numTriangles;
  uint64 hash;
};

static uint64 HashBytes(const void *data, size_t len, uint64 h) {
  const uint8 *p = (const uint8 *)data;
  for (size_t i = 0; i < len; i++) {
    h ^= p[i];
    h *= 1099511628211ull;
  }
  return h;
}

static uint64 HashFloat(float f, uint64 h) { return HashBytes(&f, 4, h); }

static int AtomicsOf(CSimpleModelInfo *mi) {
  int atomics = mi->m_numAtomics;
  // atomics[2] is where a big building keeps the pointer to its related model
  // instead of a third atomic, so never read it as geometry there.
  if (mi->m_isBigBuilding && atomics > 2)
    atomics = 2;
  return atomics;
}

// Walks every atomic's geometry once. The hash covers the bounds, the counts
// and a checksum of the vertices and triangles; the level's detail is added by
// the caller, so each level has its own cache entry.
static bool CollectSource(CSimpleModelInfo *mi, SourceStats &stats) {
  stats.min = CVector(1e30f, 1e30f, 1e30f);
  stats.max = CVector(-1e30f, -1e30f, -1e30f);
  stats.numVertices = 0;
  stats.numTriangles = 0;

  uint64 h = 1469598103934665603ull;
  h = HashBytes("revc-lod", 8, h);

  int atomics = AtomicsOf(mi);
  for (int i = 0; i < atomics; i++) {
    RpAtomic *atomic = mi->m_atomics[i];
    if (atomic == nil)
      continue;
    RpGeometry *geo = RpAtomicGetGeometry(atomic);
    if (geo == nil)
      continue;

    int nv = RpGeometryGetNumVertices(geo);
    int nt = RpGeometryGetNumTriangles(geo);
    if (nv <= 0 || nt <= 0)
      continue;

    stats.numVertices += nv;
    stats.numTriangles += nt;
    h = HashBytes(&nv, 4, h);
    h = HashBytes(&nt, 4, h);

    RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
    RwV3d *verts = morph ? RpMorphTargetGetVertices(morph) : nil;
    if (verts == nil)
      continue;
    for (int v = 0; v < nv; v++) {
      const RwV3d &p = verts[v];
      if (p.x < stats.min.x)
        stats.min.x = p.x;
      if (p.y < stats.min.y)
        stats.min.y = p.y;
      if (p.z < stats.min.z)
        stats.min.z = p.z;
      if (p.x > stats.max.x)
        stats.max.x = p.x;
      if (p.y > stats.max.y)
        stats.max.y = p.y;
      if (p.z > stats.max.z)
        stats.max.z = p.z;
      h = HashFloat(p.x, h);
      h = HashFloat(p.y, h);
      h = HashFloat(p.z, h);
    }

    RpTriangle *tris = RpGeometryGetTriangles(geo);
    if (tris == nil)
      continue;
    for (int t = 0; t < nt; t++) {
      h = HashBytes(&tris[t].v[0], 2, h);
      h = HashBytes(&tris[t].v[1], 2, h);
      h = HashBytes(&tris[t].v[2], 2, h);
      h = HashBytes(&tris[t].matId, 2, h);
    }
  }

  h = HashFloat(stats.min.x, h);
  h = HashFloat(stats.min.y, h);
  h = HashFloat(stats.min.z, h);
  h = HashFloat(stats.max.x, h);
  h = HashFloat(stats.max.y, h);
  h = HashFloat(stats.max.z, h);
  uint32 generatorVersion = LOD_GENERATOR_VERSION;
  h = HashBytes(&generatorVersion, 4, h);

  stats.hash = h;
  return stats.numVertices != 0 && stats.numTriangles != 0;
}

static uint32 LevelHash(const SourceStats &stats, float detail) {
  uint64 h = HashFloat(detail, stats.hash);
  return (uint32)(h ^ (h >> 32));
}

/*
 * Clustering: a triangle whose three vertices fall into the same cell
 * disappears, everything else keeps the cell's average position, its averaged
 * and normalised normal, its average prelight colour and its material.
 */

struct Cluster {
  CVector posSum;
  CVector nrmSum;
  uint32 r, g, b, a;
  float u, v;
  uint32 count;
};

struct OutTri {
  uint16 v[3];
  uint16 mat;
};

static inline int UvBucket(float f) {
  int b = (int)floorf(f * 8.0f);
  return b & 0x7F;
}

static inline uint64 ClusterKey(int32 x, int32 y, int32 z, float u, float v,
                                uint32 mat) {
  uint64 key = (uint64)(x & 0x3FF);
  key |= (uint64)(y & 0x3FF) << 10;
  key |= (uint64)(z & 0x3FF) << 20;
  key |= (uint64)(mat & 0x3FFF) << 30;
  key |= (uint64)UvBucket(u) << 44;
  key |= (uint64)UvBucket(v) << 51;
  return key;
}

// The average colour of a texture, weighted by opacity: the untextured far
// levels are drawn with it in the vertex colour, so a red roof stays red
// instead of becoming the flat white a textureless material would give.
static CVector TextureAverage(RwTexture *tex) {
  std::unordered_map<RwTexture *, CVector>::iterator found =
      s_averageColour.find(tex);
  if (found != s_averageColour.end())
    return found->second;

  CVector col(1.0f, 1.0f, 1.0f);
  RwRaster *ras = tex->raster;
  if (ras != nil && ras->width > 0 && ras->height > 0 &&
      (ras->format & 0xF00) == 0x500) {
    uint8 *pixels = RwRasterLock(ras, 0, rwRASTERLOCKREAD);
    if (pixels != nil) {
      uint32 r = 0, g = 0, b = 0, n = 0;
      int stepX = ras->width > 32 ? ras->width / 32 : 1;
      int stepY = ras->height > 32 ? ras->height / 32 : 1;
      for (int y = 0; y < ras->height; y += stepY)
        for (int x = 0; x < ras->width; x += stepX) {
          uint8 *p = pixels + y * ras->stride + x * 4;
          if (p[3] < 128)
            continue;
          r += p[0];
          g += p[1];
          b += p[2];
          n++;
        }
      RwRasterUnlock(ras);
      if (n > 0) {
        col.x = (float)r / (255.0f * (float)n);
        col.y = (float)g / (255.0f * (float)n);
        col.z = (float)b / (255.0f * (float)n);
      }
    }
  }
  s_averageColour[tex] = col;
  return col;
}

static RpMaterial *WhiteMaterial(void) {
  if (s_whiteMaterial == nil) {
    s_whiteMaterial = RpMaterialCreate();
    s_whiteMaterial->color.red = 255;
    s_whiteMaterial->color.green = 255;
    s_whiteMaterial->color.blue = 255;
    s_whiteMaterial->color.alpha = 255;
    s_ownedMaterials.push_back(s_whiteMaterial);
  }
  return s_whiteMaterial;
}

// One material per texture for the whole session: the batches share them, so a
// batch never carries a copy and never forces a new pipeline state.
static RpMaterial *MaterialForTexture(RwTexture *tex) {
  if (tex == nil)
    return WhiteMaterial();
  std::unordered_map<RwTexture *, RpMaterial *>::iterator found =
      s_materialByTexture.find(tex);
  if (found != s_materialByTexture.end())
    return found->second;
  RpMaterial *mat = RpMaterialCreate();
  RpMaterialSetTexture(mat, tex);
  s_materialByTexture[tex] = mat;
  s_ownedMaterials.push_back(mat);
  return mat;
}

static inline uint8 ClampByte(float v) {
  int i = (int)(v + 0.5f);
  return (uint8)(i < 0 ? 0 : (i > 255 ? 255 : i));
}

// One model's stand-in at one level, clustered on its own. This is the cached
// article; the block merge below is what the map is drawn from.
static CLodProxy *BuildFromModel(CSimpleModelInfo *mi, const SourceStats &stats,
                                 float detail, int level) {
  CVector size = stats.max - stats.min;
  float diagonal = size.Magnitude();
  if (diagonal < 0.01f)
    return nil;

  if (detail < 0.05f)
    detail = 0.05f;
  if (detail > 3.0f)
    detail = 3.0f;
  float cellSize = diagonal / (32.0f * detail);
  if (cellSize < 0.01f)
    return nil;

  int atomics = AtomicsOf(mi);

  std::vector<RpMaterial *> materials;
  std::vector<std::vector<int>> matMap(atomics);

  bool srcNormals = false;
  bool srcPrelit = false;
  int texCoordSets = 0;

  for (int i = 0; i < atomics; i++) {
    RpAtomic *atomic = mi->m_atomics[i];
    if (atomic == nil)
      continue;
    RpGeometry *geo = RpAtomicGetGeometry(atomic);
    if (geo == nil)
      continue;

    uint32 flags = RpGeometryGetFlags(geo);
    if (flags & rpGEOMETRYNORMALS)
      srcNormals = true;
    if (flags & rpGEOMETRYPRELIT)
      srcPrelit = true;
    if (RpGeometryGetNumTexCoordSets(geo) > 0)
      texCoordSets = 1;

    int numMats = geo->matList.materials ? geo->matList.numMaterials : 0;
    matMap[i].assign(numMats > 0 ? numMats : 1, 0);
    for (int m = 0; m < numMats; m++) {
      RpMaterial *mat = RpGeometryGetMaterial(geo, m);
      if (mat == nil)
        continue;
      int found = -1;
      for (size_t k = 0; k < materials.size(); k++)
        if (materials[k] == mat) {
          found = (int)k;
          break;
        }
      if (found < 0) {
        found = (int)materials.size();
        materials.push_back(mat);
      }
      matMap[i][m] = found;
    }
  }

  std::unordered_map<uint64, uint32> lookup;
  lookup.reserve((size_t)stats.numVertices);
  std::vector<Cluster> clusters;
  clusters.reserve((size_t)stats.numVertices / 2 + 16);
  std::vector<OutTri> triangles;
  triangles.reserve((size_t)stats.numTriangles);

  for (int i = 0; i < atomics; i++) {
    RpAtomic *atomic = mi->m_atomics[i];
    if (atomic == nil)
      continue;
    RpGeometry *geo = RpAtomicGetGeometry(atomic);
    if (geo == nil)
      continue;

    int nv = RpGeometryGetNumVertices(geo);
    int nt = RpGeometryGetNumTriangles(geo);
    if (nv <= 0 || nt <= 0)
      continue;

    uint32 flags = RpGeometryGetFlags(geo);
    RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
    RwV3d *verts = morph ? RpMorphTargetGetVertices(morph) : nil;
    if (verts == nil)
      continue;
    RwV3d *normals =
        (flags & rpGEOMETRYNORMALS) ? RpMorphTargetGetVertexNormals(morph) : nil;
    RwRGBA *colours =
        (flags & rpGEOMETRYPRELIT) ? RpGeometryGetPreLightColors(geo) : nil;
    RwTexCoords *uv0 = nil;
    if (texCoordSets > 0)
      uv0 = RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);

    RpTriangle *tris = RpGeometryGetTriangles(geo);
    if (tris == nil)
      continue;

    for (int t = 0; t < nt; t++) {
      uint32 srcMat = tris[t].matId;
      int mat = 0;
      if (!matMap[i].empty() && srcMat < matMap[i].size())
        mat = matMap[i][srcMat];

      uint32 ids[3];
      bool valid = true;
      for (int c = 0; c < 3; c++) {
        uint16 vi = tris[t].v[c];
        if (vi >= nv) {
          valid = false;
          break;
        }
        const RwV3d &p = verts[vi];
        float u = uv0 ? uv0[vi].u : 0.0f;
        float v = uv0 ? uv0[vi].v : 0.0f;

        int32 cx = (int32)((p.x - stats.min.x) / cellSize);
        int32 cy = (int32)((p.y - stats.min.y) / cellSize);
        int32 cz = (int32)((p.z - stats.min.z) / cellSize);
        if (cx < 0)
          cx = 0;
        if (cy < 0)
          cy = 0;
        if (cz < 0)
          cz = 0;
        if (cx > 1023)
          cx = 1023;
        if (cy > 1023)
          cy = 1023;
        if (cz > 1023)
          cz = 1023;

        uint64 key = ClusterKey(cx, cy, cz, u, v, (uint32)mat);
        uint32 id;
        std::unordered_map<uint64, uint32>::iterator found = lookup.find(key);
        if (found == lookup.end()) {
          id = (uint32)clusters.size();
          if (id >= 0xFFFF) {
            valid = false;
            break;
          }
          Cluster cluster;
          memset(&cluster, 0, sizeof(cluster));
          cluster.u = u;
          cluster.v = v;
          clusters.push_back(cluster);
          lookup.insert(std::make_pair(key, id));
        } else
          id = found->second;
        ids[c] = id;

        Cluster &cluster = clusters[id];
        cluster.count++;
        cluster.posSum += CVector(p.x, p.y, p.z);
        if (normals)
          cluster.nrmSum +=
              CVector(normals[vi].x, normals[vi].y, normals[vi].z);
        if (colours) {
          cluster.r += colours[vi].red;
          cluster.g += colours[vi].green;
          cluster.b += colours[vi].blue;
          cluster.a += colours[vi].alpha;
        }
      }

      if (!valid)
        continue;
      // Fewer than three distinct clusters leaves nothing to draw.
      if (ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2])
        continue;

      OutTri tri;
      tri.v[0] = (uint16)ids[0];
      tri.v[1] = (uint16)ids[1];
      tri.v[2] = (uint16)ids[2];
      tri.mat = (uint16)mat;
      triangles.push_back(tri);
    }
  }

  if (clusters.empty() || triangles.empty() || clusters.size() > 0xFFFF ||
      materials.size() > 0xFFFF) {
    debug("lod: %s L%d: clustering left nothing usable\n", mi->GetModelName(),
          level + 1);
    return nil;
  }

  // Both the prelit colour and the normals are part of the vertex format: the
  // world pipeline multiplies by one and lights by the other, so a geometry
  // that carries neither is drawn black. Where the source has none, white and
  // up, never zero.
  uint32 flags = rpGEOMETRYNORMALS | rpGEOMETRYPRELIT | rpGEOMETRYTEXTURED |
                 (1 << 16);
  // The lighting flag decides whether the shader lights by the normals; take it
  // from the source so the stand-in shades like the model it stands for.
  for (int i = 0; i < atomics; i++) {
    RpAtomic *atomic = mi->m_atomics[i];
    if (atomic == nil || RpAtomicGetGeometry(atomic) == nil)
      continue;
    if (RpGeometryGetFlags(RpAtomicGetGeometry(atomic)) & rpGEOMETRYLIGHT)
      flags |= rpGEOMETRYLIGHT;
  }

  RpGeometry *geo =
      RpGeometryCreate((int32)clusters.size(), (int32)triangles.size(), flags);
  if (geo == nil)
    return nil;

  RpGeometryLock(geo, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                          rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKPOLYGONS |
                          rpGEOMETRYLOCKTEXCOORDS);

  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *outVerts = RpMorphTargetGetVertices(morph);
  RwV3d *outNormals = RpMorphTargetGetVertexNormals(morph);
  RwRGBA *outColours = RpGeometryGetPreLightColors(geo);
  RwTexCoords *outUv0 =
      RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);

  for (size_t v = 0; v < clusters.size(); v++) {
    const Cluster &cluster = clusters[v];
    float inv = cluster.count > 0 ? 1.0f / (float)cluster.count : 0.0f;
    CVector p = cluster.posSum * inv;
    outVerts[v].x = p.x;
    outVerts[v].y = p.y;
    outVerts[v].z = p.z;

    CVector n = cluster.nrmSum * inv;
    float len = n.Magnitude();
    if (len > 1e-4f)
      n *= 1.0f / len;
    else
      n = CVector(0.0f, 0.0f, 1.0f);
    outNormals[v].x = n.x;
    outNormals[v].y = n.y;
    outNormals[v].z = n.z;

    if (srcPrelit) {
      outColours[v].red = (uint8)(cluster.r / cluster.count);
      outColours[v].green = (uint8)(cluster.g / cluster.count);
      outColours[v].blue = (uint8)(cluster.b / cluster.count);
      outColours[v].alpha = (uint8)(cluster.a / cluster.count);
    } else {
      outColours[v].red = 255;
      outColours[v].green = 255;
      outColours[v].blue = 255;
      outColours[v].alpha = 255;
    }

    outUv0[v].u = cluster.u;
    outUv0[v].v = cluster.v;
  }

  RpTriangle *outTris = RpGeometryGetTriangles(geo);
  for (size_t t = 0; t < triangles.size(); t++) {
    outTris[t].v[0] = triangles[t].v[0];
    outTris[t].v[1] = triangles[t].v[1];
    outTris[t].v[2] = triangles[t].v[2];
    outTris[t].matId = triangles[t].mat;
  }

  for (size_t m = 0; m < materials.size(); m++)
    geo->matList.appendMaterial(materials[m]);

  geo->calculateBoundingSphere();
  RpGeometryUnlock(geo);

  CLodProxy *proxy = new CLodProxy;
  proxy->geometry = geo;
  proxy->numTriangles = (uint32)triangles.size();
  proxy->numVertices = (uint32)clusters.size();
  proxy->level = (uint8)level;
  CalcProxyBox(proxy);
  return proxy;
}

// File layout, little endian, only what the merge needs:
//   u32 magic, u32 version, u32 hash, u32 level, u32 flags
//   u32 numVerts, u32 numTris, u32 numMaterials
//   per material:  u8 length, bytes of the texture name
//   per vertex:    f32 pos[3], f32 normal[3], f32 uv[2], u8 rgba[4]
//   per triangle:  u16 v[3], u16 material
#define LOD_CACHE_MAGIC 0x4C4F4431u // "LOD1"

static bool WriteCache(CSimpleModelInfo *mi, const CLodProxy *proxy,
                       uint32 hash) {
  if (!EnsureCacheDir())
    return false;
  std::string path = CachePath(mi->GetModelName(), proxy->level, hash);

  FILE *file = fopen(path.c_str(), "wb");
  if (file == nil)
    return false;

  RpGeometry *geo = proxy->geometry;
  uint32 magic = LOD_CACHE_MAGIC;
  uint32 version = LOD_GENERATOR_VERSION;
  uint32 level = proxy->level;
  uint32 flags = RpGeometryGetFlags(geo) & 0x00FFFFFF;
  uint32 nv = RpGeometryGetNumVertices(geo);
  uint32 nt = RpGeometryGetNumTriangles(geo);
  uint32 nm = (uint32)geo->matList.numMaterials;

  bool ok = true;
  ok = ok && fwrite(&magic, 4, 1, file) == 1;
  ok = ok && fwrite(&version, 4, 1, file) == 1;
  ok = ok && fwrite(&hash, 4, 1, file) == 1;
  ok = ok && fwrite(&level, 4, 1, file) == 1;
  ok = ok && fwrite(&flags, 4, 1, file) == 1;
  ok = ok && fwrite(&nv, 4, 1, file) == 1;
  ok = ok && fwrite(&nt, 4, 1, file) == 1;
  ok = ok && fwrite(&nm, 4, 1, file) == 1;

  for (uint32 m = 0; ok && m < nm; m++) {
    RpMaterial *mat = RpGeometryGetMaterial(geo, m);
    RwTexture *tex = mat ? RpMaterialGetTexture(mat) : nil;
    const char *name = tex ? tex->name : "";
    uint8 len = (uint8)strlen(name);
    if (len > 31)
      len = 31;
    ok = ok && fwrite(&len, 1, 1, file) == 1;
    ok = ok && (len == 0 || fwrite(name, 1, len, file) == len);
  }

  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *verts = RpMorphTargetGetVertices(morph);
  RwV3d *normals = RpMorphTargetGetVertexNormals(morph);
  RwRGBA *colours = RpGeometryGetPreLightColors(geo);
  RwTexCoords *uv0 =
      RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);

  for (uint32 v = 0; ok && v < nv; v++) {
    float p[3] = {verts[v].x, verts[v].y, verts[v].z};
    float n[3] = {0.0f, 0.0f, 0.0f};
    if (normals) {
      n[0] = normals[v].x;
      n[1] = normals[v].y;
      n[2] = normals[v].z;
    }
    float uv[2] = {uv0 ? uv0[v].u : 0.0f, uv0 ? uv0[v].v : 0.0f};
    uint8 rgba[4] = {255, 255, 255, 255};
    if (colours) {
      rgba[0] = colours[v].red;
      rgba[1] = colours[v].green;
      rgba[2] = colours[v].blue;
      rgba[3] = colours[v].alpha;
    }
    ok = ok && fwrite(p, 4, 3, file) == 3;
    ok = ok && fwrite(n, 4, 3, file) == 3;
    ok = ok && fwrite(uv, 4, 2, file) == 2;
    ok = ok && fwrite(rgba, 1, 4, file) == 4;
  }

  RpTriangle *tris = RpGeometryGetTriangles(geo);
  for (uint32 t = 0; ok && t < nt; t++) {
    uint16 v[3] = {tris[t].v[0], tris[t].v[1], tris[t].v[2]};
    uint16 mat = tris[t].matId;
    ok = ok && fwrite(v, 2, 3, file) == 3;
    ok = ok && fwrite(&mat, 2, 1, file) == 1;
  }

  fclose(file);
  if (!ok) {
    remove(path.c_str());
    return false;
  }
  return true;
}

static RwTexture *FindTexture(CSimpleModelInfo *mi, const char *name) {
  if (name[0] == '\0')
    return nil;
  int slot = mi->GetTxdSlot();
  if (slot >= 0 && slot < CTxdStore::GetNumSlots()) {
    TxdDef *def = CTxdStore::GetSlot(slot);
    if (def && def->texDict) {
      RwTexture *tex = def->texDict->find(name);
      if (tex)
        return tex;
    }
  }
  // The generic dictionary is searched through the texture find callback.
  return rw::Texture::findCB(name);
}

static CLodProxy *LoadCache(CSimpleModelInfo *mi, int level, uint32 hash) {
  std::string path = CachePath(mi->GetModelName(), level, hash);
  FILE *file = fopen(path.c_str(), "rb");
  if (file == nil)
    return nil;

  uint32 magic = 0, version = 0, fileHash = 0, fileLevel = 0, flags = 0;
  uint32 nv = 0, nt = 0, nm = 0;
  bool ok = true;
  ok = ok && fread(&magic, 4, 1, file) == 1;
  ok = ok && fread(&version, 4, 1, file) == 1;
  ok = ok && fread(&fileHash, 4, 1, file) == 1;
  ok = ok && fread(&fileLevel, 4, 1, file) == 1;
  ok = ok && fread(&flags, 4, 1, file) == 1;
  ok = ok && fread(&nv, 4, 1, file) == 1;
  ok = ok && fread(&nt, 4, 1, file) == 1;
  ok = ok && fread(&nm, 4, 1, file) == 1;

  if (!ok || magic != LOD_CACHE_MAGIC || version != LOD_GENERATOR_VERSION ||
      fileHash != hash || (int)fileLevel != level || nv == 0 ||
      nv > 200000 || nt == 0 || nt > 400000 || nm > 256 ||
      (flags & ~0x00FFFFFFu) != 0) {
    fclose(file);
    if (magic == LOD_CACHE_MAGIC)
      debug("lod: %s L%d: ignoring a stale or broken cache file\n",
            mi->GetModelName(), level + 1);
    return nil;
  }

  std::vector<std::string> matNames(nm);
  for (uint32 m = 0; ok && m < nm; m++) {
    uint8 len = 0;
    ok = ok && fread(&len, 1, 1, file) == 1;
    if (!ok)
      break;
    char name[32];
    if (len > 31)
      len = 31;
    ok = ok && (len == 0 || fread(name, 1, len, file) == len);
    if (!ok)
      break;
    name[len] = '\0';
    matNames[m] = name;
  }
  if (!ok) {
    fclose(file);
    return nil;
  }

  RpGeometry *geo = RpGeometryCreate((int32)nv, (int32)nt, flags);
  if (geo == nil) {
    fclose(file);
    return nil;
  }
  RpGeometryLock(geo, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                          rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKPOLYGONS |
                          rpGEOMETRYLOCKTEXCOORDS);

  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *verts = RpMorphTargetGetVertices(morph);
  RwV3d *normals = RpMorphTargetGetVertexNormals(morph);
  RwRGBA *colours = RpGeometryGetPreLightColors(geo);
  RwTexCoords *uv0 =
      RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);

  for (uint32 v = 0; ok && v < nv; v++) {
    float p[3], n[3], uv[2];
    uint8 rgba[4];
    ok = ok && fread(p, 4, 3, file) == 3;
    ok = ok && fread(n, 4, 3, file) == 3;
    ok = ok && fread(uv, 4, 2, file) == 2;
    ok = ok && fread(rgba, 1, 4, file) == 4;
    if (!ok)
      break;
    verts[v].x = p[0];
    verts[v].y = p[1];
    verts[v].z = p[2];
    if (normals) {
      normals[v].x = n[0];
      normals[v].y = n[1];
      normals[v].z = n[2];
    }
    if (uv0) {
      uv0[v].u = uv[0];
      uv0[v].v = uv[1];
    }
    if (colours) {
      colours[v].red = rgba[0];
      colours[v].green = rgba[1];
      colours[v].blue = rgba[2];
      colours[v].alpha = rgba[3];
    }
  }

  RpTriangle *tris = RpGeometryGetTriangles(geo);
  for (uint32 t = 0; ok && t < nt; t++) {
    uint16 v[3], mat;
    ok = ok && fread(v, 2, 3, file) == 3;
    ok = ok && fread(&mat, 2, 1, file) == 1;
    if (!ok)
      break;
    if (v[0] >= nv || v[1] >= nv || v[2] >= nv || mat >= nm) {
      ok = false;
      break;
    }
    tris[t].v[0] = v[0];
    tris[t].v[1] = v[1];
    tris[t].v[2] = v[2];
    tris[t].matId = mat;
  }

  // A file that has extra bytes is not one of ours.
  if (ok && fgetc(file) != EOF)
    ok = false;
  fclose(file);

  if (!ok) {
    RpGeometryDestroy(geo);
    debug("lod: %s L%d: cache file was truncated, generating again\n",
          mi->GetModelName(), level + 1);
    return nil;
  }

  for (uint32 m = 0; m < nm; m++) {
    RpMaterial *mat = RpMaterialCreate();
    RwTexture *tex = FindTexture(mi, matNames[m].c_str());
    if (tex)
      RpMaterialSetTexture(mat, tex);
    geo->matList.appendMaterial(mat);
    RpMaterialDestroy(mat);
  }

  geo->calculateBoundingSphere();
  RpGeometryUnlock(geo);

  CLodProxy *proxy = new CLodProxy;
  proxy->geometry = geo;
  proxy->numTriangles = nt;
  proxy->numVertices = nv;
  proxy->level = (uint8)level;
  CalcProxyBox(proxy);
  return proxy;
}

static void DestroyProxy(CLodProxy *proxy) {
  if (proxy == nil)
    return;
  if (proxy->geometry)
    RpGeometryDestroy(proxy->geometry);
  delete proxy;
}

static void EnsureTables(void) {
  if ((int)s_proxy[LEVEL_L1].size() != MODELINFOSIZE) {
    for (int level = 0; level < LEVELS; level++)
      s_proxy[level].assign(MODELINFOSIZE, (CLodProxy *)nil);
    s_gaveUp.assign(MODELINFOSIZE, 0);
  }
  if (s_batches[LEVEL_L1].empty()) {
    for (int level = 0; level < LEVELS; level++)
      s_batches[level].assign(NUM_BLOCK_SLOTS, Batch());
  }
}

// Drops the merge sources of one level: the memory is only needed while the
// level's blocks are being built.
static void FreeLevelProxies(int level) {
  if (level < 0 || level >= LEVELS)
    return;
  for (size_t i = 0; i < s_proxy[level].size(); i++) {
    if (s_proxy[level][i] != nil) {
      DestroyProxy(s_proxy[level][i]);
      s_proxy[level][i] = nil;
    }
  }
}

bool Eligible(CSimpleModelInfo *mi) {
  if (!Generated() || mi == nil || !mi->IsBuilding())
    return false;
  // The authored stand-ins are not drawn at all in this mode; nothing to build.
  if (mi->m_isLodModel)
    return false;

  CColModel *col = mi->GetColModel();
  if (col != nil)
    return col->boundingSphere.radius >= MIN_LOD_RADIUS;

  // A mod model without collision: the loaded geometry is the only size there
  // is, and while it is not loaded there is nothing to build a stand-in from.
  if (mi->m_atomics[0] != nil) {
    RwSphere *sphere = RpAtomicGetBoundingSphere(mi->m_atomics[0]);
    return sphere != nil && sphere->radius >= MIN_LOD_RADIUS;
  }
  return false;
}

/*
 * The merge: the model's stand-in, at the placement, clustered into the block's
 * cells.
 */

struct BatchBuild {
  int level;
  CVector origin;
  float cell;
  bool textured;
  std::unordered_map<uint64, uint32> lookup;
  std::vector<Cluster> clusters;
  std::vector<OutTri> triangles;
  std::vector<RpMaterial *> materials;
  std::unordered_map<RpMaterial *, uint32> materialIndex;
};

// One material per batch, whatever the source models do: the untextured levels
// share one white material, and the textured level one per texture. Without
// this a batch would carry every instance's copy of every material and cost one
// draw call each.
static uint32 BatchMaterial(BatchBuild &bb, RpMaterial *material) {
  std::unordered_map<RpMaterial *, uint32>::iterator found =
      bb.materialIndex.find(material);
  if (found != bb.materialIndex.end())
    return found->second;
  uint32 id = (uint32)bb.materials.size();
  bb.materials.push_back(material);
  bb.materialIndex[material] = id;
  return id;
}

// Appends one instance as a box: the model's bounds at its placement, in one
// colour, merged through the same cells as everything else.
static void MergeBoxInstance(BatchBuild &bb, const Instance &inst,
                             CLodProxy *proxy) {
  RpGeometry *geo = proxy->geometry;
  int numMats = geo->matList.numMaterials;

  // The colour of the box: what its materials and their textures average to.
  CVector avg(0.0f, 0.0f, 0.0f);
  int counted = 0;
  for (int m = 0; m < numMats; m++) {
    RpMaterial *mat = RpGeometryGetMaterial(geo, m);
    RwTexture *tex = mat ? RpMaterialGetTexture(mat) : nil;
    // A material without a texture (a model whose dictionary is not there)
    // falls back to the baked lighting of the source, never to flat white.
    CVector col = tex ? TextureAverage(tex) : proxy->avgPrelit;
    if (mat != nil) {
      col.x *= mat->color.red / 255.0f;
      col.y *= mat->color.green / 255.0f;
      col.z *= mat->color.blue / 255.0f;
    }
    avg += col;
    counted++;
  }
  if (counted > 0)
    avg *= 1.0f / (float)counted;
  else
    avg = proxy->avgPrelit;

  uint32 matId = BatchMaterial(bb, WhiteMaterial());

  // The eight corners in world space, then the world axis aligned box around
  // them: a rotated building is still one box, which is all it is worth.
  CVector boxMin(1e30f, 1e30f, 1e30f);
  CVector boxMax(-1e30f, -1e30f, -1e30f);
  for (int c = 0; c < 8; c++) {
    CVector p((c & 1) ? proxy->bmax.x : proxy->bmin.x,
              (c & 2) ? proxy->bmax.y : proxy->bmin.y,
              (c & 4) ? proxy->bmax.z : proxy->bmin.z);
    CVector world(inst.pos.x + inst.right.x * p.x + inst.forward.x * p.y +
                      inst.up.x * p.z,
                  inst.pos.y + inst.right.y * p.x + inst.forward.y * p.y +
                      inst.up.y * p.z,
                  inst.pos.z + inst.right.z * p.x + inst.forward.z * p.y +
                      inst.up.z * p.z);
    if (world.x < boxMin.x)
      boxMin.x = world.x;
    if (world.y < boxMin.y)
      boxMin.y = world.y;
    if (world.z < boxMin.z)
      boxMin.z = world.z;
    if (world.x > boxMax.x)
      boxMax.x = world.x;
    if (world.y > boxMax.y)
      boxMax.y = world.y;
    if (world.z > boxMax.z)
      boxMax.z = world.z;
  }

  uint8 r = ClampByte(avg.x * 255.0f);
  uint8 g = ClampByte(avg.y * 255.0f);
  uint8 b = ClampByte(avg.z * 255.0f);
  if (r == 0 && g == 0 && b == 0) {
    r = 32;
    g = 32;
    b = 32;
  }

  float invCell = 1.0f / bb.cell;
  uint32 corner[8];
  for (int c = 0; c < 8; c++) {
    CVector world((c & 1) ? boxMax.x : boxMin.x, (c & 2) ? boxMax.y : boxMin.y,
                  (c & 4) ? boxMax.z : boxMin.z);
    CVector local = world - bb.origin;
    int32 cx = (int32)floorf((local.x + 512.0f) * invCell);
    int32 cy = (int32)floorf((local.y + 512.0f) * invCell);
    int32 cz = (int32)floorf((local.z + 256.0f) * invCell);
    if (cx < 0)
      cx = 0;
    if (cy < 0)
      cy = 0;
    if (cz < 0)
      cz = 0;
    if (cx > 1023)
      cx = 1023;
    if (cy > 1023)
      cy = 1023;
    if (cz > 1023)
      cz = 1023;
    uint64 key = ClusterKey(cx, cy, cz, 0.0f, 0.0f, matId);
    uint32 id;
    std::unordered_map<uint64, uint32>::iterator found = bb.lookup.find(key);
    if (found == bb.lookup.end()) {
      id = (uint32)bb.clusters.size();
      if (id >= 0xFFFF)
        return;
      Cluster cluster;
      memset(&cluster, 0, sizeof(cluster));
      bb.clusters.push_back(cluster);
      bb.lookup.insert(std::make_pair(key, id));
    } else
      id = found->second;
    corner[c] = id;

    Cluster &cluster = bb.clusters[id];
    cluster.count++;
    cluster.posSum += world;
    // Box faces are lit by their own normal; the corner gets the box's.
    CVector n(world.x - (boxMin.x + boxMax.x) * 0.5f,
              world.y - (boxMin.y + boxMax.y) * 0.5f,
              world.z - (boxMin.z + boxMax.z) * 0.5f);
    cluster.nrmSum += n;
    cluster.r += r;
    cluster.g += g;
    cluster.b += b;
    cluster.a += 255;
  }

  // Six faces, two triangles each. A face whose corners collapsed into fewer
  // than three cells is dropped by the same rule as everywhere else.
  static const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1},
                                  {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
  for (int f = 0; f < 6; f++) {
    uint32 a = corner[faces[f][0]], b2 = corner[faces[f][1]];
    uint32 c = corner[faces[f][2]], d = corner[faces[f][3]];
    if (a != b2 && b2 != c && a != c) {
      OutTri tri;
      tri.v[0] = (uint16)a;
      tri.v[1] = (uint16)b2;
      tri.v[2] = (uint16)c;
      tri.mat = (uint16)matId;
      bb.triangles.push_back(tri);
    }
    if (a != c && c != d && a != d) {
      OutTri tri;
      tri.v[0] = (uint16)a;
      tri.v[1] = (uint16)c;
      tri.v[2] = (uint16)d;
      tri.mat = (uint16)matId;
      bb.triangles.push_back(tri);
    }
  }
}

// Appends one instance's stand-in to the batch, in block-local cluster space.
static void MergeInstance(BatchBuild &bb, const Instance &inst,
                          CLodProxy *proxy) {
  // A model the size of a district is not a building: one box for it would be
  // a wall of colour across the map. Those keep their own shape at every level.
  CVector size = proxy->bmax - proxy->bmin;
  bool fits = size.x < 200.0f && size.y < 200.0f && size.z < 200.0f;
  if (BoxLevel(bb.level) && fits) {
    MergeBoxInstance(bb, inst, proxy);
    return;
  }
  RpGeometry *geo = proxy->geometry;
  int nv = RpGeometryGetNumVertices(geo);
  int nt = RpGeometryGetNumTriangles(geo);
  if (nv <= 0 || nt <= 0)
    return;

  uint32 flags = RpGeometryGetFlags(geo);
  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *verts = morph ? RpMorphTargetGetVertices(morph) : nil;
  RwV3d *normals =
      (flags & rpGEOMETRYNORMALS) ? RpMorphTargetGetVertexNormals(morph) : nil;
  RwRGBA *colours =
      (flags & rpGEOMETRYPRELIT) ? RpGeometryGetPreLightColors(geo) : nil;
  RwTexCoords *uv0 = (flags & rpGEOMETRYTEXTURED)
                         ? RpGeometryGetVertexTexCoords(
                               geo, rwTEXTURECOORDINATEINDEX0)
                         : nil;
  RpTriangle *tris = RpGeometryGetTriangles(geo);
  if (verts == nil || tris == nil)
    return;

  // What each of this model's materials adds on top of the vertex colour. The
  // textured level keeps its textures, so only the material tint is baked; the
  // untextured levels bake the average colour of the texture as well, which is
  // what stands in for it there.
  int numMats = geo->matList.numMaterials;
  std::vector<CVector> factor(numMats > 0 ? numMats : 1);
  std::vector<uint32> matId(numMats > 0 ? numMats : 1);
  for (int m = 0; m < numMats; m++) {
    RpMaterial *mat = RpGeometryGetMaterial(geo, m);
    RwTexture *tex = mat ? RpMaterialGetTexture(mat) : nil;
    matId[m] = BatchMaterial(bb, bb.textured ? MaterialForTexture(tex)
                                             : WhiteMaterial());
    CVector f(1.0f, 1.0f, 1.0f);
    if (mat != nil) {
      f.x *= mat->color.red / 255.0f;
      f.y *= mat->color.green / 255.0f;
      f.z *= mat->color.blue / 255.0f;
    }
    if (!bb.textured) {
      CVector avg = tex ? TextureAverage(tex) : CVector(1.0f, 1.0f, 1.0f);
      f.x *= avg.x;
      f.y *= avg.y;
      f.z *= avg.z;
    }
    factor[m] = f;
  }

  float invCell = 1.0f / bb.cell;
  for (int t = 0; t < nt; t++) {
    int mat = (int)tris[t].matId < numMats ? (int)tris[t].matId : 0;
    CVector f = factor[mat];
    uint32 ids[3];
    bool valid = true;
    for (int c = 0; c < 3; c++) {
      uint16 vi = tris[t].v[c];
      if (vi >= nv) {
        valid = false;
        break;
      }
      const RwV3d &p = verts[vi];
      CVector world(inst.pos.x + inst.right.x * p.x + inst.forward.x * p.y +
                        inst.up.x * p.z,
                    inst.pos.y + inst.right.y * p.x + inst.forward.y * p.y +
                        inst.up.y * p.z,
                    inst.pos.z + inst.right.z * p.x + inst.forward.z * p.y +
                        inst.up.z * p.z);
      CVector local = world - bb.origin;

      int32 cx = (int32)floorf((local.x + 512.0f) * invCell);
      int32 cy = (int32)floorf((local.y + 512.0f) * invCell);
      int32 cz = (int32)floorf((local.z + 256.0f) * invCell);
      if (cx < 0)
        cx = 0;
      if (cy < 0)
        cy = 0;
      if (cz < 0)
        cz = 0;
      if (cx > 1023)
        cx = 1023;
      if (cy > 1023)
        cy = 1023;
      if (cz > 1023)
        cz = 1023;

      float u = bb.textured && uv0 ? uv0[vi].u : 0.0f;
      float v = bb.textured && uv0 ? uv0[vi].v : 0.0f;
      uint64 key = ClusterKey(cx, cy, cz, u, v, matId[mat]);
      uint32 id;
      std::unordered_map<uint64, uint32>::iterator found = bb.lookup.find(key);
      if (found == bb.lookup.end()) {
        id = (uint32)bb.clusters.size();
        if (id >= 0xFFFF) {
          valid = false;
          break;
        }
        Cluster cluster;
        memset(&cluster, 0, sizeof(cluster));
        cluster.u = u;
        cluster.v = v;
        bb.clusters.push_back(cluster);
        bb.lookup.insert(std::make_pair(key, id));
      } else
        id = found->second;
      ids[c] = id;

      Cluster &cluster = bb.clusters[id];
      cluster.count++;
      cluster.posSum += world;
      if (normals) {
        CVector n(normals[vi].x, normals[vi].y, normals[vi].z);
        cluster.nrmSum +=
            CVector(inst.right.x * n.x + inst.forward.x * n.y + inst.up.x * n.z,
                    inst.right.y * n.x + inst.forward.y * n.y + inst.up.y * n.z,
                    inst.right.z * n.x + inst.forward.z * n.y +
                        inst.up.z * n.z);
      }
      float cr = colours ? (float)colours[vi].red : 255.0f;
      float cg = colours ? (float)colours[vi].green : 255.0f;
      float cb = colours ? (float)colours[vi].blue : 255.0f;
      float ca = colours ? (float)colours[vi].alpha : 255.0f;
      cluster.r += ClampByte(cr * f.x);
      cluster.g += ClampByte(cg * f.y);
      cluster.b += ClampByte(cb * f.z);
      cluster.a += ClampByte(ca);
    }

    if (!valid)
      continue;
    if (ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2])
      continue;

    OutTri tri;
    tri.v[0] = (uint16)ids[0];
    tri.v[1] = (uint16)ids[1];
    tri.v[2] = (uint16)ids[2];
    tri.mat = (uint16)matId[mat];
    bb.triangles.push_back(tri);
  }
}

static void DestroyBatch(Batch &batch) {
  if (batch.atomic != nil) {
    RwFrame *frame = RpAtomicGetFrame(batch.atomic);
    RpAtomicDestroy(batch.atomic);
    if (frame)
      RwFrameDestroy(frame);
    batch.atomic = nil;
  }
  batch.geometry = nil; // owned by the atomic
  batch.tris = 0;
  batch.draws = 0;
  batch.centre = CVector(0.0f, 0.0f, 0.0f);
  batch.radius = 0.0f;
  batch.pending.clear();
}

// Turns the merged clusters into one atomic in world space. Textured levels
// keep a material per texture (deduplicated, shared for the session); the rest
// are a single white material and carry their colour in the vertices.
static bool FinishBatch(Batch &batch, BatchBuild &bb) {
  if (bb.clusters.empty() || bb.triangles.empty()) {
    batch.state = BATCH_GAVEUP;
    return false;
  }

  // One draw call per material, in material order, so a batch changes state
  // once per texture and never in the middle of a building.
  std::sort(bb.triangles.begin(), bb.triangles.end(),
            [](const OutTri &a, const OutTri &b) { return a.mat < b.mat; });

  std::vector<RpMaterial *> used;
  std::vector<int> remap(bb.materials.size(), -1);
  for (size_t t = 0; t < bb.triangles.size(); t++) {
    uint16 m = bb.triangles[t].mat;
    if (m >= remap.size())
      return false;
    if (remap[m] < 0) {
      remap[m] = (int)used.size();
      used.push_back(bb.materials[m]);
    }
  }

  uint32 flags = rpGEOMETRYNORMALS | rpGEOMETRYPRELIT;
  if (bb.textured)
    flags |= rpGEOMETRYTEXTURED | (1 << 16);

  RpGeometry *geo =
      RpGeometryCreate((int32)bb.clusters.size(), (int32)bb.triangles.size(),
                       flags);
  if (geo == nil)
    return false;

  RpGeometryLock(geo, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                          rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKPOLYGONS |
                          rpGEOMETRYLOCKTEXCOORDS);

  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *outVerts = RpMorphTargetGetVertices(morph);
  RwV3d *outNormals = RpMorphTargetGetVertexNormals(morph);
  RwRGBA *outColours = RpGeometryGetPreLightColors(geo);
  RwTexCoords *outUv0 =
      bb.textured
          ? RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0)
          : nil;

  CVector centre(0.0f, 0.0f, 0.0f);
  for (size_t v = 0; v < bb.clusters.size(); v++) {
    const Cluster &cluster = bb.clusters[v];
    float inv = cluster.count > 0 ? 1.0f / (float)cluster.count : 0.0f;
    CVector p = cluster.posSum * inv;
    outVerts[v].x = p.x;
    outVerts[v].y = p.y;
    outVerts[v].z = p.z;
    centre += p;

    CVector n = cluster.nrmSum * inv;
    float len = n.Magnitude();
    if (len > 1e-4f)
      n *= 1.0f / len;
    else
      n = CVector(0.0f, 0.0f, 1.0f);
    outNormals[v].x = n.x;
    outNormals[v].y = n.y;
    outNormals[v].z = n.z;

    outColours[v].red = (uint8)(cluster.r / cluster.count);
    outColours[v].green = (uint8)(cluster.g / cluster.count);
    outColours[v].blue = (uint8)(cluster.b / cluster.count);
    outColours[v].alpha = (uint8)(cluster.a / cluster.count);
    if (outColours[v].red == 0 && outColours[v].green == 0 &&
        outColours[v].blue == 0) {
      // A pitch black vertex is never right; the darkest a surface can be is
      // dark. This is the last line of defence against a black stand-in.
      outColours[v].red = 32;
      outColours[v].green = 32;
      outColours[v].blue = 32;
    }

    if (outUv0) {
      outUv0[v].u = cluster.u;
      outUv0[v].v = cluster.v;
    }
  }
  centre *= 1.0f / (float)bb.clusters.size();

  RpTriangle *outTris = RpGeometryGetTriangles(geo);
  for (size_t t = 0; t < bb.triangles.size(); t++) {
    outTris[t].v[0] = bb.triangles[t].v[0];
    outTris[t].v[1] = bb.triangles[t].v[1];
    outTris[t].v[2] = bb.triangles[t].v[2];
    outTris[t].matId = (uint16)remap[bb.triangles[t].mat];
  }

  for (size_t m = 0; m < used.size(); m++)
    geo->matList.appendMaterial(used[m]);

  geo->calculateBoundingSphere();
  RpGeometryUnlock(geo);

  RpAtomic *atomic = RpAtomicCreate();
  if (atomic == nil) {
    RpGeometryDestroy(geo);
    return false;
  }
  RpAtomicSetGeometry(atomic, geo, 0);

  // The geometry is already in world space, so the frame has to be a real
  // identity matrix with its local-to-world cache brought up to date: a fresh
  // frame's LTM is not valid until the frame is updated, and the pipeline reads
  // it for every draw.
  RwFrame *frame = RwFrameCreate();
  RwMatrix *matrix = RwFrameGetMatrix(frame);
  RwMatrixSetIdentity(matrix);
  RwFrameUpdateObjects(frame);
  RpAtomicSetFrame(atomic, frame);
#ifdef EXTENDED_PIPELINES
  CustomPipes::AttachWorldPipe(atomic);
#endif

  DestroyBatch(batch);
  batch.atomic = atomic;
  batch.geometry = geo;
  batch.tris = (uint32)bb.triangles.size();
  batch.draws = (uint32)used.size();
  batch.centre = centre;
  batch.radius = RpAtomicGetBoundingSphere(atomic)->radius;
  batch.state = BATCH_BUILT;
  batch.pending.clear();
  batch.retries = 0;

  s_builtBlocks[bb.level]++;
  s_builtTris[bb.level] += (int)batch.tris;
  s_builtDraws[bb.level] += (int)batch.draws;
  return true;
}

// A tile needs the model *and* its texture dictionary: the colour of every
// surface is read from its texture, and a model can be streamed without it.
static void RequestBlockModel(int32 id) {
  CBaseModelInfo *base = CModelInfo::GetModelInfo(id);
  if (base != nil && base->IsSimple()) {
    int txd = ((CSimpleModelInfo *)base)->GetTxdSlot();
    if (txd >= 0 && !CStreaming::HasTxdLoaded(txd))
      CStreaming::RequestTxd(txd, STREAMFLAGS_PRIORITY);
  }
  if (!CStreaming::HasModelLoaded(id))
    CStreaming::RequestModel(id, STREAMFLAGS_PRIORITY);
}

static bool HasTxdForModel(int32 id) {
  CBaseModelInfo *base = CModelInfo::GetModelInfo(id);
  if (base == nil || !base->IsSimple())
    return true;
  int txd = ((CSimpleModelInfo *)base)->GetTxdSlot();
  return txd < 0 || CStreaming::HasTxdLoaded(txd);
}

// Builds (or finishes building) one block. Returns true when the batch is done.
static bool BuildBatchOnce(int level, int bx, int by) {
  Batch *batch = FindBatch(level, bx, by);
  if (batch == nil)
    return false;
  int slot = SlotIndex(bx, by);
  if (s_blockInstances[slot] == 0) {
    batch->state = BATCH_EMPTY;
    return true;
  }
  if (batch->state == BATCH_BUILT || batch->state == BATCH_GAVEUP)
    return true;

  BatchBuild bb;
  bb.level = level;
  bb.origin = CVector((float)bx * BLOCK_SIZE, (float)by * BLOCK_SIZE, 0.0f);
  bb.cell = s_cellSize[level];
  bb.textured = TexturedLevel(level);

  batch->pending.clear();
  int missing = 0;
  int requested = 0;

  for (size_t i = 0; i < s_instances.size(); i++) {
    const Instance &inst = s_instances[i];
    if (BlockCoord(inst.pos.x) != bx || BlockCoord(inst.pos.y) != by)
      continue;

    CSimpleModelInfo *mi =
        (CSimpleModelInfo *)CModelInfo::GetModelInfo(inst.model);
    if (mi == nil) {
      missing++;
      continue;
    }
    CLodProxy *proxy = s_proxy[level][inst.model];
    if (proxy == nil) {
      if (s_gaveUp[inst.model]) {
        missing++;
        continue;
      }
      if (!CStreaming::HasModelLoaded(inst.model) ||
          !HasTxdForModel(inst.model)) {
        batch->pending.push_back(inst.model);
        requested++;
        missing++;
        continue;
      }
      SourceStats stats;
      if (!CollectSource(mi, stats)) {
        s_gaveUp[inst.model] = 1;
        missing++;
        continue;
      }
      uint32 hash = LevelHash(stats, Detail[level]);
      proxy = LoadCache(mi, level, hash);
      bool fromCache = proxy != nil;
      if (proxy == nil)
        proxy = BuildFromModel(mi, stats, Detail[level], level);
      if (proxy == nil) {
        s_gaveUp[inst.model] = 1;
        missing++;
        continue;
      }
      if (proxy->numTriangles > stats.numTriangles) {
        // A stand-in that is not smaller is not a stand-in at all.
        DestroyProxy(proxy);
        s_gaveUp[inst.model] = 1;
        missing++;
        continue;
      }
      if (!fromCache)
        WriteCache(mi, proxy, hash);
      s_proxy[level][inst.model] = proxy;
    }
    MergeInstance(bb, inst, proxy);
  }

  // Only a model that is still loading is worth waiting for: a model that has
  // no usable stand-in is skipped and the block is built without it, or nothing
  // would ever be built on a map with one such model in it.
  if (!batch->pending.empty() && batch->retries < MAX_BLOCK_RETRIES) {
    batch->retries++;
    batch->missing = (uint16)Min(missing, 65535);
    batch->state = BATCH_WORKING;
    return false;
  }

  batch->retries = 0;
  batch->missing = 0;
  if (!FinishBatch(*batch, bb))
    batch->state = BATCH_GAVEUP;
  return true;
}

/*
 * Seed and update
 */

static void CollectInstances(void) {
  s_instances.clear();
  for (int i = 0; i < NUM_BLOCK_SLOTS; i++)
    s_blockInstances[i] = 0;
  for (int level = 0; level < LEVELS; level++) {
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
      Batch &b = s_batches[level][i];
      if (b.geometry != nil || b.atomic != nil)
        DestroyBatch(b);
      b.state = BATCH_EMPTY;
      b.retries = 0;
      b.pending.clear();
    }
  }

  auto consider = [&](CEntity *e) {
    int id = e->GetModelIndex();
    if (id < 0 || id >= MODELINFOSIZE)
      return;
    CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(id);
    if (!Eligible(mi))
      return;

    // Interior geometry (the mall, the hotel, the bank, ...) is placed in the
    // world where the building stands, but it is only visible to a player who
    // is inside that area. The far scenery is drawn from every side of the
    // building, so an interior must never be part of it: it would stick out of
    // the walls. Nothing is lost - an interior that is visible is also within
    // the detail distance, where the entities themselves are drawn.
    if (e->m_area != AREA_MAIN_MAP && e->m_area != AREA_EVERYWHERE) {
      s_interiorInstances++;
      return;
    }

    Instance inst;
    inst.model = id;
    inst.area = e->m_area;
    CMatrix &m = e->GetMatrix();
    inst.right = m.GetRight();
    inst.forward = m.GetForward();
    inst.up = m.GetUp();
    inst.pos = m.GetPosition();
    s_instances.push_back(inst);

    for (int level = 0; level < LEVELS; level++) {
      int bx = BlockCoord(inst.pos.x);
      int by = BlockCoord(inst.pos.y);
      if (!SlotInRange(bx, by))
        continue;
      int slot = SlotIndex(bx, by);
      if (s_blockInstances[slot] < 65535)
        s_blockInstances[slot]++;
    }
  };

  CPool<CBuilding> *buildings = CPools::GetBuildingPool();
  if (buildings)
    for (int i = 0; i < buildings->GetSize(); i++)
      if (CBuilding *b = buildings->GetSlot(i))
        consider(b);
  CPool<CTreadable> *treadables = CPools::GetTreadablePool();
  if (treadables)
    for (int i = 0; i < treadables->GetSize(); i++)
      if (CTreadable *t = treadables->GetSlot(i))
        consider(t);
  CDummyPool *dummies = CPools::GetDummyPool();
  if (dummies)
    for (int i = 0; i < dummies->GetSize(); i++)
      if (CDummy *d = dummies->GetSlot(i))
        consider(d);
}

static int CountBlocks(void) {
  int n = 0;
  for (int i = 0; i < NUM_BLOCK_SLOTS; i++)
    if (s_blockInstances[i] > 0)
      n++;
  return n;
}

// The map has to be covered before the first frame is drawn: the coarsest level
// is built for every block of the map, loading the models it needs in batches
// instead of waiting for the streamer frame by frame.
static void SweepCoarsest(void) {
  float start = NowMs();
  const int level = LEVEL_L4;
  int built = 0;

  // Every model the coarsest blocks are made of, once each.
  std::vector<int32> need;
  need.reserve(s_instances.size());
  {
    std::vector<uint8> seen(MODELINFOSIZE, 0);
    for (size_t i = 0; i < s_instances.size(); i++) {
      int32 id = s_instances[i].model;
      if (id < 0 || id >= MODELINFOSIZE || seen[id])
        continue;
      seen[id] = 1;
      need.push_back(id);
    }
  }

  // Stream them in bounded batches: nothing is drawn yet, so the streamer may
  // work flat out, but a model that will not load must not hold the game.
  int streamed = 0;
  for (int round = 0; round < 4096; round++) {
    int requested = 0;
    for (size_t k = 0; k < need.size() && requested < LOAD_SWEEP_BATCH; k++)
      if (!CStreaming::HasModelLoaded(need[k])) {
        RequestBlockModel(need[k]);
        requested++;
        streamed++;
      }
    if (requested == 0)
      break;
    CStreaming::LoadAllRequestedModels(false);
    if (NowMs() - start > LOAD_SWEEP_CAP_MS) {
      debug("lod: the coarsest sweep stopped streaming at the %d ms cap, %d "
            "models asked for\n",
            (int)LOAD_SWEEP_CAP_MS, streamed);
      break;
    }
  }

  // Now build the blocks, one at a time, asking again for whatever the block
  // still needs: the streamer cannot hold the whole map at once, but it can
  // hold one block's models for long enough to merge them.
  for (int by = -BLOCK_RANGE; by < BLOCK_RANGE; by++)
    for (int bx = -BLOCK_RANGE; bx < BLOCK_RANGE; bx++) {
      if (s_blockInstances[SlotIndex(bx, by)] == 0)
        continue;
      for (int round = 0; round < 64; round++) {
        if (BuildBatchOnce(level, bx, by)) {
          built++;
          break;
        }
        Batch *block = FindBatch(level, bx, by);
        if (block == nil || block->pending.empty())
          break;
        for (size_t k = 0; k < block->pending.size(); k++)
          RequestBlockModel(block->pending[k]);
        block->pending.clear();
        CStreaming::LoadAllRequestedModels(false);
        if (NowMs() - start > LOAD_SWEEP_CAP_MS) {
          debug("lod: the coarsest sweep gave up at the %d ms cap\n",
                (int)LOAD_SWEEP_CAP_MS);
          return;
        }
      }
    }

  debug("lod: coarsest sweep: %d models, %d blocks, %d triangles, %d draw "
        "calls, %.0f ms\n",
        (int)need.size(), built, s_builtTris[level], s_builtDraws[level],
        NowMs() - start);
}

// Asks the streamer for the map's authored stand-ins, a few at a time: after a
// switch to original mode they are the far scenery and should not wait for the
// round robin of the big building lists to reach them.
static void QueueAuthoredStandIns(void) {
  s_warmup.clear();
  for (int id = 0; id < MODELINFOSIZE; id++) {
    CBaseModelInfo *base = CModelInfo::GetModelInfo(id);
    if (base == nil || !base->IsSimple())
      continue;
    CSimpleModelInfo *mi = (CSimpleModelInfo *)base;
    if (!mi->m_isLodModel)
      continue;
    if (!CStreaming::HasModelLoaded(id))
      s_warmup.push_back(id);
  }
  debug("lod: mode original: %d authored stand-ins to stream\n",
        (int)s_warmup.size());
}

void SwitchMode(int8 mode) {
  mode = mode == LOD_MODE_ORIGINAL ? LOD_MODE_ORIGINAL : LOD_MODE_GENERATED;
  ModeIndex = mode;
  if (mode == ActiveMode)
    return;

  // Everything on screen belongs to the mode being left: drop it, and let the
  // other one take over from the next frame. Nothing is reloaded and the game
  // is not restarted - the map's own stand-in entities are always in the world,
  // and the generated chain rebuilds from its cache.
  Invalidate();
  ActiveMode = mode;
  if (Wanted()) {
    SeedAtLevelLoad();
  } else {
    QueueAuthoredStandIns();
  }
  debug("lod: mode %s, live\n",
        ActiveMode == LOD_MODE_ORIGINAL ? "original" : "generated");
}

void SeedAtLevelLoad(void) {
  if (!Wanted())
    return;
  EnsureTables();
  ClampDistances();

  for (int i = 0; i < MODELINFOSIZE; i++)
    s_gaveUp[i] = 0;
  for (int level = 0; level < LEVELS; level++) {
    FreeLevelProxies(level);
    s_builtBlocks[level] = 0;
    s_builtTris[level] = 0;
    s_builtDraws[level] = 0;
  }

  s_interiorInstances = 0;
  CollectInstances();

  // An authored stand-in that is not a big building is only drawn where the
  // sector scan reaches, so it is worth knowing whether the map has any.
  int standIns = 0, looseStandIns = 0;
  for (int id = 0; id < MODELINFOSIZE; id++) {
    CBaseModelInfo *base = CModelInfo::GetModelInfo(id);
    if (base == nil || !base->IsSimple())
      continue;
    CSimpleModelInfo *mi = (CSimpleModelInfo *)base;
    if (!mi->m_isLodModel)
      continue;
    standIns++;
    if (!mi->m_isBigBuilding)
      looseStandIns++;
  }
  debug("lod: %d authored stand-in models, %d of them not big buildings\n",
        standIns, looseStandIns);

  s_seedInstances = (int)s_instances.size();
  s_seedBlocks[0] = CountBlocks();
  debug("lod: %d interior instances are not part of the far scenery (their "
        "area is only visible from inside)\n",
        s_interiorInstances);

  s_seedStart = (uint32)NowMs();
  s_seedPending = true;

  debug("lod: %d instances in %d blocks: L1 %.0f+ (detail %.2f), L2 %.0f+ "
        "(%.2f), L3 %.0f+ (%.2f), L4 %.0f+ (%.2f), world draw %.0f m\n",
        s_seedInstances, s_seedBlocks[0], SwitchDistance(),
        Detail[LEVEL_L1], FarDistanceClamped(), Detail[LEVEL_L2],
        CoarseDistanceClamped(), Detail[LEVEL_L3], WorldDrawDistance(),
        Detail[LEVEL_L4], WorldDrawDistance());
  debug("lod: %d instances of the map's authored stand-in models are placed "
        "and not drawn in this mode\n",
        SkippedStandIns);

  // The far map first, while the level is still loading.
  SweepCoarsest();
  FreeLevelProxies(LEVEL_L4);
}

void Update(void) {
  // Original mode after a switch: the authored stand-ins stream in over the
  // next few ticks instead of all at once.
  if (!s_warmup.empty()) {
    int asked = 0;
    while (!s_warmup.empty() && asked < 16) {
      int32 id = s_warmup.back();
      if (CStreaming::HasModelLoaded(id)) {
        s_warmup.pop_back();
        continue;
      }
      CStreaming::RequestModel(id, STREAMFLAGS_PRIORITY);
      s_warmup.pop_back();
      asked++;
    }
  }

  if (!Wanted())
    return;
  if (s_batches[LEVEL_L1].empty())
    return;

  uint32 frame = CTimer::GetFrameCounter();
  if (frame != s_budgetFrame) {
    s_budgetFrame = frame;
    s_budgetSpent = 0.0f;
  }

  // The frame's draws marked what they wanted. Build those, and only those: no
  // tick ever walks every block of the map on its own.
  int built = 0;
  int requested = 0;
  uint32 startCycles = CTimer::GetCurrentTimeInCycles();
  for (int level = 0; level < LEVELS && built < MAX_FRAME_BUILDS; level++) {
    for (int i = 0; i < NUM_BLOCK_SLOTS && built < MAX_FRAME_BUILDS; i++) {
      Batch &batch = s_batches[level][i];
      if (batch.state != BATCH_WANTED && batch.state != BATCH_WORKING)
        continue;

      float elapsed = (CTimer::GetCurrentTimeInCycles() - startCycles) /
                      (float)CTimer::GetCyclesPerMillisecond();
      if (s_budgetSpent + elapsed > FRAME_BUDGET_MS)
        return;
      startCycles = CTimer::GetCurrentTimeInCycles();

      if (!batch.pending.empty() && requested < MAX_PROXY_REQUESTS_PER_TICK) {
        for (size_t k = 0; k < batch.pending.size() &&
                           requested < MAX_PROXY_REQUESTS_PER_TICK;
             k++) {
          RequestBlockModel(batch.pending[k]);
          requested++;
        }
        // Clear the list: the next attempt finds out what arrived.
        batch.pending.clear();
        s_budgetSpent += (CTimer::GetCurrentTimeInCycles() - startCycles) /
                         (float)CTimer::GetCyclesPerMillisecond();
        continue;
      }

      int by = i / BLOCK_CELLS - BLOCK_RANGE;
      int bx = i % BLOCK_CELLS - BLOCK_RANGE;
      if (BuildBatchOnce(level, bx, by))
        built++;
      s_budgetSpent += (CTimer::GetCurrentTimeInCycles() - startCycles) /
                       (float)CTimer::GetCyclesPerMillisecond();
    }
  }

  // A level with nothing left to build gives its merge sources back.
  if (built == 0) {
    for (int level = 0; level < LEVELS; level++) {
      bool busy = false;
      for (int i = 0; i < NUM_BLOCK_SLOTS && !busy; i++)
        busy = s_batches[level][i].state == BATCH_WANTED ||
               s_batches[level][i].state == BATCH_WORKING;
      if (!busy)
        FreeLevelProxies(level);
    }
  }

  if (s_seedPending) {
    bool any = false;
    for (int level = 0; level < LEVELS && !any; level++)
      for (int i = 0; i < NUM_BLOCK_SLOTS && !any; i++)
        any = s_batches[level][i].state == BATCH_WANTED ||
              s_batches[level][i].state == BATCH_WORKING;
    if (!any) {
      s_seedPending = false;
      debug("lod: chain done in %u ms: L1 %d blocks/%d tris/%d draws, L2 "
            "%d/%d/%d, L3 %d/%d/%d, L4 %d/%d/%d\n",
            (uint32)NowMs() - s_seedStart, s_builtBlocks[LEVEL_L1],
            s_builtTris[LEVEL_L1], s_builtDraws[LEVEL_L1],
            s_builtBlocks[LEVEL_L2], s_builtTris[LEVEL_L2],
            s_builtDraws[LEVEL_L2], s_builtBlocks[LEVEL_L3],
            s_builtTris[LEVEL_L3], s_builtDraws[LEVEL_L3],
            s_builtBlocks[LEVEL_L4], s_builtTris[LEVEL_L4],
            s_builtDraws[LEVEL_L4]);
    }
  }
}

/*
 * Drawing
 */

// The distance from the camera to a tile's box in the ground plane, so a tile
// the camera stands in is at 0 and one far away is at its real distance.
static float BlockDistance(int bx, int by, const CVector &cam) {
  float originX = (float)bx * BLOCK_SIZE;
  float originY = (float)by * BLOCK_SIZE;
  float dx = 0.0f, dy = 0.0f;
  if (cam.x < originX)
    dx = originX - cam.x;
  else if (cam.x > originX + BLOCK_SIZE)
    dx = cam.x - (originX + BLOCK_SIZE);
  if (cam.y < originY)
    dy = originY - cam.y;
  else if (cam.y > originY + BLOCK_SIZE)
    dy = cam.y - (originY + BLOCK_SIZE);
  return sqrtf(dx * dx + dy * dy);
}

void Render(void) {
  LastFrameMs = 0.0f;
  LastFrameDraws = 0;
  if (!Wanted() || s_instances.empty())
    return;
  if (s_batches[LEVEL_L1].empty())
    return;

  uint32 startCycles = CTimer::GetCurrentTimeInCycles();

  CVector cam = TheCamera.GetPosition();

  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  SetCullMode(rwCULLMODECULLBACK);
  SetAmbientColours();
  DeActivateDirectional();

  int drew = 0;
  for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
    if (s_blockInstances[i] == 0)
      continue;
    int by = i / BLOCK_CELLS - BLOCK_RANGE;
    int bx = i % BLOCK_CELLS - BLOCK_RANGE;

    // The tile the camera stands in is the detail models' business: it is
    // smaller than the detail distance, so drawing it here would put coarse
    // surfaces on top of the walls they stand for.
    float d = BlockDistance(bx, by, cam);
    float farCorner = sqrtf(SQR(fmaxf(Abs(cam.x - (bx * BLOCK_SIZE)),
                                    Abs(cam.x - (bx * BLOCK_SIZE + BLOCK_SIZE))))
                            + SQR(fmaxf(Abs(cam.y - (by * BLOCK_SIZE)),
                                        Abs(cam.y - (by * BLOCK_SIZE + BLOCK_SIZE)))));
    if (farCorner <= SwitchDistance())
      continue;

    // The level this tile's distance asks for.
    int want = LevelAt(d < SwitchDistance() ? SwitchDistance() : d);

    // Draw the finest level that exists for this tile. A level that is not
    // built yet falls through to the coarser one, so the map is covered from
    // the first frame and never has a hole in it.
    bool drawn = false;
    for (int level = want; level < LEVELS && !drawn; level++) {
      Batch &batch = s_batches[level][i];
      if (batch.state != BATCH_BUILT)
        continue;
      if (!TheCamera.IsSphereVisible(batch.centre, batch.radius))
        continue;
      RpAtomicRender(batch.atomic);
      drew++;
      drawn = true;
    }
    // Whether the tile was drawn by a coarser level standing in or not, the
    // level its distance asks for is requested: the chain has to refine.
    Batch &wantBatch = s_batches[want][i];
    if (wantBatch.state == BATCH_EMPTY || wantBatch.state == BATCH_GAVEUP) {
      float half = BLOCK_SIZE * 0.7072f;
      CVector centre((float)bx * BLOCK_SIZE + half,
                     (float)by * BLOCK_SIZE + half, 100.0f);
      if (TheCamera.IsSphereVisible(centre, half + 300.0f)) {
        wantBatch.state = BATCH_WANTED;
        wantBatch.retries = 0;
      }
    }
  }
  LastFrameDraws = drew;
  LastFrameMs = (CTimer::GetCurrentTimeInCycles() - startCycles) /
                (float)CTimer::GetCyclesPerMillisecond();

  // What the chain costs, once in a while, and only when it changed.
  static int reported;
  static uint32 lastFrame;
  uint32 frame = CTimer::GetRenderFrameCounter();
  if (frame - lastFrame > 256) {
    lastFrame = frame;
    int builtBlocks = 0, tris = 0, draws = 0;
    for (int level = 0; level < LEVELS; level++)
      for (int i = 0; i < NUM_BLOCK_SLOTS; i++)
        if (s_batches[level][i].state == BATCH_BUILT) {
          builtBlocks++;
          tris += (int)s_batches[level][i].tris;
          draws += (int)s_batches[level][i].draws;
        }
    int wanted = 0, working = 0, pending = 0, gaveUp = 0;
    for (int level = 0; level < LEVELS; level++)
      for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
        const Batch &b = s_batches[level][i];
        if (b.state == BATCH_WANTED)
          wanted++;
        else if (b.state == BATCH_WORKING) {
          working++;
          pending += (int)b.pending.size();
        } else if (b.state == BATCH_GAVEUP)
          gaveUp++;
      }
    if (builtBlocks != reported) {
      reported = builtBlocks;
      debug("lod: %d blocks built (%d triangles, %d draw calls), %d drawn this "
            "frame, %d wanted, %d working (%d models), %d gave up\n",
            builtBlocks, tris, draws, drew, wanted, working, pending, gaveUp);
    }
  }
}

void Invalidate(void) {
  for (int level = 0; level < LEVELS; level++) {
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
      Batch &batch = s_batches[level][i];
      if (batch.atomic != nil || batch.geometry != nil)
        DestroyBatch(batch);
      batch.state = BATCH_EMPTY;
      batch.retries = 0;
      batch.pending.clear();
    }
    FreeLevelProxies(level);
  }
  s_instances.clear();
  s_seedPending = false;
}

void Shutdown(void) {
  Invalidate();
  for (size_t i = 0; i < s_ownedMaterials.size(); i++) {
    if (s_ownedMaterials[i] == s_whiteMaterial)
      s_whiteMaterial = nil;
    RpMaterialSetTexture(s_ownedMaterials[i], nil);
    RpMaterialDestroy(s_ownedMaterials[i]);
  }
  s_ownedMaterials.clear();
  s_materialByTexture.clear();
  s_averageColour.clear();
  s_whiteMaterial = nil;
}
} // namespace LodGen
