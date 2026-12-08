#ifndef __GTA_MODELINFO_H__
#define __GTA_MODELINFO_H__

#include "2dEffect.h"
#include "ClumpModelInfo.h"
#include "MloModelInfo.h"
#include "PedModelInfo.h"
#include "SimpleModelInfo.h"
#include "TimeModelInfo.h"
#include "VehicleModelInfo.h"
#include "WeaponModelInfo.h"
#include "templates.h"

class CModelInfo {
  // Allocated at startup from [Limits] MaxModels, so the id space is not a
  // build time decision.
  static CBaseModelInfo **ms_modelInfoPtrs;
  static CStore<CSimpleModelInfo, SIMPLEMODELSIZE> ms_simpleModelStore;
  static CStore<CTimeModelInfo, TIMEMODELSIZE> ms_timeModelStore;
  static CStore<CWeaponModelInfo, WEAPONMODELSIZE> ms_weaponModelStore;
  static CStore<CClumpModelInfo, CLUMPMODELSIZE> ms_clumpModelStore;
  static CStore<CPedModelInfo, PEDMODELSIZE> ms_pedModelStore;
  static CStore<CVehicleModelInfo, VEHICLEMODELSIZE> ms_vehicleModelStore;
  static CStore<C2dEffect, TWODFXSIZE> ms_2dEffectStore;

public:
  static void Initialise(void);
  static void ShutDown(void);
  // The ceilings the stores were configured with, for the settings file.
  static int32 GetSimpleModelCapacity(void) {
    return ms_simpleModelStore.GetCapacity();
  }
  static int32 GetTimeModelCapacity(void) {
    return ms_timeModelStore.GetCapacity();
  }
  static int32 GetWeaponModelCapacity(void) {
    return ms_weaponModelStore.GetCapacity();
  }
  static int32 GetClumpModelCapacity(void) {
    return ms_clumpModelStore.GetCapacity();
  }
  static int32 GetPedModelCapacity(void) {
    return ms_pedModelStore.GetCapacity();
  }
  static int32 GetVehicleModelCapacity(void) {
    return ms_vehicleModelStore.GetCapacity();
  }
  static int32 Get2dEffectCapacity(void) {
    return ms_2dEffectStore.GetCapacity();
  }

  static CSimpleModelInfo *AddSimpleModel(int id);
  static CTimeModelInfo *AddTimeModel(int id);
  static CWeaponModelInfo *AddWeaponModel(int id);
  static CClumpModelInfo *AddClumpModel(int id);
  static CPedModelInfo *AddPedModel(int id);
  static CVehicleModelInfo *AddVehicleModel(int id);

  static CStore<C2dEffect, TWODFXSIZE> &Get2dEffectStore(void) {
    return ms_2dEffectStore;
  }

  static CBaseModelInfo *GetModelInfo(const char *name, int *id);
  static CBaseModelInfo *GetModelInfo(int id) {
    // the array exists from Initialise on; the mod menu is reachable before
    // the first level load, and asking for a model then has to say nil
    if (ms_modelInfoPtrs == nil || id < 0 || id >= MODELINFOSIZE)
      return nil;
    return ms_modelInfoPtrs[id];
  }
  static CBaseModelInfo *GetModelInfo(const char *name, int minIndex,
                                      int maxIndex);
  // Clears the model info that already lives at this id when it is the same
  // kind of model, so a reloaded IDE can define the id again without taking a
  // new store slot. False when the id is empty or holds another kind.
  static bool ReuseModelInfo(int id, ModelInfoType type);
  // Hands the model info at `from` to `to` and empties `from`. The registry
  // uses it when a mod has taken a slot a base game definition needs.
  static void MoveModelInfo(int from, int to);
  static CColModel *GetColModel(int id) {
    if (ms_modelInfoPtrs == nil)
      return nil;
    CBaseModelInfo *mi = ms_modelInfoPtrs[id];
    // a map can name a model whose info is gone, or one whose collision
    // never loaded; the callers below check for nil
    return mi ? mi->GetColModel() : nil;
  }

  static bool IsBoatModel(int32 id);
  static bool IsBikeModel(int32 id);
  static bool IsCarModel(int32 id);
  static bool IsHeliModel(int32 id);
  static bool IsPlaneModel(int32 id);
  static void ReInit2dEffects();
};

#endif // __GTA_MODELINFO_H__
