#include "common.h"

#include "Ped.h"
#include "CopPed.h"
#include "EmergencyPed.h"
#include "CivilianPed.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Pools.h"
#include "Population.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Streaming.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Peds: creating a character by hand, as Lua.
//
//   local handle = Peds.create(pedType, model, x, y, z)
//
// The ped type decides the class (a cop, an emergency worker, a civilian), and
// the model is the script's own id. The opcode has a few special cases where a
// model means a particular kind of cop or worker; they are here as they were
// there, because the classes depend on them.

static int
l_peds_create(lua_State *L)
{
	int32 pedType = (int32)luaL_checkinteger(L, 1);
	int32 scriptModel = (int32)luaL_checkinteger(L, 2);
	int32 model = CModelRegistry::ForScript(scriptModel);
	if(CModelInfo::GetModelInfo(model) == nil)
		return luaL_error(L, "Peds.create: %d is not a model", scriptModel);
	int32 mi = model;

	if(mi == MI_COP && pedType == PEDTYPE_COP)
		model = COP_STREET;
	else if(mi == MI_SWAT && pedType == PEDTYPE_COP)
		model = COP_SWAT;
	else if(mi == MI_FBI && pedType == PEDTYPE_COP)
		model = COP_FBI;
	else if(mi == MI_ARMY && pedType == PEDTYPE_COP)
		model = COP_ARMY;
	else if(mi == MI_MEDIC && pedType == PEDTYPE_EMERGENCY)
		pedType = PEDTYPE_EMERGENCY;
	else if(mi == MI_FIREMAN && pedType == PEDTYPE_FIREMAN)
		pedType = PEDTYPE_FIREMAN;

	// The ped is built with its model (its clump), so the model has to be
	// loaded before the constructor runs.
	CStreaming::RequestModel(model, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE | STREAMFLAGS_SCRIPTOWNED);
	CStreaming::LoadAllRequestedModels(false);
	if(!CStreaming::HasModelLoaded(model))
		return luaL_error(L, "Peds.create: model %d did not load", scriptModel);

	CPed *ped;
	if(pedType == PEDTYPE_COP)
		ped = new CCopPed((eCopType)model);
	else if(pedType == PEDTYPE_EMERGENCY || pedType == PEDTYPE_FIREMAN)
		ped = new CEmergencyPed(model);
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
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	pos.z += 1.0f;

	ped->SetPosition(pos);
	ped->SetOrientation(0.0f, 0.0f, 0.0f);
	CTheScripts::ClearSpaceForMissionEntity(pos, ped);
	CWorld::Add(ped);
	ped->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);
	CPopulation::ms_nTotalMissionPeds++;

	int32 handle = CPools::GetPedPool()->GetIndex(ped);
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CHAR);

	lua_pushinteger(L, handle);
	return 1;
}

void
OpenPedsAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "create",	l_peds_create },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "peds");
}
