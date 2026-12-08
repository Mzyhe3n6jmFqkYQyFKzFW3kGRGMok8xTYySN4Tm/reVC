#include "common.h"

#include "ModelIndices.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Object.h"
#include "Pools.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Streaming.h"
#include "World.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Objects: the things a script puts in the world that are not characters or
// vehicles, as Lua.
//
//   local handle = Objects.create(model, x, y, z, heading?)
//   Objects.remove(handle)
//   Objects.release(handle)          -- leave it to the engine's debris cleanup
//   local list = Objects.list()
//
// The model is the script's own id, so the same value CREATE_OBJECT took works
// here. The y/z placement is the opcode's: a z at or below the map floor means
// the ground, and the model's own base offset is added so it sits on it. The
// heading is for a load, which puts an object back the way it was.
//
// The object itself, once a script has one, is game.object(handle): position,
// heading, velocity, collision and visibility are its own methods, the way a
// vehicle's are.
//
// list is what a save writes: every object a script made. GAME_OBJECT is the
// map's (and the engine's temporary debris is TEMP_OBJECT), and a pickup is the
// pickup system's: those objects are MISSION_OBJECT too, but they are re-made
// with the game's own, and a copy of one made by this create would not be a
// pickup at all, so they are left out.

static int l_objects_create(lua_State *L) {
  int32 model = (int32)luaL_checkinteger(L, 1);
  int32 mi = model >= 0 ? CModelRegistry::ForScript(model)
                        : CTheScripts::UsedObjectArray[-model].index;

  CBaseModelInfo *info = CModelInfo::GetModelInfo(mi);
  if (info == nil)
    return luaL_error(L, "Objects.create: %d is not a model", model);

  // The object is built with its model (its colmodel and clump), so the model
  // has to be loaded before the constructor runs.
  CStreaming::RequestModel(mi, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE |
                                   STREAMFLAGS_SCRIPTOWNED);
  CStreaming::LoadAllRequestedModels(false);
  if (!CStreaming::HasModelLoaded(mi))
    return luaL_error(L, "Objects.create: model %d did not load", model);

  CObject *obj = new CObject(mi, false);
  obj->ObjectCreatedBy = MISSION_OBJECT;

  CVector pos;
  pos.x = (float)luaL_checknumber(L, 2);
  pos.y = (float)luaL_checknumber(L, 3);
  pos.z = (float)luaL_checknumber(L, 4);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  pos.z += obj->GetDistanceFromCentreOfMassToBaseOfModel();

  obj->SetPosition(pos);
  obj->SetOrientation(0.0f, 0.0f, 0.0f);
  if (!lua_isnoneornil(L, 5))
    obj->SetHeading((float)luaL_checknumber(L, 5));
  obj->GetMatrix().UpdateRW();
  obj->UpdateRwFrame();
  if (info->IsBuilding() && ((CSimpleModelInfo *)info)->m_isBigBuilding)
    obj->SetupBigBuilding();

  CTheScripts::ClearSpaceForMissionEntity(pos, obj);
  CWorld::Add(obj);

  int32 handle = CPools::GetObjectPool()->GetIndex(obj);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_OBJECT);

  lua_pushinteger(L, handle);
  return 1;
}

static int l_objects_remove(lua_State *L) {
  CObject *obj = CPools::GetObjectPool()->GetAt((int32)luaL_checkinteger(L, 1));
  if (obj != nil) {
    CWorld::Remove(obj);
    CWorld::RemoveReferencesToDeletedObject(obj);
    delete obj;
  }
  return 0;
}

// MARK_OBJECT_AS_NO_LONGER_NEEDED: the object stops being a mission's and
// becomes temporary debris with the engine's own long end-of-life time, so it
// is cleaned up with the rest of the debris rather than kept alive. A handle
// that is already gone releases nothing and is not an error, as the opcode had
// it, and the cleanup entry goes either way.
static int l_objects_release(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CObject *obj = handle >= 0 ? CPools::GetObjectPool()->GetAt(handle) : nil;
  CTheScripts::CleanUpThisObject(obj);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_OBJECT);
  return 0;
}

// One record per object a script made, for the save to write and put back. An
// object has no health to keep: the model's own collision and the flags around
// it are not something a script sets through these bindings.
static int l_objects_list(lua_State *L) {
  CObjectPool *pool = CPools::GetObjectPool();
  int32 count = 0;

  lua_newtable(L);
  for (int32 i = 0; i < pool->GetSize(); i++) {
    CObject *obj = pool->GetSlot(i);
    if (obj == nil || obj->ObjectCreatedBy != MISSION_OBJECT || obj->bIsPickup)
      continue;
    lua_createtable(L, 0, 6);
    lua_pushinteger(L, pool->GetIndex(obj));
    lua_setfield(L, -2, "handle");
    lua_pushinteger(L, obj->GetModelIndex());
    lua_setfield(L, -2, "model");
    lua_pushnumber(L, obj->GetPosition().x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, obj->GetPosition().y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, obj->GetPosition().z);
    lua_setfield(L, -2, "z");
    lua_pushnumber(L, obj->GetForward().Heading());
    lua_setfield(L, -2, "heading");
    lua_rawseti(L, -2, ++count);
  }
  return 1;
}

void OpenObjectsAPI(lua_State *L) {
  static const luaL_Reg functions[] = {{"create", l_objects_create},
                                       {"remove", l_objects_remove},
                                       {"release", l_objects_release},
                                       {"list", l_objects_list},
                                       {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "objects");
}
