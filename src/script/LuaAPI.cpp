#include "common.h"

#include "LuaVM.h"
#include "ScriptThreads.h"
#include "ScriptManager.h"
#include "luaconsole.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Ped.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Streaming.h"
#include "Vehicle.h"
#include "Automobile.h"
#include "Bike.h"
#include "Boat.h"
#include "Clock.h"
#include "Weather.h"
#include "World.h"
#include "Wanted.h"
#include "General.h"
#include "Timer.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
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

#define LUA_VEHICLE	"GTA.Vehicle"
#define LUA_PED		"GTA.Ped"
#define LUA_OBJECT	"GTA.Object"

static void
PushVector(lua_State *L, const CVector &v)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
	lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
	lua_pushnumber(L, v.z); lua_setfield(L, -2, "z");
}

static CVector
CheckVector(lua_State *L, int index)
{
	if(lua_istable(L, index)){
		lua_getfield(L, index, "x"); float x = (float)lua_tonumber(L, -1); lua_pop(L, 1);
		lua_getfield(L, index, "y"); float y = (float)lua_tonumber(L, -1); lua_pop(L, 1);
		lua_getfield(L, index, "z"); float z = (float)lua_tonumber(L, -1); lua_pop(L, 1);
		return CVector(x, y, z);
	}
	float x = (float)luaL_checknumber(L, index);
	float y = (float)luaL_checknumber(L, index + 1);
	float z = (float)luaL_checknumber(L, index + 2);
	return CVector(x, y, z);
}

// ---------------------------------------------------------------- vehicles

// What a script holds: a handle, not a pointer. The pools reuse slots, so the
// handle is resolved through the pool on every call and a script that kept an
// object from before it was deleted gets a normal Lua error.
struct LuaHandle
{
	int32 handle;
};

static void
PushVehicle(lua_State *L, CVehicle *veh)
{
	LuaHandle *h = (LuaHandle*)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
	h->handle = CPools::GetVehiclePool()->GetIndex(veh);
	luaL_setmetatable(L, LUA_VEHICLE);
}

static void
PushPed(lua_State *L, CPed *ped)
{
	LuaHandle *h = (LuaHandle*)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
	h->handle = CPools::GetPedPool()->GetIndex(ped);
	luaL_setmetatable(L, LUA_PED);
}

static CVehicle *
ToVehicle(lua_State *L, int index)
{
	LuaHandle *h = (LuaHandle*)luaL_checkudata(L, index, LUA_VEHICLE);
	CVehicle *veh = CPools::GetVehiclePool()->GetSlot(h->handle >> 8);
	if(veh == nil || CPools::GetVehiclePool()->GetIndex(veh) != h->handle)
		luaL_error(L, "vehicle handle %d is gone", h->handle);
	return veh;
}

static int
l_veh_gc(lua_State *L) { (void)L; return 0; }

static int
l_veh_name(lua_State *L)
{
	lua_pushstring(L, CModelInfo::GetModelInfo(ToVehicle(L, 1)->GetModelIndex())->GetModelName());
	return 1;
}

static int
l_veh_model(lua_State *L)
{
	lua_pushinteger(L, ToVehicle(L, 1)->GetModelIndex());
	return 1;
}

static int
l_veh_pos(lua_State *L)
{
	PushVector(L, ToVehicle(L, 1)->GetPosition());
	return 1;
}

static int
l_veh_setpos(lua_State *L)
{
	CVehicle *veh = ToVehicle(L, 1);
	veh->SetPosition(CheckVector(L, 2));
	return 0;
}

static int
l_veh_heading(lua_State *L)
{
	lua_pushnumber(L, ToVehicle(L, 1)->GetForward().Heading());
	return 1;
}

static int
l_veh_setheading(lua_State *L)
{
	ToVehicle(L, 1)->SetHeading((float)luaL_checknumber(L, 2));
	return 0;
}

static int
l_veh_health(lua_State *L)
{
	lua_pushnumber(L, ToVehicle(L, 1)->m_fHealth);
	return 1;
}

static int
l_veh_sethealth(lua_State *L)
{
	ToVehicle(L, 1)->m_fHealth = (float)luaL_checknumber(L, 2);
	return 0;
}

static int
l_veh_speed(lua_State *L)
{
	PushVector(L, ToVehicle(L, 1)->GetMoveSpeed());
	return 1;
}

// The way the car is pointing, up: the checks a script puts on a car (a
// converted mission's upside-down check) are about the car's own frame, and
// this is the part of it that says it is on its roof.
static int
l_veh_up(lua_State *L)
{
	PushVector(L, ToVehicle(L, 1)->GetUp());
	return 1;
}

// How fast the car is turning, as a vector: the same check wants the car to be
// still, and a car spinning on its roof is not.
static int
l_veh_turnspeed(lua_State *L)
{
	PushVector(L, ToVehicle(L, 1)->GetTurnSpeed());
	return 1;
}

static int
l_veh_setcolour(lua_State *L)
{
	CVehicle *veh = ToVehicle(L, 1);
	veh->m_currentColour1 = (uint8)luaL_checkinteger(L, 2);
	veh->m_currentColour2 = (uint8)luaL_optinteger(L, 3, veh->m_currentColour1);
	return 0;
}

static int
l_veh_colour(lua_State *L)
{
	CVehicle *veh = ToVehicle(L, 1);
	lua_pushinteger(L, veh->m_currentColour1);
	lua_pushinteger(L, veh->m_currentColour2);
	return 2;
}

static int
l_veh_setlocked(lua_State *L)
{
	ToVehicle(L, 1)->bIsLocked = lua_toboolean(L, 2) != 0;
	return 0;
}

static int
l_veh_locked(lua_State *L)
{
	lua_pushboolean(L, ToVehicle(L, 1)->bIsLocked != 0);
	return 1;
}

static int
l_veh_setengine(lua_State *L)
{
	ToVehicle(L, 1)->bEngineOn = lua_toboolean(L, 2) != 0;
	return 0;
}

static int
l_veh_engine(lua_State *L)
{
	lua_pushboolean(L, ToVehicle(L, 1)->bEngineOn != 0);
	return 1;
}

static int
l_veh_kind(lua_State *L)
{
	CVehicle *veh = ToVehicle(L, 1);
	const char *kind = "car";
	if(veh->IsBoat()) kind = "boat";
	else if(veh->IsBike()) kind = "bike";
	lua_pushstring(L, kind);
	return 1;
}

static int
l_veh_driver(lua_State *L)
{
	CVehicle *veh = ToVehicle(L, 1);
	if(veh->pDriver == nil){
		lua_pushnil(L);
		return 1;
	}
	PushPed(L, veh->pDriver);
	return 1;
}

// --------------------------------------------------------------------- peds

static CPed *
ToPed(lua_State *L, int index)
{
	LuaHandle *h = (LuaHandle*)luaL_checkudata(L, index, LUA_PED);
	CPed *ped = CPools::GetPedPool()->GetSlot(h->handle >> 8);
	if(ped == nil || CPools::GetPedPool()->GetIndex(ped) != h->handle)
		luaL_error(L, "ped handle %d is gone", h->handle);
	return ped;
}

static int l_ped_gc(lua_State *L) { (void)L; return 0; }

static int
l_ped_pos(lua_State *L)
{
	PushVector(L, ToPed(L, 1)->GetPosition());
	return 1;
}

static int
l_ped_setpos(lua_State *L)
{
	ToPed(L, 1)->Teleport(CheckVector(L, 2));
	return 0;
}

static int
l_ped_heading(lua_State *L)
{
	lua_pushnumber(L, ToPed(L, 1)->GetForward().Heading());
	return 1;
}

static int
l_ped_setheading(lua_State *L)
{
	ToPed(L, 1)->SetHeading((float)luaL_checknumber(L, 2));
	return 0;
}

static int
l_ped_health(lua_State *L)
{
	lua_pushnumber(L, ToPed(L, 1)->m_fHealth);
	return 1;
}

static int
l_ped_sethealth(lua_State *L)
{
	CPed *ped = ToPed(L, 1);
	ped->m_fHealth = (float)luaL_checknumber(L, 2);
	return 0;
}

static int
l_ped_armour(lua_State *L)
{
	lua_pushnumber(L, ToPed(L, 1)->m_fArmour);
	return 1;
}

static int
l_ped_setarmour(lua_State *L)
{
	ToPed(L, 1)->m_fArmour = (float)luaL_checknumber(L, 2);
	return 0;
}

static int
l_ped_vehicle(lua_State *L)
{
	CPed *ped = ToPed(L, 1);
	if(ped->m_pMyVehicle == nil || !ped->bInVehicle){
		lua_pushnil(L);
		return 1;
	}
	PushVehicle(L, ped->m_pMyVehicle);
	return 1;
}

static int
l_ped_invehicle(lua_State *L)
{
	lua_pushboolean(L, ToPed(L, 1)->bInVehicle != 0);
	return 1;
}

static int
l_ped_entervehicle(lua_State *L)
{
	CPed *ped = ToPed(L, 1);
	CVehicle *veh = ToVehicle(L, 2);
	ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, veh);
	ped->WarpPedIntoCar(veh);
	return 0;
}

static int
l_ped_leavevehicle(lua_State *L)
{
	CPed *ped = ToPed(L, 1);
	if(ped->bInVehicle && ped->m_pMyVehicle){
		ped->SetObjective(OBJECTIVE_LEAVE_CAR, ped->m_pMyVehicle);
		ped->SetPedState(PED_EXIT_CAR);
	}
	return 0;
}

static int
l_ped_wanted(lua_State *L)
{
	CPed *ped = ToPed(L, 1);
	if(ped->IsPlayer() && ((CPlayerPed*)ped)->m_pWanted)
		((CPlayerPed*)ped)->m_pWanted->SetWantedLevel((int)luaL_checkinteger(L, 2));
	return 0;
}

// -------------------------------------------------------------------- world

static int
l_world_groundz(lua_State *L)
{
	lua_pushnumber(L, CWorld::FindGroundZForCoord((float)luaL_checknumber(L, 1),
	                                             (float)luaL_checknumber(L, 2)));
	return 1;
}

// ---------------------------------------------------------------- streaming

static int
l_stream_request(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	int id = -1;
	if(CModelInfo::GetModelInfo(name, &id) == nil)
		return luaL_error(L, "no model called %s", name);
	CStreaming::RequestModel(id, STREAMFLAGS_DONT_REMOVE);
	lua_pushinteger(L, id);
	return 1;
}

static int
l_stream_load(lua_State *L)
{
	CStreaming::LoadAllRequestedModels(false);
	return 0;
}

static int
l_stream_loaded(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	int id = -1;
	if(CModelInfo::GetModelInfo(name, &id) == nil){
		lua_pushboolean(L, 0);
		return 1;
	}
	lua_pushboolean(L, CStreaming::HasModelLoaded(id));
	return 1;
}

// --------------------------------------------------------------------- game

static int
l_game_player(lua_State *L)
{
	CPed *ped = FindPlayerPed();
	if(ped == nil){ lua_pushnil(L); return 1; }
	PushPed(L, ped);
	return 1;
}

// Creates a vehicle from a model name, in the world, and returns its handle.
static int
l_game_createvehicle(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	int id = -1;
	if(CModelInfo::GetModelInfo(name, &id) == nil)
		return luaL_error(L, "no model called %s", name);

	CStreaming::RequestModel(id, STREAMFLAGS_DONT_REMOVE);
	CStreaming::LoadAllRequestedModels(false);
	if(!CStreaming::HasModelLoaded(id))
		return luaL_error(L, "%s did not load", name);

	CVehicle *veh;
	if(CModelInfo::IsBoatModel(id))
		veh = new CBoat(id, MISSION_VEHICLE);
	else if(CModelInfo::IsBikeModel(id)){
		veh = new CBike(id, MISSION_VEHICLE);
		((CBike*)veh)->bIsStanding = true;
	}else
		veh = new CAutomobile(id, MISSION_VEHICLE);

	veh->SetPosition(CheckVector(L, 2));
	if(lua_istable(L, 2)){
		if(lua_gettop(L) >= 3)
			veh->SetHeading((float)luaL_checknumber(L, 3));
	}else if(lua_gettop(L) >= 5)
		veh->SetHeading((float)luaL_checknumber(L, 5));
	veh->SetStatus(STATUS_ABANDONED);
	CWorld::Add(veh);

	PushVehicle(L, veh);
	return 1;
}

// The handle of an object: the number the script opcodes and a converted
// script pass around. It is not the pool slot, it is what GetIndex gives, which
// is what the object API packs into its userdata.
static int
l_game_handle(lua_State *L)
{
	if(luaL_testudata(L, 1, LUA_VEHICLE) != nil){
		lua_pushinteger(L, CPools::GetVehiclePool()->GetIndex(ToVehicle(L, 1)));
		return 1;
	}
	if(luaL_testudata(L, 1, LUA_PED) != nil){
		lua_pushinteger(L, CPools::GetPedPool()->GetIndex(ToPed(L, 1)));
		return 1;
	}
	lua_pushnil(L);
	return 1;
}

static int
l_game_vehicle(lua_State *L)
{
	LuaHandle *h = (LuaHandle*)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
	h->handle = (int32)luaL_checkinteger(L, 1);
	luaL_setmetatable(L, LUA_VEHICLE);
	return 1;
}

static int
l_game_ped(lua_State *L)
{
	LuaHandle *h = (LuaHandle*)lua_newuserdatauv(L, sizeof(LuaHandle), 0);
	h->handle = (int32)luaL_checkinteger(L, 1);
	luaL_setmetatable(L, LUA_PED);
	return 1;
}

static int
l_game_clock(lua_State *L)
{
	lua_pushinteger(L, CClock::GetHours());
	lua_pushinteger(L, CClock::GetMinutes());
	return 2;
}

static int
l_game_setclock(lua_State *L)
{
	CClock::SetGameClock((uint8)luaL_checkinteger(L, 1), (uint8)luaL_optinteger(L, 2, 0));
	return 0;
}

static int
l_game_weather(lua_State *L)
{
	if(lua_gettop(L) == 0){
		lua_pushinteger(L, CWeather::NewWeatherType);
		return 1;
	}
	CWeather::ForceWeatherNow((int16)luaL_checkinteger(L, 1));
	return 0;
}

static int
l_game_modelid(lua_State *L)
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
l_game_modelname(lua_State *L)
{
	CBaseModelInfo *mi = CModelInfo::GetModelInfo((int32)luaL_checkinteger(L, 1));
	if(mi == nil) lua_pushnil(L); else lua_pushstring(L, mi->GetModelName());
	return 1;
}

// The game's own random numbers, so a converted script draws from the same
// stream the byte code did.
static int
l_game_randomint(lua_State *L)
{
	lua_pushinteger(L, CGeneral::GetRandomNumber());
	return 1;
}

static int
l_game_randomfloat(lua_State *L)
{
	CGeneral::GetRandomNumber();
	CGeneral::GetRandomNumber();
	CGeneral::GetRandomNumber();	/* To make it EXTRA random! */
	lua_pushnumber(L, CGeneral::GetRandomNumberInRange(0.0f, 1.0f));
	return 1;
}

// How long the last frame took, in seconds: what the timed arithmetic opcodes
// add or subtract each frame.
static int
l_game_timestep(lua_State *L)
{
	lua_pushnumber(L, CTimer::GetTimeStep());
	return 1;
}


// Script.start("missions/x.lua"): another Lua script, run as its own thread.
// This is what a converted START_NEW_SCRIPT turns into. Script.startMission is
// the mission form (LAUNCH_MISSION and the mission table): what it creates is
// cleaned up when the mission ends.
static int
StartScript(lua_State *L, bool mission)
{
	const char *path = luaL_checkstring(L, 1);
	char name[64];
	snprintf(name, sizeof(name), "lua:%s", path);
	// the thread name is what Stop and the dump use; the path is what runs
	// queued, not run here: a script that starts a script should not run the
	// new one inside its own command, the way START_NEW_SCRIPT did not
	lua_pushboolean(L, CScriptThreads::Start(name, path, false, mission));
	return 1;
}

static int
l_script_start(lua_State *L)
{
	return StartScript(L, false);
}

static int
l_script_startmission(lua_State *L)
{
	return StartScript(L, true);
}

static int
l_game_eval(lua_State *L)
{
	size_t length;
	const char *code = luaL_checklstring(L, 1, &length);
	int base = lua_gettop(L);

	// an expression first, so `1+2` shows 3
	char expression[1024];
	snprintf(expression, sizeof(expression), "return %s", code);
	int status = luaL_loadbuffer(L, expression, strlen(expression), "eval");
	if(status != LUA_OK){
		lua_pop(L, 1);
		status = luaL_loadbuffer(L, code, length, "eval");
	}
	if(status == LUA_OK)
		status = lua_pcall(L, 0, LUA_MULTRET, 0);
	if(status != LUA_OK){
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
	for(int i = 1; i <= results; i++){
		size_t len;
		const char *text = luaL_tolstring(L, base + i, &len);
		size_t room = sizeof(out) - used - 2;
		if(len > room)
			len = room;
		if(i > 1 && used + 1 < sizeof(out))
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

static int
l_game_clearconsole(lua_State *L)
{
	(void)L;
	CLuaConsole::Clear();
	return 0;
}

static int
l_game_reloadscripts(lua_State *L)
{
	(void)L;
	CScriptManager::ReloadAll();
	return 0;
}

static int
l_game_scripts(lua_State *L)
{
	int32 count = CScriptManager::Count();
	lua_createtable(L, count, 0);
	for(int32 i = 0; i < count; i++){
		lua_createtable(L, 0, 3);
		lua_pushstring(L, CScriptManager::NameAt(i)); lua_setfield(L, -2, "name");
		lua_pushstring(L, CScriptManager::PathAt(i)); lua_setfield(L, -2, "path");
		lua_pushstring(L, CScriptManager::KindAt(i)); lua_setfield(L, -2, "kind");
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}

static int
l_game_stories(lua_State *L)
{
	int32 count = CScriptManager::StoryCount();
	lua_createtable(L, count, 0);
	for(int32 i = 0; i < count; i++){
		lua_createtable(L, 0, 2);
		lua_pushstring(L, CScriptManager::StoryNameAt(i)); lua_setfield(L, -2, "name");
		lua_pushstring(L, CScriptManager::StoryTitleAt(i)); lua_setfield(L, -2, "title");
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}

static int
l_game_startstory(lua_State *L)
{
	const char *name = luaL_checkstring(L, 1);
	lua_pushboolean(L, CScriptManager::StartStory(name));
	return 1;
}

static int
l_game_selectedstory(lua_State *L)
{
	lua_pushstring(L, CScriptManager::SelectedStory());
	return 1;
}

void
OpenGameAPI(lua_State *L)
{
	static const luaL_Reg vehicle[] = {
		{ "__gc",		l_veh_gc },
		{ "name",		l_veh_name },
		{ "model",		l_veh_model },
		{ "getPosition",	l_veh_pos },
		{ "setPosition",	l_veh_setpos },
		{ "getHeading",		l_veh_heading },
		{ "setHeading",		l_veh_setheading },
		{ "getHealth",		l_veh_health },
		{ "setHealth",		l_veh_sethealth },
		{ "getSpeed",		l_veh_speed },
		{ "getUp",		l_veh_up },
		{ "getTurnSpeed",	l_veh_turnspeed },
		{ "setColour",		l_veh_setcolour },
		{ "getColour",		l_veh_colour },
		{ "setLocked",		l_veh_setlocked },
		{ "isLocked",		l_veh_locked },
		{ "setEngineOn",	l_veh_setengine },
		{ "isEngineOn",		l_veh_engine },
		{ "kind",		l_veh_kind },
		{ "driver",		l_veh_driver },
		{ nil, nil }
	};
	luaL_newmetatable(L, LUA_VEHICLE);
	lua_newtable(L);
	luaL_setfuncs(L, vehicle, 0);
	lua_setfield(L, -2, "__index");
	lua_pop(L, 1);

	static const luaL_Reg ped[] = {
		{ "__gc",		l_ped_gc },
		{ "getPosition",	l_ped_pos },
		{ "setPosition",	l_ped_setpos },
		{ "getHeading",		l_ped_heading },
		{ "setHeading",		l_ped_setheading },
		{ "getHealth",		l_ped_health },
		{ "setHealth",		l_ped_sethealth },
		{ "getArmour",		l_ped_armour },
		{ "setArmour",		l_ped_setarmour },
		{ "getVehicle",		l_ped_vehicle },
		{ "isInVehicle",	l_ped_invehicle },
		{ "enterVehicle",	l_ped_entervehicle },
		{ "leaveVehicle",	l_ped_leavevehicle },
		{ "setWanted",		l_ped_wanted },
		{ nil, nil }
	};
	luaL_newmetatable(L, LUA_PED);
	lua_newtable(L);
	luaL_setfuncs(L, ped, 0);
	lua_setfield(L, -2, "__index");
	lua_pop(L, 1);

	lua_newtable(L);	// Game
	#define REG(name, func) do { lua_pushcfunction(L, func); lua_setfield(L, -2, name); } while(0)
	REG("player",			l_game_player);
	REG("createVehicle",		l_game_createvehicle);
	REG("vehicle",			l_game_vehicle);
	REG("handle",			l_game_handle);
	REG("ped",			l_game_ped);
	REG("getClock",			l_game_clock);
	REG("setClock",			l_game_setclock);
	REG("weather",			l_game_weather);
	REG("modelId",			l_game_modelid);
	REG("modelName",		l_game_modelname);
	REG("randomInt",		l_game_randomint);
	REG("randomFloat",		l_game_randomfloat);
	REG("timeStep",			l_game_timestep);
	REG("eval",			l_game_eval);
	REG("clearConsole",		l_game_clearconsole);
	REG("reloadScripts",		l_game_reloadscripts);
	REG("scripts",			l_game_scripts);
	REG("stories",			l_game_stories);
	REG("startStory",		l_game_startstory);
	REG("selectedStory",		l_game_selectedstory);

	lua_newtable(L);	// Script
	lua_pushcfunction(L, l_script_start); lua_setfield(L, -2, "start");
	lua_pushcfunction(L, l_script_startmission); lua_setfield(L, -2, "startMission");
	lua_setglobal(L, "script");

	// the rest of Script (spheres, clearSpace) adds to that table
	OpenScriptAPI(L);

	lua_newtable(L);	// Game.world
	lua_pushcfunction(L, l_world_groundz); lua_setfield(L, -2, "groundZ");
	lua_setfield(L, -2, "world");

	lua_newtable(L);	// Game.streaming
	lua_pushcfunction(L, l_stream_request); lua_setfield(L, -2, "request");
	lua_pushcfunction(L, l_stream_load); lua_setfield(L, -2, "loadAll");
	lua_pushcfunction(L, l_stream_loaded); lua_setfield(L, -2, "isLoaded");
	lua_setfield(L, -2, "streaming");
	#undef REG

	lua_setglobal(L, "game");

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

	// Cmd.NAME(...): the opcodes, for the converted scripts
	OpenOpcodeAPI(L);
}
