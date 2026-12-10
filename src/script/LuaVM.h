#ifndef __GTA_LUAVM_H__
#define __GTA_LUAVM_H__

struct lua_State;
struct CEntity;

// The metatable names of the entity userdata the object API hands out
// (LuaAPI.cpp). They are here because more than one module reads one: a call
// that takes any of the three kinds asks a userdata which pool it belongs to.
#define LUA_VEHICLE "GTA.Vehicle"
#define LUA_PED "GTA.Ped"
#define LUA_OBJECT "GTA.Object"

// The script system: a Lua state that can only see what we hand it.
//
// Nothing from the standard library that can reach the machine is opened (no
// io, os, package or debug), load/dofile/loadfile are removed, and require is
// replaced by one that only looks inside the game's scripts folder. A memory
// cap and an instruction budget keep a bad script from taking the game with it.
// Registers the engine functions the scripts can see (LuaAPI.cpp).
void OpenGameAPI(lua_State *L);

// The entity a handle or the userdata around one names, or nil. A userdata says
// which pool it belongs to; a bare number is looked up in the ped pool first,
// then the vehicles, then the objects (LuaAPI.cpp).
CEntity *LuaEntity(lua_State *L, int index);
// The engine modules the opcodes are made of (LuaRadar.cpp, ...).
void OpenRadarAPI(lua_State *L);
void OpenMessagesAPI(lua_State *L);
void OpenStatsAPI(lua_State *L);
void OpenClockAPI(lua_State *L);
void OpenStreamingAPI(lua_State *L);
void OpenPlayerAPI(lua_State *L);
void OpenPickupsAPI(lua_State *L);
void OpenScriptAPI(lua_State *L);
void OpenObjectsAPI(lua_State *L);
void OpenVehiclesAPI(lua_State *L);
void OpenPedsAPI(lua_State *L);
void OpenAudioAPI(lua_State *L);
void OpenMissionsAPI(lua_State *L);
void OpenPlaybackAPI(lua_State *L);
void OpenSaveAPI(lua_State *L);
// The engine state a save keeps: garages, pickups, zones, cranes, car
// generators, stats, ped types, restart points and the script sounds, one
// getter and one setter each on the module that owns them (LuaEngineState.cpp).
void OpenEngineStateAPI(lua_State *L);

class CLuaVM {
public:
  static bool Init(void);
  static void Shutdown(void);
  static lua_State *State(void);

  // Runs a chunk. On error the message is logged and false is returned.
  static bool RunString(const char *chunk, const char *chunkName,
                        const char *logTag);
  static bool RunFile(const char *name);
  // Runs one console line: as an expression first (so `1+2` shows 3), then as
  // a statement. The value, or the error, comes back in `out`.
  static bool RunConsole(const char *code, char *out, int outSize);
  // Asks the console command table (scripts/core/console.lua) to handle a line.
  // 1 = handled, 0 = not a command, -1 = the command failed (message in out).
  static int32 RunCommand(const char *line, char *out, int outSize);
  // Asks the console for the completion of a line: the line with the word
  // filled in as far as it is unambiguous, and the names that matched (space
  // separated), which is what a Tab with a choice shows.
  static bool Complete(const char *line, char *out, int outSize, char *matches,
                       int matchesSize);

  // Turns a script-relative name into a path under scripts/, or fails when the
  // name tries to leave it.
  static bool ResolvePath(const char *name, char *out, int size);

  // Script sources: the game's own scripts ("game"), and each enabled mod by
  // its folder name. A source has one module space and one environment; the
  // game's scripts export what a mod's scripts may use (mod.export).
  static void AddSource(const char *source, const char *namespaceName,
                        const char *directory);
  static void ResetSources(void);
  // The source that published this namespace, or nil. Only a published name
  // can be reached from another source (mod.require), and only the folder it
  // published is reachable through it.
  static const char *NamespaceSource(const char *name);
  // Pushes the environment of a source (creating its sandbox on first use), on
  // the state it is asked for: a script runs in a coroutine, and the
  // environment has to land on that thread's stack, not the main one. False
  // when the source is not registered.
  static bool PushSourceEnvironment(lua_State *L, const char *source);
  // Pushes a global the engine calls by name. The core scripts keep their
  // globals in their own environment now, so this is the engine's table first,
  // then that environment (scheduler, console, spheres, ...).
  static bool PushGlobal(lua_State *L, const char *name);
  // Sets the _ENV of a loaded chunk to the source's environment.
  static bool SetEnvironment(lua_State *L, int functionIndex,
                             const char *source);
  // Drops a source's environment and every module it loaded, which is what a
  // single mod reload needs before the mod's scripts run again.
  static void DropSource(const char *source);

  // Calls <table>.<name>(args...), with the arguments already on the stack:
  // the engine's way into a script module (scheduler.step, spheres.draw, ...).
  // On error the message is logged and false is returned; nothing is left on
  // the stack either way.
  static bool CallMethod(lua_State *L, const char *table, const char *name,
                         int nargs, int nresults);

  // Runs a body with the panic handler's guard live: a Lua error that nothing
  // caught comes back from here as false instead of aborting the process, and
  // the state is then unusable (see Broken). Only the outermost guard sets the
  // jump; a nested one runs the body inside it, because a panic cannot return
  // to a frame that has Lua calls above it.
  static bool Guard(bool (*body)(void *), void *data);
  // True once a panic came back: Lua's own stack and call frames are where the
  // raise left them, so the state has to be thrown away before it is used
  // again. Cleared by Shutdown, and acted on by the frame loop.
  static bool Broken(void);
  // One Lua error, wherever it came from: the log, the console and the error
  // toast get it once, with a xN counter while the same one keeps happening.
  static void ReportError(const char *where, const char *message);

  // pcall with the traceback message handler under the function. `nargs` and the
  // function are on the stack; the results replace them, as with lua_pcall.
  static int ProtectedCall(lua_State *L, int nargs, int nresults);

  static int32 MemoryUsed(void);
  static const char *LastError(void);

private:
  static lua_State *ms_state;
};

#endif
