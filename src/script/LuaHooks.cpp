#include "common.h"

#include <string>
#include <set>
#include <vector>

#include "LuaVM.h"
#include "ScriptThreads.h"
#include "LuaHooks.h"
#include "luaconsole.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Game events, as Lua sees them:
//
//   local id = Game.on("init", function(event) ... end)
//   Game.off(id)
//   Game.emit("reload")           -- a script's own event
//
// The engine sends two, in the order they happen:
//
//   boot      the script system is up, before the world is loaded
//   init      the world is ready and the story is about to start
//
// and the core modules send these from Lua (core/mission.lua, core/save.lua):
//
//   missionStart / missionEnd   around a Lua mission's body
//   save / load                 after a save was written or read back
//
// with these from the engine as well:
//
//   storyStart  a story's first script has been loaded
//   savePoint   a script asked for the save screen (the safehouse marker)
//
// and one for each change of the player's state (CPlayerInfo::KillPlayer,
// CPlayerInfo::ArrestPlayer) and of the frontend (CMenuManager::Process):
//
//   wasted      the player has died, once per death
//   busted      the player was arrested, once per arrest
//   menuOpen    the frontend menu became active
//   menuClose   the frontend menu became inactive
//
// A hook is stored as a function, and the event starts a new script thread
// from it; the event name is the argument. A hook registered after its event
// has already happened starts at once, so a script loaded late still sees the
// start of the game instead of missing it.
//
// EmitHook is called from the game (CGame::Initialise), so it is the one place
// that has to survive a Lua state that is not up yet.

struct Hook
{
	std::string event;
	int32 reference;
	int32 id;
};

static std::vector<Hook> s_hooks;
static std::set<std::string> s_fired;
static int32 s_nextId = 1;

static void
StartHook(const Hook &hook)
{
	char name[96];
	snprintf(name, sizeof(name), "hook:%s", hook.event.c_str());
	CScriptThreads::StartFunction(name, hook.reference, hook.event.c_str());
}

static int
l_game_on(lua_State *L)
{
	const char *event = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);

	lua_pushvalue(L, 2);
	Hook hook;
	hook.event = event;
	hook.reference = luaL_ref(L, LUA_REGISTRYINDEX);
	hook.id = s_nextId++;
	s_hooks.push_back(hook);

	// an event that already happened runs now: "init" is the usual case for a
	// script that was loaded after the world was ready
	if(s_fired.count(hook.event))
		StartHook(hook);

	lua_pushinteger(L, hook.id);
	return 1;
}

static int
l_game_off(lua_State *L)
{
	int32 id = (int32)luaL_checkinteger(L, 1);
	lua_State *state = CLuaVM::State();
	for(size_t i = 0; i < s_hooks.size(); i++){
		if(s_hooks[i].id == id){
			if(state != nil)
				luaL_unref(state, LUA_REGISTRYINDEX, s_hooks[i].reference);
			s_hooks.erase(s_hooks.begin() + i);
			lua_pushboolean(L, 1);
			return 1;
		}
	}
	lua_pushboolean(L, 0);
	return 1;
}

static int
l_game_emit(lua_State *L)
{
	const char *event = luaL_checkstring(L, 1);
	EmitHook(event);
	return 0;
}

static int
l_game_fired(lua_State *L)
{
	const char *event = luaL_checkstring(L, 1);
	lua_pushboolean(L, s_fired.count(event) != 0);
	return 1;
}

void
OpenHooksAPI(lua_State *L)
{
	lua_getglobal(L, "game");
	if(!lua_istable(L, -1)){
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setglobal(L, "game");
	}
	lua_pushcfunction(L, l_game_on);	lua_setfield(L, -2, "on");
	lua_pushcfunction(L, l_game_off);	lua_setfield(L, -2, "off");
	lua_pushcfunction(L, l_game_emit);	lua_setfield(L, -2, "emit");
	lua_pushcfunction(L, l_game_fired);	lua_setfield(L, -2, "fired");
	lua_pop(L, 1);
}

void
EmitHook(const char *event)
{
	if(event == nil)
		return;

	// remember it even without a Lua state: a script that asks later gets it
	s_fired.insert(event);

	lua_State *L = CLuaVM::State();
	if(L == nil)
		return;

	// a hook may add or remove hooks while it runs, so the list is copied
	std::vector<Hook> hooks;
	for(size_t i = 0; i < s_hooks.size(); i++)
		if(s_hooks[i].event == event)
			hooks.push_back(s_hooks[i]);

	for(size_t i = 0; i < hooks.size(); i++)
		StartHook(hooks[i]);
}

void
ClearHooks(void)
{
	s_hooks.clear();
	s_fired.clear();
}
