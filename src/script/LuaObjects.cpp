#include "common.h"

#include "Object.h"
#include "World.h"
#include "ModelInfo.h"
#include "ModelIndices.h"
#include "Pools.h"
#include "ModelRegistry.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Streaming.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Objects: the things a script puts in the world that are not characters or
// vehicles, as Lua.
//
//   local handle = Objects.create(model, x, y, z)
//   Objects.remove(handle)
//
// The model is the script's own id, so the same value CREATE_OBJECT took works
// here. The y/z placement is the opcode's: a z at or below the map floor means
// the ground, and the model's own base offset is added so it sits on it.

static int
l_objects_create(lua_State *L)
{
	int32 model = (int32)luaL_checkinteger(L, 1);
	int32 mi = model >= 0 ? CModelRegistry::ForScript(model)
	                      : CTheScripts::UsedObjectArray[-model].index;

	CBaseModelInfo *info = CModelInfo::GetModelInfo(mi);
	if(info == nil)
		return luaL_error(L, "Objects.create: %d is not a model", model);

	// The object is built with its model (its colmodel and clump), so the model
	// has to be loaded before the constructor runs.
	CStreaming::RequestModel(mi, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE | STREAMFLAGS_SCRIPTOWNED);
	CStreaming::LoadAllRequestedModels(false);
	if(!CStreaming::HasModelLoaded(mi))
		return luaL_error(L, "Objects.create: model %d did not load", model);

	CObject *obj = new CObject(mi, false);
	obj->ObjectCreatedBy = MISSION_OBJECT;

	CVector pos;
	pos.x = (float)luaL_checknumber(L, 2);
	pos.y = (float)luaL_checknumber(L, 3);
	pos.z = (float)luaL_checknumber(L, 4);
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	pos.z += obj->GetDistanceFromCentreOfMassToBaseOfModel();

	obj->SetPosition(pos);
	obj->SetOrientation(0.0f, 0.0f, 0.0f);
	obj->GetMatrix().UpdateRW();
	obj->UpdateRwFrame();
	if(info->IsBuilding() && ((CSimpleModelInfo*)info)->m_isBigBuilding)
		obj->SetupBigBuilding();

	CTheScripts::ClearSpaceForMissionEntity(pos, obj);
	CWorld::Add(obj);

	int32 handle = CPools::GetObjectPool()->GetIndex(obj);
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_OBJECT);

	lua_pushinteger(L, handle);
	return 1;
}

static int
l_objects_remove(lua_State *L)
{
	CObject *obj = CPools::GetObjectPool()->GetAt((int32)luaL_checkinteger(L, 1));
	if(obj != nil){
		CWorld::Remove(obj);
		CWorld::RemoveReferencesToDeletedObject(obj);
		delete obj;
	}
	return 0;
}

void
OpenObjectsAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "create",	l_objects_create },
		{ "remove",	l_objects_remove },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "objects");
}
