#include "common.h"

#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "CarCtrl.h"
#include "LuaModels.h"
#include "LuaVM.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Pools.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Streaming.h"
#include "Timer.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Vehicles: creating, removing and reading one by handle, as Lua.
//
//   local handle = Vehicles.create(modelName, x, y, z, heading?, health?)
//   Vehicles.remove(handle)
//   Vehicles.release(handle)          -- hand it back to the traffic
//   if Vehicles.exists(handle) then ... end
//   if Vehicles.isDead(handle) then ... end
//   local count, seats = Vehicles.passengers(handle)
//   local list = Vehicles.list()
//
// create is the opcode's own setup: the right class for a boat, a bike or a
// car, on the ground when the z is a 2D position, abandoned and locked, and
// for the car and the bike the autopilot fields reset so it does not try to
// drive anywhere. The heading and the health are there for a load, which puts
// a car back the way it was; a script that does not pass them gets the create's
// own no rotation and the model's own health.
//
// The state calls are the opcode bodies, with the same exceptions as the ped
// module: a handle that no longer names a car is an error everywhere except
// isDead, and release treats a missing car as nothing to do.
//
// list is what a save writes: every car a script made, not the traffic. The
// engine's own funded vehicles (PARKED_VEHICLE from a car generator,
// PERMANENT_VEHICLE for the trains and planes it keeps alive) are not a
// script's, and they come back on their own when the map does.

static CVector Placement(lua_State *L, int first, CPhysical *thing) {
  CVector pos;
  pos.x = (float)luaL_checknumber(L, first);
  pos.y = (float)luaL_checknumber(L, first + 1);
  pos.z = (float)luaL_checknumber(L, first + 2);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  pos.z += thing->GetDistanceFromCentreOfMassToBaseOfModel();
  return pos;
}

static int l_vehicles_create(lua_State *L) {
  int32 model = LuaModelSlot(L, 1, "vehicles.create");
  if (CModelInfo::GetModelInfo(model) == nil)
    return luaL_error(L, "Vehicles.create: no model is called %s",
                      lua_tostring(L, 1));

  // The vehicle is built with its model right away (the clump is cloned into
  // it), so the model has to be there first. The byte code asked for it with
  // REQUEST_MODEL and the mission waited on HAS_MODEL_LOADED; here the create
  // is one call, and a model that is not loaded would build a vehicle with no
  // clump and fall over in SetupModelNodes.
  CStreaming::RequestModel(model, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE |
                                      STREAMFLAGS_SCRIPTOWNED);
  CStreaming::LoadAllRequestedModels(false);
  if (!CStreaming::HasModelLoaded(model))
    return luaL_error(L, "Vehicles.create: model %s did not load",
                      lua_tostring(L, 1));

  int32 handle;
  CVector placed;
  bool mission = CScriptThreads::CurrentIsMission();

  if (CModelInfo::IsBoatModel(model)) {
    CBoat *boat = new CBoat(model, MISSION_VEHICLE);
    CVector pos = Placement(L, 2, boat);
    placed = pos;
    boat->SetPosition(pos);
    if (!lua_isnoneornil(L, 5)) {
      boat->SetHeading((float)luaL_checknumber(L, 5));
      boat->GetMatrix().UpdateRW();
      boat->UpdateRwFrame();
    }
    CTheScripts::ClearSpaceForMissionEntity(pos, boat);
    boat->SetStatus(STATUS_ABANDONED);
    boat->bIsLocked = true;
    if (!lua_isnoneornil(L, 6))
      boat->m_fHealth = (float)luaL_checknumber(L, 6);
    boat->AutoPilot.m_nCarMission = MISSION_NONE;
    boat->AutoPilot.m_nTempAction = TEMPACT_NONE;
    boat->AutoPilot.m_nCruiseSpeed = boat->AutoPilot.m_fMaxTrafficSpeed = 20.0f;
    CWorld::Add(boat);
    handle = CPools::GetVehiclePool()->GetIndex(boat);
    if (mission)
      CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CAR);
  } else if (!CModelInfo::IsCarModel(model) &&
             !CModelInfo::IsBikeModel(model)) {
    // a model that is neither a car nor a bike would be built as the wrong
    // class and crash on its model info; say which one instead
    return luaL_error(L, "Vehicles.create: %s is not a vehicle model",
                      lua_tostring(L, 1));
  } else {
    CVehicle *car;
    // A Lua script runs with the world already loaded, so the vehicle is
    // not held back waiting for its collision the way an SCM script's was
    // (that left it out of the moving list, and it never drove).
    if (!CModelInfo::IsBikeModel(model))
      car = new CAutomobile(model, MISSION_VEHICLE);
    else {
      car = new CBike(model, MISSION_VEHICLE);
      ((CBike *)car)->bIsStanding = true;
    }

    CVector pos = Placement(L, 2, car);
    placed = pos;
    car->SetPosition(pos);
    if (!lua_isnoneornil(L, 5)) {
      car->SetHeading((float)luaL_checknumber(L, 5));
      car->GetMatrix().UpdateRW();
      car->UpdateRwFrame();
    }
    CTheScripts::ClearSpaceForMissionEntity(pos, car);
    car->SetStatus(STATUS_ABANDONED);
    car->bIsLocked = true;
    if (!lua_isnoneornil(L, 6))
      car->m_fHealth = (float)luaL_checknumber(L, 6);
    CCarCtrl::JoinCarWithRoadSystem(car);
    car->AutoPilot.m_nCarMission = MISSION_NONE;
    car->AutoPilot.m_nTempAction = TEMPACT_NONE;
    car->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_STOP_FOR_CARS;
    car->AutoPilot.m_nCruiseSpeed = car->AutoPilot.m_fMaxTrafficSpeed = 9.0f;
    car->AutoPilot.m_nCurrentLane = car->AutoPilot.m_nNextLane = 0;
    car->bEngineOn = false;
    car->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);
    car->bHasBeenOwnedByPlayer = true;
    CWorld::Add(car);
    handle = CPools::GetVehiclePool()->GetIndex(car);
    if (mission)
      CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CAR);
  }

  // One line per vehicle. A car that is not where the script put it, or that
  // cannot be seen, is otherwise only visible through the pool count.
  debug("vehicles: %s (%d)%s at %.2f %.2f %.2f, handle %d, loaded %d\n",
        CModelInfo::GetModelInfo(model)->GetModelName(), model,
        mission ? " (mission)" : "", placed.x, placed.y, placed.z, handle,
        CStreaming::HasModelLoaded(model) ? 1 : 0);

  lua_pushinteger(L, handle);
  return 1;
}

static int l_vehicles_remove(lua_State *L) {
  CVehicle *car =
      CPools::GetVehiclePool()->GetAt((int32)luaL_checkinteger(L, 1));
  if (car != nil) {
    CWorld::Remove(car);
    CWorld::RemoveReferencesToDeletedObject(car);
    delete car;
  }
  return 0;
}

// The car a handle names, or a Lua error: every opcode body below asserted the
// pointer, and the assert is the error. A negative handle is not an index and
// the pool would read behind its own flags for one.
static CVehicle *VehicleAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CVehicle *car = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  if (car == nil)
    luaL_error(L, "vehicles: vehicle handle %d is gone", handle);
  return car;
}

// IS_CAR_DEAD: a wreck, or a car whose occupants are drowning in it. A handle
// that no longer names a car is dead too, which is the one place the opcode
// treated a gone handle as an answer and not an error.
static int l_vehicles_isdead(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CVehicle *car = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  lua_pushboolean(L, car == nil || car->GetStatus() == STATUS_WRECKED ||
                         car->bIsDrowning);
  return 1;
}

// IS_CAR_STOPPED: the car has moved less than a hundredth of a tick's worth of
// distance since the last check, which is CTheScripts::IsVehicleStopped.
static int l_vehicles_isstopped(lua_State *L) {
  lua_pushboolean(L, CTheScripts::IsVehicleStopped(VehicleAt(L, 1)));
  return 1;
}

// MARK_CAR_AS_NO_LONGER_NEEDED: the traffic system takes the car over - it is
// unlocked, dropped from the interesting list and counted as a random car
// instead of a mission one. A handle that is already gone releases nothing and
// is not an error, as the opcode had it, and the cleanup entry goes either way.
static int l_vehicles_release(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CVehicle *car = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  CTheScripts::CleanUpThisVehicle(car);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CAR);
  return 0;
}

// GET_NUMBER_OF_PASSENGERS and GET_MAXIMUM_NUMBER_OF_PASSENGERS in one call:
// how many are in it, and how many seats it has. The driver is not a passenger.
static int l_vehicles_passengers(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  lua_pushinteger(L, car->m_nNumPassengers);
  lua_pushinteger(L, car->m_nNumMaxPassengers);
  return 2;
}

// SET_CAR_HEAVY: three times the mass and five times the turn mass, which makes
// the car move anything it meets and be moved by nothing. Off puts the model's
// own handling back.
static int l_vehicles_setheavy(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  if (lua_toboolean(L, 2)) {
    car->bIsHeavy = true;
    car->m_fMass = 3.0f * car->pHandling->fMass;
    car->m_fTurnMass = 5.0f * car->pHandling->fTurnMass;
  } else {
    car->bIsHeavy = false;
    car->m_fMass = car->pHandling->fMass;
    car->m_fTurnMass = car->pHandling->fTurnMass;
  }
  return 0;
}

// SET_CAR_DENSITY_MULTIPLIER: how much traffic the game spawns, as a factor of
// the normal density. It is the population's number, not one car's.
static int l_vehicles_setdensitymultiplier(lua_State *L) {
  CCarCtrl::CarDensityMultiplier = (float)luaL_checknumber(L, 1);
  return 0;
}

// Whether a handle still names a car. game.vehicle wraps a handle without
// looking, and every call through the metatable raises when the car is gone, so
// this is the question a table of handles kept across ticks has to ask first
// (scripts/core/vehiclechecks.lua does).
static int l_vehicles_exists(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  // a negative handle is not an index, and the pool would read behind its
  // own flags for one
  lua_pushboolean(L, handle >= 0 &&
                         CPools::GetVehiclePool()->GetAt(handle) != nil);
  return 1;
}

// One record per car a script made, for the save to write and put back. The
// heading is the matrix's, not a stored field, so it is the one the car is
// really facing; health is the one it has left.
static int l_vehicles_list(lua_State *L) {
  CVehiclePool *pool = CPools::GetVehiclePool();
  int32 count = 0;

  lua_newtable(L);
  for (int32 i = 0; i < pool->GetSize(); i++) {
    CVehicle *car = pool->GetSlot(i);
    // RANDOM_VEHICLE is the traffic the game spawned; the mission ones are
    // what a script created or took over
    if (car == nil || car->VehicleCreatedBy != MISSION_VEHICLE)
      continue;
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, pool->GetIndex(car));
    lua_setfield(L, -2, "handle");
    lua_pushinteger(L, car->GetModelIndex());
    lua_setfield(L, -2, "model");
    lua_pushnumber(L, car->GetPosition().x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, car->GetPosition().y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, car->GetPosition().z);
    lua_setfield(L, -2, "z");
    lua_pushnumber(L, car->GetForward().Heading());
    lua_setfield(L, -2, "heading");
    lua_pushnumber(L, car->m_fHealth);
    lua_setfield(L, -2, "health");
    lua_rawseti(L, -2, ++count);
  }
  return 1;
}

void OpenVehiclesAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"create", l_vehicles_create},
      {"remove", l_vehicles_remove},
      {"isDead", l_vehicles_isdead},
      {"isStopped", l_vehicles_isstopped},
      {"release", l_vehicles_release},
      {"passengers", l_vehicles_passengers},
      {"setHeavy", l_vehicles_setheavy},
      {"setDensityMultiplier", l_vehicles_setdensitymultiplier},
      {"exists", l_vehicles_exists},
      {"list", l_vehicles_list},
      {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "vehicles");
}

// The two stateful car checks are Lua's (scripts/core/vehiclechecks.lua). One
// step for both lists, with the clock and the length of the tick in
// milliseconds - the two numbers CUpsideDownCarCheck::UpdateTimers and
// CStuckCarCheck::Process read themselves - so the timers keep counting the
// same way they did in C++.
void LuaVehicleChecksTick(void) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  lua_pushinteger(L, CTimer::GetTimeInMilliseconds());
  lua_pushinteger(L, CTimer::GetTimeStepInMilliseconds());
  CLuaVM::CallMethod(L, "vehiclechecks", "tick", 2, 0);
}
