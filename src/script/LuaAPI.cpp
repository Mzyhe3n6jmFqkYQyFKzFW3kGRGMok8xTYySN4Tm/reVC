#include "common.h"

#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "CarCtrl.h"
#include "Clock.h"
#include "General.h"
#include "LuaCmdExports.h"
#include "LuaModels.h"
#include "LuaVM.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Object.h"
#include "Pad.h"
#include "PathFind.h"
#include "Ped.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Script.h"
#include "ScriptManager.h"
#include "ScriptThreads.h"
#include "Streaming.h"
#include "Timer.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "Weather.h"
#include "World.h"
#include "luaconsole.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// The engine API the scripts see.
//
// A script works with handles, never with C++ pointers: the pools reuse slots,
// so a pointer kept in a Lua variable can outlive the object it points at. A
// handle is resolved through the pool on every call and the call fails with a
// normal Lua error when the object behind it is gone.
//
// One method here is one C++ call. The opcode layer (Cmd.*) exists only so
// converted SCM keeps behaving the same; new scripts use these.
//
// The metatable names of the three entity kinds are in LuaVM.h: LuaScript.cpp
// reads them too, for the calls that take any of the three.

static void PushVector(lua_State *L, const CVector &v) {
  lua_createtable(L, 0, 3);
  lua_pushnumber(L, v.x);
  lua_setfield(L, -2, "x");
  lua_pushnumber(L, v.y);
  lua_setfield(L, -2, "y");
  lua_pushnumber(L, v.z);
  lua_setfield(L, -2, "z");
}

static CVector CheckVector(lua_State *L, int index) {
  if (lua_istable(L, index)) {
    lua_getfield(L, index, "x");
    float x = (float)lua_tonumber(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, index, "y");
    float y = (float)lua_tonumber(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, index, "z");
    float z = (float)lua_tonumber(L, -1);
    lua_pop(L, 1);
    return CVector(x, y, z);
  }
  float x = (float)luaL_checknumber(L, index);
  float y = (float)luaL_checknumber(L, index + 1);
  float z = (float)luaL_checknumber(L, index + 2);
  return CVector(x, y, z);
}

// One number field of a table, with the fallback a script's own table had for
// the field it left out.
static float TableNumber(lua_State *L, int table, const char *name,
                         float fallback) {
  lua_getfield(L, table, name);
  float value = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : fallback;
  lua_pop(L, 1);
  return value;
}

// ---------------------------------------------------------------- vehicles

// What a script holds: a handle, not a pointer. The pools reuse slots, so the
// handle is resolved through the pool on every call and a script that kept an
// object from before it was deleted gets a normal Lua error.
struct LuaHandle {
  int32 handle;
};

static void PushVehicle(lua_State *L, CVehicle *veh) {
  LuaHandle *h = (LuaHandle *)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
  h->handle = CPools::GetVehiclePool()->GetIndex(veh);
  luaL_setmetatable(L, LUA_VEHICLE);
}

static void PushPed(lua_State *L, CPed *ped) {
  LuaHandle *h = (LuaHandle *)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
  h->handle = CPools::GetPedPool()->GetIndex(ped);
  luaL_setmetatable(L, LUA_PED);
}

static CVehicle *ToVehicle(lua_State *L, int index) {
  LuaHandle *h = (LuaHandle *)luaL_checkudata(L, index, LUA_VEHICLE);
  CVehicle *veh = CPools::GetVehiclePool()->GetSlot(h->handle >> 8);
  if (veh == nil || CPools::GetVehiclePool()->GetIndex(veh) != h->handle)
    luaL_error(L, "vehicle handle %d is gone", h->handle);
  return veh;
}

static int l_veh_gc(lua_State *L) {
  (void)L;
  return 0;
}

static int l_veh_name(lua_State *L) {
  lua_pushstring(L, CModelInfo::GetModelInfo(ToVehicle(L, 1)->GetModelIndex())
                        ->GetModelName());
  return 1;
}

static int l_veh_model(lua_State *L) {
  lua_pushinteger(L, ToVehicle(L, 1)->GetModelIndex());
  return 1;
}

static int l_veh_pos(lua_State *L) {
  PushVector(L, ToVehicle(L, 1)->GetPosition());
  return 1;
}

static int l_veh_setpos(lua_State *L) {
  CVehicle *veh = ToVehicle(L, 1);
  veh->SetPosition(CheckVector(L, 2));
  return 0;
}

static int l_veh_heading(lua_State *L) {
  lua_pushnumber(L, ToVehicle(L, 1)->GetForward().Heading());
  return 1;
}

static int l_veh_setheading(lua_State *L) {
  ToVehicle(L, 1)->SetHeading((float)luaL_checknumber(L, 2));
  return 0;
}

static int l_veh_health(lua_State *L) {
  lua_pushnumber(L, ToVehicle(L, 1)->m_fHealth);
  return 1;
}

static int l_veh_sethealth(lua_State *L) {
  ToVehicle(L, 1)->m_fHealth = (float)luaL_checknumber(L, 2);
  return 0;
}

static int l_veh_speed(lua_State *L) {
  PushVector(L, ToVehicle(L, 1)->GetMoveSpeed());
  return 1;
}

// The way the car is pointing, up: the checks a script puts on a car (a
// converted mission's upside-down check) are about the car's own frame, and
// this is the part of it that says it is on its roof.
static int l_veh_up(lua_State *L) {
  PushVector(L, ToVehicle(L, 1)->GetUp());
  return 1;
}

// How fast the car is turning, as a vector: the same check wants the car to be
// still, and a car spinning on its roof is not.
static int l_veh_turnspeed(lua_State *L) {
  PushVector(L, ToVehicle(L, 1)->GetTurnSpeed());
  return 1;
}

static int l_veh_setcolour(lua_State *L) {
  CVehicle *veh = ToVehicle(L, 1);
  veh->m_currentColour1 = (uint8)luaL_checkinteger(L, 2);
  veh->m_currentColour2 = (uint8)luaL_optinteger(L, 3, veh->m_currentColour1);
  return 0;
}

static int l_veh_colour(lua_State *L) {
  CVehicle *veh = ToVehicle(L, 1);
  lua_pushinteger(L, veh->m_currentColour1);
  lua_pushinteger(L, veh->m_currentColour2);
  return 2;
}

static int l_veh_setlocked(lua_State *L) {
  ToVehicle(L, 1)->bIsLocked = lua_toboolean(L, 2) != 0;
  return 0;
}

static int l_veh_locked(lua_State *L) {
  lua_pushboolean(L, ToVehicle(L, 1)->bIsLocked != 0);
  return 1;
}

static int l_veh_setengine(lua_State *L) {
  ToVehicle(L, 1)->bEngineOn = lua_toboolean(L, 2) != 0;
  return 0;
}

static int l_veh_engine(lua_State *L) {
  lua_pushboolean(L, ToVehicle(L, 1)->bEngineOn != 0);
  return 1;
}

static int l_veh_kind(lua_State *L) {
  CVehicle *veh = ToVehicle(L, 1);
  const char *kind = "car";
  if (veh->IsBoat())
    kind = "boat";
  else if (veh->IsBike())
    kind = "bike";
  lua_pushstring(L, kind);
  return 1;
}

static int l_veh_driver(lua_State *L) {
  CVehicle *veh = ToVehicle(L, 1);
  if (veh->pDriver == nil) {
    lua_pushnil(L);
    return 1;
  }
  PushPed(L, veh->pDriver);
  return 1;
}

// --------------------------------------------------------------------- peds

static CPed *ToPed(lua_State *L, int index) {
  LuaHandle *h = (LuaHandle *)luaL_checkudata(L, index, LUA_PED);
  CPed *ped = CPools::GetPedPool()->GetSlot(h->handle >> 8);
  if (ped == nil || CPools::GetPedPool()->GetIndex(ped) != h->handle)
    luaL_error(L, "ped handle %d is gone", h->handle);
  return ped;
}

static int l_ped_gc(lua_State *L) {
  (void)L;
  return 0;
}

static int l_ped_pos(lua_State *L) {
  PushVector(L, ToPed(L, 1)->GetPosition());
  return 1;
}

static int l_ped_setpos(lua_State *L) {
  ToPed(L, 1)->Teleport(CheckVector(L, 2));
  return 0;
}

static int l_ped_heading(lua_State *L) {
  lua_pushnumber(L, ToPed(L, 1)->GetForward().Heading());
  return 1;
}

static int l_ped_setheading(lua_State *L) {
  ToPed(L, 1)->SetHeading((float)luaL_checknumber(L, 2));
  return 0;
}

// The opcode for a heading sets the rotation the ped is turning to as well as
// the heading itself; a ped that only got SetHeading keeps its old turn and
// snaps back over the next frames. A script that means "face this way now"
// wants both.
static int l_ped_setrotation(lua_State *L) {
  CPed *ped = ToPed(L, 1);
  float heading = (float)luaL_checknumber(L, 2);
  ped->m_fRotationCur = heading;
  ped->m_fRotationDest = heading;
  ped->SetHeading(heading);
  return 0;
}

// SET_CHAR_HEALTH with zero is not "health is zero", it is the opcode's way of
// killing a character: in a car the ped is SetDead and flagged for destruction,
// on foot SetDie. Two names, so a script says which it means.
static int l_ped_setdead(lua_State *L) {
  CPed *ped = ToPed(L, 1);
  ped->SetDead();
  if (!ped->IsPlayer())
    ped->FlagToDestroyWhenNextProcessed();
  return 0;
}

static int l_ped_setdie(lua_State *L) {
  ToPed(L, 1)->SetDie();
  return 0;
}

static int l_ped_health(lua_State *L) {
  lua_pushnumber(L, ToPed(L, 1)->m_fHealth);
  return 1;
}

static int l_ped_sethealth(lua_State *L) {
  CPed *ped = ToPed(L, 1);
  ped->m_fHealth = (float)luaL_checknumber(L, 2);
  return 0;
}

static int l_ped_armour(lua_State *L) {
  lua_pushnumber(L, ToPed(L, 1)->m_fArmour);
  return 1;
}

static int l_ped_setarmour(lua_State *L) {
  ToPed(L, 1)->m_fArmour = (float)luaL_checknumber(L, 2);
  return 0;
}

static int l_ped_vehicle(lua_State *L) {
  CPed *ped = ToPed(L, 1);
  if (ped->m_pMyVehicle == nil || !ped->bInVehicle) {
    lua_pushnil(L);
    return 1;
  }
  PushVehicle(L, ped->m_pMyVehicle);
  return 1;
}

static int l_ped_invehicle(lua_State *L) {
  lua_pushboolean(L, ToPed(L, 1)->bInVehicle != 0);
  return 1;
}

static int l_ped_entervehicle(lua_State *L) {
  CPed *ped = ToPed(L, 1);
  CVehicle *veh = ToVehicle(L, 2);
  ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, veh);
  ped->WarpPedIntoCar(veh);
  return 0;
}

static int l_ped_leavevehicle(lua_State *L) {
  CPed *ped = ToPed(L, 1);
  if (ped->bInVehicle && ped->m_pMyVehicle) {
    ped->SetObjective(OBJECTIVE_LEAVE_CAR, ped->m_pMyVehicle);
    ped->SetPedState(PED_EXIT_CAR);
  }
  return 0;
}

static int l_ped_wanted(lua_State *L) {
  CPed *ped = ToPed(L, 1);
  if (ped->IsPlayer() && ((CPlayerPed *)ped)->m_pWanted)
    ((CPlayerPed *)ped)
        ->m_pWanted->SetWantedLevel((int)luaL_checkinteger(L, 2));
  return 0;
}

// ------------------------------------------------------------------- objects

// An object is the third kind of handle a script keeps, and it is wrapped the
// same way a ped and a vehicle are: game.object(handle) makes the userdata and
// the handle is resolved on every call, so an object that has been deleted
// cannot be used through a stale one.
static CObject *ToObject(lua_State *L, int index) {
  LuaHandle *h = (LuaHandle *)luaL_checkudata(L, index, LUA_OBJECT);
  CObject *obj = CPools::GetObjectPool()->GetSlot(h->handle >> 8);
  if (obj == nil || CPools::GetObjectPool()->GetIndex(obj) != h->handle)
    luaL_error(L, "object handle %d is gone", h->handle);
  return obj;
}

static int l_obj_gc(lua_State *L) {
  (void)L;
  return 0;
}

static int l_obj_pos(lua_State *L) {
  PushVector(L, ToObject(L, 1)->GetPosition());
  return 1;
}

// SET_OBJECT_COORDINATES: a z at or below the map floor means the ground here,
// then the object is put there and the traffic around it is pushed aside. The
// teleport itself takes it out of the world, moves its matrix and puts it back.
static int l_obj_setpos(lua_State *L) {
  CObject *obj = ToObject(L, 1);
  CVector pos = CheckVector(L, 2);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  obj->Teleport(pos);
  CTheScripts::ClearSpaceForMissionEntity(pos, obj);
  return 0;
}

static int l_obj_heading(lua_State *L) {
  lua_pushnumber(L, ToObject(L, 1)->GetForward().Heading());
  return 1;
}

// SET_OBJECT_HEADING in radians, the unit the rest of this API uses: the opcode
// took degrees and converted them, the object is taken out of the world while
// its matrix turns so the render and the collision box agree afterwards.
static int l_obj_setheading(lua_State *L) {
  CObject *obj = ToObject(L, 1);
  float heading = (float)luaL_checknumber(L, 2);
  CWorld::Remove(obj);
  obj->SetHeading(heading);
  obj->GetMatrix().UpdateRW();
  obj->UpdateRwFrame();
  CWorld::Add(obj);
  return 0;
}

// SET_OBJECT_VELOCITY: metres per second, the unit a script writes down; the
// engine's own speed is per tick per game speed, so it converts.
static int l_obj_setvelocity(lua_State *L) {
  CObject *obj = ToObject(L, 1);
  obj->SetMoveSpeed(CheckVector(L, 2) * METERS_PER_SECOND_TO_GAME_SPEED);
  return 0;
}

// SET_OBJECT_COLLISION: whether the object takes part in collision at all.
static int l_obj_setcollision(lua_State *L) {
  ToObject(L, 1)->bUsesCollision = lua_toboolean(L, 2) != 0;
  return 0;
}

static int l_obj_visible(lua_State *L) {
  lua_pushboolean(L, ToObject(L, 1)->bIsVisible != 0);
  return 1;
}

static int l_obj_setvisible(lua_State *L) {
  ToObject(L, 1)->bIsVisible = lua_toboolean(L, 2) != 0;
  return 0;
}

// HAS_OBJECT_BEEN_DAMAGED: the two ways the engine shows an object hit - the
// damaged model swap, or being hidden by a script - are the whole answer.
static int l_obj_damaged(lua_State *L) {
  CObject *obj = ToObject(L, 1);
  lua_pushboolean(L, obj->bRenderDamaged || !obj->bIsVisible);
  return 1;
}

// The entity a handle or the userdata around one names, or nil. A userdata says
// which pool it belongs to; a bare number is looked up in the ped pool first,
// then the vehicles and the objects, which only matters when two pools hold the
// same number (a userdata is the unambiguous form).
CEntity *LuaEntity(lua_State *L, int index) {
  if (luaL_testudata(L, index, LUA_PED) != nil)
    return ToPed(L, index);
  if (luaL_testudata(L, index, LUA_VEHICLE) != nil)
    return ToVehicle(L, index);
  if (luaL_testudata(L, index, LUA_OBJECT) != nil)
    return ToObject(L, index);

  int32 handle = (int32)luaL_checkinteger(L, index);
  if (handle < 0)
    return nil;
  CPed *ped = CPools::GetPedPool()->GetAt(handle);
  if (ped != nil)
    return ped;
  CVehicle *veh = CPools::GetVehiclePool()->GetAt(handle);
  if (veh != nil)
    return veh;
  return CPools::GetObjectPool()->GetAt(handle);
}

// -------------------------------------------------------------------- world

static int l_world_groundz(lua_State *L) {
  lua_pushnumber(L, CWorld::FindGroundZForCoord((float)luaL_checknumber(L, 1),
                                                (float)luaL_checknumber(L, 2)));
  return 1;
}

// One corner of an area, read either as six numbers or as the fields of one
// table: SWITCH_ROADS_ON/OFF and the other box opcodes take the corners in
// either order, so nothing here insists on the low one first.
static void ReadArea(lua_State *L, int first, float *x1, float *y1, float *z1,
                     float *x2, float *y2, float *z2) {
  if (lua_istable(L, first)) {
    *x1 = TableNumber(L, first, "x1", 0.0f);
    *y1 = TableNumber(L, first, "y1", 0.0f);
    *z1 = TableNumber(L, first, "z1", 0.0f);
    *x2 = TableNumber(L, first, "x2", 0.0f);
    *y2 = TableNumber(L, first, "y2", 0.0f);
    *z2 = TableNumber(L, first, "z2", 0.0f);
    return;
  }
  *x1 = (float)luaL_checknumber(L, first);
  *y1 = (float)luaL_checknumber(L, first + 1);
  *z1 = (float)luaL_checknumber(L, first + 2);
  *x2 = (float)luaL_checknumber(L, first + 3);
  *y2 = (float)luaL_checknumber(L, first + 4);
  *z2 = (float)luaL_checknumber(L, first + 5);
}

// SWITCH_ROADS_ON and SWITCH_ROADS_OFF are one call with the flag the other
// way round: the road nodes in the box stop carrying traffic, or start again.
// The two opcodes sorted their corners themselves; so does this.
static int l_world_switchroads(lua_State *L) {
  float x1, y1, z1, x2, y2, z2;
  ReadArea(L, 1, &x1, &y1, &z1, &x2, &y2, &z2);
  bool off = lua_toboolean(L, lua_istable(L, 1) ? 2 : 7) != 0;

  if (x1 > x2) {
    float t = x1;
    x1 = x2;
    x2 = t;
  }
  if (y1 > y2) {
    float t = y1;
    y1 = y2;
    y2 = t;
  }
  if (z1 > z2) {
    float t = z1;
    z1 = z2;
    z2 = t;
  }

  ThePaths.SwitchRoadsOffInArea(x1, x2, y1, y2, z1, z2, off);
  return 0;
}

// ---------------------------------------------------------------- streaming

static int l_stream_request(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  int id = -1;
  if (CModelInfo::GetModelInfo(name, &id) == nil)
    return luaL_error(L, "no model called %s", name);
  CStreaming::RequestModel(id, STREAMFLAGS_DONT_REMOVE);
  lua_pushinteger(L, id);
  return 1;
}

static int l_stream_load(lua_State *L) {
  CStreaming::LoadAllRequestedModels(false);
  return 0;
}

static int l_stream_loaded(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  int id = -1;
  if (CModelInfo::GetModelInfo(name, &id) == nil) {
    lua_pushboolean(L, 0);
    return 1;
  }
  lua_pushboolean(L, CStreaming::HasModelLoaded(id));
  return 1;
}

// --------------------------------------------------------------------- game

static int l_game_player(lua_State *L) {
  CPed *ped = FindPlayerPed();
  if (ped == nil) {
    lua_pushnil(L);
    return 1;
  }
  PushPed(L, ped);
  return 1;
}

// Creates a vehicle from a model name, in the world, and returns its handle.
static int l_game_createvehicle(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  int id = -1;
  if (CModelInfo::GetModelInfo(name, &id) == nil)
    return luaL_error(L, "no model called %s", name);

  CStreaming::RequestModel(id, STREAMFLAGS_DONT_REMOVE);
  CStreaming::LoadAllRequestedModels(false);
  if (!CStreaming::HasModelLoaded(id))
    return luaL_error(L, "%s did not load", name);

  CVehicle *veh;
  if (CModelInfo::IsBoatModel(id))
    veh = new CBoat(id, MISSION_VEHICLE);
  else if (CModelInfo::IsBikeModel(id)) {
    veh = new CBike(id, MISSION_VEHICLE);
    ((CBike *)veh)->bIsStanding = true;
  } else
    veh = new CAutomobile(id, MISSION_VEHICLE);

  veh->SetPosition(CheckVector(L, 2));
  if (lua_istable(L, 2)) {
    if (lua_gettop(L) >= 3)
      veh->SetHeading((float)luaL_checknumber(L, 3));
  } else if (lua_gettop(L) >= 5)
    veh->SetHeading((float)luaL_checknumber(L, 5));
  veh->SetStatus(STATUS_ABANDONED);
  CWorld::Add(veh);

  PushVehicle(L, veh);
  return 1;
}

// The handle of an object: the number the script opcodes and a converted
// script pass around. It is not the pool slot, it is what GetIndex gives, which
// is what the object API packs into its userdata.
static int l_game_handle(lua_State *L) {
  if (luaL_testudata(L, 1, LUA_VEHICLE) != nil) {
    lua_pushinteger(L, CPools::GetVehiclePool()->GetIndex(ToVehicle(L, 1)));
    return 1;
  }
  if (luaL_testudata(L, 1, LUA_PED) != nil) {
    lua_pushinteger(L, CPools::GetPedPool()->GetIndex(ToPed(L, 1)));
    return 1;
  }
  if (luaL_testudata(L, 1, LUA_OBJECT) != nil) {
    lua_pushinteger(L, CPools::GetObjectPool()->GetIndex(ToObject(L, 1)));
    return 1;
  }
  lua_pushnil(L);
  return 1;
}

static int l_game_vehicle(lua_State *L) {
  LuaHandle *h = (LuaHandle *)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
  h->handle = (int32)luaL_checkinteger(L, 1);
  luaL_setmetatable(L, LUA_VEHICLE);
  return 1;
}

static int l_game_ped(lua_State *L) {
  LuaHandle *h = (LuaHandle *)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
  h->handle = (int32)luaL_checkinteger(L, 1);
  luaL_setmetatable(L, LUA_PED);
  return 1;
}

// game.object(handle): the third entity kind, wrapped like a ped and a vehicle.
static int l_game_object(lua_State *L) {
  LuaHandle *h = (LuaHandle *)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
  h->handle = (int32)luaL_checkinteger(L, 1);
  luaL_setmetatable(L, LUA_OBJECT);
  return 1;
}

static int l_game_clock(lua_State *L) {
  lua_pushinteger(L, CClock::GetHours());
  lua_pushinteger(L, CClock::GetMinutes());
  return 2;
}

static int l_game_setclock(lua_State *L) {
  CClock::SetGameClock((uint8)luaL_checkinteger(L, 1),
                       (uint8)luaL_optinteger(L, 2, 0));
  return 0;
}

static int l_game_weather(lua_State *L) {
  if (lua_gettop(L) == 0) {
    lua_pushinteger(L, CWeather::NewWeatherType);
    return 1;
  }
  CWeather::ForceWeatherNow((int16)luaL_checkinteger(L, 1));
  return 0;
}

static int l_game_modelid(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  int32 slot = CModelRegistry::Find(name);
  if (slot < 0) {
    int id = -1;
    if (CModelInfo::GetModelInfo(name, &id) == nil) {
      lua_pushnil(L);
      return 1;
    }
    slot = id;
  }
  lua_pushinteger(L, slot);
  return 1;
}

static int l_game_modelname(lua_State *L) {
  CBaseModelInfo *mi = CModelInfo::GetModelInfo((int32)luaL_checkinteger(L, 1));
  if (mi == nil)
    lua_pushnil(L);
  else
    lua_pushstring(L, mi->GetModelName());
  return 1;
}

// The game's own random numbers, so a converted script draws from the same
// stream the byte code did.
static int l_game_randomint(lua_State *L) {
  lua_pushinteger(L, CGeneral::GetRandomNumber());
  return 1;
}

static int l_game_randomfloat(lua_State *L) {
  CGeneral::GetRandomNumber();
  CGeneral::GetRandomNumber();
  CGeneral::GetRandomNumber(); /* To make it EXTRA random! */
  lua_pushnumber(L, CGeneral::GetRandomNumberInRange(0.0f, 1.0f));
  return 1;
}

// How long the last frame took, in seconds: what the timed arithmetic opcodes
// add or subtract each frame.
static int l_game_timestep(lua_State *L) {
  lua_pushnumber(L, CTimer::GetTimeStep());
  return 1;
}

// GET_GAME_TIMER's number: milliseconds since the game started, counting
// through a load. The generated shell of that name is this opcode; this is what
// the clock is called outside the opcode table.
static int l_game_timer(lua_State *L) {
  lua_pushinteger(L, CTimer::GetTimeInMilliseconds());
  return 1;
}

// The angle of a 2D vector, in radians: what the turned-to-face commands and
// the heading arithmetic use.
static int l_game_atanofxy(lua_State *L) {
  lua_pushnumber(L, CGeneral::GetATanOfXY((float)luaL_checknumber(L, 1),
                                          (float)luaL_checknumber(L, 2)));
  return 1;
}

// GENERATE_RANDOM_INT's FIX_BUGS body: a whole number from low to high, drawn
// from the game's own stream. game.randomInt is the bare draw (0..32767), which
// is the unfixed body; a script that means the range says so.
//
// The opcode GENERATE_RANDOM_INT_IN_RANGE is the same call with the range given
// by the script, so it is registered under its own generated name as well and
// that shell goes away with it.
static int l_game_randomintinrange(lua_State *L) {
  int32 low = (int32)luaL_checkinteger(L, 1);
  int32 high = (int32)luaL_checkinteger(L, 2);
  lua_pushinteger(L, CGeneral::GetRandomNumberInRange(low, high));
  return 1;
}

// DEBUG_ON and DEBUG_OFF: the script debugger's own flag, which the engine
// clears at the start of every frame and which the game logic draws by.
static int l_game_setdebugdraw(lua_State *L) {
  CTheScripts::DbgFlag = lua_toboolean(L, 1) != 0;
  return 0;
}

// Script.start("missions/x.lua"): another Lua script, run as its own thread.
// This is what a converted START_NEW_SCRIPT turns into. Script.startMission is
// the mission form (LAUNCH_MISSION and the mission table): what it creates is
// cleaned up when the mission ends.
static int StartScript(lua_State *L, bool mission) {
  const char *path = luaL_checkstring(L, 1);
  char name[64];
  snprintf(name, sizeof(name), "lua:%s", path);
  // the thread name is what Stop and the dump use; the path is what runs
  // queued, not run here: a script that starts a script should not run the
  // new one inside its own command, the way START_NEW_SCRIPT did not
  lua_pushboolean(L, CScriptThreads::Start(name, path, false, mission));
  return 1;
}

static int l_script_start(lua_State *L) { return StartScript(L, false); }

static int l_script_startmission(lua_State *L) { return StartScript(L, true); }

static int l_game_eval(lua_State *L) {
  size_t length;
  const char *code = luaL_checklstring(L, 1, &length);
  int base = lua_gettop(L);

  // an expression first, so `1+2` shows 3
  char expression[1024];
  snprintf(expression, sizeof(expression), "return %s", code);
  int status = luaL_loadbuffer(L, expression, strlen(expression), "eval");
  if (status != LUA_OK) {
    lua_pop(L, 1);
    status = luaL_loadbuffer(L, code, length, "eval");
  }
  if (status == LUA_OK)
    status = CLuaVM::ProtectedCall(L, 0, LUA_MULTRET);
  if (status != LUA_OK) {
    const char *message = lua_tostring(L, -1);
    char text[600];
    snprintf(text, sizeof(text), "%s", message ? message : "unknown error");
    lua_settop(L, base);
    return luaL_error(L, "%s", text);
  }

  char out[1024];
  size_t used = 0;
  out[0] = '\0';
  int results = lua_gettop(L) - base;
  for (int i = 1; i <= results; i++) {
    size_t len;
    const char *text = luaL_tolstring(L, base + i, &len);
    size_t room = sizeof(out) - used - 2;
    if (len > room)
      len = room;
    if (i > 1 && used + 1 < sizeof(out))
      out[used++] = '\t';
    memcpy(out + used, text, len);
    used += len;
    out[used] = '\0';
    lua_pop(L, 1);
  }
  lua_settop(L, base);
  lua_pushlstring(L, out, used);
  return 1;
}

static int l_game_clearconsole(lua_State *L) {
  (void)L;
  CLuaConsole::Clear();
  return 0;
}

static int l_game_reloadscripts(lua_State *L) {
  // no argument reloads everything; a name reloads one mod's source and
  // leaves the game and the other mods running
  if (lua_isnoneornil(L, 1)) {
    CScriptManager::ReloadAll();
    lua_pushboolean(L, 1);
    return 1;
  }
  const char *source = luaL_checkstring(L, 1);
  lua_pushboolean(L, CScriptManager::ReloadSource(source));
  return 1;
}

static int l_game_scripts(lua_State *L) {
  int32 count = CScriptManager::Count();
  lua_createtable(L, count, 0);
  for (int32 i = 0; i < count; i++) {
    lua_createtable(L, 0, 5);
    lua_pushstring(L, CScriptManager::NameAt(i));
    lua_setfield(L, -2, "name");
    lua_pushstring(L, CScriptManager::PathAt(i));
    lua_setfield(L, -2, "path");
    lua_pushstring(L, CScriptManager::KindAt(i));
    lua_setfield(L, -2, "kind");
    lua_pushstring(L, CScriptManager::SourceAt(i));
    lua_setfield(L, -2, "source");
    const char *ns = CScriptManager::NamespaceAt(i);
    if (ns != nil && ns[0] != '\0')
      lua_pushstring(L, ns);
    else
      lua_pushnil(L);
    lua_setfield(L, -2, "namespace");
    lua_rawseti(L, -2, i + 1);
  }
  return 1;
}

static int l_game_sources(lua_State *L) {
  int32 count = CScriptManager::SourceCount();
  lua_createtable(L, count, 0);
  for (int32 i = 0; i < count; i++) {
    lua_createtable(L, 0, 3);
    lua_pushstring(L, CScriptManager::SourceNameAt(i));
    lua_setfield(L, -2, "source");
    const char *ns = CScriptManager::SourceNamespaceAt(i);
    if (ns != nil && ns[0] != '\0')
      lua_pushstring(L, ns);
    else
      lua_pushnil(L);
    lua_setfield(L, -2, "namespace");
    const char *dir = CScriptManager::SourceDirectoryAt(i);
    if (dir != nil && dir[0] != '\0')
      lua_pushstring(L, dir);
    else
      lua_pushnil(L);
    lua_setfield(L, -2, "directory");
    lua_rawseti(L, -2, i + 1);
  }
  return 1;
}

static int l_game_stories(lua_State *L) {
  int32 count = CScriptManager::StoryCount();
  lua_createtable(L, count, 0);
  for (int32 i = 0; i < count; i++) {
    lua_createtable(L, 0, 2);
    lua_pushstring(L, CScriptManager::StoryNameAt(i));
    lua_setfield(L, -2, "name");
    lua_pushstring(L, CScriptManager::StoryTitleAt(i));
    lua_setfield(L, -2, "title");
    lua_rawseti(L, -2, i + 1);
  }
  return 1;
}

static int l_game_startstory(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  lua_pushboolean(L, CScriptManager::StartStory(name));
  return 1;
}

static int l_game_selectedstory(lua_State *L) {
  lua_pushstring(L, CScriptManager::SelectedStory());
  return 1;
}

// --------------------------------------------------------------------- input
//
// The pad questions, as Lua: what a button or stick did this frame, and the
// three answers a mission asks about the pad itself.
//
//   input.isButtonPressed(player, key)   IS_BUTTON_PRESSED
//   input.getPadState(player, key)       GET_PAD_STATE
//   input.hasPadInHands()                HAS_PAD_IN_HANDS
//   input.isPressingHorn(player)         IS_PLAYER_PRESSING_HORN
//   input.applyBrakes(player, on)        APPLY_BRAKES_TO_PLAYERS_CAR
//   input.isAffectedByController()       whether the last input came from a pad
//
// The key numbers are the byte code's own (0 left stick X, 1 left stick Y, ...
// 16 cross, 17 circle); the table is the one the GET_PAD_STATE body read.

static CPad *PadAt(lua_State *L, int index) {
  int32 pad = (int32)luaL_checkinteger(L, index);
  if (pad < 0 || pad >= NUMPLAYERS)
    luaL_error(L, "input: %d is not a player slot", pad);
  return CPad::GetPad(pad);
}

static int16 PadValue(CPad *pad, int32 key) {
  switch (key) {
  case 0:
    return pad->NewState.LeftStickX;
  case 1:
    return pad->NewState.LeftStickY;
  case 2:
    return pad->NewState.RightStickX;
  case 3:
    return pad->NewState.RightStickY;
  case 4:
    return pad->NewState.LeftShoulder1;
  case 5:
    return pad->NewState.LeftShoulder2;
  case 6:
    return pad->NewState.RightShoulder1;
  case 7:
    return pad->NewState.RightShoulder2;
  case 8:
    return pad->NewState.DPadUp;
  case 9:
    return pad->NewState.DPadDown;
  case 10:
    return pad->NewState.DPadLeft;
  case 11:
    return pad->NewState.DPadRight;
  case 12:
    return pad->NewState.Start;
  case 13:
    return pad->NewState.Select;
  case 14:
    return pad->NewState.Square;
  case 15:
    return pad->NewState.Triangle;
  case 16:
    return pad->NewState.Cross;
  case 17:
    return pad->NewState.Circle;
  case 18:
    return pad->NewState.LeftShock;
  case 19:
    return pad->NewState.RightShock;
  default:
    break;
  }
  return 0;
}

static int l_input_isbuttonpressed(lua_State *L) {
  CPad *pad = PadAt(L, 1);
  int32 key = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(L, PadValue(pad, key) != 0);
  return 1;
}

static int l_input_getpadstate(lua_State *L) {
  CPad *pad = PadAt(L, 1);
  int32 key = (int32)luaL_checkinteger(L, 2);
  lua_pushinteger(L, PadValue(pad, key));
  return 1;
}

// HAS_PAD_IN_HANDS: the pad is the one being used, not the keyboard and mouse.
static int l_input_haspadinhands(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CPad::GetPad(0)->IsAffectedByController);
  return 1;
}

// IS_PLAYER_PRESSING_HORN: he is driving, and the horn is down.
static int l_input_ispressinghorn(lua_State *L) {
  CPad *pad = PadAt(L, 1);
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  lua_pushboolean(L, info->m_pPed != nil &&
                         info->m_pPed->GetPedState() == PED_DRIVING &&
                         pad->GetHorn());
  return 1;
}

// APPLY_BRAKES_TO_PLAYERS_CAR: the handbrake, put on by a script.
static int l_input_applybrakes(lua_State *L) {
  PadAt(L, 1)->bApplyBrakes = lua_toboolean(L, 2) != 0;
  return 0;
}

// Whether the last input came from a controller at all: what the game asks
// before it reads a pad's analogue sticks.
static int l_input_isaffectedbycontroller(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CPad::GetPad(0)->IsAffectedByController);
  return 1;
}

// LUA_ERROR: a script error the Lua layer caught itself - a thread that raised
// while the scheduler was resuming it. It takes the same road as an error the
// engine caught: the log, the console in red, and the toast.
static int l_game_luaerror(lua_State *L) {
  const char *where = luaL_checkstring(L, 1);
  const char *message = luaL_checkstring(L, 2);
  CLuaVM::ReportError(where, message);
  return 0;
}

void OpenGameAPI(lua_State *L) {
  static const luaL_Reg vehicle[] = {{"__gc", l_veh_gc},
                                     {"name", l_veh_name},
                                     {"model", l_veh_model},
                                     {"getPosition", l_veh_pos},
                                     {"setPosition", l_veh_setpos},
                                     {"getHeading", l_veh_heading},
                                     {"setHeading", l_veh_setheading},
                                     {"getHealth", l_veh_health},
                                     {"setHealth", l_veh_sethealth},
                                     {"getSpeed", l_veh_speed},
                                     {"getUp", l_veh_up},
                                     {"getTurnSpeed", l_veh_turnspeed},
                                     {"setColour", l_veh_setcolour},
                                     {"getColour", l_veh_colour},
                                     {"setLocked", l_veh_setlocked},
                                     {"isLocked", l_veh_locked},
                                     {"setEngineOn", l_veh_setengine},
                                     {"isEngineOn", l_veh_engine},
                                     {"kind", l_veh_kind},
                                     {"driver", l_veh_driver},
                                     {nil, nil}};
  luaL_newmetatable(L, LUA_VEHICLE);
  lua_newtable(L);
  luaL_setfuncs(L, vehicle, 0);
  lua_setfield(L, -2, "__index");
  lua_pop(L, 1);

  static const luaL_Reg ped[] = {{"__gc", l_ped_gc},
                                 {"getPosition", l_ped_pos},
                                 {"setPosition", l_ped_setpos},
                                 {"getHeading", l_ped_heading},
                                 {"setHeading", l_ped_setheading},
                                 {"setRotation", l_ped_setrotation},
                                 {"setDead", l_ped_setdead},
                                 {"setDie", l_ped_setdie},
                                 {"getHealth", l_ped_health},
                                 {"setHealth", l_ped_sethealth},
                                 {"getArmour", l_ped_armour},
                                 {"setArmour", l_ped_setarmour},
                                 {"getVehicle", l_ped_vehicle},
                                 {"isInVehicle", l_ped_invehicle},
                                 {"enterVehicle", l_ped_entervehicle},
                                 {"leaveVehicle", l_ped_leavevehicle},
                                 {"setWanted", l_ped_wanted},
                                 {nil, nil}};
  luaL_newmetatable(L, LUA_PED);
  lua_newtable(L);
  luaL_setfuncs(L, ped, 0);
  lua_setfield(L, -2, "__index");
  lua_pop(L, 1);

  static const luaL_Reg object[] = {{"__gc", l_obj_gc},
                                    {"getPosition", l_obj_pos},
                                    {"setPosition", l_obj_setpos},
                                    {"getHeading", l_obj_heading},
                                    {"setHeading", l_obj_setheading},
                                    {"setVelocity", l_obj_setvelocity},
                                    {"setCollision", l_obj_setcollision},
                                    {"isVisible", l_obj_visible},
                                    {"setVisible", l_obj_setvisible},
                                    {"hasBeenDamaged", l_obj_damaged},
                                    {nil, nil}};
  luaL_newmetatable(L, LUA_OBJECT);
  lua_newtable(L);
  luaL_setfuncs(L, object, 0);
  lua_setfield(L, -2, "__index");
  lua_pop(L, 1);

  lua_newtable(L); // Game
#define REG(name, func)                                                        \
  do {                                                                         \
    lua_pushcfunction(L, func);                                                \
    lua_setfield(L, -2, name);                                                 \
  } while (0)
  REG("player", l_game_player);
  REG("createVehicle", l_game_createvehicle);
  REG("vehicle", l_game_vehicle);
  REG("handle", l_game_handle);
  REG("ped", l_game_ped);
  REG("object", l_game_object);
  REG("getClock", l_game_clock);
  REG("setClock", l_game_setclock);
  REG("weather", l_game_weather);
  REG("modelId", l_game_modelid);
  REG("modelName", l_game_modelname);
  REG("randomInt", l_game_randomint);
  REG("randomFloat", l_game_randomfloat);
  REG("randomIntInRange", l_game_randomintinrange);
  REG("generateRandomIntInRange", l_game_randomintinrange);
  REG("timer", l_game_timer);
  REG("timeStep", l_game_timestep);
  REG("atanOfXY", l_game_atanofxy);
  REG("setDebugDraw", l_game_setdebugdraw);
  REG("luaError", l_game_luaerror);
  REG("eval", l_game_eval);
  REG("clearConsole", l_game_clearconsole);
  REG("reloadScripts", l_game_reloadscripts);
  REG("scripts", l_game_scripts);
  REG("sources", l_game_sources);
  REG("stories", l_game_stories);
  REG("startStory", l_game_startstory);
  REG("selectedStory", l_game_selectedstory);

  lua_newtable(L); // Script
  lua_pushcfunction(L, l_script_start);
  lua_setfield(L, -2, "start");
  lua_pushcfunction(L, l_script_startmission);
  lua_setfield(L, -2, "startMission");
  lua_setglobal(L, "script");

  // the rest of Script (spheres, clearSpace) adds to that table
  OpenScriptAPI(L);

  lua_newtable(L); // Game.world
  lua_pushcfunction(L, l_world_groundz);
  lua_setfield(L, -2, "groundZ");
  lua_pushcfunction(L, l_world_switchroads);
  lua_setfield(L, -2, "switchRoads");
  lua_setfield(L, -2, "world");

  lua_newtable(L); // Game.streaming
  lua_pushcfunction(L, l_stream_request);
  lua_setfield(L, -2, "request");
  lua_pushcfunction(L, l_stream_load);
  lua_setfield(L, -2, "loadAll");
  lua_pushcfunction(L, l_stream_loaded);
  lua_setfield(L, -2, "isLoaded");
  lua_setfield(L, -2, "streaming");
#undef REG

  lua_setglobal(L, "game");

  lua_newtable(L); // Input
  lua_pushcfunction(L, l_input_isbuttonpressed);
  lua_setfield(L, -2, "isButtonPressed");
  lua_pushcfunction(L, l_input_getpadstate);
  lua_setfield(L, -2, "getPadState");
  lua_pushcfunction(L, l_input_haspadinhands);
  lua_setfield(L, -2, "hasPadInHands");
  lua_pushcfunction(L, l_input_ispressinghorn);
  lua_setfield(L, -2, "isPressingHorn");
  lua_pushcfunction(L, l_input_applybrakes);
  lua_setfield(L, -2, "applyBrakes");
  lua_pushcfunction(L, l_input_isaffectedbycontroller);
  lua_setfield(L, -2, "isAffectedByController");
  lua_setglobal(L, "input");

  // The model table the compatibility layer reads: the base game's numbers, as
  // names (scripts/core/cmd.lua). Everything the engine makes takes a name, so
  // this is the only place a script's model number becomes one.
  OpenModelsAPI(L);

  // the engine modules, which is what the opcodes are made of
  OpenRadarAPI(L);
  OpenMessagesAPI(L);
  OpenStatsAPI(L);
  OpenClockAPI(L);
  OpenStreamingAPI(L);
  OpenPlayerAPI(L);
  OpenPickupsAPI(L);
  OpenObjectsAPI(L);
  OpenVehiclesAPI(L);
  OpenPedsAPI(L);
  OpenAudioAPI(L);
  OpenMissionsAPI(L);
  OpenPlaybackAPI(L);
  OpenSaveAPI(L);

  // The engine methods the command bodies became (peds.setWaitState,
  // vehicles.setCruiseSpeed, ...). Cmd.NAME is Lua (scripts/core/cmd.lua)
  // and its wrappers call these.
  OpenCmdExports(L);

  // The engine state a save keeps (LuaEngineState.cpp). It adds to the modules
  // above, so it runs last.
  OpenEngineStateAPI(L);
}
