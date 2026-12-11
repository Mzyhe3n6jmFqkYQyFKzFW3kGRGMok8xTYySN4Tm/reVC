#include "common.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <errno.h>
#include <stdio.h>
#include <string>
#include <thread>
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
#include "Lights.h"
#include "main.h"
#include "LodGen.h"
#include "LodGenRustShim.h"
#include "ModelInfo.h"
#include "Pools.h"
#include "Renderer.h"
#include "Streaming.h"
#include "Timer.h"
#include "Treadable.h"
#include "coral.h"
#include "custompipes.h"

// The far field, baked once from the map's own models.
//
// Load time is the whole story here, so this file is laid out as the bake is:
//   collect the placed instances; snapshot every model they use (streaming it in
//   and giving it straight back); rasterise their footprints and label the
//   connected land areas; cut each area into chunks with a quadtree; bake one
//   merged mesh and one atlas page per chunk per level; upload; drop everything
//   the bake needed.
// The draw is then small: a chunk is drawn at exactly one level, and the level
// is the one its distance asks for.

namespace LodGen {

// The grid the chunk tree is cut on. Every chunk edge is a multiple of this and
// a power-of-two multiple of its parent's, so two chunks always meet on a
// straight line. It is also the grain the ring radii are snapped to.
static const float CHUNK_MIN = 256.0f;
// No chunk larger than this unless it holds almost nothing.
static const float CHUNK_TARGET = 1024.0f;
// The hard ceiling: a component is always cut at least this fine.
static const float CHUNK_MAX = 2048.0f;
// A chunk holding more instances than this is split however small it is.
static const int CHUNK_INSTANCES = 700;
// A piece larger than the target is left alone when it holds fewer than this:
// a mod's lonely island is one chunk, not a grid of empty ones.
static const int CHUNK_SPARSE = 12;
// The occupancy grid the land areas are labelled on, in metres.
static const float OCCUPANCY_CELL = 32.0f;
// How far the occupancy is grown before labelling, in metres: Vice City's
// channels and the water between its islands are narrower than this, so the city
// comes out as one area. A mod's detached area stays a world away from it.
static const float OCCUPANCY_JOIN = 240.0f;

float Detail[LEVELS] = {1.0f, 0.6f, 0.35f, 0.2f};
float Distance = 300.0f;
float FarDistance = 900.0f;
float CoarseDistance = 1800.0f;
float Fade = 40.0f;
int32 AtlasSize = 512;
int8 Threads = 0;

// The generated chain is an option, not the shipped default: the authored LODs
// are what the game is judged against, and this one is still a prototype.
int8 ModeIndex = LOD_MODE_ORIGINAL;
int8 ActiveMode = LOD_MODE_ORIGINAL;
bool Started = false;
bool Enabled = true;
int SkippedStandIns = 0;

int8 ShowLevel[LEVELS] = {1, 1, 1, 1};

int LastFrameDraws[LEVELS];
int LastFrameTris[LEVELS];
int LastFrameChunks;
float LastFrameMs;

int ChunkCount;
int ComponentCount;
int ChunkLevelsBuilt;
int BuiltPerLevel[LEVELS];
int ChunkDroppedTris;
int ChunkTris;
long long ChunkBytes;
int AtlasPages;
long long AtlasBytes;
float BakeSeconds;
float ChunkUnit = CHUNK_MIN;

bool Generated(void) { return ActiveMode == LOD_MODE_GENERATED; }
bool Wanted(void) { return Generated() && Enabled; }

// How far the world is drawn at all, independent of the far field: the setting
// the rest of the renderer sizes its culling and its streaming to. The far field
// reaches past it, which is the whole point.
static const float WORLD_DRAW_DISTANCE_BASE = 3000.0f;

float WorldDrawDistance(void) {
  float scale = CRenderer::ms_lodDistScale;
  if (scale <= 0.0f)
    scale = 1.0f;
  return WORLD_DRAW_DISTANCE_BASE * scale;
}

// The end of the real world's detail range: the engine stops drawing a placed
// model here and the far field's finest ring takes over.
float SwitchDistance(void) {
  float d = Distance;
  if (d < 50.0f)
    d = 50.0f;
  return d;
}

bool Eligible(CSimpleModelInfo *mi) {
  if (mi == nil || !mi->IsBuilding())
    return false;
  // The authored stand-ins are the other mode's far field; the baked one covers
  // every model the map places, so the size of a model does not matter.
  return !mi->m_isLodModel;
}

static float NowMs(void) {
  using namespace std::chrono;
  static steady_clock::time_point base = steady_clock::now();
  return duration_cast<microseconds>(steady_clock::now() - base).count() /
         1000.0f;
}

/*
 * The bands.
 */

static float SnapUp(float metres) {
  if (ChunkUnit <= 0.0f)
    return metres;
  float units = ceilf(metres / ChunkUnit - 1e-4f);
  if (units < 1.0f)
    units = 1.0f;
  return units * ChunkUnit;
}

void ClampDistances(void) {
  Distance = SnapUp(Distance);
  if (FarDistance < Distance + ChunkUnit)
    FarDistance = Distance + ChunkUnit;
  FarDistance = SnapUp(FarDistance);
  if (CoarseDistance < FarDistance + ChunkUnit)
    CoarseDistance = FarDistance + ChunkUnit;
  CoarseDistance = SnapUp(CoarseDistance);
}

int LevelAt(float dist) {
  if (dist < Distance)
    return LEVEL_L1;
  if (dist < FarDistance)
    return LEVEL_L2;
  if (dist < CoarseDistance)
    return LEVEL_L3;
  return LEVEL_L4;
}

void BandOf(int level, float *start, float *end) {
  switch (level) {
  case LEVEL_L1:
    *start = 0.0f;
    *end = Distance;
    break;
  case LEVEL_L2:
    *start = Distance;
    *end = FarDistance;
    break;
  case LEVEL_L3:
    *start = FarDistance;
    *end = CoarseDistance;
    break;
  default:
    *start = CoarseDistance;
    *end = 0.0f;
    break;
  }
}

/*
 * The map as the bake sees it.
 */

struct Instance {
  int32 model;
  CVector right, forward, up, pos;
  float bmin[3], bmax[3]; // world box, filled once the model is snapshotted
};

// One chunk's geometry. There is one of these per chunk, not one per level: a
// chunk is merged once, from the models' own geometry, and the four rings only
// decide where it is drawn. A per-level merge was what left a seam along every
// ring boundary - two neighbours clustered on two grids do not share an edge -
// and it cost four copies of the same city for no picture that was any better.
struct ChunkMesh {
  std::vector<RpAtomic *> parts;
  CVector bmin, bmax;
  CVector centre;
  float radius;
  uint32 tris;
  long long bytes;
  uint32 page;
};

struct Chunk {
  int component;
  int gx, gy; // index on the CHUNK_MIN grid: unique, and what a result names
  float x0, y0, size;
  ChunkMesh mesh;
  // What the last frame did with it, for the dump.
  int drawnLevel;
  bool drawn;
};

struct Component {
  int index;
  std::vector<int> instances;
  float x0, y0, x1, y1;
  std::vector<int> chunks;
};

static std::vector<Instance> s_instances;
static std::vector<Chunk> s_chunks;
static std::vector<Component> s_components;
static std::vector<std::vector<LodChunkInstance>> s_chunkInstances;
static std::unordered_map<long long, int> s_chunkByGrid;
// Per model: the snapshot's own box, and whether the bake got it at all.
static std::vector<uint8> s_modelKnown;
static std::vector<float> s_modelBmin, s_modelBmax;
// The texture names whose pixels and average have already been sent.
static std::unordered_map<std::string, uint32> s_textures;
static size_t s_textureBytes;
static int s_instancesNoModel;
static int s_instancesInterior;
static int s_modelsWanted, s_modelsSnapshotted, s_modelsFailed;
// What the bake cost, per level, in bytes and triangles.
static long long s_levelBytes[LEVELS];
static int s_levelTris[LEVELS];
static int s_pageBytes[LEVELS];
static bool s_baked;
static float s_lastBakeStart;

static inline int ModelSlot(int32 id) { return id * 3; }

static void FreeChunkMesh(ChunkMesh &mesh) {
  for (size_t i = 0; i < mesh.parts.size(); i++) {
    RpAtomic *atomic = mesh.parts[i];
    if (atomic == nil)
      continue;
    RwFrame *frame = RpAtomicGetFrame(atomic);
    RpAtomicDestroy(atomic);
    if (frame != nil)
      RwFrameDestroy(frame);
  }
  mesh.parts.clear();
  mesh.tris = 0;
  mesh.bytes = 0;
  mesh.radius = 0.0f;
}

static void FreeChunks(void) {
  for (size_t i = 0; i < s_chunks.size(); i++)
    FreeChunkMesh(s_chunks[i].mesh);
  s_chunks.clear();
  s_components.clear();
  s_chunkInstances.clear();
  s_chunkByGrid.clear();
  s_instances.clear();
  ChunkCount = 0;
  ComponentCount = 0;
  ChunkLevelsBuilt = 0;
  for (int l = 0; l < LEVELS; l++)
    BuiltPerLevel[l] = 0;
  ChunkTris = 0;
  ChunkBytes = 0;
  AtlasPages = 0;
  AtlasBytes = 0;
  ChunkDroppedTris = 0;
  for (int level = 0; level < LEVELS; level++) {
    s_levelBytes[level] = 0;
    s_levelTris[level] = 0;
    s_pageBytes[level] = 0;
  }
}

/*
 * The instances the map places.
 *
 * The pools are the map: an IPL instance is a CBuilding, a CTreadable or a
 * CDummy, and it exists from the moment the level is read, whether or not its
 * model is resident. That is what makes a bake at load possible at all: the
 * whole map is listed here before anything has been streamed.
 */
static void CollectInstances(void) {
  s_instances.clear();
  s_instancesInterior = 0;
  s_instancesNoModel = 0;
  s_modelKnown.assign(MODELINFOSIZE, 0);
  s_modelBmin.assign((size_t)MODELINFOSIZE * 3, 0.0f);
  s_modelBmax.assign((size_t)MODELINFOSIZE * 3, 0.0f);

  auto consider = [](CEntity *e) {
    int32 id = e->GetModelIndex();
    if (id < 0 || id >= MODELINFOSIZE)
      return;
    CBaseModelInfo *base = CModelInfo::GetModelInfo(id);
    if (base == nil || !base->IsSimple())
      return;
    CSimpleModelInfo *mi = (CSimpleModelInfo *)base;
    // The map's authored stand-ins are not the map: drawing them as well would
    // put the old far field on top of the new one.
    if (mi->m_isLodModel)
      return;
    if (strncmp(mi->GetModelName(), "IslandLOD", 9) == 0)
      return;
    // Interior geometry is placed where the building stands but is only for a
    // player inside it; baked into the far field it would stick out of the
    // walls. It is never visible from outside anyway.
    if (e->m_area != AREA_MAIN_MAP && e->m_area != AREA_EVERYWHERE) {
      s_instancesInterior++;
      return;
    }

    CMatrix &m = e->GetMatrix();
    Instance inst;
    inst.model = id;
    inst.right = m.GetRight();
    inst.forward = m.GetForward();
    inst.up = m.GetUp();
    inst.pos = m.GetPosition();
    s_instances.push_back(inst);
  };

  CPool<CBuilding> *buildings = CPools::GetBuildingPool();
  if (buildings != nil)
    for (int i = 0; i < buildings->GetSize(); i++)
      if (CBuilding *b = buildings->GetSlot(i))
        consider(b);
  CPool<CTreadable> *treadables = CPools::GetTreadablePool();
  if (treadables != nil)
    for (int i = 0; i < treadables->GetSize(); i++)
      if (CTreadable *t = treadables->GetSlot(i))
        consider(t);
  CDummyPool *dummies = CPools::GetDummyPool();
  if (dummies != nil)
    for (int i = 0; i < dummies->GetSize(); i++)
      if (CDummy *d = dummies->GetSlot(i))
        consider(d);

  LOGD(LOGCAT_LOD, "lod: the map places %d instances (%d interiors left out)\n",
       (int)s_instances.size(), s_instancesInterior);
}

/*
 * Streaming in what the bake needs, and giving it straight back.
 *
 * The bake is a level-load job, so it can afford to wait: it asks for the
 * models of the batch, pumps the loader until they are there, copies them and
 * releases them. Nothing depends on what the player was flying past, which was
 * the failure of the old chain.
 */
static std::string CacheDir(void) {
  std::string root = CFileMgr::GetRootDirName();
  if (!root.empty() && root.back() != '\\' && root.back() != '/')
    root += '\\';
  return root + "cache\\lod";
}

static void EnsureCacheDir(void) {
  static bool done;
  if (done)
    return;
  std::string dir = CacheDir();
  std::string parent = dir.substr(0, dir.find_last_of("\\/"));
#ifdef _WIN32
  _mkdir(parent.c_str());
  done = _mkdir(dir.c_str()) == 0 || errno == EEXIST;
#else
  mkdir(parent.c_str(), 0755);
  done = mkdir(dir.c_str(), 0755) == 0 || errno == EEXIST;
#endif
}

static int32 TxdOf(int32 model) {
  CBaseModelInfo *base = CModelInfo::GetModelInfo(model);
  if (base == nil || !base->IsSimple())
    return -1;
  return ((CSimpleModelInfo *)base)->GetTxdSlot();
}

static void RequestModelForBake(int32 id) {
  int32 txd = TxdOf(id);
  if (txd >= 0 && !CStreaming::HasTxdLoaded(txd))
    CStreaming::RequestTxd(txd, STREAMFLAGS_PRIORITY);
  if (!CStreaming::HasModelLoaded(id))
    CStreaming::RequestModel(id, STREAMFLAGS_PRIORITY);
}

static void ReleaseModelAfterBake(int32 id) {
  if (!CStreaming::HasModelLoaded(id))
    return;
  int32 txd = TxdOf(id);
  // `id` is a model id here and the txd slot goes with it: the engine's own
  // "make this model's dictionary evictable" takes the model, not the slot.
  if (txd >= 0 && CStreaming::HasTxdLoaded(txd))
    CStreaming::DecrementRef(txd + STREAM_OFFSET_TXD);
  CStreaming::DecrementRef(id);
  CStreaming::SetModelIsDeletable(id);
  CStreaming::SetModelTxdIsDeletable(id);
}

// Waits for one batch of models. A model that is not in the game's image never
// arrives; the batch gives up on it after a bounded number of loader passes and
// the instance is counted as one the bake never got.
static bool WaitForModels(const std::vector<int32> &batch, int maxPasses) {
  for (int pass = 0; pass < maxPasses; pass++) {
    bool all = true;
    for (size_t i = 0; i < batch.size(); i++)
      if (!CStreaming::HasModelLoaded(batch[i])) {
        all = false;
        break;
      }
    if (all)
      return true;
    CStreaming::LoadAllRequestedModels(true);
  }
  return false;
}

/*
 * A model's own DFF geometry.
 *
 * This is the only geometry source in the file: every triangle the far field
 * draws comes from an RpGeometry of a model the map places. Collision data is
 * not read at all.
 */

static int AtomicsOf(CSimpleModelInfo *mi) {
  int atomics = mi->m_numAtomics;
  if (mi->m_isBigBuilding && atomics > 2)
    atomics = 2;
  return atomics;
}

// The texture's copy, reduced to what a chart can use: at most 64 texels across,
// with the average colour and whether it has holes at all.
struct TexCopy {
  int w, h;
  bool hasAlpha;
  float avg[3];
  std::vector<uint8> rgba;
};

static bool MakeTexCopy(RwTexture *tex, TexCopy &out, bool wantPixels) {
  out.w = out.h = 0;
  out.hasAlpha = false;
  out.avg[0] = out.avg[1] = out.avg[2] = 1.0f;
  out.rgba.clear();

  RwRaster *ras = tex->raster;
  if (ras == nil)
    return false;

  RwImage *img = ras->toImage();
  if (img == nil) {
    // A format librw cannot read: mid grey is a texture that is there but has no
    // colour of its own, which is what a whole building of white paper is not.
    out.avg[0] = out.avg[1] = out.avg[2] = 0.5f;
    return false;
  }
  if (img->bpp != 4)
    img->convertTo32();
  if (img->pixels == nil || img->bpp != 4 || img->width <= 0 || img->height <= 0) {
    img->destroy();
    return false;
  }

  int w = img->width;
  int h = img->height;
  static const int MAXTEX = 64;
  int tw = 1, th = 1;
  if (wantPixels) {
    tw = w;
    th = h;
    if (w > MAXTEX || h > MAXTEX) {
      float scale = (float)(w > h ? w : h) / (float)MAXTEX;
      tw = (int)(w / scale);
      th = (int)(h / scale);
    }
    if (tw < 1)
      tw = 1;
    if (th < 1)
      th = 1;
    out.w = tw;
    out.h = th;
    out.rgba.assign((size_t)tw * th * 4, 0);
  }

  int blockX = (w + tw - 1) / tw;
  int blockY = (h + th - 1) / th;
  int stepX = blockX > 8 ? blockX / 8 : 1;
  int stepY = blockY > 8 ? blockY / 8 : 1;

  bool anyAlpha = false;
  for (int y = 0; y < h && !anyAlpha; y++) {
    const uint8 *row = img->pixels + (size_t)y * img->stride;
    for (int x = 0; x < w; x++)
      if (row[x * 4 + 3] != 255) {
        anyAlpha = true;
        break;
      }
  }
  out.hasAlpha = anyAlpha;

  uint32 r = 0, g = 0, b = 0, n = 0;
  for (int y = 0; y < th; y++) {
    int y0 = (int)((float)y * h / th);
    int y1 = (int)((float)(y + 1) * h / th);
    if (y1 <= y0)
      y1 = y0 + 1;
    for (int x = 0; x < tw; x++) {
      int x0 = (int)((float)x * w / tw);
      int x1 = (int)((float)(x + 1) * w / tw);
      if (x1 <= x0)
        x1 = x0 + 1;
      uint32 sr = 0, sg = 0, sb = 0, sa = 0, sn = 0, maxA = 0;
      for (int sy = y0; sy < y1; sy += stepY) {
        const uint8 *srcRow = img->pixels + (size_t)sy * img->stride;
        for (int sx = x0; sx < x1; sx += stepX) {
          const uint8 *p = srcRow + sx * 4;
          uint32 a = p[3];
          if (a > maxA)
            maxA = a;
          sr += p[0] * a;
          sg += p[1] * a;
          sb += p[2] * a;
          sa += a;
          sn++;
        }
      }
      if (sn == 0)
        continue;
      if (wantPixels) {
        uint8 *dst = &out.rgba[((size_t)y * tw + x) * 4];
        if (sa == 0) {
          dst[0] = dst[1] = dst[2] = dst[3] = 0;
        } else {
          dst[0] = (uint8)(sr / sa);
          dst[1] = (uint8)(sg / sa);
          dst[2] = (uint8)(sb / sa);
          dst[3] = (uint8)maxA;
        }
      }
      if (maxA >= 128) {
        r += sa ? sr / sa : 0;
        g += sa ? sg / sa : 0;
        b += sa ? sb / sa : 0;
        n++;
      }
    }
  }
  if (n > 0) {
    out.avg[0] = (float)r / (255.0f * n);
    out.avg[1] = (float)g / (255.0f * n);
    out.avg[2] = (float)b / (255.0f * n);
  }
  img->destroy();
  return true;
}

// The texture's id in the crate, registering its pixels the first time this
// level load sees the name. `hasAlpha` says whether the texture has holes, which
// is the one thing that makes a surface cut out instead of opaque.
static uint32 TextureIdOf(RwTexture *tex, bool &hasAlpha) {
  hasAlpha = false;
  if (tex == nil || tex->name[0] == '\0')
    return 0;
  std::unordered_map<std::string, uint32>::iterator found = s_textures.find(tex->name);
  if (found != s_textures.end())
    return found->second;

  TexCopy copy;
  MakeTexCopy(tex, copy, true);
  hasAlpha = copy.hasAlpha;
  uint8 avg[3] = {(uint8)(copy.avg[0] * 255.0f), (uint8)(copy.avg[1] * 255.0f),
                  (uint8)(copy.avg[2] * 255.0f)};
  uint32 id = LodGenRust::RegisterTexture(tex->name, copy.w, copy.h, copy.hasAlpha,
                                          avg,
                                          copy.rgba.empty() ? nil : &copy.rgba[0]);
  s_textureBytes += copy.rgba.size();
  s_textures[tex->name] = id;
  return id;
}

// One model, flattened to a single snapshot: every atomic's geometry and
// materials, in model space. Returns false when the model has no geometry at all.
static bool SnapshotModel(CSimpleModelInfo *mi, LodMeshInput &input,
                          std::vector<LodVec3> &pos,
                          std::vector<uint8> &col,
                          std::vector<float> &uv,
                          std::vector<LodTri> &tri,
                          std::vector<LodMaterialDesc> &mats,
                          CVector &bmin, CVector &bmax) {
  pos.clear();
  col.clear();
  uv.clear();
  tri.clear();
  mats.clear();
  bmin = CVector(1e30f, 1e30f, 1e30f);
  bmax = CVector(-1e30f, -1e30f, -1e30f);

  float sr = 0.0f, sg = 0.0f, sb = 0.0f;
  uint32 coloured = 0;

  int atomics = AtomicsOf(mi);
  for (int a = 0; a < atomics; a++) {
    RpAtomic *atomic = mi->m_atomics[a];
    if (atomic == nil)
      continue;
    RpGeometry *geo = RpAtomicGetGeometry(atomic);
    if (geo == nil)
      continue;
    int nv = RpGeometryGetNumVertices(geo);
    int nt = RpGeometryGetNumTriangles(geo);
    if (nv <= 0 || nt <= 0)
      continue;
    if (pos.size() + (size_t)nv > 0xFFFF)
      break;

    uint32 flags = RpGeometryGetFlags(geo);
    RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
    RwV3d *verts = morph ? RpMorphTargetGetVertices(morph) : nil;
    if (verts == nil)
      continue;
    RwRGBA *colours =
        (flags & rpGEOMETRYPRELIT) ? RpGeometryGetPreLightColors(geo) : nil;
    RwTexCoords *uv0 = RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);
    RpTriangle *tris = RpGeometryGetTriangles(geo);
    if (tris == nil)
      continue;

    uint32 base = (uint32)pos.size();
    for (int v = 0; v < nv; v++) {
      const RwV3d &p = verts[v];
      LodVec3 out = {p.x, p.y, p.z};
      pos.push_back(out);
      if (p.x < bmin.x) bmin.x = p.x;
      if (p.y < bmin.y) bmin.y = p.y;
      if (p.z < bmin.z) bmin.z = p.z;
      if (p.x > bmax.x) bmax.x = p.x;
      if (p.y > bmax.y) bmax.y = p.y;
      if (p.z > bmax.z) bmax.z = p.z;
      if (colours != nil) {
        col.push_back(colours[v].red);
        col.push_back(colours[v].green);
        col.push_back(colours[v].blue);
        col.push_back(colours[v].alpha);
        sr += colours[v].red;
        sg += colours[v].green;
        sb += colours[v].blue;
        coloured++;
      } else {
        col.push_back(255);
        col.push_back(255);
        col.push_back(255);
        col.push_back(255);
      }
      if (uv0 != nil) {
        uv.push_back(uv0[v].u);
        uv.push_back(uv0[v].v);
      }
    }

    int numMats = geo->matList.materials ? (int)geo->matList.numMaterials : 0;
    int matBase = (int)mats.size();
    for (int m = 0; m < numMats; m++) {
      RpMaterial *mat = RpGeometryGetMaterial(geo, m);
      LodMaterialDesc desc;
      memset(&desc, 0, sizeof(desc));
      desc.colour_rgba[0] = desc.colour_rgba[1] = desc.colour_rgba[2] = 255;
      desc.colour_rgba[3] = 255;
      desc.avg_rgb[0] = desc.avg_rgb[1] = desc.avg_rgb[2] = 255;
      if (mat != nil) {
        const RwRGBA &c = mat->color;
        desc.colour_rgba[0] = c.red;
        desc.colour_rgba[1] = c.green;
        desc.colour_rgba[2] = c.blue;
        desc.colour_rgba[3] = c.alpha;
        RwTexture *tex = RpMaterialGetTexture(mat);
        bool hasAlpha = false;
        desc.texture_id = TextureIdOf(tex, hasAlpha);
        if (tex != nil)
          strncpy(desc.tex_name, tex->name, 31);
        // Two classes only: a surface whose texture has holes is cut out, every
        // other surface is opaque. A blended or additive material the map
        // authored is baked opaque - a see-through building at 300 m is a hole,
        // not a style.
        desc.alpha_class = hasAlpha ? 1 : 0;
        if (tex != nil) {
          TexCopy copy;
          if (MakeTexCopy(tex, copy, false)) {
            desc.avg_rgb[0] = (uint8)(copy.avg[0] * 255.0f);
            desc.avg_rgb[1] = (uint8)(copy.avg[1] * 255.0f);
            desc.avg_rgb[2] = (uint8)(copy.avg[2] * 255.0f);
          }
        }
      }
      mats.push_back(desc);
    }

    for (int t = 0; t < nt; t++) {
      uint32 mat = tris[t].matId;
      if (numMats > 0 && mat >= (uint32)numMats)
        mat = 0;
      if (tris[t].v[0] >= nv || tris[t].v[1] >= nv || tris[t].v[2] >= nv)
        continue;
      LodTri out;
      out.v[0] = (uint16)(base + tris[t].v[0]);
      out.v[1] = (uint16)(base + tris[t].v[1]);
      out.v[2] = (uint16)(base + tris[t].v[2]);
      out.mat = (uint16)(matBase + mat);
      tri.push_back(out);
    }
  }

  if (pos.empty() || tri.empty())
    return false;

  LodVec3 avg = {1.0f, 1.0f, 1.0f};
  if (coloured > 0) {
    avg.x = sr / (255.0f * coloured);
    avg.y = sg / (255.0f * coloured);
    avg.z = sb / (255.0f * coloured);
  }

  input.bmin.x = bmin.x;
  input.bmin.y = bmin.y;
  input.bmin.z = bmin.z;
  input.bmax.x = bmax.x;
  input.bmax.y = bmax.y;
  input.bmax.z = bmax.z;
  input.avg_prelit = avg;
  input.positions = pos.empty() ? nil : &pos[0];
  input.normals = nil;
  input.colours_rgba = col.empty() ? nil : &col[0];
  input.uvs = uv.empty() ? nil : &uv[0];
  input.triangles = tri.empty() ? nil : &tri[0];
  input.materials = mats.empty() ? nil : &mats[0];
  input.num_vertices = (uint32)pos.size();
  input.num_triangles = (uint32)tri.size();
  input.num_materials = (uint32)mats.size();
  return true;
}

// Every model the map places, once: streamed in, snapshotted into the crate,
// given back to the streamer. This is the only pass that touches the model
// files, and it runs while the level is loading.
static void SnapshotModels(void) {
  std::vector<int32> wanted;
  std::vector<uint8> seen(MODELINFOSIZE, 0);
  for (size_t i = 0; i < s_instances.size(); i++) {
    int32 id = s_instances[i].model;
    if (seen[id])
      continue;
    seen[id] = 1;
    wanted.push_back(id);
  }
  std::sort(wanted.begin(), wanted.end());
  s_modelsWanted = (int)wanted.size();
  s_modelsSnapshotted = 0;
  s_modelsFailed = 0;

  // The finest clustering the crate offers, for every level: a level does not
  // coarsen the geometry any more (that is what opened a crack between two
  // models that share an edge), it only decides where the mesh is drawn.
  const float detail[LEVELS] = {3.0f, 3.0f, 3.0f, 3.0f};
  std::vector<LodVec3> pos;
  std::vector<uint8> col;
  std::vector<float> uv;
  std::vector<LodTri> tri;
  std::vector<LodMaterialDesc> mats;
  CVector bmin, bmax;

  const size_t BATCH = 24;
  for (size_t start = 0; start < wanted.size(); start += BATCH) {
    std::vector<int32> batch(wanted.begin() + start,
                             wanted.begin() + std::min(start + BATCH, wanted.size()));
    for (size_t i = 0; i < batch.size(); i++)
      RequestModelForBake(batch[i]);
    WaitForModels(batch, 4000);

    for (size_t i = 0; i < batch.size(); i++) {
      int32 id = batch[i];
      CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(id);
      bool ok = false;
      if (mi != nil && CStreaming::HasModelLoaded(id)) {
        LodMeshInput input;
        memset(&input, 0, sizeof(input));
        if (SnapshotModel(mi, input, pos, col, uv, tri, mats, bmin, bmax)) {
          ok = LodGenRust::SubmitModel((uint32)id, mi->GetModelName(), input, detail);
          if (ok) {
            s_modelKnown[id] = 1;
            s_modelBmin[ModelSlot(id) + 0] = bmin.x;
            s_modelBmin[ModelSlot(id) + 1] = bmin.y;
            s_modelBmin[ModelSlot(id) + 2] = bmin.z;
            s_modelBmax[ModelSlot(id) + 0] = bmax.x;
            s_modelBmax[ModelSlot(id) + 1] = bmax.y;
            s_modelBmax[ModelSlot(id) + 2] = bmax.z;
            s_modelsSnapshotted++;
          }
        }
      }
      if (!ok)
        s_modelsFailed++;
      ReleaseModelAfterBake(id);
    }

    char line[128];
    snprintf(line, sizeof(line), "Far field: %d of %d models",
             s_modelsSnapshotted, s_modelsWanted);
    LoadingScreen("Loading the Game", line, nil);
    if ((start / BATCH) % 8 == 0)
      LOGD(LOGCAT_LOD, "lod: %d of %d models snapshotted\n", s_modelsSnapshotted,
           s_modelsWanted);
  }

  LOGD(LOGCAT_LOD, "lod: %d of %d placed models snapshotted, %d failed, %d "
        "textures (%.1f MB of pixels)\n",
       s_modelsSnapshotted, s_modelsWanted, s_modelsFailed,
       (int)s_textures.size(), (double)s_textureBytes / (1024.0 * 1024.0));

  // The world box of every instance, now that the models are known.
  for (size_t i = 0; i < s_instances.size(); i++) {
    Instance &inst = s_instances[i];
    int32 id = inst.model;
    if (!s_modelKnown[id]) {
      inst.bmin[0] = inst.bmax[0] = inst.pos.x;
      inst.bmin[1] = inst.bmax[1] = inst.pos.y;
      inst.bmin[2] = inst.bmax[2] = inst.pos.z;
      s_instancesNoModel++;
      continue;
    }
    float lo[3] = {1e30f, 1e30f, 1e30f};
    float hi[3] = {-1e30f, -1e30f, -1e30f};
    for (int c = 0; c < 8; c++) {
      CVector p((c & 1) ? s_modelBmax[ModelSlot(id) + 0] : s_modelBmin[ModelSlot(id) + 0],
                (c & 2) ? s_modelBmax[ModelSlot(id) + 1] : s_modelBmin[ModelSlot(id) + 1],
                (c & 4) ? s_modelBmax[ModelSlot(id) + 2] : s_modelBmin[ModelSlot(id) + 2]);
      CVector w = inst.pos + inst.right * p.x + inst.forward * p.y + inst.up * p.z;
      if (w.x < lo[0]) lo[0] = w.x;
      if (w.y < lo[1]) lo[1] = w.y;
      if (w.z < lo[2]) lo[2] = w.z;
      if (w.x > hi[0]) hi[0] = w.x;
      if (w.y > hi[1]) hi[1] = w.y;
      if (w.z > hi[2]) hi[2] = w.z;
    }
    for (int c = 0; c < 3; c++) {
      inst.bmin[c] = lo[c];
      inst.bmax[c] = hi[c];
    }
  }
}

/*
 * The land areas, and the chunks inside them.
 *
 * The instances' footprints are rasterised onto a coarse grid, the occupancy is
 * grown by OCCUPANCY_JOIN and the result is labelled 8-connected. Growing first
 * is what keeps Vice City one area even though it is islands and channels: the
 * gaps are narrower than the join. A mod's detached area is a world away and
 * stays its own.
 */

struct Occupancy {
  int w, h;
  float x0, y0;
  std::vector<uint8> cell;
};

static bool BuildOccupancy(Occupancy &grid) {
  grid.w = grid.h = 0;
  grid.cell.clear();
  if (s_instances.empty())
    return false;

  float minx = 1e30f, miny = 1e30f, maxx = -1e30f, maxy = -1e30f;
  for (size_t i = 0; i < s_instances.size(); i++) {
    minx = fminf(minx, s_instances[i].bmin[0]);
    miny = fminf(miny, s_instances[i].bmin[1]);
    maxx = fmaxf(maxx, s_instances[i].bmax[0]);
    maxy = fmaxf(maxy, s_instances[i].bmax[1]);
  }
  const float pad = OCCUPANCY_JOIN * 2.0f;
  grid.x0 = floorf((minx - pad) / OCCUPANCY_CELL) * OCCUPANCY_CELL;
  grid.y0 = floorf((miny - pad) / OCCUPANCY_CELL) * OCCUPANCY_CELL;
  grid.w = (int)ceilf((maxx + pad - grid.x0) / OCCUPANCY_CELL) + 1;
  grid.h = (int)ceilf((maxy + pad - grid.y0) / OCCUPANCY_CELL) + 1;
  if (grid.w <= 0 || grid.h <= 0 || grid.w > 8192 || grid.h > 8192)
    return false;
  grid.cell.assign((size_t)grid.w * grid.h, 0);

  for (size_t i = 0; i < s_instances.size(); i++) {
    const Instance &inst = s_instances[i];
    int x0 = (int)floorf((inst.bmin[0] - grid.x0) / OCCUPANCY_CELL);
    int y0 = (int)floorf((inst.bmin[1] - grid.y0) / OCCUPANCY_CELL);
    int x1 = (int)floorf((inst.bmax[0] - grid.x0) / OCCUPANCY_CELL);
    int y1 = (int)floorf((inst.bmax[1] - grid.y0) / OCCUPANCY_CELL);
    x0 = std::max(0, std::min(grid.w - 1, x0));
    x1 = std::max(0, std::min(grid.w - 1, x1));
    y0 = std::max(0, std::min(grid.h - 1, y0));
    y1 = std::max(0, std::min(grid.h - 1, y1));
    for (int y = y0; y <= y1; y++)
      for (int x = x0; x <= x1; x++)
        grid.cell[(size_t)y * grid.w + x] = 1;
  }
  return true;
}

// Grows the occupancy: a separable max filter, so a gap narrower than
// OCCUPANCY_JOIN between two islands is bridged before labelling.
static void DilateOccupancy(Occupancy &grid) {
  int r = (int)ceilf(OCCUPANCY_JOIN / OCCUPANCY_CELL);
  if (r <= 0)
    return;
  std::vector<uint8> tmp((size_t)grid.w * grid.h, 0);
  for (int y = 0; y < grid.h; y++)
    for (int x = 0; x < grid.w; x++) {
      uint8 v = 0;
      for (int dx = -r; dx <= r && !v; dx++) {
        int sx = x + dx;
        if (sx < 0 || sx >= grid.w)
          continue;
        if (grid.cell[(size_t)y * grid.w + sx])
          v = 1;
      }
      tmp[(size_t)y * grid.w + x] = v;
    }
  for (int y = 0; y < grid.h; y++)
    for (int x = 0; x < grid.w; x++) {
      uint8 v = 0;
      for (int dy = -r; dy <= r && !v; dy++) {
        int sy = y + dy;
        if (sy < 0 || sy >= grid.h)
          continue;
        if (tmp[(size_t)sy * grid.w + x])
          v = 1;
      }
      grid.cell[(size_t)y * grid.w + x] = v;
    }
}

// 8-connected labelling of the grown occupancy. Returns the label count.
static int LabelCells(Occupancy &grid, std::vector<int> &label) {
  label.assign((size_t)grid.w * grid.h, -1);
  int count = 0;
  std::vector<int> stack;
  for (int y = 0; y < grid.h; y++)
    for (int x = 0; x < grid.w; x++) {
      size_t start = (size_t)y * grid.w + x;
      if (!grid.cell[start] || label[start] >= 0)
        continue;
      label[start] = count;
      stack.clear();
      stack.push_back((int)start);
      while (!stack.empty()) {
        int at = stack.back();
        stack.pop_back();
        int ax = at % grid.w;
        int ay = at / grid.w;
        for (int dy = -1; dy <= 1; dy++)
          for (int dx = -1; dx <= 1; dx++) {
            if (dx == 0 && dy == 0)
              continue;
            int nx = ax + dx;
            int ny = ay + dy;
            if (nx < 0 || ny < 0 || nx >= grid.w || ny >= grid.h)
              continue;
            size_t n = (size_t)ny * grid.w + nx;
            if (!grid.cell[n] || label[n] >= 0)
              continue;
            label[n] = count;
            stack.push_back((int)n);
          }
      }
      count++;
    }
  return count;
}

// Which land area each instance stands in: the label under its own footprint.
static void AssignInstancesToComponents(const Occupancy &grid,
                                        const std::vector<int> &label,
                                        int labelCount) {
  s_components.clear();
  s_components.resize(labelCount);
  for (int i = 0; i < labelCount; i++) {
    s_components[i].index = i;
    s_components[i].x0 = 1e30f;
    s_components[i].y0 = 1e30f;
    s_components[i].x1 = -1e30f;
    s_components[i].y1 = -1e30f;
  }

  for (size_t i = 0; i < s_instances.size(); i++) {
    const Instance &inst = s_instances[i];
    int cx = (int)floorf(((inst.bmin[0] + inst.bmax[0]) * 0.5f - grid.x0) / OCCUPANCY_CELL);
    int cy = (int)floorf(((inst.bmin[1] + inst.bmax[1]) * 0.5f - grid.y0) / OCCUPANCY_CELL);
    cx = std::max(0, std::min(grid.w - 1, cx));
    cy = std::max(0, std::min(grid.h - 1, cy));
    int l = label[(size_t)cy * grid.w + cx];
    if (l < 0 || l >= labelCount)
      continue;
    Component &comp = s_components[l];
    comp.instances.push_back((int)i);
    comp.x0 = fminf(comp.x0, inst.bmin[0]);
    comp.y0 = fminf(comp.y0, inst.bmin[1]);
    comp.x1 = fmaxf(comp.x1, inst.bmax[0]);
    comp.y1 = fmaxf(comp.y1, inst.bmax[1]);
  }

  // An area whose cells were grown but which holds no instance at all is not a
  // land area; drop it.
  std::vector<Component> keep;
  for (size_t i = 0; i < s_components.size(); i++)
    if (!s_components[i].instances.empty())
      keep.push_back(s_components[i]);
  for (size_t i = 0; i < keep.size(); i++)
    keep[i].index = (int)i;
  s_components.swap(keep);
  ComponentCount = (int)s_components.size();
}

/*
 * One land area's quadtree.
 *
 * A node is split while it holds too many instances or is larger than the
 * target, and never below CHUNK_MIN. A node that is sparse is left as one
 * chunk, which is why a mod's lonely island is one chunk and downtown is not.
 * Nodes with no instances at all are not chunks: open water is not part of the
 * far field, and the engine's own water covers the sea.
 */
static float NextPow2(float v) {
  float p = 1.0f;
  while (p < v && p < 16384.0f)
    p *= 2.0f;
  return p;
}

struct Rect {
  float x0, y0, size;
};

static void SplitRect(const Rect &r, Rect out[4]) {
  float h = r.size * 0.5f;
  out[0].x0 = r.x0;     out[0].y0 = r.y0;     out[0].size = h;
  out[1].x0 = r.x0 + h; out[1].y0 = r.y0;     out[1].size = h;
  out[2].x0 = r.x0;     out[2].y0 = r.y0 + h; out[2].size = h;
  out[3].x0 = r.x0 + h; out[3].y0 = r.y0 + h; out[3].size = h;
}

struct QNode {
  Rect rect;
  std::vector<int> inst;
};

static void BuildChunksOfComponent(Component &comp, int componentIndex) {
  if (comp.instances.empty())
    return;

  float span = std::max(comp.x1 - comp.x0, comp.y1 - comp.y0);
  if (span < CHUNK_MIN)
    span = CHUNK_MIN;
  float rootSize = NextPow2(span + CHUNK_MIN * 0.5f);

  // The roots this component reaches into: the grid is aligned to the world, so
  // a chunk edge is a multiple of its size and two chunks meet exactly.
  std::vector<QNode> stack;
  {
    int gx0 = (int)floorf(comp.x0 / rootSize);
    int gx1 = (int)floorf(comp.x1 / rootSize);
    int gy0 = (int)floorf(comp.y0 / rootSize);
    int gy1 = (int)floorf(comp.y1 / rootSize);
    for (int gy = gy0; gy <= gy1; gy++)
      for (int gx = gx0; gx <= gx1; gx++) {
        QNode node;
        node.rect.x0 = (float)gx * rootSize;
        node.rect.y0 = (float)gy * rootSize;
        node.rect.size = rootSize;
        stack.push_back(std::move(node));
      }
  }

  // Fill each root with the component's instances whose world box centre lands
  // in it, then split from the back so the stack stays bounded.
  for (size_t i = 0; i < stack.size(); i++) {
    const Rect &r = stack[i].rect;
    for (size_t k = 0; k < comp.instances.size(); k++) {
      int idx = comp.instances[k];
      const Instance &inst = s_instances[idx];
      float cx = (inst.bmin[0] + inst.bmax[0]) * 0.5f;
      float cy = (inst.bmin[1] + inst.bmax[1]) * 0.5f;
      if (cx >= r.x0 && cx < r.x0 + r.size && cy >= r.y0 && cy < r.y0 + r.size)
        stack[i].inst.push_back(idx);
    }
  }

  std::vector<QNode> leaves;
  while (!stack.empty()) {
    QNode node = std::move(stack.back());
    stack.pop_back();
    if (node.inst.empty())
      continue;

    bool sizeWants = node.rect.size > CHUNK_TARGET &&
                     ((int)node.inst.size() > CHUNK_SPARSE ||
                      node.rect.size > CHUNK_MAX);
    bool countWants = (int)node.inst.size() > CHUNK_INSTANCES;
    bool canSplit = node.rect.size > CHUNK_MIN * 1.5f;
    if (!canSplit || (!sizeWants && !countWants)) {
      leaves.push_back(std::move(node));
      continue;
    }

    Rect kids[4];
    SplitRect(node.rect, kids);
    for (int k = 0; k < 4; k++) {
      QNode kid;
      kid.rect = kids[k];
      const Rect &r = kid.rect;
      for (size_t n = 0; n < node.inst.size(); n++) {
        const Instance &inst = s_instances[node.inst[n]];
        float cx = (inst.bmin[0] + inst.bmax[0]) * 0.5f;
        float cy = (inst.bmin[1] + inst.bmax[1]) * 0.5f;
        if (cx >= r.x0 && cx < r.x0 + r.size && cy >= r.y0 && cy < r.y0 + r.size)
          kid.inst.push_back(node.inst[n]);
      }
      if (!kid.inst.empty())
        stack.push_back(std::move(kid));
    }
  }

  for (size_t i = 0; i < leaves.size(); i++) {
    if (leaves[i].rect.size < ChunkUnit)
      ChunkUnit = leaves[i].rect.size;

    Chunk chunk;
    chunk.component = componentIndex;
    chunk.gx = (int)lroundf(leaves[i].rect.x0 / CHUNK_MIN);
    chunk.gy = (int)lroundf(leaves[i].rect.y0 / CHUNK_MIN);
    chunk.x0 = leaves[i].rect.x0;
    chunk.y0 = leaves[i].rect.y0;
    chunk.size = leaves[i].rect.size;
    chunk.drawnLevel = -1;
    chunk.drawn = false;
    chunk.mesh.tris = 0;
    chunk.mesh.bytes = 0;
    chunk.mesh.radius = 0.0f;
    chunk.mesh.page = 0;
    comp.chunks.push_back((int)s_chunks.size());
    long long key = (long long)chunk.gy * 1000003LL + chunk.gx;
    s_chunkByGrid[key] = (int)s_chunks.size();
    s_chunks.push_back(chunk);
  }
}

// Buckets the instances into the chunks their world box reaches into. A model
// that is wider than a chunk is baked into every chunk it touches, trimmed to
// that chunk's rectangle by the crate, so a district never leaves a hole at a
// seam.
static void BucketInstances(void) {
  s_chunkInstances.assign(s_chunks.size(), std::vector<LodChunkInstance>());
  for (size_t i = 0; i < s_instances.size(); i++) {
    const Instance &inst = s_instances[i];
    LodChunkInstance out;
    memset(&out, 0, sizeof(out));
    out.model_id = (uint32)inst.model;
    out.right = {inst.right.x, inst.right.y, inst.right.z};
    out.forward = {inst.forward.x, inst.forward.y, inst.forward.z};
    out.up = {inst.up.x, inst.up.y, inst.up.z};
    out.pos = {inst.pos.x, inst.pos.y, inst.pos.z};

    // Is this one of the map's ground plates rather than something standing on
    // them? A flat model is the ground: it is what has to keep its edges, and it
    // is what gets mirrored across a chunk boundary below.
    bool ground = false;
    if (s_modelKnown[inst.model]) {
      float h = inst.bmax[2] - inst.bmin[2];
      float foot = fmaxf(inst.bmax[0] - inst.bmin[0], inst.bmax[1] - inst.bmin[1]);
      ground = h <= 3.0f || h <= foot * 0.25f;
    }

    // Per-object inset, about the object's own box centre: a building is pulled
    // one percent inside itself, so a real wall always wins the depth test
    // against it. The ground keeps its size, because a ground plate shrunk by a
    // percent opens a crack along every edge it shares with its neighbour.
    //   world'(p) = R*s*p + pos + (1-s)*R*c  with c the model's own centre.
    if (s_modelKnown[inst.model] && !ground) {
      const float shrink = 0.99f;
      if (shrink < 1.0f) {
        CVector c((s_modelBmin[ModelSlot(inst.model) + 0] +
                   s_modelBmax[ModelSlot(inst.model) + 0]) * 0.5f,
                  (s_modelBmin[ModelSlot(inst.model) + 1] +
                   s_modelBmax[ModelSlot(inst.model) + 1]) * 0.5f,
                  (s_modelBmin[ModelSlot(inst.model) + 2] +
                   s_modelBmax[ModelSlot(inst.model) + 2]) * 0.5f);
        CVector rc = inst.right * c.x + inst.forward * c.y + inst.up * c.z;
        CVector moved = inst.pos + rc * (1.0f - shrink);
        out.right = {inst.right.x * shrink, inst.right.y * shrink,
                     inst.right.z * shrink};
        out.forward = {inst.forward.x * shrink, inst.forward.y * shrink,
                       inst.forward.z * shrink};
        out.up = {inst.up.x * shrink, inst.up.y * shrink, inst.up.z * shrink};
        out.pos = {moved.x, moved.y, moved.z};
      }
    }
    // One chunk owns an instance, whole: the one its box centre stands in. An
    // instance's geometry needs no chunk rectangle at all - the chunk decides
    // which *level* it is drawn at, not which part of it exists. Clipping a
    // district model into every chunk it reaches was what put a magenta field
    // through the city: the crate drops a clipped triangle whose centroid is
    // outside the chunk, so a plate spanning several chunks left the middle of
    // one of them uncovered.
    out.clip = 0;
    float cx = (inst.bmin[0] + inst.bmax[0]) * 0.5f;
    float cy = (inst.bmin[1] + inst.bmax[1]) * 0.5f;
    int owner = -1;
    for (size_t c = 0; c < s_chunks.size(); c++) {
      const Chunk &chunk = s_chunks[c];
      if (cx >= chunk.x0 && cx < chunk.x0 + chunk.size && cy >= chunk.y0 &&
          cy < chunk.y0 + chunk.size) {
        owner = (int)c;
        break;
      }
    }
    if (owner < 0) {
      // The centre fell in a gap between the trees of a component: the nearest
      // chunk takes the instance, so nothing the map places is ever dropped.
      float best = 1e30f;
      for (size_t c = 0; c < s_chunks.size(); c++) {
        const Chunk &chunk = s_chunks[c];
        float dx = fmaxf(fmaxf(chunk.x0 - cx, cx - (chunk.x0 + chunk.size)), 0.0f);
        float dy = fmaxf(fmaxf(chunk.y0 - cy, cy - (chunk.y0 + chunk.size)), 0.0f);
        float d = dx * dx + dy * dy;
        if (d < best) {
          best = d;
          owner = (int)c;
        }
      }
    }
    if (owner >= 0)
      s_chunkInstances[owner].push_back(out);

    // Ground overlap: the same plate is handed to every *other* chunk its box
    // reaches into, ten centimetres lower. Above it, the neighbour's own ground
    // wins the depth test, so the copy is invisible where nothing is missing;
    // where two clusters rounded a shared edge differently and left a sliver,
    // the copy is what shows instead of the background. Ten centimetres is what
    // keeps it from z-fighting with its own twin at the far end of the map.
    if (ground) {
      LodChunkInstance lower = out;
      lower.pos.z -= 0.10f;
      for (size_t c = 0; c < s_chunks.size(); c++) {
        if ((int)c == owner)
          continue;
        const Chunk &chunk = s_chunks[c];
        if (inst.bmax[0] < chunk.x0 || inst.bmin[0] > chunk.x0 + chunk.size)
          continue;
        if (inst.bmax[1] < chunk.y0 || inst.bmin[1] > chunk.y0 + chunk.size)
          continue;
        s_chunkInstances[c].push_back(lower);
      }
    }
  }

  int minPer = 0x7FFFFFFF, maxPer = 0;
  long long total = 0;
  for (size_t c = 0; c < s_chunkInstances.size(); c++) {
    int n = (int)s_chunkInstances[c].size();
    minPer = std::min(minPer, n);
    maxPer = std::max(maxPer, n);
    total += n;
  }
  if (s_chunkInstances.empty())
    minPer = 0;
  LOGD(LOGCAT_LOD, "lod: %d instances bucketed over %d chunks: %d per chunk at "
        "the fewest, %d at the most, %.1f on average\n",
       (int)s_instances.size(), (int)s_chunks.size(), minPer, maxPer,
       s_chunks.empty() ? 0.0 : (double)total / s_chunks.size());
}

/*
 * The page edge of one chunk at one level: a constant texel density rather than
 * a constant page, so a small chunk costs a small page and a mod's huge area
 * does not ask for a texture the device cannot hold. Blurrier further out, which
 * is the point of a level.
 */
static int PageEdgeOf(float chunkSize, int level) {
  float metresPerTexel = 2.0f;
  for (int i = 0; i < level; i++)
    metresPerTexel *= 2.0f;
  int px = (int)NextPow2(chunkSize / metresPerTexel);
  if (px < 64)
    px = 64;
  int cap = AtlasSize > 0 ? AtlasSize : 512;
  if (px > cap)
    px = cap;
  return px;
}

static RwTexture *UploadAtlas(const LodChunkOutputView &view) {
  if (view.atlas_base_size < 64 || view.atlas_rgba_mips == nil ||
      view.atlas_bytes == 0)
    return nil;
  RwRaster *ras = RwRasterCreate((int32)view.atlas_base_size,
                                 (int32)view.atlas_base_size, 32,
                                 rwRASTERTYPETEXTURE | rwRASTERFORMAT8888 |
                                     rwRASTERFORMATMIPMAP);
  if (ras == nil)
    return nil;

  int levels = ras->getNumLevels();
  const uint8 *src = view.atlas_rgba_mips;
  size_t left = view.atlas_bytes;
  uint32 size = view.atlas_base_size;
  for (int i = 0; i < levels && size >= 1; i++) {
    size_t bytes = (size_t)size * size * 4;
    if (bytes > left)
      break;
    uint8 *dst = ras->lock(i, rw::Raster::LOCKWRITE | rw::Raster::LOCKNOFETCH);
    if (dst == nil)
      break;
    int stride = ras->stride;
    for (uint32 y = 0; y < size; y++) {
      uint8 *row = dst + (size_t)y * stride;
      const uint8 *in = src + (size_t)y * size * 4;
      for (uint32 x = 0; x < size; x++) {
#ifdef RW_D3D9
        row[x * 4 + 0] = in[x * 4 + 2];
        row[x * 4 + 1] = in[x * 4 + 1];
        row[x * 4 + 2] = in[x * 4 + 0];
#else
        row[x * 4 + 0] = in[x * 4 + 0];
        row[x * 4 + 1] = in[x * 4 + 1];
        row[x * 4 + 2] = in[x * 4 + 2];
#endif
        row[x * 4 + 3] = in[x * 4 + 3];
      }
    }
    ras->unlock(i);
    src += bytes;
    left -= bytes;
    size = size > 1 ? size / 2 : 0;
  }

  RwTexture *tex = RwTextureCreate(ras);
  if (tex == nil) {
    RwRasterDestroy(ras);
    return nil;
  }
  RwTextureSetFilterMode(tex, rwFILTERLINEAR);
  return tex;
}

// One part of a bake becomes one atomic: an RpGeometry in world space with one
// material - the chunk's page, or none when the page did not fit - and the alpha
// class the crate reported.
static RpAtomic *InstallPart(const LodPartView &part, RwTexture *atlas,
                             long long &bytes) {
  if (part.num_vertices == 0 || part.num_triangles == 0 || part.positions == nil ||
      part.triangles == nil)
    return nil;

  // The world's own surfaces are lit by the frame's ambient light added to their
  // baked prelight. Without the LIGHT flag this pipe adds nothing, and a chunk
  // of the same buildings comes out as a shadow of the real thing.
  uint32 flags = rpGEOMETRYPRELIT | rpGEOMETRYLIGHT;
  if (atlas != nil)
    flags |= rpGEOMETRYTEXTURED;

  RpGeometry *geo = RpGeometryCreate((int32)part.num_vertices,
                                     (int32)part.num_triangles, flags);
  if (geo == nil)
    return nil;
  RpGeometryLock(geo, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKPRELIGHT |
                          rpGEOMETRYLOCKPOLYGONS | rpGEOMETRYLOCKTEXCOORDS);
  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *verts = RpMorphTargetGetVertices(morph);
  RwRGBA *colours = RpGeometryGetPreLightColors(geo);
  RwTexCoords *uv0 = RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);
  for (uint32 v = 0; v < part.num_vertices; v++) {
    verts[v].x = part.positions[v].x;
    verts[v].y = part.positions[v].y;
    verts[v].z = part.positions[v].z;
    if (part.colours_rgba != nil) {
      colours[v].red = part.colours_rgba[v * 4 + 0];
      colours[v].green = part.colours_rgba[v * 4 + 1];
      colours[v].blue = part.colours_rgba[v * 4 + 2];
      colours[v].alpha = part.colours_rgba[v * 4 + 3];
    } else {
      colours[v].red = colours[v].green = colours[v].blue = colours[v].alpha = 255;
    }
    if (uv0 != nil) {
      uv0[v].u = part.uvs != nil ? part.uvs[v * 2 + 0] : 0.0f;
      uv0[v].v = part.uvs != nil ? part.uvs[v * 2 + 1] : 0.0f;
    }
  }
  RpTriangle *trisOut = RpGeometryGetTriangles(geo);
  for (uint32 t = 0; t < part.num_triangles; t++) {
    trisOut[t].v[0] = part.triangles[t].v[0];
    trisOut[t].v[1] = part.triangles[t].v[1];
    trisOut[t].v[2] = part.triangles[t].v[2];
    trisOut[t].matId = 0;
  }

  RpMaterial *mat = RpMaterialCreate();
  if (atlas != nil)
    RpMaterialSetTexture(mat, atlas);
  geo->matList.appendMaterial(mat);
  RpMaterialDestroy(mat);

  geo->calculateBoundingSphere();
  RpGeometryUnlock(geo);

  RpAtomic *atomic = RpAtomicCreate();
  if (atomic == nil) {
    RpGeometryDestroy(geo);
    return nil;
  }
  RpAtomicSetGeometry(atomic, geo, 0);
  RpGeometryDestroy(geo);
  RwFrame *frame = RwFrameCreate();
  RwMatrixSetIdentity(RwFrameGetMatrix(frame));
  RwFrameUpdateObjects(frame);
  RpAtomicSetFrame(atomic, frame);
#ifdef EXTENDED_PIPELINES
  Coral::AttachWorldPipe(atomic);
  atomic->getPipeline()->instance(atomic);
#endif

  bytes += (long long)part.num_vertices * 24 + (long long)part.num_triangles * 6;
  return atomic;
}

// Turns one finished bake into atomics. A chunk whose bake came back empty is
// left without geometry and is simply not drawn; nothing stands in for it.
static void InstallChunk(const LodChunkOutputView &view, Chunk &chunk) {
  ChunkMesh &mesh = chunk.mesh;

  RwTexture *atlas = nil;
  long long atlasBytes = (long long)view.atlas_bytes;
  if (view.atlas_base_size > 0) {
    atlas = UploadAtlas(view);
    if (atlas == nil) {
      LOGD(LOGCAT_LOD, "lod: chunk at %.0f,%.0f: the page could not be uploaded, "
            "the chunk keeps its flat colour\n",
            (double)chunk.x0, (double)chunk.y0);
      atlasBytes = 0;
    }
  }

  long long bytes = 0;
  int parts = 0;
  CVector bmin(1e30f, 1e30f, 1e30f), bmax(-1e30f, -1e30f, -1e30f);
  for (int cls = 0; cls < LOD_CHUNK_ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < LOD_LIT_CLASSES; lit++) {
      const LodPartView &part = view.parts[cls][lit];
      if (part.num_vertices == 0 || part.num_triangles == 0)
        continue;
      RpAtomic *atomic = InstallPart(part, atlas, bytes);
      if (atomic == nil)
        continue;
      mesh.parts.push_back(atomic);
      parts++;
      bmin.x = fminf(bmin.x, part.bmin.x);
      bmin.y = fminf(bmin.y, part.bmin.y);
      bmin.z = fminf(bmin.z, part.bmin.z);
      bmax.x = fmaxf(bmax.x, part.bmax.x);
      bmax.y = fmaxf(bmax.y, part.bmax.y);
      bmax.z = fmaxf(bmax.z, part.bmax.z);
    }
  if (atlas != nil)
    RwTextureDestroy(atlas);

  if (parts == 0)
    return;

  mesh.tris = view.total_triangles;
  mesh.bytes = bytes;
  mesh.bmin = bmin;
  mesh.bmax = bmax;
  mesh.centre = (bmin + bmax) * 0.5f;
  mesh.page = view.atlas_base_size;
  float dx = bmax.x - bmin.x;
  float dy = bmax.y - bmin.y;
  float dz = bmax.z - bmin.z;
  mesh.radius = sqrtf(dx * dx + dy * dy + dz * dz) * 0.5f;

  ChunkLevelsBuilt++;
  ChunkTris += (int)view.total_triangles;
  ChunkBytes += bytes;
  ChunkDroppedTris += (int)view.dropped_triangles;
  if (atlasBytes > 0) {
    AtlasPages++;
    AtlasBytes += atlasBytes;
  }
}

// The whole bake: one synchronous call per chunk, while the level screen is up.
// A chunk is merged once, at the finest cell, and the four rings share it.
static void BakeChunks(void) {
  if (!LodGenRust::Ready() || s_chunks.empty())
    return;

  const uint32 generation = LodGenRust::Generation();
  const int total = (int)s_chunks.size();
  int done = 0;

  for (size_t i = 0; i < s_chunks.size(); i++) {
    Chunk &chunk = s_chunks[i];
    std::vector<LodChunkInstance> &instances = s_chunkInstances[i];

    LodChunkJobDesc job;
    memset(&job, 0, sizeof(job));
    job.generation = generation;
    job.level = LEVEL_L1;
    // The page is one texel per two metres of chunk: a 512 m chunk gets a 256
    // page, a 2048 m one the full 512. Blurry far away is the point of a page.
    job.atlas_size = PageEdgeOf(chunk.size, LEVEL_L1);
    job.textured = 1;
    job.origin.x = chunk.x0;
    job.origin.y = chunk.y0;
    job.origin.z = 0.0f;
    job.size = chunk.size;
    // Two metres, and it divides every chunk edge (all powers of two from 256
    // up), so two chunks quantise a shared world position to the same point.
    job.cell_size = 0.5f;
    // The inset is already in the instance transforms (see BucketInstances): it
    // is a per-object property and the crate would apply one value to a whole
    // chunk, ground plates included.
    job.inset = 1.0f;
    job.instances = instances.empty() ? nil : &instances[0];
    job.num_instances = (uint32)instances.size();

    LodChunkOutputView view;
    memset(&view, 0, sizeof(view));
    LodChunkOutputHandle *handle = nil;
    if (LodGenRust::BuildChunk(job, view, &handle)) {
      if (view.stage != LOD_STAGE_EMPTY)
        InstallChunk(view, chunk);
      LodGenRust::FreeChunk(handle);
    }
    done++;

    if ((done & 3) == 0 || done == total) {
      char line[128];
      snprintf(line, sizeof(line), "Far field: %d of %d chunks", done, total);
      LoadingScreen("Loading the Game", line, nil);
    }
  }

  LOGD(LOGCAT_LOD, "lod: %d chunks baked (%d with geometry), %d additive "
        "triangles dropped\n",
       done, ChunkLevelsBuilt, ChunkDroppedTris);
}

/*
 * The bake, from top to bottom.
 */
void SeedAtLevelLoad(void) {
  if (!Wanted()) {
    s_baked = false;
    return;
  }

  float start = NowMs();
  s_lastBakeStart = start;
  FreeChunks();
  s_textures.clear();
  s_textureBytes = 0;
  ChunkUnit = CHUNK_MIN;
  EnsureCacheDir();
  char cacheDir[512];
  snprintf(cacheDir, sizeof(cacheDir), "%s", CacheDir().c_str());
  LodGenRust::Reset(cacheDir);

  LoadingScreen("Loading the Game", "Far field: reading the map", nil);
  CollectInstances();
  float afterCollect = NowMs();

  LoadingScreen("Loading the Game", "Far field: streaming the models", nil);
  SnapshotModels();
  float afterSnapshot = NowMs();

  LoadingScreen("Loading the Game", "Far field: cutting the map", nil);
  Occupancy grid;
  if (BuildOccupancy(grid)) {
    DilateOccupancy(grid);
    std::vector<int> label;
    int labels = LabelCells(grid, label);
    AssignInstancesToComponents(grid, label, labels);
  }
  for (size_t i = 0; i < s_components.size(); i++)
    BuildChunksOfComponent(s_components[i], (int)i);
  ChunkCount = (int)s_chunks.size();
  // The ring radii are the chunk grid's business: each is a whole number of
  // chunk units, so a ring is always a set of whole chunks and no seam can fall
  // inside one.
  ClampDistances();
  float afterChunks = NowMs();

  BucketInstances();
  LoadingScreen("Loading the Game", "Far field: baking the chunks", nil);
  BakeChunks();
  float afterBake = NowMs();

  // The bake is done and the game keeps only the uploaded geometry: the crate
  // may forget the model snapshots, the clustered proxies and the texture
  // copies it worked from.
  LodGenRust::Invalidate();
  // The same mesh serves every level, so each level holds every chunk.
  for (int l = 0; l < LEVELS; l++)
    BuiltPerLevel[l] = ChunkLevelsBuilt;
  s_baked = true;
  BakeSeconds = (NowMs() - start) / 1000.0f;

  LOGD(LOGCAT_LOD, "lod: baked in %.1f s (collect %.1f, models %.1f, chunks %.1f, "
        "meshes %.1f) - %d components, %d chunks, %d chunk meshes, %d triangles, "
        "%.0f MB of geometry, %d pages (%.0f MB), unit %.0f m, rings %.0f/%.0f/%.0f m\n",
       (double)BakeSeconds, (double)(afterCollect - start) / 1000.0,
       (double)(afterSnapshot - afterCollect) / 1000.0,
       (double)(afterChunks - afterSnapshot) / 1000.0,
       (double)(afterBake - afterChunks) / 1000.0, ComponentCount, ChunkCount,
       ChunkLevelsBuilt, ChunkTris, (double)ChunkBytes / (1024.0 * 1024.0),
       AtlasPages, (double)AtlasBytes / (1024.0 * 1024.0), (double)ChunkUnit,
       (double)Distance, (double)FarDistance, (double)CoarseDistance);
  DumpBake();
}

/*
 * The draw.
 *
 * Every chunk is drawn at exactly one level, the one its distance asks for, so
 * the levels tile the map instead of covering it. The coarsest is drawn first
 * and the finest last, which is the order the rings are described in.
 */
void Render(void) {
  LastFrameMs = 0.0f;
  LastFrameChunks = 0;
  for (int level = 0; level < LEVELS; level++) {
    LastFrameDraws[level] = 0;
    LastFrameTris[level] = 0;
  }
  if (!Wanted() || !s_baked || s_chunks.empty())
    return;

  uint32 startCycles = CTimer::GetCurrentTimeInCycles();
  CVector cam = TheCamera.GetPosition();
  int drawn = 0, tris = 0;

  // The whole state is set here and not only the states the chunks happen to
  // touch: this pass runs early in the frame and everything it leaves inherited
  // is whatever the previous frame ended with. Opaque means replace, so the
  // blend is ONE/ZERO and the stencil is off.
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDZERO);
  RwRenderStateSet(rwRENDERSTATESTENCILENABLE, (void *)FALSE);
  SetCullMode(rwCULLMODECULLBACK);
  SetAmbientColours();
  DeActivateDirectional();

  for (size_t i = 0; i < s_chunks.size(); i++) {
    Chunk &chunk = s_chunks[i];
    chunk.drawn = false;
    chunk.drawnLevel = -1;
    float dx = fmaxf(fmaxf(chunk.x0 - cam.x, cam.x - (chunk.x0 + chunk.size)), 0.0f);
    float dy = fmaxf(fmaxf(chunk.y0 - cam.y, cam.y - (chunk.y0 + chunk.size)), 0.0f);
    int level = LevelAt(sqrtf(dx * dx + dy * dy));
    if (!ShowLevel[level])
      continue;
    ChunkMesh &cl = chunk.mesh;
    if (cl.parts.empty())
      continue;
    if (!TheCamera.IsSphereVisible(cl.centre, cl.radius))
      continue;
    for (size_t p = 0; p < cl.parts.size(); p++)
      WorldRender::DrawTileAtomic(cl.parts[p], WorldRender::WORLD_TILE_LOD, 7);
    chunk.drawn = true;
    chunk.drawnLevel = level;
    drawn++;
    tris += (int)cl.tris;
    LastFrameDraws[level]++;
    LastFrameTris[level] += (int)cl.tris;
  }

  // The world passes expect these back.
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);

  LastFrameChunks = drawn;
  LastFrameMs = (CTimer::GetCurrentTimeInCycles() - startCycles) /
                (float)CTimer::GetCyclesPerMillisecond();
  (void)LastFrameTris;
}

/*
 * The report.
 */
void DumpBake(void) {
  LOGD(LOGCAT_LOD, "lod: bake %.2f s, %d components, %d chunks, unit %.0f m, rings "
        "%.0f / %.0f / %.0f m\n",
       (double)BakeSeconds, ComponentCount, ChunkCount, (double)ChunkUnit,
       (double)Distance, (double)FarDistance, (double)CoarseDistance);

  // The components, biggest first: a map that is one city plus a mod's area has
  // to say so with numbers.
  std::vector<int> order(s_components.size());
  for (size_t i = 0; i < order.size(); i++)
    order[i] = (int)i;
  std::sort(order.begin(), order.end(), [](int a, int b) {
    return s_components[a].instances.size() > s_components[b].instances.size();
  });
  for (size_t k = 0; k < order.size(); k++) {
    const Component &c = s_components[order[k]];
    LOGD(LOGCAT_LOD, "lod:   area %d: %d instances, %.0f x %.0f m at %.0f,%.0f, "
          "%d chunks%s\n",
         c.index, (int)c.instances.size(), (double)(c.x1 - c.x0),
         (double)(c.y1 - c.y0), (double)((c.x0 + c.x1) * 0.5f),
         (double)((c.y0 + c.y1) * 0.5f), (int)c.chunks.size(),
         k == 0 ? " (the main map)" : "");
  }

  // The sizes the quadtree chose, and how full the chunks are.
  std::vector<float> sizes;
  int minPer = 0x7FFFFFFF, maxPer = 0;
  long long totalPer = 0;
  for (size_t i = 0; i < s_chunks.size(); i++) {
    sizes.push_back(s_chunks[i].size);
    int n = (int)s_chunkInstances[i].size();
    minPer = std::min(minPer, n);
    maxPer = std::max(maxPer, n);
    totalPer += n;
  }
  std::sort(sizes.begin(), sizes.end());
  if (sizes.empty())
    minPer = 0;
  if (!sizes.empty())
    LOGD(LOGCAT_LOD, "lod:   chunk size %.0f m at the smallest, %.0f m at the "
          "largest, %.0f m median; instances per chunk %d..%d, %.1f average\n",
         (double)sizes.front(), (double)sizes.back(),
         (double)sizes[sizes.size() / 2], minPer, maxPer,
         s_chunks.empty() ? 0.0 : (double)totalPer / s_chunks.size());

  LOGD(LOGCAT_LOD, "lod:   one mesh per chunk: %d triangles, %.1f MB geometry, "
        "%d pages (%.1f MB), cell %.1f m\n",
       ChunkTris, (double)ChunkBytes / (1024.0 * 1024.0), AtlasPages,
       (double)AtlasBytes / (1024.0 * 1024.0), 2.0);

  LOGD(LOGCAT_LOD, "lod: %d of %d placed models snapshotted, %d instances had no "
        "model, %d models could not be streamed, %d chunk meshes built, %d "
        "additive triangles dropped\n",
       s_modelsSnapshotted, s_modelsWanted, s_instancesNoModel, s_modelsFailed,
       ChunkLevelsBuilt, ChunkDroppedTris);
}

void DumpChunks(int maxLines) {
  LOGD(LOGCAT_LOD, "lod: last frame drew %d chunks, %d triangles, %.2f ms; rings "
        "%.0f / %.0f / %.0f m\n",
       LastFrameChunks, ChunkTris, (double)LastFrameMs, (double)Distance,
       (double)FarDistance, (double)CoarseDistance);
  for (int level = 0; level < LEVELS; level++)
    LOGD(LOGCAT_LOD, "lod:   L%d: %d chunks drawn, %d triangles, switch %d\n",
         level + 1, LastFrameDraws[level], LastFrameTris[level],
         (int)ShowLevel[level]);

  CVector cam = TheCamera.GetPosition();
  int lines = 0;
  for (size_t i = 0; i < s_chunks.size() && lines < maxLines; i++) {
    const Chunk &chunk = s_chunks[i];
    float dx = fmaxf(fmaxf(chunk.x0 - cam.x, cam.x - (chunk.x0 + chunk.size)), 0.0f);
    float dy = fmaxf(fmaxf(chunk.y0 - cam.y, cam.y - (chunk.y0 + chunk.size)), 0.0f);
    float d = sqrtf(dx * dx + dy * dy);
    LOGD(LOGCAT_LOD, "lod:   chunk %d,%d %.0f m at %.0f,%.0f: %.0f m away, level "
          "%d%s, %d parts, %d triangles\n",
         chunk.gx, chunk.gy, (double)chunk.size, (double)(chunk.x0 + chunk.size * 0.5f),
         (double)(chunk.y0 + chunk.size * 0.5f), (double)d, LevelAt(d) + 1,
         chunk.drawn ? " drawn" : "", (int)chunk.mesh.parts.size(),
         chunk.drawn ? (int)chunk.mesh.tris : 0);
    lines++;
  }
}

/*
 * Lifecycle.
 */
void SwitchMode(int8 mode) {
  if (mode == ActiveMode)
    return;
  ActiveMode = mode;
  // The other mode's geometry is not needed: the far field is dropped when the
  // map's own stand-ins take over, and baked again when it comes back.
  for (size_t i = 0; i < s_chunks.size(); i++)
    FreeChunkMesh(s_chunks[i].mesh);
  if (Generated() && !s_baked && Started)
    SeedAtLevelLoad();
}

void Invalidate(void) {
  LodGenRust::Invalidate();
  FreeChunks();
  s_baked = false;
  s_textures.clear();
  s_textureBytes = 0;
  SkippedStandIns = 0;
}

void Shutdown(void) {
  FreeChunks();
  LodGenRust::Destroy();
  s_baked = false;
  Started = false;
}

} // namespace LodGen
