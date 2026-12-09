#ifndef __GTA_COLSTORE_H__
#define __GTA_COLSTORE_H__

#include "templates.h"

struct ColDef { // made up name
  int32 unused;
  bool isLoaded;
  // the file does not parse, so asking for it again would only loop
  bool failed;
  CRect bounds;
  char name[20];
  int16 minIndex;
  int16 maxIndex;
};

class CColStore {
  static CPool<ColDef, ColDef> *ms_pColPool;

public:
  static void Initialise(void);
  static void Shutdown(void);
  // The slots that exist now; the pool grows past COLSTORESIZE on demand.
  static int GetNumSlots(void) {
    return ms_pColPool ? ms_pColPool->GetSize() : 0;
  }
  static int32 GetSlotCapacity(void) {
    return ms_pColPool ? ms_pColPool->GetCapacity() : COLSTORESIZE;
  }
  static int AddColSlot(const char *name);
  static void RemoveColSlot(int32 slot);
  static int FindColSlot(const char *name);
  static const char *GetColName(int32 slot);
  static CRect &GetBoundingBox(int32 slot);
  static void IncludeModelIndex(int32 slot, int32 modelIndex);
  static bool LoadCol(int32 storeID, uint8 *buffer, int32 bufsize);
  static void RemoveCol(int32 slot);
  static void AddCollisionNeededAtPosn(const CVector2D &pos);
  static void ClearCollisionNeededAtPosn(void);
  static void LoadAllCollision(void);
  // Drops every loaded collision file and reads it again from disk. This is
  // what a level reload uses: the map stays, the collision comes back from
  // the files as they are now.
  static void ReloadAll(void);
  static void RemoveAllCollision(void);
  static void LoadCollision(const CVector2D &pos);
  static void RequestCollision(const CVector2D &pos);
  static void EnsureCollisionIsInMemory(const CVector2D &pos);
  static bool HasCollisionLoaded(const CVector2D &pos);

  static ColDef *GetSlot(int slot) {
    assert(slot >= 0);
    assert(ms_pColPool);
    assert(slot < ms_pColPool->GetSize());
    return ms_pColPool->GetSlot(slot);
  }
};

#endif // __GTA_COLSTORE_H__
