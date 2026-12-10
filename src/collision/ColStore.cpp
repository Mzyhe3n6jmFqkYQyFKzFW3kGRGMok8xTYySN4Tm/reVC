#include "common.h"

#include "FileLoader.h"
#include "General.h"
#include "ModelInfo.h"
#include "Streaming.h"
#include "templates.h"

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);
#include "Camera.h"
#include "ColStore.h"
#include "Frontend.h"
#include "Physical.h"
#include "Pools.h"
#include "Script.h"
#include "Timer.h"
#include "debugmenu.h"

CPool<ColDef, ColDef> *CColStore::ms_pColPool;
#ifndef MASTER
bool bDispColInMem;
#endif

void CColStore::Initialise(void) {
  if (ms_pColPool == nil) {
    // the same number the streaming table reserved room for
    ms_pColPool = new CPool<ColDef, ColDef>(COLSTORESIZE, "CollisionFiles",
                                            CStreaming::GetMaxColSlots(), 16);
  }
  // slot 0, the one collision no file owns. Initialise runs again for every
  // level load, and adding it each time left a new unused slot behind.
  if (FindColSlot("generic") < 0)
    AddColSlot("generic");
#ifndef MASTER
  DebugMenuAddVarBool8("Debug", "Display collision in memory", &bDispColInMem, nil);
#endif
}

void CColStore::Shutdown(void) {
  int i;
  for (i = 0; i < GetNumSlots(); i++)
    RemoveColSlot(i);
  if (ms_pColPool)
    delete ms_pColPool;
  ms_pColPool = nil;
}

int CColStore::AddColSlot(const char *name) {
  ColDef *def = ms_pColPool->New();
  if (def == nil) {
    debug("colstore: no slot left for %s\n", name);
    return -1;
  }
  def->isLoaded = false;
  def->failed = false;
  def->unused = 0;
  def->bounds.left = 1000000.0f;
  def->bounds.top = 1000000.0f;
  def->bounds.right = -1000000.0f;
  def->bounds.bottom = -1000000.0f;
  def->minIndex = INT16_MAX;
  def->maxIndex = INT16_MIN;
  // the slot name is 20 bytes; a longer loose file name would run into the
  // fields behind it
  strncpy(def->name, name, sizeof(def->name) - 1);
  def->name[sizeof(def->name) - 1] = '\0';

  const int slot = ms_pColPool->GetJustIndex(def);
  // the streaming entry for the new id is committed and cleared here; before
  // this the id could be requested but its entry did not exist
  CStreaming::InitColInfo(slot);
  return slot;
}

void CColStore::RemoveColSlot(int slot) {
  if (GetSlot(slot)) {
    if (GetSlot(slot)->isLoaded)
      RemoveCol(slot);
    ms_pColPool->Delete(GetSlot(slot));
  }
}

int CColStore::FindColSlot(const char *name) {
  ColDef *def;
  int size = ms_pColPool->GetSize();
  // compare the name the slot could store, or a long loose file name never
  // matches again and every reload adds another slot
  char key[sizeof(def->name)];
  strncpy(key, name, sizeof(key) - 1);
  key[sizeof(key) - 1] = '\0';
  for (int i = 0; i < size; i++) {
    def = GetSlot(i);
    if (def && !CGeneral::faststricmp(def->name, key))
      return i;
  }
  return -1;
}

const char *CColStore::GetColName(int32 slot) { return GetSlot(slot)->name; }

CRect &CColStore::GetBoundingBox(int32 slot) { return GetSlot(slot)->bounds; }

void CColStore::IncludeModelIndex(int32 slot, int32 modelIndex) {
  ColDef *def = GetSlot(slot);
  if (modelIndex < def->minIndex)
    def->minIndex = modelIndex;
  if (modelIndex > def->maxIndex)
    def->maxIndex = modelIndex;
}

bool CColStore::LoadCol(int32 slot, uint8 *buffer, int32 bufsize) {
  bool success;
  ColDef *def = GetSlot(slot);
  if (def->minIndex > def->maxIndex)
    success = CFileLoader::LoadCollisionFileFirstTime(buffer, bufsize, slot);
  else
    success = CFileLoader::LoadCollisionFile(buffer, bufsize, slot);
  if (success) {
    def->isLoaded = true;
    def->failed = false;
  } else {
    // no retry: the same bytes will not parse next time either, and a slot
    // that keeps being requested blocks the game on its loading message
    def->failed = true;
    debug("Failed to load Collision\n");
  }
  return success;
}

void CColStore::RemoveCol(int32 slot) {
  int id;
  GetSlot(slot)->isLoaded = false;
  for (id = 0; id < MODELINFOSIZE; id++) {
    CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
    if (mi) {
      CColModel *col = mi->GetColModel();
      if (col && col->level == slot)
        col->RemoveCollisionVolumes();
    }
  }
}

void CColStore::LoadAllCollision(void) {
  int i;
  for (i = 1; i < GetNumSlots(); i++)
    if (GetSlot(i) && !GetSlot(i)->failed)
      CStreaming::RequestCol(i, 0);

  CStreaming::LoadAllRequestedModels(false);
}

void CColStore::RemoveAllCollision(void) {
  int i;
  for (i = 1; i < GetNumSlots(); i++)
    if (GetSlot(i))
      if (CStreaming::CanRemoveCol(i))
        CStreaming::RemoveCol(i);
}

static CVector2D ms_aExtraCollisionPos[8];
static int32 ms_nExtraCollisionPos;

void CColStore::ReloadAll(void) {
  int i;

  // drop what is loaded so the streaming entry is gone, then ask for every
  // slot again: a file that changed on disk is read again, and one that failed
  // before gets another chance
  for (i = 1; i < GetNumSlots(); i++) {
    if (GetSlot(i) == nil)
      continue;
    GetSlot(i)->failed = false;
    if (GetSlot(i)->isLoaded)
      CStreaming::RemoveCol(i);
  }
  LoadAllCollision();
}

void CColStore::AddCollisionNeededAtPosn(const CVector2D &pos) {
  if (ms_nExtraCollisionPos < ARRAY_SIZE(ms_aExtraCollisionPos))
    ms_aExtraCollisionPos[ms_nExtraCollisionPos++] = pos;
}

void CColStore::ClearCollisionNeededAtPosn(void) { ms_nExtraCollisionPos = 0; }

// A copy of the map sits at a translation of the original, so the box a COL
// file was given describes where that file's models were placed in the original
// map. Look the file up at the position the player would have there; the
// positions are search positions, not collision ones.
static bool ColSlotNeededAtExtraPositions(CRect &box, float margin) {
  int32 i;

  for (i = 0; i < ms_nExtraCollisionPos; i++)
    if (box.IsPointInside(ms_aExtraCollisionPos[i], margin))
      return true;

  return false;
}

void CColStore::LoadCollision(const CVector2D &pos) {
  int i;

  if (CStreaming::ms_disableStreaming)
    return;

  for (i = 1; i < GetNumSlots(); i++) {
    if (GetSlot(i) == nil || GetSlot(i)->failed)
      continue;

    bool wantThisOne = false;

    if (GetBoundingBox(i).IsPointInside(pos) ||
        ColSlotNeededAtExtraPositions(GetBoundingBox(i), -119.0f) ||
        strcmp(GetColName(i), "yacht") == 0) {
      wantThisOne = true;
    } else {
      for (int j = 0; j < MAX_CLEANUP; j++) {
        CPhysical *pEntity = nil;
        cleanup_entity_struct *pCleanup =
            &CTheScripts::MissionCleanUp.m_sEntities[j];
        if (pCleanup->type == CLEANUP_CAR) {
          pEntity = CPools::GetVehiclePool()->GetAt(pCleanup->id);
          if (!pEntity || pEntity->GetStatus() == STATUS_WRECKED)
            continue;
        } else if (pCleanup->type == CLEANUP_CHAR) {
          pEntity = CPools::GetPedPool()->GetAt(pCleanup->id);
          if (!pEntity || ((CPed *)pEntity)->DyingOrDead())
            continue;
        }
        if (pEntity && !pEntity->bDontLoadCollision && !pEntity->bIsFrozen) {
          if (GetBoundingBox(i).IsPointInside(pEntity->GetPosition(), -80.0f))
            wantThisOne = true;
        }
      }
    }

    if (wantThisOne)
      CStreaming::RequestCol(i, STREAMFLAGS_PRIORITY);
    else
      CStreaming::RemoveCol(i);
  }
}

void CColStore::RequestCollision(const CVector2D &pos) {
  int i;

  for (i = 1; i < GetNumSlots(); i++)
    if (GetSlot(i) && !GetSlot(i)->failed &&
        GetBoundingBox(i).IsPointInside(pos, -115.0f))
      CStreaming::RequestCol(i, STREAMFLAGS_PRIORITY);
}

void CColStore::EnsureCollisionIsInMemory(const CVector2D &pos) {
  int i;

  if (CStreaming::ms_disableStreaming)
    return;

  for (i = 1; i < GetNumSlots(); i++)
    if (GetSlot(i) && !GetSlot(i)->failed &&
        (GetBoundingBox(i).IsPointInside(pos, -110.0f) ||
         ColSlotNeededAtExtraPositions(GetBoundingBox(i), -110.0f)) &&
        !CStreaming::HasColLoaded(i)) {
      CStreaming::RequestCol(i, 0);
      if (TheCamera.GetScreenFadeStatus() == FADE_0)
        FrontEndMenuManager.MessageScreen("LOADCOL", false);
      CTimer::Suspend();
      CStreaming::LoadAllRequestedModels(false);
      CTimer::Resume();
    }
}

bool CColStore::HasCollisionLoaded(const CVector2D &pos) {
  int i;

  for (i = 1; i < GetNumSlots(); i++)
    if (GetSlot(i) && !GetSlot(i)->failed &&
        GetBoundingBox(i).IsPointInside(pos, -115.0f) && !GetSlot(i)->isLoaded)
      return false;
  return true;
}
