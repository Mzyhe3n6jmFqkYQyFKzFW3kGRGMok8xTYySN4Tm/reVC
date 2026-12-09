#ifndef __GTA_SIMPLEMODELINFO_H__
#define __GTA_SIMPLEMODELINFO_H__

#include "BaseModelInfo.h"

class CSimpleModelInfo : public CBaseModelInfo {
public:
  // atomics[2] is often a pointer to the non-LOD modelinfo
  RpAtomic *m_atomics[3];
  // m_lodDistances[2] holds the near distance for LODs
  float m_lodDistances[3];
  uint8 m_numAtomics;
  uint8 m_alpha;
  uint16 m_firstDamaged : 2; // 0: no damage model
                             // 1: 1 and 2 are damage models
                             // 2: 2 is damage model
  uint16 m_wetRoadReflection : 1;
  uint16 m_isDamaged : 1;

  uint16 m_isBigBuilding : 1;
  // This model exists only as another model's authored distant stand-in.
  // Decided at IDE load, independent of the [Lod] settings.
  uint16 m_isLodModel : 1;
  uint16 m_noFade : 1;
  uint16 m_drawLast : 1;
  uint16 m_additive : 1;

  uint16 m_isSubway : 1;
  uint16 m_ignoreLight : 1;
  uint16 m_noZwrite : 1;
  uint16 m_noShadows : 1;

  uint16 m_ignoreDrawDist : 1;
  uint16 m_isCodeGlass : 1;
  uint16 m_isArtistGlass : 1;

  CSimpleModelInfo(void) : CBaseModelInfo(MITYPE_SIMPLE) {}
  CSimpleModelInfo(ModelInfoType id) : CBaseModelInfo(id) {}
  ~CSimpleModelInfo() {}
  void DeleteRwObject(void);
  RwObject *CreateInstance(void);
  RwObject *CreateInstance(RwMatrix *);
  RwObject *GetRwObject(void) { return (RwObject *)m_atomics[0]; }

  virtual void SetAtomic(int n, RpAtomic *atomic);

  void Init(void);
  void IncreaseAlpha(void);
  void SetLodDistances(float *dist);
  float GetLodDistance(int i);
  float GetNearDistance(void);
  float GetLargestLodDistance(void);
  RpAtomic *GetAtomicFromDistance(float dist);
  RpAtomic *GetFirstAtomicFromDistance(float dist);
  CSimpleModelInfo *FindPairedModel(const int32 *slots, int32 count);
  void FindRelatedModel(const int32 *slots, int32 count);
  void SetupBigBuilding(const int32 *slots, int32 count);
  // The IPL named this model as the stand-in of `main`. The pairing comes from
  // the file's lod column instead of the name, so it is taken even when the
  // two names have nothing in common.
  void SetAuthoredStandIn(CSimpleModelInfo *main);
  // The IPL named this model as the near one of a stand-in: whatever the name
  // pairing made of it, it is not a stand-in itself.
  void ClearAuthoredStandIn(void);

  void SetNumAtomics(int n) { m_numAtomics = n; }
  CSimpleModelInfo *GetRelatedModel(void) {
    return (CSimpleModelInfo *)m_atomics[2];
  }
  void SetRelatedModel(CSimpleModelInfo *m) { m_atomics[2] = (RpAtomic *)m; }
};
// static_assert(sizeof(CSimpleModelInfo) == 0x4C, "CSimpleModelInfo: error");

#endif // __GTA_SIMPLEMODELINFO_H__
