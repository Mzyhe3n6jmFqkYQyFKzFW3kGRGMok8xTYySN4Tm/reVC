#define WITHD3D
#include "common.h"

#include "Bike.h"
#include "Boat.h"
#include "Camera.h"
#include "Clock.h"
#include "Collision.h"
#include "CoralShadow.h"
#include "Frontend.h"
#include "Heli.h"
#include "Lights.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Object.h"
#include "Occlusion.h"
#include "PathFind.h"
#include "Ped.h"
#include "PointLights.h"
#include "Renderer.h"
#include "Shadows.h"
#include "Streaming.h"
#include "Treadable.h"
#include "Vehicle.h"
#include "VisibilityPlugins.h"
#include "World.h"
#include "coral.h"
#include "custompipes.h"
#include "main.h"

bool gbShowPedRoadGroups;
bool gbShowCarRoadGroups;
bool gbShowCollisionPolys;
bool gbShowCollisionPolysReflections;
bool gbShowCollisionPolysNoShadows;
bool gbShowCollisionLines;
bool gbBigWhiteDebugLightSwitchedOn;

bool gbDontRenderBuildings;
bool gbDontRenderBigBuildings;
bool gbDontRenderPeds;
bool gbDontRenderObjects;
bool gbDontRenderVehicles;

// unused
int16 TestCloseThings;
int16 TestBigThings;

struct EntityInfo {
  CEntity *ent;
  float sort;
};

CLinkList<EntityInfo> gSortedVehiclesAndPeds;

int32 CRenderer::ms_nNoOfVisibleEntities;
CEntity *CRenderer::ms_aVisibleEntityPtrs[NUMVISIBLEENTITIES];
CEntity *CRenderer::ms_aInVisibleEntityPtrs[NUMINVISIBLEENTITIES];
int32 CRenderer::ms_nNoOfInVisibleEntities;
#ifdef NEW_RENDERER
int32 CRenderer::ms_nNoOfVisibleVehicles;
CEntity *CRenderer::ms_aVisibleVehiclePtrs[NUMVISIBLEENTITIES];
int32 CRenderer::ms_nNoOfVisibleBuildings;
CEntity *CRenderer::ms_aVisibleBuildingPtrs[NUMVISIBLEENTITIES];
#endif

CVUVECTOR CRenderer::ms_vecCameraPosition;
CVehicle *CRenderer::m_pFirstPersonVehicle;
bool CRenderer::m_loadingPriority;
float CRenderer::ms_lodDistScale = 1.2f;

/*
 * Frame profile.
 *
 * The far scenery is draw calls, so "why is this frame slow" is answered by
 * how many draws each stage did and what they cost. A counter read is not free
 * (it is a performance counter syscall), so only every eighth draw is timed and
 * the average is scaled back up: a few hundred samples per frame is enough for
 * a millisecond figure, and the profiling must not become the cost it measures.
 */
namespace RenderProfile {
enum {
  STAGE_DETAIL = 0,
  STAGE_PROXY0 = 1,
  STAGE_PROXY1 = 2,
  STAGE_PROXY2 = 3,
  STAGE_PROXY3 = 4,
  STAGE_OTHER = 5,
  STAGE_COUNT = 6
};

#define PROFILE_SAMPLE 8

static int64 s_cycles[STAGE_COUNT];
static int s_draws[STAGE_COUNT];
static int s_samples[STAGE_COUNT];
static int64 s_scanCycles;
static int s_tested, s_visible, s_streamed, s_visibleEntities;
static int64 s_submitCycles;
static int s_submitDraws;
static int s_frames;
static int s_sampleCounter;

static inline int64 Now(void) { return CTimer::GetCurrentTimeInCycles(); }

static inline float Ms(int64 cycles) {
  float perMs = (float)CTimer::GetCyclesPerMillisecond();
  return perMs > 0.0f ? (float)cycles / perMs : 0.0f;
}

// Does this draw get timed?
bool Sample(void) { return (++s_sampleCounter & (PROFILE_SAMPLE - 1)) == 0; }

void AddDraw(int stage, bool sampled, int64 cycles) {
  s_draws[stage]++;
  if (sampled) {
    s_cycles[stage] += cycles;
    s_samples[stage]++;
  }
}

// The milliseconds one stage of draws cost, from its sampled average.
static float StageMs(int stage) {
  if (s_samples[stage] == 0)
    return 0.0f;
  float perDraw = (float)s_cycles[stage] / (float)s_samples[stage];
  return perDraw * (float)s_draws[stage] /
         (float)CTimer::GetCyclesPerMillisecond();
}

// The stage a visible building is drawn at: its own model, or a proxy level.
int StageOf(CEntity *ent) {
  if (ent->IsBuilding()) {
    CBaseModelInfo *base = CModelInfo::GetModelInfo(ent->GetModelIndex());
    if (base != nil && base->IsSimple()) {
      CSimpleModelInfo *mi = (CSimpleModelInfo *)base;
      RpAtomic *atomic = (RpAtomic *)ent->m_rwObject;
      if (atomic != nil && RwObjectGetType((RwObject *)atomic) == rpATOMIC) {
        (void)atomic;
      }
      return STAGE_DETAIL;
    }
  }
  return STAGE_OTHER;
}

void Frame(void) {
  s_submitCycles = 0;
  s_submitDraws = 0;
  for (int i = 0; i < STAGE_COUNT; i++) {
    s_cycles[i] = 0;
    s_draws[i] = 0;
    s_samples[i] = 0;
  }
  s_tested = s_visible = s_streamed = s_visibleEntities = 0;
  s_scanCycles = 0;
}

// One line every 256 frames, and only when the frame time has moved: a steady
// frame does not need to repeat itself in the log.
void Report(void) {
  if (++s_frames < 256)
    return;
  s_frames = 0;
  static float lastMs;
  float frameMs = CTimer::GetFrameDelta() * 1000.0f;
  if (lastMs > 0.0f && Abs(frameMs - lastMs) < 0.05f)
    return;
  lastMs = frameMs;
  debug("profile: frame %.1f ms | cull %.2f ms (%d tested, %d visible, %d "
        "stream) | world %.2f ms (%d draws) | lod %.2f ms (%d batches) | "
        "detail %d d %.2f ms | misc %d d %.2f ms\n",
        frameMs, Ms(s_scanCycles), s_tested, s_visible, s_streamed,
        Ms(s_submitCycles), s_visibleEntities, LodGen::LastFrameMs,
        LodGen::LastFrameDraws, s_draws[STAGE_DETAIL], StageMs(STAGE_DETAIL),
        s_draws[STAGE_OTHER], StageMs(STAGE_OTHER));
}

void BeginScan(void) { s_scanCycles -= Now(); }
void EndScan(void) { s_scanCycles += Now(); }
void BeginSubmit(void) { s_submitCycles -= Now(); }
void EndSubmit(void) { s_submitCycles += Now(); }
void Tested(void) { s_tested++; }
void Visible(void) { s_visible++; }
void Streamed(void) { s_streamed++; }
void VisibleEntity(void) { s_visibleEntities++; }
} // namespace RenderProfile

// unused
BlockedRange CRenderer::aBlockedRanges[16];
BlockedRange *CRenderer::pFullBlockedRanges;
BlockedRange *CRenderer::pEmptyBlockedRanges;

void CRenderer::Init(void) {
  gSortedVehiclesAndPeds.Init(40);
  SortBIGBuildings();
}

void CRenderer::Shutdown(void) { gSortedVehiclesAndPeds.Shutdown(); }

void CRenderer::PreRender(void) {
  int i;
  CLink<CVisibilityPlugins::AlphaObjectInfo> *node;

  for (i = 0; i < ms_nNoOfVisibleEntities; i++)
    ms_aVisibleEntityPtrs[i]->PreRender();

#ifdef NEW_RENDERER
  if (gbNewRenderer) {
    for (i = 0; i < ms_nNoOfVisibleVehicles; i++)
      ms_aVisibleVehiclePtrs[i]->PreRender();
    // How is this done with cWorldStream?
    for (i = 0; i < ms_nNoOfVisibleBuildings; i++)
      ms_aVisibleBuildingPtrs[i]->PreRender();
    for (node = CVisibilityPlugins::m_alphaBuildingList.head.next;
         node != &CVisibilityPlugins::m_alphaBuildingList.tail;
         node = node->next)
      ((CEntity *)node->item.entity)->PreRender();
  }
#endif

  for (i = 0; i < ms_nNoOfInVisibleEntities; i++) {
#ifdef SQUEEZE_PERFORMANCE
    if (ms_aInVisibleEntityPtrs[i]->IsVehicle() &&
        ((CVehicle *)ms_aInVisibleEntityPtrs[i])->IsHeli())
#endif
      ms_aInVisibleEntityPtrs[i]->PreRender();
  }

  for (node = CVisibilityPlugins::m_alphaEntityList.head.next;
       node != &CVisibilityPlugins::m_alphaEntityList.tail; node = node->next)
    ((CEntity *)node->item.entity)->PreRender();

  CHeli::SpecialHeliPreRender();
  CShadows::RenderExtraPlayerShadows();
}

void CRenderer::RenderOneRoad(CEntity *e) {
#ifndef FINAL
  if (gbDontRenderBuildings)
    return;
#endif
#ifndef MASTER
  if (gbShowCollisionPolys || gbShowCollisionPolysReflections ||
      gbShowCollisionPolysNoShadows)
    CCollision::DrawColModel_Coloured(
        e->GetMatrix(), *CModelInfo::GetColModel(e->GetModelIndex()),
        e->GetModelIndex());
  else
#endif
  {
    PUSH_RENDERGROUP(
        CModelInfo::GetModelInfo(e->GetModelIndex())->GetModelName());

    e->Render();

    POP_RENDERGROUP();
  }
}

extern void NoteHiddenQuad(void); // fake-shadow audit, in Shadows.cpp

// The map's baked shadow quads are baked light, and Coral's model is "no light,
// no brightness": they are off whenever Coral draws, whatever [Coral] Shadow
// says. With MatFX or Neo the engine keeps them.
static inline bool HidesBakedShadow(CEntity *e) {
#ifdef EXTENDED_PIPELINES
  if (!Coral::WantsWorld())
    return false;
#else
  if (!CoralShadow::Enabled())
    return false;
#endif
  RpAtomic *atomic = e->m_rwObject != nil &&
                            RwObjectGetType(e->m_rwObject) == rpATOMIC
                        ? (RpAtomic *)e->m_rwObject
                        : nil;
  if (!CoralShadow::HidesAtomic(atomic, e->GetModelIndex()))
    return false;
  NoteHiddenQuad();
  return true;
}

void CRenderer::RenderOneNonRoad(CEntity *e) {
  CPed *ped;
  CVehicle *veh;
  int i;
  bool resetLights;

  // A fake shadow quad in the map data is not a thing to draw while Coral is
  // the one lighting the frame.
  if (HidesBakedShadow(e))
    return;

#ifndef MASTER
  if (gbShowCollisionPolys || gbShowCollisionPolysReflections ||
      gbShowCollisionPolysNoShadows) {
    if (!e->IsVehicle()) {
      CCollision::DrawColModel_Coloured(
          e->GetMatrix(), *CModelInfo::GetColModel(e->GetModelIndex()),
          e->GetModelIndex());
      return;
    }
  } else
#endif
#ifndef FINAL
      if (e->IsBuilding()) {
    if (e->bIsBIGBuilding) {
      if (gbDontRenderBigBuildings)
        return;
    } else {
      if (gbDontRenderBuildings)
        return;
    }
  } else
#endif
      if (e->IsPed()) {
#ifndef FINAL
    if (gbDontRenderPeds)
      return;
#endif
    ped = (CPed *)e;
    if (ped->m_nPedState == PED_DRIVING)
      return;
  }
#ifndef FINAL
  else if (e->IsObject() || e->IsDummy()) {
    if (gbDontRenderObjects)
      return;
  } else if (e->IsVehicle()) {
    // re3 addition
    if (gbDontRenderVehicles)
      return;
  }
#endif

  PUSH_RENDERGROUP(
      CModelInfo::GetModelInfo(e->GetModelIndex())->GetModelName());

  resetLights = e->SetupLighting();

  if (e->IsVehicle()) {
    // unfortunately can't use GetClump here
    CVisibilityPlugins::SetupVehicleVariables((RpClump *)e->m_rwObject);
    CVisibilityPlugins::InitAlphaAtomicList();
  }

  // Render Peds in vehicle before vehicle itself
  if (e->IsVehicle()) {
    veh = (CVehicle *)e;
    if (veh->pDriver && veh->pDriver->m_nPedState == PED_DRIVING)
      veh->pDriver->Render();
    for (i = 0; i < 8; i++)
      if (veh->pPassengers[i] &&
          veh->pPassengers[i]->m_nPedState == PED_DRIVING)
        veh->pPassengers[i]->Render();
    SetCullMode(rwCULLMODECULLNONE);
  }
  {
    // Only the draw itself is timed: the light setup above is work every mode
    // does, and the level a building is drawn at is what varies.
    bool sampled = RenderProfile::Sample();
    int stage = RenderProfile::StageOf(e);
    int64 start = sampled ? RenderProfile::Now() : 0;
    e->Render();
    RenderProfile::AddDraw(stage, sampled,
                           sampled ? RenderProfile::Now() - start : 0);
  }

  if (e->IsVehicle()) {
    e->bImBeingRendered = true;
    CVisibilityPlugins::RenderAlphaAtomics();
    e->bImBeingRendered = false;
    SetCullMode(rwCULLMODECULLBACK);
  }

  e->RemoveLighting(resetLights);

  POP_RENDERGROUP();
}

void CRenderer::RenderFirstPersonVehicle(void) {
  if (m_pFirstPersonVehicle == nil)
    return;
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RenderOneNonRoad(m_pFirstPersonVehicle);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
}

inline bool IsRoad(CEntity *e) {
  return e->IsBuilding() &&
         ((CSimpleModelInfo *)CModelInfo::GetModelInfo(e->GetModelIndex()))
             ->m_wetRoadReflection;
}

void CRenderer::RenderRoads(void) {
  int i;
  CEntity *e;

  PUSH_RENDERGROUP("CRenderer::RenderRoads");
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  SetCullMode(rwCULLMODECULLBACK);
  DeActivateDirectional();
  SetAmbientColours();

  for (i = 0; i < ms_nNoOfVisibleEntities; i++) {
    e = ms_aVisibleEntityPtrs[i];
    if (IsRoad(e))
      RenderOneRoad(e);
  }
  POP_RENDERGROUP();
}

inline bool PutIntoSortedVehicleList(CVehicle *veh) {
  if (veh->IsBoat()) {
    int mode = TheCamera.Cams[TheCamera.ActiveCam].Mode;
    if (mode == CCam::MODE_WHEELCAM ||
        mode == CCam::MODE_1STPERSON &&
            TheCamera.GetLookDirection() != LOOKING_FORWARD &&
            TheCamera.GetLookDirection() != LOOKING_BEHIND ||
        CVisibilityPlugins::GetClumpAlpha(veh->GetClump()) != 255)
      return false;
    return true;
  } else
    return veh->bTouchingWater;
}

void CRenderer::RenderEverythingBarRoads(void) {
  int i;
  CEntity *e;
  EntityInfo ei;

  PUSH_RENDERGROUP("CRenderer::RenderEverythingBarRoads");
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  SetCullMode(rwCULLMODECULLBACK);
  gSortedVehiclesAndPeds.Clear();
  RenderProfile::BeginSubmit();

  for (i = 0; i < ms_nNoOfVisibleEntities; i++) {
    e = ms_aVisibleEntityPtrs[i];

    if (IsRoad(e))
      continue;

#ifdef EXTENDED_PIPELINES
    if (CustomPipes::bRenderingEnvMap && (e->IsPed() || e->IsVehicle()))
      continue;
#endif

    if (e->IsVehicle() || e->IsPed() && CVisibilityPlugins::GetClumpAlpha(
                                            (RpClump *)e->m_rwObject) != 255) {
      if (e->IsVehicle() && PutIntoSortedVehicleList((CVehicle *)e)) {
        ei.ent = e;
        ei.sort = (ms_vecCameraPosition - e->GetPosition()).MagnitudeSqr();
        gSortedVehiclesAndPeds.InsertSorted(ei);
      } else {
        if (!CVisibilityPlugins::InsertEntityIntoSortedList(
                e, (ms_vecCameraPosition - e->GetPosition()).Magnitude())) {
          printf("Ran out of space in alpha entity list");
          RenderOneNonRoad(e);
        }
      }
    } else
      RenderOneNonRoad(e);
  }
  RenderProfile::EndSubmit();
  POP_RENDERGROUP();
}

void CRenderer::RenderBoats(void) {
  CLink<EntityInfo> *node;

  PUSH_RENDERGROUP("CRenderer::RenderBoats");
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  SetCullMode(rwCULLMODECULLBACK);

#ifdef NEW_RENDERER
  int i;
  CEntity *e;
  EntityInfo ei;
  if (gbNewRenderer) {
    gSortedVehiclesAndPeds.Clear();
    // not the real thing
    for (i = 0; i < ms_nNoOfVisibleVehicles; i++) {
      e = ms_aVisibleVehiclePtrs[i];
      if (e->IsVehicle() && PutIntoSortedVehicleList((CVehicle *)e)) {
        ei.ent = e;
        ei.sort = (ms_vecCameraPosition - e->GetPosition()).MagnitudeSqr();
        gSortedVehiclesAndPeds.InsertSorted(ei);
      }
    }
  }
#endif

  for (node = gSortedVehiclesAndPeds.tail.prev;
       node != &gSortedVehiclesAndPeds.head; node = node->prev) {
    CVehicle *v = (CVehicle *)node->item.ent;
    RenderOneNonRoad(v);
  }
  POP_RENDERGROUP();
}

#ifdef NEW_RENDERER
#ifndef LIBRW
#error "Need librw for EXTENDED_PIPELINES"
#endif
#include "WaterLevel.h"

enum {
  // blend passes
  PASS_NOZ,  // no z-write
  PASS_ADD,  // additive
  PASS_BLEND // normal blend
};

static void SetStencilState(int state) {
  switch (state) {
  // disable stencil
  case 0:
    rw::SetRenderState(rw::STENCILENABLE, FALSE);
    break;
  // test against stencil
  case 1:
    rw::SetRenderState(rw::STENCILENABLE, TRUE);
    rw::SetRenderState(rw::STENCILFUNCTION, rw::STENCILNOTEQUAL);
    rw::SetRenderState(rw::STENCILPASS, rw::STENCILKEEP);
    rw::SetRenderState(rw::STENCILFAIL, rw::STENCILKEEP);
    rw::SetRenderState(rw::STENCILZFAIL, rw::STENCILKEEP);
    rw::SetRenderState(rw::STENCILFUNCTIONMASK, 0xFF);
    rw::SetRenderState(rw::STENCILFUNCTIONREF, 0xFF);
    break;
  // write to stencil
  case 2:
    rw::SetRenderState(rw::STENCILENABLE, TRUE);
    rw::SetRenderState(rw::STENCILFUNCTION, rw::STENCILALWAYS);
    rw::SetRenderState(rw::STENCILPASS, rw::STENCILREPLACE);
    rw::SetRenderState(rw::STENCILFUNCTIONREF, 0xFF);
    break;
  }
}

void CRenderer::RenderOneBuilding(CEntity *ent, float camdist) {
  if (ent->m_rwObject == nil)
    return;

  // The map's own fake shadows (76 models named "<something>shad<digit>", most
  // of them under a tree) are ordinary buildings as far as the renderer knows.
  if (HidesBakedShadow(ent))
    return;

  ent->bImBeingRendered =
      true; // TODO: this seems wrong, but do we even need it?

  assert(RwObjectGetType(ent->m_rwObject) == rpATOMIC);
  RpAtomic *atomic = (RpAtomic *)ent->m_rwObject;
  CSimpleModelInfo *mi =
      (CSimpleModelInfo *)CModelInfo::GetModelInfo(ent->GetModelIndex());

  int pass = PASS_BLEND;
  if (mi->m_additive) // very questionable
    pass = PASS_ADD;
  if (mi->m_noZwrite)
    pass = PASS_NOZ;

  if (ent->bDistanceFade) {
    RpAtomic *lodatm;
    float fadefactor;
    uint32 alpha;

    lodatm = mi->GetAtomicFromDistance(camdist - FADE_DISTANCE);
    fadefactor = (mi->GetLargestLodDistance() - (camdist - FADE_DISTANCE)) /
                 FADE_DISTANCE;
    if (fadefactor > 1.0f)
      fadefactor = 1.0f;
    alpha = mi->m_alpha * fadefactor;

    if (alpha == 255)
      WorldRender::AtomicFirstPass(atomic, pass);
    else {
      // not quite sure what this is about, do we have to do that?
      RpGeometry *geo = RpAtomicGetGeometry(lodatm);
      if (geo != RpAtomicGetGeometry(atomic))
        RpAtomicSetGeometry(atomic, geo, rpATOMICSAMEBOUNDINGSPHERE);
      WorldRender::AtomicFullyTransparent(atomic, pass, alpha);
    }
  } else
    WorldRender::AtomicFirstPass(atomic, pass);

  ent->bImBeingRendered =
      false; // TODO: this seems wrong, but do we even need it?
}

void CRenderer::RenderWorld(int pass) {
  int i;
  CEntity *e;
  CLink<CVisibilityPlugins::AlphaObjectInfo> *node;

  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  SetCullMode(rwCULLMODECULLBACK);
  DeActivateDirectional();
  SetAmbientColours();

  // Temporary...have to figure out sorting better
  switch (pass) {
  case 0:
    // Roads
    PUSH_RENDERGROUP("CRenderer::RenderWorld - Roads");
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
    for (i = 0; i < ms_nNoOfVisibleBuildings; i++) {
      e = ms_aVisibleBuildingPtrs[i];
      if (e->bIsBIGBuilding || IsRoad(e))
        RenderOneBuilding(e);
    }
    for (node = CVisibilityPlugins::m_alphaBuildingList.tail.prev;
         node != &CVisibilityPlugins::m_alphaBuildingList.head;
         node = node->prev) {
      e = node->item.entity;
      if (e->bIsBIGBuilding || IsRoad(e))
        RenderOneBuilding(e, node->item.sort);
    }
    POP_RENDERGROUP();
    break;
  case 1:
    // Opaque
    PUSH_RENDERGROUP("CRenderer::RenderWorld - Opaque");
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
    for (i = 0; i < ms_nNoOfVisibleBuildings; i++) {
      e = ms_aVisibleBuildingPtrs[i];
      if (!(e->bIsBIGBuilding || IsRoad(e)))
        RenderOneBuilding(e);
    }
    for (node = CVisibilityPlugins::m_alphaBuildingList.tail.prev;
         node != &CVisibilityPlugins::m_alphaBuildingList.head;
         node = node->prev) {
      e = node->item.entity;
      if (!(e->bIsBIGBuilding || IsRoad(e)))
        RenderOneBuilding(e, node->item.sort);
    }
    // Now we have iterated through all visible buildings (unsorted and sorted)
    // and the transparency list is done.

    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, FALSE);
    WorldRender::RenderBlendPass(PASS_NOZ);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
    POP_RENDERGROUP();
    break;
  case 2:
    // Transparent
    PUSH_RENDERGROUP("CRenderer::RenderWorld - Transparent");
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
    WorldRender::RenderBlendPass(PASS_ADD);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    WorldRender::RenderBlendPass(PASS_BLEND);
    POP_RENDERGROUP();
    break;
  }
}

void CRenderer::RenderPeds(void) {
  int i;
  CEntity *e;

  PUSH_RENDERGROUP("CRenderer::RenderPeds");
  for (i = 0; i < ms_nNoOfVisibleVehicles; i++) {
    e = ms_aVisibleVehiclePtrs[i];
    if (e->IsPed())
      RenderOneNonRoad(e);
  }
  POP_RENDERGROUP();
}

void CRenderer::RenderVehicles(void) {
  int i;
  CEntity *e;
  EntityInfo ei;
  CLink<EntityInfo> *node;

  PUSH_RENDERGROUP("CRenderer::RenderVehicles");
  // not the real thing
  for (i = 0; i < ms_nNoOfVisibleVehicles; i++) {
    e = ms_aVisibleVehiclePtrs[i];
    if (!e->IsVehicle())
      continue;
    if (PutIntoSortedVehicleList((CVehicle *)e))
      continue; // boats handled elsewhere
    ei.ent = e;
    ei.sort = (ms_vecCameraPosition - e->GetPosition()).MagnitudeSqr();
    gSortedVehiclesAndPeds.InsertSorted(ei);
  }

  for (node = gSortedVehiclesAndPeds.tail.prev;
       node != &gSortedVehiclesAndPeds.head; node = node->prev)
    RenderOneNonRoad(node->item.ent);
  POP_RENDERGROUP();
}

void CRenderer::RenderTransparentWater(void) {
  int i;
  CEntity *e;

  PUSH_RENDERGROUP("CRenderer::RenderTransparentWater");
  RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDZERO);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
  SetStencilState(2);

  for (i = 0; i < ms_nNoOfVisibleVehicles; i++) {
    e = ms_aVisibleVehiclePtrs[i];
    if (e->IsVehicle() && ((CVehicle *)e)->IsBoat())
      ((CBoat *)e)->RenderWaterOutPolys();
  }

  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
  RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
  SetStencilState(1);

  CWaterLevel::RenderTransparentWater();

  SetStencilState(0);
  POP_RENDERGROUP();
}

void CRenderer::ClearForFrame(void) {
  ms_nNoOfVisibleEntities = 0;
  ms_nNoOfVisibleVehicles = 0;
  ms_nNoOfVisibleBuildings = 0;
  ms_nNoOfInVisibleEntities = 0;
  gSortedVehiclesAndPeds.Clear();

  WorldRender::numBlendInsts[PASS_NOZ] = 0;
  WorldRender::numBlendInsts[PASS_ADD] = 0;
  WorldRender::numBlendInsts[PASS_BLEND] = 0;
}
#endif

void CRenderer::RenderFadingInEntities(void) {
  PUSH_RENDERGROUP("CRenderer::RenderFadingInEntities");
  RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  SetCullMode(rwCULLMODECULLBACK);
  DeActivateDirectional();
  SetAmbientColours();
  CVisibilityPlugins::RenderFadingEntities();
  POP_RENDERGROUP();
}

void CRenderer::RenderFadingInUnderwaterEntities(void) {
  PUSH_RENDERGROUP("CRenderer::RenderFadingInUnderwaterEntities");
  DeActivateDirectional();
  SetAmbientColours();
  CVisibilityPlugins::RenderFadingUnderwaterEntities();
  POP_RENDERGROUP();
}

void CRenderer::RenderCollisionLines(void) {
  int i;

  // game doesn't draw fading in entities
  // this should probably be fixed
  for (i = 0; i < ms_nNoOfVisibleEntities; i++) {
    CEntity *e = ms_aVisibleEntityPtrs[i];
    if (Abs(e->GetPosition().x - ms_vecCameraPosition.x) < 100.0f &&
        Abs(e->GetPosition().y - ms_vecCameraPosition.y) < 100.0f)
      CCollision::DrawColModel(e->GetMatrix(), *e->GetColModel());
  }
}

enum Visbility { VIS_INVISIBLE, VIS_VISIBLE, VIS_OFFSCREEN, VIS_STREAMME };

// Time Objects can be time culled if
//   other == -1 || CModelInfo::GetModelInfo(other)->GetRwObject()
// i.e. we have to draw even at the wrong time if
//   other != -1 && CModelInfo::GetModelInfo(other)->GetRwObject() == nil

#define OTHERUNAVAILABLE                                                       \
  (other != -1 && CModelInfo::GetModelInfo(other)->GetRwObject() == nil)
#define CANTIMECULL (!OTHERUNAVAILABLE)

// The atomic a building is drawn with while it is inside the switch distance.
// Its own distance list is not used there any more: one distance decides now,
// and the generated proxy covers everything past it.
static RpAtomic *FullDetailAtomic(CSimpleModelInfo *mi) {
  int i = 0;
  if (mi->m_isDamaged)
    i = mi->m_firstDamaged;
  // m_atomics[2] can be the related model of a big building, never geometry
  // to draw at this point.
  if (i >= mi->m_numAtomics || i > 1)
    i = 0;
  return mi->m_atomics[i];
}

static int32 SetupFullDetailVisibility(CEntity *ent, CSimpleModelInfo *mi,
                                       float dist, bool request) {
  RpAtomic *a = FullDetailAtomic(mi);
  mi->m_isDamaged = false;

  if (a != nil) {
    if (ent->m_rwObject == nil)
      ent->CreateRwObject();
    if (ent->m_rwObject == nil || !ent->bIsVisible)
      return VIS_INVISIBLE;

    RpAtomic *rwobj = (RpAtomic *)ent->m_rwObject;
    if (RpAtomicGetGeometry(a) != RpAtomicGetGeometry(rwobj))
      RpAtomicSetGeometry(rwobj, RpAtomicGetGeometry(a),
                          rpATOMICSAMEBOUNDINGSPHERE);

    mi->IncreaseAlpha();
    if (!ent->GetIsOnScreen() || ent->IsEntityOccluded()) {
      mi->m_alpha = 255;
      return VIS_OFFSCREEN;
    }

    // A model that is still inside its own distance fades in after loading the
    // way it always did. Further out it is drawn opaque: there is no authored
    // LOD atomic to blend with any more.
    if (mi->m_alpha != 255 && dist < mi->GetLargestLodDistance()) {
      CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
      ent->bDistanceFade = true;
      return VIS_INVISIBLE;
    }
    mi->m_alpha = 255;

    if (mi->m_drawLast || ent->bDrawLast) {
      if (CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist)) {
        ent->bDistanceFade = false;
        return VIS_INVISIBLE;
      }
    }
    return VIS_VISIBLE;
  }

  // Not loaded. The switch distance is the range it is streamed for now.
  if (dist - STREAM_DISTANCE < LOD_DISTANCE && request)
    return VIS_STREAMME;
  return VIS_INVISIBLE;
}

int32 CRenderer::SetupEntityVisibility(CEntity *ent) {
  CSimpleModelInfo *mi =
      (CSimpleModelInfo *)CModelInfo::GetModelInfo(ent->m_modelIndex);
  CTimeModelInfo *ti;
  int32 other;
  float dist;

  bool request = true;
  if (mi->GetModelType() == MITYPE_TIME) {
    ti = (CTimeModelInfo *)mi;
    other = ti->GetOtherTimeModel();
    if (CClock::GetIsTimeInRange(ti->GetTimeOn(), ti->GetTimeOff())) {
      // don't fade in, or between time objects
      if (CANTIMECULL)
        ti->m_alpha = 255;
    } else {
      // Hide if possible
      if (CANTIMECULL) {
        ent->DeleteRwObject();
        return VIS_INVISIBLE;
      }
      // can't cull, so we'll try to draw this one, but don't request
      // it since what we really want is the other one.
      request = false;
    }
  } else {
    if (mi->GetModelType() != MITYPE_SIMPLE &&
        mi->GetModelType() != MITYPE_WEAPON) {
      if (FindPlayerVehicle() == ent &&
          TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_1STPERSON &&
          !(FindPlayerVehicle()->IsBike() &&
            ((CBike *)FindPlayerVehicle())->bWheelieCam)) {
        // Player's vehicle in first person mode
        CVehicle *veh = (CVehicle *)ent;
        int model = veh->GetModelIndex();
        int direction = TheCamera.Cams[TheCamera.ActiveCam].DirectionWasLooking;
        if (direction == LOOKING_FORWARD || ent->GetModelIndex() == MI_RHINO ||
            ent->GetModelIndex() == MI_COACH ||
            TheCamera.m_bInATunnelAndABigVehicle ||
            direction == LOOKING_BEHIND &&
                veh->pHandling->Flags & HANDLING_UNKNOWN) {
          ent->bNoBrightHeadLights = true;
          return VIS_OFFSCREEN;
        }

        if (direction != LOOKING_BEHIND || !veh->IsBoat() ||
            model == MI_REEFER || model == MI_TROPIC || model == MI_PREDATOR ||
            model == MI_SKIMMER) {
          m_pFirstPersonVehicle = (CVehicle *)ent;
          ent->bNoBrightHeadLights = false;
          return VIS_OFFSCREEN;
        }
      }

      // All sorts of Clumps
      if (ent->m_rwObject == nil || !ent->bIsVisible)
        return VIS_INVISIBLE;
      if (!ent->GetIsOnScreen() || ent->IsEntityOccluded())
        return VIS_OFFSCREEN;
      if (ent->bDrawLast) {
        dist = (ent->GetPosition() - ms_vecCameraPosition).Magnitude();
        CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
        ent->bDistanceFade = false;
        return VIS_INVISIBLE;
      }
      return VIS_VISIBLE;
    }
    if (ent->bDontStream) {
      if (ent->m_rwObject == nil || !ent->bIsVisible)
        return VIS_INVISIBLE;
      if (!ent->GetIsOnScreen() || ent->IsEntityOccluded())
        return VIS_OFFSCREEN;
      if (ent->bDrawLast) {
        dist = (ent->GetPosition() - ms_vecCameraPosition).Magnitude();
        CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
        ent->bDistanceFade = false;
        return VIS_INVISIBLE;
      }
      return VIS_VISIBLE;
    }
  }

  // Simple ModelInfo

  if (!IsAreaVisible(ent->m_area))
    return VIS_INVISIBLE;

  dist = (ent->GetPosition() - ms_vecCameraPosition).Magnitude();

  if (ent->IsObject() && ent->bRenderDamaged)
    mi->m_isDamaged = true;

  // Generated mode: the real model inside the switch distance, and nothing
  // else. Everything past it is the merged stand-ins, which the renderer draws
  // on their own (LodGen::Render); an entity out there is not drawn at all, so
  // a level is never drawn twice and the far field costs nothing per entity.
  if (LodGen::Wanted() && mi->IsBuilding()) {
    if (mi->m_isLodModel)
      return VIS_INVISIBLE;
    if (LodGen::Eligible(mi))
      return dist < LOD_DISTANCE
                 ? SetupFullDetailVisibility(ent, mi, dist, request)
                 : VIS_INVISIBLE;
  }

  // Generated mode: the stand-in is not drawn at all, because the chain covers
  // the far map for it. This is the mode test and not Wanted(), so a disabled
  // chain does not leave a hole where the authored far scenery used to be.
  if (LodGen::Generated() && mi->m_isLodModel)
    return VIS_INVISIBLE;

  RpAtomic *a = mi->GetAtomicFromDistance(dist);
  if (a) {
    mi->m_isDamaged = false;
    if (ent->m_rwObject == nil)
      ent->CreateRwObject();
    assert(ent->m_rwObject);
    RpAtomic *rwobj = (RpAtomic *)ent->m_rwObject;
    // Make sure our atomic uses the right geometry and not
    // that of an atomic for another draw distance.
    if (RpAtomicGetGeometry(a) != RpAtomicGetGeometry(rwobj))
      RpAtomicSetGeometry(
          rwobj, RpAtomicGetGeometry(a),
          rpATOMICSAMEBOUNDINGSPHERE); // originally 5 (mistake?)
    mi->IncreaseAlpha();
    if (ent->m_rwObject == nil || !ent->bIsVisible)
      return VIS_INVISIBLE;

    if (!ent->GetIsOnScreen() || ent->IsEntityOccluded()) {
      mi->m_alpha = 255;
      return VIS_OFFSCREEN;
    }

    if (mi->m_alpha != 255) {
      CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
      ent->bDistanceFade = true;
      return VIS_INVISIBLE;
    }

    if (mi->m_drawLast || ent->bDrawLast) {
      if (CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist)) {
        ent->bDistanceFade = false;
        return VIS_INVISIBLE;
      }
    }
    return VIS_VISIBLE;
  }

  // Object is not loaded, figure out what to do

  if (mi->m_noFade) {
    mi->m_isDamaged = false;
    // request model
    if (dist - STREAM_DISTANCE < mi->GetLargestLodDistance() && request)
      return VIS_STREAMME;
    return VIS_INVISIBLE;
  }

  // We might be fading

  a = mi->GetAtomicFromDistance(dist - FADE_DISTANCE);
  mi->m_isDamaged = false;
  if (a == nil) {
    // request model
    if (dist - FADE_DISTANCE - STREAM_DISTANCE < mi->GetLargestLodDistance() &&
        request)
      return VIS_STREAMME;
    return VIS_INVISIBLE;
  }

  if (ent->m_rwObject == nil)
    ent->CreateRwObject();
  assert(ent->m_rwObject);
  RpAtomic *rwobj = (RpAtomic *)ent->m_rwObject;
  if (RpAtomicGetGeometry(a) != RpAtomicGetGeometry(rwobj))
    RpAtomicSetGeometry(rwobj, RpAtomicGetGeometry(a),
                        rpATOMICSAMEBOUNDINGSPHERE); // originally 5 (mistake?)
  mi->IncreaseAlpha();
  if (ent->m_rwObject == nil || !ent->bIsVisible)
    return VIS_INVISIBLE;

  if (!ent->GetIsOnScreen() || ent->IsEntityOccluded()) {
    mi->m_alpha = 255;
    return VIS_OFFSCREEN;
  } else {
    CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
    ent->bDistanceFade = true;
    return VIS_OFFSCREEN; // Why this?
  }
}

int32 CRenderer::SetupBigBuildingVisibility(CEntity *ent) {
  CSimpleModelInfo *mi =
      (CSimpleModelInfo *)CModelInfo::GetModelInfo(ent->m_modelIndex);
  CTimeModelInfo *ti;
  int32 other;

  if (!IsAreaVisible(ent->m_area))
    return VIS_INVISIBLE;

  bool request = true;
  if (mi->GetModelType() == MITYPE_TIME) {
    ti = (CTimeModelInfo *)mi;
    other = ti->GetOtherTimeModel();
    if (CClock::GetIsTimeInRange(ti->GetTimeOn(), ti->GetTimeOff())) {
      // don't fade in, or between time objects
      if (CANTIMECULL)
        ti->m_alpha = 255;
    } else {
      // Hide if possible
      if (CANTIMECULL) {
        ent->DeleteRwObject();
        return VIS_INVISIBLE;
      }
      // can't cull, so we'll try to draw this one, but don't request
      // it since what we really want is the other one.
      request = false;
    }
  } else if (mi->GetModelType() == MITYPE_VEHICLE)
    return ent->IsVisible() ? VIS_VISIBLE : VIS_INVISIBLE;

  float dist = (ms_vecCameraPosition - ent->GetPosition()).Magnitude();
  CSimpleModelInfo *nonLOD = mi->GetRelatedModel();

  // Generated mode: past the switch distance the merged stand-ins of the whole
  // map draw this big building, so the entity itself stops here.
  if (LodGen::Wanted() && mi->m_isLodModel)
    return VIS_INVISIBLE;
  if (LodGen::Wanted() && LodGen::Eligible(mi) && dist >= LOD_DISTANCE)
    return VIS_INVISIBLE;

  // An authored stand-in takes the ordinary path below, exactly as in the
  // retail engine: its near distance is the draw distance of the model it
  // stands in for (see CSimpleModelInfo::SetAuthoredStandIn), so the test right
  // below keeps it off screen while the real model is drawn, and its own IDE
  // draw distance is what lets it cover the far map once that model stops.
  // There is no rule of its own that would let it appear at any distance.

  // Find out whether to draw below near distance.
  // This is only the case if there is a non-LOD which is either not
  // loaded or not completely faded in yet.
  if (dist < mi->GetNearDistance() && dist < LOD_DISTANCE) {
    // No non-LOD or non-LOD is completely visible.
    // The alpha test is kept as a hard requirement only while the model
    // really is fading in: if the non-LOD has its RW object but its alpha
    // appears stuck (which happens when streaming keeps evicting and
    // reloading it), the LOD would never disappear and the two would be
    // drawn on top of each other.
    if (nonLOD == nil || nonLOD->GetRwObject())
      return VIS_INVISIBLE;

    // But if it is a time object, we'd rather draw the wrong
    // non-LOD than the right LOD.
    if (nonLOD->GetModelType() == MITYPE_TIME) {
      ti = (CTimeModelInfo *)nonLOD;
      other = ti->GetOtherTimeModel();
      if (other != -1 && CModelInfo::GetModelInfo(other)->GetRwObject())
        return VIS_INVISIBLE;
    }
  }

  RpAtomic *a = mi->GetFirstAtomicFromDistance(dist);
  if (a) {
    if (ent->m_rwObject == nil)
      ent->CreateRwObject();
    assert(ent->m_rwObject);
    RpAtomic *rwobj = (RpAtomic *)ent->m_rwObject;

    // Make sure our atomic uses the right geometry and not
    // that of an atomic for another draw distance.
    if (RpAtomicGetGeometry(a) != RpAtomicGetGeometry(rwobj))
      RpAtomicSetGeometry(
          rwobj, RpAtomicGetGeometry(a),
          rpATOMICSAMEBOUNDINGSPHERE); // originally 5 (mistake?)
    mi->IncreaseAlpha();
    if (!ent->IsVisible() || !ent->GetIsOnScreenComplex() ||
        ent->IsEntityOccluded()) {
      mi->m_alpha = 255;
      return VIS_INVISIBLE;
    }

    if (mi->m_alpha != 255) {
      CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
      ent->bDistanceFade = true;
      return VIS_INVISIBLE;
    }

    if (mi->m_drawLast) {
      CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
      ent->bDistanceFade = false;
      return VIS_INVISIBLE;
    }
    return VIS_VISIBLE;
  }

  if (mi->m_noFade) {
    ent->DeleteRwObject();
    return VIS_INVISIBLE;
  }

  // get faded atomic
  a = mi->GetFirstAtomicFromDistance(dist - FADE_DISTANCE);
  if (a == nil) {
    if (ent->bStreamBIGBuilding &&
        dist - STREAM_DISTANCE < mi->GetLodDistance(0) && request) {
      return ent->GetIsOnScreen() ? VIS_STREAMME : VIS_INVISIBLE;
    } else {
      ent->DeleteRwObject();
      return VIS_INVISIBLE;
    }
  }

  // Fade...
  if (ent->m_rwObject == nil)
    ent->CreateRwObject();
  assert(ent->m_rwObject);
  RpAtomic *rwobj = (RpAtomic *)ent->m_rwObject;
  if (RpAtomicGetGeometry(a) != RpAtomicGetGeometry(rwobj))
    RpAtomicSetGeometry(rwobj, RpAtomicGetGeometry(a),
                        rpATOMICSAMEBOUNDINGSPHERE); // originally 5 (mistake?)
  mi->IncreaseAlpha();
  if (!ent->IsVisible() || !ent->GetIsOnScreenComplex() ||
      ent->IsEntityOccluded()) {
    mi->m_alpha = 255;
    return VIS_INVISIBLE;
  }
  CVisibilityPlugins::InsertEntityIntoSortedList(ent, dist);
  ent->bDistanceFade = true;
  return VIS_INVISIBLE;
}

void CRenderer::ConstructRenderList(void) {
  COcclusion::ProcessBeforeRendering();
#ifdef NEW_RENDERER
  if (!gbNewRenderer)
#endif
  {
    ms_nNoOfVisibleEntities = 0;
    ms_nNoOfInVisibleEntities = 0;
  }
  // The counters are read before they are reset: they belong to the frame that
  // was just drawn, and reporting them after the reset would always read zero.
  RenderProfile::Report();
  RenderProfile::Frame();
  RenderProfile::BeginScan();
  ms_vecCameraPosition = TheCamera.GetPosition();

  // unused
  pFullBlockedRanges = nil;
  pEmptyBlockedRanges = aBlockedRanges;
  for (int i = 0; i < 16; i++) {
    aBlockedRanges[i].prev = &aBlockedRanges[i - 1];
    aBlockedRanges[i].next = &aBlockedRanges[i + 1];
  }
  aBlockedRanges[0].prev = nil;
  aBlockedRanges[15].next = nil;

  // unused
  TestCloseThings = 0;
  TestBigThings = 0;

  ScanWorld();
  RenderProfile::EndScan();
}

void LimitFrustumVector(CVector &vec1, const CVector &vec2, float l) {
  float f;
  f = (l - vec2.z) / (vec1.z - vec2.z);
  vec1.x = f * (vec1.x - vec2.x) + vec2.x;
  vec1.y = f * (vec1.y - vec2.y) + vec2.y;
  vec1.z = f * (vec1.z - vec2.z) + vec2.z;
}

enum Corners {
  CORNER_CAM = 0,
  CORNER_FAR_TOPLEFT,
  CORNER_FAR_TOPRIGHT,
  CORNER_FAR_BOTRIGHT,
  CORNER_FAR_BOTLEFT,
  CORNER_LOD_LEFT,
  CORNER_LOD_RIGHT,
  CORNER_PRIO_LEFT,
  CORNER_PRIO_RIGHT,
};

void CRenderer::ScanWorld(void) {
  float f = RwCameraGetFarClipPlane(TheCamera.m_pRwCamera);
  RwV2d vw = *RwCameraGetViewWindow(TheCamera.m_pRwCamera);
  CVector vectors[9];
  RwMatrix *cammatrix;
  RwV2d poly[3];

  memset(vectors, 0, sizeof(vectors));
  vectors[CORNER_FAR_TOPLEFT].x = -vw.x * f;
  vectors[CORNER_FAR_TOPLEFT].y = vw.y * f;
  vectors[CORNER_FAR_TOPLEFT].z = f;
  vectors[CORNER_FAR_TOPRIGHT].x = vw.x * f;
  vectors[CORNER_FAR_TOPRIGHT].y = vw.y * f;
  vectors[CORNER_FAR_TOPRIGHT].z = f;
  vectors[CORNER_FAR_BOTRIGHT].x = vw.x * f;
  vectors[CORNER_FAR_BOTRIGHT].y = -vw.y * f;
  vectors[CORNER_FAR_BOTRIGHT].z = f;
  vectors[CORNER_FAR_BOTLEFT].x = -vw.x * f;
  vectors[CORNER_FAR_BOTLEFT].y = -vw.y * f;
  vectors[CORNER_FAR_BOTLEFT].z = f;

  cammatrix = RwFrameGetMatrix(RwCameraGetFrame(TheCamera.m_pRwCamera));

  // Only the detail range is scanned for entities now: the far scenery is not
  // entities in this mode (it is the merged stand-ins), and in original mode
  // the authored stand-ins come from the big building lists, which are drawn
  // wherever they are. Scanning out to the world edge here would cost a couple
  // of thousand visibility tests per frame for nothing.
  float lodDist = LOD_DISTANCE;

  m_pFirstPersonVehicle = nil;
  CVisibilityPlugins::InitAlphaEntityList();
  CWorld::AdvanceCurrentScanCode();

  // unused
  static CVector prevPos;
  static CVector prevFwd;
  static bool smallMovement;
  smallMovement =
      (TheCamera.GetPosition() - prevPos).MagnitudeSqr() < SQR(4.0f) &&
      DotProduct(TheCamera.GetForward(), prevFwd) > 0.98f;
  prevPos = TheCamera.GetPosition();
  prevFwd = TheCamera.GetForward();

  if (cammatrix->at.z > 0.0f) {
    // looking up, bottom corners are further away
    vectors[CORNER_LOD_LEFT] = vectors[CORNER_FAR_BOTLEFT] * lodDist / f;
    vectors[CORNER_LOD_RIGHT] = vectors[CORNER_FAR_BOTRIGHT] * lodDist / f;
  } else {
    // looking down, top corners are further away
    vectors[CORNER_LOD_LEFT] = vectors[CORNER_FAR_TOPLEFT] * lodDist / f;
    vectors[CORNER_LOD_RIGHT] = vectors[CORNER_FAR_TOPRIGHT] * lodDist / f;
  }
  // The priority area stays the small one around the camera: it is what makes
  // the player's own surroundings load first.
  float prio = LOD_DISTANCE * 0.2f / lodDist;
  vectors[CORNER_PRIO_LEFT].x = vectors[CORNER_LOD_LEFT].x * prio;
  vectors[CORNER_PRIO_LEFT].y = vectors[CORNER_LOD_LEFT].y * prio;
  vectors[CORNER_PRIO_LEFT].z = vectors[CORNER_LOD_LEFT].z;
  vectors[CORNER_PRIO_RIGHT].x = vectors[CORNER_LOD_RIGHT].x * prio;
  vectors[CORNER_PRIO_RIGHT].y = vectors[CORNER_LOD_RIGHT].y * prio;
  vectors[CORNER_PRIO_RIGHT].z = vectors[CORNER_LOD_RIGHT].z;
  RwV3dTransformPoints(vectors, vectors, 9, cammatrix);

  m_loadingPriority = false;
  if (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_TOPDOWN ||
#ifdef FIX_BUGS
      TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_GTACLASSIC ||
#endif
      TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_TOP_DOWN_PED) {
    CRect rect;
    int x1, x2, y1, y2;
    LimitFrustumVector(vectors[CORNER_FAR_TOPLEFT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_TOPLEFT]);
    LimitFrustumVector(vectors[CORNER_FAR_TOPRIGHT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_TOPRIGHT]);
    LimitFrustumVector(vectors[CORNER_FAR_BOTRIGHT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_BOTRIGHT]);
    LimitFrustumVector(vectors[CORNER_FAR_BOTLEFT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_BOTLEFT]);
    x1 = CWorld::GetSectorIndexX(rect.left);
    if (x1 < 0)
      x1 = 0;
    x2 = CWorld::GetSectorIndexX(rect.right);
    x2 = CWorld::ClampSectorX(x2);
    y1 = CWorld::GetSectorIndexY(rect.top);
    if (y1 < 0)
      y1 = 0;
    y2 = CWorld::GetSectorIndexY(rect.bottom);
    y2 = CWorld::ClampSectorY(y2);
    for (; x1 <= x2; x1++)
      for (int y = y1; y <= y2; y++)
        ScanSectorList(CWorld::GetSector(x1, y)->m_lists);
  } else {
#ifdef GTA_TRAIN
    CVehicle *train = FindPlayerTrain();
    if (train && train->GetPosition().z < 0.0f) {
      poly[0].x = CWorld::GetSectorX(vectors[CORNER_CAM].x);
      poly[0].y = CWorld::GetSectorY(vectors[CORNER_CAM].y);
      poly[1].x = CWorld::GetSectorX(vectors[CORNER_LOD_LEFT].x);
      poly[1].y = CWorld::GetSectorY(vectors[CORNER_LOD_LEFT].y);
      poly[2].x = CWorld::GetSectorX(vectors[CORNER_LOD_RIGHT].x);
      poly[2].y = CWorld::GetSectorY(vectors[CORNER_LOD_RIGHT].y);
      ScanSectorPoly(poly, 3, ScanSectorList_Subway);
    } else
#endif
    {
      if (f > lodDist) {
        // priority
        poly[0].x = CWorld::GetSectorX(vectors[CORNER_CAM].x);
        poly[0].y = CWorld::GetSectorY(vectors[CORNER_CAM].y);
        poly[1].x = CWorld::GetSectorX(vectors[CORNER_PRIO_LEFT].x);
        poly[1].y = CWorld::GetSectorY(vectors[CORNER_PRIO_LEFT].y);
        poly[2].x = CWorld::GetSectorX(vectors[CORNER_PRIO_RIGHT].x);
        poly[2].y = CWorld::GetSectorY(vectors[CORNER_PRIO_RIGHT].y);
        ScanSectorPoly(poly, 3, ScanSectorList_Priority);

        // below LOD
        poly[0].x = CWorld::GetSectorX(vectors[CORNER_CAM].x);
        poly[0].y = CWorld::GetSectorY(vectors[CORNER_CAM].y);
        poly[1].x = CWorld::GetSectorX(vectors[CORNER_LOD_LEFT].x);
        poly[1].y = CWorld::GetSectorY(vectors[CORNER_LOD_LEFT].y);
        poly[2].x = CWorld::GetSectorX(vectors[CORNER_LOD_RIGHT].x);
        poly[2].y = CWorld::GetSectorY(vectors[CORNER_LOD_RIGHT].y);
        ScanSectorPoly(poly, 3, ScanSectorList);
      } else {
        poly[0].x = CWorld::GetSectorX(vectors[CORNER_CAM].x);
        poly[0].y = CWorld::GetSectorY(vectors[CORNER_CAM].y);
        poly[1].x = CWorld::GetSectorX(vectors[CORNER_FAR_TOPLEFT].x);
        poly[1].y = CWorld::GetSectorY(vectors[CORNER_FAR_TOPLEFT].y);
        poly[2].x = CWorld::GetSectorX(vectors[CORNER_FAR_TOPRIGHT].x);
        poly[2].y = CWorld::GetSectorY(vectors[CORNER_FAR_TOPRIGHT].y);
        ScanSectorPoly(poly, 3, ScanSectorList);
      }

#ifdef NO_ISLAND_LOADING
      // Every island's big buildings: with the island LOD models gone,
      // these are what the player sees across the water.
      ScanBigBuildingList(CWorld::GetBigBuildingList(LEVEL_BEACH));
      ScanBigBuildingList(CWorld::GetBigBuildingList(LEVEL_MAINLAND));
#else
      {
#ifdef FIX_BUGS
        if (CCollision::ms_collisionInMemory != LEVEL_GENERIC)
#endif
          ScanBigBuildingList(CWorld::GetBigBuildingList(CGame::currLevel));
      }
#endif
      ScanBigBuildingList(CWorld::GetBigBuildingList(LEVEL_GENERIC));
    }
  }
}

void CRenderer::RequestObjectsInFrustum(void) {
  float f = RwCameraGetFarClipPlane(TheCamera.m_pRwCamera);
  RwV2d vw = *RwCameraGetViewWindow(TheCamera.m_pRwCamera);
  CVector vectors[9];
  RwMatrix *cammatrix;
  RwV2d poly[3];

  memset(vectors, 0, sizeof(vectors));
  vectors[CORNER_FAR_TOPLEFT].x = -vw.x * f;
  vectors[CORNER_FAR_TOPLEFT].y = vw.y * f;
  vectors[CORNER_FAR_TOPLEFT].z = f;
  vectors[CORNER_FAR_TOPRIGHT].x = vw.x * f;
  vectors[CORNER_FAR_TOPRIGHT].y = vw.y * f;
  vectors[CORNER_FAR_TOPRIGHT].z = f;
  vectors[CORNER_FAR_BOTRIGHT].x = vw.x * f;
  vectors[CORNER_FAR_BOTRIGHT].y = -vw.y * f;
  vectors[CORNER_FAR_BOTRIGHT].z = f;
  vectors[CORNER_FAR_BOTLEFT].x = -vw.x * f;
  vectors[CORNER_FAR_BOTLEFT].y = -vw.y * f;
  vectors[CORNER_FAR_BOTLEFT].z = f;

  cammatrix = RwFrameGetMatrix(RwCameraGetFrame(TheCamera.m_pRwCamera));

  // Only the detail range is requested here: a proxy does not need its model
  // loaded, and asking for the whole world draw distance at once would drown
  // the streaming budget.
  float lodDist = LOD_DISTANCE;

  CWorld::AdvanceCurrentScanCode();
  ms_vecCameraPosition = TheCamera.GetPosition();

  if (cammatrix->at.z > 0.0f) {
    // looking up, bottom corners are further away
    vectors[CORNER_LOD_LEFT] = vectors[CORNER_FAR_BOTLEFT] * lodDist / f;
    vectors[CORNER_LOD_RIGHT] = vectors[CORNER_FAR_BOTRIGHT] * lodDist / f;
  } else {
    // looking down, top corners are further away
    vectors[CORNER_LOD_LEFT] = vectors[CORNER_FAR_TOPLEFT] * lodDist / f;
    vectors[CORNER_LOD_RIGHT] = vectors[CORNER_FAR_TOPRIGHT] * lodDist / f;
  }
  float prio = LOD_DISTANCE * 0.2f / lodDist;
  vectors[CORNER_PRIO_LEFT].x = vectors[CORNER_LOD_LEFT].x * prio;
  vectors[CORNER_PRIO_LEFT].y = vectors[CORNER_LOD_LEFT].y * prio;
  vectors[CORNER_PRIO_LEFT].z = vectors[CORNER_LOD_LEFT].z;
  vectors[CORNER_PRIO_RIGHT].x = vectors[CORNER_LOD_RIGHT].x * prio;
  vectors[CORNER_PRIO_RIGHT].y = vectors[CORNER_LOD_RIGHT].y * prio;
  vectors[CORNER_PRIO_RIGHT].z = vectors[CORNER_LOD_RIGHT].z;
  RwV3dTransformPoints(vectors, vectors, 9, cammatrix);

  if (TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_TOPDOWN ||
#ifdef FIX_BUGS
      TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_GTACLASSIC ||
#endif
      TheCamera.Cams[TheCamera.ActiveCam].Mode == CCam::MODE_TOP_DOWN_PED) {
    CRect rect;
    int x1, x2, y1, y2;
    LimitFrustumVector(vectors[CORNER_FAR_TOPLEFT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_TOPLEFT]);
    LimitFrustumVector(vectors[CORNER_FAR_TOPRIGHT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_TOPRIGHT]);
    LimitFrustumVector(vectors[CORNER_FAR_BOTRIGHT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_BOTRIGHT]);
    LimitFrustumVector(vectors[CORNER_FAR_BOTLEFT], vectors[CORNER_CAM],
                       -100.0f);
    rect.ContainPoint(vectors[CORNER_FAR_BOTLEFT]);
    x1 = CWorld::GetSectorIndexX(rect.left);
    if (x1 < 0)
      x1 = 0;
    x2 = CWorld::GetSectorIndexX(rect.right);
    x2 = CWorld::ClampSectorX(x2);
    y1 = CWorld::GetSectorIndexY(rect.top);
    if (y1 < 0)
      y1 = 0;
    y2 = CWorld::GetSectorIndexY(rect.bottom);
    y2 = CWorld::ClampSectorY(y2);
    for (; x1 <= x2; x1++)
      for (int y = y1; y <= y2; y++)
        ScanSectorList_RequestModels(CWorld::GetSector(x1, y)->m_lists);
  } else {
    poly[0].x = CWorld::GetSectorX(vectors[CORNER_CAM].x);
    poly[0].y = CWorld::GetSectorY(vectors[CORNER_CAM].y);
    poly[1].x = CWorld::GetSectorX(vectors[CORNER_LOD_LEFT].x);
    poly[1].y = CWorld::GetSectorY(vectors[CORNER_LOD_LEFT].y);
    poly[2].x = CWorld::GetSectorX(vectors[CORNER_LOD_RIGHT].x);
    poly[2].y = CWorld::GetSectorY(vectors[CORNER_LOD_RIGHT].y);
    ScanSectorPoly(poly, 3, ScanSectorList_RequestModels);
  }
}

bool CEntity::SetupLighting(void) { return false; }

void CEntity::RemoveLighting(bool) {}

bool CPed::SetupLighting(void) {
  ActivateDirectional();
  SetAmbientColoursForPedsCarsAndObjects();

  if (bRenderScorched) {
    WorldReplaceNormalLightsWithScorched(Scene.world, 0.1f);
  } else {
    // Note that this lightMult is only affected by LIGHT_DARKEN. If there's no
    // LIGHT_DARKEN, it will be 1.0.
    float lightMult =
        CPointLights::GenerateLightsAffectingObject(&GetPosition());
    if (lightMult != 1.0f) {
      SetAmbientAndDirectionalColours(lightMult);
      return true;
    }
  }
  return false;
}

void CPed::RemoveLighting(bool reset) {
  if (!bRenderScorched) {
    CRenderer::RemoveVehiclePedLights(this, reset);
    if (reset)
      ReSetAmbientAndDirectionalColours();
  }
  SetAmbientColours();
  DeActivateDirectional();
}

float CalcNewDelta(RwV2d *a, RwV2d *b) { return (b->x - a->x) / (b->y - a->y); }

#ifdef FIX_BUGS
#define TOINT(x) ((int)Floor(x))
#else
#define TOINT(x) ((int)(x))
#endif

void CRenderer::ScanSectorPoly(RwV2d *poly, int32 numVertices,
                               void (*scanfunc)(CPtrList *)) {
  float miny, maxy;
  int y, yend;
  int x, xstart, xend;
  int i;
  int a1, a2, b1, b2;
  float deltaA, deltaB;
  float xA, xB;

  miny = poly[0].y;
  maxy = poly[0].y;
  a2 = 0;
  xstart = 9999;
  xend = -9999;

  for (i = 1; i < numVertices; i++) {
    if (poly[i].y > maxy)
      maxy = poly[i].y;
    if (poly[i].y < miny) {
      miny = poly[i].y;
      a2 = i;
    }
  }
  y = TOINT(miny);
  yend = TOINT(maxy);

  // Go left in poly to find first edge b
  b2 = a2;
  for (i = 0; i < numVertices; i++) {
    b1 = b2--;
    if (b2 < 0)
      b2 = numVertices - 1;
    if (poly[b1].x < xstart)
      xstart = TOINT(poly[b1].x);
    if (TOINT(poly[b1].y) != TOINT(poly[b2].y))
      break;
  }
  // Go right to find first edge a
  for (i = 0; i < numVertices; i++) {
    a1 = a2++;
    if (a2 == numVertices)
      a2 = 0;
    if (poly[a1].x > xend)
      xend = TOINT(poly[a1].x);
    if (TOINT(poly[a1].y) != TOINT(poly[a2].y))
      break;
  }

  // prestep x1 and x2 to next integer y
  deltaA = CalcNewDelta(&poly[a1], &poly[a2]);
  xA = deltaA * (Ceil(poly[a1].y) - poly[a1].y) + poly[a1].x;
  deltaB = CalcNewDelta(&poly[b1], &poly[b2]);
  xB = deltaB * (Ceil(poly[b1].y) - poly[b1].y) + poly[b1].x;

  if (y != yend) {
    if (deltaB < 0.0f && TOINT(xB) < xstart)
      xstart = TOINT(xB);
    if (deltaA >= 0.0f && TOINT(xA) > xend)
      xend = TOINT(xA);
  }

  while (y <= yend) {
    // scan one x-line
    for (x = xstart; x <= xend; x++)
      scanfunc(CWorld::GetSector(x, y)->m_lists);

    // advance one scan line
    y++;
    xA += deltaA;
    xB += deltaB;

    // update left side
    if (y == TOINT(poly[b2].y)) {
      // reached end of edge
      if (y == yend) {
        if (deltaB < 0.0f) {
          do {
            xstart = TOINT(poly[b2--].x);
            if (b2 < 0)
              b2 = numVertices - 1;
          } while (xstart > TOINT(poly[b2].x));
        } else
          xstart = TOINT(xB - deltaB);
      } else {
        // switch edges
        if (deltaB < 0.0f)
          xstart = TOINT(poly[b2].x);
        else
          xstart = TOINT(xB - deltaB);
        do {
          b1 = b2--;
          if (b2 < 0)
            b2 = numVertices - 1;
          if (TOINT(poly[b1].x) < xstart)
            xstart = TOINT(poly[b1].x);
        } while (y == TOINT(poly[b2].y));
        deltaB = CalcNewDelta(&poly[b1], &poly[b2]);
        xB = deltaB * (Ceil(poly[b1].y) - poly[b1].y) + poly[b1].x;
        if (deltaB < 0.0f && TOINT(xB) < xstart)
          xstart = TOINT(xB);
      }
    } else {
      if (deltaB < 0.0f)
        xstart = TOINT(xB);
      else
        xstart = TOINT(xB - deltaB);
    }

    // update right side
    if (y == TOINT(poly[a2].y)) {
      // reached end of edge
      if (y == yend) {
        if (deltaA < 0.0f)
          xend = TOINT(xA - deltaA);
        else {
          do {
            xend = TOINT(poly[a2++].x);
            if (a2 == numVertices)
              a2 = 0;
          } while (xend < TOINT(poly[a2].x));
        }
      } else {
        // switch edges
        if (deltaA < 0.0f)
          xend = TOINT(xA - deltaA);
        else
          xend = TOINT(poly[a2].x);
        do {
          a1 = a2++;
          if (a2 == numVertices)
            a2 = 0;
          if (TOINT(poly[a1].x) > xend)
            xend = TOINT(poly[a1].x);
        } while (y == TOINT(poly[a2].y));
        deltaA = CalcNewDelta(&poly[a1], &poly[a2]);
        xA = deltaA * (Ceil(poly[a1].y) - poly[a1].y) + poly[a1].x;
        if (deltaA >= 0.0f && TOINT(xA) > xend)
          xend = TOINT(xA);
      }
    } else {
      if (deltaA < 0.0f)
        xend = TOINT(xA - deltaA);
      else
        xend = TOINT(xA);
    }
  }
}

void CRenderer::InsertEntityIntoList(CEntity *ent) {
  RenderProfile::VisibleEntity();
#ifdef FIX_BUGS
  if (!ent->m_rwObject)
    return;
#endif

#ifdef NEW_RENDERER
  // TODO: there are more flags being checked here
  if (gbNewRenderer && (ent->IsVehicle() || ent->IsPed()))
    ms_aVisibleVehiclePtrs[ms_nNoOfVisibleVehicles++] = ent;
  else if (gbNewRenderer && ent->IsBuilding())
    ms_aVisibleBuildingPtrs[ms_nNoOfVisibleBuildings++] = ent;
  else
#endif
    ms_aVisibleEntityPtrs[ms_nNoOfVisibleEntities++] = ent;
}

void CRenderer::ScanBigBuildingList(CPtrList &list) {
  CPtrNode *node;
  CEntity *ent;
  int vis;

  int f = CTimer::GetRenderFrameCounter() & 3;
  for (node = list.first; node; node = node->next) {
    ent = (CEntity *)node->item;
    if (ent->bOffscreen || (ent->m_randomSeed & 3) != f) {
      ent->bOffscreen = true;
      vis = SetupBigBuildingVisibility(ent);
    } else
      vis = VIS_VISIBLE;
    switch (vis) {
    case VIS_VISIBLE:
      InsertEntityIntoList(ent);
      ent->bOffscreen = false;
      break;
    case VIS_STREAMME:
      if (!CStreaming::ms_disableStreaming)
        CStreaming::RequestModel(ent->GetModelIndex(), 0);
      break;
    }
  }
}

void CRenderer::ScanSectorList(CPtrList *lists) {
  CPtrNode *node;
  CPtrList *list;
  CEntity *ent;
  int i;
  float dx, dy;

  for (i = 0; i < NUMSECTORENTITYLISTS; i++) {
    list = &lists[i];
    for (node = list->first; node; node = node->next) {
      ent = (CEntity *)node->item;
      if (ent->m_scanCode == CWorld::GetCurrentScanCode())
        continue; // already seen
      ent->m_scanCode = CWorld::GetCurrentScanCode();
      ent->bOffscreen = false;
      RenderProfile::Tested();

      switch (SetupEntityVisibility(ent)) {
      case VIS_VISIBLE:
        RenderProfile::Visible();
        InsertEntityIntoList(ent);
        break;
      case VIS_INVISIBLE:
        if (!IsGlass(ent->GetModelIndex()))
          break;
        // fall through
      case VIS_OFFSCREEN:
        ent->bOffscreen = true;
        dx = ms_vecCameraPosition.x - ent->GetPosition().x;
        dy = ms_vecCameraPosition.y - ent->GetPosition().y;
        if (dx > -30.0f && dx < 30.0f && dy > -30.0f && dy < 30.0f &&
            ms_nNoOfInVisibleEntities < NUMINVISIBLEENTITIES - 1)
          ms_aInVisibleEntityPtrs[ms_nNoOfInVisibleEntities++] = ent;
        break;
      case VIS_STREAMME:
        RenderProfile::Streamed();
        if (!CStreaming::ms_disableStreaming)
          if (!m_loadingPriority || CStreaming::ms_numModelsRequested < 10)
            CStreaming::RequestModel(ent->GetModelIndex(), 0);
        break;
      }
    }
  }
}

void CRenderer::ScanSectorList_Priority(CPtrList *lists) {
  CPtrNode *node;
  CPtrList *list;
  CEntity *ent;
  int i;
  float dx, dy;

  for (i = 0; i < NUMSECTORENTITYLISTS; i++) {
    list = &lists[i];
    for (node = list->first; node; node = node->next) {
      ent = (CEntity *)node->item;
      if (ent->m_scanCode == CWorld::GetCurrentScanCode())
        continue; // already seen
      ent->m_scanCode = CWorld::GetCurrentScanCode();
      ent->bOffscreen = false;
      RenderProfile::Tested();

      switch (SetupEntityVisibility(ent)) {
      case VIS_VISIBLE:
        RenderProfile::Visible();
        InsertEntityIntoList(ent);
        break;
      case VIS_INVISIBLE:
        if (!IsGlass(ent->GetModelIndex()))
          break;
        // fall through
      case VIS_OFFSCREEN:
        ent->bOffscreen = true;
        dx = ms_vecCameraPosition.x - ent->GetPosition().x;
        dy = ms_vecCameraPosition.y - ent->GetPosition().y;
        if (dx > -30.0f && dx < 30.0f && dy > -30.0f && dy < 30.0f &&
            ms_nNoOfInVisibleEntities < NUMINVISIBLEENTITIES - 1)
          ms_aInVisibleEntityPtrs[ms_nNoOfInVisibleEntities++] = ent;
        break;
      case VIS_STREAMME:
        if (!CStreaming::ms_disableStreaming) {
          CStreaming::RequestModel(ent->GetModelIndex(), 0);
          if (CStreaming::ms_aInfoForModel[ent->GetModelIndex()].m_loadState !=
              STREAMSTATE_LOADED)
            m_loadingPriority = true;
        }
        break;
      }
    }
  }
}

#ifdef GTA_TRAIN
void CRenderer::ScanSectorList_Subway(CPtrList *lists) {
  CPtrNode *node;
  CPtrList *list;
  CEntity *ent;
  int i;
  float dx, dy;

  for (i = 0; i < NUMSECTORENTITYLISTS; i++) {
    list = &lists[i];
    for (node = list->first; node; node = node->next) {
      ent = (CEntity *)node->item;
      if (ent->m_scanCode == CWorld::GetCurrentScanCode())
        continue; // already seen
      ent->m_scanCode = CWorld::GetCurrentScanCode();
      ent->bOffscreen = false;
      switch (SetupEntityVisibility(ent)) {
      case VIS_VISIBLE:
        InsertEntityIntoList(ent);
        break;
      case VIS_OFFSCREEN:
        ent->bOffscreen = true;
        dx = ms_vecCameraPosition.x - ent->GetPosition().x;
        dy = ms_vecCameraPosition.y - ent->GetPosition().y;
        if (dx > -30.0f && dx < 30.0f && dy > -30.0f && dy < 30.0f &&
            ms_nNoOfInVisibleEntities < NUMINVISIBLEENTITIES - 1)
          ms_aInVisibleEntityPtrs[ms_nNoOfInVisibleEntities++] = ent;
        break;
      }
    }
  }
}
#endif

void CRenderer::ScanSectorList_RequestModels(CPtrList *lists) {
  CPtrNode *node;
  CPtrList *list;
  CEntity *ent;
  int i;

  for (i = 0; i < NUMSECTORENTITYLISTS; i++) {
    list = &lists[i];
    for (node = list->first; node; node = node->next) {
      ent = (CEntity *)node->item;
      if (ent->m_scanCode == CWorld::GetCurrentScanCode())
        continue; // already seen
      ent->m_scanCode = CWorld::GetCurrentScanCode();
      if (ShouldModelBeStreamed(ent, ms_vecCameraPosition))
        CStreaming::RequestModel(ent->GetModelIndex(), 0);
    }
  }
}

// Put big buildings in front
// This seems pointless because the sector lists shouldn't have big buildings in
// the first place
void CRenderer::SortBIGBuildings(void) {
  int x, y;
  for (int s = 0; s < CWorld::GetSectorCount(); s++) {
    CSector *sector = CWorld::GetSectorByIndex(s);
    SortBIGBuildingsForSectorList(&sector->m_lists[ENTITYLIST_BUILDINGS]);
    SortBIGBuildingsForSectorList(
        &sector->m_lists[ENTITYLIST_BUILDINGS_OVERLAP]);
  }
}

void CRenderer::SortBIGBuildingsForSectorList(CPtrList *list) {
  CPtrNode *node;
  CEntity *ent;

  for (node = list->first; node; node = node->next) {
    ent = (CEntity *)node->item;
    if (ent->bIsBIGBuilding) {
      list->RemoveNode(node);
      list->InsertNode(node);
    }
  }
}

bool CRenderer::ShouldModelBeStreamed(CEntity *ent, const CVector &campos) {
  if (!IsAreaVisible(ent->m_area))
    return false;
  CTimeModelInfo *mi =
      (CTimeModelInfo *)CModelInfo::GetModelInfo(ent->GetModelIndex());
  if (mi->GetModelType() == MITYPE_TIME)
    if (!CClock::GetIsTimeInRange(mi->GetTimeOn(), mi->GetTimeOff()))
      return false;
  float dist = (ent->GetPosition() - campos).Magnitude();
  // In generated mode only the detailed range is streamed: past it the merged
  // stand-ins draw the map, and they ask for the models they need themselves.
  // An authored stand-in is never streamed there.
  if (LodGen::Wanted()) {
    CSimpleModelInfo *simple = (CSimpleModelInfo *)mi;
    if (simple->m_isLodModel)
      return false;
    if (LodGen::Eligible(simple)) {
      if (mi->m_noFade)
        return dist - STREAM_DISTANCE < LOD_DISTANCE;
      return dist - FADE_DISTANCE - STREAM_DISTANCE < LOD_DISTANCE;
    }
  }
  float range = mi->GetLargestLodDistance();
  if (mi->m_noFade)
    return dist - STREAM_DISTANCE < range;
  else
    return dist - FADE_DISTANCE - STREAM_DISTANCE < range;
}

void CRenderer::RemoveVehiclePedLights(CEntity *ent, bool reset) {
  if (!ent->bRenderScorched) {
    CPointLights::RemoveLightsAffectingObject();
    if (reset)
      ReSetAmbientAndDirectionalColours();
  }
  SetAmbientColours();
  DeActivateDirectional();
}
