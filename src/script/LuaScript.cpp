#include "common.h"

#include "Pools.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "World.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Script: the pieces of the script system a script itself uses, as Lua.
//
//   local sphere = Script.addSphere(id, x, y, z, radius)
//   Script.removeSphere(sphere)
//
// A sphere is a trigger volume: the mission script watches whether something
// is inside it. The byte code identified one by the address of the next
// command; here the caller passes an id, which the converted script keeps as a
// counter, so the same sphere can be found again.

static CVector
Position(lua_State *L, int first)
{
	CVector pos;
	pos.x = (float)luaL_checknumber(L, first);
	pos.y = (float)luaL_checknumber(L, first + 1);
	pos.z = (float)luaL_checknumber(L, first + 2);
	if(pos.z <= MAP_Z_LOW_LIMIT)
		pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
	return pos;
}

static int
l_script_addsphere(lua_State *L)
{
	int32 id = (int32)luaL_checkinteger(L, 1);
	CVector pos = Position(L, 2);
	float radius = (float)luaL_checknumber(L, 5);

	lua_pushinteger(L, CTheScripts::AddScriptSphere(id, pos, radius));
	return 1;
}

static int
l_script_removesphere(lua_State *L)
{
	CTheScripts::RemoveScriptSphere((int32)luaL_checkinteger(L, 1));
	return 0;
}

static int
l_script_removeped(lua_State *L)
{
	CPed *ped = CPools::GetPedPool()->GetAt((int32)luaL_checkinteger(L, 1));
	if(ped != nil)
		CTheScripts::RemoveThisPed(ped);
	return 0;
}

static int
l_script_clearspace(lua_State *L)
{
	CVector pos;
	pos.x = (float)luaL_checknumber(L, 1);
	pos.y = (float)luaL_checknumber(L, 2);
	pos.z = (float)luaL_checknumber(L, 3);
	CTheScripts::ClearSpaceForMissionEntity(pos, nil);
	return 0;
}

// TIMERA/TIMERB: a converted script keeps them in local slots 16 and 17, and
// the serial runner used to add the frame time to them. A script waits on them
// ("until TIMERB >= 30000"), so they have to keep moving.
static int
l_script_enter(lua_State *L)
{
	// the scheduler says who is running, for the opcodes and the mission flag
	CScriptThreads::SetCurrent(luaL_checkstring(L, 1), lua_toboolean(L, 2) != 0);
	return 0;
}

static int
l_script_leave(lua_State *L)
{
	CScriptThreads::SetCurrent(nil, false);
	return 0;
}
void
OpenScriptAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "addSphere",		l_script_addsphere },
		{ "removeSphere",	l_script_removesphere },
		{ "clearSpace",		l_script_clearspace },
		{ "removePed",		l_script_removeped },
		{ "enter",		l_script_enter },
		{ "leave",		l_script_leave },
		{ nil, nil }
	};

	// Script.start already exists (LuaAPI.cpp), so this adds to that table
	lua_getglobal(L, "script");
	if(!lua_istable(L, -1)){
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setglobal(L, "script");
	}
	luaL_setfuncs(L, functions, 0);
	lua_pop(L, 1);
}
