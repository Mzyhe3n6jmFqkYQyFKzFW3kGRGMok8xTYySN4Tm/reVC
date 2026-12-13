#include "common.h"

#include <chrono>
#include <algorithm>
#include <vector>

#include "debugmenu.h"
#include "Entity.h"
#include "FileMgr.h"
#include "Game.h"
#include "Lights.h"
#include "main.h"
#include "Ped.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Shadows.h"
#include "Timer.h"
#include "Timecycle.h"
#include "World.h"

#include "CoralHDR.h"
#include "CoralShadow.h"

#ifdef RW_VULKAN
// Declared here the way the Vulkan half of Coral declares its entry points: the
// header that owns it is the backend's, and this file is compiled for all of
// them. The depth readback is the one diagnostic that reads the image the
// shader samples rather than the colour copy the probes read.
namespace rw {
namespace vulkan {
void requestDepthReadback(Raster *cameraTexture);
// The same readback at named texture coordinates instead of four fixed places,
// so the probe's own uv can be looked up in the image the shader samples.
void requestDepthSamples(Raster *cameraTexture, const float *uvs, int32 count,
                         const char *tag);
// The whole image the shaded pass samples, written as a PGM.
void requestDepthImage(Raster *cameraTexture, const char *path);
// The caster pass's own vertex ring: see the comment in rwvulkan.h.
void casterVertexPass(bool32 on);
uint64 casterRingBytes(void);
uint64 casterRingCapacity(void);
uint64 casterRingOverflows(void);
void objSetCasterAlpha(int32 func, uint32 ref);
bool32 objCasterHasAlpha(Raster *raster);
}
} // namespace rw
#endif

// The name-list reader, declared where it is used: the same shape luaconsole.cpp
// uses, because the engine owns the settings table and this file only reads it.
extern bool ReadIniIfExists(const char *cat, const char *key, char *out,
                            int size);

// One value straight from revc.toml, the same read the rest of the engine does
// for a setting it needs before the menu has loaded its table.
bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

// One value out of the settings table LoadINISettings loaded, the same view the
// rest of the engine acts on and writes back. Used for [Debug] ShadowProbe,
// which is not this module's setting: see ReadSettings.
bool ReadIniIfExists(const char *cat, const char *key, bool *out);

namespace CoralShadow {

// 1024 over 150 m is one texel per 15 cm, an edge the eye does not see the
// stairs in; the depth range leaves room for a tower on top of the square.
// The map's default is 4096 because the edge's stair-step is texel size, measured
// rather than assumed: at the hotel wall the same crop at 2048 and at 4096 shows
// the step roughly halving (ref/wall-pair.png), and the projection's extent is
// not implicated. It costs memory - 64 MB instead of 16 - and no code.
static const uint32 DEFAULT_RESOLUTION = 4096;
static const uint32 DEFAULT_DISTANCE = 150;
static const uint32 MIN_RESOLUTION = 256;
static const uint32 MAX_RESOLUTION = 4096;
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
// pass costs roughly a microsecond per thousand vertices in the software path,
// so this is the frame's ceiling: 400k is 400 us there and free on Direct3D 12,
// where each caster is its own GPU draw.
//
// It used to be 120000, and that ceiling - not the shading - was what made the
// hotel courtyard look unshadowed on BOTH backends:
//   D3D9, 120k:  143 casters, 120000 vertices, yard 86.1 -> 70.8 (lit)
//   D3D9, 400k:  310 casters, 183255 vertices, yard 84.1 -> 16.6/27.6/33.1
//   D3D12, 400k:                                yard 83.1 -> 16.6/27.4/32.7
// The big buildings are the casters that matter and they were being cut, so the
// yard in the reference frame was an artefact of the budget. With the ceiling at
// 400k the two backends agree on that paving to 0.2 of a level. The importance
// ordering in the gather means that when this ceiling is reached it is far props
// that go, not the building next to the camera.
static const int32 MAX_PASS_VERTICES = 400000;

// The near map: 512 over 40 m, so 7.8 cm of ground per texel, twice the far
// map's detail, and it is cleared and drawn every frame because what it holds
// moves. Vehicles only, so 60k vertices is a ceiling a street cannot reach: a
// car is one to two thousand.
static const uint32 NEAR_RESOLUTION = 512;
static const float NEAR_BOX = 40.0f;
static const int32 NEAR_MAX_VERTICES = 60000;

struct Light {
  CVector at;    // the direction the light travels
  CVector right; // the axes of the map's own image plane
  CVector up;
  CVector eye; // where the light camera stands
  float halfSize;
  float depth;    // metres along `at`, from the eye
  float eyeAlong; // dot(eye, at), the zero of the depth
  float uSign;    // which way the raster's u axis runs, per backend
  float vSign;    // which way the raster's v axis runs, per backend
  float matrix[16];
};

static bool ms_settingsRead;
static bool ms_enabled; // the switch: [Coral] Shadow, or the menu row
static uint32 ms_resolution = DEFAULT_RESOLUTION;
static uint32 ms_distance = DEFAULT_DISTANCE;

static RwCamera *ms_camera;
static RwTexture *ms_texture;

// The near map: its own camera and raster, and the switch that lets one run
// measure the same frame with it on and off.
//
// ON by default, because it is the only map that can hold a person. The far map
// covers 150 m with 1024 texels - 0.146 m each - so a body 0.39 m wide is three
// texels under a 12-tap ring wider than it is, and a ped in the far map reads as
// a smudge at the best of times; with the near map off there is no ped shadow at
// all. `ShadowNear = 0` under [Coral] puts the cheap map back, and with it the
// far map's moving casters and their ghosts.
//
// Two things had to be fixed before it could put a car's shadow under the car,
// and both were measured rather than guessed. The orientation: the texture
// coordinate a light camera actually writes is mirrored on both axes on D3D9 and
// on one on GL3, and BuildLight carries both signs - the probe's "agree" line
// measures them, and reads the clear value with either one reversed. And the
// pass leaving the frame unable to draw the world: Coral's sky set its "no depth
// write" through librw's state cache without flushing it, so after a pass the
// sky's quad wrote depth over the frame and every world draw behind it lost a
// depth test (coral_d3d9.cpp flushes before the sky now).
//
// The cost, measured in a Release build at 2560x1440 with two parked cars and the
// player standing: 274 fps against the far map's 323, and the near pass itself is
// 167 us (8 ns a vertex) of that ~3.2 ms frame. It is not free and it is not a
// millisecond. [Debug] ShadowProbe = 1 prints the pass's own microseconds every
// second, so the number this default is judged on is measured, not remembered.
static RwCamera *ms_nearCamera;
static RwTexture *ms_nearTexture;
static bool ms_nearEnabled;
static bool ms_nearRendered;
static Light ms_nearLight;
static int32 ms_nearVertices;
static int32 ms_nearAtomics;
static int32 ms_nearMicros;
static int32 ms_nearDropped;
static int32 ms_nearVehicles;
static int32 ms_nearEmittedNow; // vehicles that reached the map, per the last pass
static int32 ms_pedsSeen;       // peds offered to the pass being drawn
static int32 ms_pedsEmitted;    // ... and how many reached it
static int32 ms_nearGatherUs;   // the near pass's two halves, for the probe
static int32 ms_nearFlushUs;
// Where the gather goes: the per-vertex transform (model to world, with the
// bones for a skinned atomic) and the per-triangle push into the batch. The
// device draw can only remove the second one, so the split decides whether it is
// worth building.
static int64 ms_gatherTransformUs;
static int64 ms_gatherPushUs;
static int32 ms_nearTransformUs;
static int32 ms_nearPushUs;
static int32 ms_lastGatherUs;   // what the last DrawMap call spent where
static int32 ms_lastFlushUs;

static bool ms_rendered;   // the depth pass ran for this frame
static int32 ms_bigLogged; // big casters logged this pass

// The ten casters whose own vertices reach highest in world space. A model's
// sphere says nothing about where its vertices are - cdseabed03 is 136 m below
// ground with a 352 m radius - so the lid has to be found by transforming the
// geometry, which this pass already does for every vertex it draws.
struct WorldBound {
  const char *name;
  int32 serial;
  int32 vertices;
  float mn[3], mx[3];
};
static WorldBound ms_bounds[10];
static int32 ms_boundCount;
// The same measurement without the square: the six casters whose own vertices
// reach highest anywhere in the map. The square filter answers "what is over
// this point", which is the right question once the lid is known; this answers
// "what is in the map at all, and how high", which is the question before it.
static WorldBound ms_tallest[6];
static int32 ms_tallestCount;
// The square the table is about: a mesh 100 m east can be the highest thing in
// the map and shade only its neighbour, so the table is filtered to casters
// whose own x/y box contains this point.
static float ms_boundX = 76.0f;
static float ms_boundY = -858.0f;

static void RecordWorldBound(const char *name, int32 serial, int32 vertices,
                             const float mn[3], const float mx[3]) {
  if (name == nil)
    return;
  // The unfiltered list first: it is what names a lid that spans the map.
  {
    int32 at = ms_tallestCount;
    for (int32 i = 0; i < ms_tallestCount; i++)
      if (mx[2] > ms_tallest[i].mx[2]) {
        at = i;
        break;
      }
    if (at < 6) {
      for (int32 j = 5; j > at; j--)
        ms_tallest[j] = ms_tallest[j - 1];
      ms_tallest[at].name = name;
      ms_tallest[at].serial = serial;
      ms_tallest[at].vertices = vertices;
      for (int32 k = 0; k < 3; k++) {
        ms_tallest[at].mn[k] = mn[k];
        ms_tallest[at].mx[k] = mx[k];
      }
      if (ms_tallestCount < 6)
        ms_tallestCount++;
    }
  }
  if (mx[0] < ms_boundX || mn[0] > ms_boundX || mx[1] < ms_boundY ||
      mn[1] > ms_boundY)
    return; // not over the square being asked about
  int32 at = ms_boundCount;
  for (int32 i = 0; i < ms_boundCount; i++)
    if (mx[2] > ms_bounds[i].mx[2]) {
      at = i;
      break;
    }
  if (at >= 10)
    return;
  for (int32 j = 9; j > at; j--)
    ms_bounds[j] = ms_bounds[j - 1];
  ms_bounds[at].name = name;
  ms_bounds[at].serial = serial;
  ms_bounds[at].vertices = vertices;
  for (int32 k = 0; k < 3; k++) {
    ms_bounds[at].mn[k] = mn[k];
    ms_bounds[at].mx[k] = mx[k];
  }
  if (ms_boundCount < 10)
    ms_boundCount++;
}

static void LogWorldBounds(void) {
  for (int32 i = 0; i < ms_tallestCount; i++) {
    const WorldBound &b = ms_tallest[i];
    LOGD(LOGCAT_RENDERER,
         "coral shadow tall %d: %s serial %d verts %d | x %.1f..%.1f "
         "y %.1f..%.1f z %.1f..%.1f\n",
         i, b.name, b.serial, b.vertices, b.mn[0], b.mx[0], b.mn[1], b.mx[1],
         b.mn[2], b.mx[2]);
  }
  ms_tallestCount = 0;
  for (int32 i = 0; i < ms_boundCount; i++) {
    const WorldBound &b = ms_bounds[i];
    LOGD(LOGCAT_RENDERER,
         "coral shadow bound %d: %s serial %d verts %d | x %.1f..%.1f "
         "y %.1f..%.1f z %.1f..%.1f\n",
         i, b.name, b.serial, b.vertices, b.mn[0], b.mx[0], b.mn[1], b.mx[1],
         b.mn[2], b.mx[2]);
  }
  ms_boundCount = 0;
}
static bool ms_probe;      // [Debug] ShadowProbe: log what reached the map
static float ms_boundFlag; // texelSize[3] as the last bind published it
static uint64 ms_ringOverflowsSeen; // the backend's counter, as last printed
static Constants ms_constants;

// A few vertices of a depth pass, kept as world position plus the depth the
// encoder gave them. Reading the raster back at the texture coordinate the map's
// matrix gives those same positions is what tells "the raster and the matrix
// describe one box" from "each describes its own": if they agree, the stored
// depth at that texel is the vertex's own depth, in metres. Both maps keep their
// own eight, so one line can compare them.
static const int32 MARK_COUNT = 8;
struct Mark {
  CVector world;
  float q; // the depth the encoder stored for it, 0..1
};
static Mark ms_marks[2][MARK_COUNT]; // [0] far, [1] near
static int32 ms_markCount[2];
static int32 ms_markSeen[2]; // vertices walked since the list started
static int32 ms_markSlot;    // which list the pass being drawn fills
// The light each list was encoded with. The far map is cached, so the frame that
// reads its marks is usually not the frame that built them: the matrix has to be
// the one the raster was drawn with, or the comparison is between a map and a
// box that moved since.
static Light ms_markLight[2];

// What the engine asked for a blob shadow, since the last probe line. Only
// counted while ms_probe is on: the point of the line is to say whether the
// store calls the engine makes are the ones the probe expects, and it costs
// nothing when nobody asks.
static const int32 PROBE_NEAREST = 3;
struct StoreProbe {
  int32 asked;    // vehicles that called StoreShadowForVehicle
  int32 stored;   // ... and got a blob, drawn or static
  int32 strength; // the timecycle strength they were offered
  int32 nearestCount;
  struct {
    char name[24];
    float dist;
  } nearest[PROBE_NEAREST];
};
static StoreProbe ms_storeProbe;
static uint32 ms_storeProbeLast; // when the last store line was written

// This frame's sun, straight out of CTimeCycle.
static CVector ms_sunDir;    // towards the sun
static CVector ms_sunColour; // the directional light's colour
static float ms_sunStrength; // 0..1, the alpha the engine gives its own shadows

// The light of the pass, rebuilt every RenderDepth.
static Light ms_light;
static CVector ms_cachedCell; // the cell the cached map was built for
static bool ms_haveCell;
static int32 ms_framesInCell;   // ms since the cell changed (the settle window)
static uint32 ms_settleStart;   // when that window opened
static int32 ms_cachedAtomics;  // casters the cached map was built from
// A checksum of the casters' identities, beside their count: two builds with the
// same count and a different sum are a different set, and that is what a shadow
// that grows on a static scene looks like from the inside.
static uint32 ms_passCasterSum;
static uint32 ms_cachedCasterSum;
static int32 ms_cachedVertices; // vertices the cached map was built from

// The batch the pass draws through and the scratch the transform needs. Static
// because the pass is single threaded and runs once a frame.
//
// The class of defect these batches are exposed to, because it cost a night: a
// draw is *recorded* into the frame's command buffer and reads its vertices when
// the frame is submitted, not when it is encoded. Any vertex data that shares a
// ring with the frame's own draws is therefore overwritten before it is read,
// and the draw silently renders the *later* geometry - here, the scene's, which
// re-projected through the light became a lid 60..200 m up that no gather had
// put there. A pass that uploads more than its slot is not slow; it is wrong.
// The pass now uploads to its own ring (rw::vulkan::casterVertexPass) and DrawMap
// asserts the ring's use against its capacity after every pass.
static RwIm3DVertex ms_batch[MAX_BATCH];
static int32 ms_batchCount;
static bool ms_batchSaid; // the pass's camera line was printed once
static std::vector<RwV3d> ms_world; // one atomic's vertices, in world space
static std::vector<RwMatrix> ms_bones;

// What the last pass cost and what it drew. The vertex budget is the frame
// time's ceiling: past it a caster is dropped, because a shadow map that costs
// a millisecond is worth a distant roof that is missing from its edge.
static int32 ms_passVertices;
static int32 ms_passAtomics;
static int32 ms_passMicros;
static int32 ms_droppedVertices;
// What the budget refused, by class of caster. A budget that spends its vertices
// on props and drops the building next to the camera produces a picture that
// looks like a renderer which cannot cast, and for hours that is exactly what was
// being chased, so the drops are counted where they happen.
enum CasterClass { CASTER_MOVING = 0, CASTER_BUILDING, CASTER_PROP, NUM_CASTER_CLASSES };
static int32 ms_currentClass = CASTER_PROP;
static int32 ms_droppedByClass[NUM_CASTER_CLASSES];
static int32 ms_oversizeCulled;
static char ms_skipName[40];   // one model left out of the map, by name
static int32 ms_skipped;       // entities that skip removed this pass
static int32 ms_vehiclesSeen, ms_vehiclesEmitted, ms_vehiclesDropped;
// What the pass being drawn takes: the gather's filter (the near map takes only
// what moves), its vertex budget, and whether its biggest casters are recorded
// (only the far map's are, so the near pass cannot overwrite the answer).
static bool ms_movingOnly;
static const Light *ms_passLight = &ms_light; // the map being drawn
static int32 ms_passBudget = MAX_PASS_VERTICES;
static bool ms_passRecord;
static bool ms_entityTruncated; // the entity being walked lost triangles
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

// [Debug] ShadowSkip: comma-separated substrings of model names the depth pass
// must not draw. A caster that is not one is the whole "everything is shadowed"
// family: a vegetation billboard, a cloud plane or a water plate drawn into the
// map without the alpha test that makes it look like leaves or haze in the
// picture becomes a solid lid over every street under it. The list is a test
// hook first - it says which model is the lid - and a setting after that.
static char ms_skip[128];

static bool SkippedModel(const char *name) {
  if (name == nil)
    return false;
  // LODGen's impostors are far geometry: hundreds of metres wide, smooth, and in
  // a pass that ignores every render state the colour pass used to fade them, a
  // lid over whole streets. Casters are near geometry, so the family goes -
  // by its own name prefix, which is what LodGen builds them with.
  if (tolower((unsigned char)name[0]) == 'l' &&
      tolower((unsigned char)name[1]) == 'o' &&
      tolower((unsigned char)name[2]) == 'd')
    return true;
  if (ms_skip[0] == '\0')
    return false;
  const char *p = ms_skip;
  while (*p) {
    const char *start = p;
    while (*p && *p != ',')
      p++;
    int32 n = (int32)(p - start);
    if (n > 0) {
      // A substring, case-insensitive: model names are not uniform in case and
      // "veg" has to match "washpshoutveg" wherever it sits in the name.
      int32 hits = 0;
      for (const char *s = name; *s; s++) {
        hits = 0;
        while (hits < n && s[hits] &&
               tolower((unsigned char)s[hits]) ==
                   tolower((unsigned char)start[hits]))
          hits++;
        if (hits == n)
          return true;
      }
    }
    if (*p == ',')
      p++;
  }
  return false;
}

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
  // The near map is ON unless the file says otherwise, because it is the only
  // map that can hold a person: the far map is 0.146 m per texel, so a 0.39 m
  // wide body is three texels under a 12-tap ring wider than he is, and a ped in
  // it reads as a smudge. Shipping the near map off ships no ped shadow at all.
  // `ShadowNear = 0` under [Coral] turns it off and keeps the far map's cheap
  // moving casters (and their ghosts) instead.
  //
  // THE ROW TO QUOTE: `ShadowNear` = 1 (this default) at 274 fps of a 323 fps
  // reference, with the near pass at 167 us of a ~3.2 ms frame - Release build,
  // 2560x1440, one fixed camera, two parked cars and the player standing, the two
  // rows alternating so the machine's load hits both, 24 samples each. The
  // reference is `ShadowNear = 0`, which is the far map alone. A later reader who
  // sees "15%" and wonders whether the near map is worth it should weigh it
  // against that pair, not against the Debug numbers below.
  //
  // Release also reproduces the Debug picture, which is what makes those numbers
  // usable: four runs at one camera and one hour (debug, debug, release, release)
  // give the same factors at a car's wheels to the hundredth (0.42 near-only,
  // 0.00 combined, 1.00 three metres away) and the whole frame to 0.19 mean levels
  // across builds against 0.17 within a build - the world moves more between two
  // launches than the optimiser does.
  //
  // Those are Release numbers. The 1177 us pass, the 55 ns a vertex and the
  // 300 -> 222 fps that this decision was first argued with were all from a Debug
  // build: same code, /Od, no inlining. Any cost quoted here has to name the
  // build, or the next reader compares a Debug measurement with a Release frame
  // and concludes the near map is four times more expensive than it is.
  if (ReadSettingFromFile("revc.toml", "Coral", "ShadowNear", &value))
    ms_nearEnabled = value != 0;
  else
    ms_nearEnabled = true;
  // The probe is the one key here that belongs to the run, not to this module:
  // it is read from the table the engine loaded, so the value is the one every
  // other system sees, and nothing writes it back (a save that echoed the
  // runtime switch would overwrite the next run's file with this run's
  // toggle). Set by hand as `ShadowProbe = 1` under [Debug].
  bool probe = false;
  if (ReadIniIfExists("Debug", "ShadowProbe", &probe))
    ms_probe = probe;
  ReadIniIfExists("Debug", "ShadowSkip", ms_skip, sizeof(ms_skip));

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

  // Which way the raster's u and v axes run, measured rather than assumed. The
  // camera is placed from right/up/at like any RenderWare camera, but librw's
  // D3D9 and GL3 beginUpdate build the view matrix with x negated (it is how the
  // engine's own left-handed frames are read), and the two backends put texture
  // v on opposite ends of the framebuffer. So the texture coordinate a world
  // position lands on is NOT the one right/up alone give:
  //
  //   D3D9  u = 0.5 - alongRight/span, v = 0.5 - alongUp/span   (both mirrored)
  //   GL3   u = 0.5 - alongRight/span, v = 0.5 + alongUp/span   (v the other way)
  //
  // Those four numbers are not derived from taste: the probe's "agree" line
  // encodes the pass's own vertices, reads the raster back at the coordinate the
  // matrix gives them, and prints all four sign combinations in metres. A
  // caster is at 0 (its own surface) only in the combination above - with the
  // signs the wrong way round it reads the clear value, metres away.
  light.uSign = -1.0f; // the same on both backends: librw mirrors x in the view
#ifdef RW_GL3
  light.vSign = 1.0f;
#else
  light.vSign = -1.0f;
#endif

  float invSpan = 1.0f / (2.0f * halfSize);
  float invDepth = 1.0f / depth;
  float *m = light.matrix;

  m[0] = light.right.x * light.uSign * invSpan;
  m[1] = light.right.y * light.uSign * invSpan;
  m[2] = light.right.z * light.uSign * invSpan;
  m[3] = 0.5f - light.uSign * DotProduct(light.eye, light.right) * invSpan;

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
// world position again, which is what makes the matrix checkable. The two signs
// are the raster's, so a coordinate read off the map comes back to the world
// point it was written from.
static CVector Unproject(const Light &light, float u, float v, float d) {
  float alongRight = light.uSign * (u - 0.5f) * 2.0f * light.halfSize +
                     DotProduct(light.eye, light.right);
  float alongUp = light.vSign * (v - 0.5f) * 2.0f * light.halfSize +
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

// One map's camera, colour raster and texture: the two maps differ only in size,
// so this is written once.
static bool CreateMap(uint32 size, RwCamera **cameraOut, RwTexture **textureOut) {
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
  // encoding, not a quality choice. The PCF takes its taps itself.
  RwTextureSetFilterMode(texture, rwFILTERNEAREST);

  *cameraOut = camera;
  *textureOut = texture;
  return true;
}

static void DestroyMap(RwCamera **camera, RwTexture **texture) {
  if (*camera == nil)
    return;
  RwRaster *z = RwCameraGetZRaster(*camera);
  RwRaster *colour = RwCameraGetRaster(*camera);
  RwFrame *frame = RwCameraGetFrame(*camera);

  if (z != nil)
    RwCameraSetZRaster(*camera, nil);
  if (colour != nil)
    RwCameraSetRaster(*camera, nil);
  if (frame != nil) {
    RwCameraSetFrame(*camera, nil);
    RwFrameDestroy(frame);
  }
  if (*texture != nil) {
    RwTextureSetRaster(*texture, nil);
    RwTextureDestroy(*texture);
    *texture = nil;
  }
  if (colour != nil)
    RwRasterDestroy(colour);
  if (z != nil)
    RwRasterDestroy(z);

  RwCameraDestroy(*camera);
  *camera = nil;
}

static void DestroyResources(void) {
  DestroyMap(&ms_camera, &ms_texture);
  DestroyMap(&ms_nearCamera, &ms_nearTexture);

  ms_rendered = false;
  ms_nearRendered = false;
  ms_cached = false;
}

static bool EnsureResources(void) {
  if (ms_camera != nil && ms_nearCamera != nil)
    return true;

  uint32 size = RasterSize();
  if (ms_camera == nil && !CreateMap(size, &ms_camera, &ms_texture))
    return false;
  if (ms_nearCamera == nil &&
      !CreateMap(NEAR_RESOLUTION, &ms_nearCamera, &ms_nearTexture))
    return false;

  ms_constants.texelSize[0] = 1.0f / (float)size;
  ms_constants.texelSize[1] = 1.0f / (float)size;
  ms_constants.texelSize[2] = (float)size;
  ms_constants.texelSize[3] = 0.0f;
  ms_constants.bias[0] = BIAS;
  ms_constants.bias[1] = SLOPE_BIAS;

  ms_constants.nearTexelSize[0] = 1.0f / (float)NEAR_RESOLUTION;
  ms_constants.nearTexelSize[1] = 1.0f / (float)NEAR_RESOLUTION;
  ms_constants.nearTexelSize[2] = (float)NEAR_RESOLUTION;
  ms_constants.nearTexelSize[3] = 0.0f;
  ms_constants.nearBias[0] = BIAS;
  ms_constants.nearBias[1] = SLOPE_BIAS;
  ms_rendered = false;
  ms_nearRendered = false;
  return true;
}

//
// The depth pass
//

static void FlushBatch(void) {
  if (ms_batchCount == 0)
    return;
  // The immediate-mode path projects through `engine->currentCamera`. The pass
  // begins the light's camera before it draws, so that pointer is the map's
  // camera - unless the begin did not take, in which case every caster is
  // projected by the *scene* camera into the light's raster: a map of the
  // street in perspective, which reads as a lid over everything under the sun.
  // One line per map, because this is the one matrix the pass cannot check by
  // arithmetic.
  {
    static bool &saidThisPass = ms_batchSaid;
    if (!saidThisPass) {
      saidThisPass = true;
      rw::Camera *now = (rw::Camera *)rw::engine->currentCamera;
      LOGD(LOGCAT_RENDERER,
           "coral shadow batch: current camera %p shadow %p scene %p | proj "
           "%.6f %.6f view %.1f %.1f %.1f | light eye %.1f %.1f %.1f\n",
           (void *)now, (void *)ms_camera, (void *)Scene.camera,
           now ? now->devProj.right.x : 0.0f, now ? now->devProj.at.z : 0.0f,
           now ? now->devView.pos.x : 0.0f, now ? now->devView.pos.y : 0.0f,
           now ? now->devView.pos.z : 0.0f, ms_passLight->eye.x,
           ms_passLight->eye.y, ms_passLight->eye.z);
    }
  }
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

// The depth of one vertex, in the map being drawn, packed into the two colour
// bytes the shader decodes. `ms_passLight`, not `ms_light`: the near map has its
// own eye and depth range, and encoding a vertex against the far light while the
// raster's depth is the near camera's is a map whose colour and z disagree -
// which reads as a shadow in the wrong place on one map and none on the other.
static void PushVertex(const RwV3d &p) {
  const Light &L = *ms_passLight;
  float along = p.x * L.at.x + p.y * L.at.y + p.z * L.at.z;
  float q = (along - L.eyeAlong) / L.depth;
  uint16 quantised = QuantiseDepth(q);

  RwIm3DVertexSetPos(&ms_batch[ms_batchCount], p.x, p.y, p.z);
  RwIm3DVertexSetRGBA(&ms_batch[ms_batchCount], (uint8)(quantised >> 8),
                      (uint8)(quantised & 0xFF), 0, 255);
  ms_batchCount++;

  // A spread of vertices through the pass, for the agreement line: the depth
  // this vertex was encoded with, and where the matrix says it belongs. Only
  // vertices that land inside the box are kept - a big building is gathered from
  // its origin and most of its vertices can be outside the map, and a coordinate
  // outside the map says nothing about the orientation. The stride keeps the
  // marks from all landing in the first caster's first triangle.
  int32 slot = ms_markSlot;
  if (slot >= 0 && ms_markCount[slot] < MARK_COUNT &&
      (ms_markSeen[slot]++ % 37) == 0) {
    CVector world(p.x, p.y, p.z);
    float u, v, d;
    Project(*ms_passLight, world, &u, &v, &d);
    if (u >= 0.0f && u < 1.0f && v >= 0.0f && v < 1.0f) {
      ms_marks[slot][ms_markCount[slot]].world = world;
      ms_marks[slot][ms_markCount[slot]].q = q;
      ms_markCount[slot]++;
    }
  }
}

static void PushTriangle(int32 a, int32 b, int32 c) {
  if (ms_batchCount + 3 > MAX_BATCH)
    FlushBatch();
  ms_passVertices += 3;
  PushVertex(ms_world[a]);
  PushVertex(ms_world[b]);
  PushVertex(ms_world[c]);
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
// `light` is the map being drawn: the near map's box is a quarter as wide, and
// testing it against the far one would hand it casters it will only clip.
static bool CasterVisible(const Light &light, RwMatrix *ltm, RwSphere *sphere) {
  if (sphere == nil)
    return true;
  RwV3d centre;
  RwV3dTransformPoints(&centre, &sphere->center, 1, ltm);
  float sx = ltm->right.x, sy = ltm->right.y, sz = ltm->right.z;
  float scale = Sqrt(sx * sx + sy * sy + sz * sz);
  float radius = sphere->radius * (scale > 1e-4f ? scale : 1.0f);

  CVector c(centre.x, centre.y, centre.z);
  float alongRight = DotProduct(c, light.right) - DotProduct(light.eye, light.right);
  float alongUp = DotProduct(c, light.up) - DotProduct(light.eye, light.up);
  float alongAt = DotProduct(c, light.at) - light.eyeAlong;

  // A caster wider than the map is a stand-in, not a building: its silhouette
  // would be one block thrown across the whole box. Allowing them in darkened
  // the hotel courtyard to 16.6 where Direct3D 9 has 70.8, so they are refused
  // by their own bounds rather than by a longer list.
  if (radius > light.halfSize) {
    ms_oversizeCulled++;
    return false;
  }

  float limit = light.halfSize + radius;
  if (Abs(alongRight) > limit || Abs(alongUp) > limit)
    return false;
  return alongAt > -radius && alongAt < light.depth + radius;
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
void CasterSignature(int32 *count, uint32 *sum) {
  if (count)
    *count = ms_cachedAtomics;
  if (sum)
    *sum = ms_cachedCasterSum;
}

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

// The batch's material. One batch carries one texture and one alpha reference, so
// a change of material has to be a draw: a leaf billboard's quad must be tested
// against its own texture's alpha, or the whole rectangle casts a lid. Opaque
// materials take the same path - their alpha is 255, so the test discards
// nothing - which keeps one code path for both.
static RpMaterial *ms_batchMaterial;
static int32 ms_alphaAtomics; // atomics whose batch carried a texture
static int32 ms_batchDraws;   // batches this pass (the flush's own count)

// The caster set of the last pass, for the shutter line: two shots whose counts
// differ were drawn from different scenes, and a delta between them is a delta of
// two worlds.
void CasterStats(int32 *batches, int32 *vertices) {
  if (batches) *batches = ms_batchDraws;
  if (vertices) *vertices = ms_passVertices;
}
static int32 ms_alphaLogs;    // the first few batches, printed once

static void UseCasterMaterial(RpMaterial *material) {
  if (material == ms_batchMaterial)
    return;
  FlushBatch();
  ms_batchMaterial = material;
  ms_batchDraws++;
  RwRaster *raster = material != nil && material->texture != nil
                         ? material->texture->raster
                         : nil;
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, raster);
#ifdef RW_VULKAN
  // The test applies only where the raster has an alpha channel, from the
  // backend's own record - the same answer covers a compressed texture, whose
  // mask is not in its format bits. An opaque raster takes func = 0 and behaves
  // exactly as it does in the colour pass. The reference is the engine's own
  // 0x80 and is not tuned to a pose.
  bool alpha = raster != nil && rw::vulkan::objCasterHasAlpha(raster) != 0;
  rw::vulkan::objSetCasterAlpha(alpha ? 1 : 0, alpha ? 0x80 : 0);
  if (alpha)
    ms_alphaAtomics++;
  // The quadruple, for the first three batches: material, func, ref and the
  // raster. A key that matches nothing and an effect that does nothing are
  // indistinguishable without it.
  if (ms_probe && ms_alphaLogs < 3) {
    ms_alphaLogs++;
    LOGD(LOGCAT_RENDERER,
         "coral shadow batch %d: material %p func %d ref %d raster %p "
         "hasAlpha %d\n",
         ms_alphaLogs, (void *)material, alpha ? 1 : 0, alpha ? 0x80 : 0,
         (void *)raster, alpha ? 1 : 0);
  }
#endif
}

static void EmitAtomic(RpAtomic *atomic) {
  if (atomic == nil)
    return;
  if (ms_passVertices >= ms_passBudget) {
    ms_droppedByClass[ms_currentClass]++;
    return; // the pass's budget is spent
  }
  RpGeometry *geo = RpAtomicGetGeometry(atomic);
  if (geo == nil)
    return;
  // An instanced geometry is marked NATIVE, but its vertices are still in
  // memory: every instance callback, the skin one included, reads them from the
  // morph target and uploads a copy rather than moving them. A skinned caster is
  // therefore readable here - the pose comes from BuildBones, not from the
  // uploaded copy - and only a rigid NATIVE geometry is skipped, where reading is
  // pointless rather than impossible.
  if ((RpGeometryGetFlags(geo) & rpGEOMETRYNATIVE) &&
      RpSkinGeometryGetSkin(geo) == nil)
    return;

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
  if (!CasterVisible(*ms_passLight, ltm, sphere))
    return;

  ms_passAtomics++;
  // The identity, not only the count: a name hashed and summed is a signature a
  // shutter line can compare between two shots, and it is what says whether the
  // streamer added a caster while nothing in the picture moved.
  {
    uint32 h = 2166136261u;
    const char *name = ms_currentName ? ms_currentName : "?";
    for (const char *c = name; *c; c++)
      h = (h ^ (uint8)*c) * 16777619u;
    ms_passCasterSum = (ms_passCasterSum ^ h) * 16777619u;
  }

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
  // The split is a diagnostic, and the timers it needs are not free: two clocks
  // per atomic is five microseconds of a pass that has 53 atomics, which is three
  // percent of the thing being measured. Probe on, they are taken; probe off,
  // nothing is.
  std::chrono::steady_clock::time_point xformStart, xformEnd;
  if (ms_probe) {
    xformStart = std::chrono::steady_clock::now();
  }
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
  if (ms_probe) {
    float mn[3] = {1.0e9f, 1.0e9f, 1.0e9f};
    float mx[3] = {-1.0e9f, -1.0e9f, -1.0e9f};
    for (int32 v = 0; v < numVertices; v++) {
      const RwV3d &w = ms_world[v];
      if (w.x < mn[0]) mn[0] = w.x;
      if (w.y < mn[1]) mn[1] = w.y;
      if (w.z < mn[2]) mn[2] = w.z;
      if (w.x > mx[0]) mx[0] = w.x;
      if (w.y > mx[1]) mx[1] = w.y;
      if (w.z > mx[2]) mx[2] = w.z;
    }
    RecordWorldBound(ms_currentName,
                     geo->meshHeader != nil ? geo->meshHeader->serialNum : 0,
                     numVertices, mn, mx);
  }
  if (ms_probe) {
    xformEnd = std::chrono::steady_clock::now();
  }

  // The pass's vertex budget: draw what fits, count what does not.
  int32 budget = ms_passBudget - ms_passVertices;
  int32 tris = numTriangles;
  if (tris * 3 > budget) {
    tris = budget > 0 ? budget / 3 : 0;
    ms_droppedVertices += (numTriangles - tris) * 3;
    ms_entityTruncated = true;
  }
  if (tris <= 0)
    return;
  if (ms_passRecord)
    RecordCaster(ms_currentName, tris * 3);

  for (int32 t = 0; t < tris; t++) {
    const RpTriangle &tri = triangles[t];
    if (tri.v[0] >= numVertices || tri.v[1] >= numVertices ||
        tri.v[2] >= numVertices)
      continue;
    // Mid-atomic: a geometry can carry several materials, and the leaf and the
    // trunk of one palm are two of them.
    RpMaterial *material = nil;
    if (geo->matList.numMaterials > 0 && geo->matList.materials != nil &&
        tri.matId < geo->matList.numMaterials)
      material = geo->matList.materials[tri.matId];
    UseCasterMaterial(material);
    PushTriangle(tri.v[0], tri.v[1], tri.v[2]);
  }
  if (ms_probe) {
    ms_gatherTransformUs +=
        std::chrono::duration_cast<std::chrono::microseconds>(xformEnd -
                                                             xformStart)
            .count();
    ms_gatherPushUs +=
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - xformEnd)
            .count();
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
    return;  // What moves is drawn in *both* maps while the near map is on: the near map is
  // what makes a nearby body resolvable, and the far map is what a player sees at
  // 50 m, where the near map's box has ended. A distant car with no shadow at all
  // is worse than a soft one from the coarser map, and the far map's version is
  // the ghost it always was when it stood still - it is rebuilt when the light or
  // the camera moves, not every frame.
  // (The near pass takes what moves and nothing else; the far pass takes
  // everything.)
  bool moving = ent->IsVehicle() || ent->IsPed();
  if (ms_movingOnly && !moving)
    return;
  if (HidesModel(ent->GetModelIndex()))
    return; // a fake shadow quad is not a caster
  // A one-name skip for naming a culprit: `shadow skip <model>` takes that model
  // out of the map and nothing else. Without it the only way to ask "is this
  // building the caster over that paving" is to edit and rebuild.
  if (ms_skipName[0] != '\0') {
    CBaseModelInfo *skipInfo = CModelInfo::GetModelInfo(ent->GetModelIndex());
    if (skipInfo != nil && skipInfo->GetModelName() != nil &&
        strcmp(skipInfo->GetModelName(), ms_skipName) == 0) {
      ms_skipped++;
      return;
    }
  }
  if (SkippedModel(CModelInfo::GetModelInfo(ent->GetModelIndex()) != nil
                       ? CModelInfo::GetModelInfo(ent->GetModelIndex())
                             ->GetModelName()
                       : nil))
    return; // [Debug] ShadowSkip: a billboard is not a lid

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
  bool ped = ent->IsPed();
  int32 before = ms_passVertices;
  ms_entityTruncated = false;
  if (type == rpCLUMP)
    RpClumpForAllAtomics(ent->GetClump(), EmitAtomicCB, nil);
  else if (type == rpATOMIC)
    EmitAtomic(ent->GetAtomic());
  // Emitted means the whole body reached the map. A caster the budget cut in
  // half is a body with half a shadow, and counting it as emitted is how
  // "seen 3 emitted 3" once hid the real problem.
  bool whole = !ms_entityTruncated && ms_passVertices != before;
  // A caster far bigger than the map is the shape that hides a whole court:
  // log the ones that could be a lid, by name and size, once per pass.
  if (whole && info != nil && ms_bigLogged < 24 &&
      (radius > 15.0f || ent->bIsBIGBuilding)) {
    ms_bigLogged++;
    LOGD(LOGCAT_RENDERER,
         "coral shadow: big caster %s radius %.1f pos %.1f %.1f %.1f big %d\n",
         info->GetModelName(), radius, ent->GetPosition().x,
         ent->GetPosition().y, ent->GetPosition().z,
         ent->bIsBIGBuilding ? 1 : 0);
  }
  if (vehicle) {
    ms_vehiclesSeen++;
    if (!whole)
      ms_vehiclesDropped++;
    else
      ms_vehiclesEmitted++;
  } else if (ped) {
    ms_pedsSeen++;
    if (whole)
      ms_pedsEmitted++;
  }
}

// What moves, straight from the pools: they hold exactly the vehicles and peds
// and nothing else, so the pass no longer walks every body in a 32 m circle to
// find the handful that are casters, and a sphere test against the light's box
// rejects most of the pool before its geometry is touched. That matters with
// 600-odd peds alive and a handful within reach.
//
// It is not, as it turned out, where the time goes: measured at one spot with
// three casters, the gather was 956-1745 us before this and 1181-1608 us after,
// and the per-vertex figure is the same ~55 ns in both. The cost is handing each
// vertex to the immediate-mode batch, not finding it. The pool route stays
// because it is the correct set and the walk would grow with the entity count,
// but a pass this size needs the vertices drawn on the device to get cheaper.
static void GatherMoving(const CVector &centre, float reach) {
  CVehiclePool *vehicles = CPools::GetVehiclePool();
  if (vehicles != nil) {
    int32 count = vehicles->GetSize();
    for (int32 i = 0; i < count; i++) {
      CVehicle *vehicle = vehicles->GetSlot(i);
      if (vehicle != nil)
        DrawEntity(vehicle, centre, reach);
    }
  }
  CPedPool *peds = CPools::GetPedPool();
  if (peds != nil) {
    int32 count = peds->GetSize();
    for (int32 i = 0; i < count; i++) {
      CPed *ped = peds->GetSlot(i);
      // A ped inside a car is drawn seated inside the car's own shadow; his
      // bind-pose clump would put a standing shadow across the roof.
      if (ped != nil && !ped->bInVehicle)
        DrawEntity(ped, centre, reach);
    }
  }
}

// The world's bodies, taken from the sector lists the renderer scans and from
// the big buildings, which live in their own lists. The generated far field is
// not here: those chunks are not entities and the map does not need them.
static void GatherEntities(const CVector &centre, float reach) {
  // Importance, in the order a person would name it: the buildings around the
  // camera first, then the props. The budget used to stop in the middle of the
  // sector walk, so at the hotel courtyard it kept the lamp posts and the palm
  // trees and dropped the hotel - the one caster the picture was about - and the
  // yard came out unshadowed while the frame around it darkened. A budget that
  // drops near geometry to keep far geometry is worse than no budget.
  //
  // Nearest first inside each class, so when something has to go it is the
  // farthest of its kind, not whatever the list happened to reach last.
  struct Candidate {
    CEntity *entity;
    float dist2;
  };
  static std::vector<Candidate> candidates;

  candidates.clear();
  for (int32 level = 0; level < NUM_LEVELS; level++) {
    for (CPtrNode *node = CWorld::GetBigBuildingList((eLevelName)level).first;
         node != nil; node = node->next) {
      CEntity *entity = (CEntity *)node->item;
      if (entity == nil)
        continue;
      const CVector &p = entity->GetPosition();
      float dx = p.x - centre.x, dy = p.y - centre.y, dz = p.z - centre.z;
      candidates.push_back({entity, dx * dx + dy * dy + dz * dz});
    }
  }
  std::sort(candidates.begin(), candidates.end(),
            [](const Candidate &a, const Candidate &b) {
              return a.dist2 < b.dist2;
            });

  ms_currentClass = CASTER_BUILDING;
  for (size_t k = 0; k < candidates.size(); k++) {
    int32 before = ms_passVertices;
    DrawEntity(candidates[k].entity, centre, reach);
    ms_bigBuildings++;
    if (ms_passVertices > before)
      ms_bigDrawn++;
  }

  // Then the world's ordinary bodies, from the sector lists the renderer scans.
  ms_currentClass = CASTER_PROP;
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
      for (int32 list = 0; list < NUMSECTORENTITYLISTS; list += 2) {
        for (CPtrNode *node = sector->m_lists[list].first; node != nil;
             node = node->next)
          DrawEntity((CEntity *)node->item, centre, reach);
      }
    }
  }
}

static void PlaceCamera(RwCamera *camera, const Light &light) {
  RwFrame *frame = RwCameraGetFrame(camera);
  RwMatrix *matrix = RwFrameGetMatrix(frame);

  // The view window first: the frame's sync callback (cameraSync in librw)
  // builds the projection matrix from it, and that is what RwFrameUpdateObjects
  // below triggers. Setting it after the sync leaves the camera one frame behind
  // its own window - which is invisible at a standing camera and wrong for every
  // camera that changes size, like the two maps of different widths here.
  RwV2d window;
  window.x = light.halfSize;
  window.y = light.halfSize;
  RwCameraSetViewWindow(camera, &window);
  RwCameraSetNearClipPlane(camera, 0.05f);
  RwCameraSetFarClipPlane(camera, light.depth);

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

static void SetPassState(bool movingOnly) {
  // A new pass starts with no material bound: the pass's own state set the
  // texture to nil, so the first material has to be bound rather than assumed.
  ms_batchMaterial = nil;
  ms_alphaAtomics = 0;
  ms_batchDraws = 0;
  ms_alphaLogs = 0;
  ms_batchSaid = false;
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
  // The world's polygons are often one-sided facades and a wall seen from behind
  // still casts, so the far map draws everything twice. A vehicle is a closed
  // hull: the faces pointing away from the sun are behind the ones pointing at
  // it, so culling them keeps the same nearest surface and halves the vertices -
  // which is the whole cost of a pass this small.
  RwRenderStateSet(rwRENDERSTATECULLMODE,
                   (void *)(movingOnly ? rwCULLMODECULLBACK
                                       : rwCULLMODECULLNONE));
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
/*
 * Which way round is this raster? For each vertex the pass encoded, the map's
 * matrix gives a texture coordinate, and the raster at that coordinate is read
 * back - as published, and at the three mirrors of it. The variant whose stored
 * depth is the vertex's own depth is the orientation the sampler has to use, and
 * the difference is printed in metres of light-axis depth. This is the one
 * measurement a wrong sign cannot survive: on a drawn texel the raster holds a
 * surface, so a mirror of the coordinate lands in geometry metres away, or in
 * the clear - and the clear is counted, not averaged away.
 */
static void AgreeLine(const char *which, const Light &light, RwRaster *raster,
                      const Mark *marks, int32 count) {
  if (raster == nil || count <= 0)
    return;
  int32 w = RwRasterGetWidth(raster);
  int32 h = RwRasterGetHeight(raster);
  int32 stride = raster->stride;
  if (stride < w * 4)
    stride = w * 4;
  uint8 *pixels = RwRasterLock(raster, 0, rwRASTERLOCKREAD);
  if (pixels == nil)
    return;

  // 0 as published, 1 u flipped, 2 v flipped, 3 both.
  float sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float worst[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  int32 drawn[4] = {0, 0, 0, 0};
  int32 clear[4] = {0, 0, 0, 0};
  for (int32 i = 0; i < count; i++) {
    float u, v, d;
    Project(light, marks[i].world, &u, &v, &d);
    for (int32 k = 0; k < 4; k++) {
      float s = (k & 1) ? 1.0f - u : u;
      float t = (k & 2) ? 1.0f - v : v;
      if (s < 0.0f || s >= 1.0f || t < 0.0f || t >= 1.0f) {
        clear[k]++;
        continue;
      }
      int32 tx = Clamp((int32)(s * (float)w), 0, w - 1);
      int32 ty = Clamp((int32)(t * (float)h), 0, h - 1);
      uint8 *q = pixels + ty * stride + tx * 4;
#ifdef RW_GL3
      uint32 r = q[0], g = q[1];
#else
      uint32 r = q[2], g = q[1];
#endif
      float stored = (float)(r * 256 + g) / DEPTH_STEPS;
      if (stored >= 0.995f) {
        clear[k]++; // the clear value, so nothing was drawn there
        continue;
      }
      drawn[k]++;
      float metres = (stored - marks[i].q) * light.depth;
      if (metres < 0.0f)
        metres = -metres;
      sum[k] += metres;
      if (metres > worst[k])
        worst[k] = metres;
    }
  }
  RwRasterUnlock(raster);

  float mean[4];
  for (int32 k = 0; k < 4; k++)
    mean[k] = drawn[k] > 0 ? sum[k] / (float)drawn[k] : -1.0f;
  // The first mark on its own, so a line that disagrees says whether it is the
  // coordinate, the depth or the raster that is off.
  float u0, v0, d0;
  Project(light, marks[0].world, &u0, &v0, &d0);
  LOGD(LOGCAT_RENDERER,
       "coral shadow probe: agree %s %dx%d box %.0f m depth %.0f m, %d vertices"
       " | first uvd %.3f %.3f %.3f at world %.1f %.1f %.1f q %.3f"
       " eye %.1f %.1f %.1f at %.2f %.2f %.2f"
       " | as published drawn %d clear %d mean %.1f worst %.1f m"
       " | u flipped drawn %d clear %d mean %.1f worst %.1f m"
       " | v flipped drawn %d clear %d mean %.1f worst %.1f m"
       " | both drawn %d clear %d mean %.1f worst %.1f m\n",
       which, w, h, light.halfSize * 2.0f, light.depth, count,
       u0, v0, d0,
       marks[0].world.x, marks[0].world.y, marks[0].world.z, marks[0].q,
       light.eye.x, light.eye.y, light.eye.z, light.at.x, light.at.y, light.at.z,
       drawn[0], clear[0], mean[0], worst[0],
       drawn[1], clear[1], mean[1], worst[1],
       drawn[2], clear[2], mean[2], worst[2],
       drawn[3], clear[3], mean[3], worst[3]);
}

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

  // The near map's own numbers, read with the same decode: whether it holds any
  // geometry at all, and the depths it holds. A pass that reports vertices and a
  // map that reads as clear is a draw that never reached the raster, and that is
  // a different bug from a wrong compare.
  {
    float nearDrawn = 0.0f, nearLo = 1.0f, nearHi = 1.0f;
    RwRaster *nearRaster =
        ms_nearCamera != nil ? RwCameraGetRaster(ms_nearCamera) : nil;
    if (nearRaster != nil) {
      int32 nw = RwRasterGetWidth(nearRaster);
      int32 nh = RwRasterGetHeight(nearRaster);
      int32 nstride = nearRaster->stride;
      if (nstride < nw * 4)
        nstride = nw * 4;
      uint8 *np = RwRasterLock(nearRaster, 0, rwRASTERLOCKREAD);
      if (np != nil) {
        int32 ntotal = 0, ndrawn = 0;
        for (int32 y = 0; y < nh; y += 4)
          for (int32 x = 0; x < nw; x += 4) {
            uint8 *q = np + y * nstride + x * 4;
#ifdef RW_GL3
            uint32 r = q[0], g = q[1];
#else
            uint32 r = q[2], g = q[1];
#endif
            float d = (float)(r * 256 + g) / DEPTH_STEPS;
            if (d < 0.995f)
              ndrawn++;
            ntotal++;
            if (d < nearLo)
              nearLo = d;
            if (d > nearHi)
              nearHi = d;
          }
        RwRasterUnlock(nearRaster);
        nearDrawn = 100.0f * (float)ndrawn / (float)ntotal;
      }
    }
    LOGD(LOGCAT_RENDERER,
         "coral shadow probe: near map %dx%d drawn %.1f%% stored %.3f..%.3f "
         "rendered %d | eye %.1f %.1f %.1f at %.2f %.2f %.2f depth %.0f box "
         "%.0f\n",
         ms_nearCamera ? RwRasterGetWidth(RwCameraGetRaster(ms_nearCamera)) : 0,
         ms_nearCamera ? RwRasterGetHeight(RwCameraGetRaster(ms_nearCamera)) : 0,
         nearDrawn, nearLo, nearHi, ms_nearRendered ? 1 : 0,
         ms_nearLight.eye.x, ms_nearLight.eye.y, ms_nearLight.eye.z,
         ms_nearLight.at.x, ms_nearLight.at.y, ms_nearLight.at.z,
         ms_nearLight.depth, ms_nearLight.halfSize * 2.0f);

    // The near map as a picture, one line: '#' where a texel holds geometry and
    // '.' where it is the clear value, top row first. A map with 2% of its texels
    // drawn tells nothing about *where* those texels are, and "the car's shadow
    // is missing" is almost always "the geometry is somewhere else in the map".
    static uint32 lastDump;
    uint32 now2 = CTimer::GetTimeInMilliseconds();
    if (nearRaster != nil && now2 - lastDump >= 2000) {
      lastDump = now2;
      int32 nw = RwRasterGetWidth(nearRaster);
      int32 nh = RwRasterGetHeight(nearRaster);
      int32 nstride = nearRaster->stride;
      if (nstride < nw * 4)
        nstride = nw * 4;
      uint8 *np = RwRasterLock(nearRaster, 0, rwRASTERLOCKREAD);
      if (np != nil) {
        char grid[33 * 33];
        const int32 N = 32;
        for (int32 gy = 0; gy < N; gy++) {
          for (int32 gx = 0; gx < N; gx++) {
            int32 x = (int32)((gx + 0.5f) * (float)nw / (float)N);
            int32 y = (int32)((gy + 0.5f) * (float)nh / (float)N);
            uint8 *q = np + y * nstride + x * 4;
#ifdef RW_GL3
            uint32 r = q[0], g = q[1];
#else
            uint32 r = q[2], g = q[1];
#endif
            float d = (float)(r * 256 + g) / DEPTH_STEPS;
            grid[gy * (N + 1) + gx] = d < 0.995f ? '#' : '.';
          }
          grid[gy * (N + 1) + N] = gy + 1 < N ? '|' : '\0';
        }
        RwRasterUnlock(nearRaster);
        // The two anchors that make the picture readable: the centre of the box
        // and a point 10 m to its north, in the same 32-cell grid.
        CVector mid = ms_nearLight.eye + ms_nearLight.at * (ms_nearLight.depth * 0.5f);
        float cu, cv, cd, nu, nv, nd;
        Project(ms_nearLight, mid, &cu, &cv, &cd);
        Project(ms_nearLight, mid + CVector(0.0f, 10.0f, 0.0f), &nu, &nv, &nd);
        LOGD(LOGCAT_RENDERER,
             "coral shadow probe: near picture (top row is v=0, '#' drawn) "
             "centre %.2f,%.2f north10m %.2f,%.2f\n%s\n",
             cu, cv, nu, nv, grid);
      }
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

  // Which way round each raster is, measured on the vertices the passes encoded.
  // The far map first: it is the one whose picture the accepted screenshots
  // guard, so its answer decides whether the orientation has been wrong there
  // too and the shadows merely happened to read as shadows.
  AgreeLine("far", ms_markLight[0], raster, ms_marks[0], ms_markCount[0]);
  if (ms_nearCamera != nil)
    AgreeLine("near", ms_markLight[1], RwCameraGetRaster(ms_nearCamera),
              ms_marks[1], ms_markCount[1]);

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
      "emitted %d dropped %d, peds seen %d emitted %d | near %dx%d box %.0f m "
      "texel %.3f m %d us "
      "(%d gather, %d flush), %d vertices, %d atomics, dropped %d, casters %d | "
      "gather split %d transform %d push\n",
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
      ms_vehiclesDropped, ms_pedsSeen, ms_pedsEmitted, (int32)NEAR_RESOLUTION,
      (int32)NEAR_RESOLUTION,
      NEAR_BOX, NEAR_BOX / (float)NEAR_RESOLUTION, ms_nearMicros,
      ms_nearGatherUs, ms_nearFlushUs, ms_nearVertices, ms_nearAtomics,
      ms_nearDropped, ms_vehiclesEmitted, ms_nearTransformUs, ms_nearPushUs);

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

// Everything one map's uniforms need, from its own light: the rows, the depth
// range, and the bias a texel of that size needs. The flag that says "this
// frame's map" is left at 0 and published by BindForShading once the pass ran,
// so a shader bound to a texture from an older frame can tell.
static void FillMapConstants(const Light &light, uint32 res, float *rows,
                             float *texelSize, float *depthRange, float *bias) {
  memcpy(rows, light.matrix, sizeof(light.matrix));

  float texel = 2.0f * light.halfSize / (float)res;
  texelSize[0] = 1.0f / (float)res;
  texelSize[1] = 1.0f / (float)res;
  texelSize[2] = (float)res;
  texelSize[3] = 0.0f;

  depthRange[0] = 0.0f;
  depthRange[1] = light.depth;
  // The width of the box in metres, which the shader multiplies by 1/resolution
  // for its one-and-a-half-texel step along the receiver's normal. Writing this
  // after the four fields above is the difference between a normal offset and
  // none: it used to be zeroed by the line after it.
  depthRange[2] = light.halfSize * 2.0f;
  depthRange[3] = 0.0f;

  // The bias covers the depth a receiver's own surface spans across one map
  // texel, because that is what a receiver compares its own depth against. A
  // texel covers `texel` metres measured across the light axis, but on a surface
  // tilted away from the light the same texel covers `texel / N.L` metres of that
  // surface, and the depth across it is as many metres again: that is the slope
  // scale, and the shader divides by the receiver's own N.L to apply it.
  //
  // This used to be one texel scaled by the sun's height and then capped at two
  // texels. The cap is what striped every large surface seen at a grazing angle:
  // a wall nearly parallel to the light needs tens of texels, not two, and a
  // fixed cap cannot reach it. There is no cap now - the shader floors N.L at
  // 0.1 instead, which is ten texels on the far map and about 1.5 m, and a
  // surface closer to edge-on than that is lit by the sky alone anyway.
  //
  // The car keeps its contact because the ground's N.L is the sun's own height:
  // at 12:00 that is 0.77, a bias of 0.19 m on the far map, and a 1.4 m roof
  // shadows the wheels through 1.4 m of depth with two decimals to spare.
  bias[0] = BIAS;
  bias[1] = texel;
}

// One depth map: clear it, draw the casters the gather's filter allows, and
// report what it cost. False means the device did not take the camera and the
// map below is not this frame's.
static bool DrawMap(RwCamera *camera, const Light &light, const CVector &centre,
                    float reach, bool movingOnly, int32 budget, bool record,
                    int32 *vertices, int32 *atomics, int32 *dropped,
                    int32 *micros) {
  static RwRGBA clear = {255, 255, 255, 255};

  PlaceCamera(camera, light);
  RwCameraClear(camera, &clear, rwCAMERACLEARZ | rwCAMERACLEARIMAGE);
  if (RwCameraBeginUpdate(camera) == nil) {
    *micros = 0;
    return false;
  }
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  SetPassState(movingOnly);
#ifdef RW_VULKAN
  // This pass' vertices must outlive the frame's own draws: see
  // casterVertexPass. Set before the first batch is encoded, cleared before the
  // camera is handed back.
  rw::vulkan::casterVertexPass(1);
#endif

  ms_batchCount = 0;
  ms_passVertices = 0;
  ms_passAtomics = 0;
  ms_passCasterSum = 2166136261u;
  ms_droppedVertices = 0;
  ms_gatherTransformUs = 0;
  ms_gatherPushUs = 0;
  ms_movingOnly = movingOnly;
  ms_passLight = &light;
  ms_passBudget = budget;
  ms_passRecord = record;
  // The agreement marks belong to the map the pass fills: the far pass keeps its
  // own eight, the near pass starts its list from nothing.
  ms_markSlot = movingOnly ? 1 : 0;
  ms_markCount[ms_markSlot] = 0;
  ms_markSeen[ms_markSlot] = 0;
  ms_markLight[ms_markSlot] = light;
  // Per pass, not cumulative: the probe line answers "what did this pass see",
  // and a counter that kept yesterday's vehicles would say 3 seen / 0 emitted
  // while the car in front of the camera was never looked for.
  ms_vehiclesSeen = ms_vehiclesEmitted = ms_vehiclesDropped = 0;
  ms_bigLogged = 0;
  ms_pedsSeen = ms_pedsEmitted = 0;
  if (record)
    memset(ms_biggest, 0, sizeof(ms_biggest));

  auto started = std::chrono::steady_clock::now();
  // The pass that draws what moves takes it from the pools; the pass that draws
  // the world walks the sectors, because that is where the world lives.
  if (movingOnly)
    GatherMoving(centre, reach);
  else
    GatherEntities(centre, reach);
  if (ms_probe && !movingOnly) {
    static uint32 lastFar;
    uint32 nowF = CTimer::GetTimeInMilliseconds();
    if (nowF - lastFar > 1000) {
      lastFar = nowF;
      LOGD(LOGCAT_RENDERER,
           "coral shadow far pass: vehicles %d emitted %d, peds %d emitted %d\n",
           ms_vehiclesSeen, ms_vehiclesEmitted, ms_pedsSeen, ms_pedsEmitted);
    }
  }
  auto gathered = std::chrono::steady_clock::now();
  FlushBatch();
#ifdef RW_VULKAN
  // The ring's budget, checked once per pass against what the pass actually
  // uploaded. A deferred draw recorded into the frame's buffer reads whatever
  // the ring holds at submit time, so a pass that uploads more than its slot is
  // not slow, it is wrong - and the picture it makes is a plausible one (the
  // frame's own geometry, re-projected). This line is the assertion that keeps
  // a budget change from silently reintroducing that.
  {
    uint64 used = rw::vulkan::casterRingBytes();
    uint64 capacity = rw::vulkan::casterRingCapacity();
    uint64 overflows = rw::vulkan::casterRingOverflows();
    if (ms_probe || overflows != ms_ringOverflowsSeen) {
      ms_ringOverflowsSeen = overflows;
      LOGD(LOGCAT_RENDERER,
           "coral shadow ring: %s pass %d vertices, ring %llu of %llu bytes "
           "(%llu spare), overflows %llu%s\n",
           movingOnly ? "near" : "far", ms_passVertices,
           (unsigned long long)used, (unsigned long long)capacity,
           (unsigned long long)(capacity > used ? capacity - used : 0),
           (unsigned long long)overflows,
           used > capacity ? " - OVERFLOW: this map is not the gather's" : "");
    }
  }
#endif
  if (ms_probe)
    LogWorldBounds();
  if (ms_probe)
    LOGD(LOGCAT_RENDERER,
         "coral shadow alpha path: %d atomics textured, %d batches, %d "
         "vertices\n",
         ms_alphaAtomics, ms_batchDraws, ms_passVertices);
  auto flushed = std::chrono::steady_clock::now();
  ms_lastGatherUs =
      (int32)std::chrono::duration_cast<std::chrono::microseconds>(gathered -
                                                                  started)
          .count();
  ms_lastFlushUs =
      (int32)std::chrono::duration_cast<std::chrono::microseconds>(flushed -
                                                                  gathered)
          .count();
  *micros = ms_lastGatherUs + ms_lastFlushUs;

#ifdef RW_VULKAN
  rw::vulkan::casterVertexPass(0);
#endif
  RwCameraEndUpdate(camera);
  *vertices = ms_passVertices;
  *atomics = ms_passAtomics;
  *dropped = ms_droppedVertices;
  return true;
}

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
  // The flag the shading reads (is this map this frame's) is cleared here, not
  // only in BeginFrame: a caller that forgets BeginFrame must lose the shadow
  // for a frame, not silently sample the last one as if it were fresh.
  ms_rendered = false;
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

  // The near light: the same sun over a box a quarter as wide, snapped to its
  // own texels. It is rebuilt every frame, so it is not compared with anything.
  bool hasNear =
      ms_nearEnabled &&
      BuildLight(centre, ms_sunDir, NEAR_BOX * 0.5f, NEAR_BOX * 3.0f,
                 NEAR_RESOLUTION, ms_nearLight);

  // Both maps' uniforms, filled every frame: the rows are what the shader uses
  // and they are cheap, and the flags that say "this frame's" are published by
  // BindForShading once the passes have run.
  FillMapConstants(ms_light, RasterSize(), ms_constants.worldToShadow,
                   ms_constants.texelSize, ms_constants.depthRange,
                   ms_constants.bias);
  if (hasNear)
    FillMapConstants(ms_nearLight, NEAR_RESOLUTION,
                     ms_constants.nearWorldToShadow, ms_constants.nearTexelSize,
                     ms_constants.nearDepthRange, ms_constants.nearBias);
  else
    ms_constants.nearTexelSize[3] = 0.0f;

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
  static const int32 CACHE_SETTLE_MS = 500;
  static const int32 CACHE_MIN_ATOMICS = 20;

  uint32 now = CTimer::GetTimeInMilliseconds();
  // The settle window is the only thing that still looks at a coarse cell: it
  // exists so a map built immediately after a teleport (world still streaming)
  // is not trusted. It does not move the anchor.
  //
  // It is a window in milliseconds, not in frames. In frames it coupled the
  // cache to the frame rate in the wrong direction: a rebuild costs tens of
  // milliseconds on a busy scene, so 60 frames of settle took a second at 60 fps
  // and fifteen at four - and the map kept repainting every frame, which is
  // what kept the frame slow. The log showed the exact shape of it: the light
  // identical to the cached one (`lightdiff -1`), the centre exactly on the pose,
  // and still `miss 17` a second. Half a second is longer than the streaming a
  // teleport needs and shorter than any camera move a person can see.
  float cell = halfSize;
  float cellX = Floor(centre.x / cell + 0.5f) * cell;
  float cellY = Floor(centre.y / cell + 0.5f) * cell;
  bool cellChanged =
      !ms_haveCell || cellX != ms_cachedCell.x || cellY != ms_cachedCell.y;
  if (cellChanged) {
    ms_haveCell = true;
    ms_cachedCell.x = cellX;
    ms_cachedCell.y = cellY;
    ms_settleStart = now;
  }
  ms_framesInCell = (int32)(now - ms_settleStart);

  bool settled = ms_framesInCell >= CACHE_SETTLE_MS &&
                 ms_cachedAtomics >= CACHE_MIN_ATOMICS;
  bool cached = settled && ms_cached &&
                memcmp(&ms_light, &ms_cachedLight, sizeof(Light)) == 0;
  if (!cached && settled && ms_lastBuild != 0 && now - ms_lastBuild < 50)
    cached = true;

  if (now - ms_lastRate >= 1000) {
    // Which field of the light moved, so a cache that never hits names its
    // cause instead of being guessed at. The centre is reported too: a camera
    // that is not where the pose said shows up here first.
    int32 lightDiff = -1;
    if (ms_cacheMisses > 0) {
      const unsigned char *a = (const unsigned char *)&ms_light;
      const unsigned char *b = (const unsigned char *)&ms_cachedLight;
      for (size_t i = 0; i < sizeof(Light); i++)
        if (a[i] != b[i]) {
          lightDiff = (int32)i;
          break;
        }
    }
    LOGD(LOGCAT_RENDERER,
         "coral shadow: cache hit %d / miss %d (cell frames %d, casters %d sum "
         "%08x, vertices %d, centre %.2f %.2f %.2f cell %.1f %.1f, lightdiff %d of "
         "%d, top %s %d | %s %d | %s %d, dropped prop %d building %d, "
         "oversize %d) | near %d us, %d vertices, %d vehicles of %d\n",
         ms_cacheHits, ms_cacheMisses, ms_framesInCell, ms_cachedAtomics,
         ms_cachedCasterSum, ms_cachedVertices, centre.x, centre.y, centre.z, cellX, cellY,
         lightDiff, (int32)sizeof(Light),
         ms_biggest[0].name ? ms_biggest[0].name : "-", ms_biggest[0].vertices,
         ms_biggest[1].name ? ms_biggest[1].name : "-", ms_biggest[1].vertices,
         ms_biggest[2].name ? ms_biggest[2].name : "-", ms_biggest[2].vertices,
         ms_droppedByClass[CASTER_PROP], ms_droppedByClass[CASTER_BUILDING],
         ms_oversizeCulled,
         ms_nearMicros, ms_nearVertices, ms_nearEmittedNow, ms_nearVehicles);
    ms_cacheHits = 0;
    ms_cacheMisses = 0;
    ms_nearEmittedNow = 0;
    ms_lastRate = now;
  }

  // The frame is in the middle of its own camera's pass; the depth passes take
  // the device for a while and hand it back the way it found it, which is what
  // the engine already does for its environment map.
  PassState state;
  SaveState(state);
  RwCameraEndUpdate(cam);

  bool drawnFar = false;
  if (cached) {
    ms_passMicros = 0;
    ms_cacheHits++;
  } else {
    ms_cacheMisses++;
    ms_bigBuildings = ms_bigDrawn = 0;
    memset(ms_droppedByClass, 0, sizeof(ms_droppedByClass));
    ms_oversizeCulled = 0;
    drawnFar = DrawMap(ms_camera, ms_light, centre, halfSize * 1.5f + 25.0f,
                       false, MAX_PASS_VERTICES, true, &ms_passVertices,
                       &ms_passAtomics, &ms_droppedVertices, &ms_passMicros);
    if (drawnFar) {
      ms_cachedLight = ms_light;
      ms_cached = true;
      ms_lastBuild = now;
      ms_cachedAtomics = ms_passAtomics;
      ms_cachedCasterSum = ms_passCasterSum;
      ms_cachedVertices = ms_passVertices;
    }
  }

  // The near map is drawn every frame: it is the only place a car's shadow can
  // be, because the far map is a photograph of where the world stood.
  if (hasNear) {
    ms_nearRendered =
        DrawMap(ms_nearCamera, ms_nearLight, centre, NEAR_BOX * 0.5f + 12.0f,
                true, NEAR_MAX_VERTICES, false, &ms_nearVertices,
                &ms_nearAtomics, &ms_nearDropped, &ms_nearMicros);
    ms_nearGatherUs = ms_lastGatherUs;
    ms_nearFlushUs = ms_lastFlushUs;
    ms_nearTransformUs = (int32)ms_gatherTransformUs;
    ms_nearPushUs = (int32)ms_gatherPushUs;
    ms_nearVehicles = ms_vehiclesSeen;
    ms_nearEmittedNow = ms_vehiclesEmitted;
  } else {
    ms_nearRendered = false;
    ms_nearMicros = 0;
    ms_nearVertices = 0;
  }

  RwCameraBeginUpdate(cam);
  // The camera is re-entered, and that rebinds its own raster - the backbuffer -
  // so a frame drawn into Coral's floating point target has to be put back on it.
  // This is not only the once-a-frame path: a clock change rebuilds the map inside
  // the scene, and without this call everything drawn after it lands on the
  // backbuffer while the float target stays black.
#ifdef EXTENDED_PIPELINES
  CoralHDR::RebindScene();
#endif
  RestoreState(state);

  // Which projection the frame's draws will use. The scene camera's devProj is
  // rebuilt by its own beginUpdate; if it still carries the shadow camera's
  // numbers, the handover did not take and every lit draw is the sun's view.
  if (ms_probe) {
    static uint32 lastHandover;
    uint32 now = CTimer::GetTimeInMilliseconds();
    if (now - lastHandover > 1000) {
      lastHandover = now;
      LOGD(LOGCAT_RENDERER,
           "coral shadow handover: scene proj %.5f %.5f view %.1f %.1f %.1f | "
           "near proj %.5f %.5f view %.1f %.1f %.1f | same camera %d\n",
           cam->devProj.right.x, cam->devProj.at.z,
           cam->devView.pos.x, cam->devView.pos.y, cam->devView.pos.z,
           ms_nearCamera ? ms_nearCamera->devProj.right.x : -1.0f,
           ms_nearCamera ? ms_nearCamera->devProj.at.z : -1.0f,
           ms_nearCamera ? ms_nearCamera->devView.pos.x : 0.0f,
           ms_nearCamera ? ms_nearCamera->devView.pos.y : 0.0f,
           ms_nearCamera ? ms_nearCamera->devView.pos.z : 0.0f,
           rw::engine->currentCamera == (rw::Camera *)cam ? 1 : 0);
    }
  }

  ms_rendered = cached || drawnFar;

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
  // The matrices and the uniforms are already the frame's; what this publishes
  // is that the maps below are the ones they describe.
  ms_constants.texelSize[3] = ms_rendered ? 1.0f : 0.0f;
  ms_constants.nearTexelSize[3] =
      (ms_nearRendered && ms_nearTexture != nil) ? 1.0f : 0.0f;
  ms_boundFlag = ms_constants.texelSize[3];
}

void *ShaderConstants(void) { return &ms_constants; }

RwTexture *DepthTexture(void) { return ms_rendered ? ms_texture : nil; }

RwTexture *NearDepthTexture(void) {
  return ms_nearRendered ? ms_nearTexture : nil;
}

bool Ready(void) { return ms_rendered && ms_texture != nil; }

bool ProbeEnabled(void) { return ms_probe; }

void SetSkipList(const char *list) {
  if (list == nil) {
    ms_skip[0] = '\0';
    return;
  }
  strncpy(ms_skip, list, sizeof(ms_skip) - 1);
  ms_skip[sizeof(ms_skip) - 1] = '\0';
  // A change of list is a change of map: the cache must not keep the old one.
  DestroyResources();
  ms_cached = false;
  LOGD(LOGCAT_RENDERER, "coral shadow: skip list '%s'\n", ms_skip);
}

void SetProbe(bool on) {
  ms_probe = on;
  // A switch thrown mid-run starts its own window: whatever the last second
  // counted belongs to the run before it.
  ms_storeProbe.asked = 0;
  ms_storeProbe.stored = 0;
  ms_storeProbe.nearestCount = 0;
  ms_storeProbeLast = 0;
}

/*
 * What the engine asked the blob shadows for, since the last line. The old
 * shape of this was a LOGD per vehicle per frame, which is a frame spent in
 * fprintf: 515 KB in sixteen seconds, and a frame nobody can time afterwards.
 * The answer does not need that rate - how many were asked for, how many got a
 * blob, and the nearest three are the same facts at one hertz.
 *
 * Nothing is formatted unless ms_probe is set, so the switch is what decides
 * whether this costs anything at all.
 */
void NoteVehicleShadowStore(int32 modelIndex, float dist, int32 strength,
                            bool stored) {
  if (!ms_probe)
    return;

  StoreProbe &probe = ms_storeProbe;
  probe.asked++;
  probe.strength = strength;
  if (stored)
    probe.stored++;

  // Nearest first, at most PROBE_NEAREST: a car in front of the camera missing
  // from the map is either a store that never happened or a map that never took
  // it, and which vehicles were offered says which.
  int32 count = probe.nearestCount;
  bool keep =
      count < PROBE_NEAREST || dist < probe.nearest[PROBE_NEAREST - 1].dist;
  if (keep) {
    int32 at = count < PROBE_NEAREST ? count : PROBE_NEAREST - 1;
    while (at > 0 && probe.nearest[at - 1].dist > dist) {
      probe.nearest[at] = probe.nearest[at - 1];
      at--;
    }
    CBaseModelInfo *info = CModelInfo::GetModelInfo(modelIndex);
    snprintf(probe.nearest[at].name, sizeof(probe.nearest[at].name), "%s",
             info ? info->GetModelName() : "?");
    probe.nearest[at].dist = dist;
    if (count < PROBE_NEAREST)
      probe.nearestCount = count + 1;
  }

  uint32 now = CTimer::GetTimeInMilliseconds();
  if (ms_storeProbeLast == 0) {
    ms_storeProbeLast = now;
    return;
  }
  if (now - ms_storeProbeLast < 1000)
    return;
  ms_storeProbeLast = now;

  char list[PROBE_NEAREST * 32];
  int32 len = 0;
  list[0] = '\0';
  for (int32 i = 0; i < probe.nearestCount; i++)
    if (len < (int32)sizeof(list) - 32)
      len += snprintf(list + len, sizeof(list) - len, "%s%s %.1f",
                      i ? ", " : "", probe.nearest[i].name,
                      probe.nearest[i].dist);

  LOGD(LOGCAT_RENDERER,
       "coral shadow store: asked %d stored %d dropped %d strength %d | "
       "nearest %s\n",
       probe.asked, probe.stored, probe.asked - probe.stored, probe.strength,
       probe.nearestCount > 0 ? list : "none");

  probe.asked = 0;
  probe.stored = 0;
  probe.nearestCount = 0;
}

void SetSkipName(const char *name) {
  memset(ms_skipName, 0, sizeof(ms_skipName));
  if (name != nil && name[0] != '\0')
    strncpy(ms_skipName, name, sizeof(ms_skipName) - 1);
  ms_cached = false; // the map the cache holds has the skipped model in it
  LOGD(LOGCAT_RENDERER, "coral shadow: skip \"%s\"\n",
       ms_skipName[0] != '\0' ? ms_skipName : "(none)");
}

int32 SkippedCount(void) { return ms_skipped; }

void SetNearEnabled(bool on) {
  ReadSettings();
  ms_nearEnabled = on;
}

bool NearEnabled(void) { return ms_nearEnabled; }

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

// The map as a file, so it can be looked at rather than only measured: a
// 16-bit greyscale PGM whose value is the depth the pass stored, 0 nearest the
// light and 65535 at the far end. One look answers "is there geometry in it",
// "is it a silhouette", "is it the right way up" and "what is the caster that
// covers a whole street", which no summary line can.
bool WriteMapImage(const char *path, bool near) {
  RwCamera *camera = near ? ms_nearCamera : ms_camera;
  RwTexture *texture = near ? ms_nearTexture : ms_texture;
  if (path == nil || camera == nil || texture == nil)
    return false;
  if (near ? !ms_nearRendered : !ms_rendered)
    return false;
  RwRaster *raster = RwCameraGetRaster(camera);
  if (raster == nil)
    return false;
  uint32 res = (uint32)RwRasterGetWidth(raster);
  if ((int32)res <= 0)
    return false;
  uint8 *pixels = RwRasterLock(raster, 0, rwRASTERLOCKREAD);
  if (pixels == nil)
    return false;

  FILE *f = fopen(path, "wb");
  if (f == nil) {
    RwRasterUnlock(raster);
    return false;
  }
  fprintf(f, "P5\n%u %u\n65535\n", res, res);
  int32 stride = raster->stride;
  if (stride < (int32)res * 4)
    stride = res * 4;
  for (uint32 y = 0; y < res; y++) {
    for (uint32 x = 0; x < res; x++) {
      uint8 *p = pixels + y * stride + x * 4;
#ifdef RW_GL3
      uint32 r = p[0];
      uint32 g = p[1];
#else
      uint32 r = p[2]; // D3D9 A8R8G8B8 lays a pixel out B, G, R, A
      uint32 g = p[1];
#endif
      uint16 depth = (uint16)(r * 256 + g);
      // PGM is big endian.
      uint8 out[2] = {(uint8)(depth >> 8), (uint8)(depth & 0xFF)};
      fwrite(out, 1, 2, f);
    }
  }
  fclose(f);
  RwRasterUnlock(raster);
  return true;
}

// The depth attachment the shader actually samples. Asked for by the bridge and
// performed by the backend after the frame, because the image belongs to the
// device and cannot be locked the way a colour raster can.
void RequestDepthReadback(void) {
  if (!ms_rendered || ms_texture == nil)
    return;
#ifdef RW_VULKAN
  rw::vulkan::requestDepthReadback(ms_texture->raster);
#else
  LOGD(LOGCAT_RENDERER,
       "coral shadow: this backend has no device-side depth readback\n");
#endif
}

// The whole depth attachment, as a PGM. The probe's map is the colour copy,
// which the CPU can lock; this is the image the shader samples, and "the map
// says lit but the frame is dark" is a question about which of the two is the
// map. False when there is no map for this frame.
bool RequestDepthImage(const char *path) {
  if (!ms_rendered || ms_texture == nil || path == nil)
    return false;
#ifdef RW_VULKAN
  rw::vulkan::requestDepthImage(ms_texture->raster, path);
  return true;
#else
  (void)path;
  return false;
#endif
}

static bool ReadMap(RwCamera *camera, RwTexture *texture, std::vector<uint16> &map,
                    uint32 *resolution) {
  if (camera == nil || texture == nil)
    return false;
  RwRaster *raster = RwCameraGetRaster(camera);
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
  map.resize(res * res);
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
  *resolution = res;
  return true;
}

bool FactorAt(const CVector &pos, const CVector &normal, float *factor,
              float *stored, float *own) {
  if (!ms_rendered || ms_camera == nil)
    return false;

  std::vector<uint16> far, near;
  uint32 farRes = 0, nearRes = 0;
  if (!ReadMap(ms_camera, ms_texture, far, &farRes))
    return false;
  bool haveNear =
      ms_nearRendered && ReadMap(ms_nearCamera, ms_nearTexture, near, &nearRes);

  *factor = ShadowFactor(ms_light, &far[0], farRes, pos, normal,
                         ms_constants.bias[0], ms_constants.bias[1]);
  if (haveNear) {
    // The darker of the two, exactly as coralShadow.inc takes it: the near map
    // is where a car's shadow lives, the far map where the world's is.
    float nearFactor = ShadowFactor(ms_nearLight, &near[0], nearRes, pos, normal,
                                    ms_constants.nearBias[0],
                                    ms_constants.nearBias[1]);
    if (nearFactor < *factor)
      *factor = nearFactor;
  }

  float u, v, d;
  Project(ms_light, pos, &u, &v, &d);
  *own = d * ms_light.depth;
  if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
    *stored = -1.0f;
  } else {
    int32 tx = Clamp((int32)(u * farRes), 0, (int32)farRes - 1);
    int32 ty = Clamp((int32)(v * farRes), 0, (int32)farRes - 1);
    *stored = DecodeDepth(far[ty * farRes + tx]) * ms_light.depth;
  }
  return true;
}

// The same sampling as FactorAt, along a line and with the two rasters read
// once: a profile is dozens of points, and a lock per point would copy the
// whole surface dozens of times.
bool LineFactors(const CVector &from, const CVector &to, int32 count,
                 float *out) {
  if (count <= 0 || out == nil)
    return false;
  if (!ms_rendered || ms_camera == nil)
    return false;

  std::vector<uint16> far, near;
  uint32 farRes = 0, nearRes = 0;
  if (!ReadMap(ms_camera, ms_texture, far, &farRes))
    return false;
  bool haveNear =
      ms_nearRendered && ReadMap(ms_nearCamera, ms_nearTexture, near, &nearRes);

  CVector up(0.0f, 0.0f, 1.0f);
  CVector step = (to - from) * (1.0f / (float)(count > 1 ? count - 1 : 1));
  for (int32 i = 0; i < count; i++) {
    CVector p = from + step * (float)i;
    float f = ShadowFactor(ms_light, &far[0], farRes, p, up,
                           ms_constants.bias[0], ms_constants.bias[1]);
    if (haveNear) {
      float n = ShadowFactor(ms_nearLight, &near[0], nearRes, p, up,
                             ms_constants.nearBias[0],
                             ms_constants.nearBias[1]);
      if (n < f)
        f = n;
    }
    out[i] = f;
  }
  return true;
}

bool FactorsAt(const CVector *points, int32 count, float *out) {
  if (points == nil || count <= 0 || out == nil)
    return false;
  if (!ms_rendered || ms_camera == nil)
    return false;

  std::vector<uint16> far, near;
  uint32 farRes = 0, nearRes = 0;
  if (!ReadMap(ms_camera, ms_texture, far, &farRes))
    return false;
  bool haveNear =
      ms_nearRendered && ReadMap(ms_nearCamera, ms_nearTexture, near, &nearRes);

  CVector up(0.0f, 0.0f, 1.0f);
  for (int32 i = 0; i < count; i++) {
    float f = ShadowFactor(ms_light, &far[0], farRes, points[i], up,
                           ms_constants.bias[0], ms_constants.bias[1]);
    if (haveNear) {
      float n = ShadowFactor(ms_nearLight, &near[0], nearRes, points[i], up,
                             ms_constants.nearBias[0],
                             ms_constants.nearBias[1]);
      if (n < f)
        f = n;
    }
    out[i] = f;
  }
  return true;
}

bool NearFactorAt(const CVector &pos, const CVector &normal, float *factor,
                  float *stored) {
  if (!ms_nearRendered || ms_nearCamera == nil)
    return false;
  std::vector<uint16> near;
  uint32 nearRes = 0;
  if (!ReadMap(ms_nearCamera, ms_nearTexture, near, &nearRes))
    return false;

  *factor = ShadowFactor(ms_nearLight, &near[0], nearRes, pos, normal,
                         ms_constants.nearBias[0], ms_constants.nearBias[1]);

  float u, v, d;
  Project(ms_nearLight, pos, &u, &v, &d);
  if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
    *stored = -1.0f;
    return true;
  }
  *stored = d * ms_nearLight.depth;
  int32 tx = Clamp((int32)(u * nearRes), 0, (int32)nearRes - 1);
  int32 ty = Clamp((int32)(v * nearRes), 0, (int32)nearRes - 1);
  *stored = DecodeDepth(near[ty * nearRes + tx]) * ms_nearLight.depth;
  return true;
}

// One texel of a read map, as a fraction of the light's depth, or -1 when the
// coordinate is outside the image: the shader returns "lit" there, and a number
// that hid that case would turn "outside the box" into a plausible depth.
static float MapAt(const std::vector<uint16> &map, uint32 res, float u,
                   float v) {
  if (map.empty() || u < 0.0f || u >= 1.0f || v < 0.0f || v >= 1.0f)
    return -1.0f;
  int32 tx = Clamp((int32)(u * (float)res), 0, (int32)res - 1);
  int32 ty = Clamp((int32)(v * (float)res), 0, (int32)res - 1);
  return DecodeDepth(map[(size_t)ty * res + tx]);
}

bool CrossAt(const CVector &pos, const CVector &normal) {
  if (!ms_rendered || ms_camera == nil)
    return false;

  std::vector<uint16> far, near;
  uint32 farRes = 0, nearRes = 0;
  if (!ReadMap(ms_camera, ms_texture, far, &farRes))
    return false;
  bool haveNear =
      ms_nearRendered && ReadMap(ms_nearCamera, ms_nearTexture, near, &nearRes);

  // The two matrices, on the same point: this pair is the "cross" the probe is
  // for. Both are read even when the near map is off, because a near matrix
  // whose uv lands near the receiver while the far map's does not is exactly
  // the shape of the bug this line exists to catch.
  float uf, vf, df, un, vn, dn;
  Project(ms_light, pos, &uf, &vf, &df);
  un = vn = dn = -1.0f;
  if (haveNear)
    Project(ms_nearLight, pos, &un, &vn, &dn);

  // The same uv out of the rows the shader was handed. When this differs from
  // the far projection above, the frame's constants and the probe's light are
  // not the same light, and no pixel measurement of the map means anything.
  const float *rows = ms_constants.worldToShadow;
  float pubU = rows[0] * pos.x + rows[1] * pos.y + rows[2] * pos.z + rows[3];
  float pubV = rows[4] * pos.x + rows[5] * pos.y + rows[6] * pos.z + rows[7];
  float pubD = rows[8] * pos.x + rows[9] * pos.y + rows[10] * pos.z + rows[11];

  // How far the point sits from the far box's own edges, in metres, along the
  // light's image axes. Outside the box nothing is known and the shader returns
  // lit; inside but near an edge the sample is the edge texel, which is a
  // constant, so the number that matters is the margin, not the uv.
  CVector rel = pos - ms_light.eye;
  float alongRight = DotProduct(rel, ms_light.right);
  float alongUp = DotProduct(rel, ms_light.up);
  float alongAt = DotProduct(rel, ms_light.at);
  float edgeRight = ms_light.halfSize - Abs(alongRight);
  float edgeUp = ms_light.halfSize - Abs(alongUp);
  float edgeAt = Min(alongAt, ms_light.depth - alongAt);

  float farAtFar = MapAt(far, farRes, uf, vf);
  float farAtNear = MapAt(far, farRes, un, vn);
  float nearAtFar = MapAt(near, nearRes, uf, vf);
  float nearAtNear = MapAt(near, nearRes, un, vn);
  float mirrorU = MapAt(far, farRes, 1.0f - uf, vf);
  float mirrorV = MapAt(far, farRes, uf, 1.0f - vf);
  float mirrorUV = MapAt(far, farRes, 1.0f - uf, 1.0f - vf);

  CVector up(0.0f, 0.0f, 1.0f);
  float farFactor = ShadowFactor(ms_light, &far[0], farRes, pos, up,
                                 ms_constants.bias[0], ms_constants.bias[1]);
  float nearFactor = near.empty()
                         ? -1.0f
                         : ShadowFactor(ms_nearLight, &near[0], nearRes, pos,
                                        up, ms_constants.nearBias[0],
                                        ms_constants.nearBias[1]);

  // A texel read of -1 is outside the image; print it as "outside" rather than
  // as a depth, or a missed box looks like a surface at the eye.
  char farFarText[24], farNearText[24], nearFarText[24], nearNearText[24];
  char nearText[48];
  auto cell = [](char *out, size_t size, float q, float scale) {
    if (q < 0.0f)
      snprintf(out, size, "outside");
    else
      snprintf(out, size, "%.1f", q * scale);
  };
  cell(farFarText, sizeof(farFarText), farAtFar, ms_light.depth);
  cell(farNearText, sizeof(farNearText), farAtNear, ms_light.depth);
  cell(nearFarText, sizeof(nearFarText), nearAtFar, ms_nearLight.depth);
  cell(nearNearText, sizeof(nearNearText), nearAtNear, ms_nearLight.depth);
  // A near map that was not built has no resolution and no texel: printing a
  // division by zero there reads as a measurement, so it says "none".
  if (near.empty())
    snprintf(nearText, sizeof(nearText), "near none");
  else
    snprintf(nearText, sizeof(nearText), "near %dx%d texel %.3f m", (int32)nearRes,
             2.0f * ms_nearLight.halfSize / (float)nearRes);

  LOGD(LOGCAT_RENDERER,
       "coral shadow cross: p %.2f %.2f %.2f n %.2f %.2f %.2f | far uv %.4f "
       "%.4f d %.4f own %.1f m | near uv %.4f %.4f d %.4f own %.1f m | far "
       "map @far %s @near %s | near map @far %s @near %s | far reach right "
       "%.1f m up %.1f m depth %.1f of %.1f m | far mirrors Mu %.1f Mv %.1f MM "
       "%.1f m | constants uv %.4f %.4f d %.4f (%s) | factor far %.2f near "
       "%.2f | far %d texels of %.3f m | %s\n",
       pos.x, pos.y, pos.z, normal.x, normal.y, normal.z, uf, vf, df,
       df * ms_light.depth, un, vn, dn, dn * ms_nearLight.depth, farFarText,
       farNearText, nearFarText, nearNearText, edgeRight, edgeUp, alongAt,
       ms_light.depth,
       mirrorU < 0.0f ? -1.0f : mirrorU * ms_light.depth,
       mirrorV < 0.0f ? -1.0f : mirrorV * ms_light.depth,
       mirrorUV < 0.0f ? -1.0f : mirrorUV * ms_light.depth, pubU, pubV, pubD,
       Abs(pubU - uf) < 1e-4f && Abs(pubV - vf) < 1e-4f ? "same light" : "DIFFERENT",
       farFactor, nearFactor, (int32)farRes,
       2.0f * ms_light.halfSize / (float)farRes, nearText);

#ifdef RW_VULKAN
  // The image the shaded pass samples, at the same four coordinates: the colour
  // reader above is the CPU's copy of the map, and this is the depth attachment
  // the shader's texel comes from. Two reads of one map, so a disagreement
  // between the probe and the picture is a number rather than a guess.
  {
    float uvs[4] = {uf, vf, un, vn};
    rw::vulkan::requestDepthSamples(ms_texture ? ms_texture->raster : nil, uvs, 2,
                                    "far");
    if (haveNear && ms_nearTexture != nil)
      rw::vulkan::requestDepthSamples(ms_nearTexture->raster, uvs, 2, "near");
  }
#endif
  // What the light camera *is*, as opposed to what PlaceCamera asked for: the
  // map's own view and projection. A map whose matrix and image disagree is
  // either a wrong box or a camera that was not moved, and these four numbers
  // say which without another frame.
  {
    RwFrame *frame = ms_camera ? RwCameraGetFrame(ms_camera) : nil;
    const RwV3d *pos = frame ? &RwFrameGetLTM(frame)->pos : nil;
    RwV2d window = {0.0f, 0.0f};
    if (ms_camera) {
      const RwV2d *asked = RwCameraGetViewWindow(ms_camera);
      if (asked != nil)
        window = *asked;
    }
    LOGD(LOGCAT_RENDERER,
         "coral shadow camera: eye %.1f %.1f %.1f (asked %.1f %.1f %.1f) "
         "window %.1f %.1f (asked %.1f) near %.2f far %.1f | devProj %.6f "
         "%.6f | devView %.1f %.1f %.1f\n",
         pos ? pos->x : 0.0f, pos ? pos->y : 0.0f, pos ? pos->z : 0.0f,
         ms_light.eye.x, ms_light.eye.y, ms_light.eye.z, window.x, window.y,
         ms_light.halfSize, ms_camera ? ms_camera->nearPlane : 0.0f,
         ms_camera ? ms_camera->farPlane : 0.0f,
         ms_camera ? ms_camera->devProj.right.x : 0.0f,
         ms_camera ? ms_camera->devProj.at.z : 0.0f,
         ms_camera ? ms_camera->devView.pos.x : 0.0f,
         ms_camera ? ms_camera->devView.pos.y : 0.0f,
         ms_camera ? ms_camera->devView.pos.z : 0.0f);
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
  // The near map's switch is a settings key like the other three, so a save has
  // to write the value the run ended with or the next run comes up with the
  // default and loses the choice.
  StoreIni("Coral", "ShadowNear", (int32)(ms_nearEnabled ? 1 : 0));
  // [Debug] ShadowProbe is deliberately not written. It was loaded from the
  // settings table, so a save keeps the value the user gave it; writing the
  // runtime switch back would make one run's debug toggle the next run's
  // setting, which is how a run with the probe off still logged.
}

} // namespace CoralShadow
