#include "common.h"

#include "Script.h"
#include "ScriptThreads.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Missions: what the script layer knows about the one mission that may be
// running, as Lua.
//
//   Missions.running()        -- the mission thread's name, or nil
//   Missions.declareFlag(slot)-- the slot the byte code's "on a mission" flag is
//   Missions.onMission()      -- whether that flag is set, what the engine asks
//   Missions.hasFinished()    -- the mission is over: remove what it created
//   Missions.entities()       -- how many entities it still has to remove
//
// MISSION_HAS_FINISHED and DECLARE_MISSION_FLAG were opcodes; a converted
// script still calls them through Cmd, and the conversion no longer has to put
// a variable slot in an argument list.

static int
l_missions_running(lua_State *L)
{
	if(!CScriptThreads::CurrentIsMission()){
		lua_pushnil(L);
		return 1;
	}
	lua_pushstring(L, CScriptThreads::Current());
	return 1;
}

static int
l_missions_declareflag(lua_State *L)
{
	int32 slot = (int32)luaL_checkinteger(L, 1);
	if(slot < 0 || slot >= (int32)CTheScripts::GetSizeOfVariableSpace())
		return luaL_error(L, "Missions.declareFlag: %d is not a variable slot", slot);
	CTheScripts::OnAMissionFlag = (uint32)slot;
	return 0;
}

static int
l_missions_onmission(lua_State *L)
{
	lua_pushboolean(L, CTheScripts::IsPlayerOnAMission());
	return 1;
}

static int
l_missions_setflag(lua_State *L)
{
	// the mission framework sets this while a mission runs, so the engine
	// (pickups, the busted audio) knows without reading the variable space
	CTheScripts::SetPlayerOnAMission(lua_toboolean(L, 1) != 0);
	return 0;
}

static int
l_missions_hasfinished(lua_State *L)
{
	// what the opcode did: the mission's entities go away when it ends, and a
	// script that is not a mission has nothing to clean up
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.Process();
	return 0;
}

static int
l_missions_entities(lua_State *L)
{
	lua_pushinteger(L, CTheScripts::MissionCleanUp.m_nCount);
	return 1;
}

void
OpenMissionsAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "running",		l_missions_running },
		{ "declareFlag",	l_missions_declareflag },
		{ "onMission",		l_missions_onmission },
		{ "setFlag",		l_missions_setflag },
		{ "hasFinished",	l_missions_hasfinished },
		{ "entities",		l_missions_entities },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "missions");
}
