#include "common.h"

#include "FileMgr.h"
#include "General.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Streaming.h"
#include "TempColModels.h"
#include "templates.h"

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

int gModelInfoSize = MODELINFOSIZE_DEFAULT;

CBaseModelInfo **CModelInfo::ms_modelInfoPtrs;

CStore<CSimpleModelInfo, SIMPLEMODELSIZE> CModelInfo::ms_simpleModelStore;
CStore<CTimeModelInfo, TIMEMODELSIZE> CModelInfo::ms_timeModelStore;
CStore<CWeaponModelInfo, WEAPONMODELSIZE> CModelInfo::ms_weaponModelStore;
CStore<CClumpModelInfo, CLUMPMODELSIZE> CModelInfo::ms_clumpModelStore;
CStore<CPedModelInfo, PEDMODELSIZE> CModelInfo::ms_pedModelStore;
CStore<CVehicleModelInfo, VEHICLEMODELSIZE> CModelInfo::ms_vehicleModelStore;
CStore<C2dEffect, TWODFXSIZE> CModelInfo::ms_2dEffectStore;

void CModelInfo::Initialise(void) {
  int i;
  CSimpleModelInfo *m;

  debug("sizeof SimpleModelStore %d\n", sizeof(ms_simpleModelStore));
  debug("sizeof TimeModelStore %d\n", sizeof(ms_timeModelStore));
  debug("sizeof WeaponModelStore %d\n", sizeof(ms_weaponModelStore));
  debug("sizeof ClumpModelStore %d\n", sizeof(ms_clumpModelStore));
  debug("sizeof VehicleModelStore %d\n", sizeof(ms_vehicleModelStore));
  debug("sizeof PedModelStore %d\n", sizeof(ms_pedModelStore));
  debug("sizeof 2deffectsModelStore %d\n", sizeof(ms_2dEffectStore));

  if (ms_modelInfoPtrs == nil) {
    CFileMgr::SetDir("");
    uint32 size = MODELINFOSIZE_DEFAULT;
    if (ReadSettingFromFile("revc.toml", "Limits", "MaxModels", &size)) {
      if (size < MODELINFOSIZE_DEFAULT)
        size = MODELINFOSIZE_DEFAULT;
      if (size > 200000)
        size = 200000;
    }
    gModelInfoSize = size;
    ms_modelInfoPtrs = (CBaseModelInfo **)PoolReserve(sizeof(CBaseModelInfo *) *
                                                      gModelInfoSize);
    PoolCommit(ms_modelInfoPtrs, 0, sizeof(CBaseModelInfo *) * gModelInfoSize);
    debug("modelinfo: room for %d ids\n", gModelInfoSize);
  }

  uint32 cap;
#define CONFIGURE_STORE(store, key, fallback)                                  \
  cap = fallback;                                                              \
  ReadSettingFromFile("revc.toml", "Limits", key, &cap);                       \
  store.Configure((int32)cap)
  CONFIGURE_STORE(ms_simpleModelStore, "MaxSimpleModels", SIMPLEMODELSIZE);
  CONFIGURE_STORE(ms_timeModelStore, "MaxTimeModels", TIMEMODELSIZE);
  CONFIGURE_STORE(ms_weaponModelStore, "MaxWeaponModels", WEAPONMODELSIZE);
  CONFIGURE_STORE(ms_clumpModelStore, "MaxClumpModels", CLUMPMODELSIZE);
  CONFIGURE_STORE(ms_pedModelStore, "MaxPedModels", PEDMODELSIZE);
  CONFIGURE_STORE(ms_vehicleModelStore, "MaxVehicleModels", VEHICLEMODELSIZE);
  CONFIGURE_STORE(ms_2dEffectStore, "Max2dEffects", TWODFXSIZE);
#undef CONFIGURE_STORE

  for (i = 0; i < MODELINFOSIZE; i++)
    ms_modelInfoPtrs[i] = nil;
  ms_2dEffectStore.Clear();
  ms_simpleModelStore.Clear();
  ms_timeModelStore.Clear();
  ms_weaponModelStore.Clear();
  ms_clumpModelStore.Clear();
  ms_pedModelStore.Clear();
  ms_vehicleModelStore.Clear();

  m = AddSimpleModel(MI_CAR_DOOR);
  m->SetColModel(&CTempColModels::ms_colModelDoor1);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;

  m = AddSimpleModel(MI_CAR_BUMPER);
  m->SetColModel(&CTempColModels::ms_colModelBumper1);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;

  m = AddSimpleModel(MI_CAR_PANEL);
  m->SetColModel(&CTempColModels::ms_colModelPanel1);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;

  m = AddSimpleModel(MI_CAR_BONNET);
  m->SetColModel(&CTempColModels::ms_colModelBonnet1);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;

  m = AddSimpleModel(MI_CAR_BOOT);
  m->SetColModel(&CTempColModels::ms_colModelBoot1);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;

  m = AddSimpleModel(MI_CAR_WHEEL);
  m->SetColModel(&CTempColModels::ms_colModelWheel1);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;

  m = AddSimpleModel(MI_BODYPARTA);
  m->SetColModel(&CTempColModels::ms_colModelBodyPart1);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;

  m = AddSimpleModel(MI_BODYPARTB);
  m->SetColModel(&CTempColModels::ms_colModelBodyPart2);
  m->SetTexDictionary("generic");
  m->SetNumAtomics(1);
  m->m_lodDistances[0] = 80.0f;
}

void CModelInfo::ShutDown(void) {
  int i;
  for (i = 0; i < ms_simpleModelStore.allocPtr; i++)
    ms_simpleModelStore.store[i].Shutdown();
  for (i = 0; i < ms_timeModelStore.allocPtr; i++)
    ms_timeModelStore.store[i].Shutdown();
  for (i = 0; i < ms_weaponModelStore.allocPtr; i++)
    ms_weaponModelStore.store[i].Shutdown();
  for (i = 0; i < ms_clumpModelStore.allocPtr; i++)
    ms_clumpModelStore.store[i].Shutdown();
  for (i = 0; i < ms_vehicleModelStore.allocPtr; i++)
    ms_vehicleModelStore.store[i].Shutdown();
  for (i = 0; i < ms_pedModelStore.allocPtr; i++)
    ms_pedModelStore.store[i].Shutdown();
  for (i = 0; i < ms_2dEffectStore.allocPtr; i++)
    ms_2dEffectStore.store[i].Shutdown();

  ms_2dEffectStore.Clear();
  ms_simpleModelStore.Clear();
  ms_timeModelStore.Clear();
  ms_weaponModelStore.Clear();
  ms_pedModelStore.Clear();
  ms_clumpModelStore.Clear();
  ms_vehicleModelStore.Clear();
}

// A reloaded IDE defines the same ids again. Taking a new store slot for each
// of them would run the store dry after a few reloads, and Alloc() at the end
// hands out the last slot, which overwrites whichever id lives there. The model
// info already at the id is used again instead, untouched: the definition below
// renames it and sets its flags, while the geometry and the collision stay with
// the streamer. Tearing those out here pulled entries out of the request lists
// while the streamer was walking them, and that is what a reload crashed on.
bool CModelInfo::ReuseModelInfo(int id, ModelInfoType type) {
  CBaseModelInfo *old = CModelInfo::ms_modelInfoPtrs[id];
  if (old == nil || old->GetModelType() != type)
    return false;
  return true;
}

CSimpleModelInfo *CModelInfo::AddSimpleModel(int id) {
  CSimpleModelInfo *modelinfo;
  if (ReuseModelInfo(id, MITYPE_SIMPLE))
    return (CSimpleModelInfo *)CModelInfo::ms_modelInfoPtrs[id];
  modelinfo = CModelInfo::ms_simpleModelStore.Alloc();
  CModelInfo::ms_modelInfoPtrs[id] = modelinfo;
  modelinfo->Init();
  return modelinfo;
}

CTimeModelInfo *CModelInfo::AddTimeModel(int id) {
  CTimeModelInfo *modelinfo;
  if (ReuseModelInfo(id, MITYPE_TIME))
    return (CTimeModelInfo *)CModelInfo::ms_modelInfoPtrs[id];
  modelinfo = CModelInfo::ms_timeModelStore.Alloc();
  CModelInfo::ms_modelInfoPtrs[id] = modelinfo;
  modelinfo->Init();
  return modelinfo;
}

CWeaponModelInfo *CModelInfo::AddWeaponModel(int id) {
  CWeaponModelInfo *modelinfo;
  if (ReuseModelInfo(id, MITYPE_WEAPON)) {
    modelinfo = (CWeaponModelInfo *)CModelInfo::ms_modelInfoPtrs[id];
    modelinfo->ClearAnimFile();
    return modelinfo;
  }
  modelinfo = CModelInfo::ms_weaponModelStore.Alloc();
  CModelInfo::ms_modelInfoPtrs[id] = modelinfo;
  modelinfo->Init();
  return modelinfo;
}

CClumpModelInfo *CModelInfo::AddClumpModel(int id) {
  CClumpModelInfo *modelinfo;
  if (ReuseModelInfo(id, MITYPE_CLUMP)) {
    modelinfo = (CClumpModelInfo *)CModelInfo::ms_modelInfoPtrs[id];
    modelinfo->ClearAnimFile();
    return modelinfo;
  }
  modelinfo = CModelInfo::ms_clumpModelStore.Alloc();
  CModelInfo::ms_modelInfoPtrs[id] = modelinfo;
  modelinfo->m_clump = nil;
  return modelinfo;
}

CPedModelInfo *CModelInfo::AddPedModel(int id) {
  CPedModelInfo *modelinfo;
  if (ReuseModelInfo(id, MITYPE_PED)) {
    modelinfo = (CPedModelInfo *)CModelInfo::ms_modelInfoPtrs[id];
    modelinfo->ClearAnimFile();
    return modelinfo;
  }
  modelinfo = CModelInfo::ms_pedModelStore.Alloc();
  CModelInfo::ms_modelInfoPtrs[id] = modelinfo;
  modelinfo->m_clump = nil;
  return modelinfo;
}

CVehicleModelInfo *CModelInfo::AddVehicleModel(int id) {
  CVehicleModelInfo *modelinfo;
  if (ReuseModelInfo(id, MITYPE_VEHICLE)) {
    modelinfo = (CVehicleModelInfo *)CModelInfo::ms_modelInfoPtrs[id];
    modelinfo->ClearAnimFile();
    return modelinfo;
  }
  modelinfo = CModelInfo::ms_vehicleModelStore.Alloc();
  CModelInfo::ms_modelInfoPtrs[id] = modelinfo;
  modelinfo->m_clump = nil;
  modelinfo->m_vehicleType = -1;
  modelinfo->m_wheelId = -1;
  modelinfo->m_materials1[0] = nil;
  modelinfo->m_materials2[0] = nil;
  modelinfo->m_bikeSteerAngle = 999.99f;
  return modelinfo;
}

void CModelInfo::MoveModelInfo(int from, int to) {
  if (ms_modelInfoPtrs == nil || from < 0 || to < 0 || from >= gModelInfoSize ||
      to >= gModelInfoSize)
    return;
  ms_modelInfoPtrs[to] = ms_modelInfoPtrs[from];
  ms_modelInfoPtrs[from] = nil;
}

CBaseModelInfo *CModelInfo::GetModelInfo(const char *name, int *id) {
  // before the first level load there is no table to look in yet
  if (ms_modelInfoPtrs == nil)
    return nil;
  CBaseModelInfo *modelinfo;
  for (int i = 0; i < MODELINFOSIZE; i++) {
    modelinfo = CModelInfo::ms_modelInfoPtrs[i];
    if (modelinfo && !CGeneral::faststricmp(modelinfo->GetModelName(), name)) {
      if (id)
        *id = i;
      return modelinfo;
    }
  }
  return nil;
}

CBaseModelInfo *CModelInfo::GetModelInfo(const char *name, int minIndex,
                                         int maxIndex) {
  if (ms_modelInfoPtrs == nil || minIndex > maxIndex)
    return 0;

  CBaseModelInfo *modelinfo;
  for (int i = minIndex; i <= maxIndex; i++) {
    modelinfo = CModelInfo::ms_modelInfoPtrs[i];
    if (modelinfo && !CGeneral::faststricmp(modelinfo->GetModelName(), name))
      return modelinfo;
  }
  return nil;
}

bool CModelInfo::IsBoatModel(int32 id) {
  CBaseModelInfo *mi = GetModelInfo(id);
  if (mi == nil || mi->GetModelType() != MITYPE_VEHICLE)
    return false;
  return mi->GetModelType() == MITYPE_VEHICLE &&
         ((CVehicleModelInfo *)mi)->m_vehicleType == VEHICLE_TYPE_BOAT;
}

bool CModelInfo::IsBikeModel(int32 id) {
  CBaseModelInfo *mi = GetModelInfo(id);
  if (mi == nil || mi->GetModelType() != MITYPE_VEHICLE)
    return false;
  return mi->GetModelType() == MITYPE_VEHICLE &&
         ((CVehicleModelInfo *)mi)->m_vehicleType == VEHICLE_TYPE_BIKE;
}

bool CModelInfo::IsCarModel(int32 id) {
  CBaseModelInfo *mi = GetModelInfo(id);
  if (mi == nil || mi->GetModelType() != MITYPE_VEHICLE)
    return false;
  return mi->GetModelType() == MITYPE_VEHICLE &&
         ((CVehicleModelInfo *)mi)->m_vehicleType == VEHICLE_TYPE_CAR;
}

bool CModelInfo::IsHeliModel(int32 id) {
  CBaseModelInfo *mi = GetModelInfo(id);
  if (mi == nil || mi->GetModelType() != MITYPE_VEHICLE)
    return false;
  return mi->GetModelType() == MITYPE_VEHICLE &&
         ((CVehicleModelInfo *)mi)->m_vehicleType == VEHICLE_TYPE_HELI;
}

bool CModelInfo::IsPlaneModel(int32 id) {
  CBaseModelInfo *mi = GetModelInfo(id);
  if (mi == nil || mi->GetModelType() != MITYPE_VEHICLE)
    return false;
  return mi->GetModelType() == MITYPE_VEHICLE &&
         ((CVehicleModelInfo *)mi)->m_vehicleType == VEHICLE_TYPE_PLANE;
}

void CModelInfo::ReInit2dEffects() {
  ms_2dEffectStore.Clear();

  for (int i = 0; i < MODELINFOSIZE; i++) {
    if (ms_modelInfoPtrs[i])
      ms_modelInfoPtrs[i]->Init2dEffects();
  }
}
