#include "common.h"

#include "CivilianPed.h"
#include "CopPed.h"
#include "EmergencyPed.h"
#include "LuaModels.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Ped.h"
#include "Pools.h"
#include "Population.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Streaming.h"
#include "WeaponInfo.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Peds: creating a character by hand, and the state a mission sets on one, as
// Lua.
//
//   local handle = Peds.create(pedType, modelName, x, y, z, heading?, health?)
//   Peds.remove(handle)
//   Peds.release(handle)              -- no longer the script's
//   if Peds.isDead(handle) then ... end
//   Peds.setObjective(handle, "killPlayerOnFoot", 0)
//   local list = Peds.list()
//
// The ped type decides the class (a cop, an emergency worker, a civilian), and
// the model is its name: a converted script's model number is turned into a
// name by scripts/core/cmd.lua before it gets here (LuaModelSlot). The opcode
// has a few special cases where a model means a particular kind of cop or
// worker; they are here as they were there, because the classes depend on them.
// The heading and the health are for a load, which puts a character back the way
// it was.
//
// The state calls are the opcode bodies: a handle that no longer names a
// character is an error everywhere except isDead, which answers true (the one
// place the byte code did). release is the other exception: the opcode's
// cleanup takes a missing pointer and does nothing.
//
// list is what a save writes: every character a script made, not the
// population. A ped that is inside a car is listed like any other: it is the
// ped's own record that is kept, and the seat it was in is not.

static int l_peds_create(lua_State *L) {
  int32 pedType = (int32)luaL_checkinteger(L, 1);
  int32 model = LuaModelSlot(L, 2, "peds.create");
  if (CModelInfo::GetModelInfo(model) == nil)
    return luaL_error(L, "Peds.create: no model is called %s",
                      lua_tostring(L, 2));
  int32 mi = model;

  if (mi == MI_COP && pedType == PEDTYPE_COP)
    model = COP_STREET;
  else if (mi == MI_SWAT && pedType == PEDTYPE_COP)
    model = COP_SWAT;
  else if (mi == MI_FBI && pedType == PEDTYPE_COP)
    model = COP_FBI;
  else if (mi == MI_ARMY && pedType == PEDTYPE_COP)
    model = COP_ARMY;

  // The ped is built with its model (its clump), so the model has to be
  // loaded before the constructor runs.
  CStreaming::RequestModel(model, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE |
                                      STREAMFLAGS_SCRIPTOWNED);
  CStreaming::LoadAllRequestedModels(false);
  if (!CStreaming::HasModelLoaded(model))
    return luaL_error(L, "Peds.create: model %s did not load",
                      lua_tostring(L, 2));

  CPed *ped;
  if (pedType == PEDTYPE_COP)
    ped = new CCopPed((eCopType)model);
  // an emergency ped is told which of the two it is by its ped type, and
  // takes its model from that: a model number here built a ped with no model
  else if (pedType == PEDTYPE_EMERGENCY || pedType == PEDTYPE_FIREMAN)
    ped = new CEmergencyPed((uint32)pedType);
  else
    ped = new CCivilianPed((ePedType)pedType, model);

  ped->CharCreatedBy = MISSION_CHAR;
  ped->bRespondsToThreats = false;
  ped->bAllowMedicsToReviveMe = false;
  ped->bIsPlayerFriend = false;

  CVector pos;
  pos.x = (float)luaL_checknumber(L, 3);
  pos.y = (float)luaL_checknumber(L, 4);
  pos.z = (float)luaL_checknumber(L, 5);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  pos.z += 1.0f;

  ped->SetPosition(pos);
  ped->SetOrientation(0.0f, 0.0f, 0.0f);
  if (!lua_isnoneornil(L, 6)) {
    ped->SetHeading((float)luaL_checknumber(L, 6));
    ped->GetMatrix().UpdateRW();
    ped->UpdateRwFrame();
  }
  if (!lua_isnoneornil(L, 7))
    ped->m_fHealth = (float)luaL_checknumber(L, 7);
  CTheScripts::ClearSpaceForMissionEntity(pos, ped);
  CWorld::Add(ped);
  ped->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);
  CPopulation::ms_nTotalMissionPeds++;

  int32 handle = CPools::GetPedPool()->GetIndex(ped);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CHAR);

  lua_pushinteger(L, handle);
  return 1;
}

// The opcode's own removal: it takes the ped out of any car it was in and
// leaves the population count right, which a delete of the object would not.
static int l_peds_remove(lua_State *L) {
  CPed *ped = CPools::GetPedPool()->GetAt((int32)luaL_checkinteger(L, 1));
  if (ped != nil)
    CTheScripts::RemoveThisPed(ped);
  return 0;
}

// The character a handle names, or a Lua error: every opcode body below
// asserted the pointer, and the assert is the error. A negative handle is not
// an index and the pool would read behind its own flags for one, so it fails
// the same way an empty slot does.
static CPed *PedAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  if (ped == nil)
    luaL_error(L, "peds: ped handle %d is gone", handle);
  return ped;
}

// IS_CHAR_DEAD: dying or dead. A handle that no longer names a character is
// dead too, which is the one place the opcode treated a gone handle as an
// answer and not an error.
static int l_peds_isdead(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  lua_pushboolean(L, ped == nil || ped->DyingOrDead());
  return 1;
}

// IS_CHAR_STOPPED: not moving at all this frame - the move state, not in the
// air and not landing, standing, and an animation that has not moved him. In a
// car it is the car's own answer.
static int l_peds_isstopped(lua_State *L) {
  lua_pushboolean(L, CTheScripts::IsPedStopped(PedAt(L, 1)));
  return 1;
}

// CLEAR_CHAR_THREAT_SEARCH: the character stops looking for things to fear. The
// flags are a bit set, and a mission that wants a character to ignore one kind
// of threat and keep another wants a setter, which is not here yet.
static int l_peds_clearthreats(lua_State *L) {
  PedAt(L, 1)->m_fearFlags = 0;
  return 0;
}

// GIVE_WEAPON_TO_CHAR: give it, and make it the one in his hand. A character in
// a car is drawn with the car's own weapon model, so the hand model he was
// given is taken away again or it would hang in the air beside the car.
static int l_peds_giveweapon(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  eWeaponType type = (eWeaponType)luaL_checkinteger(L, 2);
  uint32 ammo = (uint32)luaL_checkinteger(L, 3);
  ped->SetCurrentWeapon(ped->GiveWeapon(type, ammo));
  if (ped->bInVehicle && ped->m_pMyVehicle)
    ped->RemoveWeaponModel(
        CWeaponInfo::GetWeaponInfo(
            ped->m_weapons[ped->m_currentWeapon].m_eWeaponType)
            ->m_nModelId);
  return 0;
}

// SET_CURRENT_CHAR_WEAPON: make the type the character already carries the one
// in his hand. The opcode walked the slots and set every match, which is the
// same thing because a type has one slot; the last match wins here as there.
static int l_peds_selectweapon(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 type = (int32)luaL_checkinteger(L, 2);
  for (int i = 0; i < TOTAL_WEAPON_SLOTS; i++)
    if (ped->m_weapons[i].m_eWeaponType == type)
      ped->SetCurrentWeapon(i);
  return 0;
}

// SET_CHAR_OBJ_*: the five objectives the converted missions ask for most, by
// the name the opcode has. The target is whatever that opcode took: a
// character handle, a player slot, a coordinate the character walks or runs to,
// or the two corners of the area he goes to. Nothing sets the objective when
// the character is dying: SetObjective decides that itself.
static int l_peds_setobjective(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  const char *objective = luaL_checkstring(L, 2);

  if (strcmp(objective, "killCharOnFoot") == 0) {
    CPed *target = PedAt(L, 3);
    ped->bScriptObjectiveCompleted = false;
    ped->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, target);
    return 0;
  }
  if (strcmp(objective, "killPlayerOnFoot") == 0) {
    int32 index = (int32)luaL_checkinteger(L, 3);
    if (index < 0 || index >= NUMPLAYERS)
      return luaL_error(L, "peds.setObjective: %d is not a player slot", index);
    CPlayerPed *target = CWorld::Players[index].m_pPed;
    if (target == nil)
      return luaL_error(L, "peds.setObjective: player %d has no ped", index);
    ped->bScriptObjectiveCompleted = false;
    ped->SetObjective(OBJECTIVE_KILL_CHAR_ON_FOOT, target);
    return 0;
  }
  if (strcmp(objective, "gotoCoordOnFoot") == 0 ||
      strcmp(objective, "runToCoord") == 0) {
    CVector target;
    target.x = (float)luaL_checknumber(L, 3);
    target.y = (float)luaL_checknumber(L, 4);
    target.z = CWorld::FindGroundZForCoord(target.x, target.y);
    bool run = strcmp(objective, "runToCoord") == 0;
    ped->bScriptObjectiveCompleted = false;
    ped->SetObjective(run ? OBJECTIVE_RUN_TO_AREA : OBJECTIVE_GOTO_AREA_ON_FOOT,
                      target);
    return 0;
  }
  if (strcmp(objective, "gotoAreaOnFoot") == 0) {
    float x1 = (float)luaL_checknumber(L, 3);
    float y1 = (float)luaL_checknumber(L, 4);
    float x2 = (float)luaL_checknumber(L, 5);
    float y2 = (float)luaL_checknumber(L, 6);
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
    CVector centre;
    centre.x = (x1 + x2) / 2;
    centre.y = (y1 + y2) / 2;
    centre.z = CWorld::FindGroundZForCoord(centre.x, centre.y);
    ped->bScriptObjectiveCompleted = false;
    ped->SetObjective(OBJECTIVE_GOTO_AREA_ON_FOOT, centre);
    // the area's half-size, which the opcode's own three-argument overload
    // passed; the engine keeps it in the same field the seek distance is
    ped->m_distanceToCountSeekDone = Max(centre.x - x1, centre.y - y1);
    return 0;
  }
  return luaL_error(L, "peds.setObjective: no objective called %s", objective);
}

// SET_CHAR_OBJ_NO_OBJ: the character has nothing to do, and the answer the
// missions read (objectivePassed) starts over as false.
static int l_peds_clearobjective(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->bScriptObjectiveCompleted = false;
  ped->ClearObjective();
  return 0;
}

// IS_CHAR_OBJECTIVE_PASSED: whether the character reached what he was sent to
// do. The objective itself is not cleared by answering.
static int l_peds_objectivepassed(lua_State *L) {
  lua_pushboolean(L, PedAt(L, 1)->bScriptObjectiveCompleted);
  return 1;
}

// MARK_CHAR_AS_NO_LONGER_NEEDED: the population may keep him, drive him away
// and forget him again. A handle that is already gone releases nothing and is
// not an error, as the opcode had it, and the cleanup entry goes either way.
static int l_peds_release(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  CTheScripts::CleanUpThisPed(ped);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CHAR);
  return 0;
}

// One record per character a script made, for the save to write and put back.
// The ped type is there because it is part of what the create needs: the same
// model is a different class as a civilian and as a cop.
static int l_peds_list(lua_State *L) {
  CPedPool *pool = CPools::GetPedPool();
  int32 count = 0;

  lua_newtable(L);
  for (int32 i = 0; i < pool->GetSize(); i++) {
    CPed *ped = pool->GetSlot(i);
    // RANDOM_CHAR is the population; MISSION_CHAR is what a script created.
    // The player is a ped of the pool too and is not the save's business:
    // he is restored by the player section.
    if (ped == nil || ped->CharCreatedBy != MISSION_CHAR || ped->IsPlayer())
      continue;
    lua_createtable(L, 0, 8);
    lua_pushinteger(L, pool->GetIndex(ped));
    lua_setfield(L, -2, "handle");
    lua_pushinteger(L, ped->GetModelIndex());
    lua_setfield(L, -2, "model");
    lua_pushinteger(L, ped->m_nPedType);
    lua_setfield(L, -2, "pedType");
    lua_pushnumber(L, ped->GetPosition().x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, ped->GetPosition().y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, ped->GetPosition().z);
    lua_setfield(L, -2, "z");
    lua_pushnumber(L, ped->GetForward().Heading());
    lua_setfield(L, -2, "heading");
    lua_pushnumber(L, ped->m_fHealth);
    lua_setfield(L, -2, "health");
    lua_rawseti(L, -2, ++count);
  }
  return 1;
}

void OpenPedsAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"create", l_peds_create},
      {"remove", l_peds_remove},
      {"isDead", l_peds_isdead},
      {"isStopped", l_peds_isstopped},
      {"clearThreats", l_peds_clearthreats},
      {"giveWeapon", l_peds_giveweapon},
      {"selectWeapon", l_peds_selectweapon},
      {"setObjective", l_peds_setobjective},
      {"clearObjective", l_peds_clearobjective},
      {"objectivePassed", l_peds_objectivepassed},
      {"release", l_peds_release},
      {"list", l_peds_list},
      {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "peds");
}
