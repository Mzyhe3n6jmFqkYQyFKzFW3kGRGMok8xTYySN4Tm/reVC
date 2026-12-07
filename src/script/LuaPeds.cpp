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
//   local handle = Peds.create(pedType, model, x, y, z, heading?, health?)
//   Peds.remove(handle)
//   local list = Peds.list()
//
// The ped type decides the class (a cop, an emergency worker, a civilian), and
// the model is the script's own id. The opcode has a few special cases where a
// model means a particular kind of cop or worker; they are here as they were
// there, because the classes depend on them. The heading and the health are
// for a load, which puts a character back the way it was.
//
// list is what a save writes: every character a script made, not the
// population. A ped that is inside a car is listed like any other: it is the
// ped's own record that is kept, and the seat it was in is not.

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

	// The ped is built with its model (its clump), so the model has to be
	// loaded before the constructor runs.
	CStreaming::RequestModel(model, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE | STREAMFLAGS_SCRIPTOWNED);
	CStreaming::LoadAllRequestedModels(false);
	if(!CStreaming::HasModelLoaded(model))
		return luaL_error(L, "Peds.create: model %d did not load", scriptModel);

	CPed *ped;
	if(pedType == PEDTYPE_COP)
		ped = new CCopPed((eCopType)model);
	// an emergency ped is told which of the two it is by its ped type, and
	// takes its model from that: a model number here built a ped with no model
	else if(pedType == PEDTYPE_EMERGENCY || pedType == PEDTYPE_FIREMAN)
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
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	pos.z += 1.0f;

	ped->SetPosition(pos);
	ped->SetOrientation(0.0f, 0.0f, 0.0f);
	if(!lua_isnoneornil(L, 6)){
		ped->SetHeading((float)luaL_checknumber(L, 6));
		ped->GetMatrix().UpdateRW();
		ped->UpdateRwFrame();
	}
	if(!lua_isnoneornil(L, 7))
		ped->m_fHealth = (float)luaL_checknumber(L, 7);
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

// The opcode's own removal: it takes the ped out of any car it was in and
// leaves the population count right, which a delete of the object would not.
static int
l_peds_remove(lua_State *L)
{
	CPed *ped = CPools::GetPedPool()->GetAt((int32)luaL_checkinteger(L, 1));
	if(ped != nil)
		CTheScripts::RemoveThisPed(ped);
	return 0;
}

// One record per character a script made, for the save to write and put back.
// The ped type is there because it is part of what the create needs: the same
// model is a different class as a civilian and as a cop.
static int
l_peds_list(lua_State *L)
{
	CPedPool *pool = CPools::GetPedPool();
	int32 count = 0;

	lua_newtable(L);
	for(int32 i = 0; i < pool->GetSize(); i++){
		CPed *ped = pool->GetSlot(i);
		// RANDOM_CHAR is the population; MISSION_CHAR is what a script created.
		// The player is a ped of the pool too and is not the save's business:
		// he is restored by the player section.
		if(ped == nil || ped->CharCreatedBy != MISSION_CHAR || ped->IsPlayer())
			continue;
		lua_createtable(L, 0, 8);
		lua_pushinteger(L, pool->GetIndex(ped));	lua_setfield(L, -2, "handle");
		lua_pushinteger(L, ped->GetModelIndex());	lua_setfield(L, -2, "model");
		lua_pushinteger(L, ped->m_nPedType);	lua_setfield(L, -2, "pedType");
		lua_pushnumber(L, ped->GetPosition().x);	lua_setfield(L, -2, "x");
		lua_pushnumber(L, ped->GetPosition().y);	lua_setfield(L, -2, "y");
		lua_pushnumber(L, ped->GetPosition().z);	lua_setfield(L, -2, "z");
		lua_pushnumber(L, ped->GetForward().Heading());	lua_setfield(L, -2, "heading");
		lua_pushnumber(L, ped->m_fHealth);	lua_setfield(L, -2, "health");
		lua_rawseti(L, -2, ++count);
	}
	return 1;
}

void
OpenPedsAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "create",	l_peds_create },
		{ "remove",	l_peds_remove },
		{ "list",	l_peds_list },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "peds");
}
