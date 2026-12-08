#include "common.h"

#include "Pools.h"

#ifdef MISSION_REPLAY
#include "GenericGameStorage.h"
#endif
#include "MemoryHeap.h"
#include "ProjectileInfo.h"
#include "World.h"

CCPtrNodePool *CPools::ms_pPtrNodePool;
CEntryInfoNodePool *CPools::ms_pEntryInfoNodePool;
CPedPool *CPools::ms_pPedPool;
CVehiclePool *CPools::ms_pVehiclePool;
CBuildingPool *CPools::ms_pBuildingPool;
CTreadablePool *CPools::ms_pTreadablePool;
CObjectPool *CPools::ms_pObjectPool;
CDummyPool *CPools::ms_pDummyPool;
CAudioScriptObjectPool *CPools::ms_pAudioScriptObjectPool;
CColModelPool *CPools::ms_pColModelPool;

#if defined GTA_PS2 && !defined MASTER // or USE_CUSTOM_ALLOCATOR
// not in VC. perhaps ifdef'ed away
#define CHECKMEM(msg) CMemCheck::AllocateMemCheckBlock(msg)
#else
#define CHECKMEM(msg)
#endif

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

// Every pool starts at the Vice City count and gets room for a mod (a multiple
// of that count) before it says once that it is past its soft cap. Past that it
// keeps growing while the shared budget has anything left, which is the only
// ceiling worth having: a reserve is address space, and the tables below are
// the shape of the game's own room, not a knob.
static constexpr int32 SoftCap(int32 base, int32 room) { return base * room; }

void CPools::Initialise(void) {
  PUSH_MEMID(MEMID_POOLS);
  CHECKMEM("before pools");

  // One committed-memory budget for every pool and store that grows: when it
  // is used up, growth fails and the caller reports it, instead of each class
  // hitting its own cap at a different time.
  uint32 mb = 4096;
  ReadSettingFromFile("revc.toml", "Budgets", "TotalMB", &mb);
  if (mb < 256)
    mb = 256;
  if (mb > 32768)
    mb = 32768;
  PoolBudgetSetTotal((size_t)mb * 1024 * 1024);
  debug("memory budget: %u MB\n", mb);
  // The [Budgets] total is the whole setting: it is what the pools, the
  // stores and RenderWare commit from, so a bigger map needs a bigger budget
  // and no per-class number. Each pool reserves whatever the budget could
  // commit for it (see PoolAutoCapacity) and starts at the Vice City count.
  int32 s;
  s = SoftCap(NUMPTRNODES, 16);
  ms_pPtrNodePool = new CCPtrNodePool(NUMPTRNODES, "PtrNode", 0, 0, s);
  CHECKMEM("after CPtrNodePool");
  s = SoftCap(NUMENTRYINFOS, 16);
  ms_pEntryInfoNodePool =
      new CEntryInfoNodePool(NUMENTRYINFOS, "EntryInfoNode", 0, 0, s);
  CHECKMEM("after CEntryInfoNodePool");
  s = SoftCap(NUMPEDS, 8);
  ms_pPedPool = new CPedPool(NUMPEDS, "Peds", 0, 0, s);
  CHECKMEM("after CPedPool");
  s = SoftCap(NUMVEHICLES, 8);
  ms_pVehiclePool = new CVehiclePool(NUMVEHICLES, "Vehicles", 0, 0, s);
  CHECKMEM("after CVehiclePool");
  s = SoftCap(NUMBUILDINGS, 16);
  ms_pBuildingPool = new CBuildingPool(NUMBUILDINGS, "Buildings", 0, 0, s);
  CHECKMEM("after CBuildingPool");
  s = 128;
  ms_pTreadablePool = new CTreadablePool(NUMTREADABLES, "Treadables", 0, 0, s);
  CHECKMEM("after CTreadablePool");
  s = SoftCap(NUMOBJECTS, 16);
  ms_pObjectPool = new CObjectPool(NUMOBJECTS, "Objects", 0, 0, s);
  CHECKMEM("after CObjectPool");
  s = SoftCap(NUMDUMMIES, 16);
  ms_pDummyPool = new CDummyPool(NUMDUMMIES, "Dummys", 0, 0, s);
  CHECKMEM("after CDummyPool");
  s = SoftCap(NUMAUDIOSCRIPTOBJECTS, 8);
  ms_pAudioScriptObjectPool = new CAudioScriptObjectPool(
      NUMAUDIOSCRIPTOBJECTS, "AudioScriptObj", 0, 0, s);
  CHECKMEM("after cAudioScriptObjectPool");
  s = SoftCap(NUMCOLMODELS, 8);
  ms_pColModelPool = new CColModelPool(NUMCOLMODELS, "ColModel", 0, 0, s);
  CHECKMEM("after pools");
  debug("pools: room for %d peds, %d vehicles, %d buildings\n",
        ms_pPedPool->GetCapacity(), ms_pVehiclePool->GetCapacity(),
        ms_pBuildingPool->GetCapacity());
  POP_MEMID();
}

void CPools::TrimPools(void) {
  size_t before = PoolBudgetUsed();

  // Only pools whose entries are created in load order can give whole free
  // pages back; peds and vehicles are reused and would grow again at once.
  ms_pBuildingPool->Trim();
  ms_pDummyPool->Trim();
  ms_pObjectPool->Trim();

  size_t after = PoolBudgetUsed();
  if (before > after)
    debug("pools: %d KB given back after the mod reload\n",
          (uint32)((before - after) / 1024));
}

void CPools::ShutDown(void) {
  debug("PtrNodes left %d\n", ms_pPtrNodePool->GetNoOfUsedSpaces());
  debug("EntryInfoNodes left %d\n", ms_pEntryInfoNodePool->GetNoOfUsedSpaces());
  debug("Peds left %d\n", ms_pPedPool->GetNoOfUsedSpaces());
  debug("Vehicles left %d\n", ms_pVehiclePool->GetNoOfUsedSpaces());
  debug("Buildings left %d\n", ms_pBuildingPool->GetNoOfUsedSpaces());
  debug("Treadables left %d\n", ms_pTreadablePool->GetNoOfUsedSpaces());
  debug("Objects left %d\n", ms_pObjectPool->GetNoOfUsedSpaces());
  debug("Dummys left %d\n", ms_pDummyPool->GetNoOfUsedSpaces());
  debug("AudioScriptObjects left %d\n",
        ms_pAudioScriptObjectPool->GetNoOfUsedSpaces());
  debug("ColModels left %d\n", ms_pColModelPool->GetNoOfUsedSpaces());
  printf("Shutdown pool started\n");

  delete ms_pPtrNodePool;
  delete ms_pEntryInfoNodePool;
  delete ms_pPedPool;
  delete ms_pVehiclePool;
  delete ms_pBuildingPool;
  delete ms_pTreadablePool;
  delete ms_pObjectPool;
  delete ms_pDummyPool;
  delete ms_pAudioScriptObjectPool;
  delete ms_pColModelPool;

  printf("Shutdown pool done\n");
}

int32 CPools::GetPedRef(CPed *ped) { return ms_pPedPool->GetIndex(ped); }
CPed *CPools::GetPed(int32 handle) { return ms_pPedPool->GetAt(handle); }
int32 CPools::GetVehicleRef(CVehicle *vehicle) {
  return ms_pVehiclePool->GetIndex(vehicle);
}
CVehicle *CPools::GetVehicle(int32 handle) {
  return ms_pVehiclePool->GetAt(handle);
}
int32 CPools::GetObjectRef(CObject *object) {
  return ms_pObjectPool->GetIndex(object);
}
CObject *CPools::GetObject(int32 handle) {
  return ms_pObjectPool->GetAt(handle);
}

void CPools::CheckPoolsEmpty() {
  assert(ms_pPedPool->GetNoOfUsedSpaces() == 0);
  assert(ms_pVehiclePool->GetNoOfUsedSpaces() == 0);
  printf("pools have been cleared\n");
}

// Thankfully unused, it would break the game!
void CPools::MakeSureSlotInObjectPoolIsEmpty(int32 slot) {
  if (ms_pObjectPool->GetIsFree(slot))
    return;

  CObject *object = ms_pObjectPool->GetSlot(slot);
  if (object->ObjectCreatedBy == TEMP_OBJECT) {
    CWorld::Remove(object);
    delete object;
  } else if (!CProjectileInfo::RemoveIfThisIsAProjectile(object)) {
    // relocate to another slot??
    CObject *newObject = new CObject(object->GetModelIndex(), false);
    CWorld::Remove(object);
#if 0 // todo better
		*newObject = *object;
#else
    memcpy(newObject, object, ms_pObjectPool->GetMaxEntrySize());
#endif
    CWorld::Add(newObject);
    object->m_rwObject = nil;
    delete object;
    newObject->m_pFirstReference = nil;
  }
}
