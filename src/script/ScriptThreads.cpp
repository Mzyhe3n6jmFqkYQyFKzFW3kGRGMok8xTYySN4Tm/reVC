#include "common.h"

#include <string>

#include "FileMgr.h"
#include "LuaVM.h"
#include "ScriptManager.h"
#include "ScriptThreads.h"
#include "Timer.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

// The script threads are Lua's now (scripts/core/scheduler.lua): the list, the
// waits and the timers. What is left here is the way in and out: loading a
// file into a function, and the handful of questions the engine still asks
// (who is running, stop this one, how many are there).

static std::string s_current;
static bool s_currentMission;

const char *CScriptThreads::Current(void) { return s_current.c_str(); }

bool CScriptThreads::CurrentIsMission(void) { return s_currentMission; }

void CScriptThreads::SetCurrent(const char *name, bool mission) {
  s_current = name ? name : "";
  s_currentMission = mission;
}

// Calls scheduler.<name>(args...) with the arguments already on the stack.
static bool CallScheduler(lua_State *L, const char *name, int nargs,
                          int nresults) {
  return CLuaVM::CallMethod(L, "scheduler", name, nargs, nresults);
}

static bool LoadSource(const char *path, char **source, int *length) {
  int fd = CFileMgr::OpenFile(path, "rb");
  if (fd <= 0)
    return false;
  *length = CFileMgr::GetFileLength(fd);
  *source = (char *)malloc(*length + 1);
  if (*source == nil ||
      CFileMgr::Read(fd, *source, *length) != (size_t)*length) {
    free(*source);
    *source = nil;
    CFileMgr::CloseFile(fd);
    return false;
  }
  (*source)[*length] = '\0';
  CFileMgr::CloseFile(fd);
  return true;
}

bool CScriptThreads::Start(const char *name, const char *path, bool immediate,
                           bool mission, const char *source) {
  lua_State *L = CLuaVM::State();
  if (L == nil && !CLuaVM::Init())
    return false;
  L = CLuaVM::State();

  char resolved[300];
  if (!CLuaVM::ResolvePath(path, resolved, sizeof(resolved))) {
    debug("scripts: %s is outside the scripts folder\n", path);
    return false;
  }

  char *source_text = nil;
  int length = 0;
  if (!LoadSource(resolved, &source_text, &length)) {
    debug("scripts: cannot read %s\n", path);
    return false;
  }

  int status = luaL_loadbuffer(L, source_text, length, resolved);
  free(source_text);
  if (status != LUA_OK) {
    debug("scripts: %s: %s\n", path, lua_tostring(L, -1));
    lua_pop(L, 1);
    return false;
  }

  // The entry runs in its source's environment: the game's is the real table,
  // a mod's is its sandbox. The chunk is a closure, so the environment stays
  // with it however often the thread is resumed.
  if (!CLuaVM::SetEnvironment(L, -1, source ? source : "game")) {
    lua_pop(L, 1);
    return false;
  }

  // scheduler.start(fn, name, mission, immediate, source)
  lua_pushstring(L, name ? name : path);
  lua_pushboolean(L, mission);
  lua_pushboolean(L, immediate);
  lua_pushstring(L, source ? source : "game");
  bool ok = CallScheduler(L, "start", 5, 1);
  bool started = false;
  if (ok) {
    started = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
  }
  return started;
}

bool CScriptThreads::StartFunction(const char *name, int32 reference,
                                   const char *argument, const char *source) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return false;

  lua_rawgeti(L, LUA_REGISTRYINDEX, reference);
  lua_pushstring(L, name ? name : "function");
  if (argument != nil)
    lua_pushstring(L, argument);
  else
    lua_pushnil(L);
  lua_pushstring(L, source ? source : "game");
  CallScheduler(L, "startFunction", 4, 0);
  return true;
}

// The scheduler's step, inside the frame's panic guard.
static bool StepScheduler(void *) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return true;
  return CallScheduler(L, "step", 0, 0);
}

void CScriptThreads::Process(void) {
  if (CLuaVM::State() == nil)
    return;

  // A panic does not abort the process; it comes back here (LuaVM.cpp). The
  // state cannot be trusted after an error that no pcall caught, so the script
  // system is rebuilt from the files instead of left half dead. The story that
  // was running is not restarted: its state went with the scripts, and the next
  // load or new game starts it, which is at least a world that agrees with
  // itself.
  if (CLuaVM::Broken()) {
    debug("scripts: the Lua state was lost to a panic, reloading\n");
    CScriptManager::Recover();
    return;
  }

  if (!CLuaVM::Guard(StepScheduler, nil) && CLuaVM::Broken()) {
    debug("scripts: the Lua state was lost to a panic, reloading\n");
    CScriptManager::Recover();
  }
}

void CScriptThreads::Stop(const char *name) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  if (name != nil)
    lua_pushstring(L, name);
  else
    lua_pushnil(L);
  CallScheduler(L, "stop", 1, 0);
}

void CScriptThreads::StopAll(void) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  CallScheduler(L, "stopAll", 0, 0);
}

void CScriptThreads::StopStarted(void) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  CallScheduler(L, "stopStarted", 0, 0);
}

void CScriptThreads::StopSource(const char *source) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  lua_pushstring(L, source ? source : "game");
  CallScheduler(L, "stopSource", 1, 0);
}

int32 CScriptThreads::Count(void) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return 0;
  if (!CallScheduler(L, "count", 0, 1))
    return 0;
  int32 count = (int32)lua_tointeger(L, -1);
  lua_pop(L, 1);
  return count;
}

const char *CScriptThreads::NameAt(int32 index) {
  static std::string name;
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return nil;
  lua_pushinteger(L, index);
  if (!CallScheduler(L, "nameAt", 1, 1))
    return nil;
  const char *text = lua_tostring(L, -1);
  name = text ? text : "";
  lua_pop(L, 1);
  return text ? name.c_str() : nil;
}

void CScriptThreads::Trace(void) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  CallScheduler(L, "trace", 0, 0);
}

void CScriptThreads::Dump(void) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  CallScheduler(L, "dump", 0, 0);
}

double CScriptThreads::Timer(int which) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return 0.0;
  lua_pushinteger(L, which);
  if (!CallScheduler(L, "timer", 1, 1))
    return 0.0;
  double value = lua_tonumber(L, -1);
  lua_pop(L, 1);
  return value;
}

void CScriptThreads::SetTimer(int which, double value) {
  lua_State *L = CLuaVM::State();
  if (L == nil)
    return;
  lua_pushinteger(L, which);
  lua_pushnumber(L, value);
  CallScheduler(L, "setTimer", 2, 0);
}
