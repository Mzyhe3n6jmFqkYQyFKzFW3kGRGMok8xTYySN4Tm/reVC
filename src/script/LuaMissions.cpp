#include "common.h"

#include "LuaVM.h"
#include "Script.h"
#include "ScriptThreads.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Missions: what the script layer knows about the one mission that may be
// running, as Lua.
//
//   missions.running()        -- the mission thread's name, or nil
//   missions.declareFlag(slot)-- the slot the byte code's "on a mission" flag is
//   missions.onMission()      -- whether that flag is set, what the engine asks
//   missions.endEngine()      -- the engine's half of the mission teardown
//
// The entity list is scripts/core/missions.lua, on top of this table: the
// engine tells it what appeared and what was released through
// LuaMissionEntity, and the created-but-not-yet-released list is the script
// layer's.
//
// MISSION_HAS_FINISHED and DECLARE_MISSION_FLAG were opcodes; a converted
// script still calls them through cmd, and the conversion no longer has to put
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
l_missions_endengine(lua_State *L)
{
	// MISSION_HAS_FINISHED's engine half: density, camera, weather, the wanted
	// level, the hud, and the cleanup list going empty. A script that is not a
	// mission has nothing to end.
	if(CScriptThreads::CurrentIsMission())
		CTheScripts::MissionCleanUp.EndEngine();
	return 0;
}

void
LuaMissionEntity(int32 handle, uint8 type, bool added)
{
	lua_State *L = CLuaVM::State();
	if(L == nil)
		return;

	const char *kind;
	switch(type){
	case CLEANUP_CAR: kind = "vehicle"; break;
	case CLEANUP_CHAR: kind = "ped"; break;
	case CLEANUP_OBJECT: kind = "object"; break;
	default: return;
	}

	lua_getglobal(L, "missions");
	if(!lua_istable(L, -1)){
		lua_pop(L, 1);
		return;
	}
	lua_getfield(L, -1, added ? "track" : "untrack");
	lua_remove(L, -2);
	if(!lua_isfunction(L, -1)){
		lua_pop(L, 1);
		return;
	}
	lua_pushinteger(L, handle);
	lua_pushstring(L, kind);
	if(lua_pcall(L, 2, 0, 0) != LUA_OK){
		debug("scripts: missions.%s: %s\n", added ? "track" : "untrack", lua_tostring(L, -1));
		lua_pop(L, 1);
	}
}

void
OpenMissionsAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "running",		l_missions_running },
		{ "declareFlag",	l_missions_declareflag },
		{ "onMission",		l_missions_onmission },
		{ "setFlag",		l_missions_setflag },
		{ "endEngine",		l_missions_endengine },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "missions");
}
