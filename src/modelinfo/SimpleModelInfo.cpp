#include "common.h"

#include "AnimManager.h"
#include "Camera.h"
#include "General.h"
#include "ModelInfo.h"
#include "Renderer.h"
#include "LodGen.h"
#include "coral.h"
#include "custompipes.h"

void CSimpleModelInfo::DeleteRwObject(void) {
  int i;
  RwFrame *f;
  for (i = 0; i < m_numAtomics; i++)
    if (m_atomics[i]) {
      f = RpAtomicGetFrame(m_atomics[i]);
      RpAtomicDestroy(m_atomics[i]);
      RwFrameDestroy(f);
      m_atomics[i] = nil;
      RemoveTexDictionaryRef();
      if (GetAnimFileIndex() != -1)
        CAnimManager::RemoveAnimBlockRef(GetAnimFileIndex());
    }
}

RwObject *CSimpleModelInfo::CreateInstance(void) {
  RpAtomic *atomic;
  if (m_atomics[0] != nil) {
    atomic = RpAtomicClone(m_atomics[0]);
  } else
    return nil;
  RpAtomicSetFrame(atomic, RwFrameCreate());
  return (RwObject *)atomic;
}

RwObject *CSimpleModelInfo::CreateInstance(RwMatrix *matrix) {
  RpAtomic *atomic;
  RwFrame *frame;

  if (m_atomics[0] != nil) {
    atomic = RpAtomicClone(m_atomics[0]);
  } else
    return nil;
  frame = RwFrameCreate();
  *RwFrameGetMatrix(frame) = *matrix;
  RpAtomicSetFrame(atomic, frame);
  return (RwObject *)atomic;
}

void CSimpleModelInfo::Init(void) {
  m_atomics[0] = nil;
  m_atomics[1] = nil;
  m_atomics[2] = nil;
  m_numAtomics = 0;
  m_firstDamaged = 0;
  m_wetRoadReflection = 0;
  m_isDamaged = 0;
  m_isBigBuilding = 0;
  m_isLodModel = 0;
  m_noFade = 0;
  m_drawLast = 0;
  m_additive = 0;
  m_isSubway = 0;
  m_ignoreLight = 0;
  m_noZwrite = 0;
  m_noShadows = 0;
  m_ignoreDrawDist = 0;
  m_isCodeGlass = 0;
  m_isArtistGlass = 0;
}

void CSimpleModelInfo::SetAtomic(int n, RpAtomic *atomic) {
  AddTexDictionaryRef();
  m_atomics[n] = atomic;
  if (GetAnimFileIndex() != -1)
    CAnimManager::AddAnimBlockRef(GetAnimFileIndex());
  RpGeometry *geo = RpAtomicGetGeometry(atomic);
  if (m_ignoreLight)
    RpGeometrySetFlags(geo, RpGeometryGetFlags(geo) & ~rpGEOMETRYLIGHT);
  if (RpGeometryGetFlags(geo) & rpGEOMETRYNORMALS &&
      RpGeometryGetNumTriangles(geo) > 200)
    debug("%s has %d polys\n", m_name, RpGeometryGetNumTriangles(geo));

#ifdef EXTENDED_PIPELINES
  // Coral shades the wet-road gloss inside its own pass, so a reflective model
  // and a plain one take the same pipeline and differ only by their material.
  Coral::AttachPropPipe(atomic);
#endif
}

void CSimpleModelInfo::SetLodDistances(float *dist) {
  m_lodDistances[0] = dist[0];
  m_lodDistances[1] = dist[1];
  m_lodDistances[2] = dist[2];
}

void CSimpleModelInfo::IncreaseAlpha(void) {
  if (m_alpha >= 0xEF)
    m_alpha = 0xFF;
  else
    m_alpha += 0x10;
}

float CSimpleModelInfo::GetLodDistance(int i) {
  return m_lodDistances[i] * TheCamera.LODDistMultiplier;
}

float CSimpleModelInfo::GetNearDistance(void) {
  return m_lodDistances[2] * TheCamera.LODDistMultiplier;
}

float CSimpleModelInfo::GetLargestLodDistance(void) {
  float d;
  if (m_firstDamaged == 0 || m_isDamaged)
    d = m_lodDistances[m_numAtomics - 1];
  else
    d = m_lodDistances[m_firstDamaged - 1];
  return d * TheCamera.LODDistMultiplier;
}

RpAtomic *CSimpleModelInfo::GetAtomicFromDistance(float dist) {
  int i;
  i = 0;
  if (m_isDamaged)
    i = m_firstDamaged;
  for (; i < m_numAtomics; i++)
    if (dist < m_lodDistances[i] * TheCamera.LODDistMultiplier)
      return m_atomics[i];
  return nil;
}

RpAtomic *CSimpleModelInfo::GetFirstAtomicFromDistance(float dist) {
  if (dist < m_lodDistances[0] * TheCamera.LODDistMultiplier)
    return m_atomics[0];
  return nil;
}

// The model another one is paired with by name: a map model and its authored
// stand-in share everything after the first three characters of the name.
// It does not set anything, so the caller can decide which of the two is the
// stand-in before committing.
CSimpleModelInfo *CSimpleModelInfo::FindPairedModel(const int32 *slots,
                                                    int32 count) {
  for (int32 i = 0; i < count; i++) {
    CBaseModelInfo *mi = CModelInfo::GetModelInfo(slots[i]);
    if (mi && mi != this && mi->IsSimple() &&
        !CGeneral::faststrcmp(GetModelName() + 3, mi->GetModelName() + 3))
      return (CSimpleModelInfo *)mi;
  }
  return nil;
}

void CSimpleModelInfo::FindRelatedModel(const int32 *slots, int32 count) {
  CSimpleModelInfo *mi = FindPairedModel(slots, count);
  if (mi != nil)
    SetRelatedModel(mi);
}

#define NEAR_DRAW_DIST 0.0f // 100.0f in liberty city

void CSimpleModelInfo::SetupBigBuilding(const int32 *slots, int32 count) {
  // Of the two models with the same name, the one authored with the longer
  // draw distance is the distant stand-in. This is decided from the IDE data
  // alone, so it does not move when the [Lod] settings change.
  CSimpleModelInfo *paired =
      (m_numAtomics <= 2) ? FindPairedModel(slots, count) : nil;
  if (paired != nil && m_lodDistances[0] > paired->m_lodDistances[0]) {
    m_isLodModel = 1;
    m_isBigBuilding = 1;
    SetRelatedModel(paired);
    m_lodDistances[2] =
        paired->GetLargestLodDistance() / TheCamera.LODDistMultiplier;
    if (m_drawLast) {
      m_drawLast = false;
      debug("%s was draw last\n", GetModelName());
    }
    return;
  }

  if (m_lodDistances[0] > LOD_DISTANCE) {
    m_isBigBuilding = 1;
    if (GetRelatedModel() == nil)
      m_lodDistances[2] = NEAR_DRAW_DIST;
  }
}

// The same state the name pairing above leaves on a stand-in, but the pair is
// the one the instance data named: the model is the far scenery of `main` and
// takes main's draw distance, so it is drawn wherever main stops.
void CSimpleModelInfo::SetAuthoredStandIn(CSimpleModelInfo *main) {
  if (main == nil || main == this)
    return;
  m_isLodModel = 1;
  m_isBigBuilding = 1;
  SetRelatedModel(main);
  m_lodDistances[2] =
      main->GetLargestLodDistance() / TheCamera.LODDistMultiplier;
  if (m_drawLast) {
    m_drawLast = false;
    debug("%s was draw last\n", GetModelName());
  }
}

void CSimpleModelInfo::ClearAuthoredStandIn(void) {
  if (!m_isLodModel)
    return;
  m_isLodModel = 0;
  SetRelatedModel(nil);
  // a model that is not a stand-in has no near distance of its own; this is
  // what the name pairing leaves on a near model
  m_lodDistances[2] = NEAR_DRAW_DIST;
}
