#include "common.h"

#include "AudioManager.h"
#include "AudioScriptObject.h"
#include "CarGen.h"
#include "Cranes.h"
#include "DMAudio.h"
#include "Garages.h"
#include "LuaCmdExports.h"
#include "ModelInfo.h"
#include "OnscreenTimer.h"
#include "Ped.h"
#include "PedType.h"
#include "Pickups.h"
#include "PlayerInfo.h"
#include "Pools.h"
#include "Restart.h"
#include "Stats.h"
#include "Streaming.h"
#include "Timer.h"
#include "User.h"
#include "Vehicle.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// The engine state a save keeps, as Lua: one getter and one setter per system,
// on the module that owns the system.
//
//   world.garages()          / world.setGarages(t)
//   pickups.state()          / pickups.setState(t)
//   zones.state()            / zones.setState(t)
//   cranes.state()           / cranes.setState(t)
//   vehicles.generators()    / vehicles.setGenerators(t)
//   stats.state()            / stats.setState(t)
//   player.pedTypes(0)       / player.setPedTypes(0, t)
//   script.restartPoints()   / script.setRestartPoints(t)
//   audio.sounds()           / audio.setSounds(t)
//   game.onscreenTimers()    / game.setOnscreenTimers(t)
//
// scripts/core/save.lua turns each pair into a save section, so the shape here
// is the shape of the file. Everything is a value, never a pointer or a struct:
// a record says what one garage, pickup, generator or crane is doing, and a
// load puts the same values back into whatever the story made this time. A
// section a save does not have is never asked for, so an older save keeps the
// state the new game started with.
//
// Nothing here changes the world when there is no save: the getters only read,
// and the setters are only reachable through save.lua's sections. The one pair
// that is not a save section is the on-screen timer's value
// (game.setOnscreenTimerValue / game.onscreenTimerValue): scripts/core/timers.lua
// keeps a script's variable and the clock that shows it in step with it.

// ---------------------------------------------------------------- table reads

// The engine writes timers as the game's own millisecond clock. A save cannot:
// the clock restarts with the world, so an absolute time would be minutes away
// after a load. What is written is how much of the timer was left, and a load
// puts it back on the clock of the game that is running now.
static uint32 TimerRemaining(uint32 timer) {
  uint32 now = CTimer::GetTimeInMilliseconds();
  return timer > now ? timer - now : 0;
}

static int32 IntField(lua_State *L, int table, const char *name,
                      int32 fallback) {
  lua_getfield(L, table, name);
  int32 value = lua_isnumber(L, -1) ? (int32)lua_tointeger(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

static float NumField(lua_State *L, int table, const char *name,
                      float fallback) {
  lua_getfield(L, table, name);
  float value = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

static bool BoolField(lua_State *L, int table, const char *name,
                      bool fallback) {
  lua_getfield(L, table, name);
  bool value = lua_isnil(L, -1) ? fallback : lua_toboolean(L, -1) != 0;
  lua_pop(L, 1);
  return value;
}

// A string field, into a fixed buffer: a label is a text key, and the buffer
// the HUD looks it up from is shorter than most keys. A field that is not a
// string leaves an empty buffer.
static void TextField(lua_State *L, int table, const char *name, char *out,
                      int size) {
  out[0] = '\0';
  lua_getfield(L, table, name);
  if (lua_isstring(L, -1))
    snprintf(out, size, "%s", lua_tostring(L, -1));
  lua_pop(L, 1);
}

// A field that is a table of numbers, into a fixed buffer. A field the save
// does not have leaves the buffer alone, so a shorter record keeps what the
// story set rather than zeroing it.
template <typename T>
static void IntArrayField(lua_State *L, int table, const char *name, T *out,
                          int count) {
  lua_getfield(L, table, name);
  if (lua_istable(L, -1)) {
    int index = lua_absindex(L, -1);
    for (int i = 0; i < count; i++) {
      lua_rawgeti(L, index, i + 1);
      if (lua_isnumber(L, -1))
        out[i] = (T)lua_tointeger(L, -1);
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
}

template <typename T>
static void NumArrayField(lua_State *L, int table, const char *name, T *out,
                          int count) {
  lua_getfield(L, table, name);
  if (lua_istable(L, -1)) {
    int index = lua_absindex(L, -1);
    for (int i = 0; i < count; i++) {
      lua_rawgeti(L, index, i + 1);
      if (lua_isnumber(L, -1))
        out[i] = (T)lua_tonumber(L, -1);
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
}

// ----------------------------------------------------------------- table puts

static void PutInt(lua_State *L, const char *name, int64 value) {
  lua_pushinteger(L, value);
  lua_setfield(L, -2, name);
}

static void PutNum(lua_State *L, const char *name, double value) {
  lua_pushnumber(L, value);
  lua_setfield(L, -2, name);
}

static void PutBool(lua_State *L, const char *name, bool value) {
  lua_pushboolean(L, value);
  lua_setfield(L, -2, name);
}

template <typename T>
static void PutIntArray(lua_State *L, const char *name, const T *values,
                        int count) {
  lua_createtable(L, count, 0);
  for (int i = 0; i < count; i++) {
    lua_pushinteger(L, values[i]);
    lua_rawseti(L, -2, i + 1);
  }
  lua_setfield(L, -2, name);
}

template <typename T>
static void PutNumArray(lua_State *L, const char *name, const T *values,
                        int count) {
  lua_createtable(L, count, 0);
  for (int i = 0; i < count; i++) {
    lua_pushnumber(L, values[i]);
    lua_rawseti(L, -2, i + 1);
  }
  lua_setfield(L, -2, name);
}

// The vector a record carries as three numbers, under the name given.
static void PutVector(lua_State *L, const char *name, const CVector &v) {
  lua_createtable(L, 3, 0);
  lua_pushnumber(L, v.x);
  lua_rawseti(L, -2, 1);
  lua_pushnumber(L, v.y);
  lua_rawseti(L, -2, 2);
  lua_pushnumber(L, v.z);
  lua_rawseti(L, -2, 3);
  lua_setfield(L, -2, name);
}

// {x, y, z} out of a record, on the fallback when the record does not have it.
static CVector VectorField(lua_State *L, int table, const char *name,
                           CVector fallback) {
  lua_getfield(L, table, name);
  if (lua_istable(L, -1)) {
    int index = lua_absindex(L, -1);
    float v[3] = {fallback.x, fallback.y, fallback.z};
    for (int i = 0; i < 3; i++) {
      lua_rawgeti(L, index, i + 1);
      if (lua_isnumber(L, -1))
        v[i] = (float)lua_tonumber(L, -1);
      lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return CVector(v[0], v[1], v[2]);
  }
  lua_pop(L, 1);
  return fallback;
}

// ------------------------------------------------------------------- garages

// One record per garage the story made, plus the shared counters: what is open
// and where its door is, whether it is a bomb shop or a respray (the type), the
// car it is waiting for, and the timer a spray or a bomb is on. The doors find
// themselves again through RefreshDoorPointers, so only the height is written.
static int l_world_garages(lua_State *L) {
  lua_createtable(L, 0, 7);
  PutBool(L, "bombsFree", CGarages::BombsAreFree);
  PutBool(L, "respraysFree", CGarages::RespraysAreFree);
  PutInt(L, "carsCollected", CGarages::CarsCollected);
  PutInt(L, "bankVans", CGarages::BankVansCollected);
  PutInt(L, "policeCars", CGarages::PoliceCarsCollected);
  PutIntArray(L, "carTypes", CGarages::CarTypesCollected,
              TOTAL_COLLECTCARS_GARAGES);

  lua_createtable(L, 0, CGarages::NumGarages);
  int count = 0;
  for (uint32 i = 0; i < CGarages::NumGarages && i < NUM_GARAGES; i++) {
    CGarage &garage = CGarages::aGarages[i];
    if (!garage.IsUsed())
      continue;
    lua_createtable(L, 0, 12);
    PutInt(L, "index", i);
    PutInt(L, "type", garage.m_eGarageType);
    PutInt(L, "state", garage.m_eGarageState);
    PutBool(L, "deactivated", garage.m_bDeactivated);
    PutBool(L, "resprayed", garage.m_bResprayHappened);
    PutInt(L, "target", garage.m_nTargetModelIndex);
    PutNum(L, "doorPos", garage.m_fDoorPos);
    PutBool(L, "rotated", garage.m_bRotatedDoor);
    PutBool(L, "camera", garage.m_bCameraFollowsPlayer);
    PutInt(L, "collected", garage.m_bCollectedCarsState);
    PutInt(L, "timer", TimerRemaining(garage.m_nTimeToStartAction));
    PutBool(L, "closing", garage.m_bClosingWithoutTargetCar);
    lua_rawseti(L, -2, ++count);
  }
  lua_setfield(L, -2, "list");
  return 1;
}

static int l_world_setgarages(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;

  CGarages::BombsAreFree = BoolField(L, 1, "bombsFree", false);
  CGarages::RespraysAreFree = BoolField(L, 1, "respraysFree", false);
  CGarages::CarsCollected = IntField(L, 1, "carsCollected", 0);
  CGarages::BankVansCollected = IntField(L, 1, "bankVans", 0);
  CGarages::PoliceCarsCollected = IntField(L, 1, "policeCars", 0);
  IntArrayField(L, 1, "carTypes", CGarages::CarTypesCollected,
                TOTAL_COLLECTCARS_GARAGES);

  lua_getfield(L, 1, "list");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    return 0;
  }
  int list = lua_absindex(L, -1);
  int count = (int)lua_rawlen(L, list);
  for (int i = 1; i <= count; i++) {
    lua_rawgeti(L, list, i);
    if (lua_istable(L, -1)) {
      int32 index = IntField(L, -1, "index", -1);
      // A garage the story did not make this time has nowhere to put its
      // record; one whose type changed is no longer the same garage.
      if (index >= 0 && index < (int32)NUM_GARAGES &&
          index < (int32)CGarages::NumGarages) {
        CGarage &garage = CGarages::aGarages[index];
        if (garage.IsUsed()) {
          int32 type = IntField(L, -1, "type", garage.m_eGarageType);
          int32 state = IntField(L, -1, "state", garage.m_eGarageState);
          garage.m_eGarageType =
              (uint8)(type < 0 || type > GARAGE_HIDEOUT_TWELVE
                          ? garage.m_eGarageType
                          : type);
          garage.m_eGarageState = (uint8)(state < 0 || state > GS_AFTERDROPOFF
                                              ? garage.m_eGarageState
                                              : state);
          garage.m_bDeactivated =
              BoolField(L, -1, "deactivated", garage.m_bDeactivated);
          garage.m_bResprayHappened =
              BoolField(L, -1, "resprayed", garage.m_bResprayHappened);
          garage.m_nTargetModelIndex =
              IntField(L, -1, "target", garage.m_nTargetModelIndex);
          garage.m_fDoorPos = NumField(L, -1, "doorPos", garage.m_fDoorPos);
          garage.m_bRotatedDoor =
              BoolField(L, -1, "rotated", garage.m_bRotatedDoor);
          garage.m_bCameraFollowsPlayer =
              BoolField(L, -1, "camera", garage.m_bCameraFollowsPlayer);
          garage.m_bCollectedCarsState =
              (uint8)IntField(L, -1, "collected", garage.m_bCollectedCarsState);
          garage.m_nTimeToStartAction =
              (uint32)IntField(L, -1, "timer", garage.m_nTimeToStartAction) +
              CTimer::GetTimeInMilliseconds();
          garage.m_bClosingWithoutTargetCar =
              BoolField(L, -1, "closing", garage.m_bClosingWithoutTargetCar);
          // the doors are map entities that came back with the world, so only
          // the height they are at has to be put back
          if (garage.m_eGarageType == GARAGE_CRUSHER) {
            if (garage.m_pDoor2 != nil)
              garage.UpdateCrusherAngle();
          } else {
            garage.UpdateDoorsHeight();
          }
        }
      }
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
  return 0;
}

// ------------------------------------------------------------------- pickups

// One record per pickup slot that holds anything, plus the ring buffer of what
// was taken: the ids in it are what IsPickUpPickedUp answers, so a load that
// put them back does not respawn money that was already collected. The timer is
// the time left on the pickup, not the absolute clock (see TimerRemaining).
static int l_pickups_state(lua_State *L) {
  lua_createtable(L, 0, 5);

  lua_createtable(L, 0, NUMPICKUPS);
  int count = 0;
  for (int i = 0; i < NUMPICKUPS; i++) {
    CPickup &pickup = CPickups::aPickUps[i];
    if (pickup.m_eType == PICKUP_NONE)
      continue;
    lua_createtable(L, 0, 9);
    PutInt(L, "slot", i);
    PutInt(L, "model", pickup.m_eModelIndex);
    PutInt(L, "type", pickup.m_eType);
    PutInt(L, "quantity", pickup.m_nQuantity);
    PutInt(L, "index", pickup.m_nIndex);
    PutInt(L, "timer", TimerRemaining(pickup.m_nTimer));
    // a taken pickup that is waiting to respawn, and the two flags and two
    // numbers only the shop and asset pickups ever set
    PutBool(L, "removed", pickup.m_bRemoved);
    if (pickup.m_bWasAmmoCollected)
      PutBool(L, "ammo", true);
    if (pickup.m_bWasControlMessageShown)
      PutBool(L, "message", true);
    if (pickup.m_nMoneySpeed != 0)
      PutInt(L, "speed", pickup.m_nMoneySpeed);
    if (pickup.m_fRevenue != 0.0f)
      PutNum(L, "revenue", pickup.m_fRevenue);
    PutVector(L, "pos", pickup.m_vecPos);
    lua_rawseti(L, -2, ++count);
  }
  lua_setfield(L, -2, "list");

  lua_createtable(L, NUMCOLLECTEDPICKUPS, 0);
  for (int i = 0; i < NUMCOLLECTEDPICKUPS; i++) {
    lua_pushinteger(L, CPickups::CollectedPickupAt(i));
    lua_rawseti(L, -2, i + 1);
  }
  lua_setfield(L, -2, "taken");
  PutInt(L, "takenIndex", CPickups::CollectedCount());

  // the hidden packages the player has found, which the front end and the
  // collectable scripts read
  PutInt(L, "packages",
         CWorld::Players[CWorld::PlayerInFocus].m_nCollectedPackages);
  PutInt(L, "packagesTotal",
         CWorld::Players[CWorld::PlayerInFocus].m_nTotalPackages);
  return 1;
}

// Empties the array: the pickups the world's start put there are replaced by
// the save's own records, so the same one is not standing in the street twice.
static void RemoveAllPickups(void) {
  for (int i = 0; i < NUMPICKUPS; i++) {
    CPickup &pickup = CPickups::aPickUps[i];
    if (pickup.m_pObject != nil) {
      CWorld::Remove(pickup.m_pObject);
      delete pickup.m_pObject;
      pickup.m_pObject = nil;
    }
    if (pickup.m_pExtraObject != nil) {
      CWorld::Remove(pickup.m_pExtraObject);
      delete pickup.m_pExtraObject;
      pickup.m_pExtraObject = nil;
    }
    pickup.m_eType = PICKUP_NONE;
    pickup.m_bRemoved = false;
    pickup.m_nIndex = 1;
    pickup.m_nQuantity = 0;
    pickup.m_nTimer = 0;
    pickup.m_fRevenue = 0.0f;
    pickup.m_bWasAmmoCollected = false;
    pickup.m_bWasControlMessageShown = false;
    pickup.m_sTextKey[0] = '\0';
  }
}

static int l_pickups_setstate(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;

  RemoveAllPickups();

  lua_getfield(L, 1, "list");
  if (lua_istable(L, -1)) {
    int list = lua_absindex(L, -1);
    int count = (int)lua_rawlen(L, list);
    for (int i = 1; i <= count; i++) {
      lua_rawgeti(L, list, i);
      if (lua_istable(L, -1)) {
        int32 slot = IntField(L, -1, "slot", -1);
        int32 model = IntField(L, -1, "model", -1);
        int32 type = IntField(L, -1, "type", PICKUP_NONE);
        if (slot >= 0 && slot < NUMPICKUPS && type != PICKUP_NONE &&
            type < PICKUP_NUMOFTYPES && model >= 0 &&
            CModelInfo::GetModelInfo(model) != nil) {
          CPickup &pickup = CPickups::aPickUps[slot];
          pickup.m_eType = (uint8)type;
          pickup.m_eModelIndex = (int16)model;
          pickup.m_vecPos =
              VectorField(L, -1, "pos", CVector(0.0f, 0.0f, 0.0f));
          pickup.m_nQuantity =
              (uint32)IntField(L, -1, "quantity", pickup.m_nQuantity);
          pickup.m_nIndex = (uint16)IntField(L, -1, "index", 1);
          pickup.m_nTimer = CTimer::GetTimeInMilliseconds() +
                            (uint32)IntField(L, -1, "timer", 0);
          pickup.m_nMoneySpeed =
              (uint16)IntField(L, -1, "speed", pickup.m_nMoneySpeed);
          pickup.m_fRevenue = NumField(L, -1, "revenue", pickup.m_fRevenue);
          pickup.m_bRemoved = BoolField(L, -1, "removed", false);
          pickup.m_bWasAmmoCollected = BoolField(L, -1, "ammo", false);
          pickup.m_bWasControlMessageShown = BoolField(L, -1, "message", false);
          pickup.m_pObject = pickup.GiveUsAPickUpObject(
              &pickup.m_pObject, &pickup.m_pExtraObject, -1, -1);
          if (pickup.m_pObject != nil)
            CWorld::Add(pickup.m_pObject);
          if (pickup.m_pExtraObject != nil)
            CWorld::Add(pickup.m_pExtraObject);
        }
      }
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);

  lua_getfield(L, 1, "taken");
  if (lua_istable(L, -1)) {
    int taken = lua_absindex(L, -1);
    for (int i = 0; i < NUMCOLLECTEDPICKUPS; i++) {
      lua_rawgeti(L, taken, i + 1);
      if (lua_isnumber(L, -1))
        CPickups::SetCollectedPickup(i, (int32)lua_tointeger(L, -1));
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);

  int16 takenIndex = (int16)IntField(L, 1, "takenIndex", 0);
  CPickups::SetCollectedCount(
      takenIndex >= 0 && takenIndex < NUMCOLLECTEDPICKUPS ? takenIndex : 0);

  CPlayerInfo &player = CWorld::Players[CWorld::PlayerInFocus];
  player.m_nCollectedPackages = IntField(L, 1, "packages", 0);
  player.m_nTotalPackages = IntField(L, 1, "packagesTotal", 0);
  return 0;
}

// --------------------------------------------------------------------- zones

// Only the zone values a script changed, as `{index, car = {...}, ped = {...},
// group = n}` records. The comparison is against the table the zone file built,
// which is why an untouched zone writes nothing at all: names and coordinates
// are the map's and are never saved.
static bool CarInfoDiffers(const CZoneInfo *now, const CZoneInfo *was) {
  if (now->carDensity != was->carDensity ||
      now->copThreshold != was->copThreshold)
    return true;
  for (int i = 0; i < NUM_GANGS; i++)
    if (now->gangThreshold[i] != was->gangThreshold[i])
      return true;
  for (int i = 0; i < CCarCtrl::NUM_CAR_CLASSES; i++)
    if (now->carThreshold[i] != was->carThreshold[i])
      return true;
  for (int i = 0; i < CCarCtrl::NUM_BOAT_CLASSES; i++)
    if (now->boatThreshold[i] != was->boatThreshold[i])
      return true;
  return false;
}

static bool PedInfoDiffers(const CZoneInfo *now, const CZoneInfo *was) {
  if (now->pedDensity != was->pedDensity ||
      now->copPedThreshold != was->copPedThreshold)
    return true;
  for (int i = 0; i < NUM_GANGS; i++)
    if (now->gangPedThreshold[i] != was->gangPedThreshold[i])
      return true;
  return false;
}

static int l_zones_state(lua_State *L) {
  // a world whose story never said it was up still has to compare against
  // something: the table as it is now, so nothing is written for it
  if (CTheZones::GetZoneInfoDefaultAt(0) == nil)
    CTheZones::CaptureZoneInfoBaseline();

  lua_createtable(L, 0, 1);
  lua_createtable(L, 0, 8);
  int count = 0;
  for (uint16 i = 0; i < CTheZones::NumZoneInfos(); i++) {
    CZoneInfo *info = CTheZones::GetZoneInfoAt(i);
    const CZoneInfo *was = CTheZones::GetZoneInfoDefaultAt(i);
    if (was == nil)
      continue;
    bool car = CarInfoDiffers(info, was);
    bool ped = PedInfoDiffers(info, was);
    bool group = info->pedGroup != was->pedGroup;
    if (!car && !ped && !group)
      continue;

    lua_createtable(L, 0, 4);
    PutInt(L, "index", i);
    if (car) {
      lua_createtable(L, 0, 5);
      PutInt(L, "density", info->carDensity);
      PutInt(L, "cop", info->copThreshold);
      PutIntArray(L, "gangs", info->gangThreshold, NUM_GANGS);
      PutIntArray(L, "classes", info->carThreshold, CCarCtrl::NUM_CAR_CLASSES);
      PutIntArray(L, "boats", info->boatThreshold, CCarCtrl::NUM_BOAT_CLASSES);
      lua_setfield(L, -2, "car");
    }
    if (ped) {
      lua_createtable(L, 0, 3);
      PutInt(L, "density", info->pedDensity);
      PutInt(L, "cop", info->copPedThreshold);
      PutIntArray(L, "gangs", info->gangPedThreshold, NUM_GANGS);
      lua_setfield(L, -2, "ped");
    }
    if (group)
      PutInt(L, "group", info->pedGroup);
    lua_rawseti(L, -2, ++count);
  }
  lua_setfield(L, -2, "list");
  return 1;
}

static int l_zones_setstate(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;
  // the values being put back are the mission's, measured against the world's
  // own table: that baseline has to be the one before the load, or the next
  // save would write nothing at all
  if (CTheZones::GetZoneInfoDefaultAt(0) == nil)
    CTheZones::CaptureZoneInfoBaseline();
  lua_getfield(L, 1, "list");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    return 0;
  }
  int list = lua_absindex(L, -1);
  int count = (int)lua_rawlen(L, list);
  for (int i = 1; i <= count; i++) {
    lua_rawgeti(L, list, i);
    if (lua_istable(L, -1)) {
      int32 index = IntField(L, -1, "index", -1);
      if (index >= 0 && index < (int32)CTheZones::NumZoneInfos()) {
        CZoneInfo *info = CTheZones::GetZoneInfoAt((uint16)index);

        lua_getfield(L, -1, "car");
        if (lua_istable(L, -1)) {
          int car = lua_absindex(L, -1);
          info->carDensity =
              (int16)IntField(L, car, "density", info->carDensity);
          info->copThreshold =
              (int16)IntField(L, car, "cop", info->copThreshold);
          IntArrayField(L, car, "gangs", info->gangThreshold, NUM_GANGS);
          IntArrayField(L, car, "classes", info->carThreshold,
                        CCarCtrl::NUM_CAR_CLASSES);
          IntArrayField(L, car, "boats", info->boatThreshold,
                        CCarCtrl::NUM_BOAT_CLASSES);
        }
        lua_pop(L, 1);

        lua_getfield(L, -1, "ped");
        if (lua_istable(L, -1)) {
          int ped = lua_absindex(L, -1);
          info->pedDensity =
              (uint16)IntField(L, ped, "density", info->pedDensity);
          info->copPedThreshold =
              (uint16)IntField(L, ped, "cop", info->copPedThreshold);
          IntArrayField(L, ped, "gangs", info->gangPedThreshold, NUM_GANGS);
        }
        lua_pop(L, 1);

        info->pedGroup = (uint16)IntField(L, -1, "group", info->pedGroup);
      }
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
  return 0;
}

// -------------------------------------------------------------------- cranes

// What each activated crane is doing, and the car it is carrying when the world
// still has it: a crane whose car did not come back is put back to idle rather
// than left reaching for a handle that now means something else.
static int l_cranes_state(lua_State *L) {
  lua_createtable(L, 0, 2);
  PutInt(L, "count", CCranes::NumCranes);
  lua_createtable(L, 0, CCranes::NumCranes);
  int count = 0;
  for (int i = 0; i < CCranes::NumCranes && i < (int)NUM_CRANES; i++) {
    CCrane &crane = CCranes::aCranes[i];
    if (crane.m_nCraneStatus == CCrane::NONE)
      continue;
    lua_createtable(L, 0, 5);
    PutInt(L, "index", i);
    PutInt(L, "status", crane.m_nCraneStatus);
    PutInt(L, "state", crane.m_nCraneState);
    PutInt(L, "collected", crane.m_nVehiclesCollected);
    if (crane.m_pVehiclePickedUp != nil) {
      lua_createtable(L, 0, 2);
      PutInt(L, "handle",
             CPools::GetVehiclePool()->GetIndex(crane.m_pVehiclePickedUp));
      PutInt(L, "model", crane.m_pVehiclePickedUp->GetModelIndex());
      lua_setfield(L, -2, "car");
    }
    lua_rawseti(L, -2, ++count);
  }
  lua_setfield(L, -2, "list");
  return 1;
}

static int l_cranes_setstate(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;
  lua_getfield(L, 1, "list");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    return 0;
  }
  int list = lua_absindex(L, -1);
  int count = (int)lua_rawlen(L, list);
  for (int i = 1; i <= count; i++) {
    lua_rawgeti(L, list, i);
    if (lua_istable(L, -1)) {
      int32 index = IntField(L, -1, "index", -1);
      if (index >= 0 && index < CCranes::NumCranes &&
          index < (int32)NUM_CRANES) {
        CCrane &crane = CCranes::aCranes[index];
        int32 status = IntField(L, -1, "status", crane.m_nCraneStatus);
        int32 state = IntField(L, -1, "state", crane.m_nCraneState);
        crane.m_nCraneStatus =
            (uint8)(status < CCrane::NONE || status > CCrane::DEACTIVATED
                        ? crane.m_nCraneStatus
                        : status);
        crane.m_nCraneState =
            (uint8)(state < CCrane::IDLE || state > CCrane::DROPPING_TARGET
                        ? crane.m_nCraneState
                        : state);
        crane.m_nVehiclesCollected =
            (uint8)IntField(L, -1, "collected", crane.m_nVehiclesCollected);

        crane.m_pVehiclePickedUp = nil;
        lua_getfield(L, -1, "car");
        if (lua_istable(L, -1)) {
          int32 handle = IntField(L, -1, "handle", -1);
          int32 model = IntField(L, -1, "model", -1);
          CVehicle *car =
              handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
          // only the car the save meant: the pool slot may hold another one now
          if (car != nil && car->GetModelIndex() == model) {
            crane.m_pVehiclePickedUp = car;
          } else {
            crane.m_nCraneState = CCrane::IDLE;
          }
        }
        lua_pop(L, 1);
      }
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
  return 0;
}

// ------------------------------------------------------------- car generators

// How many spawns each generator has left, how long until the next one, and the
// car it placed: a generator with its car still in the world does not place a
// second one on top of it.
static int l_vehicles_generators(lua_State *L) {
  lua_createtable(L, 0, 2);
  PutInt(L, "count", CTheCarGenerators::NumOfCarGenerators);
  lua_createtable(L, 0, CTheCarGenerators::NumOfCarGenerators);
  int count = 0;
  for (uint32 i = 0;
       i < CTheCarGenerators::NumOfCarGenerators && i < NUM_CARGENS; i++) {
    CCarGenerator &generator = CTheCarGenerators::CarGeneratorArray[i];
    lua_createtable(L, 0, 4);
    PutInt(L, "index", i);
    PutInt(L, "uses", generator.GetUsesRemaining());
    PutInt(L, "timer", TimerRemaining(generator.GetTimer()));
    PutInt(L, "handle", generator.GetVehicleHandle());
    PutInt(L, "model", generator.GetModelIndex());
    lua_rawseti(L, -2, ++count);
  }
  lua_setfield(L, -2, "list");
  return 1;
}

static int l_vehicles_setgenerators(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;
  lua_getfield(L, 1, "list");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    return 0;
  }
  int list = lua_absindex(L, -1);
  int count = (int)lua_rawlen(L, list);
  uint32 now = CTimer::GetTimeInMilliseconds();
  for (int i = 1; i <= count; i++) {
    lua_rawgeti(L, list, i);
    if (lua_istable(L, -1)) {
      int32 index = IntField(L, -1, "index", -1);
      if (index >= 0 && index < (int32)CTheCarGenerators::NumOfCarGenerators &&
          index < (int32)NUM_CARGENS) {
        CCarGenerator &generator = CTheCarGenerators::CarGeneratorArray[index];
        uint16 uses =
            (uint16)IntField(L, -1, "uses", generator.GetUsesRemaining());
        uint32 timer = now + (uint32)IntField(L, -1, "timer", 0);
        int32 handle = IntField(L, -1, "handle", -1);
        int32 model = IntField(L, -1, "model", generator.GetModelIndex());
        // The car is only taken back when the pool still holds it: after a load
        // the parked cars are the world's again, and a handle from the save
        // would point at whatever took that slot. A generator whose model is a
        // negative number picks a random car, so the model it spawned is the
        // positive one.
        CVehicle *car =
            handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
        if (car == nil || car->GetModelIndex() != Abs(model))
          handle = -1;
        generator.SetSavedState(uses, timer, handle);
      }
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
  return 0;
}

// --------------------------------------------------------------------- stats

// Every number the player's record keeps. They are one flat table so a field
// the save does not have (an older save, a build with fewer stats) keeps its
// value.
#define STATS_INT_STATE(X)                                                     \
  X(SeagullsKilled)                                                            \
  X(DaysPassed)                                                                \
  X(HeadsPopped)                                                               \
  X(CommercialPassed)                                                          \
  X(IndustrialPassed)                                                          \
  X(SuburbanPassed)                                                            \
  X(NumberKillFrenziesPassed)                                                  \
  X(PeopleKilledByOthers)                                                      \
  X(HelisDestroyed)                                                            \
  X(TimesDied)                                                                 \
  X(TimesArrested)                                                             \
  X(FlightTime)                                                                \
  X(TimesDrowned)                                                              \
  X(PhotosTaken)                                                               \
  X(CarsExploded)                                                              \
  X(BoatsExploded)                                                             \
  X(WantedStarsAttained)                                                       \
  X(WantedStarsEvaded)                                                         \
  X(PeopleKilledByPlayer)                                                      \
  X(MaximumJumpFlips)                                                          \
  X(MaximumJumpSpins)                                                          \
  X(BestStuntJump)                                                             \
  X(NumberOfUniqueJumpsFound)                                                  \
  X(TotalNumberOfUniqueJumps)                                                  \
  X(PassengersDroppedOffWithTaxi)                                              \
  X(MoneyMadeWithTaxi)                                                         \
  X(MissionsGiven)                                                             \
  X(MissionsPassed)                                                            \
  X(TotalLegitimateKills)                                                      \
  X(LivesSavedWithAmbulance)                                                   \
  X(CriminalsCaught)                                                           \
  X(HighestLevelAmbulanceMission)                                              \
  X(HighestLevelVigilanteMission)                                              \
  X(HighestLevelFireMission)                                                   \
  X(FiresExtinguished)                                                         \
  X(TotalNumberKillFrenzies)                                                   \
  X(TotalNumberMissions)                                                       \
  X(RoundsFiredByPlayer)                                                       \
  X(KgsOfExplosivesUsed)                                                       \
  X(BulletsThatHit)                                                            \
  X(BestTimeBombDefusal)                                                       \
  X(NumPropertyOwned)                                                          \
  X(PropertyDestroyed)                                                         \
  X(CheatedCount)                                                              \
  X(ShowChaseStatOnScreen)                                                     \
  X(PamphletMissionPassed)                                                     \
  X(BloodRingKills)                                                            \
  X(BloodRingTime)                                                             \
  X(Sprayings)                                                                 \
  X(NoMoreHurricanes)                                                          \
  X(SafeHouseVisits)                                                           \
  X(TyresPopped)                                                               \
  X(LongestWheelie)                                                            \
  X(LongestStoppie)                                                            \
  X(Longest2Wheel)

#define STATS_FLOAT_STATE(X)                                                   \
  X(DistanceTravelledByCar)                                                    \
  X(DistanceTravelledByHelicoptor)                                             \
  X(DistanceTravelledByBike)                                                   \
  X(DistanceTravelledByBoat)                                                   \
  X(DistanceTravelledByPlane)                                                  \
  X(DistanceTravelledByGolfCart)                                               \
  X(DistanceTravelledOnFoot)                                                   \
  X(LoanSharks)                                                                \
  X(StoresKnockedOff)                                                          \
  X(MovieStunts)                                                               \
  X(Assassinations)                                                            \
  X(PizzasDelivered)                                                           \
  X(GarbagePickups)                                                            \
  X(IceCreamSold)                                                              \
  X(TopShootingRangeScore)                                                     \
  X(ShootingRank)                                                              \
  X(ProgressMade)                                                              \
  X(TotalProgressInGame)                                                       \
  X(MaximumJumpDistance)                                                       \
  X(MaximumJumpHeight)                                                         \
  X(HighestChaseValue)                                                         \
  X(AutoPaintingBudget)                                                        \
  X(FashionBudget)                                                             \
  X(PropertyBudget)                                                            \
  X(WeaponBudget)                                                              \
  X(LongestWheelieDist)                                                        \
  X(LongestStoppieDist)                                                        \
  X(Longest2WheelDist)

static int l_stats_state(lua_State *L) {
  lua_createtable(L, 0, 120);

#define PUT_STAT_INT(name) PutInt(L, #name, CStats::name);
  STATS_INT_STATE(PUT_STAT_INT)
#undef PUT_STAT_INT

#define PUT_STAT_FLOAT(name) PutNum(L, #name, CStats::name);
  STATS_FLOAT_STATE(PUT_STAT_FLOAT)
#undef PUT_STAT_FLOAT

  PutIntArray(L, "PedsKilledOfThisType", CStats::PedsKilledOfThisType,
              NUM_PEDTYPES);
  PutIntArray(L, "FastestTimes", CStats::FastestTimes,
              CStats::TOTAL_FASTEST_TIMES);
  PutIntArray(L, "HighestScores", CStats::HighestScores,
              CStats::TOTAL_HIGHEST_SCORES);
  PutIntArray(L, "BestPositions", CStats::BestPositions,
              CStats::TOTAL_BEST_POSITIONS);
  lua_createtable(L, CStats::TOTAL_PROPERTIES, 0);
  for (int i = 0; i < CStats::TOTAL_PROPERTIES; i++) {
    lua_pushboolean(L, CStats::PropertyOwned[i]);
    lua_rawseti(L, -2, i + 1);
  }
  lua_setfield(L, -2, "PropertyOwned");
  PutNumArray(L, "FavoriteRadioStation", CStats::FavoriteRadioStationList,
              NUM_RADIOS);
  lua_pushlstring(L, CStats::LastMissionPassedName,
                  strnlen(CStats::LastMissionPassedName,
                          sizeof(CStats::LastMissionPassedName)));
  lua_setfield(L, -2, "LastMissionPassedName");
  return 1;
}

static int l_stats_setstate(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;

#define READ_STAT_INT(name) CStats::name = IntField(L, 1, #name, CStats::name);
  STATS_INT_STATE(READ_STAT_INT)
#undef READ_STAT_INT

#define READ_STAT_FLOAT(name)                                                  \
  CStats::name = NumField(L, 1, #name, CStats::name);
  STATS_FLOAT_STATE(READ_STAT_FLOAT)
#undef READ_STAT_FLOAT

  IntArrayField(L, 1, "PedsKilledOfThisType", CStats::PedsKilledOfThisType,
                NUM_PEDTYPES);
  IntArrayField(L, 1, "FastestTimes", CStats::FastestTimes,
                CStats::TOTAL_FASTEST_TIMES);
  IntArrayField(L, 1, "HighestScores", CStats::HighestScores,
                CStats::TOTAL_HIGHEST_SCORES);
  IntArrayField(L, 1, "BestPositions", CStats::BestPositions,
                CStats::TOTAL_BEST_POSITIONS);
  lua_getfield(L, 1, "PropertyOwned");
  if (lua_istable(L, -1)) {
    int owned = lua_absindex(L, -1);
    for (int i = 0; i < CStats::TOTAL_PROPERTIES; i++) {
      lua_rawgeti(L, owned, i + 1);
      if (!lua_isnil(L, -1))
        CStats::PropertyOwned[i] = lua_toboolean(L, -1) != 0;
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  NumArrayField(L, 1, "FavoriteRadioStation", CStats::FavoriteRadioStationList,
                NUM_RADIOS);

  lua_getfield(L, 1, "LastMissionPassedName");
  if (lua_isstring(L, -1)) {
    size_t length;
    const char *name = lua_tolstring(L, -1, &length);
    if (length >= sizeof(CStats::LastMissionPassedName))
      length = sizeof(CStats::LastMissionPassedName) - 1;
    memcpy(CStats::LastMissionPassedName, name, length);
    CStats::LastMissionPassedName[length] = '\0';
  }
  lua_pop(L, 1);
  return 0;
}

// ---------------------------------------------------- ped types of the player

// The player's own ped type, the skin the front end gave his model, and the
// threat table a mission changes (ADD/REMOVE_THREAT): the flags are the file's,
// the threats are the game's.
static CPlayerInfo *PlayerAt(lua_State *L, int index) {
  int32 player = (int32)luaL_optinteger(L, index, 0);
  if (player < 0 || player >= NUMPLAYERS)
    luaL_error(L, "player: %d is not a player slot", player);
  return &CWorld::Players[player];
}

static int l_player_pedtypes(lua_State *L) {
  CPlayerInfo *info = PlayerAt(L, 1);
  if (info->m_pPed == nil) {
    lua_pushnil(L);
    return 1;
  }
  lua_createtable(L, 0, 3);
  PutInt(L, "type", info->m_pPed->m_nPedType);
#ifdef GTA_PC
  // the skin file the player's model is built with; the model index itself is
  // the player model either way, so this is what a front end or a mission
  // actually changes about how he looks
  if (info->m_aSkinName[0] != '\0') {
    lua_pushstring(L, info->m_aSkinName);
    lua_setfield(L, -2, "skin");
  }
#endif
  lua_createtable(L, 0, NUM_PEDTYPES);
  for (int i = 0; i < NUM_PEDTYPES; i++) {
    lua_pushinteger(L, CPedType::GetThreats(i));
    lua_rawseti(L, -2, i + 1);
  }
  lua_setfield(L, -2, "threats");
  return 1;
}

static int l_player_setpedtypes(lua_State *L) {
  CPlayerInfo *info = PlayerAt(L, 1);
  if (!lua_istable(L, 2))
    return 0;

  lua_getfield(L, 2, "threats");
  if (lua_istable(L, -1)) {
    int threats = lua_absindex(L, -1);
    for (int i = 0; i < NUM_PEDTYPES; i++) {
      lua_rawgeti(L, threats, i + 1);
      if (lua_isnumber(L, -1))
        CPedType::SetThreats(i, (uint32)lua_tointeger(L, -1));
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);

  CPed *ped = info->m_pPed;
  if (ped == nil)
    return 0;

  int32 type = IntField(L, 2, "type", ped->m_nPedType);
  if (type >= 0 && type < NUM_PEDTYPES)
    ped->m_nPedType = (uint32)type;

#ifdef GTA_PC
  lua_getfield(L, 2, "skin");
  if (lua_isstring(L, -1)) {
    const char *skin = lua_tostring(L, -1);
    if (skin[0] != '\0' && strcmp(skin, info->m_aSkinName) != 0)
      info->SetPlayerSkin(skin);
  }
  lua_pop(L, 1);
#endif
  return 0;
}

// ----------------------------------------------------------- restart points

// The points a mission adds, and the restart it overrides the next death or
// arrest with. Both lists are the whole list, not an addition: the story puts
// its own back when it starts, and the save says which ones were added on top.
static void PutRestartList(lua_State *L, const char *name, CVector *points,
                           float *headings, uint16 count) {
  lua_createtable(L, count, 0);
  for (uint16 i = 0; i < count && i < NUM_RESTART_POINTS; i++) {
    lua_createtable(L, 0, 4);
    PutNum(L, "x", points[i].x);
    PutNum(L, "y", points[i].y);
    PutNum(L, "z", points[i].z);
    PutNum(L, "heading", headings[i]);
    lua_rawseti(L, -2, i + 1);
  }
  lua_setfield(L, -2, name);
}

static int l_script_restartpoints(lua_State *L) {
  lua_createtable(L, 0, 3);
  PutRestartList(L, "hospital", CRestart::HospitalRestartPoints,
                 CRestart::HospitalRestartHeadings,
                 CRestart::NumberOfHospitalRestarts);
  PutRestartList(L, "police", CRestart::PoliceRestartPoints,
                 CRestart::PoliceRestartHeadings,
                 CRestart::NumberOfPoliceRestarts);
  if (CRestart::bOverrideRestart) {
    lua_createtable(L, 0, 4);
    PutNum(L, "x", CRestart::OverridePosition.x);
    PutNum(L, "y", CRestart::OverridePosition.y);
    PutNum(L, "z", CRestart::OverridePosition.z);
    PutNum(L, "heading", CRestart::OverrideHeading);
    lua_setfield(L, -2, "override");
  }
  return 1;
}

static uint16 ReadRestartList(lua_State *L, const char *name, CVector *points,
                              float *headings) {
  uint16 count = 0;
  lua_getfield(L, 1, name);
  if (lua_istable(L, -1)) {
    int list = lua_absindex(L, -1);
    int length = (int)lua_rawlen(L, list);
    for (int i = 1; i <= length && count < NUM_RESTART_POINTS; i++) {
      lua_rawgeti(L, list, i);
      if (lua_istable(L, -1)) {
        points[count].x = NumField(L, -1, "x", 0.0f);
        points[count].y = NumField(L, -1, "y", 0.0f);
        points[count].z = NumField(L, -1, "z", 0.0f);
        headings[count] = NumField(L, -1, "heading", 0.0f);
        count++;
      }
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  return count;
}

static int l_script_setrestartpoints(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;

  // the lists are the whole list: the points the world's start added are
  // replaced, not added to
  CRestart::NumberOfHospitalRestarts =
      ReadRestartList(L, "hospital", CRestart::HospitalRestartPoints,
                      CRestart::HospitalRestartHeadings);
  CRestart::NumberOfPoliceRestarts =
      ReadRestartList(L, "police", CRestart::PoliceRestartPoints,
                      CRestart::PoliceRestartHeadings);

  lua_getfield(L, 1, "override");
  if (lua_istable(L, -1)) {
    CVector pos;
    pos.x = NumField(L, -1, "x", 0.0f);
    pos.y = NumField(L, -1, "y", 0.0f);
    pos.z = NumField(L, -1, "z", 0.0f);
    CRestart::OverrideNextRestart(pos, NumField(L, -1, "heading", 0.0f));
  } else {
    CRestart::CancelOverrideRestart();
  }
  lua_pop(L, 1);
  return 0;
}

// ------------------------------------------------------- script sounds

// The looping sounds a script started. A one-shot is played and freed in the
// same frame, so only an object that is not in the one-shot list is a loop; its
// id and where it is are all a load needs to start it again, and the sound that
// was there before is stopped so nothing is left attached to nothing.
static bool IsOneShotScriptObject(int32 audioEntity) {
  for (int32 i = 0; i < AudioManager.m_sAudioScriptObjectManager
                            .m_nScriptObjectEntityTotal &&
                    i < NUM_SCRIPT_MAX_ENTITIES;
       i++) {
    if (AudioManager.m_sAudioScriptObjectManager
            .m_anScriptObjectEntityIndices[i] == audioEntity)
      return true;
  }
  return false;
}

static int l_audio_sounds(lua_State *L) {
  lua_createtable(L, 0, 4);
  CAudioScriptObjectPool *pool = CPools::GetAudioScriptObjectPool();
  int count = 0;
  for (int32 i = 0; i < pool->GetSize(); i++) {
    cAudioScriptObject *object = pool->GetSlot(i);
    if (object == nil || object->AudioId == SCRIPT_SOUND_INVALID)
      continue;
    if (IsOneShotScriptObject(object->AudioEntity))
      continue;
    lua_createtable(L, 0, 4);
    PutInt(L, "id", object->AudioId);
    PutVector(L, "pos", object->Posn);
    lua_rawseti(L, -2, ++count);
  }
  return 1;
}

static int l_audio_setsounds(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;

  // every loop the world's start left behind goes first
  CAudioScriptObjectPool *pool = CPools::GetAudioScriptObjectPool();
  for (int32 i = 0; i < pool->GetSize(); i++) {
    cAudioScriptObject *object = pool->GetSlot(i);
    if (object == nil || object->AudioId == SCRIPT_SOUND_INVALID)
      continue;
    if (IsOneShotScriptObject(object->AudioEntity))
      continue;
    DMAudio.DestroyLoopingScriptObject(object->AudioEntity);
    delete object;
  }

  int count = (int)lua_rawlen(L, 1);
  for (int i = 1; i <= count; i++) {
    lua_rawgeti(L, 1, i);
    if (lua_istable(L, -1)) {
      int32 id = IntField(L, -1, "id", SCRIPT_SOUND_INVALID);
      CVector pos = VectorField(L, -1, "pos", CVector(0.0f, 0.0f, 0.0f));
      // the table's own bounds: SCRIPT_SOUND_INVALID is past
      // SCRIPT_SOUND_TOTAL, so it is the upper bound and not the lower one
      if (id >= 0 && id < SCRIPT_SOUND_TOTAL && DMAudio.IsAudioInitialised()) {
        // the same pair audio.looping does: an object the pool holds and an
        // audio entity that plays it until removeLooping is given the handle
        cAudioScriptObject *object = new cAudioScriptObject();
        object->Posn = pos;
        object->AudioId = (int16)id;
        object->AudioEntity = DMAudio.CreateLoopingScriptObject(object);
      }
      lua_pop(L, 1);
      continue;
    }
    lua_pop(L, 1);
  }
  return 0;
}

// ------------------------------------------------------------ onscreen timers

// The clock in the corner of the HUD and the three counters beside it. A timer
// owns both the id the script knows it by and the number it shows
// (OnscreenTimer.h), so a record is one timer, and the section is everything
// that is on screen:
//
//   timers = {
//       frozen = false,
//       clocks = {
//           { id = 100, value = 45000, goingDown = true, text = "TIMER" },
//       },
//       counters = {
//           { id = 200, value = 7, type = 0, pos = 0, text = "PKGS" },
//       },
//   }
//
// `id` is the slot a converted script passes as the variable (a stable number a
// save can name, unlike the byte offset it used to be), `value` is what the
// clock or counter shows - milliseconds for a clock, a plain number for a
// counter - and `text` is the key the HUD looks the label up by, absent when
// the timer has no label. Freezing is the engine's one flag for every timer
// (FREEZE_ONSCREEN_TIMER), so it is the section's, not a record's.
static int l_game_onscreentimers(lua_State *L) {
  COnscreenTimer &timer = CUserDisplay::OnscnTimer;
  lua_createtable(L, 0, 3);
  PutBool(L, "frozen", timer.m_bDisabled);

  lua_createtable(L, 0, NUMONSCREENCLOCKS);
  int count = 0;
  for (uint32 i = 0; i < NUMONSCREENCLOCKS; i++) {
    COnscreenTimerEntry &clock = timer.m_sClocks[i];
    if (clock.m_nId == 0)
      continue;
    lua_createtable(L, 0, 4);
    PutInt(L, "id", clock.m_nId);
    PutInt(L, "value", clock.m_nValue);
    PutBool(L, "goingDown", clock.m_bClockGoingDown);
    if (clock.m_aClockText[0] != '\0') {
      lua_pushstring(L, clock.m_aClockText);
      lua_setfield(L, -2, "text");
    }
    lua_rawseti(L, -2, ++count);
  }
  lua_setfield(L, -2, "clocks");

  lua_createtable(L, 0, NUMONSCREENCOUNTERS);
  count = 0;
  for (uint32 i = 0; i < NUMONSCREENCOUNTERS; i++) {
    COnscreenCounterEntry &counter = timer.m_sCounters[i];
    if (counter.m_nId == 0)
      continue;
    lua_createtable(L, 0, 5);
    PutInt(L, "id", counter.m_nId);
    PutInt(L, "value", counter.m_nValue);
    PutInt(L, "type", counter.m_nType);
    PutInt(L, "pos", i);
    if (counter.m_aCounterText[0] != '\0') {
      lua_pushstring(L, counter.m_aCounterText);
      lua_setfield(L, -2, "text");
    }
    lua_rawseti(L, -2, ++count);
  }
  lua_setfield(L, -2, "counters");
  return 1;
}

// The section is the whole of what is on screen, so the setter clears the
// timers first: a clock the save does not have is a clock that is not on screen.
// Every field is optional, and an id of 0 is a slot that holds nothing.
static int l_game_setonscreentimers(lua_State *L) {
  if (!lua_istable(L, 1))
    return 0;

  COnscreenTimer &timer = CUserDisplay::OnscnTimer;
  timer.Init();
  timer.m_bDisabled = BoolField(L, 1, "frozen", false);

  lua_getfield(L, 1, "clocks");
  if (lua_istable(L, -1)) {
    int list = lua_absindex(L, -1);
    int count = (int)lua_rawlen(L, list);
    for (int i = 1; i <= count; i++) {
      lua_rawgeti(L, list, i);
      if (lua_istable(L, -1)) {
        int32 id = IntField(L, -1, "id", 0);
        if (id != 0) {
          char text[ARRAY_SIZE(timer.m_sClocks[0].m_aClockText)];
          TextField(L, -1, "text", text, sizeof(text));
          timer.AddClock(id, IntField(L, -1, "value", 0),
                         text[0] != '\0' ? text : nil,
                         BoolField(L, -1, "goingDown", true));
        }
      }
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);

  lua_getfield(L, 1, "counters");
  if (lua_istable(L, -1)) {
    int list = lua_absindex(L, -1);
    int count = (int)lua_rawlen(L, list);
    for (int i = 1; i <= count; i++) {
      lua_rawgeti(L, list, i);
      if (lua_istable(L, -1)) {
        int32 id = IntField(L, -1, "id", 0);
        int32 pos = IntField(L, -1, "pos", 0);
        if (id != 0 && pos >= 0 && pos < (int32)NUMONSCREENCOUNTERS) {
          char text[ARRAY_SIZE(timer.m_sCounters[0].m_aCounterText)];
          TextField(L, -1, "text", text, sizeof(text));
          timer.AddCounter(id, IntField(L, -1, "value", 0),
                           (uint16)IntField(L, -1, "type",
                                            COUNTER_DISPLAY_NUMBER),
                           text[0] != '\0' ? text : nil, (uint16)pos);
        }
      }
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  return 0;
}

// The number one of the timers shows, and the write that puts a new one there.
// A script's variables are scripts/core/vars.lua, and the timer owns the number
// a timer shows: these two are the bridge, so a converted script that writes
// "the variable a counter counts" moves the counter, and one that reads it reads
// what is on the HUD.
static int l_game_setonscreentimervalue(lua_State *L) {
  int32 id = (int32)luaL_checkinteger(L, 1);
  int32 value = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(L, CUserDisplay::OnscnTimer.SetValue(id, value));
  return 1;
}

static int l_game_onscreentimervalue(lua_State *L) {
  int32 id = (int32)luaL_checkinteger(L, 1);
  int32 value = 0;
  if (CUserDisplay::OnscnTimer.GetValue(id, &value))
    lua_pushinteger(L, value);
  else
    lua_pushnil(L);
  return 1;
}

void OpenEngineStateAPI(lua_State *L) {
  AddCmdExport(L, "world", "garages", l_world_garages);
  AddCmdExport(L, "world", "setGarages", l_world_setgarages);
  AddCmdExport(L, "pickups", "state", l_pickups_state);
  AddCmdExport(L, "pickups", "setState", l_pickups_setstate);
  AddCmdExport(L, "zones", "state", l_zones_state);
  AddCmdExport(L, "zones", "setState", l_zones_setstate);
  AddCmdExport(L, "cranes", "state", l_cranes_state);
  AddCmdExport(L, "cranes", "setState", l_cranes_setstate);
  AddCmdExport(L, "vehicles", "generators", l_vehicles_generators);
  AddCmdExport(L, "vehicles", "setGenerators", l_vehicles_setgenerators);
  AddCmdExport(L, "stats", "state", l_stats_state);
  AddCmdExport(L, "stats", "setState", l_stats_setstate);
  AddCmdExport(L, "player", "pedTypes", l_player_pedtypes);
  AddCmdExport(L, "player", "setPedTypes", l_player_setpedtypes);
  AddCmdExport(L, "script", "restartPoints", l_script_restartpoints);
  AddCmdExport(L, "script", "setRestartPoints", l_script_setrestartpoints);
  AddCmdExport(L, "audio", "sounds", l_audio_sounds);
  AddCmdExport(L, "audio", "setSounds", l_audio_setsounds);
  AddCmdExport(L, "game", "onscreenTimers", l_game_onscreentimers);
  AddCmdExport(L, "game", "setOnscreenTimers", l_game_setonscreentimers);
  AddCmdExport(L, "game", "setOnscreenTimerValue", l_game_setonscreentimervalue);
  AddCmdExport(L, "game", "onscreenTimerValue", l_game_onscreentimervalue);
}
