#include "common.h"

#include <set>
#include <string>
#include <vector>

#include "LuaHooks.h"
#include "LuaVM.h"
#include "ScriptThreads.h"
#include "luaconsole.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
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
// A hook is stored as a function, and the event usually starts a new script
// thread from it; the event name is the argument. A hook registered after its
// event has already happened starts at once, so a script loaded late still sees
// the start of the game instead of missing it.
//
// Some events cannot wait for a thread, because the moment they report is a
// frame the game then holds still: while the frontend menu is up the game is
// paused, and script threads do not run when it is, so a menuOpen thread only
// comes back once the menu has closed. Those events are synchronous instead:
// menuOpen, menuClose and savePoint are handled by EmitSync, which calls the
// hook right there, in the engine call that emits the event (CMenuManager::
// Process, the save-screen opcode), before the game carries on. savePoint is
// the same case one step earlier -- the screen comes up after the opcode
// returns, so a hook that wants to change something about it has to run in it.
//
// The price of a synchronous hook is that it cannot wait: it is called from C,
// not inside a coroutine, so a yield is an error, which is logged with the
// event name and otherwise ignored. It also has to be quick, since the game is
// waiting for it. Everything else -- boot, init, storyStart, save, load,
// missionStart, missionEnd, wasted, busted, and any event a script emits itself
// -- keeps running as a thread, which is what lets those hooks wait and span
// frames.
//
// EmitHook is called from the game (CGame::Initialise), so it is the one place
// that has to survive a Lua state that is not up yet.

struct Hook {
  std::string event;
  int32 reference;
  int32 id;
  // The source (the game, or a mod) that registered it: a mod reload drops
  // its hooks instead of leaving a function behind that points at a name it
  // no longer runs.
  std::string source;
};

static std::vector<Hook> s_hooks;
static std::set<std::string> s_fired;
static int32 s_nextId = 1;

// The events whose hook runs inside the call that emits it, because the game
// is about to be paused or the frame it reports is over by the time a thread
// would start. See the comment at the top.
static const char *const s_syncEvents[] = {
    "menuOpen",
    "menuClose",
    "savePoint",
};

// The synchronous events being emitted right now, and how deep that nesting is.
// A hook that asks for the thing it is handling (a savePoint hook running the
// save-screen opcode again) must not come back into itself, or it would be an
// endless C recursion instead of a Lua loop the budget could stop.
static std::set<std::string> s_emitting;
static int32 s_syncDepth;
#define SYNC_DEPTH_LIMIT 8

// A broken synchronous hook is reported once per distinct message: it runs on
// every menu open, and the same line every time would bury the rest of the log.
static std::set<std::string> s_reported;

static bool IsSyncEvent(const char *event) {
  for (size_t i = 0; i < ARRAY_SIZE(s_syncEvents); i++)
    if (strcmp(s_syncEvents[i], event) == 0)
      return true;
  return false;
}

static void StartHook(const Hook &hook) {
  char name[96];
  snprintf(name, sizeof(name), "hook:%s", hook.event.c_str());
  CScriptThreads::StartFunction(name, hook.reference, hook.event.c_str(),
                                hook.source.c_str());
}

// Turns the error a synchronous hook left on the stack into one log line. The
// habitual mistake is a wait() in a hook that cannot wait, so that case says so
// instead of showing the raw coroutine error.
static void ReportSyncError(lua_State *L, const char *event) {
  const char *message = lua_tostring(L, -1);
  if (message == nil)
    message = "unknown error";

  char text[400];
  if (strstr(message, "attempt to yield") != nil)
    snprintf(text, sizeof(text), "%s: a synchronous hook cannot wait", event);
  else
    snprintf(text, sizeof(text), "%s: %s", event, message);

  if (!s_reported.insert(text).second)
    return;
  CLuaConsole::AddError("hook", text);
}

// One hook of a synchronous event, called now: the function gets the event name
// and the engine goes on with what it was doing, whatever the hook did.
static void RunSyncHook(lua_State *L, const Hook &hook) {
  lua_rawgeti(L, LUA_REGISTRYINDEX, hook.reference);
  if (!lua_isfunction(L, -1)) {
    // game.off from another hook of this event already dropped it
    lua_pop(L, 1);
    return;
  }
  lua_pushstring(L, hook.event.c_str());
  if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
    ReportSyncError(L, hook.event.c_str());
    lua_pop(L, 1);
  }
}

// Every hook of a synchronous event, in the caller's frame. The list is already
// a copy, so a hook may add or remove hooks while this runs.
static void EmitSync(lua_State *L, const char *event,
                     const std::vector<Hook> &hooks) {
  if (s_emitting.count(event)) {
    debug("hooks: %s: emitted from inside its own hook, ignored\n", event);
    return;
  }
  if (s_syncDepth >= SYNC_DEPTH_LIMIT) {
    debug("hooks: %s: too many synchronous events nested, ignored\n", event);
    return;
  }

  s_emitting.insert(event);
  s_syncDepth++;
  for (size_t i = 0; i < hooks.size(); i++)
    RunSyncHook(L, hooks[i]);
  s_syncDepth--;
  s_emitting.erase(event);
}

// A hook registered for an event that already happened: the event decides
// whether it runs now or as a thread, exactly as it would have at the time.
static void ReplayHook(const Hook &hook) {
  if (!IsSyncEvent(hook.event.c_str())) {
    StartHook(hook);
    return;
  }

  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;

  std::vector<Hook> hooks;
  hooks.push_back(hook);
  EmitSync(L, hook.event.c_str(), hooks);
}

static int l_game_on(lua_State *L) {
  const char *event = luaL_checkstring(L, 1);
  luaL_checktype(L, 2, LUA_TFUNCTION);

  // the game's own game.on carries no upvalue; a sandboxed environment gets a
  // copy that carries the source it belongs to
  const char *source = lua_tostring(L, lua_upvalueindex(1));

  lua_pushvalue(L, 2);
  Hook hook;
  hook.event = event;
  hook.reference = luaL_ref(L, LUA_REGISTRYINDEX);
  hook.id = s_nextId++;
  hook.source = source ? source : "game";
  s_hooks.push_back(hook);

  // an event that already happened runs now: "init" is the usual case for a
  // script that was loaded after the world was ready
  if (s_fired.count(hook.event))
    ReplayHook(hook);

  lua_pushinteger(L, hook.id);
  return 1;
}

static int l_game_off(lua_State *L) {
  int32 id = (int32)luaL_checkinteger(L, 1);
  lua_State *state = CLuaVM::State();
  for (size_t i = 0; i < s_hooks.size(); i++) {
    if (s_hooks[i].id == id) {
      if (state != nil)
        luaL_unref(state, LUA_REGISTRYINDEX, s_hooks[i].reference);
      s_hooks.erase(s_hooks.begin() + i);
      lua_pushboolean(L, 1);
      return 1;
    }
  }
  lua_pushboolean(L, 0);
  return 1;
}

static int l_game_emit(lua_State *L) {
  const char *event = luaL_checkstring(L, 1);
  EmitHook(event);
  return 0;
}

static int l_game_fired(lua_State *L) {
  const char *event = luaL_checkstring(L, 1);
  lua_pushboolean(L, s_fired.count(event) != 0);
  return 1;
}

void OpenHooksAPI(lua_State *L) {
  lua_getglobal(L, "game");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setglobal(L, "game");
  }
  lua_pushcfunction(L, l_game_on);
  lua_setfield(L, -2, "on");
  lua_pushcfunction(L, l_game_off);
  lua_setfield(L, -2, "off");
  lua_pushcfunction(L, l_game_emit);
  lua_setfield(L, -2, "emit");
  lua_pushcfunction(L, l_game_fired);
  lua_setfield(L, -2, "fired");
  lua_pop(L, 1);
}

void EmitHook(const char *event) {
  if (event == nil)
    return;

  // remember it even without a Lua state: a script that asks later gets it
  s_fired.insert(event);

  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;

  // a hook may add or remove hooks while it runs, so the list is copied
  std::vector<Hook> hooks;
  for (size_t i = 0; i < s_hooks.size(); i++)
    if (s_hooks[i].event == event)
      hooks.push_back(s_hooks[i]);

  if (IsSyncEvent(event)) {
    EmitSync(L, event, hooks);
    return;
  }

  for (size_t i = 0; i < hooks.size(); i++)
    StartHook(hooks[i]);
}

void ClearHooks(void) {
  s_hooks.clear();
  s_fired.clear();
  s_emitting.clear();
  s_reported.clear();
  s_syncDepth = 0;
}

void ClearSourceHooks(const char *source) {
  if (source == nil)
    return;

  lua_State *L = CLuaVM::State();
  for (size_t i = s_hooks.size(); i-- > 0;) {
    if (s_hooks[i].source != source)
      continue;
    // the function is kept by the registry, so the reference goes with it
    if (L != nil)
      luaL_unref(L, LUA_REGISTRYINDEX, s_hooks[i].reference);
    s_hooks.erase(s_hooks.begin() + i);
  }
}

void PushGameProxy(lua_State *L, const char *source) {
  lua_getglobal(L, "game");
  if (!lua_istable(L, -1)) {
    lua_pop(L, 1);
    lua_newtable(L);
  }

  lua_newtable(L);      // the proxy
  lua_newtable(L);      // its metatable
  lua_pushvalue(L, -3); // the real table
  lua_setfield(L, -2, "__index");
  lua_setmetatable(L, -2);

  lua_pushstring(L, source);
  lua_pushcclosure(L, l_game_on, 1);
  lua_setfield(L, -2, "on");

  lua_remove(L, -2); // leave the proxy
}
