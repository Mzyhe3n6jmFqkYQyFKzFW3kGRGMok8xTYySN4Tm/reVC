#include "common.h"

#include "LuaVM.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Ped.h"
#include "PlayerPed.h"
#include "Streaming.h"
#include "Vehicle.h"
#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "Clock.h"
#include "World.h"
#include "Camera.h"
#include "Wanted.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

// The engine side of the script API. Everything a script can reach is
// registered here, one small function per operation; the Lua layer on top
// combines them into whatever the script needs. Anything not registered is
// simply not reachable from a script.

static int
l_Log(lua_State *L)
{
	char text[512];
	size_t used = 0;
	text[0] = '\0';
	int n = lua_gettop(L);
	for(int i = 1; i <= n; i++){
		size_t len;
		const char *part = luaL_tolstring(L, i, &len);
		size_t room = sizeof(text) - used - 2;
		if(len > room)
			len = room;
		if(i > 1 && used + 1 < sizeof(text))
			text[used++] = '\t';
		memcpy(text + used, part, len);
		used += len;
		text[used] = '\0';
		lua_pop(L, 1);
	}
	debug("lua: %s\n", text);
	return 0;
}

static int
l_SetClock(lua_State *L)
{
	int h = (int)luaL_checkinteger(L, 1);
	int m = (int)luaL_optinteger(L, 2, 0);
	CClock::SetGameClock((uint8)h, (uint8)m);
	return 0;
}

static int
l_GetClock(lua_State *L)
{
	lua_pushinteger(L, CClock::GetHours());
	lua_pushinteger(L, CClock::GetMinutes());
	return 2;
}

static int
l_Player(lua_State *L)
{
	CPed *ped = FindPlayerPed();
	if(ped == nil){
		lua_pushnil(L);
		return 1;
	}
	lua_newtable(L);
	lua_pushnumber(L, ped->GetPosition().x); lua_setfield(L, -2, "x");
	lua_pushnumber(L, ped->GetPosition().y); lua_setfield(L, -2, "y");
	lua_pushnumber(L, ped->GetPosition().z); lua_setfield(L, -2, "z");
	lua_pushinteger(L, (lua_Integer)ped->m_fHealth); lua_setfield(L, -2, "health");
	lua_pushinteger(L, (lua_Integer)ped->m_fArmour); lua_setfield(L, -2, "armour");
	lua_pushboolean(L, ped->bInVehicle != 0); lua_setfield(L, -2, "inVehicle");
	return 1;
}

static int
l_Teleport(lua_State *L)
{
	CPed *ped = FindPlayerPed();
	if(ped == nil)
		return 0;
	CVector pos(
		(float)luaL_checknumber(L, 1),
		(float)luaL_checknumber(L, 2),
		(float)luaL_checknumber(L, 3));
	ped->Teleport(pos);
	return 0;
}

static int
l_Wanted(lua_State *L)
{
	CPlayerPed *ped = (CPlayerPed*)FindPlayerPed();
	if(ped != nil && ped->m_pWanted != nil)
		ped->m_pWanted->SetWantedLevel((int)luaL_checkinteger(L, 1));
	return 0;
}

// The slot the model really has. The number in the data files is not identity
// any more, so scripts ask for a model by name.
static int
l_ModelId(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	int32 slot = CModelRegistry::Find(name);
	if(slot < 0){
		int id = -1;
		if(CModelInfo::GetModelInfo(name, &id) == nil){
			lua_pushnil(L);
			return 1;
		}
		slot = id;
	}
	lua_pushinteger(L, slot);
	return 1;
}

static int
l_ModelName(lua_State *L)
{
	int32 id = (int32)luaL_checkinteger(L, 1);
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(id);
	if(mi == nil)
		lua_pushnil(L);
	else
		lua_pushstring(L, mi->GetModelName());
	return 1;
}

static int
l_SpawnVehicle(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	int32 model = CModelRegistry::Find(name);
	if(model < 0){
		int id = -1;
		if(CModelInfo::GetModelInfo(name, &id) == nil){
			lua_pushboolean(L, 0);
			return 1;
		}
		model = id;
	}

	CPed *ped = FindPlayerPed();
	if(ped == nil){
		lua_pushboolean(L, 0);
		return 1;
	}

	CStreaming::RequestModel(model, STREAMFLAGS_DONT_REMOVE);
	CStreaming::LoadAllRequestedModels(false);
	if(!CStreaming::HasModelLoaded(model)){
		lua_pushboolean(L, 0);
		return 1;
	}

	CVector pos = ped->GetPosition();
	float heading = atan2f(-ped->GetForward().x, ped->GetForward().y);

	CVehicle *veh;
	if(CModelInfo::IsBoatModel(model))
		veh = new CBoat(model, MISSION_VEHICLE);
	else if(CModelInfo::IsBikeModel(model)){
		veh = new CBike(model, MISSION_VEHICLE);
		((CBike*)veh)->bIsStanding = true;
	}else
		veh = new CAutomobile(model, MISSION_VEHICLE);

	veh->SetPosition(pos);
	veh->SetHeading(heading);
	veh->bIsLocked = false;
	CWorld::Add(veh);

	ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, veh);
	ped->WarpPedIntoCar(veh);

	lua_pushboolean(L, 1);
	return 1;
}

void
OpenGameAPI(lua_State *L)
{
	lua_newtable(L);	// Game

	#define REG(name, func) do { lua_pushcfunction(L, func); lua_setfield(L, -2, name); } while(0)
	REG("log",		l_Log);
	REG("setClock",		l_SetClock);
	REG("getClock",		l_GetClock);
	REG("player",		l_Player);
	REG("teleport",		l_Teleport);
	REG("wanted",		l_Wanted);
	REG("modelId",		l_ModelId);
	REG("modelName",	l_ModelName);
	REG("spawnVehicle",	l_SpawnVehicle);
	#undef REG

	lua_setglobal(L, "Game");
}
