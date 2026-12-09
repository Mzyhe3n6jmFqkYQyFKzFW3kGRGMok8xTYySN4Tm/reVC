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
#include "DummyObject.h"
#include "FileMgr.h"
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

// The radius the world is drawn to, scaled by [Display] DrawDistance. Every far
// model is its own draw call now, so the base is below the reach the authored
// LOD models had (they covered whole city blocks with one model); the slider
// can still push it past that when a machine has the room.
#define WORLD_DRAW_DISTANCE_BASE 1200.0f

// A model smaller than this is a prop, not scenery: it keeps its own draw
// distance and never gets a proxy. 10 m of radius is a 20 m wide object.
#define MIN_LOD_RADIUS 10.0f

// Clustering cells across the diagonal per detail unit. Detail 1.0 gives 32
// cells, the medium setting the menu offers by default.
#define CELLS_PER_DETAIL 32.0f

// Bump when the clusterer or the file format changes. It is part of the cache
// hash, so old files are ignored instead of misread.
#define LOD_GENERATOR_VERSION 2u

// The background pass: at most this many proxies per tick and this much wall
// clock time (whichever runs out first). The game keeps its frame time.
#define MAX_FRAME_GENERATIONS 1
#define FRAME_BUDGET_MS 2.0f

// How many extra models may be in the streamer because a proxy needs them.
#define MAX_PROXY_LOADS_IN_FLIGHT 3
#define MAX_PROXY_REQUESTS_PER_TICK 2

// The loading-time L2 sweep may push harder, because nothing is being drawn,
// but never so hard that a broken model keeps the loading screen forever.
#define LOAD_SWEEP_BATCH 32
#define LOAD_SWEEP_CAP_MS 30000

// Give up on a model that will not load within this many ticks.
#define MAX_LOAD_RETRIES 600

namespace LodGen {
int8 ModeIndex = LOD_MODE_GENERATED;
int8 ActiveMode = LOD_MODE_GENERATED;
bool Started = false;

bool Enabled = true;
int32 Levels = 2;
int8 LevelsShown = 1;
float Detail = 1.0f;
float CoarseDetail = 0.35f;
float Distance = 700.0f;
float FarDistance = 1200.0f;
float Fade = 40.0f;
int SkippedStandIns = 0;

bool Generated(void) { return ActiveMode == LOD_MODE_GENERATED; }

bool Wanted(void) { return Generated() && Enabled; }

struct Slot {
  CLodProxy *proxy[2];
  // Per level: queued, gave up, waiting for the model to load.
  uint8 queued;
  uint8 gaveUp;
  uint8 awaiting;
  uint16 retries[2];
};

struct QueueItem {
  int32 id;
  uint8 level;
};

static std::vector<Slot> s_slots;
static std::vector<QueueItem> s_queue;

// The per-frame generation budget is spent across all the logic ticks of one
// rendered frame, not per tick: a frame that catches up on ticks must not do
// two or three budgets worth of work.
static uint32 s_budgetFrame;
static float s_budgetSpent;

// The seed pass and its numbers: how long the far map took to cover, and how
// much of the background pass ran.
static bool s_seedPending = false;
static uint32 s_seedStart;
static int s_seedPlaced;
static int s_seedQueued[2];
static int s_seedGenerated[2];
static int s_seedCached[2];
static int s_seedSkipped[2];
static float s_seedFarthest;
static uint32 s_proxyBytes;

float WorldDrawDistance(void) {
  float scale = CRenderer::ms_lodDistScale;
  if (scale <= 0.0f)
    scale = 1.0f;
  return WORLD_DRAW_DISTANCE_BASE * scale;
}

float SwitchDistance(void) {
  float d = Distance;
  float ceiling = WorldDrawDistance() - Fade;
  if (d > ceiling)
    d = ceiling;
  if (d < 50.0f)
    d = 50.0f;
  return d;
}

float FarDistanceClamped(void) {
  float far = FarDistance;
  float ceiling = WorldDrawDistance();
  float floor = SwitchDistance() + 50.0f;
  if (far > ceiling)
    far = ceiling;
  if (far < floor)
    far = floor;
  return far;
}

void ClampDistances(void) {
  float ceiling = WorldDrawDistance() - Fade;
  if (Distance > ceiling)
    Distance = ceiling;
  if (Distance < 50.0f)
    Distance = 50.0f;
  if (FarDistance > WorldDrawDistance())
    FarDistance = WorldDrawDistance();
  if (FarDistance < Distance + 50.0f)
    FarDistance = Distance + 50.0f;
  if (Levels < 1)
    Levels = 1;
  if (Levels > 2)
    Levels = 2;
  LevelsShown = Levels >= 2 ? 1 : 0;
}

static void EnsureTables(void) {
  if ((int)s_slots.size() != MODELINFOSIZE) {
    s_slots.assign(MODELINFOSIZE, Slot());
    s_queue.clear();
  }
}

static void SetProxy(CSimpleModelInfo *mi, int level, CLodProxy *proxy) {
  if (mi != nil)
    mi->m_lodProxy[level] = proxy;
}

CLodProxy *GetProxy(int modelIndex, int level) {
  if (modelIndex < 0 || modelIndex >= (int)s_slots.size() || level < 0 ||
      level > 1)
    return nil;
  return s_slots[modelIndex].proxy[level];
}

bool Eligible(CSimpleModelInfo *mi) {
  if (!Generated() || mi == nil || !mi->IsBuilding())
    return false;
  // The authored stand-ins are not drawn at all any more; nothing to proxy.
  if (mi->m_isLodModel)
    return false;

  CColModel *col = mi->GetColModel();
  if (col != nil)
    return col->boundingSphere.radius >= MIN_LOD_RADIUS;

  // A mod model without collision: the loaded geometry is the only size there
  // is, and while it is not loaded there is nothing to build a proxy from.
  if (mi->m_atomics[0] != nil) {
    RwSphere *sphere = RpAtomicGetBoundingSphere(mi->m_atomics[0]);
    return sphere != nil && sphere->radius >= MIN_LOD_RADIUS;
  }
  return false;
}

/*
 * Clustering
 */

struct Cluster {
  CVector posSum;
  CVector nrmSum;
  uint32 r, g, b, a;
  float u, v, u2, v2;
  uint32 count;
};

struct OutTri {
  uint16 v[3];
  uint16 mat;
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

struct SourceStats {
  CVector min, max;
  uint32 numVertices;
  uint32 numTriangles;
  uint64 hash;
  uint32 hash32;
};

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

  int atomics = mi->m_numAtomics;
  // atomics[2] is where a big building keeps the pointer to its related model
  // instead of a third atomic, so never read it as geometry there.
  if (mi->m_isBigBuilding && atomics > 2)
    atomics = 2;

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

static inline int UvBucket(float f) {
  int b = (int)floorf(f * 8.0f);
  return b & 0x7F;
}

static inline uint64 ClusterKey(int32 x, int32 y, int32 z, float u, float v,
                                uint32 mat) {
  uint64 key = (uint64)(x & 0x3FF);
  key |= (uint64)(y & 0x3FF) << 10;
  key |= (uint64)(z & 0x3FF) << 20;
  key |= (uint64)UvBucket(u) << 30;
  key |= (uint64)UvBucket(v) << 37;
  key |= (uint64)(mat & 0xFFFF) << 44;
  return key;
}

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
  float cellSize = diagonal / (CELLS_PER_DETAIL * detail);
  if (cellSize < 0.01f)
    return nil;

  int atomics = mi->m_numAtomics;
  if (mi->m_isBigBuilding && atomics > 2)
    atomics = 2;

  // The material lists of all atomics are merged into one, because the output
  // geometry has a single list and every triangle keeps its texture.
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
    int sets = RpGeometryGetNumTexCoordSets(geo);
    if (sets > texCoordSets)
      texCoordSets = sets;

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
    RwTexCoords *uv0 = nil, *uv1 = nil;
    if (texCoordSets > 0)
      uv0 = RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);
    if (texCoordSets > 1)
      uv1 = RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX1);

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
        auto it = lookup.find(key);
        if (it == lookup.end()) {
          id = (uint32)clusters.size();
          Cluster cluster;
          memset(&cluster, 0, sizeof(cluster));
          cluster.u = u;
          cluster.v = v;
          cluster.u2 = uv1 ? uv1[vi].u : 0.0f;
          cluster.v2 = uv1 ? uv1[vi].v : 0.0f;
          clusters.push_back(cluster);
          lookup.insert(std::make_pair(key, id));
        } else
          id = it->second;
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
    debug("lod: %s: clustering left nothing usable\n", mi->GetModelName());
    return nil;
  }

  bool ownedWhite = false;
  RpMaterial *white = nil;
  if (materials.empty()) {
    white = RpMaterialCreate();
    materials.push_back(white);
    ownedWhite = true;
  }

  // The world pipeline reads both the prelit colour and the normals from the
  // vertex format, and a geometry that carries neither is drawn black. A mod
  // model can be missing them, so the proxy always supplies both: white where
  // the source had no prelit, straight up where it had no normals.
  uint32 flags = rpGEOMETRYTEXTURED | rpGEOMETRYNORMALS | rpGEOMETRYPRELIT;
  int sets = texCoordSets < 1 ? 1 : (texCoordSets > 1 ? 2 : texCoordSets);
  flags |= (uint32)(sets << 16);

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
  RwTexCoords *outUv1 =
      sets > 1 ? RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX1)
               : nil;

  for (size_t v = 0; v < clusters.size(); v++) {
    const Cluster &cluster = clusters[v];
    float inv = cluster.count > 0 ? 1.0f / (float)cluster.count : 0.0f;
    CVector p = cluster.posSum * inv;
    outVerts[v].x = p.x;
    outVerts[v].y = p.y;
    outVerts[v].z = p.z;
    if (srcNormals) {
      CVector n = cluster.nrmSum * inv;
      float len = n.Magnitude();
      if (len > 1e-4f)
        n *= 1.0f / len;
      else
        n = CVector(0.0f, 0.0f, 1.0f);
      outNormals[v].x = n.x;
      outNormals[v].y = n.y;
      outNormals[v].z = n.z;
    } else {
      outNormals[v].x = 0.0f;
      outNormals[v].y = 0.0f;
      outNormals[v].z = 1.0f;
    }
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
    if (outUv1 != nil) {
      outUv1[v].u = cluster.u2;
      outUv1[v].v = cluster.v2;
    }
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
  if (ownedWhite)
    RpMaterialDestroy(white);

  geo->calculateBoundingSphere();
  RpGeometryUnlock(geo);

  RpAtomic *atomic = RpAtomicCreate();
  if (atomic == nil) {
    RpGeometryDestroy(geo);
    return nil;
  }
  RpAtomicSetGeometry(atomic, geo, 0);
  RpAtomicSetFrame(atomic, RwFrameCreate());
#ifdef EXTENDED_PIPELINES
  CustomPipes::AttachWorldPipe(atomic);
#endif

  CLodProxy *proxy = new CLodProxy;
  proxy->geometry = geo;
  proxy->atomic = atomic;
  proxy->numTriangles = (uint32)triangles.size();
  proxy->numVertices = (uint32)clusters.size();
  proxy->level = (uint8)level;
  return proxy;
}

/*
 * Cache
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

// File layout, little endian, only what the geometry needs:
//   u32 magic, u32 version, u32 hash, u32 level, u32 flags
//   u32 numVerts, u32 numTris, u32 numMaterials
//   per material:  u8 length, bytes of the texture name
//   per vertex:    f32 pos[3], f32 normal[3], f32 uv[2], f32 uv2[2], u8 rgba[4]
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
  RwTexCoords *uv1 =
      RpGeometryGetNumTexCoordSets(geo) > 1
          ? RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX1)
          : nil;

  for (uint32 v = 0; ok && v < nv; v++) {
    float p[3] = {verts[v].x, verts[v].y, verts[v].z};
    float n[3] = {0.0f, 0.0f, 0.0f};
    if (normals) {
      n[0] = normals[v].x;
      n[1] = normals[v].y;
      n[2] = normals[v].z;
    }
    float uv[2] = {uv0 ? uv0[v].u : 0.0f, uv0 ? uv0[v].v : 0.0f};
    float uv2[2] = {uv1 ? uv1[v].u : 0.0f, uv1 ? uv1[v].v : 0.0f};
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
    ok = ok && fwrite(uv2, 4, 2, file) == 2;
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

  int sets = RpGeometryGetNumTexCoordSets(geo);
  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *verts = RpMorphTargetGetVertices(morph);
  RwV3d *normals = RpMorphTargetGetVertexNormals(morph);
  RwRGBA *colours = RpGeometryGetPreLightColors(geo);
  RwTexCoords *uv0 = sets > 0
                         ? RpGeometryGetVertexTexCoords(
                               geo, rwTEXTURECOORDINATEINDEX0)
                         : nil;
  RwTexCoords *uv1 = sets > 1
                         ? RpGeometryGetVertexTexCoords(
                               geo, rwTEXTURECOORDINATEINDEX1)
                         : nil;

  for (uint32 v = 0; ok && v < nv; v++) {
    float p[3], n[3], uv[2], uv2[2];
    uint8 rgba[4];
    ok = ok && fread(p, 4, 3, file) == 3;
    ok = ok && fread(n, 4, 3, file) == 3;
    ok = ok && fread(uv, 4, 2, file) == 2;
    ok = ok && fread(uv2, 4, 2, file) == 2;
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
    if (uv1) {
      uv1[v].u = uv2[0];
      uv1[v].v = uv2[1];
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

  RpAtomic *atomic = RpAtomicCreate();
  if (atomic == nil) {
    RpGeometryDestroy(geo);
    return nil;
  }
  RpAtomicSetGeometry(atomic, geo, 0);
  RpAtomicSetFrame(atomic, RwFrameCreate());
#ifdef EXTENDED_PIPELINES
  CustomPipes::AttachWorldPipe(atomic);
#endif

  CLodProxy *proxy = new CLodProxy;
  proxy->geometry = geo;
  proxy->atomic = atomic;
  proxy->numTriangles = nt;
  proxy->numVertices = nv;
  proxy->level = (uint8)level;
  return proxy;
}

/*
 * Queue and generation
 */

static void DestroyProxy(CLodProxy *proxy) {
  if (proxy == nil)
    return;
  if (proxy->atomic)
    RpAtomicDestroy(proxy->atomic);
  if (proxy->geometry)
    RpGeometryDestroy(proxy->geometry);
  delete proxy;
}

static uint32 ProxyBytes(const CLodProxy *proxy) {
  return proxy->numVertices * (12 + 12 + 8 + 8 + 4) +
         proxy->numTriangles * 8 + proxy->geometry->matList.numMaterials * 64;
}

static float LevelDetailOf(int level) {
  return level == LEVEL_L2 ? CoarseDetail : Detail;
}

// Reads the cache or builds the proxy for one level. Nil means there is
// nothing worth drawing at that level (too many triangles, or no cache and no
// geometry), and the caller marks the level as given up.
static CLodProxy *MakeProxy(CSimpleModelInfo *mi, const SourceStats &stats,
                            int level, bool *fromCache) {
  uint32 hash = LevelHash(stats, LevelDetailOf(level));
  CLodProxy *proxy = LoadCache(mi, level, hash);
  *fromCache = proxy != nil;
  if (proxy == nil)
    proxy = BuildFromModel(mi, stats, LevelDetailOf(level), level);

  if (proxy != nil && proxy->numTriangles > stats.numTriangles) {
    // A stand-in that is not smaller is not a stand-in at all; the next level
    // up is used instead.
    debug("lod: %s L%d: %u tris is not less than the model's %u, skipped\n",
          mi->GetModelName(), level + 1, proxy->numTriangles,
          stats.numTriangles);
    DestroyProxy(proxy);
    return nil;
  }
  if (proxy == nil) {
    debug("lod: %s L%d: no proxy, the next level is used\n",
          mi->GetModelName(), level + 1);
    return nil;
  }

  if (!*fromCache)
    WriteCache(mi, proxy, hash);
  return proxy;
}

void RequestProxy(int modelIndex, int level) {
  if (!Wanted() || modelIndex < 0 || modelIndex >= MODELINFOSIZE ||
      level < 0 || level > 1)
    return;
  EnsureTables();
  Slot &slot = s_slots[modelIndex];
  uint8 bit = 1 << level;
  if (slot.proxy[level] != nil || (slot.queued & bit) ||
      (slot.gaveUp & bit))
    return;
  slot.queued |= bit;
  slot.retries[level] = 0;
  QueueItem item;
  item.id = modelIndex;
  item.level = (uint8)level;
  s_queue.push_back(item);
}

// Generates one queued item whose model is loaded. Returns false when the item
// was not taken (still waiting for the streamer).
static bool GenerateLoaded(int index, int level) {
  Slot &slot = s_slots[index];
  uint8 bit = 1 << level;
  CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(index);
  if (mi == nil || !mi->IsBuilding()) {
    slot.queued &= ~bit;
    slot.gaveUp |= bit;
    return true;
  }

  SourceStats stats;
  if (!CollectSource(mi, stats)) {
    slot.queued &= ~bit;
    slot.gaveUp |= bit;
    if (s_seedPending)
      s_seedSkipped[level]++;
    return true;
  }

  bool fromCache = false;
  uint32 startCycles = CTimer::GetCurrentTimeInCycles();
  CLodProxy *proxy = MakeProxy(mi, stats, level, &fromCache);
  if (proxy == nil) {
    slot.queued &= ~bit;
    slot.gaveUp |= bit;
    if (s_seedPending)
      s_seedSkipped[level]++;
    return true;
  }

  slot.proxy[level] = proxy;
  slot.queued &= ~bit;
  slot.awaiting &= ~bit;
  SetProxy(mi, level, proxy);
  s_proxyBytes += ProxyBytes(proxy);
  if (s_seedPending) {
    if (fromCache)
      s_seedCached[level]++;
    else
      s_seedGenerated[level]++;
  }

  float ratio = stats.numTriangles > 0
                    ? 100.0f * (float)proxy->numTriangles /
                          (float)stats.numTriangles
                    : 0.0f;
  float millis = (CTimer::GetCurrentTimeInCycles() - startCycles) /
                 (float)CTimer::GetCyclesPerMillisecond();
  debug("lod: %s L%d: %u -> %u tris (%.1f%%), %.1f ms, %s\n",
        mi->GetModelName(), level + 1, stats.numTriangles,
        proxy->numTriangles, ratio, millis, fromCache ? "cache" : "generated");
  return true;
}

static void DropQueueItem(size_t k) { s_queue.erase(s_queue.begin() + k); }

// The loading-time pass: the far map is covered before the player sees it.
// Models are requested in batches and loaded back to back, so this does not
// pay the per-frame streaming delay.
static float NowMs(void) {
  using namespace std::chrono;
  static steady_clock::time_point base = steady_clock::now();
  return duration_cast<microseconds>(steady_clock::now() - base).count() /
         1000.0f;
}

static void LoadSweep(void) {
  float start = NowMs();
  int done = 0;
  while (!s_queue.empty() && s_queue.front().level == LEVEL_L2) {
    if (NowMs() - start > LOAD_SWEEP_CAP_MS) {
      debug("lod: L2 sweep stopped at the %d ms cap with %d models left\n",
            LOAD_SWEEP_CAP_MS, (int)s_queue.size());
      break;
    }

    size_t limit = Min(s_queue.size(), (size_t)LOAD_SWEEP_BATCH);
    for (size_t k = 0; k < limit; k++) {
      int id = s_queue[k].id;
      if (!CStreaming::HasModelLoaded(id))
        CStreaming::RequestModel(id, STREAMFLAGS_PRIORITY);
    }
    CStreaming::LoadAllRequestedModels(false);

    int taken = 0;
    for (size_t k = 0; k < limit && k < s_queue.size();) {
      QueueItem item = s_queue[k];
      if (item.level != LEVEL_L2)
        break;
      if (!CStreaming::HasModelLoaded(item.id)) {
        // Could not be brought in; leave it for the background pass.
        k += 1;
        continue;
      }
      GenerateLoaded(item.id, item.level);
      DropQueueItem(k);
      taken++;
      done++;
    }
    if (taken == 0) {
      // Nothing in this batch would load; stop hammering this batch and let
      // the background pass retry with its own give-up counter.
      debug("lod: L2 sweep: a batch would not load, leaving the rest\n");
      break;
    }
  }
  debug("lod: L2 sweep: %d models, %.0f ms\n", done, NowMs() - start);
}

void SeedAtLevelLoad(void) {
  if (!Wanted())
    return;
  EnsureTables();

  CPlayerPed *player = FindPlayerPed();
  CVector pos = player ? player->GetPosition() : CVector(0.0f, 0.0f, 0.0f);

  std::vector<float> nearest(MODELINFOSIZE, 1e30f);
  std::vector<uint8> seen(MODELINFOSIZE, 0);

  auto consider = [&](CEntity *e) {
    int id = e->GetModelIndex();
    if (id < 0 || id >= MODELINFOSIZE)
      return;
    seen[id] = 1;
    float d = (e->GetPosition() - pos).MagnitudeSqr();
    if (d < nearest[id])
      nearest[id] = d;
  };

  CPool<CBuilding> *buildings = CPools::GetBuildingPool();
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

  struct Placed {
    int id;
    float distSq;
    bool eligible;
  };
  std::vector<Placed> placed;
  int placedModels = 0;
  for (int id = 0; id < MODELINFOSIZE; id++) {
    if (!seen[id])
      continue;
    placedModels++;
    CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(id);
    Placed p;
    p.id = id;
    p.distSq = nearest[id];
    p.eligible = (mi != nil && Eligible(mi));
    placed.push_back(p);
  }

  std::sort(placed.begin(), placed.end(),
            [](const Placed &a, const Placed &b) { return a.distSq < b.distSq; });

  // Raw metres here: the camera multiplier at load time is whatever the
  // frontend left behind, and the seed is about what is near the player.
  float far = FarDistanceClamped();

  // L2 for everything the map places: the far map is covered by tiny proxies
  // before anything else is made.
  for (size_t i = 0; i < placed.size(); i++) {
    if (!placed[i].eligible)
      continue;
    Slot &slot = s_slots[placed[i].id];
    if (slot.proxy[LEVEL_L2] != nil || (slot.gaveUp & (1 << LEVEL_L2)))
      continue;
    slot.queued |= 1 << LEVEL_L2;
    slot.retries[LEVEL_L2] = 0;
    QueueItem item;
    item.id = placed[i].id;
    item.level = LEVEL_L2;
    s_queue.push_back(item);
  }
  int l2Queued = (int)s_queue.size();

  // L1 for what is close enough to be seen in detail first, nearest first.
  int l1Queued = 0;
  if (Levels >= 2) {
    for (size_t i = 0; i < placed.size(); i++) {
      if (!placed[i].eligible || placed[i].distSq > far * far)
        continue;
      Slot &slot = s_slots[placed[i].id];
      if (slot.proxy[LEVEL_L1] != nil || (slot.gaveUp & (1 << LEVEL_L1)))
        continue;
      slot.queued |= 1 << LEVEL_L1;
      slot.retries[LEVEL_L1] = 0;
      QueueItem item;
      item.id = placed[i].id;
      item.level = LEVEL_L1;
      s_queue.push_back(item);
      l1Queued++;
    }
  }

  s_seedPlaced = placedModels;
  s_seedQueued[LEVEL_L1] = l1Queued;
  s_seedQueued[LEVEL_L2] = l2Queued;
  s_seedGenerated[0] = s_seedGenerated[1] = 0;
  s_seedCached[0] = s_seedCached[1] = 0;
  s_seedSkipped[0] = s_seedSkipped[1] = 0;
  s_seedFarthest = placed.empty() ? 0.0f : sqrtf(placed.back().distSq);
  s_seedStart = (uint32)NowMs();
  s_seedPending = !s_queue.empty();

  debug("lod: seed: %d model ids placed, %d L2 and %d L1 queued, "
        "budget %d/frame and %.1f ms, farthest %.0f m, player %.0f %.0f\n",
        placedModels, l2Queued, l1Queued, MAX_FRAME_GENERATIONS,
        FRAME_BUDGET_MS, s_seedFarthest, pos.x, pos.y);
  debug("lod: %d instances of the map's authored stand-in models were not "
        "placed\n",
        SkippedStandIns);

  // The far map first, while the level is still loading.
  LoadSweep();
}

void Update(void) {
  if (!Wanted())
    return;

  if (s_queue.empty()) {
    if (s_seedPending) {
      s_seedPending = false;
      debug("lod: chain done: L1 %d queued/%d generated/%d cached/%d skipped, "
            "L2 %d/%d/%d/%d, %.1f MB of proxies, %u ms since the seed\n",
            s_seedQueued[LEVEL_L1], s_seedGenerated[LEVEL_L1],
            s_seedCached[LEVEL_L1], s_seedSkipped[LEVEL_L1],
            s_seedQueued[LEVEL_L2], s_seedGenerated[LEVEL_L2],
            s_seedCached[LEVEL_L2], s_seedSkipped[LEVEL_L2],
            s_proxyBytes / (1024.0f * 1024.0f),
            (uint32)NowMs() - s_seedStart);
    }
    return;
  }

  uint32 frame = CTimer::GetFrameCounter();
  if (frame != s_budgetFrame) {
    s_budgetFrame = frame;
    s_budgetSpent = 0.0f;
  }
  uint32 startCycles = CTimer::GetCurrentTimeInCycles();
  int generated = 0;
  int requested = 0;
  int inFlight = 0;
  for (size_t k = 0; k < s_queue.size(); k++)
    inFlight += !!(s_slots[s_queue[k].id].awaiting &
                   (1 << s_queue[k].level));

  size_t k = 0;
  int scanned = 0;
  while (k < s_queue.size() && scanned < 32 &&
         generated < MAX_FRAME_GENERATIONS) {
    float elapsed = (CTimer::GetCurrentTimeInCycles() - startCycles) /
                    (float)CTimer::GetCyclesPerMillisecond();
    if (s_budgetSpent + elapsed > FRAME_BUDGET_MS)
      break;

    QueueItem item = s_queue[k];
    int index = item.id;
    int level = item.level;
    uint8 bit = 1 << level;
    scanned++;

    Slot &slot = s_slots[index];
    CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(index);
    if (mi == nil || !mi->IsBuilding()) {
      slot.queued &= ~bit;
      slot.gaveUp |= bit;
      DropQueueItem(k);
      continue;
    }

    if (!CStreaming::HasModelLoaded(index)) {
      if (!(slot.awaiting & bit)) {
        if (requested >= MAX_PROXY_REQUESTS_PER_TICK ||
            inFlight >= MAX_PROXY_LOADS_IN_FLIGHT) {
          k++;
          continue;
        }
        slot.awaiting |= bit;
        slot.retries[level] = 0;
        inFlight++;
        requested++;
        // A plain request is thrown away at the end of the streaming update
        // when it did not load in that frame; a priority one survives.
        CStreaming::RequestModel(index, STREAMFLAGS_PRIORITY);
        k++;
        continue;
      }
      if (++slot.retries[level] > MAX_LOAD_RETRIES) {
        debug("lod: %s L%d never loaded, no proxy for it\n",
              mi->GetModelName(), level + 1);
        slot.awaiting &= ~bit;
        slot.queued &= ~bit;
        slot.gaveUp |= bit;
        s_seedSkipped[level]++;
        DropQueueItem(k);
        continue;
      }
      k++;
      continue;
    }

    GenerateLoaded(index, level);
    DropQueueItem(k);
    generated++;
    s_budgetSpent += (CTimer::GetCurrentTimeInCycles() - startCycles) /
                     (float)CTimer::GetCyclesPerMillisecond();
    startCycles = CTimer::GetCurrentTimeInCycles();
  }
}

void Invalidate(void) {
  for (size_t i = 0; i < s_slots.size(); i++) {
    CBaseModelInfo *mi = CModelInfo::GetModelInfo((int)i);
    for (int level = 0; level < 2; level++) {
      CLodProxy *proxy = s_slots[i].proxy[level];
      if (proxy == nil)
        continue;
      if (mi != nil && mi->IsSimple())
        ((CSimpleModelInfo *)mi)->m_lodProxy[level] = nil;
      DestroyProxy(proxy);
      s_slots[i].proxy[level] = nil;
    }
    s_slots[i].queued = 0;
    s_slots[i].gaveUp = 0;
    s_slots[i].awaiting = 0;
    s_slots[i].retries[0] = s_slots[i].retries[1] = 0;
  }
  s_queue.clear();
  s_seedPending = false;
  s_proxyBytes = 0;
}

void Shutdown(void) { Invalidate(); }
} // namespace LodGen
