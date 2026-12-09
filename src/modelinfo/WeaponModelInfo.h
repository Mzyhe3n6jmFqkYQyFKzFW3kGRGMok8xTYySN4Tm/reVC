#ifndef __GTA_WEAPONMODELINFO_H__
#define __GTA_WEAPONMODELINFO_H__

#include "SimpleModelInfo.h"
#include "WeaponType.h"

class CWeaponModelInfo : public CSimpleModelInfo {
  union {
    int32 m_animFileIndex;
    // an owned heap buffer (new[]/delete[]), so it stays mutable
    char *m_animFileName;
  };

public:
  CWeaponModelInfo(void) : CSimpleModelInfo(MITYPE_WEAPON) {
    m_animFileIndex = -1;
  }

  virtual void SetAnimFile(const char *file);
  virtual void ConvertAnimFileIndex(void);
  virtual int GetAnimFileIndex(void);
  // no anim file: what an earlier definition of the same id left is dropped
  void ClearAnimFile(void) { m_animFileIndex = -1; }
  virtual void SetAtomic(int n, RpAtomic *atomic);

  void Init(void);
  void SetWeaponInfo(int32 weaponId);
  eWeaponType GetWeaponInfo(void);
};

#endif // __GTA_WEAPONMODELINFO_H__
