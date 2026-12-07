#ifndef __GTA_LUAVM_H__
#define __GTA_LUAVM_H__

struct lua_State;
struct CEntity;

// The metatable names of the entity userdata the object API hands out
// (LuaAPI.cpp). They are here because more than one module reads one: a call
// that takes any of the three kinds asks a userdata which pool it belongs to.
#define LUA_VEHICLE	"GTA.Vehicle"
#define LUA_PED		"GTA.Ped"
#define LUA_OBJECT	"GTA.Object"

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
// Registers Cmd.*: the SCM opcodes as Lua commands (LuaOpcodes.cpp).
void OpenOpcodeAPI(lua_State *L);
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
// Writes the opcode table the converter reads (id name cond args | results).
void DumpOpcodeTable(const char *path);
// Logs every Cmd call, for following a converted script.
void SetOpcodeTrace(bool on);

class CLuaVM
{
public:
	static bool Init(void);
	static void Shutdown(void);
	static lua_State *State(void);

	// Runs a chunk. On error the message is logged and false is returned.
	static bool RunString(const char *chunk, const char *chunkName, const char *logTag);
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
	static bool Complete(const char *line, char *out, int outSize,
	                     char *matches, int matchesSize);

	// Turns a script-relative name into a path under scripts/, or fails when the
	// name tries to leave it.
	static bool ResolvePath(const char *name, char *out, int size);

	// Calls <table>.<name>(args...), with the arguments already on the stack:
	// the engine's way into a script module (scheduler.step, spheres.draw, ...).
	// On error the message is logged and false is returned; nothing is left on
	// the stack either way.
	static bool CallMethod(lua_State *L, const char *table, const char *name,
	                       int nargs, int nresults);

	static int32 MemoryUsed(void);
	static const char *LastError(void);

private:
	static lua_State *ms_state;
};

#endif
