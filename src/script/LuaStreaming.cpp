#include "common.h"

#include "Streaming.h"
#include "AnimManager.h"
#include "Script.h"
#include "Timer.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Streaming: the model and scene requests, as Lua.
//
//   Streaming.request(141)          -- a model id, or a script model id (< 0)
//   Streaming.loadAll()
//   if Streaming.isLoaded(141) then ... end
//
// The script ids come from the object table in the script (the negative ones
// name an entry in UsedObjectArray), which is why Model() resolves them here
// instead of leaving it to every caller.

static int32
Model(lua_State *L, int index)
{
	int32 model = (int32)luaL_checkinteger(L, index);
	if(model < 0)
		model = CTheScripts::UsedObjectArray[-model].index;
	return model;
}

static int
l_streaming_request(lua_State *L)
{
	CStreaming::RequestModel(Model(L, 1),
	                         STREAMFLAGS_DEPENDENCY | STREAMFLAGS_NOFADE | STREAMFLAGS_SCRIPTOWNED);
	return 0;
}

static int
l_streaming_isloaded(lua_State *L)
{
	lua_pushboolean(L, CStreaming::HasModelLoaded(Model(L, 1)));
	return 1;
}

static int
l_streaming_release(lua_State *L)
{
	CStreaming::SetMissionDoesntRequireModel(Model(L, 1));
	return 0;
}

static int
l_streaming_loadall(lua_State *L)
{
	(void)L;
	CTimer::Suspend();
	CStreaming::LoadAllRequestedModels(false);
	CTimer::Resume();
	return 0;
}

static int
l_streaming_loadscene(lua_State *L)
{
	float x = (float)luaL_checknumber(L, 1);
	float y = (float)luaL_checknumber(L, 2);
	float z = (float)luaL_checknumber(L, 3);

	CTimer::Suspend();
	CStreaming::LoadScene(CVector(x, y, z));
	CTimer::Resume();
	return 0;
}

static int
l_streaming_requestanim(lua_State *L)
{
	const char *key = luaL_checkstring(L, 1);
	CStreaming::RequestAnim(CAnimManager::GetAnimationBlockIndex(key), STREAMFLAGS_SCRIPTOWNED);
	return 0;
}

static int
l_streaming_removeanim(lua_State *L)
{
	const char *key = luaL_checkstring(L, 1);
	CStreaming::RemoveAnim(CAnimManager::GetAnimationBlockIndex(key));
	return 0;
}

static int
l_streaming_areavisible(lua_State *L)
{
	int32 area = (int32)luaL_checkinteger(L, 1);
	CGame::currArea = area;
	CStreaming::RemoveBuildingsNotInArea(area);
	return 0;
}

void
OpenStreamingAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "request",		l_streaming_request },
		{ "isLoaded",		l_streaming_isloaded },
		{ "release",		l_streaming_release },
		{ "loadAll",		l_streaming_loadall },
		{ "loadScene",		l_streaming_loadscene },
		{ "requestAnim",	l_streaming_requestanim },
		{ "removeAnim",		l_streaming_removeanim },
		{ "setAreaVisible",	l_streaming_areavisible },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "streaming");
}
