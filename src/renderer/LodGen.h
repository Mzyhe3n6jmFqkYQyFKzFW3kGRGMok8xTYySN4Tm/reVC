#ifndef __LODGEN_H__
#define __LODGEN_H__

class CSimpleModelInfo;

// One generated stand-in for a model, at one detail level. The geometry is
// shared by every entity of the model and lives for the whole session; the
// atomic is only a template, so an entity whose model has been streamed out
// can still get an atomic to draw.
struct CLodProxy {
  RpGeometry *geometry;
  RpAtomic *atomic;
  uint32 numTriangles;
  uint32 numVertices;
  uint8 level; // 0 = L1 (Detail), 1 = L2 (CoarseDetail)
};

// How the world is drawn beyond the detailed range. It is one or the other for
// a whole session: the map's authored LOD models, or the generated chain.
enum {
  LOD_MODE_GENERATED = 0, // proxies: the authored LOD models are not drawn
  LOD_MODE_ORIGINAL = 1,  // the map's own LOD models, exactly as before
};

// The generated chain:
//   L0  the real model, within [Lod] Distance
//   L1  a proxy at [Lod] Detail, from Distance to FarDistance
//   L2  a proxy at [Lod] CoarseDetail, beyond FarDistance
// L2 is made for every placed model at level load, so the far map is covered
// at once; L1 follows in the background, nearest to the player first, and L2
// stands in until it is ready.
namespace LodGen {
// What the settings file says the next start uses, and what this session runs.
extern int8 ModeIndex;
extern int8 ActiveMode;
extern bool Started;

extern bool Enabled;
extern int32 Levels;        // 1 = only L2, 2 = the full chain
// What the menu row shows for Levels; kept in step with it.
extern int8 LevelsShown;
extern float Detail;        // L1 clustering detail
extern float CoarseDetail;  // L2 clustering detail
extern float Distance;      // metres, how far L0 is drawn
extern float FarDistance;   // metres, where L1 gives way to L2
extern float Fade;          // metres of fade band at the switch
// How many instances of authored stand-in models the map loader did not place
// because generated mode does not use them. Reported once at level load.
extern int SkippedStandIns;

// True when this session draws generated proxies.
bool Generated(void);
// True when proxies should be requested and drawn at all.
bool Wanted(void);

// The switch distance in metres, clamped below the far distance and the world
// draw distance.
float SwitchDistance(void);
// The far distance in metres, clamped between the switch distance and the
// world draw distance.
float FarDistanceClamped(void);
// A changed [Lod] Distance/FarDistance has to be pulled back into that range.
void ClampDistances(void);
// How far the world is drawn at all, in metres. [Display] DrawDistance scales
// this; the sector scan and the proxies stop here.
float WorldDrawDistance(void);

// Whether this model is worth a proxy: a map building that is big enough to
// still be seen at the switch distance. Small props keep their own draw
// distance and never get one.
bool Eligible(CSimpleModelInfo *mi);
// Levels L1 and L2, as indices into the proxy slots.
enum { LEVEL_L1 = 0, LEVEL_L2 = 1 };

// Nil until that level has been generated.
CLodProxy *GetProxy(int modelIndex, int level);
// A far entity needs this model's proxy at this level; generation is capped.
void RequestProxy(int modelIndex, int level);
// Queues every model the map places, L2 first then L1 (nearest first), and
// makes the L2 pass while the level is still loading. Called once the world and
// the player are ready.
void SeedAtLevelLoad(void);
// Generates queued proxies. Called from the game tick, never while drawing.
void Update(void);
// Drops every proxy, so the next request generates them again (a changed
// Detail, or a map reload with new definitions).
void Invalidate(void);
void Shutdown(void);
} // namespace LodGen

#endif // __LODGEN_H__
