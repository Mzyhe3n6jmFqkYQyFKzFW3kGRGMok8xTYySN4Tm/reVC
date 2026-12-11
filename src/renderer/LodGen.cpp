#include "common.h"

// The engine's own world passes, switched off while "only the chain" is on.
extern bool gbRenderWorld0;
extern bool gbRenderWorld1;
extern bool gbRenderWorld2;
extern bool gbRenderWater;

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <errno.h>
#include <functional>
#include <memory>
#include <mutex>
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
#include "Draw.h"
#include "DummyObject.h"
#include "FileMgr.h"
#include "Lights.h"
#include "LodGen.h"
#include "LodGenRust.h"
#include "LodGenRustShim.h"
#include "ModelInfo.h"
#include "Occlusion.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Renderer.h"
#include "Streaming.h"
#include "Timer.h"
#include "Treadable.h"
#include "TxdStore.h"
#include "WaterLevel.h"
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
//
// 4: every surface carries its alpha class and the lighting of the atomic it
//    came from, and a tile can carry a baked albedo.
#define LOD_GENERATOR_VERSION 5u

// The main-thread work of one frame, in the worst case: at most this many
// models are copied out of RenderWare and this many finished tiles are pushed
// into it. The time budget (BuildMs) stops the rest, so a teleport cannot spend
// a whole frame on the chain.
#define MAX_FRAME_SNAPSHOTS 6
#define MAX_FRAME_UPLOADS 2

// How many models a tile may ask the streamer for in one tick. The chain is
// building a handful of tiles at a time and each of them wants tens of models;
// at twelve a tick a chunk sat unresolved for seconds and then settled for its
// floor apron, which is what most of the air view was.
#define MAX_PROXY_REQUESTS_PER_TICK 48

// How long a tile waits for models that are still streaming before it is built
// with what it has, so nothing stays a hole. Wall-clock time, not attempts: an
// attempt counter that is only advanced on some of the return paths is a tile
// that waits for ever.
#define MAX_MODEL_WAIT_MS 4000

// The pixel copies of the textures a chart atlas samples follow what is being
// built: past this, the textures nothing holds any more give their texels back
// (their average colour and alpha stay).
#define TEXTURE_CACHE_MB 24

// A tile is rebuilt once the camera has moved this fraction of the switch
// distance away from where its fringe was cut. The cut radius is the switch
// distance minus the same amount, so the geometry that was dropped stays inside
// the detail radius for the whole life of the build: a tile can never have a
// hole where the real models stop, only a stale fringe, and a real surface
// always wins the depth test against that (see the tile depth bias).
#define TILE_REBUILD_FRACTION 0.5f

// Tiles per axis of the map, counted from the world origin in both directions.
// 32 tiles of 250 m is 8 km either way, which covers any map that fits.
#define BLOCK_RANGE 32
#define BLOCK_CELLS (2 * BLOCK_RANGE)
#define NUM_BLOCK_SLOTS (BLOCK_CELLS * BLOCK_CELLS)

// Below this height the camera is down among the real models, so the tile it
// stands in is left to them. Above it the chain draws the near ring as well:
// from the air that ring is where the real world ends and a skyline a few
// hundred metres away would otherwise be missing entirely.
#define NEAR_GROUND_HEIGHT 80.0f

namespace LodGen {

// The shipped default is the map's own stand-ins: the generated mode is still
// being worked on and its far field does not read as the city yet, so the
// authored LODs are what a fresh install gets. The mode switch stays live, and
// the generated path is one [Lod] Mode = "generated" away.
int8 ModeIndex = LOD_MODE_ORIGINAL;
int8 ActiveMode = LOD_MODE_ORIGINAL;
bool Started = false;

// The crate merges, and the C++ merge is kept next to it as the reference. A
// build always has both: the FFI boundary is plain data, so the choice is one
// flag and a rebuild, and the two can be compared in one session.
int8 Backend = LOD_BACKEND_RUST;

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
float Inset = 0.99f;
int8 TextureLevels = 4;
// 512 at the finest, halved per level: a 250 m tile at 512 is half a metre per
// texel, at 256 one metre, at 128 two. The coarse levels are the same bake seen
// through a smaller texture, which is what keeps a merged block looking like the
// buildings it merged instead of one average colour.
int32 AtlasSize = 512;
int32 AtlasMB = 160;
int8 Threads = 0;
float BuildMs = 2.0f;
bool Occlusion = true;

int SkippedStandIns = 0;
float LastFrameMs = 0.0f;
int LastFrameDraws = 0;
int LastFrameOccluded = 0;
float WorstBuildMs = 0.0f;
float WorstFrameMs = 0.0f;
int BuiltTiles = 0;
int AtlasTiles = 0;
size_t AtlasBytes = 0;
int PendingTiles = 0;
int BuiltPerLevel[LEVELS] = {0, 0, 0, 0};
int MergedChunks = 0;
int SilhouetteChunks = 0;
int ApronChunks = 0;
int ClassTris[4] = {0, 0, 0, 0};
int MissingInView = 0;
int CoarserInView = 0;
int SkippedNear = 0;
float CameraHeight = 0.0f;
long long GeometryBytes = 0;
long long TexturePixelBytes = 0;
long long SilhouetteBytes = 0;
int CoverTiles = 0;
float TimeToCoverMs = -1.0f;
float TimeToCoarseMs = -1.0f;
float TimeToFineMs = -1.0f;

bool Generated(void) { return ActiveMode == LOD_MODE_GENERATED; }

bool Wanted(void) { return Generated() && Enabled; }

// Whether the crate merges this frame's tiles. The C++ merge is the reference
// and the two build the same tiles from the same instances, so the flag is the
// only thing that has to change; a build where the crate could not start says so
// once and falls back to the reference instead of drawing nothing.
static bool RustBackend(void) {
  return Backend == LOD_BACKEND_RUST && LodGenRust::Ready();
}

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
  // The knobs that a settings file can get wrong. The atlas edge is a device
  // texture, so it is kept inside what every device takes (64..1024, powers of
  // two by way of the halving above); the rest are ranges a slider or a hand
  // edit cannot usefully leave.
  if (AtlasSize < 128)
    AtlasSize = 128;
  if (AtlasSize > 1024)
    AtlasSize = 1024;
  if (AtlasMB < 0)
    AtlasMB = 0;
  if (AtlasMB > 1024)
    AtlasMB = 1024;
  if (TextureLevels < 0)
    TextureLevels = 0;
  if (TextureLevels > LEVELS)
    TextureLevels = LEVELS;
  if (Threads < 0)
    Threads = 0;
  if (Threads > 8)
    Threads = 8;
  if (BuildMs < 0.0f)
    BuildMs = 0.0f;
  if (BuildMs > 8.0f)
    BuildMs = 8.0f;
  if (Inset <= 0.0f || Inset > 1.0f)
    Inset = 1.0f;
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
 * Data. Everything a worker touches is a plain array: the worker never holds an
 * Rp* object, a streamed model or anything that allocates through the engine.
 */

// The alpha class of a surface. The four are four different states on the
// device: an opaque surface writes depth and ignores its alpha, a cut-out one
// keeps depth and is alpha tested, a blended one does not write depth, and an
// additive one adds instead of mixing. A batch is one class, so one draw never
// needs two of them.
enum {
  ALPHA_OPAQUE = 0,
  ALPHA_CUTOUT,
  ALPHA_BLEND,
  ALPHA_ADD,
  ALPHA_CLASSES
};
// Lighting is the second axis of a batch: the world pass adds the frame's
// ambient to a lit surface and black to an unlit one (prelit only), and one
// draw cannot do both. Realistically a tile uses two or three of the eight, and
// the empty ones cost nothing.
enum { LIT_OFF = 0, LIT_ON = 1 };

struct MeshTri {
  uint16 v[3];
  uint16 mat;
};

// What a material's texture looks like, copied out of the device once: the
// average colour stands in for it on an untextured level, the alpha tells the
// snapshot whether the surface is transparent at all, and the pixels are what
// the tile's atlas is sampled from.
struct TextureData {
  int w, h;
  bool hasAlpha;
  CVector average;
  std::vector<uint8> rgba;
};

// One mesh, in plain floats: a model's source data, a model's clustered
// stand-in, or one alpha class of a tile. The same layout serves all three, so
// the clusterer and the tile merge are pure functions over it and neither
// touches RenderWare.
struct MeshData {
  CVector bmin, bmax;
  CVector avgPrelit; // 0..1, the source's baked lighting
  std::vector<CVector> pos;
  std::vector<CVector> nrm;    // empty when the source has none at all
  std::vector<uint8> col;      // RGBA per vertex, 255 when the source has none
  std::vector<float> uv;       // 2 per vertex, empty when the source has none
  std::vector<MeshTri> tri;
  std::vector<uint8> matClass;  // ALPHA_*
  std::vector<uint8> matLit;    // LIT_*
  std::vector<uint8> matColour; // RGBA per material
  // The average colour of each material's texture and whether that texture has
  // transparent texels, cached with the mesh: an untextured level needs exactly
  // these two and must not pull the texture dictionary in for them.
  std::vector<uint8> matAvg;      // RGB per material
  std::vector<uint8> matHasAlpha; // 0/1 per material
  std::vector<std::string> matTexName;
  // Runtime only, never cached: the texture copies the tile merge bakes from.
  std::vector<std::shared_ptr<const TextureData>> matTex;

  int numVertices(void) const { return (int)pos.size(); }
  int numTriangles(void) const { return (int)tri.size(); }
  int numMaterials(void) const { return (int)matClass.size(); }
};

// A tile's albedo, baked from its own surfaces by a worker.
struct AtlasImage {
  int size;
  std::vector<uint8> rgba; // size * size * 4, RGBA
};

// One placed building and the mesh it resolved to. The job carries a copy of
// the matrix, never the entity.
struct TileItem {
  CVector right, forward, up, pos;
  std::shared_ptr<const MeshData> mesh;
  bool clip; // keep only the triangles that fall inside this tile
};

// One alpha class of one tile, in world space.
struct OutPart {
  std::vector<CVector> pos;
  std::vector<CVector> nrm;
  std::vector<uint8> col;  // RGBA per vertex
  std::vector<float> uv;   // 2 per vertex, into the tile's atlas
  std::vector<MeshTri> tri;
  CVector bmin, bmax;
};

struct TileResult {
  uint32 generation;
  int level, bx, by;
  int missing; // models the tile was built without
  CVector camera;
  std::shared_ptr<const AtlasImage> atlas;
  OutPart part[ALPHA_CLASSES][2];
  uint32 triangles;
  // Nothing but the floor apron: the chunk's models were not there, so it has to
  // be asked for again rather than counting as done.
  bool floorOnly;
};

struct Batch {
  uint8 state; // BATCH_*
  uint8 job;      // a worker is merging this tile
  uint8 warned;   // it has already said it built without some models
  uint16 missing; // models it could not get last time
  uint32 tris;
  uint32 draws;
  // Triangles per alpha class, so a stand-in that ended up blended says so in
  // the numbers instead of only in the picture.
  uint32 trisByClass[ALPHA_CLASSES];
  size_t geomBytes;  // its vertex and index buffers
  size_t atlasBytes; // what this tile's atlas is charged to the budget
  uint32 drawnFrame; // the last render frame that drew it
  uint32 jobFrame;   // the frame the merge was handed to a worker
  uint32 triedFrame; // the last frame a build of it was attempted
  // Built from the floor apron alone, because none of the chunk's models had
  // arrived. Such a batch is drawable but it is not finished: the draw asks for
  // it again instead of leaving a slab of ground colour where a district is.
  uint8 floorOnly;
  // How complete the chunk is (LOD_STAGE_*): merged from DFF proxies only,
  // standing on boot silhouettes, or floor alone. A silhouette chunk is a
  // finished chunk for as long as its models are not streamed, and it is merged
  // again when one of them arrives.
  uint8 stage;
  uint32 rebuildAt;  // NowMs() after which a tile built with gaps is redone
  float nextAttempt; // NowMs() before which a waiting tile is not retried
  int32 cursor;      // how far into its instance list the item list is built
  float waitSince;   // NowMs() when it started waiting for models
  // The merge input, built across frames: a tile with more models than a frame
  // can afford continues where it stopped instead of starting over.
  std::vector<TileItem> items;
  CVector builtFor; // the camera the fringe was cut around
  CVector bmin, bmax, centre;
  float radius;
  struct Part {
    RpAtomic *atomic;
    RpGeometry *geometry;
    uint8 cls;
    uint8 lit;
    uint32 tris;
  } part[ALPHA_CLASSES][2];
  std::vector<int32> pending;
};

enum {
  BATCH_EMPTY = 0, // nothing to draw here
  BATCH_WANTED,    // a frame asked for it
  BATCH_WORKING,   // building, waiting for models or a worker
  BATCH_BUILT,
  BATCH_GAVEUP,
};

// Stage 0: one crude box per placed instance, merged per tile, built on the main
// thread from the placement alone. It asks nothing of the model (no DFF, no TXD,
// no clustering, no texture), so it exists from the first frames and is what
// makes the far field covered before anything has streamed in. It is replaced by
// the first staged level and thrown away then: the chain only ever goes up.
struct Cover {
  RpAtomic *atomic;
  RpGeometry *geometry;
  uint32 tris;
  CVector centre;
  float radius;
  uint8 state; // COVER_*
};
enum {
  COVER_NONE = 0,
  COVER_WANTED,
  COVER_BUILT,
  COVER_GAVEUP, // the tile has nothing in it
};

// One grid for the whole chain: every level is a set of the same 250 m tiles,
// so a tile of the map is drawn at exactly one level and never twice - the
// level its distance selects, or the next coarser one that exists. The tiles
// also keep the merge cheap and the geometry cullable.
// 250 m, so that the tile the camera stands in is always smaller than the
// detail distance (its diagonal is 354 m): that whole tile is drawn by the real
// models and never by a stand-in, and a stand-in is a little fatter than the
// model it stands for, which at arm's length would cover it.
static const float BLOCK_SIZE = 250.0f;
// The cell a tile's triangles are clustered into, in metres, per level. It
// follows the band: L1 keeps nearly the source surfaces, and each level after it
// merges harder, so a coarse level is a district seen as a few dozen pieces
// instead of one box per building.
static const float s_cellSize[LEVELS] = {1.5f, 4.0f, 8.0f, 32.0f};
// No level is drawn as "one box per building" any more: every level, L4
// included, is merged surfaces with its own (coarser) texture. A box per
// building was the reason L2+ sampled one chart centre and read as a field of
// pale slabs.
static inline bool BoxLevel(int level) {
  (void)level;
  return false;
}

// The atlas edge of a level: the finest gets [Lod] AtlasSize, every level after
// halves it, and a level past [Lod] TextureLevels gets none at all. Every level
// that carries an atlas bakes the same source textures at its own edge, so a
// coarse level is the same city seen through a smaller texture rather than a
// field of averaged colours.
static int AtlasSizeOfLevel(int level) {
  if (level >= (int)TextureLevels)
    return 0;
  int size = AtlasSize;
  for (int i = 0; i < level && size > 64; i++)
    size >>= 1;
  return size >= 64 ? size : 0;
}

struct Instance {
  int32 model;
  CVector right, forward, up, pos;
  // This model is wider than a tile, so it was added to every tile its box
  // reaches into and the merge keeps only the triangles that belong to the tile
  // it is merging. Without the flag a normal building near a tile edge would be
  // clipped too, which is more risk than the hole it would heal.
  bool clip;
};

static std::vector<Instance> s_instances;
static std::vector<int32> s_tileInstances[NUM_BLOCK_SLOTS];
static std::vector<Batch> s_batches[LEVELS];
static std::vector<Cover> s_cover;
static uint16 s_blockInstances[NUM_BLOCK_SLOTS];

// The boot capture of the map's collision (see ColSilhouette in LodGen.h).
// Four flat arrays plus one header per model: the primitives of every model sit
// next to each other, so the whole table is a handful of allocations and the
// Rust registration of phase 3 can borrow a range of them without a copy.
struct SilRecord {
  uint32 firstBox, numBoxes;
  uint32 firstSphere, numSpheres;
  uint32 firstVertex, numVertices;
  uint32 firstTriangle, numTriangles;
  CVector bmin, bmax;
  float radius;
  int32 colSlot;
  int32 model;
  uint8 dominantSurface;
  uint8 hasVolumes;
};
static std::vector<SilRecord> s_sil;
static std::vector<ColSilBox> s_silBoxes;
static std::vector<ColSilSphere> s_silSpheres;
static std::vector<ColSilVertex> s_silVertices;
static std::vector<ColSilTri> s_silTris;
// Model id to index in s_sil, or -1. Empty until the capture has run.
static std::vector<int32> s_silByModel;
static size_t s_silBytes;
static bool s_silCaptured;

// The land/water raster, copied next to it.
static std::vector<int8> s_waterCells;
static std::vector<float> s_waterLevels;
static ColWaterMask s_water;
static bool s_waterCaptured;

// Per model, per level: the merge source, kept only while that level builds.
struct ProxyEntry {
  uint8 state;
  uint8 cacheTried;
  uint8 haveHash;
  uint32 hash;
  uint32 sourceTriangles;
  std::shared_ptr<const MeshData> mesh;
};
enum {
  PROXY_NONE = 0,
  PROXY_QUEUED,      // clustering on a worker
  PROXY_CACHE,       // reading the cache file on a worker
  PROXY_READY,
  PROXY_GAVEUP,
};
static std::vector<ProxyEntry> s_proxy[LEVELS];
static int s_proxyCursor[LEVELS];

// The rust backend's copy of the same idea, one entry per model and not per
// level: the crate clusters a model for the level a tile asks for, on the worker
// that builds that tile. What the main thread does is copy the model's geometry
// out of RenderWare once, while it is resident, and hand it over.
enum {
  RUST_PROXY_NONE = 0, // never looked at, or a resident model worth copying
  RUST_PROXY_WAIT,     // streamed in later, or waiting for this frame's budget
  RUST_PROXY_SENT,     // the crate has the source geometry
  RUST_PROXY_GAVEUP,   // no usable geometry at all
};
static std::vector<uint8> s_rustProxy;
// Models the boot capture did not know and a tile still placed, registered from
// their outer box so the crate always has something to draw for them.
static int s_rustSynthetic;
// How many empty results the crate has handed back, so the first few say which
// tile and why instead of hiding behind a silent GAVEUP.
static int s_rustEmpty;

// Textures, copied out of the device once. The key is checked against the name
// so a freed and re-created texture that lands on the same address is not
// mistaken for the old one.
struct TextureSlot {
  char name[32];
  std::shared_ptr<const TextureData> data;
};
static std::unordered_map<RwTexture *, TextureSlot> s_textureByPtr;
static size_t s_textureBytes;
// Textures the device could not hand back as pixels, counted and named once:
// they are the difference between a chart that shows a wall and a chart that is
// a flat fill.
static int s_unreadableTextures;
static int s_unreadableNamed;
static std::unordered_map<std::string, RwTexture *> s_foundTexture;

// Authored stand-ins whose models still have to be streamed after a switch to
// original mode, so the far map fills in without waiting for the round robin.
static std::vector<int32> s_warmup;

// The tiles the last draw asked for, in the order the chain should fill them:
// the stage-0 cover first (it costs nothing and it is what makes the map look
// covered), then the coarse stage-1 level, then the level the distance asks for.
// Within one class, nearest first.
enum { WANT_COVER = 0, WANT_COARSE, WANT_FINAL };
struct WantSlot {
  int32 slot;
  int16 level;
  uint8 prio;
  float dist;
};
static std::vector<WantSlot> s_wantList;
static std::vector<WantSlot> s_wantNext;
// The tiles in front of the camera this frame, and the watch that times how
// long the chain takes to cover them. `phaseStart` is reset at a level load and
// whenever the camera jumps, which is what a teleport looks like from here.
static std::vector<int32> s_visibleTiles;
static float s_phaseStart;
static uint8 s_phaseCover, s_phaseCoarse, s_phaseFine;
static float s_phaseCoverMs, s_phaseCoarseMs, s_phaseFineMs;
static CVector s_phaseCam;

static uint32 s_budgetFrame;
static float s_budgetSpent;
static int s_snapshots;
static int s_uploads;
static int s_requests;
static int s_idleFrames;
static int s_texturesThisFrame;
static int s_atlasEvictions;
// How many batches of each alpha class the chain has built: proof that foliage is
// reaching the device as cut-out and not as an opaque card.
static int s_classBatches[ALPHA_CLASSES];
static float s_drainMs, s_resolveMs;
static float s_worstDrain, s_worstResolve, s_worstUpload;
static bool s_seedPending;
static uint32 s_seedStart;
static int s_seedBuilt;
static int s_seedInstances;
static int s_seedBlocks[LEVELS];
static int s_builtBlocks[LEVELS];
static int s_builtTris[LEVELS];
static int s_builtDraws[LEVELS];
static int s_atlasTiles;
static size_t s_atlasBytes;
// Vertex and index memory of everything the chain has built, and the cap it is
// held under (geometry, not pixels: this is what grows with every tile the
// camera has ever seen).
static size_t s_geomBytes;
int GeomMB = 96;
static int s_atlasSkips;
static int s_noStandIn[LEVELS];

static int s_interiorInstances;
static int s_bigInstances;
static int s_bigReported;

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
 * Cache. One file per model per level, hashed on the source geometry, its
 * materials, the level's detail and the generator version, so a model or a
 * setting change regenerates and nothing stale is ever read.
 */

static std::string CacheDir(void) {
  std::string root = CFileMgr::GetRootDirName();
  if (!root.empty() && root.back() != '\\' && root.back() != '/')
    root += '\\';
  return root + "cache\\lod";
}

static bool EnsureCacheDir(void) {
  static bool done;
  if (done)
    return true;
  std::string dir = CacheDir();
  std::string parent = dir.substr(0, dir.find_last_of("\\/"));
#ifdef _WIN32
  _mkdir(parent.c_str());
  bool ok = _mkdir(dir.c_str()) == 0 || errno == EEXIST;
#else
  mkdir(parent.c_str(), 0755);
  bool ok = mkdir(dir.c_str(), 0755) == 0 || errno == EEXIST;
#endif
  done = ok;
  return ok;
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

// Walks every atomic's geometry once. The hash covers the bounds, the counts, a
// checksum of the vertices and triangles, and the materials, because a material
// now decides the alpha class and the colour of the surface; the level's detail
// is added by the caller, so each level has its own entry.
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
    uint32 flags = RpGeometryGetFlags(geo);
    h = HashBytes(&flags, 4, h);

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

    int numMats = geo->matList.materials ? geo->matList.numMaterials : 0;
    for (int m = 0; m < numMats; m++) {
      RpMaterial *mat = RpGeometryGetMaterial(geo, m);
      if (mat == nil)
        continue;
      h = HashBytes(&mat->color, 4, h);
      RwTexture *tex = RpMaterialGetTexture(mat);
      if (tex != nil)
        h = HashBytes(tex->name, 32, h);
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
 * Textures. The only place RenderWare is asked for pixels, on the main thread,
 * once per texture.
 */

static RwTexture *FindTexture(CSimpleModelInfo *mi, const char *name) {
  if (name[0] == '\0')
    return nil;
  int slot = mi->GetTxdSlot();
  // Resolving a name walks the dictionary, which is a linear list; a tile
  // rebuild asks for the same few hundred names every time, so they are kept.
  char key[64];
  snprintf(key, sizeof(key), "%d|%s", slot, name);
  std::unordered_map<std::string, RwTexture *>::iterator cached =
      s_foundTexture.find(key);
  if (cached != s_foundTexture.end())
    return cached->second;

  RwTexture *tex = nil;
  if (slot >= 0 && slot < CTxdStore::GetNumSlots()) {
    TxdDef *def = CTxdStore::GetSlot(slot);
    if (def && def->texDict)
      tex = def->texDict->find(name);
  }
  // The generic dictionary is searched through the texture find callback.
  if (tex == nil)
    tex = rw::Texture::findCB(name);
  s_foundTexture[key] = tex;
  return tex;
}

// Copies one texture out of the device, with the average colour the untextured
// levels use and whether it carries transparency at all. Only a format this
// build can read is copied; anything else still reports its alpha from the
// raster format and falls back to a white average.
//
// `wantPixels` decides whether the texels themselves are kept. A chart atlas
// samples them, and nothing else does: the untextured levels want the average
// and the alpha only, and keeping six thousand 64x64 copies of texels that no
// atlas will ever read is the difference between 104 MB and a few megabytes.
static std::shared_ptr<const TextureData> MakeTextureData(RwTexture *tex,
                                                          bool wantPixels) {
  std::shared_ptr<TextureData> data = std::make_shared<TextureData>();
  data->w = 0;
  data->h = 0;
  data->hasAlpha = false;
  data->average = CVector(1.0f, 1.0f, 1.0f);

  RwRaster *ras = tex->raster;
  if (ras == nil)
    return data;

  data->hasAlpha = RwRaster::formatHasAlpha(ras->format & 0xFF00);

  // The lock is the expensive part of this function: it is a device read of a
  // texture that may still be in the middle of being drawn, so it can wait for
  // the GPU. The per-texel work below is a few thousand additions.
  float lockStart = NowMs();
  RwImage *img = ras->toImage();
  float lockMs = NowMs() - lockStart;
  if (img == nil) {
    // A format librw cannot read (565, 4444, LUM8): the surface keeps a mid grey
    // from the material instead of a white that turns a whole building into a
    // slab of paper, and it is never treated as transparent.
    data->hasAlpha = false;
    data->average = CVector(0.5f, 0.5f, 0.5f);
    s_unreadableTextures++;
    if (s_unreadableNamed < 5) {
      s_unreadableNamed++;
      LOGD(LOGCAT_LOD, "lod: texture %s (format %x) could not be read, mid grey "
            "instead\n", tex->name, tex->raster->format);
    }
    return data;
  }
  if (img->bpp != 4)
    img->convertTo32();
  if (img->pixels == nil || img->bpp != 4 || img->width <= 0 || img->height <= 0) {
    img->destroy();
    return data;
  }

  int w = img->width;
  int h = img->height;

  // The copy is already reduced to what a chart can use: nothing samples these
  // pixels at full size (a chart is at most 64 texels across), and a city of
  // 256x256 copies is a gigabyte that would sit in the budget for the whole
  // session. One box-filtered pass, straight from the image, so a 2048x2048
  // texture costs what its area costs and not five passes over it.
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
    data->w = tw;
    data->h = th;
    data->rgba.assign((size_t)tw * th * 4, 0);
  }

  int blockX = (w + tw - 1) / tw;
  int blockY = (h + th - 1) / th;
  // A footprint is sampled at most 8x8 times: the average of a 32x32 block and
  // of a regular 8x8 sample of it are the same colour to the eye.
  int stepX = blockX > 8 ? blockX / 8 : 1;
  int stepY = blockY > 8 ? blockY / 8 : 1;

  // Does the texture have transparent texels at all? Read from the texels, not
  // from the raster's format: the format flag only names a pixel layout, and a
  // Vice City foliage card is exactly the case it gets wrong (a 565 or a
  // paletted raster that carries a mask the flag does not mention). A card
  // classified opaque is drawn solid, which is the "leaf cards are rectangles"
  // defect.
  {
    bool any = false;
    for (int y = 0; y < h && !any; y++) {
      const uint8 *row = img->pixels + (size_t)y * img->stride;
      for (int x = 0; x < w; x++)
        if (row[x * 4 + 3] != 255) {
          any = true;
          break;
        }
    }
    data->hasAlpha = data->hasAlpha || any;
  }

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
      // Colour weighted by alpha and the alpha of the block taken as its
      // maximum: a chart texel that covers leaves and holes has to stay a leaf,
      // not fade to the average of leaf and nothing, or every card it is
      // sampled from turns into a rectangle with soft edges.
      uint32 sr = 0, sg = 0, sb = 0, sa = 0, sn = 0, maxA = 0;
      for (int sy = y0; sy < y1; sy += stepY) {
        // Every row of the block is looked at for the mask; only a bounded
        // number of columns is sampled for the colour.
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
        uint8 *dst = &data->rgba[((size_t)y * tw + x) * 4];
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
  if (n > 0)
    data->average = CVector((float)r / (255.0f * n), (float)g / (255.0f * n),
                            (float)b / (255.0f * n));

  img->destroy();

  // A copy that took real time is worth a line: it is either a device lock
  // waiting on the GPU (the number before the slash) or the filtering, and the
  // two have different fixes.
  float totalMs = NowMs() - lockStart;
  if (totalMs > 4.0f)
    LOGD(LOGCAT_LOD, "lod: copying texture %s (%dx%d, %d texels kept) took %.1f ms "
          "(lock %.1f, filter %.1f)\n",
          tex->name, w, h, wantPixels ? tw * th : 0, totalMs, lockMs,
          totalMs - lockMs);
  return data;
}

// The texture's copy, made on first use. A freed and re-created texture that
// lands on the same address is caught by the name. An entry that was made
// without pixels is upgraded in place when an atlas asks for them.
static std::shared_ptr<const TextureData> TextureOf(RwTexture *tex,
                                                    bool wantPixels) {
  if (tex == nil)
    return nil;
  std::unordered_map<RwTexture *, TextureSlot>::iterator found =
      s_textureByPtr.find(tex);
  if (found != s_textureByPtr.end() &&
      strncmp(found->second.name, tex->name, 32) == 0) {
    const std::shared_ptr<const TextureData> &data = found->second.data;
    if (data->w > 0 || !wantPixels)
      return data;
    // An average-only copy, and now the texels are needed: fall through and
    // replace it.
    s_textureBytes -= (size_t)data->w * data->h * 4;
  }

  std::shared_ptr<const TextureData> data = MakeTextureData(tex, wantPixels);
  TextureSlot slot;
  memset(&slot, 0, sizeof(slot));
  memcpy(slot.name, tex->name, 32);
  slot.data = data;
  s_textureByPtr[tex] = slot;
  s_textureBytes += (size_t)data->w * data->h * 4;
  return data;
}

// Drops the texels of every texture that nothing is holding any more, so the
// pixel cache follows what is being built rather than everything ever seen. A
// proxy keeps its own reference while it is alive, so a texture in use is never
// touched. Bounded per call: releasing a few hundred entries is a fraction of a
// millisecond, releasing the whole map in one frame is tens, and this runs on
// the main thread.
static void TrimTextures(void) {
  if (s_textureBytes <= (size_t)TEXTURE_CACHE_MB * 1024 * 1024)
    return;
  int budget = 128;
  std::unordered_map<RwTexture *, TextureSlot>::iterator it =
      s_textureByPtr.begin();
  while (it != s_textureByPtr.end() && budget > 0) {
    const TextureData *data = it->second.data.get();
    if (data->w > 0 && it->second.data.use_count() == 1) {
      size_t bytes = (size_t)data->w * data->h * 4;
      std::shared_ptr<TextureData> bare = std::make_shared<TextureData>();
      bare->w = 0;
      bare->h = 0;
      bare->hasAlpha = data->hasAlpha;
      bare->average = data->average;
      it->second.data = bare;
      s_textureBytes -= bytes;
      budget--;
      if (s_textureBytes <= (size_t)TEXTURE_CACHE_MB * 1024 * 1024)
        break;
    }
    ++it;
  }
}

/*
 * Clustering: a triangle whose three vertices fall into the same cell
 * disappears, everything else keeps the cell's average position, its averaged
 * and normalised normal, its average prelight colour and its material. It runs
 * on a worker: the input is a MeshData, the output is a MeshData.
 */

struct Cluster {
  CVector posSum;
  CVector nrmSum;
  uint32 r, g, b, a;
  float u, v; // the atlas UV of this vertex
  uint32 count;
};

static inline uint64 ClusterKey(int32 x, int32 y, int32 z, uint32 mat) {
  uint64 key = (uint64)(x & 0x3FF);
  key |= (uint64)(y & 0x3FF) << 10;
  key |= (uint64)(z & 0x3FF) << 20;
  key |= (uint64)(mat & 0x3FFF) << 30;
  return key;
}

static inline uint8 ClampByte(float v) {
  int i = (int)(v + 0.5f);
  return (uint8)(i < 0 ? 0 : (i > 255 ? 255 : i));
}

// The shrink factor a stand-in is built with. Clamped here as well as in the
// settings, because the value reaches the geometry: a zero or negative one
// would collapse every stand-in to a point.
static inline float InsetShrink(void) {
  return Inset > 0.0f && Inset <= 1.0f ? Inset : 1.0f;
}

// One model's stand-in at one level, clustered on its own: the cached article.
static void ClusterModel(const MeshData &src, float detail, MeshData &out) {
  out.bmin = src.bmin;
  out.bmax = src.bmax;
  out.avgPrelit = src.avgPrelit;
  out.matClass = src.matClass;
  out.matLit = src.matLit;
  out.matColour = src.matColour;
  out.matAvg = src.matAvg;
  out.matHasAlpha = src.matHasAlpha;
  out.matTexName = src.matTexName;
  out.matTex = src.matTex;
  if (src.pos.empty() || src.tri.empty())
    return;

  CVector size = src.bmax - src.bmin;
  float diagonal = size.Magnitude();
  if (diagonal < 0.01f)
    return;

  if (detail < 0.05f)
    detail = 0.05f;
  if (detail > 3.0f)
    detail = 3.0f;
  float cellSize = diagonal / (32.0f * detail);
  if (cellSize < 0.01f)
    return;
  float invCell = 1.0f / cellSize;

  int nv = src.numVertices();
  bool hasNrm = src.nrm.size() == (size_t)nv;
  bool hasCol = src.col.size() == (size_t)nv * 4;
  bool hasUv = src.uv.size() == (size_t)nv * 2;

  std::unordered_map<uint64, uint32> lookup;
  lookup.reserve((size_t)nv);
  std::vector<Cluster> clusters;
  clusters.reserve((size_t)nv / 2 + 16);
  std::vector<MeshTri> triangles;
  triangles.reserve(src.tri.size());
  std::vector<uint32> uvSource;

  for (size_t t = 0; t < src.tri.size(); t++) {
    const MeshTri &tri = src.tri[t];
    uint32 mat = tri.mat;
    uint32 ids[3];
    bool valid = true;
    for (int c = 0; c < 3; c++) {
      uint16 vi = tri.v[c];
      if (vi >= nv) {
        valid = false;
        break;
      }
      const CVector &p = src.pos[vi];
      int32 cx = (int32)floorf((p.x - src.bmin.x) * invCell);
      int32 cy = (int32)floorf((p.y - src.bmin.y) * invCell);
      int32 cz = (int32)floorf((p.z - src.bmin.z) * invCell);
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

      uint64 key = ClusterKey(cx, cy, cz, mat);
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
        clusters.push_back(cluster);
        uvSource.push_back(0xFFFFFFFFu);
        lookup.insert(std::make_pair(key, id));
      } else
        id = found->second;
      ids[c] = id;

      Cluster &cluster = clusters[id];
      cluster.count++;
      cluster.posSum += p;
      if (hasNrm)
        cluster.nrmSum += src.nrm[vi];
      cluster.r += hasCol ? src.col[vi * 4 + 0] : 255;
      cluster.g += hasCol ? src.col[vi * 4 + 1] : 255;
      cluster.b += hasCol ? src.col[vi * 4 + 2] : 255;
      cluster.a += hasCol ? src.col[vi * 4 + 3] : 255;
      // The cell keeps the UV of the first source vertex that landed in it: the
      // atlas bakes with the source UVs, so a cell's texel is its own texture's
      // and not a neighbour's.
      if (uvSource[id] == 0xFFFFFFFFu)
        uvSource[id] = vi;
    }
    if (!valid)
      continue;
    if (ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2])
      continue;
    MeshTri out;
    out.v[0] = (uint16)ids[0];
    out.v[1] = (uint16)ids[1];
    out.v[2] = (uint16)ids[2];
    out.mat = (uint16)mat;
    triangles.push_back(out);
  }

  if (clusters.empty() || triangles.empty() || clusters.size() > 0xFFFF ||
      src.numMaterials() > 0xFFFF)
    return;

  out.pos.resize(clusters.size());
  if (hasNrm)
    out.nrm.resize(clusters.size());
  out.col.resize(clusters.size() * 4);
  if (hasUv)
    out.uv.resize(clusters.size() * 2);

  for (size_t v = 0; v < clusters.size(); v++) {
    const Cluster &cluster = clusters[v];
    float inv = cluster.count > 0 ? 1.0f / (float)cluster.count : 0.0f;
    out.pos[v] = cluster.posSum * inv;
    if (hasNrm) {
      CVector n = cluster.nrmSum * inv;
      float len = n.Magnitude();
      // No source normal is no normal: zero, never straight up. A zero normal
      // cannot catch a light, which is what the old fallback did to every roof
      // in the city. The tile draw never lights by the normal anyway, but the
      // data has to be honest.
      out.nrm[v] = len > 1e-4f ? n * (1.0f / len) : CVector(0.0f, 0.0f, 0.0f);
    }
    out.col[v * 4 + 0] = (uint8)(cluster.r / cluster.count);
    out.col[v * 4 + 1] = (uint8)(cluster.g / cluster.count);
    out.col[v * 4 + 2] = (uint8)(cluster.b / cluster.count);
    out.col[v * 4 + 3] = (uint8)(cluster.a / cluster.count);
    if (hasUv) {
      uint32 s = uvSource[v];
      if (s < (uint32)nv) {
        out.uv[v * 2 + 0] = src.uv[s * 2 + 0];
        out.uv[v * 2 + 1] = src.uv[s * 2 + 1];
      } else {
        out.uv[v * 2 + 0] = 0.0f;
        out.uv[v * 2 + 1] = 0.0f;
      }
    }
  }
  out.tri.swap(triangles);
}

/*
 * Reading a model out of RenderWare, on the main thread. This is the only place
 * the chain reads an Rp* object, and it copies everything it needs: no worker
 * ever holds a pointer into the streamed world, so a model can be streamed out
 * again the moment the copy is made.
 */

static void ClassifyMaterial(CSimpleModelInfo *mi, RpMaterial *mat,
                            bool vertexAlpha, bool sourceLit, uint8 *cls,
                            uint8 *lit) {
  RwTexture *tex = RpMaterialGetTexture(mat);
  bool texAlpha = false;
  if (tex != nil) {
    // The alpha of the texture's texels, always: the raster's format flag is a
    // pixel layout, not a promise that everything is opaque, and the foliage
    // that has to be cut out is exactly the case it under-reports.
    std::shared_ptr<const TextureData> data = TextureOf(tex, false);
    texAlpha = data && data->hasAlpha;
  }

  // A material colour below full, or a vertex alpha below full, is a surface
  // that has to be mixed with what is behind it; a texture with holes in it is
  // cut out by the alpha test instead. That is the split the world pass makes,
  // and it is why a palm stops being a white bar.
  if (mat->color.alpha != 255 || vertexAlpha) {
    *cls = mi->m_additive ? ALPHA_ADD : ALPHA_BLEND;
  } else if (texAlpha) {
    *cls = ALPHA_CUTOUT;
  } else {
    *cls = ALPHA_OPAQUE;
  }
  *lit = sourceLit;
}

// Is this texture's copy good enough for a caller that needs `wantPixels`?
static bool TextureCached(RwTexture *tex, bool wantPixels) {
  if (tex == nil)
    return true;
  std::unordered_map<RwTexture *, TextureSlot>::iterator found =
      s_textureByPtr.find(tex);
  if (found == s_textureByPtr.end() ||
      strncmp(found->second.name, tex->name, 32) != 0)
    return false;
  return !wantPixels || found->second.data->w > 0;
}

// The first texture of this model the chain has not copied far enough yet.
static RwTexture *FirstFreshTexture(CSimpleModelInfo *mi, bool wantPixels) {
  int atomics = AtomicsOf(mi);
  for (int i = 0; i < atomics; i++) {
    RpAtomic *atomic = mi->m_atomics[i];
    if (atomic == nil)
      continue;
    RpGeometry *geo = RpAtomicGetGeometry(atomic);
    if (geo == nil)
      continue;
    int numMats = geo->matList.materials ? geo->matList.numMaterials : 0;
    for (int m = 0; m < numMats; m++) {
      RpMaterial *mat = RpGeometryGetMaterial(geo, m);
      RwTexture *tex = mat ? RpMaterialGetTexture(mat) : nil;
      if (tex != nil && !TextureCached(tex, wantPixels))
        return tex;
    }
  }
  return nil;
}

static bool SnapshotModel(CSimpleModelInfo *mi, MeshData &out) {
  int atomics = AtomicsOf(mi);
  out = MeshData();
  out.bmin = CVector(1e30f, 1e30f, 1e30f);
  out.bmax = CVector(-1e30f, -1e30f, -1e30f);
  out.avgPrelit = CVector(1.0f, 1.0f, 1.0f);

  float sr = 0.0f, sg = 0.0f, sb = 0.0f;
  uint32 coloured = 0;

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
    RwTexCoords *uv0 =
        RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);
    RpTriangle *tris = RpGeometryGetTriangles(geo);
    if (tris == nil)
      continue;

    bool anyVertexAlpha = false;
    if (colours)
      for (int v = 0; v < nv && !anyVertexAlpha; v++)
        if (colours[v].alpha != 255)
          anyVertexAlpha = true;

    // The lighting of a surface belongs to the atomic it came from. A model that
    // mixes a lit and an unlit atomic gets a batch per kind, instead of every
    // surface inheriting the first atomic's flag. The tile is drawn with the
    // building path, which lights by the ambient alone and never by the normal,
    // so a source without normals shades exactly as the source does; inventing
    // one is what used to light every roof in the city.
    bool sourceLit = (flags & rpGEOMETRYLIGHT) != 0;

    uint32 base = (uint32)out.pos.size();
    if (base + (uint32)nv > 0xFFFF) {
      LOGD(LOGCAT_LOD, "lod: %s: more than 64K vertices, the rest is dropped\n",
            mi->GetModelName());
      break;
    }

    for (int v = 0; v < nv; v++) {
      const RwV3d &p = verts[v];
      out.pos.push_back(CVector(p.x, p.y, p.z));
      if (p.x < out.bmin.x)
        out.bmin.x = p.x;
      if (p.y < out.bmin.y)
        out.bmin.y = p.y;
      if (p.z < out.bmin.z)
        out.bmin.z = p.z;
      if (p.x > out.bmax.x)
        out.bmax.x = p.x;
      if (p.y > out.bmax.y)
        out.bmax.y = p.y;
      if (p.z > out.bmax.z)
        out.bmax.z = p.z;
      if (normals)
        out.nrm.push_back(CVector(normals[v].x, normals[v].y, normals[v].z));
      if (colours) {
        out.col.push_back(colours[v].red);
        out.col.push_back(colours[v].green);
        out.col.push_back(colours[v].blue);
        out.col.push_back(colours[v].alpha);
        sr += colours[v].red;
        sg += colours[v].green;
        sb += colours[v].blue;
        coloured++;
      } else {
        out.col.push_back(255);
        out.col.push_back(255);
        out.col.push_back(255);
        out.col.push_back(255);
      }
      if (uv0) {
        out.uv.push_back(uv0[v].u);
        out.uv.push_back(uv0[v].v);
      }
    }

    int numMats = geo->matList.materials ? geo->matList.numMaterials : 0;
    int matBase = out.numMaterials();
    for (int m = 0; m < numMats; m++) {
      RpMaterial *mat = RpGeometryGetMaterial(geo, m);
      uint8 cls = ALPHA_OPAQUE, lit = sourceLit ? LIT_ON : LIT_OFF;
      RwTexture *tex = nil;
      RwRGBA colour = {255, 255, 255, 255};
      if (mat != nil) {
        colour = mat->color;
        tex = RpMaterialGetTexture(mat);
        ClassifyMaterial(mi, mat, anyVertexAlpha, sourceLit, &cls, &lit);
      }
      out.matClass.push_back(cls);
      out.matLit.push_back(lit);
      out.matColour.push_back(colour.red);
      out.matColour.push_back(colour.green);
      out.matColour.push_back(colour.blue);
      out.matColour.push_back(colour.alpha);
      out.matTexName.push_back(tex ? std::string(tex->name) : std::string());
      // The texture's own average colour and transparency, taken here while the
      // dictionary is loaded and cached with the mesh: a level without an atlas
      // needs these and nothing else, and must not keep a whole TXD resident to
      // get them.
      {
        std::shared_ptr<const TextureData> data =
            tex ? TextureOf(tex, false) : std::shared_ptr<const TextureData>();
        CVector avg = data ? data->average : CVector(1.0f, 1.0f, 1.0f);
        out.matAvg.push_back(ClampByte(avg.x * 255.0f));
        out.matAvg.push_back(ClampByte(avg.y * 255.0f));
        out.matAvg.push_back(ClampByte(avg.z * 255.0f));
        out.matHasAlpha.push_back(data && data->hasAlpha ? 1 : 0);
      }
      // Filled in by ResolveMaterialTextures, which knows whether this level
      // wants the texels or only the average colour.
      out.matTex.push_back(std::shared_ptr<const TextureData>());
    }

    for (int t = 0; t < nt; t++) {
      uint32 mat = tris[t].matId;
      if (numMats > 0 && mat >= (uint32)numMats)
        mat = 0;
      if (tris[t].v[0] >= nv || tris[t].v[1] >= nv || tris[t].v[2] >= nv)
        continue;
      MeshTri tri;
      tri.v[0] = (uint16)(base + tris[t].v[0]);
      tri.v[1] = (uint16)(base + tris[t].v[1]);
      tri.v[2] = (uint16)(base + tris[t].v[2]);
      tri.mat = (uint16)(matBase + mat);
      out.tri.push_back(tri);
    }
  }

  if (coloured > 0)
    out.avgPrelit = CVector(sr / (255.0f * coloured), sg / (255.0f * coloured),
                            sb / (255.0f * coloured));
  return !out.pos.empty() && !out.tri.empty();
}

// Resolves the texture names of a model's materials into copies, on the main
// thread. Called once after a snapshot and after a cache read. `wantPixels`
// says whether the texels are needed (a textured level bakes from them) or the
// average colour is enough.
//
// A copy locks a device raster, which can wait for the GPU; one per frame is the
// budget, shared with the snapshot path. Returns false when it ran out, and the
// caller leaves the model for another frame rather than spending a frame on a
// handful of texture locks.
// The material's average colour: from the cached bytes, so a level that does not
// keep texture pixels needs no dictionary at all. Only the levels with an atlas
// ask for pixels.
static inline CVector MaterialAverage(const MeshData &mesh, uint32 mat) {
  if (mat * 3 + 2 >= mesh.matAvg.size())
    return CVector(1.0f, 1.0f, 1.0f);
  return CVector(mesh.matAvg[mat * 3 + 0] / 255.0f,
                 mesh.matAvg[mat * 3 + 1] / 255.0f,
                 mesh.matAvg[mat * 3 + 2] / 255.0f);
}

static bool ResolveMaterialTextures(CSimpleModelInfo *mi, MeshData &mesh,
                                    bool wantPixels) {
  mesh.matTex.assign(mesh.numMaterials(), std::shared_ptr<const TextureData>());
  if (!wantPixels) {
    // The level carries the average colour in the vertex colour and the mesh
    // already has it (it is part of the cache file). Resolving a texture here
    // would pull the whole dictionary in for a number that was computed and
    // stored the first time the model was read - which is how a whole map of
    // distant tiles ends up holding every TXD resident.
    return true;
  }
  for (int m = 0; m < mesh.numMaterials(); m++) {
    if (mesh.matTexName[m].empty())
      continue;
    RwTexture *tex = FindTexture(mi, mesh.matTexName[m].c_str());
    if (tex == nil)
      continue;
    if (!TextureCached(tex, wantPixels)) {
      if (s_texturesThisFrame > 0)
        return false;
      TextureOf(tex, wantPixels);
      s_texturesThisFrame++;
    }
    mesh.matTex[m] = TextureOf(tex, wantPixels);
  }
  return true;
}

/*
 * Cache files: the clustered MeshData, little endian. One file per model per
 * level; a worker writes it, the main thread reads it, and neither touches the
 * other's copy.
 */
#define LOD_CACHE_MAGIC 0x4C4F4432u // "LOD2"

static bool WriteCache(const char *model, int level, uint32 hash,
                       const MeshData &mesh) {
  if (!EnsureCacheDir())
    return false;
  std::string path = CachePath(model, level, hash);

  FILE *file = fopen(path.c_str(), "wb");
  if (file == nil)
    return false;

  uint32 magic = LOD_CACHE_MAGIC;
  uint32 version = LOD_GENERATOR_VERSION;
  uint32 nv = (uint32)mesh.numVertices();
  uint32 nt = (uint32)mesh.numTriangles();
  uint32 nm = (uint32)mesh.numMaterials();
  uint32 flags = (mesh.nrm.empty() ? 0u : 1u) | (mesh.uv.empty() ? 0u : 2u);

  bool ok = true;
  ok = ok && fwrite(&magic, 4, 1, file) == 1;
  ok = ok && fwrite(&version, 4, 1, file) == 1;
  ok = ok && fwrite(&hash, 4, 1, file) == 1;
  ok = ok && fwrite(&level, 4, 1, file) == 1;
  ok = ok && fwrite(&flags, 4, 1, file) == 1;
  ok = ok && fwrite(&nv, 4, 1, file) == 1;
  ok = ok && fwrite(&nt, 4, 1, file) == 1;
  ok = ok && fwrite(&nm, 4, 1, file) == 1;
  ok = ok && fwrite(&mesh.bmin, 4, 3, file) == 3;
  ok = ok && fwrite(&mesh.bmax, 4, 3, file) == 3;
  ok = ok && fwrite(&mesh.avgPrelit, 4, 3, file) == 3;

  for (uint32 m = 0; ok && m < nm; m++) {
    uint8 cls = mesh.matClass[m];
    uint8 lit = mesh.matLit[m];
    uint8 len = (uint8)Min((int)mesh.matTexName[m].size(), 31);
    ok = ok && fwrite(&cls, 1, 1, file) == 1;
    ok = ok && fwrite(&lit, 1, 1, file) == 1;
    ok = ok && fwrite(&len, 1, 1, file) == 1;
    ok = ok && fwrite(&mesh.matColour[m * 4], 1, 4, file) == 4;
    ok = ok && fwrite(&mesh.matAvg[m * 3], 1, 3, file) == 3;
    ok = ok && fwrite(&mesh.matHasAlpha[m], 1, 1, file) == 1;
    ok = ok &&
         (len == 0 ||
          fwrite(mesh.matTexName[m].c_str(), 1, len, file) == len);
  }

  // One record per vertex, written in one go: a fread per vertex is a hundred
  // thousand locked calls for a big terrain model, which is a hundred
  // milliseconds of main-thread time for nothing.
  size_t recordSize = 12 + (mesh.nrm.empty() ? 0 : 12) + 4 +
                      (mesh.uv.empty() ? 0 : 8);
  std::vector<uint8> vertices(recordSize * nv);
  {
    uint8 *p = vertices.data();
    for (uint32 v = 0; v < nv; v++) {
      memcpy(p, &mesh.pos[v].x, 4);
      p += 4;
      memcpy(p, &mesh.pos[v].y, 4);
      p += 4;
      memcpy(p, &mesh.pos[v].z, 4);
      p += 4;
      if (!mesh.nrm.empty()) {
        memcpy(p, &mesh.nrm[v].x, 4);
        p += 4;
        memcpy(p, &mesh.nrm[v].y, 4);
        p += 4;
        memcpy(p, &mesh.nrm[v].z, 4);
        p += 4;
      }
      memcpy(p, &mesh.col[v * 4], 4);
      p += 4;
      if (!mesh.uv.empty()) {
        memcpy(p, &mesh.uv[v * 2], 8);
        p += 8;
      }
    }
  }
  ok = ok && fwrite(vertices.data(), 1, vertices.size(), file) ==
                 vertices.size();

  std::vector<uint16> indices((size_t)nt * 4);
  for (uint32 t = 0; t < nt; t++) {
    indices[t * 4 + 0] = mesh.tri[t].v[0];
    indices[t * 4 + 1] = mesh.tri[t].v[1];
    indices[t * 4 + 2] = mesh.tri[t].v[2];
    indices[t * 4 + 3] = mesh.tri[t].mat;
  }
  ok = ok && fwrite(indices.data(), 2, indices.size(), file) == indices.size();

  fclose(file);
  if (!ok) {
    remove(path.c_str());
    return false;
  }
  return true;
}

static bool ReadCache(const char *model, int level, uint32 hash, MeshData &mesh) {
  std::string path = CachePath(model, level, hash);
  FILE *file = fopen(path.c_str(), "rb");
  if (file == nil)
    return false;

  uint32 magic = 0, version = 0, fileHash = 0, fileLevel = 0, flags = 0;
  uint32 nv = 0, nt = 0, nm = 0;
  mesh = MeshData();
  bool ok = true;
  ok = ok && fread(&magic, 4, 1, file) == 1;
  ok = ok && fread(&version, 4, 1, file) == 1;
  ok = ok && fread(&fileHash, 4, 1, file) == 1;
  ok = ok && fread(&fileLevel, 4, 1, file) == 1;
  ok = ok && fread(&flags, 4, 1, file) == 1;
  ok = ok && fread(&nv, 4, 1, file) == 1;
  ok = ok && fread(&nt, 4, 1, file) == 1;
  ok = ok && fread(&nm, 4, 1, file) == 1;
  if (ok)
    ok = fread(&mesh.bmin, 4, 3, file) == 3 &&
         fread(&mesh.bmax, 4, 3, file) == 3 &&
         fread(&mesh.avgPrelit, 4, 3, file) == 3;

  if (!ok || magic != LOD_CACHE_MAGIC || version != LOD_GENERATOR_VERSION ||
      fileHash != hash || (int)fileLevel != level || nv == 0 || nv > 300000 ||
      nt == 0 || nt > 400000 || nm > 256) {
    fclose(file);
    if (magic == LOD_CACHE_MAGIC)
      LOGD(LOGCAT_LOD, "lod: %s L%d: ignoring a stale or broken cache file\n", model,
            level + 1);
    return false;
  }

  mesh.matClass.resize(nm);
  mesh.matLit.resize(nm);
  mesh.matColour.resize((size_t)nm * 4);
  mesh.matAvg.resize((size_t)nm * 3);
  mesh.matHasAlpha.resize(nm);
  mesh.matTexName.resize(nm);
  for (uint32 m = 0; ok && m < nm; m++) {
    uint8 cls = 0, lit = 0, len = 0;
    ok = ok && fread(&cls, 1, 1, file) == 1;
    ok = ok && fread(&lit, 1, 1, file) == 1;
    ok = ok && fread(&len, 1, 1, file) == 1;
    ok = ok && fread(&mesh.matColour[m * 4], 1, 4, file) == 4;
    ok = ok && fread(&mesh.matAvg[m * 3], 1, 3, file) == 3;
    ok = ok && fread(&mesh.matHasAlpha[m], 1, 1, file) == 1;
    if (!ok)
      break;
    if (len > 31)
      len = 31;
    char name[32];
    memset(name, 0, sizeof(name));
    ok = len == 0 || fread(name, 1, len, file) == len;
    if (!ok)
      break;
    mesh.matClass[m] = cls < ALPHA_CLASSES ? cls : ALPHA_OPAQUE;
    mesh.matLit[m] = lit != 0 ? LIT_ON : LIT_OFF;
    mesh.matTexName[m] = name;
  }

  if (ok) {
    mesh.pos.resize(nv);
    if (flags & 1)
      mesh.nrm.resize(nv);
    mesh.col.resize((size_t)nv * 4);
    if (flags & 2)
      mesh.uv.resize((size_t)nv * 2);
    // The whole vertex block in one read; see WriteCache.
    size_t recordSize = 12 + ((flags & 1) ? 12 : 0) + 4 + ((flags & 2) ? 8 : 0);
    std::vector<uint8> vertices(recordSize * nv);
    ok = fread(vertices.data(), 1, vertices.size(), file) == vertices.size();
    if (ok) {
      const uint8 *p = vertices.data();
      for (uint32 v = 0; v < nv; v++) {
        memcpy(&mesh.pos[v].x, p, 4);
        memcpy(&mesh.pos[v].y, p + 4, 4);
        memcpy(&mesh.pos[v].z, p + 8, 4);
        p += 12;
        if (flags & 1) {
          memcpy(&mesh.nrm[v].x, p, 4);
          memcpy(&mesh.nrm[v].y, p + 4, 4);
          memcpy(&mesh.nrm[v].z, p + 8, 4);
          p += 12;
        }
        memcpy(&mesh.col[v * 4], p, 4);
        p += 4;
        if (flags & 2) {
          memcpy(&mesh.uv[v * 2], p, 8);
          p += 8;
        }
      }
    }
  }

  if (ok) {
    mesh.tri.resize(nt);
    std::vector<uint16> indices((size_t)nt * 4);
    ok = fread(indices.data(), 2, indices.size(), file) == indices.size();
    for (uint32 t = 0; ok && t < nt; t++) {
      uint16 v0 = indices[t * 4 + 0], v1 = indices[t * 4 + 1];
      uint16 v2 = indices[t * 4 + 2], mat = indices[t * 4 + 3];
      if (v0 >= nv || v1 >= nv || v2 >= nv || mat >= nm) {
        ok = false;
        break;
      }
      mesh.tri[t].v[0] = v0;
      mesh.tri[t].v[1] = v1;
      mesh.tri[t].v[2] = v2;
      mesh.tri[t].mat = mat;
    }
  }

  // A file that has extra bytes is not one of ours.
  if (ok && fgetc(file) != EOF)
    ok = false;
  fclose(file);

  if (!ok) {
    LOGD(LOGCAT_LOD, "lod: %s L%d: cache file was truncated, generating again\n", model,
          level + 1);
    mesh = MeshData();
    return false;
  }
  return true;
}

/*
 * Workers. They are handed plain MeshData and return plain buffers, so nothing
 * here touches RenderWare, CStreaming, the pools or the engine's allocator.
 */

static std::mutex s_workerMutex;
static std::condition_variable s_workerCv;
static std::vector<std::function<void()>> s_jobs;
static std::vector<std::thread> s_workers;
static bool s_workersStop;
static std::atomic<uint32> s_generation(1);

// What a worker sends back about one model's stand-in.
//
// Every member has an initialiser on purpose: this is read on the main thread
// from another thread's copy, and a flag that is only set on one of the two
// job paths is a flag that is undefined on the other. `cacheMiss` used to be
// such a flag, and in a debug build the stack garbage read as true, which threw
// away every clustered stand-in and left the whole chain unbuilt.
struct ProxyDone {
  int model = -1;
  int level = -1;
  std::shared_ptr<MeshData> mesh;
  uint32 hash = 0;
  std::string name;
  bool cacheMiss = false;
};

static std::mutex s_doneMutex;
static std::vector<ProxyDone> s_proxyDone;
static std::vector<TileResult *> s_tileDone;

static void WorkerLoop(void) {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock<std::mutex> lock(s_workerMutex);
      s_workerCv.wait(lock, [] { return s_workersStop || !s_jobs.empty(); });
      if (s_workersStop && s_jobs.empty())
        return;
      job = std::move(s_jobs.back());
      s_jobs.pop_back();
    }
    job();
  }
}

static int ThreadCount(void) {
  int want = Threads;
  if (want <= 0) {
    unsigned hw = std::thread::hardware_concurrency();
    // Two cores are left for the game and the driver: this is background work.
    want = hw > 3 ? (int)hw - 2 : 1;
    if (want > 4)
      want = 4;
  }
  if (want < 1)
    want = 1;
  if (want > 8)
    want = 8;
  return want;
}

static void StartWorkers(void) {
  if (!s_workers.empty())
    return;
  EnsureCacheDir();
  s_workersStop = false;
  int n = ThreadCount();
  for (int i = 0; i < n; i++)
    s_workers.push_back(std::thread(WorkerLoop));
  LOGD(LOGCAT_LOD, "lod: build threads %d, atlas %d MB, %d textured level(s)\n", n,
        (int)AtlasMB, (int)TextureLevels);
}

static void StopWorkers(void) {
  if (s_workers.empty())
    return;
  {
    std::lock_guard<std::mutex> lock(s_workerMutex);
    s_workersStop = true;
  }
  s_workerCv.notify_all();
  for (size_t i = 0; i < s_workers.size(); i++)
    s_workers[i].join();
  s_workers.clear();
  {
    std::lock_guard<std::mutex> lock(s_workerMutex);
    s_jobs.clear();
  }
}

static void Submit(std::function<void()> job) {
  StartWorkers();
  {
    std::lock_guard<std::mutex> lock(s_workerMutex);
    s_jobs.push_back(std::move(job));
  }
  s_workerCv.notify_one();
}

/*
 * The tile merge, on a worker. Everything it needs is in the job.
 */

// A tile's texture atlas: every material of the tile keeps its own texture, put
// in a chart of one shared image, and every vertex keeps its own UV, scaled and
// offset into that chart. One texture per tile, so one draw per alpha class,
// and the surfaces look like their sources - a wall its facade, a leaf card its
// leaves.
//
// The alternative, rasterising the tile top down into an albedo image, was
// tried and dropped: a vertical leaf card or a wall projects to a line, so the
// surface sampled the filler texel and came out as an opaque bar of one colour
// - the very defect the alpha classes exist to fix. A chart atlas costs no
// rasteriser, is exact about alpha, and is blurry in the way the far field is
// allowed to be: the chart is a fraction of the texture's own size.
struct AtlasPlan {
  int size;  // the atlas edge in texels
  int grid;  // charts per row
  int chart; // texels per chart
  std::vector<std::shared_ptr<const TextureData>> tex; // by chart index
  std::unordered_map<const TextureData *, int> index;
};

// One alpha class of a tile, in tile-local cell space.
struct PartBuild {
  std::unordered_map<uint64, uint32> lookup;
  std::vector<Cluster> clusters;
  std::vector<MeshTri> triangles;
};

// Assigns one chart per distinct texture the tile uses. The chart size follows
// the count: a tile with twenty textures gets big charts, one with three
// hundred gets small ones, and the image is always the same size.
static void PlanAtlas(AtlasPlan &plan, const std::vector<TileItem> &items,
                      int size) {
  plan.size = size;
  plan.grid = 0;
  plan.chart = 0;
  for (size_t i = 0; i < items.size(); i++) {
    const MeshData *mesh = items[i].mesh.get();
    if (mesh == nil)
      continue;
    for (size_t m = 0; m < mesh->matTex.size(); m++) {
      const TextureData *t = mesh->matTex[m].get();
      if (t == nil || t->w <= 0)
        continue;
      if (plan.index.find(t) != plan.index.end())
        continue;
      plan.index[t] = (int)plan.tex.size();
      plan.tex.push_back(mesh->matTex[m]);
    }
  }
  int count = (int)plan.tex.size();
  if (count == 0 || size < 64) {
    plan.tex.clear();
    return;
  }
  int grid = (int)ceilf(sqrtf((float)count));
  // A chart below eight texels is a smear; past that, the extra textures share
  // chart zero instead of eating the whole image.
  if (grid > size / 8)
    grid = size / 8;
  if (grid < 1)
    grid = 1;
  plan.grid = grid;
  plan.chart = size / grid;
  if ((int)plan.tex.size() > grid * grid)
    plan.tex.resize((size_t)grid * grid);
}

// The chart UV of one material: the centre of the chart's sampleable area plus
// a margin, so bilinear filtering at the edge of a chart never reaches into its
// neighbour.
static inline void ChartUv(const AtlasPlan &plan, const TextureData *t, float u,
                           float v, float *outU, float *outV) {
  int id = 0;
  std::unordered_map<const TextureData *, int>::const_iterator found =
      plan.index.find(t);
  if (found != plan.index.end())
    id = found->second;
  if (id >= plan.grid * plan.grid)
    id = 0;
  int cx = id % plan.grid;
  int cy = id / plan.grid;
  // UVs repeat: bring them into the chart once. A surface that tiled twenty
  // times at full detail shows one tile of its texture here, which at these
  // distances is a pixel or two.
  u = u - floorf(u);
  v = v - floorf(v);
  float inset = 0.5f;
  float span = (float)plan.chart - 1.0f;
  *outU = ((float)cx * plan.chart + inset + u * span) / (float)plan.size;
  *outV = ((float)cy * plan.chart + inset + v * span) / (float)plan.size;
}

static std::shared_ptr<AtlasImage> BuildAtlasImage(const AtlasPlan &plan) {
  if (plan.tex.empty() || plan.chart <= 0)
    return nil;
  std::shared_ptr<AtlasImage> img = std::make_shared<AtlasImage>();
  img->size = plan.size;
  // A chart that no vertex maps into, or one whose texture could not be read
  // off the device, stays a neutral building grey. White was the old fill, and
  // a stray sample of it is a white slab in the sky - the one defect that reads
  // as "there is nothing there" whatever else is on screen.
  img->rgba.assign((size_t)plan.size * plan.size * 4, 128);
  for (size_t i = 3; i < img->rgba.size(); i += 4)
    img->rgba[i] = 255;

  for (size_t id = 0; id < plan.tex.size(); id++) {
    const TextureData *t = plan.tex[id].get();
    if (t == nil || t->w <= 0 || t->h <= 0)
      continue;
    int cx = (int)id % plan.grid;
    int cy = (int)id / plan.grid;
    // A box filter over the source area of every chart texel: it only ever
    // shrinks a texture, and averaging is what keeps a downsampled leaf card
    // from turning into a checkerboard of its own pixels.
    int blockX = t->w >= plan.chart ? t->w / plan.chart : 1;
    int blockY = t->h >= plan.chart ? t->h / plan.chart : 1;
    for (int y = 0; y < plan.chart; y++)
      for (int x = 0; x < plan.chart; x++) {
        uint32 r = 0, g = 0, b = 0, a = 0, n = 0;
        int x0 = (int)((float)x * t->w / plan.chart);
        int y0 = (int)((float)y * t->h / plan.chart);
        for (int sy = 0; sy < blockY; sy++)
          for (int sx = 0; sx < blockX; sx++) {
            int px = x0 + sx;
            int py = y0 + sy;
            if (px >= t->w)
              px = t->w - 1;
            if (py >= t->h)
              py = t->h - 1;
            const uint8 *p = &t->rgba[((size_t)py * t->w + px) * 4];
            r += p[0];
            g += p[1];
            b += p[2];
            a += p[3];
            n++;
          }
        if (n == 0)
          continue;
        uint8 *dst =
            &img->rgba[((size_t)(cy * plan.chart + y) * plan.size +
                        (cx * plan.chart + x)) *
                       4];
        dst[0] = (uint8)(r / n);
        dst[1] = (uint8)(g / n);
        dst[2] = (uint8)(b / n);
        dst[3] = (uint8)(a / n);
      }
  }
  return img;
}
// atlas to sample.
static inline void VertexColour(uint8 *dst, const MeshData &mesh, uint32 mat,
                                bool hasCol, const uint8 *src, bool textured) {
  uint8 f[3];
  for (int i = 0; i < 3; i++) {
    float v = (float)mesh.matColour[mat * 4 + i] / 255.0f;
    if (!textured) {
      CVector avg = MaterialAverage(mesh, mat);
      v *= i == 0 ? avg.x : (i == 1 ? avg.y : avg.z);
    }
    f[i] = ClampByte(v * 255.0f);
  }
  for (int i = 0; i < 3; i++)
    dst[i] = hasCol ? (uint8)((int)src[i] * f[i] / 255) : f[i];
  dst[3] = hasCol ? src[3] : 255;
}

// Transforms one model's stand-in into the tile, clusters it into the tile's
// cells, and appends its triangles to the class/lighting batch they belong to.
// The fringe that lies inside the detail radius is dropped here: the real
// models draw that, and a coarse surface on the same plane as a road only
// flickers against it.
static void MergeSurfaces(PartBuild parts[][2], const AtlasPlan *plan,
                          const TileItem &item, const MeshData &mesh,
                          const CVector &origin, float cell, float peel,
                          const CVector &cam, bool textured) {
  int nv = mesh.numVertices();
  int nt = mesh.numTriangles();
  if (nv <= 0 || nt <= 0)
    return;
  bool hasNrm = mesh.nrm.size() == (size_t)nv;
  bool hasCol = mesh.col.size() == (size_t)nv * 4;
  bool hasUv = mesh.uv.size() == (size_t)nv * 2;
  float invCell = 1.0f / cell;
  float peel2 = peel * peel;

  // The instance basis, so a normal turns with the model.
  const CVector &right = item.right;
  const CVector &forward = item.forward;
  const CVector &up = item.up;

  // The point every surface of this stand-in is pulled towards: the centre of
  // the model it stands for, in world space. One shrink per object, not per
  // tile: a 250 m tile scaled about its own centre would move a building metres
  // and tear it away from the ground it stands on.
  float shrink = InsetShrink();
  CVector pivot(0.0f, 0.0f, 0.0f);
  if (shrink < 1.0f) {
    CVector mid = (mesh.bmin + mesh.bmax) * 0.5f;
    pivot = CVector(item.pos.x + right.x * mid.x + forward.x * mid.y + up.x * mid.z,
                    item.pos.y + right.y * mid.x + forward.y * mid.y + up.y * mid.z,
                    item.pos.z + right.z * mid.x + forward.z * mid.y + up.z * mid.z);
  }

  for (int t = 0; t < nt; t++) {
    const MeshTri &tri = mesh.tri[t];
    uint32 mat = tri.mat;
    if (mat >= (uint32)mesh.numMaterials())
      continue;

    CVector world[3];
    float atlasUv[3][2];
    uint8 srcCol[3][4];
    const TextureData *tex =
        mat < mesh.matTex.size() ? mesh.matTex[mat].get() : nil;
    bool valid = true;
    for (int c = 0; c < 3; c++) {
      uint16 vi = tri.v[c];
      if (vi >= nv) {
        valid = false;
        break;
      }
      const CVector &p = mesh.pos[vi];
      world[c] = CVector(item.pos.x + right.x * p.x + forward.x * p.y + up.x * p.z,
                         item.pos.y + right.y * p.x + forward.y * p.y + up.y * p.z,
                         item.pos.z + right.z * p.x + forward.z * p.y + up.z * p.z);
      if (shrink < 1.0f) {
        CVector d = world[c] - pivot;
        world[c] = pivot + d * shrink;
      }
      if (plan != nil && plan->chart > 0)
        ChartUv(*plan, tex, hasUv ? mesh.uv[vi * 2] : 0.0f,
                hasUv ? mesh.uv[vi * 2 + 1] : 0.0f, &atlasUv[c][0],
                &atlasUv[c][1]);
      else
        atlasUv[c][0] = atlasUv[c][1] = 0.0f;
      if (hasCol) {
        srcCol[c][0] = mesh.col[vi * 4 + 0];
        srcCol[c][1] = mesh.col[vi * 4 + 1];
        srcCol[c][2] = mesh.col[vi * 4 + 2];
        srcCol[c][3] = mesh.col[vi * 4 + 3];
      } else {
        srcCol[c][0] = srcCol[c][1] = srcCol[c][2] = srcCol[c][3] = 255;
      }
    }
    if (!valid)
      continue;
    if (parts == nil)
      continue;

    // A model that reaches across several tiles is in each of them; this is
    // what partitions it, so the tiles agree on their shared edge instead of one
    // tile holding all of it (with its far cells clamped, which stretches whole
    // triangles across the map) and the others having a hole.
    if (item.clip) {
      CVector mid = (world[0] + world[1] + world[2]) * (1.0f / 3.0f);
      if (mid.x < origin.x || mid.x >= origin.x + BLOCK_SIZE ||
          mid.y < origin.y || mid.y >= origin.y + BLOCK_SIZE)
        continue;
    }

    uint8 cls = mesh.matClass[mat];
    uint8 lit = mesh.matLit[mat];
    PartBuild &part = parts[cls][lit];
    uint32 ids[3];
    for (int c = 0; c < 3; c++) {
      CVector p = world[c];
      if ((p.x - cam.x) * (p.x - cam.x) + (p.y - cam.y) * (p.y - cam.y) < peel2) {
        // Inside the detail radius: the real model is what is drawn there.
        valid = false;
        break;
      }
      CVector local = p - origin;
      int32 cx = (int32)floorf((local.x + 512.0f) * invCell);
      int32 cy = (int32)floorf((local.y + 512.0f) * invCell);
      int32 cz = (int32)floorf(local.z * invCell);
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
      uint64 key = ClusterKey(cx, cy, cz, mat);
      uint32 id;
      std::unordered_map<uint64, uint32>::iterator found = part.lookup.find(key);
      if (found == part.lookup.end()) {
        id = (uint32)part.clusters.size();
        if (id >= 0xFFFF) {
          valid = false;
          break;
        }
        Cluster cluster;
        memset(&cluster, 0, sizeof(cluster));
        // The cell keeps the UV of the vertex that created it; the rest of the
        // cell is a coarse stand-in for the same material anyway.
        cluster.u = atlasUv[c][0];
        cluster.v = atlasUv[c][1];
        part.clusters.push_back(cluster);
        part.lookup.insert(std::make_pair(key, id));
      } else
        id = found->second;
      ids[c] = id;

      Cluster &cluster = part.clusters[id];
      cluster.count++;
      cluster.posSum += p;
      if (hasNrm) {
        CVector n = mesh.nrm[tri.v[c]];
        cluster.nrmSum += CVector(right.x * n.x + forward.x * n.y + up.x * n.z,
                                  right.y * n.x + forward.y * n.y + up.y * n.z,
                                  right.z * n.x + forward.z * n.y + up.z * n.z);
      }
      uint8 col[4];
      VertexColour(col, mesh, mat, hasCol, srcCol[c], textured);
      cluster.r += col[0];
      cluster.g += col[1];
      cluster.b += col[2];
      cluster.a += col[3];
    }
    if (!valid)
      continue;
    if (ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2])
      continue;
    MeshTri out;
    out.v[0] = (uint16)ids[0];
    out.v[1] = (uint16)ids[1];
    out.v[2] = (uint16)ids[2];
    out.mat = (uint16)mat;
    part.triangles.push_back(out);
  }
}
// One building's stand-in as a box. Its colour is what its materials and their
// textures average to, and it is always opaque: a box is a silhouette, not a
// surface.
static void MergeBox(PartBuild parts[][2], const AtlasPlan *plan,
                     const TileItem &item, const MeshData &mesh,
                     const CVector &origin, float cell, float peel,
                     const CVector &cam, const CVector &ambient) {
  CVector size = mesh.bmax - mesh.bmin;
  if (size.x >= 200.0f || size.y >= 200.0f || size.z >= 200.0f) {
    // A model the size of a district is not a building: one box for it would be
    // a wall of colour across the map, so it keeps its surfaces - and keeps the
    // texture of every one of them, which matters because the ground, the beach
    // and the airport are models of this size.
    MergeSurfaces(parts, plan, item, mesh, origin, cell, peel, cam,
                  plan != nil && plan->chart > 0);
    return;
  }

  CVector boxMin(1e30f, 1e30f, 1e30f);
  CVector boxMax(-1e30f, -1e30f, -1e30f);
  for (int c = 0; c < 8; c++) {
    CVector p((c & 1) ? mesh.bmax.x : mesh.bmin.x,
              (c & 2) ? mesh.bmax.y : mesh.bmin.y,
              (c & 4) ? mesh.bmax.z : mesh.bmin.z);
    CVector world(
        item.pos.x + item.right.x * p.x + item.forward.x * p.y + item.up.x * p.z,
        item.pos.y + item.right.y * p.x + item.forward.y * p.y + item.up.y * p.z,
        item.pos.z + item.right.z * p.x + item.forward.z * p.y + item.up.z * p.z);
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

  CVector centre = (boxMin + boxMax) * 0.5f;
  if ((centre.x - cam.x) * (centre.x - cam.x) +
          (centre.y - cam.y) * (centre.y - cam.y) <
      peel * peel)
    return;

  // The stand-in is drawn slightly smaller than the model it stands for, about
  // its own centre, so its surfaces sit inside the real volume and a real wall
  // wins the depth test instead of fighting it. Per object: scaling the whole
  // tile about the tile's centre would move a building metres.
  {
    CVector half = (boxMax - boxMin) * 0.5f * InsetShrink();
    boxMin = centre - half;
    boxMax = centre + half;
  }

  // The colour of the box: what its materials and their textures average to,
  // times the baked lighting the model's own surfaces carry.
  //
  // The prelit part is not optional. The tile pass adds the frame's ambient to
  // whatever is in the vertex colour, exactly as it does for a real building, so
  // a vertex colour that is a bare albedo (what this used to be) comes out as
  // "albedo + ambient" - a lit-looking cream on a wall whose own prelit is a
  // third of that - and then the atlas multiplies the texture on top of it.
  // That is what made every far building the same pale slab.
  CVector albedo(0.0f, 0.0f, 0.0f);
  CVector tint(0.0f, 0.0f, 0.0f);
  int counted = 0;
  bool lit = false;
  for (int m = 0; m < mesh.numMaterials(); m++) {
    if (mesh.matLit[m])
      lit = true;
    CVector col = MaterialAverage(mesh, m);
    CVector mat(mesh.matColour[m * 4 + 0] / 255.0f,
                mesh.matColour[m * 4 + 1] / 255.0f,
                mesh.matColour[m * 4 + 2] / 255.0f);
    albedo += CVector(col.x * mat.x, col.y * mat.y, col.z * mat.z);
    tint += mat;
    counted++;
  }
  if (counted > 0) {
    albedo *= 1.0f / (float)counted;
    tint *= 1.0f / (float)counted;
  } else {
    albedo = mesh.avgPrelit;
    tint = CVector(1.0f, 1.0f, 1.0f);
  }
  CVector pre = mesh.avgPrelit;
  // A textured box takes its albedo from its chart, so the vertex colour is the
  // lighting alone - the same split the real model's own path makes. An
  // untextured one has to carry its albedo in the vertex colour, and the tile
  // shader computes prelit + ambient before the albedo would be applied, so the
  // ambient is taken back out here (albedo*ambient - ambient) where it is known
  // at build time. Without that subtraction a stand-in is its own albedo plus a
  // whole ambient on top, which is the cream slab the far field was made of.
  CVector base;
  if (plan != nil && plan->chart > 0) {
    base = CVector(tint.x * pre.x, tint.y * pre.y, tint.z * pre.z);
  } else {
    float a[3] = {albedo.x, albedo.y, albedo.z};
    float p[3] = {pre.x, pre.y, pre.z};
    float e[3] = {ambient.x, ambient.y, ambient.z};
    float c[3];
    for (int i = 0; i < 3; i++) {
      c[i] = a[i] * p[i] - e[i] * (1.0f - a[i]);
      if (c[i] < 0.0f)
        c[i] = 0.0f;
      if (c[i] > 1.0f)
        c[i] = 1.0f;
    }
    base = CVector(c[0], c[1], c[2]);
  }

  uint8 r = ClampByte(base.x * 255.0f);
  uint8 g = ClampByte(base.y * 255.0f);
  uint8 b = ClampByte(base.z * 255.0f);
  PartBuild &part = parts[ALPHA_OPAQUE][lit ? LIT_ON : LIT_OFF];

  // The chart of the material that covers most of the box. A box has no UVs of
  // its own, so every face spans that chart: sampling one texel of it (what this
  // did before) is a single flat colour, which at fifteen hundred metres is the
  // "slab of nothing" the far field was made of. Spanned across the face, the
  // chart carries the surface's own variation.
  const TextureData *boxTex = nil;
  if (plan != nil && plan->chart > 0) {
    int best = 0;
    int bestTris = -1;
    for (int m = 0; m < mesh.numMaterials(); m++) {
      int used = 0;
      for (size_t t = 0; t < mesh.tri.size(); t++)
        if (mesh.tri[t].mat == (uint16)m)
          used++;
      if (used > bestTris) {
        bestTris = used;
        best = m;
      }
    }
    if (best < (int)mesh.matTex.size())
      boxTex = mesh.matTex[best].get();
  }

  // Six faces, four corners each: 24 vertices instead of 8, so every face can
  // carry its own UV rectangle and its own share of the box's colour. A corner
  // shared by three faces can only have one UV, which is what forced the single
  // texel before.
  static const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1},
                                  {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
  // Which way each face looks, for the small brightness difference between a
  // roof and a wall. The tile pass does not light by the normal, so the only way
  // to show one is in the vertex colour.
  static const CVector faceNormal[6] = {
      CVector(0.0f, 0.0f, -1.0f), CVector(0.0f, 0.0f, 1.0f),
      CVector(0.0f, -1.0f, 0.0f), CVector(0.0f, 1.0f, 0.0f),
      CVector(-1.0f, 0.0f, 0.0f), CVector(1.0f, 0.0f, 0.0f)};
  static const float faceShade[6] = {0.86f, 1.06f, 0.94f, 1.0f, 0.90f, 0.97f};

  float invCell = 1.0f / cell;
  for (int f = 0; f < 6; f++) {
    uint32 ids[4];
    for (int c = 0; c < 4; c++) {
      int k = faces[f][c];
      CVector world((k & 1) ? boxMax.x : boxMin.x, (k & 2) ? boxMax.y : boxMin.y,
                    (k & 4) ? boxMax.z : boxMin.z);
      CVector local = world - origin;
      int32 cx = (int32)floorf((local.x + 512.0f) * invCell);
      int32 cy = (int32)floorf((local.y + 512.0f) * invCell);
      int32 cz = (int32)floorf(local.z * invCell);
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
      // The face is part of the key, so a box's faces never share a corner and
      // never take a neighbouring building's one.
      uint64 key = ClusterKey(cx, cy, cz, 0x3F00u + (uint32)f);
      uint32 id;
      std::unordered_map<uint64, uint32>::iterator found = part.lookup.find(key);
      if (found == part.lookup.end()) {
        id = (uint32)part.clusters.size();
        if (id >= 0xFFFF)
          return;
        Cluster cluster;
        memset(&cluster, 0, sizeof(cluster));
        // The two axes of the face, 0..1 over the quad, so the whole chart is
        // sampled across it. Swapped on the side faces so a wall is not
        // stretched sideways.
        if (boxTex != nil && plan != nil) {
          float u = (k & 1) ? 1.0f : 0.0f;
          float v = (k & 2) ? 1.0f : 0.0f;
          float su = (f == 2 || f == 3) ? v : u;
          float sv = (f == 2 || f == 3) ? u : v;
          ChartUv(*plan, boxTex, su, sv, &cluster.u, &cluster.v);
        }
        part.clusters.push_back(cluster);
        part.lookup.insert(std::make_pair(key, id));
      } else
        id = found->second;
      ids[c] = id;

      Cluster &cluster = part.clusters[id];
      cluster.count++;
      cluster.posSum += world;
      cluster.nrmSum += faceNormal[f];
      float shade = faceShade[f];
      cluster.r += ClampByte(r * shade);
      cluster.g += ClampByte(g * shade);
      cluster.b += ClampByte(b * shade);
      cluster.a += 255;
    }
    uint32 a = ids[0], b2 = ids[1], c2 = ids[2], d = ids[3];
    if (a != b2 && b2 != c2 && a != c2) {
      MeshTri tri;
      tri.v[0] = (uint16)a;
      tri.v[1] = (uint16)b2;
      tri.v[2] = (uint16)c2;
      tri.mat = 0;
      part.triangles.push_back(tri);
    }
    if (a != c2 && c2 != d && a != d) {
      MeshTri tri;
      tri.v[0] = (uint16)a;
      tri.v[1] = (uint16)c2;
      tri.v[2] = (uint16)d;
      tri.mat = 0;
      part.triangles.push_back(tri);
    }
  }
}

static void EmitPart(OutPart &out, const PartBuild &part) {
  if (part.clusters.empty() || part.triangles.empty())
    return;
  out.pos.resize(part.clusters.size());
  out.nrm.resize(part.clusters.size());
  out.col.resize(part.clusters.size() * 4);
  out.uv.resize(part.clusters.size() * 2);
  out.bmin = CVector(1e30f, 1e30f, 1e30f);
  out.bmax = CVector(-1e30f, -1e30f, -1e30f);
  for (size_t v = 0; v < part.clusters.size(); v++) {
    const Cluster &cluster = part.clusters[v];
    float inv = cluster.count > 0 ? 1.0f / (float)cluster.count : 0.0f;
    CVector p = cluster.posSum * inv;
    out.pos[v] = p;
    if (p.x < out.bmin.x)
      out.bmin.x = p.x;
    if (p.y < out.bmin.y)
      out.bmin.y = p.y;
    if (p.z < out.bmin.z)
      out.bmin.z = p.z;
    if (p.x > out.bmax.x)
      out.bmax.x = p.x;
    if (p.y > out.bmax.y)
      out.bmax.y = p.y;
    if (p.z > out.bmax.z)
      out.bmax.z = p.z;
    // Normals are kept for the data, not for the shading: the tile is drawn
    // with the building path, which lights by the ambient alone.
    out.nrm[v] = CVector(0.0f, 0.0f, 0.0f);
    CVector n = cluster.nrmSum * inv;
    float len = n.Magnitude();
    if (len > 1e-4f)
      out.nrm[v] = n * (1.0f / len);
    out.col[v * 4 + 0] = (uint8)(cluster.r / cluster.count);
    out.col[v * 4 + 1] = (uint8)(cluster.g / cluster.count);
    out.col[v * 4 + 2] = (uint8)(cluster.b / cluster.count);
    out.col[v * 4 + 3] = (uint8)(cluster.a / cluster.count);
    out.uv[v * 2 + 0] = cluster.u;
    out.uv[v * 2 + 1] = cluster.v;
  }
  out.tri = part.triangles;
}

// A tile as one merged mesh has no natural upper bound: 250 m of a dense mod at
// a 1.5 m cell is half a million clusters, and uploading that is a frame of its
// own. A tile is therefore merged coarser until it fits; a cell twice as big is
// still a pixel at the distance the level is drawn at.
#define MAX_TILE_VERTICES 32768

// The levels that also carry a floor quad, so a chunk can never be a hole in
// the ground whatever else it contains.
static inline bool textured_level_is_coarse(int level) { return level == LEVEL_L4; }

static uint32 TileVertices(const PartBuild parts[][2]) {  uint32 total = 0;
  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++)
      total += (uint32)parts[cls][lit].clusters.size();
  return total;
}

static void MergeTile(TileResult &res, const std::vector<TileItem> &items,
                      const CVector &origin, float cell, float peel,
                      const CVector &cam, bool box, bool textured,
                      int atlasSize, const CVector &ambient) {
  PartBuild parts[ALPHA_CLASSES][2];
  AtlasPlan plan;
  if (textured) {
    PlanAtlas(plan, items, atlasSize);
    textured = plan.chart > 0;
  }

  for (int attempt = 0; attempt < 4; attempt++) {
    for (int cls = 0; cls < ALPHA_CLASSES; cls++)
      for (int lit = 0; lit < 2; lit++) {
        parts[cls][lit].lookup.clear();
        parts[cls][lit].clusters.clear();
        parts[cls][lit].triangles.clear();
      }
    for (size_t i = 0; i < items.size(); i++) {
      const TileItem &item = items[i];
      if (item.mesh == nil || item.mesh->tri.empty())
        continue;
      if (box)
        MergeBox(parts, textured ? &plan : nil, item, *item.mesh, origin, cell,
                 peel, cam, ambient);
      else
        MergeSurfaces(parts, textured ? &plan : nil, item, *item.mesh, origin,
                      cell, peel, cam, textured);
    }
    if (TileVertices(parts) <= MAX_TILE_VERTICES || attempt == 3)
      break;
    cell *= 2.0f;
  }

  res.triangles = 0;
  res.floorOnly = false;
  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++) {
      EmitPart(res.part[cls][lit], parts[cls][lit]);
      res.triangles += (uint32)res.part[cls][lit].tri.size();
      parts[cls][lit].lookup.clear();
      parts[cls][lit].clusters.clear();
      parts[cls][lit].triangles.clear();
    }

  // The coarsest level also gets a floor: one quad over the whole chunk, at the
  // lowest height its own geometry reaches, in the average tone of its ground.
  // Clustering turns a ground plane into a handful of averaged points, and the
  // space between those points is where the sea showed through from the air.
  // Two triangles per chunk is the cheapest possible answer to "the land has to
  // be there", and the clustered geometry above it still gives the silhouette.
  if (!box && textured_level_is_coarse(res.level)) {
    res.floorOnly = res.triangles == 0;
    CVector tone(0.0f, 0.0f, 0.0f);
    int counted = 0;
    float low = 1e30f;
    for (int cls = 0; cls < ALPHA_CLASSES; cls++)
      for (int lit = 0; lit < 2; lit++) {
        const OutPart &part = res.part[cls][lit];
        if (part.pos.empty())
          continue;
        for (size_t v = 0; v < part.pos.size(); v++) {
          if (part.pos[v].z < low)
            low = part.pos[v].z;
          tone.x += part.col[v * 4 + 0] / 255.0f;
          tone.y += part.col[v * 4 + 1] / 255.0f;
          tone.z += part.col[v * 4 + 2] / 255.0f;
          counted++;
        }
      }
    // The quad covers the whole chunk, so nothing inside it can be a hole - and
    // it is emitted even when the tile has no geometry at all, which is the case
    // that left the ocean showing: a tile whose models had not streamed yet used
    // to produce nothing, and nothing is exactly what the air view was made of.
    // It only exists where there is ground to cover: a chunk whose geometry is
    // all in the air (an elevated track) would otherwise put a plate in the sky,
    // so the height is clamped to ground level and a chunk with nothing low in
    // it gets no floor.
    float x0 = origin.x, y0 = origin.y;
    float x1 = origin.x + BLOCK_SIZE, y1 = origin.y + BLOCK_SIZE;
    if (counted == 0) {
      // A neutral land tone: this is the chunk with genuinely nothing to merge,
      // and it must not read as anything else. (A loud marker colour was
      // considered for this pass and dropped: it is not the apron the owner
      // meant.)
      tone = CVector(0.30f, 0.27f, 0.21f);
      low = 0.0f;
    } else {
      tone *= 1.0f / (float)counted;
      if (low > 30.0f)
        counted = 0;
      else if (low < -2.0f)
        low = -2.0f;
    }
    if (counted > 0 || res.triangles == 0) {
      OutPart &part = res.part[ALPHA_OPAQUE][LIT_OFF];
      uint32 base = (uint32)part.pos.size();
      if (base + 4 <= 0xFFFF) {
        // The whole chart atlas across the quad: a coarse level is the same city
        // through a small texture, so the chunk shows the blurred patchwork of
        // its own materials instead of one averaged colour.
        static const float fu[4] = {0.0f, 1.0f, 1.0f, 0.0f};
        static const float fv[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        static const float fx[4] = {0.0f, 1.0f, 1.0f, 0.0f};
        static const float fy[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        for (int c = 0; c < 4; c++) {
          part.pos.push_back(CVector(x0 + fx[c] * (x1 - x0),
                                     y0 + fy[c] * (y1 - y0), low - 0.05f));
          part.nrm.push_back(CVector(0.0f, 0.0f, 1.0f));
          part.col.push_back(ClampByte(tone.x * 255.0f));
          part.col.push_back(ClampByte(tone.y * 255.0f));
          part.col.push_back(ClampByte(tone.z * 255.0f));
          part.col.push_back(255);
          part.uv.push_back(fu[c]);
          part.uv.push_back(fv[c]);
        }
        // Both windings, for the same reason the Rust backend does it: a
        // quad wound counter-clockwise from above is front-facing in GL and
        // back-facing in D3D9, whose viewport has y down, and a floor that
        // exists on only one backend is a hole over geometry that was built.
        MeshTri tri;
        tri.mat = LOD_FLOOR_MAT;
        tri.v[0] = (uint16)(base + 0);
        tri.v[1] = (uint16)(base + 1);
        tri.v[2] = (uint16)(base + 2);
        part.tri.push_back(tri);
        tri.v[0] = (uint16)(base + 0);
        tri.v[1] = (uint16)(base + 2);
        tri.v[2] = (uint16)(base + 3);
        part.tri.push_back(tri);
        tri.v[0] = (uint16)(base + 0);
        tri.v[1] = (uint16)(base + 2);
        tri.v[2] = (uint16)(base + 1);
        part.tri.push_back(tri);
        tri.v[0] = (uint16)(base + 0);
        tri.v[1] = (uint16)(base + 3);
        tri.v[2] = (uint16)(base + 2);
        part.tri.push_back(tri);
        res.triangles += 4;
      }
    }
  }

  if (textured)
    res.atlas = BuildAtlasImage(plan);
}

/*
 * Upload: the only place a finished tile becomes RenderWare data, bounded per
 * frame.
 */

static size_t AtlasQuota(void) {
  size_t mb = (size_t)(AtlasMB > 0 ? AtlasMB : 0);
  // The atlases live inside the same budget as every pool and store, so they
  // can never take more than a share of it whatever the setting says.
  size_t cap = PoolBudgetTotal() / 16;
  if (mb * 1024 * 1024 > cap)
    mb = cap / (1024 * 1024);
  return mb * 1024 * 1024;
}

// What one atlas costs, levels and all: an RGBA level chain is a third more
// than its base level.
static size_t AtlasEstimate(int size) {
  return (size_t)size * size * 4 * 4 / 3;
}

static void DestroyPart(Batch::Part &part);
static void DestroyBatch(Batch &batch);

// Drops the atlas of the farthest tile that nobody is drawing, so a tile that
// comes into view can have one. Dropping the whole batch rather than only its
// texture is what keeps the vertex colours honest: a tile built without an atlas
// carries its albedo in the vertex colour, one built with it does not. The tile
// is rebuilt (flat, and off the main thread) the next time it is wanted.
static bool FreeFarthestAtlas(const CVector &cam) {
  float best = -1.0f;
  Batch *pick = nil;
  uint32 frame = CTimer::GetRenderFrameCounter();
  float floorDist = SwitchDistance() * 1.5f;
  for (int level = 0; level < LEVELS; level++) {
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
      Batch &batch = s_batches[level][i];
      if (batch.atlasBytes == 0 || batch.drawnFrame == frame)
        continue;
      float dx = batch.centre.x - cam.x;
      float dy = batch.centre.y - cam.y;
      float d = sqrtf(dx * dx + dy * dy);
      if (d < floorDist)
        continue;
      if (d > best) {
        best = d;
        pick = &batch;
      }
    }
  }
  if (pick == nil)
    return false;
  DestroyBatch(*pick);
  pick->state = BATCH_EMPTY;
  return true;
}

static RwTexture *UploadAtlas(const AtlasImage &img) {
  RwRaster *ras = RwRasterCreate(img.size, img.size, 32,
                                 rwRASTERTYPETEXTURE | rwRASTERFORMAT8888 |
                                     rwRASTERFORMATMIPMAP);
  if (ras == nil)
    return nil;

  int levels = ras->getNumLevels();
  std::vector<uint8> level = img.rgba;
  std::vector<uint8> next;
  int size = img.size;
  for (int i = 0; i < levels && size >= 1; i++) {
    uint8 *dst =
        ras->lock(i, rw::Raster::LOCKWRITE | rw::Raster::LOCKNOFETCH);
    if (dst == nil)
      break;
    int stride = ras->stride;
    for (int y = 0; y < size; y++) {
      uint8 *row = dst + (size_t)y * stride;
      const uint8 *in = &level[(size_t)y * size * 4];
      for (int x = 0; x < size; x++) {
#ifdef RW_D3D9
        // A8R8G8B8 in memory is B, G, R, A.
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

    // Box filter down to the next level; a device that would generate its own
    // gets the same picture, and one that would not still filters correctly.
    int half = size > 1 ? size / 2 : 1;
    if (i + 1 >= levels || size <= 1)
      break;
    next.assign((size_t)half * half * 4, 0);
    for (int y = 0; y < half; y++)
      for (int x = 0; x < half; x++)
        for (int c = 0; c < 4; c++) {
          int sum = 0;
          for (int dy = 0; dy < 2; dy++)
            for (int dx = 0; dx < 2; dx++) {
              int sx = x * 2 + dx;
              int sy = y * 2 + dy;
              if (sx >= size)
                sx = size - 1;
              if (sy >= size)
                sy = size - 1;
              sum += level[((size_t)sy * size + sx) * 4 + c];
            }
          next[((size_t)y * half + x) * 4 + c] = (uint8)(sum / 4);
        }
    level.swap(next);
    size = half;
  }

  RwTexture *tex = RwTextureCreate(ras);
  RwTextureSetFilterMode(tex, rwFILTERLINEAR);
  return tex;
}

static void DestroyPart(Batch::Part &part) {
  if (part.atomic != nil) {
    RwFrame *frame = RpAtomicGetFrame(part.atomic);
    RpAtomicDestroy(part.atomic);
    if (frame)
      RwFrameDestroy(frame);
    part.atomic = nil;
  }
  part.geometry = nil; // owned by the atomic
  part.tris = 0;
}

static void DestroyBatch(Batch &batch) {
  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++)
      if (batch.part[cls][lit].atomic != nil)
        DestroyPart(batch.part[cls][lit]);
  // The atlas of this tile was owned by its materials, so it is gone with the
  // last of them; the budget gets its room back here.
  s_geomBytes -= batch.geomBytes;
  batch.geomBytes = 0;
  s_atlasBytes -= batch.atlasBytes;
  if (batch.atlasBytes > 0 && s_atlasTiles > 0)
    s_atlasTiles--;
  batch.atlasBytes = 0;
  batch.tris = 0;
  batch.draws = 0;
  batch.missing = 0;
  batch.warned = 0;
  batch.floorOnly = 0;
  batch.stage = LOD_STAGE_EMPTY;
  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    batch.trisByClass[cls] = 0;
  batch.centre = CVector(0.0f, 0.0f, 0.0f);
  batch.radius = 0.0f;
  batch.bmin = CVector(0.0f, 0.0f, 0.0f);
  batch.bmax = CVector(0.0f, 0.0f, 0.0f);
  batch.pending.clear();
  batch.items.clear();
  batch.cursor = 0;
  batch.waitSince = 0.0f;
  batch.job = 0;
  batch.state = BATCH_EMPTY;
}

// Starts a build of one tile: the item list and its cursor are what carry a
// build across frames, so they are cleared here and nowhere else.
static void DestroyCover(int slot) {
  Cover &cover = s_cover[slot];
  if (cover.atomic != nil) {
    RwFrame *frame = RpAtomicGetFrame(cover.atomic);
    RpAtomicDestroy(cover.atomic);
    if (frame)
      RwFrameDestroy(frame);
    cover.atomic = nil;
  }
  cover.geometry = nil; // owned by the atomic
  cover.tris = 0;
  cover.state = COVER_NONE;
}

// The colour of a stage-0 box. Nothing about the model has been read - no
// texture, often no geometry - so this is a hint that the tile is there, not a
// stand-in for how it looks: a muted building tone, varied by model so a block
// of them is not one flat sheet.
//
// The tile pass adds the frame's ambient to a lit surface (the same as it does
// for a real building), so this tone is the *prelit* half only: a value around
// 0.5 plus a daylight ambient of 0.3 saturates to white, which is how a crude
// box ends up reading as a hole in the sky. A building's own prelit sits nearer
// 0.3, and that is what these are.
static CVector CoverColour(int32 model) {
  uint32 h = (uint32)model * 2654435761u;
  float t = (float)((h >> 8) & 0xFF) / 255.0f;
  return CVector(0.16f + 0.10f * t, 0.15f + 0.08f * t, 0.14f + 0.06f * t);
}

// Stage 0 for one tile: a box per placed instance, straight from the placement.
// The box comes from the collision model's bounds when those are already in
// memory (never loaded here), otherwise from the model's bounding sphere if the
// model happens to be loaded, otherwise from a fixed default. Eight vertices a
// box, one material, no texture, one draw for the whole tile.
static bool BuildCover(int slot) {
  Cover &cover = s_cover[slot];
  if (cover.state == COVER_BUILT || cover.state == COVER_GAVEUP)
    return true;
  const std::vector<int32> &insts = s_tileInstances[slot];
  if (insts.empty()) {
    cover.state = COVER_GAVEUP;
    return true;
  }

  int maxVerts = (int)insts.size() * 8;
  if (maxVerts > 0xFFFF) {
    // A tile with more placements than 8K boxes is not a tile; stop there.
    cover.state = COVER_GAVEUP;
    return true;
  }

  RpGeometry *geo = RpGeometryCreate(maxVerts, (int32)insts.size() * 12,
                                     rpGEOMETRYNORMALS | rpGEOMETRYPRELIT |
                                         rpGEOMETRYLIGHT);
  if (geo == nil) {
    cover.state = COVER_GAVEUP;
    return true;
  }
  RpGeometryLock(geo, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                          rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKPOLYGONS);
  RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
  RwV3d *verts = RpMorphTargetGetVertices(morph);
  RwV3d *normals = RpMorphTargetGetVertexNormals(morph);
  RwRGBA *colours = RpGeometryGetPreLightColors(geo);
  RpTriangle *tris = RpGeometryGetTriangles(geo);
  if (verts == nil || normals == nil || colours == nil || tris == nil) {
    // Nothing is written: the counts go to zero before the unlock, because the
    // unlock builds one mesh per material and this geometry has none yet. The
    // triangles it was created with are uninitialised, and a mesh build over
    // them reads a material index that does not exist.
    geo->numVertices = 0;
    geo->numTriangles = 0;
    RpGeometryUnlock(geo);
    RpGeometryDestroy(geo);
    cover.state = COVER_GAVEUP;
    return true;
  }

  int nv = 0, nt = 0;
  CVector bmin(1e30f, 1e30f, 1e30f), bmax(-1e30f, -1e30f, -1e30f);
  int tileBX = slot % BLOCK_CELLS - BLOCK_RANGE;
  int tileBY = slot / BLOCK_CELLS - BLOCK_RANGE;
  float tileMinX = (float)tileBX * BLOCK_SIZE;
  float tileMinY = (float)tileBY * BLOCK_SIZE;
  float tileMaxX = tileMinX + BLOCK_SIZE;
  float tileMaxY = tileMinY + BLOCK_SIZE;
  for (size_t k = 0; k < insts.size(); k++) {
    const Instance &inst = s_instances[insts[k]];
    CSimpleModelInfo *mi =
        (CSimpleModelInfo *)CModelInfo::GetModelInfo(inst.model);
    if (mi == nil)
      continue;

    // Half the extents of the box in model space, and where its centre is.
    CVector half(4.0f, 4.0f, 8.0f), centre(0.0f, 0.0f, 8.0f);
    CColModel *col = mi->GetColModel(); // nil when the collision is not resident
    if (col != nil) {
      CVector lo = col->boundingBox.min;
      CVector hi = col->boundingBox.max;
      centre = (lo + hi) * 0.5f;
      half = (hi - lo) * 0.5f;
    } else if (mi->m_atomics[0] != nil) {
      RwSphere *sphere = RpAtomicGetBoundingSphere(mi->m_atomics[0]);
      if (sphere != nil) {
        half = CVector(sphere->radius, sphere->radius, sphere->radius);
        centre = CVector(sphere->center.x, sphere->center.y,
                         sphere->center.z);
      }
    }
    // A model the size of a district is not a building. Its box is clamped to
    // half a tile instead of skipped: a slab of ground tone where the ground is
    // still covers the tile, and a tile with no box at all is the ocean showing
    // through from the air. The staged level replaces it with the real surfaces.
    if (half.x > 125.0f)
      half.x = 125.0f;
    if (half.y > 125.0f)
      half.y = 125.0f;
    if (half.z > 125.0f)
      half.z = 125.0f;
    if (half.x < 0.5f)
      half.x = 0.5f;
    if (half.y < 0.5f)
      half.y = 0.5f;
    if (half.z < 0.5f)
      half.z = 0.5f;

    CVector world[8];
    for (int c = 0; c < 8; c++) {
      CVector p(centre.x + ((c & 1) ? half.x : -half.x) * 0.96f,
                centre.y + ((c & 2) ? half.y : -half.y) * 0.96f,
                centre.z + ((c & 4) ? half.z : -half.z) * 0.96f);
      world[c] = CVector(
          inst.pos.x + inst.right.x * p.x + inst.forward.x * p.y +
              inst.up.x * p.z,
          inst.pos.y + inst.right.y * p.x + inst.forward.y * p.y +
              inst.up.y * p.z,
          inst.pos.z + inst.right.z * p.x + inst.forward.z * p.y +
              inst.up.z * p.z);
      // A stage-0 box is a tile's business and nobody else's: clipped to the
      // tile it belongs to, so a building on the edge does not cover its
      // neighbour twice with a box at a slightly different size.
      if (world[c].x < tileMinX)
        world[c].x = tileMinX;
      if (world[c].x > tileMaxX)
        world[c].x = tileMaxX;
      if (world[c].y < tileMinY)
        world[c].y = tileMinY;
      if (world[c].y > tileMaxY)
        world[c].y = tileMaxY;
      if (world[c].x < bmin.x)
        bmin.x = world[c].x;
      if (world[c].y < bmin.y)
        bmin.y = world[c].y;
      if (world[c].z < bmin.z)
        bmin.z = world[c].z;
      if (world[c].x > bmax.x)
        bmax.x = world[c].x;
      if (world[c].y > bmax.y)
        bmax.y = world[c].y;
      if (world[c].z > bmax.z)
        bmax.z = world[c].z;
    }

    CVector tone = CoverColour(inst.model);
    uint8 r = ClampByte(tone.x * 255.0f);
    uint8 g = ClampByte(tone.y * 255.0f);
    uint8 b = ClampByte(tone.z * 255.0f);
    for (int c = 0; c < 8; c++) {
      verts[nv].x = world[c].x;
      verts[nv].y = world[c].y;
      verts[nv].z = world[c].z;
      // The tile draw lights by the ambient alone, so a corner normal is only
      // there to keep the vertex format uniform.
      normals[nv].x = 0.0f;
      normals[nv].y = 0.0f;
      normals[nv].z = 1.0f;
      colours[nv].red = r;
      colours[nv].green = g;
      colours[nv].blue = b;
      colours[nv].alpha = 255;
      nv++;
    }
    static const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1},
                                    {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    int base = nv - 8;
    for (int f = 0; f < 6 && nt + 2 <= (int)insts.size() * 12; f++) {
      uint16 a = (uint16)(base + faces[f][0]), b2 = (uint16)(base + faces[f][1]);
      uint16 c = (uint16)(base + faces[f][2]), d = (uint16)(base + faces[f][3]);
      tris[nt].v[0] = a;
      tris[nt].v[1] = b2;
      tris[nt].v[2] = c;
      tris[nt].matId = 0;
      nt++;
      tris[nt].v[0] = a;
      tris[nt].v[1] = c;
      tris[nt].v[2] = d;
      tris[nt].matId = 0;
      nt++;
    }
  }

  if (nv == 0 || nt == 0) {
    // A tile whose instances are all skipped (a district model that is not a
    // building) leaves the geometry empty. The counts are cleared before the
    // unlock: buildMeshes walks numTriangles triangles and there is no material
    // to give them.
    geo->numVertices = 0;
    geo->numTriangles = 0;
    RpGeometryUnlock(geo);
    RpGeometryDestroy(geo);
    cover.state = COVER_GAVEUP;
    return true;
  }

  // Unused capacity is left as holes; the geometry's counts are what is drawn.
  geo->numVertices = nv;
  geo->numTriangles = nt;
  RpMaterial *mat = RpMaterialCreate();
  geo->matList.appendMaterial(mat);
  RpMaterialDestroy(mat);
  geo->calculateBoundingSphere();
  RpGeometryUnlock(geo);

  RpAtomic *atomic = RpAtomicCreate();
  if (atomic == nil) {
    RpGeometryDestroy(geo);
    cover.state = COVER_GAVEUP;
    return true;
  }
  RpAtomicSetGeometry(atomic, geo, 0);
  // Released the same way a tile's geometry is: the atomic holds its own
  // reference, and the one RpGeometryCreate returned has to go or the cover
  // geometry (and its buffers) outlives the cover it belongs to.
  RpGeometryDestroy(geo);
  RwFrame *frame = RwFrameCreate();
  RwMatrixSetIdentity(RwFrameGetMatrix(frame));
  RwFrameUpdateObjects(frame);
  RpAtomicSetFrame(atomic, frame);
#ifdef EXTENDED_PIPELINES
  CustomPipes::AttachWorldPipe(atomic);
  atomic->getPipeline()->instance(atomic);
#endif
  DestroyCover(slot);
  cover.atomic = atomic;
  cover.geometry = geo; // borrowed: the atomic owns it
  cover.tris = (uint32)nt;
  cover.centre = (bmin + bmax) * 0.5f;
  float radius = (bmax - bmin).Magnitude() * 0.5f;
  cover.radius = radius > 1.0f ? radius : 1.0f;
  cover.state = COVER_BUILT;
  return true;
}

static void BeginTile(Batch &batch) {
  batch.items.clear();
  batch.cursor = 0;
  batch.waitSince = 0.0f;
  batch.missing = 0;
  batch.warned = 0;
  batch.rebuildAt = 0;
  batch.nextAttempt = 0.0f;
  batch.state = BATCH_WANTED;
}

// The chain's geometry is bounded, not just its pixels: a tile keeps its vertex
// and index buffers after it is built, and a session that roams builds every
// tile it has ever seen. Past the cap the least recently drawn tile gives its
// buffers back; it is rebuilt (off the main thread, from the cache) when the
// camera looks at it again.
static bool EvictGeometry(void) {
  if (s_geomBytes <= (size_t)GeomMB * 1024 * 1024)
    return false;
  Batch *pick = nil;
  uint32 oldest = 0xFFFFFFFFu;
  for (int level = 0; level < LEVELS; level++) {
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
      Batch &batch = s_batches[level][i];
      if (batch.geomBytes == 0 || batch.job != 0)
        continue;
      if (batch.drawnFrame < oldest) {
        oldest = batch.drawnFrame;
        pick = &batch;
      }
    }
  }
  if (pick == nil)
    return false;
  DestroyBatch(*pick);
  pick->state = BATCH_EMPTY;
  return true;
}

static bool BatchDrawable(const Batch &batch) {
  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++)
      if (batch.part[cls][lit].atomic != nil)
        return true;
  return false;
}

// Swaps one freshly built set of parts into a tile's slot and charges it to the
// budgets. Both backends end here: what a tile is made of differs, how it is
// installed and accounted does not. The old parts die only now, so a rebuild
// never leaves a hole in the map.
static void InstallTile(Batch &batch, Batch::Part fresh[ALPHA_CLASSES][2],
                        uint32 tris, size_t geometryBytes, size_t atlasBytes,
                        const CVector &bmin, const CVector &bmax,
                        const CVector &camera, uint8 floorOnly, uint8 stage,
                        float rebuildDelayMs, int level, int bx, int by) {
  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++) {
      DestroyPart(batch.part[cls][lit]);
      batch.part[cls][lit] = fresh[cls][lit];
    }
  uint32 made = 0;
  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++)
      if (fresh[cls][lit].atomic != nil)
        made++;

  s_geomBytes -= batch.geomBytes;
  batch.geomBytes = geometryBytes;
  s_geomBytes += geometryBytes;
  s_atlasBytes -= batch.atlasBytes;
  if (batch.atlasBytes > 0 && s_atlasTiles > 0)
    s_atlasTiles--;
  batch.atlasBytes = atlasBytes;
  s_atlasBytes += atlasBytes;
  if (atlasBytes > 0)
    s_atlasTiles++;
  batch.tris = tris;
  batch.draws = made;
  for (int cls = 0; cls < ALPHA_CLASSES; cls++) {
    batch.trisByClass[cls] = 0;
    for (int lit = 0; lit < 2; lit++)
      batch.trisByClass[cls] += fresh[cls][lit].tris;
  }
  batch.bmin = bmin;
  batch.bmax = bmax;
  batch.centre = (bmin + bmax) * 0.5f;
  float radius = (bmax - bmin).Magnitude() * 0.5f;
  batch.radius = radius > 1.0f ? radius : 1.0f;
  batch.builtFor = camera;
  batch.state = BATCH_BUILT;
  batch.job = 0;
  batch.floorOnly = floorOnly;
  batch.stage = stage;
  // A staged level is here: the stage-0 box of this tile goes away, so the
  // chain only ever goes up and a tile is never half one stage, half another.
  {
    int slot = SlotIndex(bx, by);
    if (!s_cover.empty() && s_cover[slot].atomic != nil)
      DestroyCover(slot);
  }
  batch.pending.clear();
  batch.items.clear();
  batch.cursor = 0;
  batch.waitSince = 0.0f;
  batch.missing = 0;
  // A chunk built without some of its own surfaces is done for now and is
  // merged again later, so a model that arrives after it was built still ends
  // up in it instead of waiting for the camera to move.
  batch.rebuildAt = rebuildDelayMs > 0.0f ? (uint32)(NowMs() + rebuildDelayMs) : 0;
  s_builtBlocks[level]++;
  s_builtTris[level] += (int)tris;
  s_builtDraws[level] += (int)made;
  s_seedBuilt++;
}

// Turns one worker result into atomics. The old parts stay drawn until the new
// ones exist, so a rebuild never leaves a hole in the map.
static bool FinishTile(Batch &batch, TileResult *res) {
  RwTexture *atlas = nil;
  size_t atlasBytes = 0;
  float atlasStart = NowMs();
  if (res->atlas != nil) {
    atlasBytes = AtlasEstimate(res->atlas->size);
    if (s_atlasBytes + atlasBytes > AtlasQuota()) {
      // The budget is checked again when the tile is dispatched, so this only
      // catches tiles that were already on their way when it filled up. The
      // texture is uploaded anyway (without it the vertex colours would have no
      // albedo at all) and the overspend is reported, never silent.
      LOGD(LOGCAT_LOD, "lod: atlases over budget: %.0f of %.0f MB\n",
            (double)(s_atlasBytes + atlasBytes) / (1024.0 * 1024.0),
            (double)AtlasQuota() / (1024.0 * 1024.0));
    }
    atlas = UploadAtlas(*res->atlas);
    float uploadMs = NowMs() - atlasStart;
    if (uploadMs > 8.0f)
      LOGD(LOGCAT_LOD, "lod: tile %d,%d L%d: atlas %dx%d upload took %.1f ms\n", res->bx,
            res->by, res->level + 1, res->atlas->size, res->atlas->size,
            uploadMs);
    if (atlas == nil) {
      LOGD(LOGCAT_LOD, "lod: tile %d,%d L%d: the atlas could not be uploaded, the tile "
            "keeps a flat colour\n",
            res->bx, res->by, res->level + 1);
      atlasBytes = 0;
    }
  }

  Batch::Part fresh[ALPHA_CLASSES][2];
  memset(fresh, 0, sizeof(fresh));
  int made = 0;
  uint32 tris = 0;
  uint32 verts = 0;
  size_t geometryBytes = 0;
  float geometryStart = NowMs();
  CVector bmin(1e30f, 1e30f, 1e30f), bmax(-1e30f, -1e30f, -1e30f);
  CVector origin((float)res->bx * BLOCK_SIZE, (float)res->by * BLOCK_SIZE, 0.0f);

  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++) {
      OutPart &part = res->part[cls][lit];
      if (part.tri.empty() || part.pos.empty())
        continue;

      uint32 flags = rpGEOMETRYNORMALS | rpGEOMETRYPRELIT;
      if (atlas != nil)
        flags |= rpGEOMETRYTEXTURED;
      if (lit)
        flags |= rpGEOMETRYLIGHT;

      RpGeometry *geo =
          RpGeometryCreate((int32)part.pos.size(), (int32)part.tri.size(), flags);
      if (geo == nil)
        continue;
      RpGeometryLock(geo, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                              rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKPOLYGONS |
                              rpGEOMETRYLOCKTEXCOORDS);
      RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
      RwV3d *verts = RpMorphTargetGetVertices(morph);
      RwV3d *normals = RpMorphTargetGetVertexNormals(morph);
      RwRGBA *colours = RpGeometryGetPreLightColors(geo);
      RwTexCoords *uv0 =
          RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);
      for (size_t v = 0; v < part.pos.size(); v++) {
        const CVector &p = part.pos[v];
        verts[v].x = p.x;
        verts[v].y = p.y;
        verts[v].z = p.z;
        normals[v].x = part.nrm[v].x;
        normals[v].y = part.nrm[v].y;
        normals[v].z = part.nrm[v].z;
        colours[v].red = part.col[v * 4 + 0];
        colours[v].green = part.col[v * 4 + 1];
        colours[v].blue = part.col[v * 4 + 2];
        colours[v].alpha = part.col[v * 4 + 3];
        if (uv0 != nil && part.uv.size() == part.pos.size() * 2) {
          uv0[v].u = part.uv[v * 2 + 0];
          uv0[v].v = part.uv[v * 2 + 1];
        } else if (uv0 != nil) {
          uv0[v].u = 0.0f;
          uv0[v].v = 0.0f;
        }
        if (p.x < bmin.x)
          bmin.x = p.x;
        if (p.y < bmin.y)
          bmin.y = p.y;
        if (p.z < bmin.z)
          bmin.z = p.z;
        if (p.x > bmax.x)
          bmax.x = p.x;
        if (p.y > bmax.y)
          bmax.y = p.y;
        if (p.z > bmax.z)
          bmax.z = p.z;
      }
      bool hasFloor = false;
      for (size_t t = 0; t < part.tri.size(); t++)
        if (part.tri[t].mat == LOD_FLOOR_MAT)
          hasFloor = true;
      RpTriangle *trisOut = RpGeometryGetTriangles(geo);
      for (size_t t = 0; t < part.tri.size(); t++) {
        trisOut[t].v[0] = part.tri[t].v[0];
        trisOut[t].v[1] = part.tri[t].v[1];
        trisOut[t].v[2] = part.tri[t].v[2];
        trisOut[t].matId = part.tri[t].mat == LOD_FLOOR_MAT ? LOD_CLASS_FLOOR
                                                            : LOD_CLASS_BUILDINGS;
      }

      RpMaterial *mat = RpMaterialCreate();
      if (atlas != nil)
        RpMaterialSetTexture(mat, atlas);
      geo->matList.appendMaterial(mat);
      RpMaterialDestroy(mat);
      if (hasFloor) {
        RpMaterial *floorMat = RpMaterialCreate();
        geo->matList.appendMaterial(floorMat);
        RpMaterialDestroy(floorMat);
      }

      geo->calculateBoundingSphere();
      RpGeometryUnlock(geo);

      RpAtomic *atomic = RpAtomicCreate();
      if (atomic == nil) {
        RpGeometryDestroy(geo);
        continue;
      }
      RpAtomicSetGeometry(atomic, geo, 0);
      // The atomic took its own reference: ours is released here. Without this
      // the geometry's count never reaches zero when the atomic dies, and every
      // tile rebuild leaks a geometry, its vertex and index buffers and the
      // materials (which hold the tile's atlas texture) for the session. That is
      // the leak that took the device past five gigabytes.
      RpGeometryDestroy(geo);
      RwFrame *frame = RwFrameCreate();
      RwMatrix *matrix = RwFrameGetMatrix(frame);
      RwMatrixSetIdentity(matrix);
      RwFrameUpdateObjects(frame);
      RpAtomicSetFrame(atomic, frame);
#ifdef EXTENDED_PIPELINES
      CustomPipes::AttachWorldPipe(atomic);
      // Build the vertex and index buffers here, in the budgeted upload, rather
      // than on the first draw: after a teleport a dozen tiles appear in the
      // same frame, and a dozen first draws would each instance their geometry
      // in the middle of rendering.
      atomic->getPipeline()->instance(atomic);
#endif
      fresh[cls][lit].atomic = atomic;
      fresh[cls][lit].geometry = geo; // borrowed: the atomic owns it
      fresh[cls][lit].cls = (uint8)cls;
      fresh[cls][lit].lit = (uint8)lit;
      s_classBatches[cls]++;
      geometryBytes += (size_t)part.pos.size() * 32 + (size_t)part.tri.size() * 8;
      fresh[cls][lit].tris = (uint32)part.tri.size();
      tris += (uint32)part.tri.size();
      verts += (uint32)part.pos.size();
      made++;
    }

  {
    float geometryMs = NowMs() - geometryStart;
    if (geometryMs > 8.0f)
      LOGD(LOGCAT_LOD, "lod: tile %d,%d L%d: %d vertices in %d parts took %.1f ms\n",
            res->bx, res->by, res->level + 1, verts, made, geometryMs);
  }

  if (atlas != nil) {
    // Our own reference; the materials hold the rest.
    RwTextureDestroy(atlas);
  }
  if (made == 0) {
    batch.state = BATCH_GAVEUP;
    return false;
  }

  uint8 stage = res->floorOnly ? LOD_STAGE_APRON
                               : (res->missing > 0 ? LOD_STAGE_SILHOUETTE
                                                   : LOD_STAGE_MERGED);
  InstallTile(batch, fresh, tris, geometryBytes, atlasBytes, bmin, bmax,
              res->camera, res->floorOnly ? 1 : 0, stage,
              res->missing > 0 ? 8000.0f : 0.0f, res->level, res->bx, res->by);
  return true;
}

/*
 * Streaming helpers and the proxy table.
 */

// Models the chain has asked the streamer for and not yet seen arrive. The
// chain asks for a few dozen at a time and no more: a request list of hundreds
// is what makes CStreaming::LoadAllRequestedModels - a synchronous read of
// every queued file - block the frame for seconds, and a priority request pins
// the model for the rest of the session, which is how a map's whole scenery and
// texture set ends up resident at once. An entry that has not arrived after a
// few seconds is dropped, so one model the streamer does not want to deliver
// cannot wedge the request list for the rest of the session.
struct ChainRequest {
  int32 id;
  float since;
};
static std::vector<ChainRequest> s_requested;
// The cap exists so the streamer's queue does not fill with the whole map at
// once; it has to be big enough that the tiles actually being built can ask for
// all of their models in the same second. Every entry is released as soon as its
// proxy exists, so this is "models in flight", not "models pinned".
#define MAX_CHAIN_REQUESTS 160
#define CHAIN_REQUEST_WAIT_MS 3000.0f

// The model was only ever wanted for the copy: once a level has its mesh the
// streamer may have it back. DecrementRef undoes the bookkeeping the priority
// request did (and clears the flag that keeps the model resident), and
// SetModelIsDeletable puts it back on the list the streamer evicts from. This is
// what keeps the chain's streaming footprint at "the models of the tiles being
// built" instead of "every model the chain has ever built".
static void ReleaseChainModel(int32 id) {
  CStreaming::DecrementRef(id);
  CStreaming::SetModelIsDeletable(id);
}

static void ForgetRequest(int32 id) {
  for (size_t i = 0; i < s_requested.size(); i++)
    if (s_requested[i].id == id) {
      s_requested[i] = s_requested.back();
      s_requested.pop_back();
      return;
    }
}

static bool Requested(int32 id) {
  for (size_t i = 0; i < s_requested.size(); i++)
    if (s_requested[i].id == id)
      return true;
  return false;
}

// A tile needs the model *and* its texture dictionary: the colour of every
// surface is read from its texture, and a model can be streamed without it.
//
// The request is a priority one, because an ordinary request queues the far
// scenery behind everything the player is standing next to and it never
// arrives: the tile then builds without it and the far field is a handful of
// triangles per tile. Priority pins the model in the streamer's memory (see
// CStreaming::Update), which is the price of the chain having the geometry at
// all, so the number of requests in flight is capped: the models a tile needs
// are asked for while that tile is being built and no more.
static void RequestBlockModel(int32 id) {
  if (Requested(id) || (int)s_requested.size() >= MAX_CHAIN_REQUESTS)
    return;
  ChainRequest req;
  req.id = id;
  req.since = NowMs();
  s_requested.push_back(req);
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

// The size rule, with no opinion about the mode: a map building big enough to
// be seen at the switch distance. The instance walk and the boot capture share
// it so the two can never disagree about which models the chain stands in for.
static bool EligibleSize(CSimpleModelInfo *mi) {
  if (mi == nil || !mi->IsBuilding())
    return false;
  // The authored stand-ins are not drawn in this mode; nothing to build.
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

bool Eligible(CSimpleModelInfo *mi) {
  if (!Generated())
    return false;
  return EligibleSize(mi);
}

/*
 * The boot capture of the map's collision.
 */

static void FreeSilhouettes(void) {
  s_sil.clear();
  s_silBoxes.clear();
  s_silSpheres.clear();
  s_silVertices.clear();
  s_silTris.clear();
  s_silByModel.clear();
  s_silBytes = 0;
  s_silCaptured = false;
  SilhouetteBytes = 0;
  s_waterCells.clear();
  s_waterLevels.clear();
  s_water = ColWaterMask();
  s_waterCaptured = false;
}

static void ShrinkSilhouettes(void) {
  std::vector<ColSilBox>(s_silBoxes).swap(s_silBoxes);
  std::vector<ColSilSphere>(s_silSpheres).swap(s_silSpheres);
  std::vector<ColSilVertex>(s_silVertices).swap(s_silVertices);
  std::vector<ColSilTri>(s_silTris).swap(s_silTris);
  std::vector<SilRecord>(s_sil).swap(s_sil);
}

void CaptureBootSilhouettes(void) {
  FreeSilhouettes();

  // The generated chain can be switched on at any time (the mode is live), and
  // after the eviction there is nothing left to copy from, so the table is
  // taken whenever the chain itself is enabled, not only when it is drawing
  // right now. With [Lod] Enabled = 0 nothing is ever built and nothing is
  // captured.
  if (!Enabled) {
    LOGD(LOGCAT_LOD, "lod: boot silhouettes not captured, the generated chain is off\n");
    return;
  }

  float start = NowMs();
  int missing = 0, noColModel = 0;
  int estimated = 0;
  int surfaceTally[256];

  s_silByModel.assign(MODELINFOSIZE, -1);

  for (int id = 0; id < MODELINFOSIZE; id++) {
    CBaseModelInfo *base = CModelInfo::GetModelInfo(id);
    if (base == nil || !base->IsSimple())
      continue;
    CSimpleModelInfo *mi = (CSimpleModelInfo *)base;
    if (!EligibleSize(mi))
      continue;

    CColModel *col = mi->GetColModel();
    int numBoxes = col != nil ? col->numBoxes : 0;
    int numSpheres = col != nil ? col->numSpheres : 0;
    int numTris = col != nil && col->vertices != nil && col->triangles != nil
                      ? col->numTriangles
                      : 0;
    bool hasVolumes = col != nil && (numBoxes > 0 || numSpheres > 0 || numTris > 0);
    if (!hasVolumes) {
      missing++;
      if (col == nil)
        noColModel++;
    }

    SilRecord rec;
    rec.model = id;
    rec.firstBox = (uint32)s_silBoxes.size();
    rec.numBoxes = 0;
    rec.firstSphere = (uint32)s_silSpheres.size();
    rec.numSpheres = 0;
    rec.firstVertex = (uint32)s_silVertices.size();
    rec.numVertices = 0;
    rec.firstTriangle = (uint32)s_silTris.size();
    rec.numTriangles = 0;
    rec.colSlot = col != nil ? (int32)col->level : -1;
    rec.hasVolumes = hasVolumes ? 1 : 0;
    rec.dominantSurface = SURFACE_DEFAULT;

    // The bounds outlive the volumes, so they are read from the model itself
    // and not from what was copied: a model whose .col is gone still has the
    // box the engine kept, and one that never had collision keeps the sphere of
    // its own geometry.
    if (col != nil) {
      rec.bmin = col->boundingBox.min;
      rec.bmax = col->boundingBox.max;
      rec.radius = col->boundingSphere.radius;
    } else {
      RwSphere *sphere = mi->m_atomics[0] != nil
                             ? RpAtomicGetBoundingSphere(mi->m_atomics[0])
                             : nil;
      if (sphere != nil) {
        CVector centre(sphere->center.x, sphere->center.y, sphere->center.z);
        CVector reach(sphere->radius, sphere->radius, sphere->radius);
        rec.bmin = centre - reach;
        rec.bmax = centre + reach;
        rec.radius = sphere->radius;
      } else {
        rec.bmin = CVector(0.0f, 0.0f, 0.0f);
        rec.bmax = CVector(0.0f, 0.0f, 0.0f);
        rec.radius = 0.0f;
      }
    }

    // A model whose collision volumes were already gone keeps only the box the
    // engine cached on the CColModel header, and for a lot of Vice City's
    // downtown that box is flat - the plate of a facade rather than the building
    // behind it. A flat stand-in is exactly what makes a skyline disappear, so a
    // box that has no height next to its width gets one from the model's own
    // bounding sphere. It is an estimate and it is marked as one (`hasVolumes`
    // stays 0), but a cube is the right kind of crude: the alternative is a
    // plate.
    if (!hasVolumes) {
      float spanX = rec.bmax.x - rec.bmin.x;
      float spanY = rec.bmax.y - rec.bmin.y;
      float spanZ = rec.bmax.z - rec.bmin.z;
      float wide = spanX > spanY ? spanX : spanY;
      if (spanZ < wide * 0.5f) {
        CVector centre(-1e30f, -1e30f, -1e30f);
        float reach = 0.0f;
        RwSphere *atomicSphere = mi->m_atomics[0] != nil
                                    ? RpAtomicGetBoundingSphere(mi->m_atomics[0])
                                    : nil;
        if (atomicSphere != nil && atomicSphere->radius > 1.0f) {
          centre = CVector(atomicSphere->center.x, atomicSphere->center.y,
                           atomicSphere->center.z);
          reach = atomicSphere->radius;
        } else if (col != nil && col->boundingSphere.radius > 1.0f) {
          centre = col->boundingSphere.center;
          reach = col->boundingSphere.radius;
        }
        if (reach > 1.0f) {
          rec.bmin = centre - CVector(reach, reach, reach);
          rec.bmax = centre + CVector(reach, reach, reach);
          rec.radius = reach;
          estimated++;
        }
      }
    }

    // The tally the dominant surface comes from. The pieces are counted, not
    // their area: a model is mostly the material of the pieces it is made of.
    for (int s = 0; s < 256; s++)
      surfaceTally[s] = 0;

    for (int i = 0; i < numBoxes; i++) {
      const CColBox &b = col->boxes[i];
      ColSilBox out;
      out.min[0] = b.min.x;
      out.min[1] = b.min.y;
      out.min[2] = b.min.z;
      out.max[0] = b.max.x;
      out.max[1] = b.max.y;
      out.max[2] = b.max.z;
      out.surface = b.surface;
      out.piece = b.piece;
      out.pad[0] = out.pad[1] = 0;
      s_silBoxes.push_back(out);
      surfaceTally[b.surface]++;
    }
    rec.numBoxes = (uint32)s_silBoxes.size() - rec.firstBox;

    for (int i = 0; i < numSpheres; i++) {
      const CColSphere &s = col->spheres[i];
      ColSilSphere out;
      out.center[0] = s.center.x;
      out.center[1] = s.center.y;
      out.center[2] = s.center.z;
      out.radius = s.radius;
      out.surface = s.surface;
      out.pad[0] = out.pad[1] = out.pad[2] = 0;
      s_silSpheres.push_back(out);
      surfaceTally[s.surface]++;
    }
    rec.numSpheres = (uint32)s_silSpheres.size() - rec.firstSphere;

    // The vertices are decompressed here, once: a tile build transforms them
    // with a matrix and would otherwise pay for the unpacking on every tile
    // that touches the model.
    if (numTris > 0) {
      uint32 numVerts = 0;
      for (int i = 0; i < numTris; i++) {
        const CColTriangle &t = col->triangles[i];
        if (t.a > numVerts)
          numVerts = t.a;
        if (t.b > numVerts)
          numVerts = t.b;
        if (t.c > numVerts)
          numVerts = t.c;
      }
      numVerts++;

      for (uint32 i = 0; i < numVerts; i++) {
        CVector p = col->vertices[i].Get();
        ColSilVertex out;
        out.x = p.x;
        out.y = p.y;
        out.z = p.z;
        s_silVertices.push_back(out);
      }
      rec.numVertices = (uint32)s_silVertices.size() - rec.firstVertex;

      for (int i = 0; i < numTris; i++) {
        const CColTriangle &t = col->triangles[i];
        ColSilTri out;
        out.v[0] = t.a;
        out.v[1] = t.b;
        out.v[2] = t.c;
        out.surface = t.surface;
        out.pad = 0;
        s_silTris.push_back(out);
        surfaceTally[t.surface]++;
      }
      rec.numTriangles = (uint32)s_silTris.size() - rec.firstTriangle;
    }

    int best = -1;
    for (int s = 0; s < 256; s++)
      if (surfaceTally[s] > best) {
        best = surfaceTally[s];
        rec.dominantSurface = (uint8)s;
      }
    if (best <= 0)
      rec.dominantSurface = SURFACE_DEFAULT;

    s_silByModel[id] = (int32)s_sil.size();
    s_sil.push_back(rec);
  }

  ShrinkSilhouettes();

  s_silBytes = s_sil.size() * sizeof(SilRecord) + s_silBoxes.size() * sizeof(ColSilBox) +
               s_silSpheres.size() * sizeof(ColSilSphere) +
               s_silVertices.size() * sizeof(ColSilVertex) +
               s_silTris.size() * sizeof(ColSilTri) +
               s_silByModel.size() * sizeof(int32);
  SilhouetteBytes = (long long)s_silBytes;
  s_silCaptured = true;

  LOGD(LOGCAT_LOD,
       "lod: captured %d collision silhouettes (%d boxes, %d spheres, %d col tris, "
       "%d vertices, %d eligible models with no collision, %d of those with no col "
       "model, %d given a height from their bounding sphere, %d KB) in %.0f ms, "
       "before the col slots are evicted\n",
       (int)s_sil.size(), (int)s_silBoxes.size(), (int)s_silSpheres.size(),
       (int)s_silTris.size(), (int)s_silVertices.size(), missing, noColModel,
       estimated, (int)(s_silBytes / 1024), NowMs() - start);
}

void CaptureBootWaterMask(void) {
  s_waterCells.clear();
  s_waterLevels.clear();
  s_water = ColWaterMask();
  s_waterCaptured = false;

  if (!Enabled) {
    LOGD(LOGCAT_LOD, "lod: water mask not captured, the generated chain is off\n");
    return;
  }

  float start = NowMs();
  int32 width = CWaterLevel::ms_nWaterMaskWidth;
  int32 height = CWaterLevel::ms_nWaterMaskHeight;
  if (CWaterLevel::ms_pWaterMask == nil || width <= 0 || height <= 0) {
    LOGD(LOGCAT_LOD, "lod: no water mask to capture, the coast cannot be clipped\n");
    return;
  }

  int32 numLevels = CWaterLevel::ms_nNoOfWaterLevels;
  if (numLevels < 1)
    numLevels = 1;
  if (numLevels > (int32)ARRAY_SIZE(CWaterLevel::ms_aWaterZs))
    numLevels = (int32)ARRAY_SIZE(CWaterLevel::ms_aWaterZs);
  s_waterLevels.assign(CWaterLevel::ms_aWaterZs,
                       CWaterLevel::ms_aWaterZs + numLevels);

  // Every cell is resolved here, through the same lookup the water code uses:
  // a gap inside the raster belongs to the nearest picture, and a cell outside
  // it is open sea. That is the difference between a cell that says "land" and
  // a cell that says "water at this height", which is what a floor clip needs.
  s_waterCells.resize((size_t)width * height);
  int32 land = 0;
  for (int32 mx = 0; mx < width; mx++)
    for (int32 my = 0; my < height; my++) {
      int8 cell = CWaterLevel::GetBlock(CWaterLevel::ms_nWaterMaskX0 + mx,
                                        CWaterLevel::ms_nWaterMaskY0 + my);
      if (cell < 0)
        cell = NO_WATER;
      else if (cell >= numLevels)
        cell = (int8)(numLevels - 1);
      s_waterCells[(size_t)mx * height + my] = cell;
      if (cell == NO_WATER)
        land++;
    }

  s_water.cells = s_waterCells.data();
  s_water.width = width;
  s_water.height = height;
  s_water.x0 = CWaterLevel::ms_nWaterMaskX0;
  s_water.y0 = CWaterLevel::ms_nWaterMaskY0;
  s_water.levels = s_waterLevels.data();
  s_water.numLevels = numLevels;
  s_water.openSeaZ = CWaterLevel::ms_aWaterZs[CWaterLevel::ms_nOpenSeaLevel];
  s_water.cellSize = (float)SMALL_SECTOR_SIZE;
  s_water.worldX0 = WATER_START_X + s_water.x0 * s_water.cellSize - WATER_X_OFFSET;
  s_water.worldY0 = WATER_START_Y + s_water.y0 * s_water.cellSize;
  s_waterCaptured = true;

  LOGD(LOGCAT_LOD,
       "lod: captured the water mask %dx%d at cell (%d,%d), %.0f m per cell, world "
       "%.0f,%.0f, %d levels, sea %.1f m, %d of %d cells land, %d KB, in %.0f ms\n",
       (int)width, (int)height, (int)s_water.x0, (int)s_water.y0,
       (double)s_water.cellSize, (double)s_water.worldX0, (double)s_water.worldY0,
       (int)numLevels, (double)s_water.openSeaZ, (int)land, (int)(width * height),
       (int)((s_waterCells.size() * sizeof(int8) +
              s_waterLevels.size() * sizeof(float)) /
             1024),
       NowMs() - start);
}

int CapturedSilhouettes(void) { return (int)s_sil.size(); }

bool SilhouetteOf(int32 model, ColSilhouette *out) {
  if (out == nil || model < 0 || model >= (int)s_silByModel.size())
    return false;
  int32 index = s_silByModel[model];
  if (index < 0)
    return false;

  const SilRecord &rec = s_sil[index];
  out->boxes = rec.numBoxes > 0 ? &s_silBoxes[rec.firstBox] : nil;
  out->numBoxes = rec.numBoxes;
  out->spheres = rec.numSpheres > 0 ? &s_silSpheres[rec.firstSphere] : nil;
  out->numSpheres = rec.numSpheres;
  out->vertices = rec.numVertices > 0 ? &s_silVertices[rec.firstVertex] : nil;
  out->numVertices = rec.numVertices;
  out->triangles = rec.numTriangles > 0 ? &s_silTris[rec.firstTriangle] : nil;
  out->numTriangles = rec.numTriangles;
  out->bmin[0] = rec.bmin.x;
  out->bmin[1] = rec.bmin.y;
  out->bmin[2] = rec.bmin.z;
  out->bmax[0] = rec.bmax.x;
  out->bmax[1] = rec.bmax.y;
  out->bmax[2] = rec.bmax.z;
  out->radius = rec.radius;
  out->dominantSurface = rec.dominantSurface;
  out->hasVolumes = rec.hasVolumes;
  out->colSlot = rec.colSlot;
  return true;
}

// A coarse picture of the water raster: one character per 4x4 cells, '#' when
// any of them is land. The whole table is 128x128 cells, so this is 32x32 and
// fits a log without wrapping.
void DumpWaterMap(void) {
  if (!s_waterCaptured) {
    LOGD(LOGCAT_LOD, "lod: the water mask has not been captured\n");
    return;
  }
  LOGD(LOGCAT_LOD, "lod: water raster %dx%d at cell %d,%d, %.0f m per cell\n",
       (int)s_water.width, (int)s_water.height, (int)s_water.x0, (int)s_water.y0,
       (double)s_water.cellSize);
  for (int by = 0; by < s_water.height; by += 4) {
    char row[64];
    int at = 0;
    for (int bx = 0; bx < s_water.width && at < (int)sizeof(row) - 1; bx += 4) {
      bool land = false;
      for (int y = by; y < by + 4 && y < s_water.height && !land; y++)
        for (int x = bx; x < bx + 4 && x < s_water.width && !land; x++)
          land = s_water.cells[(size_t)x * s_water.height + y] == NO_WATER;
      row[at++] = land ? '#' : '~';
    }
    row[at] = '\0';
    LOGD(LOGCAT_LOD, "lod:   y cell %3d: %s\n", by, row);
  }
}

bool WaterMaskOf(ColWaterMask *out) {
  if (out == nil || !s_waterCaptured)
    return false;
  *out = s_water;
  return true;
}

// Where a screen pixel lands on the ground plane, so a hole in the picture can
// be named as a tile instead of guessed at.
void ScreenToGround(float px, float py) {
  CMatrix &m = TheCamera.GetMatrix();
  CVector fwd = m.GetForward();
  CVector right = m.GetRight();
  CVector up = m.GetUp();
  float tanY = tanf(DEGTORAD(CDraw::GetFOV()) * 0.5f);
  float aspect = (float)SCREEN_WIDTH / (float)SCREEN_HEIGHT;
  float nx = (2.0f * px / (float)SCREEN_WIDTH - 1.0f) * tanY * aspect;
  float ny = (1.0f - 2.0f * py / (float)SCREEN_HEIGHT) * tanY;
  CVector dir = fwd + right * nx + up * ny;
  CVector cam = m.GetPosition();
  float t = (dir.z < -1e-6f) ? (-cam.z / dir.z) : 0.0f;
  CVector hit = cam + dir * t;
  LOGD(LOGCAT_LOD,
       "lod: screen %.0f,%.0f is ground %.0f,%.0f (%.0f m away), tile %d,%d\\n",
       (double)px, (double)py, (double)hit.x, (double)hit.y, (double)t,
       (int)floorf(hit.x / BLOCK_SIZE), (int)floorf(hit.y / BLOCK_SIZE));
}

// One tile's instances and what the chain has for each of them: the answer to
// "this tile has 4000 triangles and no skyline, so where did the towers go".
void DumpTileInfo(float x, float y) {
  int bx = (int)floorf(x / BLOCK_SIZE);
  int by = (int)floorf(y / BLOCK_SIZE);
  if (!SlotInRange(bx, by)) {
    LOGD(LOGCAT_LOD, "lod: tile %.0f,%.0f is outside the map grid\n", x / BLOCK_SIZE,
         y / BLOCK_SIZE);
    return;
  }
  int slot = SlotIndex(bx, by);
  const std::vector<int32> &insts = s_tileInstances[slot];
  LOGD(LOGCAT_LOD, "lod: tile %d,%d holds %d instances\n", bx, by, (int)insts.size());
  int withSource = 0, silhouetteOnly = 0, nothing = 0, standIns = 0, district = 0;
  for (size_t k = 0; k < insts.size() && k < 64; k++) {
    const Instance &inst = s_instances[insts[k]];
    CBaseModelInfo *base = CModelInfo::GetModelInfo(inst.model);
    const char *name = base != nil ? base->GetModelName() : "?";
    LodGen::ColSilhouette sil;
    bool haveSil = SilhouetteOf(inst.model, &sil);
    uint8 state = inst.model < (int)s_rustProxy.size() ? s_rustProxy[inst.model]
                                                       : (uint8)RUST_PROXY_NONE;
    bool lodModel = base != nil && base->IsSimple() &&
                    ((CSimpleModelInfo *)base)->m_isLodModel;
    if (lodModel)
      standIns++;
    if (state == RUST_PROXY_SENT)
      withSource++;
    else if (haveSil)
      silhouetteOnly++;
    else
      nothing++;
    // A collision box wider than the slab threshold is a district: it covers
    // ground, it does not describe a building.
    float spanX = haveSil ? sil.bmax[0] - sil.bmin[0] : 0.0f;
    float spanY = haveSil ? sil.bmax[1] - sil.bmin[1] : 0.0f;
    if (haveSil && (spanX > 200.0f || spanY > 200.0f))
      district++;
    LOGD(LOGCAT_LOD,
         "lod:   %2d model %4d %-20s: source %d, silhouette %d (%u boxes, %u tris, "
         "span %.0fx%.0f m, radius %.1f), authored stand-in %d, clip %d\n",
         (int)k, (int)inst.model, name, state == RUST_PROXY_SENT ? 1 : 0,
         haveSil ? 1 : 0, haveSil ? sil.numBoxes : 0u,
         haveSil ? sil.numTriangles : 0u, (double)spanX, (double)spanY,
         haveSil ? (double)sil.radius : 0.0, lodModel ? 1 : 0, inst.clip ? 1 : 0);
    if (haveSil)
      LOGD(LOGCAT_LOD, "lod:      z span %.1f..%.1f m (%s)\n", (double)sil.bmin[2],
           (double)sil.bmax[2], sil.hasVolumes ? "collision volumes" : "estimated");
  }
  LOGD(LOGCAT_LOD,
       "lod: tile %d,%d: %d with a DFF source, %d silhouette only, %d with nothing, "
       "%d authored stand-ins, %d district-sized\n",
       bx, by, withSource, silhouetteOnly, nothing, standIns, district);

  // DIAGNOSTIC (temporary): what each level of this tile is doing right now - a
  // tile that is drawn is not the same as a tile that is built, and a hole is
  // whichever of the two is missing.
  uint32 frame = CTimer::GetRenderFrameCounter();
  for (int level = 0; level < LEVELS; level++) {
    const Batch &b = s_batches[level][slot];
    LOGD(LOGCAT_LOD,
         "lod: tile %d,%d L%d: state %d drawable %d parts %d tris %d "
         "floorOnly %d stage %d, built for %.0f %.0f, drawn %d frames ago\n",
         bx, by, level, (int)b.state, BatchDrawable(b) ? 1 : 0, (int)b.draws,
         (int)b.tris, (int)b.floorOnly, (int)b.stage, (double)b.builtFor.x,
         (double)b.builtFor.y, (int)(frame - b.drawnFrame));
  }
  if (s_cover.size() > (size_t)slot)
    LOGD(LOGCAT_LOD, "lod: tile %d,%d cover: state %d atomic %d\n", bx, by,
         (int)s_cover[slot].state, s_cover[slot].atomic != nil ? 1 : 0);
}


void DumpWater(float x, float y) {
  if (!s_waterCaptured) {
    LOGD(LOGCAT_LOD, "lod: the water mask has not been captured\n");
    return;
  }
  int32 cx = (int32)floorf((x + WATER_X_OFFSET - WATER_START_X) /
                           (float)SMALL_SECTOR_SIZE);
  int32 cy = (int32)floorf((y - WATER_START_Y) / (float)SMALL_SECTOR_SIZE);
  int32 mx = cx - s_water.x0;
  int32 my = cy - s_water.y0;
  int8 stored = -1;
  if (mx >= 0 && mx < s_water.width && my >= 0 && my < s_water.height)
    stored = s_water.cells[(size_t)mx * s_water.height + my];
  int8 live = CWaterLevel::GetBlock(cx, cy);
  int8 raw = 0;
  if (CWaterLevel::ms_pWaterMask != nil &&
      (uint32)mx < (uint32)CWaterLevel::ms_nWaterMaskWidth &&
      (uint32)my < (uint32)CWaterLevel::ms_nWaterMaskHeight)
    raw = CWaterLevel::ms_pWaterMask[(size_t)mx * CWaterLevel::ms_nWaterMaskHeight +
                                     my];
  LOGD(LOGCAT_LOD,
       "lod: water at %.0f,%.0f is cell %d,%d (raster %d,%d): raw %d%s, stored "
       "%d, engine %d, %s\n",
       (double)x, (double)y, (int)cx, (int)cy, (int)mx, (int)my, (int)raw,
       raw == MASK_GAP ? " (a gap: no water picture covers it)" : "",
       (int)stored, (int)live, stored == NO_WATER ? "land" : "water");

  // The 8x8 sub-cells of the 250 m tile the point is in, as the floor reads
  // them: '#' land (a floor is emitted), '~' water (none).
  int bx = (int)floorf(x / BLOCK_SIZE);
  int by = (int)floorf(y / BLOCK_SIZE);
  const float step = BLOCK_SIZE / 8.0f;
  char row[16];
  for (int iy = 0; iy < 8; iy++) {
    for (int ix = 0; ix < 8; ix++) {
      float wx = (float)bx * BLOCK_SIZE + ((float)ix + 0.5f) * step;
      float wy = (float)by * BLOCK_SIZE + ((float)iy + 0.5f) * step;
      int32 sx = (int32)floorf((wx + WATER_X_OFFSET - WATER_START_X) /
                               (float)SMALL_SECTOR_SIZE) -
                  s_water.x0;
      int32 sy = (int32)floorf((wy - WATER_START_Y) / (float)SMALL_SECTOR_SIZE) -
                  s_water.y0;
      bool land = true;
      if (sx >= 0 && sx < s_water.width && sy >= 0 && sy < s_water.height)
        land = s_water.cells[(size_t)sx * s_water.height + sy] == NO_WATER;
      row[ix] = land ? '#' : '~';
      if (ix == 0 || ix == 7) {
        LOGD(LOGCAT_LOD,
             "lod:   tile %d,%d sub %d,%d: cell %d,%d value %d (%s), sea %.1f m\n",
             bx, by, ix, iy, (int)sx + s_water.x0, (int)sy + s_water.y0,
             (int)(land ? -128 : 0),
             land ? "land: a floor is emitted"
                  : "water: no floor, the sea is drawn",
             (double)s_water.openSeaZ);
      }
    }
    row[8] = '\0';
    LOGD(LOGCAT_LOD, "lod:   tile %d,%d sub-row %d: %s\n", bx, by, iy, row);
  }
}

void DumpSilhouette(int32 model) {
  if (model < 0) {
    // No model named: the state of the table, and the biggest thing in it, so
    // a test has an id to ask about without knowing the map's numbering.
    if (!s_silCaptured) {
      LOGD(LOGCAT_LOD, "lod: the boot capture has not run, so there is no "
                       "silhouette to print\n");
      return;
    }
    int32 biggest = -1;
    uint32 most = 0;
    for (size_t i = 0; i < s_sil.size(); i++)
      if (s_sil[i].numTriangles > most) {
        most = s_sil[i].numTriangles;
        biggest = s_sil[i].model;
      }
    ColWaterMask water;
    bool haveWater = WaterMaskOf(&water);
    LOGD(LOGCAT_LOD,
         "lod: %d silhouettes captured, %.0f KB, water mask %s (%dx%d cells), the "
         "largest is model %d\n",
         (int)s_sil.size(), (double)s_silBytes / 1024.0,
         haveWater ? "captured" : "not captured", haveWater ? water.width : 0,
         haveWater ? water.height : 0, (int)biggest);
    if (biggest >= 0)
      DumpSilhouette(biggest);

    // One the engine still has its own collision mesh for right now, from a
    // real .col file and not the generic slot: ask about that model, teleport,
    // ask again, and the difference is the eviction the boot capture is there
    // to survive. The biggest one, because a big building's numbers are worth
    // reading and a yacht's are kept in memory wherever the player goes.
    int32 resident = -1;
    int32 mostLive = 0;
    for (size_t i = 0; i < s_sil.size(); i++) {
      CBaseModelInfo *base = CModelInfo::GetModelInfo(s_sil[i].model);
      CColModel *col = base != nil ? base->GetColModel() : nil;
      if (col == nil || col->level <= 0 || col->numTriangles <= 0)
        continue;
      if (col->numTriangles > mostLive) {
        mostLive = col->numTriangles;
        resident = s_sil[i].model;
      }
    }
    if (resident >= 0)
      LOGD(LOGCAT_LOD,
           "lod: model %d is the biggest silhouette the engine still has its own "
           "collision mesh for; ask about it before and after a teleport to watch "
           "the slot go\n",
           (int)resident);
    else
      LOGD(LOGCAT_LOD, "lod: no captured model still has its own collision mesh: "
                       "every .col slot outside the generic one is evicted\n");
    return;
  }

  CBaseModelInfo *base =
      model >= 0 && model < MODELINFOSIZE ? CModelInfo::GetModelInfo(model) : nil;
  const char *name = base != nil ? base->GetModelName() : "?";

  // What the engine still has of it, which is the thing that goes away.
  int liveBoxes = 0, liveTris = 0, liveSlot = -1;
  if (base != nil) {
    CColModel *col = base->GetColModel();
    if (col != nil) {
      liveBoxes = col->numBoxes;
      liveTris = col->numTriangles;
      liveSlot = (int32)col->level;
    }
  }

  if (!s_silCaptured) {
    LOGD(LOGCAT_LOD,
         "lod: no silhouettes were captured, so model %d (%s) has none: the boot "
         "capture did not run, or [Lod] Enabled was off at level load\n",
         (int)model, name);
    return;
  }

  ColSilhouette sil;
  if (!SilhouetteOf(model, &sil)) {
    LOGD(LOGCAT_LOD,
         "lod: model %d (%s) is not in the boot capture: %s; the engine has %d boxes "
         "and %d triangles left of it (col slot %d)\n",
         (int)model, name,
         base != nil && base->IsSimple() && EligibleSize((CSimpleModelInfo *)base)
             ? "it is eligible, so the level changed after the capture"
             : "it is not a building of at least 10 m radius",
         liveBoxes, liveTris, (int)liveSlot);
    return;
  }

  LOGD(LOGCAT_LOD,
       "lod: model %d (%s) was captured: %.1f,%.1f,%.1f to %.1f,%.1f,%.1f, radius "
       "%.1f, %u boxes, %u spheres, %u vertices, %u triangles, dominant surface "
       "%u, from col slot %d, %s\n",
       (int)model, name, (double)sil.bmin[0], (double)sil.bmin[1],
       (double)sil.bmin[2], (double)sil.bmax[0], (double)sil.bmax[1],
       (double)sil.bmax[2], (double)sil.radius, sil.numBoxes, sil.numSpheres,
       sil.numVertices, sil.numTriangles, (unsigned)sil.dominantSurface,
       (int)sil.colSlot,
       sil.hasVolumes ? "with collision volumes" : "with no collision volumes");
  LOGD(LOGCAT_LOD,
       "lod:   the engine has %d boxes and %d triangles of it right now (col slot "
       "%d), %s; the capture is what a tile is built from, so it does not matter\n",
       liveBoxes, liveTris, (int)liveSlot,
       liveBoxes == 0 && liveTris == 0 ? "those are gone" : "those are still resident");
}

static void FreeLevelProxies(int level) {
  if (level < 0 || level >= LEVELS)
    return;
  for (size_t i = 0; i < s_proxy[level].size(); i++)
    s_proxy[level][i] = ProxyEntry();
}

// The same, in slices, for the idle path: a proxy holds a clustered mesh, and
// letting go of a thousand of them at once is a frame of its own (they are
// freed one allocation at a time by the engine's allocator).
static void FreeProxiesSlice(int level, int count) {
  if (level < 0 || level >= LEVELS)
    return;
  int done = 0;
  while (s_proxyCursor[level] < (int)s_proxy[level].size() && done < count) {
    s_proxy[level][s_proxyCursor[level]] = ProxyEntry();
    s_proxyCursor[level]++;
    done++;
  }
  if (s_proxyCursor[level] >= (int)s_proxy[level].size())
    s_proxyCursor[level] = 0;
}

// The model's stand-in at this level, or nil when it is not ready yet. The disk
// read and the clustering are handed to a worker; the source copy and the
// texture copies stay on this thread and are budgeted per frame.
static std::shared_ptr<const MeshData> ProxyFor(int level, int32 model) {
  if (level < 0 || level >= LEVELS || model < 0 ||
      model >= (int)s_proxy[level].size())
    return nil;
  ProxyEntry &entry = s_proxy[level][model];
  if (entry.state == PROXY_READY)
    return entry.mesh;
  if (entry.state == PROXY_GAVEUP || entry.state == PROXY_QUEUED ||
      entry.state == PROXY_CACHE)
    return nil;

  CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(model);
  if (mi == nil || !mi->IsSimple()) {
    entry.state = PROXY_GAVEUP;
    return nil;
  }
  if (!CStreaming::HasModelLoaded(model)) {
    if (s_requests < MAX_PROXY_REQUESTS_PER_TICK) {
      RequestBlockModel(model);
      s_requests++;
    }
    return nil;
  }

  // A textured level bakes from the texture's pixels; the others only need its
  // average colour. Asking for the cheap one first keeps a whole city of
  // pixel copies out of memory (and out of the device locks that make them).
  bool needPixels = AtlasSizeOfLevel(level) > 0;

  // The hash of the source geometry and materials is what names the cache entry
  // and tells a stale one from a fresh one; it is computed once per model and
  // level and kept.
  if (!entry.haveHash) {
    SourceStats stats;
    if (!CollectSource(mi, stats)) {
      entry.state = PROXY_GAVEUP;
      return nil;
    }
    entry.hash = LevelHash(stats, Detail[level]);
    entry.haveHash = 1;
    entry.sourceTriangles = (uint32)Min(stats.numTriangles, 0xFFFFFFFFu);
  }
  const char *name = mi->GetModelName();
  uint32 hash = entry.hash;

  // 1. The cache file. It is read on a worker: a few hundred kilobytes from a
  // disk that the streamer is already hammering is a hundred milliseconds, and
  // the main thread cannot spend that.
  if (!entry.cacheTried) {
    entry.cacheTried = 1;
    entry.state = PROXY_CACHE;
    std::string model_name(name);
    uint32 generation = s_generation;
    Submit([model, level, hash, model_name, generation]() {
      ProxyDone done;
      done.model = model;
      done.level = level;
      done.hash = hash;
      done.name = model_name;
      MeshData mesh;
      if (s_generation == generation &&
          ReadCache(model_name.c_str(), level, hash, mesh)) {
        done.mesh = std::make_shared<MeshData>(std::move(mesh));
      } else {
        done.cacheMiss = true; // the source has to be copied on the main thread
      }
      std::lock_guard<std::mutex> lock(s_doneMutex);
      s_proxyDone.push_back(done);
    });
    return nil;
  }

  // 2. The source itself: copied on this thread, clustered on a worker.
  if (s_snapshots >= MAX_FRAME_SNAPSHOTS)
    return nil;
  // Reading the model needs its dictionary: the averages and the alpha are
  // computed from the texels. A level that carries an atlas needed it already;
  // one that does not needs it here, once, because the numbers are then written
  // to the cache file and never read out of a texture again.
  if (!HasTxdForModel(model)) {
    if (s_requests < MAX_PROXY_REQUESTS_PER_TICK) {
      RequestBlockModel(model);
      s_requests++;
    }
    return nil;
  }
  // Copying a texture out of the device means locking its raster and filtering
  // it down, which is the most expensive thing left on this thread. One new
  // texture per frame is the budget: a model that needs more is copied a frame
  // later, and until then its tile waits.
  if (s_texturesThisFrame > 0)
    return nil;
  RwTexture *fresh = FirstFreshTexture(mi, needPixels);
  if (fresh != nil) {
    TextureOf(fresh, needPixels);
    s_texturesThisFrame++;
    return nil;
  }
  s_snapshots++;

  std::shared_ptr<MeshData> src = std::make_shared<MeshData>();
  if (!SnapshotModel(mi, *src)) {
    entry.state = PROXY_GAVEUP;
    return nil;
  }
  if (src->pos.size() > 0xFFFF || src->tri.size() > 0xFFFF) {
    entry.state = PROXY_GAVEUP;
    return nil;
  }
  if (!ResolveMaterialTextures(mi, *src, needPixels)) {
    // Out of texture budget for this frame: the copy is done on a later frame
    // and the source is snapshotted again then (the proxies are what make that
    // cheap).
    return nil;
  }

  float detail = Detail[level];
  entry.state = PROXY_QUEUED;
  std::string model_name(name);
  uint32 generation = s_generation;
  Submit([src, level, model, hash, detail, model_name, generation]() {
    if (s_generation != generation)
      return;
    MeshData out;
    ClusterModel(*src, detail, out);
    ProxyDone done;
    done.model = model;
    done.level = level;
    done.hash = hash;
    done.name = model_name;
    // An empty result is a model with no usable stand-in: it is reported so the
    // entry does not wait for a worker that has nothing to give.
    if (!out.tri.empty()) {
      // The cache write is a plain file write and needs nothing from the
      // engine, so it stays off the main thread.
      WriteCache(model_name.c_str(), level, hash, out);
      done.mesh = std::make_shared<MeshData>(std::move(out));
    }
    std::lock_guard<std::mutex> lock(s_doneMutex);
    s_proxyDone.push_back(done);
  });
  return nil;
}

/*
 * The rust backend.
 *
 * A tile is merged by the crate in lodgen/. The C++ side hands it the tile's
 * instances and the level's parameters, and the crate resolves every instance
 * itself: from the model's clustered DFF proxy when it has one, and from the
 * model's boot collision silhouette when it does not. That is the whole point of
 * the split - a chunk is built from all of its placed instances on the frame it
 * is wanted, whether or not the streamer has delivered them, so no chunk can
 * come out as an empty apron.
 */

// Uploads the crate's chart atlas: one contiguous RGBA pyramid, base level
// first, copied into the device raster level by level. The filtering is done.
static RwTexture *UploadRustAtlas(const LodTileOutputView &view) {
  if (view.atlas_base_size < 64 || view.atlas_rgba_mips == nil ||
      view.atlas_total_bytes == 0)
    return nil;
  RwRaster *ras = RwRasterCreate((int32)view.atlas_base_size,
                                 (int32)view.atlas_base_size, 32,
                                 rwRASTERTYPETEXTURE | rwRASTERFORMAT8888 |
                                     rwRASTERFORMATMIPMAP);
  if (ras == nil)
    return nil;

  int levels = ras->getNumLevels();
  LOGD(LOGCAT_LOD,
       "lod: atlas %u px: the raster has %d levels, the crate sent %u in %u bytes\n",
       view.atlas_base_size, levels, view.atlas_mip_count,
       (unsigned)view.atlas_total_bytes);
  const uint8 *src = view.atlas_rgba_mips;
  size_t left = view.atlas_total_bytes;
  uint32 size = view.atlas_base_size;
  for (int i = 0; i < levels && size >= 1; i++) {
    size_t bytes = (size_t)size * size * 4;
    if (bytes > left)
      break;
    uint8 *dst =
        ras->lock(i, rw::Raster::LOCKWRITE | rw::Raster::LOCKNOFETCH);
    if (dst == nil)
      break;
    int stride = ras->stride;
    for (uint32 y = 0; y < size; y++) {
      uint8 *row = dst + (size_t)y * stride;
      const uint8 *in = src + (size_t)y * size * 4;
      for (uint32 x = 0; x < size; x++) {
#ifdef RW_D3D9
        // A8R8G8B8 in memory is B, G, R, A.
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

// Turns one result of the crate into atomics and swaps it in. The parts of the
// old build stay drawn until the new ones exist, so a rebuild never leaves a
// hole in the map - the same contract the C++ merge keeps.
static bool FinishTileRust(Batch &batch, const LodTileOutputView &view) {
  RwTexture *atlas = nil;
  size_t atlasBytes = 0;
  if (view.atlas_base_size > 0) {
    atlasBytes = AtlasEstimate((int)view.atlas_base_size);
    if (s_atlasBytes + atlasBytes > AtlasQuota())
      LOGD(LOGCAT_LOD, "lod: atlases over budget: %.0f of %.0f MB\n",
            (double)(s_atlasBytes + atlasBytes) / (1024.0 * 1024.0),
            (double)AtlasQuota() / (1024.0 * 1024.0));
    atlas = UploadRustAtlas(view);
    if (atlas == nil) {
      LOGD(LOGCAT_LOD, "lod: tile %d,%d L%d: the atlas could not be uploaded, the "
            "tile keeps a flat colour\n",
            view.bx, view.by, view.level + 1);
      atlasBytes = 0;
    }
  }

  Batch::Part fresh[ALPHA_CLASSES][2];
  memset(fresh, 0, sizeof(fresh));
  int made = 0;
  uint32 tris = 0;
  size_t geometryBytes = 0;
  CVector bmin(1e30f, 1e30f, 1e30f), bmax(-1e30f, -1e30f, -1e30f);

  for (int cls = 0; cls < ALPHA_CLASSES; cls++)
    for (int lit = 0; lit < 2; lit++) {
      const LodPartView &part = view.parts[cls][lit];
      if (part.num_vertices == 0 || part.num_triangles == 0 ||
          part.positions == nil || part.triangles == nil)
        continue;

      uint32 flags = rpGEOMETRYNORMALS | rpGEOMETRYPRELIT;
      if (atlas != nil)
        flags |= rpGEOMETRYTEXTURED;
      if (lit)
        flags |= rpGEOMETRYLIGHT;

      RpGeometry *geo =
          RpGeometryCreate((int32)part.num_vertices, (int32)part.num_triangles,
                           flags);
      if (geo == nil)
        continue;
      RpGeometryLock(geo, rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS |
                              rpGEOMETRYLOCKPRELIGHT | rpGEOMETRYLOCKPOLYGONS |
                              rpGEOMETRYLOCKTEXCOORDS);
      RpMorphTarget *morph = RpGeometryGetMorphTarget(geo, 0);
      RwV3d *verts = RpMorphTargetGetVertices(morph);
      RwV3d *normals = RpMorphTargetGetVertexNormals(morph);
      RwRGBA *colours = RpGeometryGetPreLightColors(geo);
      RwTexCoords *uv0 =
          RpGeometryGetVertexTexCoords(geo, rwTEXTURECOORDINATEINDEX0);
      for (uint32 v = 0; v < part.num_vertices; v++) {
        const LodVec3 &p = part.positions[v];
        verts[v].x = p.x;
        verts[v].y = p.y;
        verts[v].z = p.z;
        if (part.normals != nil) {
          normals[v].x = part.normals[v].x;
          normals[v].y = part.normals[v].y;
          normals[v].z = part.normals[v].z;
        } else {
          normals[v].x = normals[v].y = normals[v].z = 0.0f;
        }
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
        if (p.x < bmin.x)
          bmin.x = p.x;
        if (p.y < bmin.y)
          bmin.y = p.y;
        if (p.z < bmin.z)
          bmin.z = p.z;
        if (p.x > bmax.x)
          bmax.x = p.x;
        if (p.y > bmax.y)
          bmax.y = p.y;
        if (p.z > bmax.z)
          bmax.z = p.z;
      }
      // The crate marks its own grid geometry with a sentinel material index:
      // a floor is not a building, and the layer switches have to be able to
      // draw one without the other. Each sentinel that appears becomes a real
      // material of its own, untextured, in a fixed order.
      bool hasFloor = false, hasSea = false;
      for (uint32 t = 0; t < part.num_triangles; t++) {
        if (part.triangles[t].mat == LOD_FLOOR_MAT)
          hasFloor = true;
        else if (part.triangles[t].mat == LOD_SEA_MAT)
          hasSea = true;
      }
      RpTriangle *trisOut = RpGeometryGetTriangles(geo);
      for (uint32 t = 0; t < part.num_triangles; t++) {
        trisOut[t].v[0] = part.triangles[t].v[0];
        trisOut[t].v[1] = part.triangles[t].v[1];
        trisOut[t].v[2] = part.triangles[t].v[2];
        uint16 mat = part.triangles[t].mat;
        trisOut[t].matId =
            mat == LOD_FLOOR_MAT ? LOD_CLASS_FLOOR
            : mat == LOD_SEA_MAT ? LOD_CLASS_SEA
                                 : LOD_CLASS_BUILDINGS;
      }

      // A stand-in box has no UVs of its own - every one of them is (0,0) - so
      // the atlas only gives it whatever single texel sits at the atlas corner:
      // a flat colour from another material's texture, which is how a district
      // of cardboard boxes came out as flat magenta. A part with no real UVs
      // keeps its own vertex colour and takes no atlas at all.
      bool hasUvs = false;
      if (part.uvs != nil) {
        for (uint32 v = 0; v < part.num_vertices && !hasUvs; v++)
          if (part.uvs[v * 2 + 0] != 0.0f || part.uvs[v * 2 + 1] != 0.0f)
            hasUvs = true;
      }
      RpMaterial *mat = RpMaterialCreate();
      if (atlas != nil && hasUvs)
        RpMaterialSetTexture(mat, atlas);
      geo->matList.appendMaterial(mat);
      RpMaterialDestroy(mat);
      // One untextured material for each synthetic class present, in class
      // order, so a mesh's material index is its class.
      if (hasFloor) {
        RpMaterial *floorMat = RpMaterialCreate();
        geo->matList.appendMaterial(floorMat);
        RpMaterialDestroy(floorMat);
      }
      if (hasSea) {
        RpMaterial *seaMat = RpMaterialCreate();
        geo->matList.appendMaterial(seaMat);
        RpMaterialDestroy(seaMat);
      }

      geo->calculateBoundingSphere();
      RpGeometryUnlock(geo);

      RpAtomic *atomic = RpAtomicCreate();
      if (atomic == nil) {
        RpGeometryDestroy(geo);
        continue;
      }
      RpAtomicSetGeometry(atomic, geo, 0);
      // The atomic holds its own reference; ours goes, exactly as the C++ path
      // does it, or every rebuild leaks the geometry and its buffers.
      RpGeometryDestroy(geo);
      RwFrame *frame = RwFrameCreate();
      RwMatrixSetIdentity(RwFrameGetMatrix(frame));
      RwFrameUpdateObjects(frame);
      RpAtomicSetFrame(atomic, frame);
#ifdef EXTENDED_PIPELINES
      CustomPipes::AttachWorldPipe(atomic);
      atomic->getPipeline()->instance(atomic);
#endif
      fresh[cls][lit].atomic = atomic;
      fresh[cls][lit].geometry = geo; // borrowed: the atomic owns it
      fresh[cls][lit].cls = (uint8)cls;
      fresh[cls][lit].lit = (uint8)lit;
      fresh[cls][lit].tris = part.num_triangles;
      s_classBatches[cls]++;
      geometryBytes += (size_t)part.num_vertices * 32 +
                       (size_t)part.num_triangles * 8;
      tris += part.num_triangles;
      made++;
    }

  if (atlas != nil)
    RwTextureDestroy(atlas);
  if (made == 0) {
    if (s_rustEmpty < 12) {
      s_rustEmpty++;
      LOGD(LOGCAT_LOD, "lod: tile %d,%d L%d: the crate built nothing (stage %d, "
            "%u mesh / %u silhouette instances, %u vertices, %u triangles)\n",
            view.bx, view.by, view.level + 1, (int)view.stage,
            view.used_mesh_count, view.used_silhouette_count,
            view.total_vertices, view.total_triangles);
    }
    batch.state = BATCH_GAVEUP;
    return false;
  }

  // A chunk that is still standing on silhouettes is done for as long as its
  // models are not streamed, and is merged again when one of them arrives.
  float rebuild = view.used_silhouette_count > 0 ? 2000.0f : 0.0f;
  InstallTile(batch, fresh, tris, geometryBytes, atlasBytes, bmin, bmax,
              CVector(view.camera.x, view.camera.y, view.camera.z),
              view.floor_only != 0, view.stage, rebuild, view.level, view.bx,
              view.by);
  return true;
}

// Whether a rebuild of this chunk could use a model it does not have yet: one of
// its instances is resident now and has not been handed to the crate. A chunk
// whose models are all silhouettes is left alone instead of being merged again
// every second for the same answer.
static bool RustChunkCanGain(int slot) {
  if (s_rustProxy.empty() || s_instances.empty())
    return false;
  const std::vector<int32> &insts = s_tileInstances[slot];
  for (size_t k = 0; k < insts.size(); k++) {
    int32 model = s_instances[insts[k]].model;
    if (model < 0 || model >= (int)s_rustProxy.size())
      continue;
    uint8 state = s_rustProxy[model];
    if (state == RUST_PROXY_SENT || state == RUST_PROXY_GAVEUP)
      continue;
    if (CStreaming::HasModelLoaded(model))
      return true;
  }
  return false;
}

// Makes sure the crate has something to draw for this instance: the boot
// capture's silhouette when it is usable, and the model's outer box otherwise.
//
// Two kinds of model end up needing the box. One the capture does not know at
// all (a mod model placed after it ran, or one that never had a col file), and
// one it captured with nothing in it - a model with no collision volumes whose
// atomics were not loaded when the capture ran leaves a zero box, and a zero box
// is not geometry. Both would otherwise contribute nothing to their tile, and a
// tile of nothing over water is the void showing through again.
static void EnsureRustStandIn(int32 model, CSimpleModelInfo *mi) {
  LodGen::ColSilhouette known;
  bool captured = LodGen::SilhouetteOf(model, &known);
  if (captured) {
    if (known.numBoxes + known.numSpheres + known.numTriangles > 0)
      return;
    CVector d(known.bmax[0] - known.bmin[0], known.bmax[1] - known.bmin[1],
              known.bmax[2] - known.bmin[2]);
    if (d.Magnitude() >= 1.0f)
      return; // only the outer box survived, and the crate can expand that
  }

  CVector lo(-4.0f, -4.0f, 0.0f), hi(4.0f, 4.0f, 8.0f);
  CColModel *col = mi->GetColModel();
  if (col != nil && (col->boundingBox.max - col->boundingBox.min).Magnitude() > 1.0f) {
    lo = col->boundingBox.min;
    hi = col->boundingBox.max;
  } else if (mi->m_atomics[0] != nil) {
    RwSphere *sphere = RpAtomicGetBoundingSphere(mi->m_atomics[0]);
    if (sphere != nil && sphere->radius > 0.5f) {
      CVector centre(sphere->center.x, sphere->center.y, sphere->center.z);
      CVector reach(sphere->radius, sphere->radius, sphere->radius);
      lo = centre - reach;
      hi = centre + reach;
    }
  }

  LodVec3 bmin, bmax;
  bmin.x = lo.x;
  bmin.y = lo.y;
  bmin.z = lo.z;
  bmax.x = hi.x;
  bmax.y = hi.y;
  bmax.z = hi.z;
  if (LodGenRust::RegisterSilhouette((uint32)model, bmin, bmax))
    s_rustSynthetic++;
}

// Copies one resident model out of RenderWare and hands it to the crate, which
// clusters it for the level a tile later asks for. Returns false when this
// frame's copy budget is spent, so the caller's walk continues next frame.
static bool EnsureRustProxy(int32 model) {
  if (model < 0 || model >= (int)s_rustProxy.size())
    return true;
  uint8 &state = s_rustProxy[model];
  if (state == RUST_PROXY_SENT || state == RUST_PROXY_GAVEUP)
    return true;

  CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(model);
  if (mi == nil || !mi->IsSimple()) {
    state = RUST_PROXY_GAVEUP;
    return true;
  }
  if (state == RUST_PROXY_NONE)
    EnsureRustStandIn(model, mi);

  if (!CStreaming::HasModelLoaded(model)) {
    // Nothing to copy yet: the crate draws the model's silhouette meanwhile.
    if (state == RUST_PROXY_NONE && s_requests < MAX_PROXY_REQUESTS_PER_TICK) {
      RequestBlockModel(model);
      s_requests++;
    }
    state = RUST_PROXY_WAIT;
    return true;
  }

  // A copy costs a device lock per texture and a read of every atomic, so it is
  // budgeted like the C++ path's snapshots are.
  if (s_snapshots >= MAX_FRAME_SNAPSHOTS || s_texturesThisFrame > 0) {
    state = RUST_PROXY_WAIT;
    return false;
  }
  if (!HasTxdForModel(model)) {
    if (s_requests < MAX_PROXY_REQUESTS_PER_TICK) {
      RequestBlockModel(model);
      s_requests++;
    }
    state = RUST_PROXY_WAIT;
    return true;
  }
  RwTexture *fresh = FirstFreshTexture(mi, true);
  if (fresh != nil) {
    // One new texture copy per frame: the lock is the most expensive thing this
    // path does on the main thread.
    TextureOf(fresh, true);
    s_texturesThisFrame++;
    state = RUST_PROXY_WAIT;
    return false;
  }

  s_snapshots++;
  MeshData src;
  if (!SnapshotModel(mi, src) || src.pos.size() > 0xFFFF ||
      src.tri.size() > 0xFFFF) {
    state = RUST_PROXY_GAVEUP;
    return true;
  }

  // The materials as the crate wants them, each with the id of its texture's
  // <=64x64 copy: a textured level bakes its chart from those pixels, and a
  // material without one keeps its average colour.
  std::vector<LodMaterialDesc> mats(src.numMaterials());
  for (int m = 0; m < src.numMaterials(); m++) {
    LodMaterialDesc &out = mats[m];
    memset(&out, 0, sizeof(out));
    out.alpha_class = src.matClass[m];
    out.lit = src.matLit[m];
    out.has_alpha = (size_t)m < src.matHasAlpha.size() ? src.matHasAlpha[m] : 0;
    for (int c = 0; c < 4; c++)
      out.colour_rgba[c] = src.matColour[(size_t)m * 4 + c];
    for (int c = 0; c < 3; c++)
      out.avg_rgb[c] = src.matAvg[(size_t)m * 3 + c];
    if (src.matTexName[m].empty())
      continue;
    RwTexture *tex = FindTexture(mi, src.matTexName[m].c_str());
    if (tex == nil)
      continue;
    strncpy(out.tex_name, tex->name, sizeof(out.tex_name) - 1);
    std::shared_ptr<const TextureData> data = TextureOf(tex, true);
    if (data && data->w > 0)
      out.texture_id = LodGenRust::TextureId(
          tex, tex->name, data->w, data->h, data->hasAlpha, data->average.x,
          data->average.y, data->average.z, data->rgba.data());
  }

  static_assert(sizeof(CVector) == 3 * sizeof(float),
                "a CVector has to be three floats to cross the FFI");
  LodMeshInput input;
  memset(&input, 0, sizeof(input));
  input.bmin.x = src.bmin.x;
  input.bmin.y = src.bmin.y;
  input.bmin.z = src.bmin.z;
  input.bmax.x = src.bmax.x;
  input.bmax.y = src.bmax.y;
  input.bmax.z = src.bmax.z;
  input.avg_prelit.x = src.avgPrelit.x;
  input.avg_prelit.y = src.avgPrelit.y;
  input.avg_prelit.z = src.avgPrelit.z;
  input.positions = (const LodVec3 *)src.pos.data();
  input.normals = src.nrm.size() == src.pos.size()
                      ? (const LodVec3 *)src.nrm.data()
                      : nil;
  input.colours_rgba = src.col.size() == src.pos.size() * 4 ? src.col.data() : nil;
  input.uvs = src.uv.size() == src.pos.size() * 2 ? src.uv.data() : nil;
  input.triangles = (const LodTri *)src.tri.data();
  input.materials = mats.empty() ? nil : mats.data();
  input.num_vertices = (uint32)src.pos.size();
  input.num_triangles = (uint32)src.tri.size();
  input.num_materials = (uint32)mats.size();

  if (!LodGenRust::SubmitModel((uint32)model, mi->GetModelName(), &input,
                               Detail)) {
    state = RUST_PROXY_GAVEUP;
    return true;
  }
  state = RUST_PROXY_SENT;
  // The copy is all the chain needs from this model now: the streamer may take
  // it, and its dictionary, back.
  if (Requested(model)) {
    ReleaseChainModel(model);
    CStreaming::SetModelTxdIsDeletable(model);
    ForgetRequest(model);
  } else {
    CStreaming::SetModelIsDeletable(model);
    CStreaming::SetModelTxdIsDeletable(model);
  }
  return true;
}

static float BlockDistance(int bx, int by, const CVector &cam);

// Does the chain owe this slot a floor? A slot with nothing placed in it is
// open water or bare ground, and it is owed one when it lies inside the water
// raster - that raster is the map. The slots beyond it are open sea the engine's
// own water covers, and floor quads out there would be thousands of quads over
// nothing, taken from the tiles that do have something in them.
static bool TileOwed(int bx, int by, const CVector &camera) {
  if (!SlotInRange(bx, by))
    return false;
  if (s_blockInstances[SlotIndex(bx, by)] > 0)
    return true;
  // Nothing placed in it: open water, and the crate paints it as sea. It is
  // owed a floor out to the distance the sea reads at - four switch distances,
  // the same factor the far clip uses. Beyond that the fog has taken the far
  // field and a whole grid of quads over nothing would only be taken from the
  // tiles that do have something in them.
  return BlockDistance(bx, by, camera) < SwitchDistance() * 4.0f;
}

static bool TryBuildTileRust(int level, int bx, int by, const CVector &camera,
                             float deadline) {
  Batch *batch = FindBatch(level, bx, by);
  if (batch == nil)
    return false;
  int slot = SlotIndex(bx, by);
  if (!TileOwed(bx, by, camera)) {
    batch->state = BATCH_EMPTY;
    return true;
  }
  if (batch->job)
    return false;

  // A chunk that is already built and still standing on silhouettes is merged
  // again only when one of its models has since become resident; otherwise the
  // same answer would be recomputed every second for the whole map.
  if (BatchDrawable(*batch) && batch->stage != LOD_STAGE_MERGED &&
      batch->stage != LOD_STAGE_EMPTY && !RustChunkCanGain(slot)) {
    batch->state = BATCH_BUILT;
    batch->rebuildAt = (uint32)(NowMs() + 2000.0f);
    return false;
  }

  // The walk copies the tile's models that are resident and not yet in the
  // crate, and stops at the frame's budget without losing its place. It never
  // waits: a model that is not there is a silhouette in this build.
  const std::vector<int32> &insts = s_tileInstances[slot];
  while (batch->cursor < (int32)insts.size()) {
    if (NowMs() > deadline)
      return false;
    const Instance &inst = s_instances[insts[batch->cursor]];
    batch->cursor++;
    if (!EnsureRustProxy(inst.model))
      return false;
  }

  static std::vector<LodTileInstance> instances;
  instances.clear();
  instances.reserve(insts.size());
  for (size_t k = 0; k < insts.size(); k++) {
    const Instance &inst = s_instances[insts[k]];
    LodTileInstance out;
    memset(&out, 0, sizeof(out));
    out.model_id = (uint32)inst.model;
    out.right.x = inst.right.x;
    out.right.y = inst.right.y;
    out.right.z = inst.right.z;
    out.forward.x = inst.forward.x;
    out.forward.y = inst.forward.y;
    out.forward.z = inst.forward.z;
    out.up.x = inst.up.x;
    out.up.y = inst.up.y;
    out.up.z = inst.up.z;
    out.pos.x = inst.pos.x;
    out.pos.y = inst.pos.y;
    out.pos.z = inst.pos.z;
    out.clip = inst.clip ? 1 : 0;
    // Sea, seabed and water surfaces do not set the land floor's height or its
    // colour: a seabed's lowest point is metres under the coast and its green is
    // not the colour of the street.
    {
      LodGen::ColSilhouette sil;
      bool water = false;
      const char *name = CModelInfo::GetModelInfo(inst.model) != nil
                             ? CModelInfo::GetModelInfo(inst.model)->GetModelName()
                             : "";
      if (name != nil &&
          (strncmp(name, "cdseabed", 8) == 0 || strstr(name, "seabed") != nil))
        water = true;
      if (!water && SilhouetteOf(inst.model, &sil))
        water = sil.dominantSurface == SURFACE_WATER;
      out.water = water ? 1 : 0;
    }
    instances.push_back(out);
  }

  // The tile can only afford a texture if the budget has room for it: the same
  // decision, from the same numbers, as the C++ path's DispatchTile.
  int atlasSize = AtlasSizeOfLevel(level);
  size_t have = s_atlasBytes - batch->atlasBytes;
  if (atlasSize > 0 && have + AtlasEstimate(atlasSize) > AtlasQuota()) {
    if (s_atlasEvictions < 1 && FreeFarthestAtlas(camera))
      s_atlasEvictions++;
    have = s_atlasBytes - batch->atlasBytes;
    if (have + AtlasEstimate(atlasSize) > AtlasQuota())
      atlasSize = 0;
  }
  float peel = SwitchDistance() - SwitchDistance() * TILE_REBUILD_FRACTION;
  if (peel < 25.0f)
    peel = 25.0f;
  // The peel exists so a coarse stand-in does not lie over the real street the
  // player is standing on. That is a fact about the camera being *near the
  // ground*, not about a radius: from 315 m the real world covers the ground
  // under the player but not a 200 m wedge to the side, and a radius peel then
  // removes exactly the geometry that wedge needs - the hole under the player.
  if (camera.z >= NEAR_GROUND_HEIGHT)
    peel = 0.0f;
  CVector ambient(0.0f, 0.0f, 0.0f);
  if (pAmbient != nil)
    ambient = CVector(pAmbient->color.red, pAmbient->color.green,
                      pAmbient->color.blue);

  LodTileJobDesc job;
  memset(&job, 0, sizeof(job));
  job.generation = s_generation;
  job.level = level;
  job.bx = bx;
  job.by = by;
  // Coarse tiles first: L4 is the layer that makes the whole map exist.
  job.priority = level == LEVEL_L4 ? 0 : 2;
  job.textured = atlasSize > 0 ? 1 : 0;
  job.emit_floor = 1;
  job.atlas_size = atlasSize;
  job.block_size = BLOCK_SIZE;
  job.cell_size = s_cellSize[level];
  job.peel_radius = peel;
  job.inset = InsetShrink();
  job.camera.x = camera.x;
  job.camera.y = camera.y;
  job.camera.z = camera.z;
  job.ambient.x = ambient.x;
  job.ambient.y = ambient.y;
  job.ambient.z = ambient.z;
  job.instances = instances.data();
  job.num_instances = (uint32)instances.size();

  if (LodGenRust::SubmitTile(&job) != LOD_STATUS_OK) {
    if (!batch->warned) {
      batch->warned = 1;
      LOGD(LOGCAT_LOD, "lod: tile %d,%d L%d: the crate refused the job\n", bx, by,
            level + 1);
    }
    batch->state = BATCH_GAVEUP;
    batch->cursor = 0;
    return true;
  }

  batch->job = 1;
  batch->jobFrame = CTimer::GetRenderFrameCounter();
  batch->state = BATCH_WORKING;
  batch->triedFrame = CTimer::GetRenderFrameCounter();
  batch->missing = 0;
  batch->cursor = 0;
  batch->waitSince = 0.0f;
  batch->nextAttempt = 0.0f;
  return true;
}

static void DispatchTile(int level, int bx, int by, std::vector<TileItem> items,
                         const CVector &camera, int missing) {
  Batch *batch = FindBatch(level, bx, by);
  if (batch == nil)
    return;
  CVector origin((float)bx * BLOCK_SIZE, (float)by * BLOCK_SIZE, 0.0f);
  float cell = s_cellSize[level];
  bool box = BoxLevel(level);
  int atlasSize = AtlasSizeOfLevel(level);
  // Whether this tile can afford a texture is decided before the merge, because
  // the vertex colour has to know: with an atlas it carries the lighting alone,
  // without one it carries the albedo too. A tile that does not fit the budget
  // keeps its flat colour and says so.
  size_t have = s_atlasBytes;
  if (batch->atlasBytes > 0)
    have -= batch->atlasBytes; // a rebuild replaces its own atlas
  if (atlasSize > 0 && have + AtlasEstimate(atlasSize) > AtlasQuota()) {
    // No room: make room by dropping the atlas of the farthest tile nobody is
    // drawing. One eviction per frame: freeing a tile means releasing its
    // geometries and a 512x512 device texture, and a burst of those is a frame
    // of its own. A tile near the camera always wins over one left behind.
    if (s_atlasEvictions < 1 && FreeFarthestAtlas(camera))
      s_atlasEvictions++;
    have = s_atlasBytes - (batch->atlasBytes > 0 ? batch->atlasBytes : 0);
    if (have + AtlasEstimate(atlasSize) > AtlasQuota()) {
      atlasSize = 0;
      if (++s_atlasSkips <= 4 || (s_atlasSkips & 63) == 0)
        LOGD(LOGCAT_LOD, "lod: atlas budget spent (%.0f of %.0f MB), tile %d,%d L%d keeps "
              "its flat colour\n",
              (double)have / (1024.0 * 1024.0),
              (double)AtlasQuota() / (1024.0 * 1024.0), bx, by, level + 1);
    }
  }
  bool textured = atlasSize > 0;
  // The fringe that is dropped at build time. See TILE_REBUILD_FRACTION.
  float peel = SwitchDistance() - SwitchDistance() * TILE_REBUILD_FRACTION;
  if (peel < 25.0f)
    peel = 25.0f;
  uint32 generation = s_generation;
  // The frame's ambient, read here on the main thread and carried into the job:
  // a worker must not read pAmbient, and the flat levels need it to take the
  // ambient back out of a colour the shader will add it to.
  CVector ambient(0.0f, 0.0f, 0.0f);
  if (pAmbient != nil) {
    ambient = CVector(pAmbient->color.red, pAmbient->color.green,
                      pAmbient->color.blue);
  }
  batch->job = 1;
  batch->jobFrame = CTimer::GetRenderFrameCounter();
  batch->state = BATCH_WORKING;
  batch->triedFrame = CTimer::GetRenderFrameCounter();

  Submit([items, origin, cell, peel, camera, level, bx, by, box, textured,
          atlasSize, generation, missing, ambient]() {
    TileResult *res = new TileResult();
    res->generation = generation;
    res->level = level;
    res->bx = bx;
    res->by = by;
    res->missing = missing;
    res->camera = camera;
    MergeTile(*res, items, origin, cell, peel, camera, box, textured, atlasSize,
              ambient);
    if (s_generation == generation) {
      std::lock_guard<std::mutex> lock(s_doneMutex);
      s_tileDone.push_back(res);
    } else {
      delete res;
    }
  });
}

static bool TryBuildTile(int level, int bx, int by, const CVector &camera,
                         float deadline) {
  Batch *batch = FindBatch(level, bx, by);
  if (batch == nil)
    return false;
  int slot = SlotIndex(bx, by);
  if (!TileOwed(bx, by, camera)) {
    batch->state = BATCH_EMPTY;
    return true;
  }
  if (batch->job)
    return false;

  if (RustBackend())
    return TryBuildTileRust(level, bx, by, camera, deadline);

  // The instance list is walked with a cursor that lives in the batch, so a
  // tile with more models than one frame can afford continues where it stopped.
  // Restarting from the first instance every frame was a trap: the nearest
  // tiles are the ones with the most models, so the deadline could land before
  // the list was finished, for ever. The cursor is only cleared where a build
  // begins (`BeginTile`), never here: the draw re-marks a pending tile as
  // WANTED on every frame, so the state cannot be used to tell "new" from
  // "still the same build".
  const std::vector<int32> &insts = s_tileInstances[slot];
  int missing = 0;
  while (batch->cursor < (int32)insts.size()) {
    if (NowMs() > deadline)
      return false; // keeps the cursor and what is already merged
    const Instance &inst = s_instances[insts[batch->cursor]];
    batch->cursor++;
    std::shared_ptr<const MeshData> mesh = ProxyFor(level, inst.model);
    if (mesh == nil) {
      // A model with no usable stand-in at all is skipped and not waited for;
      // one that is still on its way is what the wait below is for.
      ProxyEntry &entry = s_proxy[level][inst.model];
      if (entry.state != PROXY_GAVEUP)
        missing++;
      continue;
    }
    TileItem item;
    item.right = inst.right;
    item.forward = inst.forward;
    item.up = inst.up;
    item.pos = inst.pos;
    item.mesh = mesh;
    item.clip = inst.clip;
    batch->items.push_back(item);
  }

  batch->state = BATCH_WORKING;
  batch->missing = (uint16)Min(missing, 65535);
  if (missing > 0) {
    // Waiting is bounded by wall-clock time, not by attempts: a counter that is
    // only advanced on some of the return paths is a tile that waits for ever.
    // The coarsest level waits much less than the finer ones: it is the layer
    // that makes the map exist at all, and a tile of it built from the models
    // that happen to be resident is worth more than a perfect one that arrives
    // four seconds later.
    float wait = level == LEVEL_L4 ? 400.0f : (float)MAX_MODEL_WAIT_MS;
    // A chunk that already settled for its apron gets the full patience this
    // time: it is the case that has to come out with real geometry.
    if (batch->floorOnly)
      wait = (float)MAX_MODEL_WAIT_MS;
    if (batch->waitSince == 0.0f)
      batch->waitSince = NowMs();
    if (NowMs() - batch->waitSince < wait) {
      // The cursor and the items collected so far are kept. Restarting the walk
      // on every attempt is what starved the chunks: the frame's snapshot budget
      // only reaches the first few models of the list, and a chunk that started
      // over each time never asked for the rest of them, so it settled for its
      // apron with most of its models never requested at all.
      // Retried after a pause, not next frame: a hundred waiting tiles that are
      // re-asked every frame spend the whole budget on "is it loaded yet" and the
      // queue never moves.
      batch->nextAttempt = NowMs() + 250.0f;
      return false;
    }
    if (!batch->warned) {
      batch->warned = 1;
      LOGD(LOGCAT_LOD, "lod: tile %d,%d L%d: building without %d models that never "
            "arrived\n",
            bx, by, level + 1, missing);
    }
  }

  DispatchTile(level, bx, by, std::move(batch->items), camera, missing);
  batch->items.clear();
  batch->cursor = 0;
  batch->waitSince = 0.0f;
  batch->nextAttempt = 0.0f;
  return true;
}

/*
 * Seed and update
 */

static void EnsureTables(void) {
  if ((int)s_proxy[LEVEL_L1].size() != MODELINFOSIZE) {
    for (int level = 0; level < LEVELS; level++)
      s_proxy[level].assign(MODELINFOSIZE, ProxyEntry());
  }
  if (s_batches[LEVEL_L1].empty()) {
    for (int level = 0; level < LEVELS; level++)
      s_batches[level].assign(NUM_BLOCK_SLOTS, Batch());
  }
  if (s_cover.empty())
    s_cover.assign(NUM_BLOCK_SLOTS, Cover());
}

static void CollectInstances(void) {
  s_instances.clear();
  for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
    s_blockInstances[i] = 0;
    s_tileInstances[i].clear();
    if (!s_cover.empty() && s_cover[i].atomic != nil)
      DestroyCover(i);
  }
  for (int level = 0; level < LEVELS; level++) {
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
      Batch &b = s_batches[level][i];
      if (BatchDrawable(b))
        DestroyBatch(b);
      b.state = BATCH_EMPTY;
      b.pending.clear();
      b.job = 0;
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
    CMatrix &m = e->GetMatrix();
    inst.right = m.GetRight();
    inst.forward = m.GetForward();
    inst.up = m.GetUp();
    inst.pos = m.GetPosition();
    int bx = BlockCoord(inst.pos.x);
    int by = BlockCoord(inst.pos.y);
    if (!SlotInRange(bx, by))
      return;

    // A model that is wider than the tile it stands on is a district, not a
    // building: it is placed once but its geometry reaches across several tiles.
    // Its own tile can only hold the part of it that is inside that tile, so if
    // it is left there alone the neighbouring tiles have a hole exactly where it
    // extends. Those are the ones that are assigned to every tile they reach
    // into, and the merge keeps the part of them that belongs to each tile.
    inst.clip = false;
    int bx0 = bx, bx1 = bx, by0 = by, by1 = by;
    {
      CColModel *col = mi->GetColModel();
      if (col != nil) {
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (int c = 0; c < 8; c++) {
          const CVector &lo = col->boundingBox.min;
          const CVector &hi = col->boundingBox.max;
          CVector p((c & 1) ? hi.x : lo.x, (c & 2) ? hi.y : lo.y,
                    (c & 4) ? hi.z : lo.z);
          float wx = inst.pos.x + inst.right.x * p.x + inst.forward.x * p.y +
                     inst.up.x * p.z;
          float wy = inst.pos.y + inst.right.y * p.x + inst.forward.y * p.y +
                     inst.up.y * p.z;
          if (wx < x0)
            x0 = wx;
          if (wx > x1)
            x1 = wx;
          if (wy < y0)
            y0 = wy;
          if (wy > y1)
            y1 = wy;
        }
        if (x1 - x0 > BLOCK_SIZE || y1 - y0 > BLOCK_SIZE) {
          s_bigInstances++;
          inst.clip = true;
          bx0 = BlockCoord(x0);
          bx1 = BlockCoord(x1);
          by0 = BlockCoord(y0);
          by1 = BlockCoord(y1);
          // A model that reaches further than this is not a district, it is a
          // mistake: the fan-out has to stay bounded.
          if (bx1 - bx0 > 3)
            bx1 = bx0 + 3;
          if (by1 - by0 > 3)
            by1 = by0 + 3;
          if (s_bigReported < 8) {
            s_bigReported++;
            LOGD(LOGCAT_LOD, "lod: %s spans %.0f x %.0f m at %.0f,%.0f: tiles %d..%d, "
                  "%d..%d\n",
                  mi->GetModelName(), x1 - x0, y1 - y0, inst.pos.x, inst.pos.y,
                  bx0, bx1, by0, by1);
          }
        }
      }
    }

    int32 index = (int32)s_instances.size();
    s_instances.push_back(inst);
    for (int ty = by0; ty <= by1; ty++)
      for (int tx = bx0; tx <= bx1; tx++) {
        if (!SlotInRange(tx, ty))
          continue;
        int slot = SlotIndex(tx, ty);
        s_tileInstances[slot].push_back(index);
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

/*
 * Seed and update
 *
 * There is no loading-time sweep. The coarsest level used to be built for every
 * tile of the map on the main thread before the first frame, streaming the whole
 * map's models in the process: that is one long stall (8.4 s on a debug build,
 * 1.7-3 s on a release one) and on a map with mods it grows with the map. The
 * chain now bootstraps itself from the same per-frame budget everything else
 * uses: the draw asks for the tiles it can see, nearest first, and they are
 * built at two per frame. The far field fills in over the first seconds of play
 * instead of freezing the level load, and nothing is ever built "just in case".
 */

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
  LOGD(LOGCAT_LOD, "lod: mode original: %d authored stand-ins to stream\n",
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
  LOGD(LOGCAT_LOD, "lod: mode %s, live\n",
        ActiveMode == LOD_MODE_ORIGINAL ? "original" : "generated");
}

void SetBackend(int8 backend) {
  backend = backend == LOD_BACKEND_CPP ? LOD_BACKEND_CPP : LOD_BACKEND_RUST;
  if (backend == Backend)
    return;
  // Neither backend's output outlives the switch: every tile is dropped and the
  // chain rebuilds from its cache, which is what makes the two comparable in
  // one session instead of one start later.
  Backend = backend;
  Invalidate();
  if (Wanted())
    SeedAtLevelLoad();
  LOGD(LOGCAT_LOD, "lod: backend %s%s\n",
        Backend == LOD_BACKEND_RUST ? "rust" : "cpp",
        Backend == LOD_BACKEND_RUST && !LodGenRust::Ready()
            ? " (the crate is not ready, the C++ merge builds the tiles)"
            : "");
}

void SeedAtLevelLoad(void) {
  if (!Wanted())
    return;
  EnsureTables();
  ClampDistances();

  // The crate's context for this level. Everything that does not depend on the
  // camera is registered here, once: the boot collision silhouettes, the water
  // mask, and (as models are copied) the texture copies and the source geometry.
  // Every tile after this is an instance list.
  if (Backend == LOD_BACKEND_RUST) {
    LodGenRust::Reset(CacheDir().c_str());
    if (!LodGenRust::Ready()) {
      Backend = LOD_BACKEND_CPP;
      LOGD(LOGCAT_LOD,
           "lod: the Rust crate did not start, so this level is merged by the "
           "C++ path\n");
    } else {
      int silhouettes = LodGenRust::RegisterLevelData();
      s_rustProxy.assign(MODELINFOSIZE, RUST_PROXY_NONE);
      s_rustSynthetic = 0;
      LOGD(LOGCAT_LOD, "lod: backend rust, %d boot silhouettes registered with the "
            "crate\n",
            silhouettes);
    }
  }

  for (int level = 0; level < LEVELS; level++) {
    FreeLevelProxies(level);
    s_builtBlocks[level] = 0;
    s_builtTris[level] = 0;
    s_builtDraws[level] = 0;
    s_noStandIn[level] = 0;
  }
  s_atlasSkips = 0;
  // The coverage watch starts with the level load.
  s_phaseStart = 0.0f;
  s_phaseCover = s_phaseCoarse = s_phaseFine = 0;
  s_phaseCoverMs = s_phaseCoarseMs = s_phaseFineMs = -1.0f;

  s_interiorInstances = 0;
  s_bigInstances = 0;
  s_bigReported = 0;
  {
    // Worth a number of its own: this walks every placed entity and asks each
    // model for its collision model (which loads a COL file on demand), so it is
    // the one part of a level load that this system owns.
    float collectStart = NowMs();
    CollectInstances();
    LOGD(LOGCAT_LOD, "lod: %d instances collected in %.0f ms\n", (int)s_instances.size(),
          NowMs() - collectStart);
  }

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
  LOGD(LOGCAT_LOD, "lod: %d authored stand-in models, %d of them not big buildings\n",
        standIns, looseStandIns);

  s_seedInstances = (int)s_instances.size();
  s_seedBlocks[0] = CountBlocks();
  LOGD(LOGCAT_LOD, "lod: %d interior instances are not part of the far scenery (their "
        "area is only visible from inside)\n",
        s_interiorInstances);
  LOGD(LOGCAT_LOD, "lod: %d instances are wider than a tile and cross into their "
        "neighbours\n",
        s_bigInstances);
  LOGD(LOGCAT_LOD, "lod: %d textures could not be read off the device (%d named)\n",
        s_unreadableTextures, s_unreadableNamed);

  s_seedStart = (uint32)NowMs();
  s_seedPending = true;
  s_seedBuilt = 0;

  LOGD(LOGCAT_LOD, "lod: %d instances in %d tiles: L1 %.0f+ (detail %.2f), L2 %.0f+ "
        "(%.2f), L3 %.0f+ (%.2f), L4 %.0f+ (%.2f), world draw %.0f m\n",
        s_seedInstances, s_seedBlocks[0], SwitchDistance(), Detail[LEVEL_L1],
        FarDistanceClamped(), Detail[LEVEL_L2], CoarseDistanceClamped(),
        Detail[LEVEL_L3], WorldDrawDistance(), Detail[LEVEL_L4],
        WorldDrawDistance());
  LOGD(LOGCAT_LOD, "lod: %d instances of the map's authored stand-in models are placed "
        "and not drawn in this mode\n",
        SkippedStandIns);

  // Nothing is built here: the chain bootstraps itself from the draw, nearest
  // tile first, inside the same per-frame budget as everything else. The far
  // field fills in over the first seconds instead of freezing the level load.
}

// Drains what the workers finished: proxy meshes and whole tiles. Bounded per
// frame, because uploading a tile is the only part of the chain that has to be
// on the main thread.
static void DrainDone(void) {
  float deadline = NowMs() + 1.5f; // the budget of one frame's uploads
  std::vector<ProxyDone> proxies;
  std::vector<TileResult *> tiles;
  {
    std::lock_guard<std::mutex> lock(s_doneMutex);
    proxies.swap(s_proxyDone);
    tiles.swap(s_tileDone);
  }

  for (size_t i = 0; i < proxies.size(); i++) {
    ProxyDone &done = proxies[i];
    if (done.level < 0 || done.level >= LEVELS ||
        done.model >= (int)s_proxy[done.level].size())
      continue;
    ProxyEntry &entry = s_proxy[done.level][done.model];
    if (done.cacheMiss) {
      // Nothing in the cache: the source is copied next time this model is
      // asked for, which is the expensive part that stays on this thread.
      entry.state = PROXY_NONE;
      continue;
    }
    if (done.mesh == nil) {
      entry.state = PROXY_GAVEUP;
      s_noStandIn[done.level]++;
      continue;
    }
    if (done.mesh->tri.size() > entry.sourceTriangles) {
      entry.state = PROXY_GAVEUP;
      s_noStandIn[done.level]++;
      continue;
    }
    // The texture copies are the main thread's business; the mesh itself came
    // from a worker and holds no Rw object. A model whose textures do not fit
    // this frame's copy budget waits, with its mesh, for the next one.
    if (!ResolveMaterialTextures(
            (CSimpleModelInfo *)CModelInfo::GetModelInfo(done.model),
            *done.mesh, AtlasSizeOfLevel(done.level) > 0)) {
      std::lock_guard<std::mutex> lock(s_doneMutex);
      s_proxyDone.push_back(done);
      break;
    }
    entry.mesh = done.mesh;
    entry.state = PROXY_READY;
    // The chain has what it needs from this model now: let the streamer take it
    // (and its dictionary) back when it wants the room. SetModelIsDeletable is
    // not enough on its own - the request was a priority one, and a model
    // flagged PRIORITY is never streamed out - so the priority is released too.
    // Without this, walking the map leaves every model the chain ever read
    // resident, which is the one acceptance number the chain was failing.
    if (Requested(done.model)) {
      ReleaseChainModel(done.model);
      CStreaming::SetModelTxdIsDeletable(done.model);
      ForgetRequest(done.model);
    } else {
      CStreaming::SetModelIsDeletable(done.model);
      CStreaming::SetModelTxdIsDeletable(done.model);
    }
  }

  for (size_t i = 0; i < tiles.size(); i++) {
    TileResult *res = tiles[i];
    if (res->generation != s_generation) {
      delete res;
      continue;
    }
    Batch *batch = FindBatch(res->level, res->bx, res->by);
    if (batch == nil) {
      delete res;
      continue;
    }
    if (s_uploads < MAX_FRAME_UPLOADS &&
        (s_uploads == 0 || NowMs() < deadline)) {
      float t0 = NowMs();
      s_uploads++;
      FinishTile(*batch, res);
      float used = NowMs() - t0;
      if (used > s_worstUpload)
        s_worstUpload = used;
      batch->job = 0;
      delete res;
    } else {
      // Out of budget: put this one and everything after it back, or the batch
      // would wait for a result that is never applied.
      std::lock_guard<std::mutex> lock(s_doneMutex);
      for (size_t k = i; k < tiles.size(); k++)
        s_tileDone.push_back(tiles[k]);
      break;
    }
  }

  // The crate's finished tiles, through the same per-frame upload budget: an
  // upload is the only part of a build that has to be on the main thread, and it
  // is the same job whether the merge ran here or in the crate.
  while (LodGenRust::Ready() && s_uploads < MAX_FRAME_UPLOADS &&
         (s_uploads == 0 || NowMs() < deadline)) {
    LodTileOutputHandle *handle = nil;
    LodTileOutputView view;
    memset(&view, 0, sizeof(view));
    if (LodGenRust::PollTile(&handle, &view) != LOD_STATUS_OK)
      break;
    if (view.generation != LodGenRust::Generation()) {
      LodGenRust::FreeTile(handle);
      continue;
    }
    Batch *batch = FindBatch(view.level, view.bx, view.by);
    if (batch != nil && Wanted()) {
      float t0 = NowMs();
      s_uploads++;
      FinishTileRust(*batch, view);
      float used = NowMs() - t0;
      if (used > s_worstUpload)
        s_worstUpload = used;
      batch->job = 0;
    }
    LodGenRust::FreeTile(handle);
  }
}

void Update(void) {
  float frameMs = CTimer::GetFrameDelta() * 1000.0f;
  // Kept even in original mode: what a teleport costs the frame is not only the
  // chain's business, and the two have to be told apart.
  if (frameMs > WorstFrameMs && frameMs < 2000.0f)
    WorstFrameMs = frameMs;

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

  // The draw of the last frame asked for these; take them before the next one
  // adds more.
  s_wantList.swap(s_wantNext);
  s_wantNext.clear();

  // Requests that have arrived stop counting against the chain's small share of
  // the streamer's queue; one that never arrives stops counting after a while,
  // so the list cannot be wedged by a model the streamer does not want to give.
  {
    float now = NowMs();
    for (size_t i = 0; i < s_requested.size();) {
      if (CStreaming::HasModelLoaded(s_requested[i].id) ||
          now - s_requested[i].since > CHAIN_REQUEST_WAIT_MS) {
        // A request that timed out is released as well: nothing is waiting for
        // it any more, and leaving it pinned is the whole map in the streamer's
        // memory for nothing.
        if (now - s_requested[i].since > CHAIN_REQUEST_WAIT_MS)
          ReleaseChainModel(s_requested[i].id);
        s_requested[i] = s_requested.back(), s_requested.pop_back();
      } else
        i++;
    }
  }

  uint32 frame = CTimer::GetFrameCounter();
  if (frame != s_budgetFrame) {
    s_budgetFrame = frame;
    s_budgetSpent = 0.0f;
    s_snapshots = 0;
    s_uploads = 0;
    s_requests = 0;
    s_texturesThisFrame = 0;
    s_atlasEvictions = 0;
  }

  float drainStart = NowMs();
  DrainDone();
  float spent = NowMs() - drainStart;
  s_drainMs = spent;
  if (spent > s_worstDrain)
    s_worstDrain = spent;
  if (!Wanted())
    return;

  // Coverage first, then quality: sort by class and, inside a class, nearest
  // first. The stage-0 covers cost nothing and there is one per tile, so they
  // are all built before a single model is copied out of RenderWare.
  std::sort(s_wantList.begin(), s_wantList.end(),
            [](const WantSlot &a, const WantSlot &b) {
              if (a.prio != b.prio)
                return a.prio < b.prio;
              return a.dist < b.dist;
            });
  CVector cam = TheCamera.GetPosition();
  float start = NowMs();
  float deadline = drainStart + BuildMs;
  float coversStart = start;
  for (size_t i = 0; i < s_wantList.size(); i++) {
    // The budget is the *dispatch* time of this loop, measured from its own
    // start. Counting the upload time spent before it meant that a frame which
    // uploaded a 512 atlas (8 ms) had no budget left at all, so it asked for no
    // models and dispatched no tile - and a chunk whose models were never asked
    // for settles for its apron.
    if ((NowMs() - start) > BuildMs)
      break;
    const WantSlot &want = s_wantList[i];
    if (want.slot < 0 || want.slot >= NUM_BLOCK_SLOTS)
      continue;

    if (want.prio == WANT_COVER) {
      if (s_cover[want.slot].state != COVER_WANTED)
        continue;
      BuildCover(want.slot);
      s_idleFrames = 0;
      continue;
    }

    if (want.level < 0 || want.level >= LEVELS)
      continue;
    int by = want.slot / BLOCK_CELLS - BLOCK_RANGE;
    int bx = want.slot % BLOCK_CELLS - BLOCK_RANGE;
    Batch &batch = s_batches[want.level][want.slot];
    if (batch.state != BATCH_WANTED && batch.state != BATCH_WORKING)
      continue;
    // A tile that is waiting for models is retried after a pause, not on every
    // frame: re-attempting a hundred waiting tiles each frame spends the whole
    // budget on the same "is it loaded yet" and the queue tail never moves.
    if (batch.nextAttempt != 0.0f && NowMs() < batch.nextAttempt)
      continue;
    if (TryBuildTile(want.level, bx, by, cam, deadline))
      s_idleFrames = 0;
  }
  s_wantList.clear();
  float coverMs = NowMs() - coversStart;
  (void)coverMs;

  s_budgetSpent = spent + (NowMs() - start);
  s_resolveMs = spent + (NowMs() - start);
  if (s_resolveMs - spent > s_worstResolve)
    s_worstResolve = s_resolveMs - spent;
  if (s_budgetSpent > WorstBuildMs && s_budgetSpent < 250.0f)
    WorstBuildMs = s_budgetSpent;

  // The merge sources are what the next rebuild needs, and a rebuild after a
  // short walk is seconds away: giving them back the moment a level is idle
  // meant reading every model's cache file again for every step. They are only
  // dropped after the chain has been quiet for a while.
  bool busy = (s_uploads > 0) || !s_wantNext.empty();
  for (int level = 0; level < LEVELS && !busy; level++)
    for (int i = 0; i < NUM_BLOCK_SLOTS && !busy; i++)
      busy = s_batches[level][i].state == BATCH_WANTED ||
             s_batches[level][i].state == BATCH_WORKING ||
             s_batches[level][i].job != 0;
  if (busy) {
    s_idleFrames = 0;
  } else if (++s_idleFrames > 600) {
    s_idleFrames = 0;
    // In slices: a proxy holds a clustered mesh and letting go of a thousand of
    // them in one frame is a frame of its own.
    for (int level = 0; level < LEVELS; level++)
      FreeProxiesSlice(level, 256);
  }

  // The coverage watch: the first frame after a level load or a camera jump on
  // which every tile in front of the camera has a stage-0 box, then every one
  // has a staged level, then the 500-1200 m band is at L1. Reported once each,
  // with the time since the jump.
  {
    CVector camNow = TheCamera.GetPosition();
    if (s_phaseStart == 0.0f) {
      s_phaseStart = NowMs();
      s_phaseCam = camNow;
    } else if ((camNow - s_phaseCam).Magnitude() > 600.0f) {
      // A teleport: a new set of tiles to cover, timed from here.
      s_phaseStart = NowMs();
      s_phaseCam = camNow;
      s_phaseCover = s_phaseCoarse = s_phaseFine = 0;
      s_phaseCoverMs = s_phaseCoarseMs = s_phaseFineMs = -1.0f;
    }
    if (!s_visibleTiles.empty() && s_phaseStart != 0.0f) {
      static uint32 lastLog;
      (void)lastLog;
      float since = NowMs() - s_phaseStart;
      if (!s_phaseCover || !s_phaseCoarse || !s_phaseFine) {
        bool allCovered = true, allCoarse = true, allFine = true;
        for (size_t k = 0; k < s_visibleTiles.size(); k++) {
          int32 slot = s_visibleTiles[k];
          bool staged = false;
          for (int level = 0; level < LEVELS && !staged; level++)
            staged = BatchDrawable(s_batches[level][slot]);
          // A tile with nothing in it has nothing to cover: GAVEUP is covered.
          bool cover = !s_cover.empty() &&
                       (s_cover[slot].state == COVER_BUILT ||
                        s_cover[slot].state == COVER_GAVEUP);
          if (!cover && !staged)
            allCovered = false;
          if (!staged)
            allCoarse = false;
          if (!BatchDrawable(s_batches[LEVEL_L1][slot]))
            allFine = false;
        }
        if (!s_phaseCover && allCovered) {
          s_phaseCover = 1;
          s_phaseCoverMs = since;
          LOGD(LOGCAT_LOD, "lod: coverage in %.0f ms (%d tiles in view)\n", since,
                (int)s_visibleTiles.size());
        }
        if (!s_phaseCoarse && allCoarse) {
          s_phaseCoarse = 1;
          s_phaseCoarseMs = since;
          LOGD(LOGCAT_LOD, "lod: coarse stage in %.0f ms\n", since);
        }
        if (!s_phaseFine && allFine) {
          s_phaseFine = 1;
          s_phaseFineMs = since;
          LOGD(LOGCAT_LOD, "lod: fine level in %.0f ms (500-1200 m band at L1)\n", since);
        }
      }
    }
  }

  if (s_seedPending) {
    // The chain reports itself done once something has been built and nothing
    // is queued any more: with no sweep there is nothing to report before the
    // first draw has asked for its tiles.
    bool any = false;
    for (int level = 0; level < LEVELS && !any; level++)
      for (int i = 0; i < NUM_BLOCK_SLOTS && !any; i++)
        any = s_batches[level][i].state == BATCH_WANTED ||
              s_batches[level][i].state == BATCH_WORKING ||
              s_batches[level][i].job != 0;
    if (!any && s_seedBuilt > 0) {
      s_seedPending = false;
      LOGD(LOGCAT_LOD, "lod: chain done in %u ms: L1 %d tiles/%d tris/%d draws, L2 "
            "%d/%d/%d, L3 %d/%d/%d, L4 %d/%d/%d\n",
            (uint32)NowMs() - s_seedStart, s_builtBlocks[LEVEL_L1],
            s_builtTris[LEVEL_L1], s_builtDraws[LEVEL_L1],
            s_builtBlocks[LEVEL_L2], s_builtTris[LEVEL_L2],
            s_builtDraws[LEVEL_L2], s_builtBlocks[LEVEL_L3],
            s_builtTris[LEVEL_L3], s_builtDraws[LEVEL_L3],
            s_builtBlocks[LEVEL_L4], s_builtTris[LEVEL_L4],
            s_builtDraws[LEVEL_L4]);
      RefreshCounts();
      LOGD(LOGCAT_LOD, "lod: %d tiles built (%d/%d/%d/%d by level), %d with an atlas "
            "(%.0f MB), %.1f MB of texture pixels, %d/%d/%d/%d models had no "
            "usable stand-in; %d merged, %d on silhouettes, %d apron only\n",
            BuiltTiles, BuiltPerLevel[LEVEL_L1], BuiltPerLevel[LEVEL_L2],
            BuiltPerLevel[LEVEL_L3], BuiltPerLevel[LEVEL_L4], AtlasTiles,
            (double)AtlasBytes / (1024.0 * 1024.0),
            (double)s_textureBytes / (1024.0 * 1024.0), s_noStandIn[LEVEL_L1],
            s_noStandIn[LEVEL_L2], s_noStandIn[LEVEL_L3], s_noStandIn[LEVEL_L4],
            MergedChunks, SilhouetteChunks, ApronChunks);
    }
  }

  // The geometry cap, one tile per frame: the tile that has not been drawn for
  // the longest gives its buffers back, so a long session that roams is bounded
  // by the cap and not by everywhere it has been. It is rebuilt, off the main
  // thread and from the cache, when the camera looks at it again.
  if (s_geomBytes > (size_t)GeomMB * 1024 * 1024)
    EvictGeometry();

  // The texture pixel cache follows what is being built.
  static uint32 lastTrim;
  if (frame - lastTrim > 120) {
    lastTrim = frame;
    TrimTextures();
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

void ResetStats(void) {
  WorstBuildMs = 0.0f;
  WorstFrameMs = 0.0f;
  s_worstDrain = s_worstUpload = s_worstResolve = 0.0f;
}

void RefreshCounts(void) {
  int built = 0, atlas = 0, pending = 0;
  MergedChunks = SilhouetteChunks = ApronChunks = 0;
  for (int cls = 0; cls < 4; cls++)
    ClassTris[cls] = 0;
  for (int level = 0; level < LEVELS; level++) {
    BuiltPerLevel[level] = 0;
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
      const Batch &b = s_batches[level][i];
      if (BatchDrawable(b)) {
        built++;
        BuiltPerLevel[level]++;
        if (b.atlasBytes > 0)
          atlas++;
        for (int cls = 0; cls < 4; cls++)
          ClassTris[cls] += (int)b.trisByClass[cls];
        if (b.stage == LOD_STAGE_MERGED)
          MergedChunks++;
        else if (b.stage == LOD_STAGE_SILHOUETTE)
          SilhouetteChunks++;
        else if (b.stage == LOD_STAGE_APRON)
          ApronChunks++;
      }
      if (b.state == BATCH_WANTED || b.state == BATCH_WORKING)
        pending++;
    }
  }
  TimeToCoverMs = s_phaseCoverMs;
  TimeToCoarseMs = s_phaseCoarseMs;
  TimeToFineMs = s_phaseFineMs;
  GeometryBytes = s_geomBytes;
  TexturePixelBytes = s_textureBytes;
  SilhouetteBytes = (long long)s_silBytes;
  CoverTiles = 0;
  if (!s_cover.empty())
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++)
      if (s_cover[i].state == COVER_BUILT)
        CoverTiles++;
  TimeToCoverMs = s_phaseCoverMs;
  TimeToCoarseMs = s_phaseCoarseMs;
  TimeToFineMs = s_phaseFineMs;
  BuiltTiles = built;
  AtlasTiles = atlas;
  PendingTiles = pending;
  AtlasBytes = s_atlasBytes;
}

int LastFrameCoverBatches;
int LastFrameLevelParts[4];
int LastFrameClassParts[3];

int8 ShowCover = 1;
int8 ShowLevel[4] = {1, 1, 1, 1};
int8 ShowFloor = 1;
int8 ShowSea = 1;
int8 ShowBuildings = 1;
int8 OnlyChain = 0;

// The mask DrawTileAtomic takes: one bit per material class.
static int ShownClasses(void) {
  int mask = 0;
  if (ShowBuildings)
    mask |= 1 << LOD_CLASS_BUILDINGS;
  if (ShowFloor)
    mask |= 1 << LOD_CLASS_FLOOR;
  if (ShowSea)
    mask |= 1 << LOD_CLASS_SEA;
  return mask;
}

// "Only the chain": the world passes are switched off while the switch is on,
// and put back the way they were when it goes off.
static void ApplyOnlyChain(void) {
  static bool saved;
  static bool prev0, prev1, prev2, prevWater;
  bool want = OnlyChain != 0;
  if (want && !saved) {
    prev0 = gbRenderWorld0;
    prev1 = gbRenderWorld1;
    prev2 = gbRenderWorld2;
    prevWater = gbRenderWater;
    saved = true;
    gbRenderWorld0 = gbRenderWorld1 = gbRenderWorld2 = gbRenderWater = false;
  } else if (!want && saved) {
    gbRenderWorld0 = prev0;
    gbRenderWorld1 = prev1;
    gbRenderWorld2 = prev2;
    gbRenderWater = prevWater;
    saved = false;
  }
}

// Which level a staged batch belongs to, for the per-level switches.
static int LevelOfBatch(const Batch *batch) {
  for (int level = 0; level < LEVELS; level++) {
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    const Batch *first = s_batches[level].data();
    if (batch >= first && batch < first + NUM_BLOCK_SLOTS)
      return level;
  }
  return -1;
}

void Render(void) {
  LastFrameMs = 0.0f;
  LastFrameDraws = 0;
  LastFrameOccluded = 0;
  if (!Wanted() || s_instances.empty())
    return;
  if (s_batches[LEVEL_L1].empty())
    return;

  ApplyOnlyChain();

  uint32 startCycles = CTimer::GetCurrentTimeInCycles();

  CVector cam = TheCamera.GetPosition();
  float switchDist = SwitchDistance();
  float rebuild = switchDist * TILE_REBUILD_FRACTION;
  float rebuild2 = rebuild * rebuild;

  static std::vector<Batch *> drawList;
  static std::vector<Cover *> coverList;
  drawList.clear();
  coverList.clear();
  int missingInView = 0;
  int coarser = 0;
  int skippedNear = 0;
  s_visibleTiles.clear();
  int drew = 0;
  int occluded = 0;
  uint32 renderFrame = CTimer::GetRenderFrameCounter();

  for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
    // A slot with nothing placed in it is open water or plain ground, not a
    // slot to forget: inside the map its floor quad is the only thing that
    // covers it, and the engine's water reaches only so far.
    int by = i / BLOCK_CELLS - BLOCK_RANGE;
    int bx = i % BLOCK_CELLS - BLOCK_RANGE;
    if (!TileOwed(bx, by, cam))
      continue;

    // The tile the camera stands in is the detail models' business: it is
    // smaller than the detail distance, so drawing it here would put coarse
    // surfaces on top of the walls they stand for. That holds from the ground,
    // where the real models are. From the air the same ring is exactly where the
    // real world ends and nothing else covers it - the skyline a few hundred
    // metres away simply disappeared - so up there the chain draws it too, at
    // the finest level, which is nearly the source.
    float d = BlockDistance(bx, by, cam);
    float farCorner = sqrtf(
        SQR(fmaxf(Abs(cam.x - (bx * BLOCK_SIZE)),
                  Abs(cam.x - (bx * BLOCK_SIZE + BLOCK_SIZE)))) +
        SQR(fmaxf(Abs(cam.y - (by * BLOCK_SIZE)),
                  Abs(cam.y - (by * BLOCK_SIZE + BLOCK_SIZE)))));
    if (farCorner <= switchDist && cam.z < NEAR_GROUND_HEIGHT) {
      if (TheCamera.IsSphereVisible(
              CVector((float)bx * BLOCK_SIZE + BLOCK_SIZE * 0.5f,
                      (float)by * BLOCK_SIZE + BLOCK_SIZE * 0.5f, 100.0f),
              BLOCK_SIZE * 0.7072f))
        skippedNear++;
      continue;
    }

    // The level this tile's distance asks for.
    int want = LevelAt(d < switchDist ? switchDist : d);
    // The band a tile asks for is a radius rule, and from the air the tile under
    // the player is in the band nothing else covers: its L4 is a few plates and
    // the real world under the camera is the only thing drawn there. At altitude
    // the near band is built at L1, which is nearly the source, so the ground
    // under the player comes with it.
    if (cam.z >= NEAR_GROUND_HEIGHT && d < switchDist)
      want = LEVEL_L1;
    // The chain only owes anything to the tiles in front of the camera; the
    // rest are asked for when the camera turns to them. Without this the queue
    // is the whole map and the nearest tiles share the frame budget with eight
    // hundred tiles nobody is looking at.
    float half = BLOCK_SIZE * 0.7072f;
    CVector tileCentre((float)bx * BLOCK_SIZE + half,
                       (float)by * BLOCK_SIZE + half, 100.0f);
    bool inView = TheCamera.IsSphereVisible(tileCentre, half + 300.0f);
    // Whether the tile is really inside the frustum, judged by its own box and
    // not by the padded sphere the request uses: a tile behind the camera is not
    // something the chain owes.
    bool inFrustum = TheCamera.IsSphereVisible(tileCentre, half);
    if (inView)
      s_visibleTiles.push_back(i);

    // Draw the finest level that exists for this tile. A level that is not
    // built yet falls through to the coarser one, so the map is covered from
    // the first frame and never has a hole in it.
    Batch *chosen = nil;
    int chosenLevel = -1;
    for (int level = want; level < LEVELS && chosen == nil; level++) {
      Batch &batch = s_batches[level][i];
      if (!BatchDrawable(batch))
        continue;
      if (!TheCamera.IsSphereVisible(batch.centre, batch.radius))
        continue;
      chosen = &batch;
      chosenLevel = level;
    }

    // Nothing staged for this tile yet: the stage-0 cover is what stands in, so
    // the far field is never a void while models stream in. A tile is drawn one
    // way or the other, never both.
    Cover *cover = nil;
    if (chosen == nil && !s_cover.empty()) {
      Cover &c = s_cover[i];
      if (c.state == COVER_BUILT && TheCamera.IsSphereVisible(c.centre, c.radius))
        cover = &c;
    }

    // A tile that a building in front of it hides costs nothing to skip. The
    // test is the box the tile's surfaces occupy, so a tile only half behind an
    // occluder still draws.
    if (chosen != nil && Occlusion) {
      CVector mid = (chosen->bmin + chosen->bmax) * 0.5f;
      float height = chosen->bmax.z - chosen->bmin.z;
      if (height < 5.0f)
        height = 5.0f;
      if (COcclusion::IsAABoxOccluded(mid, chosen->bmax.x - chosen->bmin.x,
                                      chosen->bmax.y - chosen->bmin.y, height)) {
        occluded++;
        chosen = nil;
        cover = nil;
      }
    }

    if (chosen != nil) {
      chosen->drawnFrame = CTimer::GetRenderFrameCounter();
      drawList.push_back(chosen);
      drew++;
      // A tile with nothing placed in it has no finer level to draw: its floor
      // is the whole of it, so drawing it coarse is what it asked for.
      if (chosenLevel > want && s_blockInstances[i] > 0)
        coarser++;
    } else if (cover != nil) {
      coverList.push_back(cover);
      drew++;
    } else if (inFrustum && (farCorner > switchDist || cam.z >= NEAR_GROUND_HEIGHT)) {
      // A tile in front of the camera with nothing on screen at all. That is the
      // number the far field is judged by; a count over the whole map is mostly
      // tiles nobody is looking at.
      missingInView++;
    }

    bool request = false;
    // Every tile in range keeps asking for its stage-0 box until it has one.
    // Asking only for COVER_NONE was the bug that left the air view empty: a
    // cover that was queued and then not reached before the frame's budget ran
    // out stayed WANTED for the rest of the session, because nothing ever put it
    // back in the queue. The box costs nothing, needs no model and no streaming,
    // and it is the floor under everything else - so it is re-asked every frame
    // until it exists, in view or not.
    if (d < WorldDrawDistance() && !s_cover.empty() &&
        (s_cover[i].state == COVER_NONE || s_cover[i].state == COVER_WANTED)) {
      s_cover[i].state = COVER_WANTED;
      WantSlot wantSlot;
      wantSlot.slot = i;
      wantSlot.level = -1;
      wantSlot.prio = WANT_COVER;
      wantSlot.dist = d;
      s_wantNext.push_back(wantSlot);
    }
    // The coarse floor comes before everything else, for every tile in range and
    // in view or not: L4 is the layer that makes the whole map exist, and a
    // finer level only ever replaces it in its own band. Asking for it here,
    // ahead of the band's level, is what turns "the far field is empty until the
    // camera happens to look that way" into "the whole map is there from the
    // start and refines where it is looked at".
    {
      Batch &coarse = s_batches[LEVEL_L4][i];
      // A merge a worker never answered must not wedge its tile for the rest of
      // the session.
      if (coarse.job != 0 && renderFrame - coarse.jobFrame > 600) {
        coarse.job = 0;
        coarse.state = BATCH_WANTED;
      }
      bool ask = false;
      if (!BatchDrawable(coarse)) {
        if (coarse.state == BATCH_EMPTY) {
          BeginTile(coarse);
          ask = true;
        } else if (coarse.state == BATCH_WANTED ||
                   coarse.state == BATCH_WORKING) {
          ask = true;
        } else if (coarse.state == BATCH_GAVEUP &&
                   renderFrame - coarse.triedFrame > 300) {
          BeginTile(coarse);
          ask = true;
        }
      } else if (coarse.state == BATCH_BUILT && coarse.floorOnly &&
                 renderFrame - coarse.triedFrame > 90) {
        // The chunk is on screen and it is nothing but its apron: that is not a
        // finished chunk, it is a chunk whose models had not arrived when it was
        // merged. Ask for it again, with its models, instead of leaving a slab
        // of ground colour where a district is.
        BeginTile(coarse);
        ask = true;
      }
      if (ask) {
        coarse.state = BATCH_WANTED;
        WantSlot wantSlot;
        wantSlot.slot = i;
        wantSlot.level = LEVEL_L4;
        wantSlot.prio = WANT_COARSE;
        wantSlot.dist = d;
        s_wantNext.push_back(wantSlot);
      }
    }

    if (!inView) {
      // The finer levels are only asked for where they are looked at.
      continue;
    }
    // Something has to be shown here: the stage-0 cover (already asked for
    // above), then the level the distance asks for. Sorted by class before
    // distance, so "every tile has something" comes before "the nearest tile is
    // perfect".

    // The level the distance asks for is requested: the chain refines. A tile
    // whose fringe was cut for a camera that has since moved is rebuilt (the old
    // parts stay drawn until the new ones exist).
    Batch &wantBatch = s_batches[want][i];
    // A merge that a worker never answered must not wedge its tile for the rest
    // of the session: after ten seconds the tile is handed out again.
    if (wantBatch.job != 0 && renderFrame - wantBatch.jobFrame > 600) {
      wantBatch.job = 0;
      wantBatch.state = BATCH_WANTED;
    }
    if (wantBatch.state == BATCH_EMPTY) {
      BeginTile(wantBatch);
      request = true;
    } else if (wantBatch.state == BATCH_GAVEUP) {
      // A tile that came out empty is tried again, but slowly: it cannot fill
      // in until the models it wanted arrive, and asking every frame would cost
      // a merge per frame for nothing.
      if (renderFrame - wantBatch.triedFrame > 300) {
        BeginTile(wantBatch);
        request = true;
      }
    } else if (wantBatch.state == BATCH_WANTED ||
               wantBatch.state == BATCH_WORKING) {
      // Still being built, or waiting for a model: keep it in the queue so the
      // tick keeps retrying it until it is done.
      request = true;
    } else if (wantBatch.state == BATCH_BUILT) {
      float dx = wantBatch.builtFor.x - cam.x;
      float dy = wantBatch.builtFor.y - cam.y;
      bool moved = dx * dx + dy * dy > rebuild2;
      bool gaps = wantBatch.rebuildAt != 0 && NowMs() > (float)wantBatch.rebuildAt;
      // An apron-only chunk in the band the camera is looking at is not built,
      // whatever its state says: it needs a build with its models.
      bool apron = wantBatch.floorOnly != 0 &&
                   renderFrame - wantBatch.triedFrame > 90;
      if (moved || gaps || apron) {
        wantBatch.rebuildAt = 0;
        BeginTile(wantBatch);
        request = true;
      }
    }
    // A tile with nothing placed in it has no finer level to ask for: its floor
    // is the whole of it, and that is the coarse layer.
    if (request && s_blockInstances[i] > 0) {
      wantBatch.state = BATCH_WANTED;
      WantSlot wantSlot;
      wantSlot.slot = i;
      wantSlot.level = (int16)want;
      wantSlot.prio = WANT_FINAL;
      wantSlot.dist = d;
      s_wantNext.push_back(wantSlot);
    }
  }

  // Opaque and cut-out first, with depth write; blended and additive after,
  // without. A cut-out keeps its alpha test and a blended surface never writes
  // depth as if it were solid.
  //
  // The whole state is set here and not only the states the tiles happen to
  // touch: this pass runs early in the frame and everything it leaves inherited
  // is whatever the previous frame ended with. A stencil test left enabled
  // rejects the chain's fragments over the screen region that wrote it - a hole
  // shaped like another pass's marks - and a blend mode left at zero source
  // writes depth and no colour, which is the same hole by another route. Opaque
  // means replace, so the blend is ONE/ZERO and the stencil is off.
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

  for (size_t k = 0; k < drawList.size(); k++) {
    Batch *batch = drawList[k];
    {
      int level = LevelOfBatch(batch);
      if (level >= 0 && !ShowLevel[level])
        continue;
    }
    // A tile whose surfaces are all on the ground (a road, a beach, a plain) is
    // the one case where shrinking does not separate it from the real surface:
    // it is coplanar with the world's own ground whatever its scale. That one
    // keeps the depth push.
    bool flat = batch->bmax.z - batch->bmin.z < 3.0f;
    for (int cls = ALPHA_OPAQUE; cls <= ALPHA_CUTOUT; cls++)
      for (int lit = 0; lit < 2; lit++)
        if (batch->part[cls][lit].atomic != nil)
          WorldRender::DrawTileAtomic(
              batch->part[cls][lit].atomic,
              cls == ALPHA_CUTOUT ? WorldRender::WORLD_TILE_CUTOUT
                                  : (flat ? WorldRender::WORLD_TILE_FLAT
                                          : WorldRender::WORLD_TILE_SOLID),
              ShownClasses());
  }
  if (ShowCover)
    for (size_t k = 0; k < coverList.size(); k++)
      if (coverList[k]->atomic != nil)
        WorldRender::DrawTileAtomic(coverList[k]->atomic,
                                    WorldRender::WORLD_TILE_COVER,
                                    ShownClasses());

  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  for (size_t k = 0; k < drawList.size(); k++) {
    Batch *batch = drawList[k];
    {
      int level = LevelOfBatch(batch);
      if (level >= 0 && !ShowLevel[level])
        continue;
    }
    for (int cls = ALPHA_BLEND; cls < ALPHA_CLASSES; cls++)
      for (int lit = 0; lit < 2; lit++)
        if (batch->part[cls][lit].atomic != nil)
          WorldRender::DrawTileAtomic(batch->part[cls][lit].atomic,
                                      cls == ALPHA_ADD ? WorldRender::WORLD_TILE_ADD
                                                       : WorldRender::WORLD_TILE_BLEND,
                                      ShownClasses());
  }
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);

  // What the switches had to switch: counted from the draw list itself, not
  // from the switches, so a count does not change when a class is hidden.
  LastFrameCoverBatches = (int)coverList.size();
  for (int level = 0; level < LEVELS; level++)
    LastFrameLevelParts[level] = 0;
  for (int cls = 0; cls < LOD_CLASSES; cls++)
    LastFrameClassParts[cls] = 0;
  for (size_t k = 0; k < drawList.size(); k++) {
    Batch *batch = drawList[k];
    int level = LevelOfBatch(batch);
    if (level >= 0)
      LastFrameLevelParts[level]++;
    int materials = 0;
    for (int cls = ALPHA_OPAQUE; cls <= ALPHA_CUTOUT; cls++)
      for (int lit = 0; lit < 2; lit++)
        if (batch->part[cls][lit].geometry != nil &&
            (int)batch->part[cls][lit].geometry->matList.numMaterials > materials)
          materials = (int)batch->part[cls][lit].geometry->matList.numMaterials;
    // A part carries one material for its buildings plus one for each synthetic
    // class it holds, in class order, so the count is the class mask.
    LastFrameClassParts[LOD_CLASS_BUILDINGS]++;
    if (materials > 1)
      LastFrameClassParts[LOD_CLASS_FLOOR]++;
    if (materials > 2)
      LastFrameClassParts[LOD_CLASS_SEA]++;
  }

  LastFrameDraws = drew;
  MissingInView = missingInView;
  CoarserInView = coarser;
  SkippedNear = skippedNear;
  CameraHeight = cam.z;
  LastFrameOccluded = occluded;
  LastFrameMs = (CTimer::GetCurrentTimeInCycles() - startCycles) /
                (float)CTimer::GetCyclesPerMillisecond();

  // What the chain costs, once in a while, and only when it changed.
  static int reportedAtlas = -1;
  static uint32 lastFrame;
  uint32 frame = CTimer::GetRenderFrameCounter();
  if (frame - lastFrame > 512) {
    lastFrame = frame;
    RefreshCounts();
    if (AtlasTiles != reportedAtlas || true) {
      reportedAtlas = AtlasTiles;
      LOGD(LOGCAT_LOD, "lod: %d tiles drawn, %d skipped as hidden, %d built (%d with an "
            "atlas, %.0f MB), %d pending, %.1f ms submit, %.1f+%.1f ms build "
            "(worst %.1f = drain %.1f / upload %.1f / resolve %.1f), batches "
            "op/cut/blend/add %d/%d/%d/%d, %d cover tiles, tile ambient %.0f "
            "%.0f %.0f\n",
            drew, occluded, BuiltTiles, AtlasTiles,
            (double)AtlasBytes / (1024.0 * 1024.0), PendingTiles, LastFrameMs,
            s_drainMs, s_resolveMs, WorstBuildMs, s_worstDrain, s_worstUpload,
            s_worstResolve, s_classBatches[ALPHA_OPAQUE],
            s_classBatches[ALPHA_CUTOUT], s_classBatches[ALPHA_BLEND],
            s_classBatches[ALPHA_ADD], CoverTiles,
            pAmbient->color.red * 255.0f, pAmbient->color.green * 255.0f,
            pAmbient->color.blue * 255.0f);
    }
  }
}

// One line per level: how it merges (cell size) and what its charts cost, so a
// level that falls back to a flat colour says so instead of being guessed at.
void DumpLevels(void) {
  LOGD(LOGCAT_LOD, "lod: %d near tiles skipped at camera height %.0f m, %d missing, "
        "%d coarser in view\\n", SkippedNear, (double)CameraHeight, MissingInView,
        CoarserInView);
  LOGD(LOGCAT_LOD, "lod: backend %s, the camera draws to %.0f m, the world draw "
        "distance is %.0f m, %d model(s) registered from their outer box alone\n",
        RustBackend() ? "rust" : "cpp",
        RwCameraGetFarClipPlane(TheCamera.m_pRwCamera), WorldDrawDistance(),
        s_rustSynthetic);
  for (int level = 0; level < LEVELS; level++) {
    int tiles = 0, draws = 0, flat = 0, apron = 0, missing = 0, silh = 0;
    int apronInstances = 0;
    size_t atlasBytes = 0;
    uint32 tris = 0;
    uint32 clsTris[ALPHA_CLASSES] = {0, 0, 0, 0};
    if ((int)s_batches[level].size() == NUM_BLOCK_SLOTS) {
      for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
        const Batch &b = s_batches[level][i];
        if (s_blockInstances[i] == 0)
          continue;
        if (!BatchDrawable(b)) {
          missing++;
          continue;
        }
        tiles++;
        draws += (int)b.draws;
        tris += b.tris;
        for (int cls = 0; cls < ALPHA_CLASSES; cls++)
          clsTris[cls] += b.trisByClass[cls];
        atlasBytes += b.atlasBytes;
        if (b.floorOnly) {
          apron++;
          apronInstances += s_blockInstances[i];
        }
        if (b.stage == LOD_STAGE_SILHOUETTE)
          silh++;
        if (b.atlasBytes == 0)
          flat++;
      }
    }
    LOGD(LOGCAT_LOD, "lod: L%d %.0f+ m: cell %.1f m, atlas %d texels, %d tiles with "
          "geometry (%d of them apron only, holding %d instances, %d on "
          "silhouettes), %d missing, %d draws, %u triangles (op/cut/blend/add "
          "%u/%u/%u/%u), %.1f MB of atlas, %d without one\n",
          level + 1, level == 0 ? SwitchDistance()
                                : (level == 1 ? FarDistanceClamped()
                                              : (level == 2 ? CoarseDistanceClamped()
                                                            : WorldDrawDistance())),
          s_cellSize[level], AtlasSizeOfLevel(level), tiles, apron, apronInstances,
          silh, missing, draws, tris, clsTris[ALPHA_OPAQUE], clsTris[ALPHA_CUTOUT],
          clsTris[ALPHA_BLEND], clsTris[ALPHA_ADD],
          (double)atlasBytes / (1024.0 * 1024.0), flat);
    // A chunk with instances and no geometry is a hole in the far field, so the
    // ones that are not built are named: which tile, how many instances it
    // places, and what its build state is.
    int named = 0;
    for (int i = 0; i < NUM_BLOCK_SLOTS && named < 8; i++) {
      if (s_blockInstances[i] == 0 || BatchDrawable(s_batches[level][i]))
        continue;
      const Batch &b = s_batches[level][i];
      LOGD(LOGCAT_LOD, "lod:   L%d tile %d,%d has no geometry: %d instances, state "
            "%d, stray %d\n",
            level + 1, i % BLOCK_CELLS - BLOCK_RANGE, i / BLOCK_CELLS - BLOCK_RANGE,
            (int)s_blockInstances[i], (int)b.state, (int)b.stage);
      named++;
    }
  }
}

void SetInset(float inset) {
  Inset = inset;
  ClampDistances();
  // Every stand-in was built with the old factor: throw them away and let the
  // chain rebuild from the cache, which is a second or two of work and nothing
  // on disk changes.
  Invalidate();
  if (Wanted())
    SeedAtLevelLoad();
  LOGD(LOGCAT_LOD, "lod: inset %.3f, chain rebuilt\n", Inset);
}

void DumpTiles(int maxTiles) {
  if (s_batches[LEVEL_L1].empty())
    return;
  CVector cam = TheCamera.GetPosition();
  struct Line {
    float dist;
    int slot;
  };
  static std::vector<Line> lines;
  lines.clear();
  for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
    if (s_blockInstances[i] == 0)
      continue;
    Line line;
    line.slot = i;
    line.dist = BlockDistance(i % BLOCK_CELLS - BLOCK_RANGE,
                              i / BLOCK_CELLS - BLOCK_RANGE, cam);
    lines.push_back(line);
  }
  std::sort(lines.begin(), lines.end(),
            [](const Line &a, const Line &b) { return a.dist < b.dist; });

  LOGD(LOGCAT_LOD, "lod: tiles from %d,%d (camera %.0f %.0f %.0f), switch %.0f m\n",
        BlockCoord(cam.x), BlockCoord(cam.y), cam.x, cam.y, cam.z, SwitchDistance());
  int shown = 0;
  for (size_t k = 0; k < lines.size() && shown < maxTiles; k++, shown++) {
    int i = lines[k].slot;
    int by = i / BLOCK_CELLS - BLOCK_RANGE;
    int bx = i % BLOCK_CELLS - BLOCK_RANGE;
    int want = LevelAt(lines[k].dist < SwitchDistance() ? SwitchDistance()
                                                        : lines[k].dist);
    char levels[320];
    levels[0] = '\0';
    int at = 0;
    for (int level = 0; level < LEVELS; level++) {
      const Batch &b = s_batches[level][i];
      bool drawable = BatchDrawable(b);
      bool visible = drawable && TheCamera.IsSphereVisible(b.centre, b.radius);
      at += snprintf(levels + at, sizeof(levels) - at,
                     " L%d:%c%s/%ut/%uD/%s[%.0f,%.0f,%.0f..%.0f,%.0f,%.0f]",
                     level + 1, "EWWBG"[b.state > BATCH_GAVEUP ? 0 : b.state],
                     drawable ? "" : "x", b.tris, b.draws,
                     drawable ? (visible ? "vis" : "CULL") : "-", b.bmin.x,
                     b.bmin.y, b.bmin.z, b.bmax.x, b.bmax.y, b.bmax.z);
      if (at >= (int)sizeof(levels) - 48)
        break;
    }
    LOGD(LOGCAT_LOD, "lod: tile %d,%d d%.0f want L%d inst %d cover %d coverR %.0f%s\n",
          bx, by, lines[k].dist, want + 1, s_blockInstances[i],
          s_cover.empty() ? -1 : (int)s_cover[i].state,
          s_cover.empty() ? 0.0f : s_cover[i].radius, levels);
  }
}

void Invalidate(void) {
  s_generation++;
  s_requested.clear();
  {
    std::lock_guard<std::mutex> lock(s_doneMutex);
    s_proxyDone.clear();
    for (size_t i = 0; i < s_tileDone.size(); i++)
      delete s_tileDone[i];
    s_tileDone.clear();
  }
  for (int level = 0; level < LEVELS; level++) {
    if ((int)s_batches[level].size() != NUM_BLOCK_SLOTS)
      continue;
    for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
      Batch &batch = s_batches[level][i];
      if (BatchDrawable(batch))
        DestroyBatch(batch);
      batch.state = BATCH_EMPTY;
      batch.pending.clear();
      batch.job = 0;
    }
    FreeLevelProxies(level);
  }
  s_instances.clear();
  for (int i = 0; i < NUM_BLOCK_SLOTS; i++) {
    s_blockInstances[i] = 0;
    s_tileInstances[i].clear();
  }
  s_wantList.clear();
  s_wantNext.clear();
  s_seedPending = false;
  s_atlasBytes = 0;
  s_atlasTiles = 0;
  s_atlasSkips = 0;
  // The crate drops what it clustered and keeps the level's immutable inputs,
  // so a switch does not re-register 2,000 silhouettes to throw them away.
  LodGenRust::Invalidate();
  for (size_t i = 0; i < s_rustProxy.size(); i++)
    s_rustProxy[i] = RUST_PROXY_NONE;
  // The texture copies are kept: they are plain pixel arrays, a mode switch
  // does not touch the dictionaries, and re-reading six hundred textures out of
  // the device is what made a switch take half a minute to fill the map again.
  // A level reload can reuse an address for a different texture, which the name
  // check in TextureOf catches.
}

void Shutdown(void) {
  Invalidate();
  StopWorkers();
  LodGenRust::Destroy();
  // The boot capture is the one part of the chain that is not rebuilt from any
  // file: it belongs to the level that was loaded, and the next level load
  // captures its own.
  FreeSilhouettes();
  s_textureByPtr.clear();
  s_textureBytes = 0;
  {
    std::lock_guard<std::mutex> lock(s_doneMutex);
    s_proxyDone.clear();
    for (size_t i = 0; i < s_tileDone.size(); i++)
      delete s_tileDone[i];
    s_tileDone.clear();
  }
}
} // namespace LodGen
