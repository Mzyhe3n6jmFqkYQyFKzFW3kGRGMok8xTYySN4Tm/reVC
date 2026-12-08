#include "common.h"

#include "Script.h"
#include "ScriptCommands.h"
#include "ScriptThreads.h"
#include "LuaCmdExports.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// The opcodes as Lua functions: `Cmd.NAME(args...)`.
//
// This is the compatibility half of the scripting system, and it is for the
// story: a converted .scm calls these, and gets the same behaviour the byte code
// had without the game reading byte code at all. Ordinary scripts are not
// meant to go through here - the object API (Vehicle, Ped, Game, ...) is the
// one with the wider reach - but calling a Cmd function from one is allowed,
// and is the shortest way to do something an opcode already does.
//
// The body of each opcode already exists (CRunningScript::ExecuteCommand and
// the ProcessCommandsNNNToNNN families). All that is needed here is to put the
// arguments into ScriptParams, say that they are already there, and let the
// body run: with s_directCommand set the body reads them from there and leaves
// the results there for us.
//
// Results are returned in order, a condition after them:
//
//   local x, y, z = Cmd.GET_PLAYER_COORDINATES(0)
//   if Cmd.IS_CHAR_IN_CAR(handle) then ... end
//
// The table comes from Utils/gen_opcodes.py, which reads the names and the
// argument types out of src/control/ScriptDebug.cpp.

// The argument kinds, copied from eScriptArgument in ScriptCommands.h. They are
// not used from there because that enum is inside the advanced debug output
// define, and the table is generated separately.
enum eOpcodeArg
{
	OP_NONE = 0,
	OP_INT,
	OP_FLOAT,
	OP_STRING,
	OP_LABEL,
	OP_BOOL,
	OP_PED,
	OP_VEHICLE,
	OP_OBJECT,
	OP_ANDOR
};

enum { OPCODE_INPUTS = 18, OPCODE_OUTPUTS = 18 };

struct OpcodeInfo
{
	int32 id;
	const char *name;
	bool cond;
	uint8 input[OPCODE_INPUTS];
	uint8 output[OPCODE_OUTPUTS];
};

#include "OpcodeTable.inc"

// Where each opcode lives in the engine API: module.method. Generated with the
// table, so the two arrays are in the same order.
struct OpcodeModule
{
	const char *module;
	const char *method;
};

static const OpcodeModule s_opcodeModules[] = {
#include "OpcodeModules.inc"
};

// The commands run on their own script object: it is the arguments, the
// condition flag and the AndOr state of the one command being run, and nothing
// else. The class's own defaults are the state it starts in.
static CRunningScript s_script;

// Every Cmd call in the log, for finding where a converted script stops or
// hangs. Off unless asked for: a converted script makes a thousand calls.
static bool s_trace;

void
SetOpcodeTrace(bool on)
{
	s_trace = on;
}

static const OpcodeInfo *
FindOpcode(const char *name)
{
	for(int32 i = 0; i < s_numOpcodes; i++)
		if(strcasecmp(s_opcodes[i].name, name) == 0)
			return &s_opcodes[i];
	return nil;
}

// Cmd.NAME(...): one command, arguments in, results out.
static int
l_cmd_call(lua_State *L)
{
	const OpcodeInfo *info = (const OpcodeInfo*)lua_touserdata(L, lua_upvalueindex(1));
	if(info == nil)
		return 0;

	memset(ScriptParams, 0, sizeof(int32) * 32);
	memset(CRunningScript::s_directOut, 0, sizeof(CRunningScript::s_directOut));
	CRunningScript::s_directOutAt = 0;
	CRunningScript::s_directText = nil;

	int32 arg = 1;
	// The parameters are packed: a text key is not one of them. The commands
	// read their numbers from ScriptParams[0] onwards; the key is handed over
	// separately, in s_directText.
	int32 slot = 0;
	for(int i = 0; i < OPCODE_INPUTS && info->input[i] != OP_NONE; i++){
		if(info->input[i] == OP_STRING){
			// a text key: the command looks it up where it always did, only the
			// key comes from the call instead of the byte code
			CRunningScript::s_directText = luaL_checkstring(L, arg++);
			continue;
		}
		if(info->input[i] == OP_FLOAT){
			float value = (float)luaL_checknumber(L, arg++);
			memcpy(&ScriptParams[slot++], &value, sizeof(value));
		}else{
			ScriptParams[slot++] = (int32)luaL_checkinteger(L, arg++);
		}
	}

	if(s_trace)
		debug("cmd: %s %s\n", CScriptThreads::Current(), info->name);

	// The commands ask whether their script is a mission (what it creates then
	// goes on the cleanup list), and the answer is the thread that is calling.
	bool wasMission = s_script.m_bIsMissionScript;
	s_script.m_bIsMissionScript = CScriptThreads::CurrentIsMission();

	CRunningScript::s_directCommand = true;
	s_script.m_bNotFlag = false;
	s_script.m_bCondResult = false;
	s_script.ExecuteCommand(info->id);
	CRunningScript::s_directCommand = false;
	CRunningScript::s_directText = nil;
	s_script.m_bIsMissionScript = wasMission;

	int results = 0;
	for(int i = 0; i < OPCODE_OUTPUTS && info->output[i] != OP_NONE; i++){
		if(info->output[i] == OP_FLOAT)
			lua_pushnumber(L, *(float*)&ScriptParams[i]);
		else
			lua_pushinteger(L, ScriptParams[i]);
		results++;
	}

	// a condition answers whether it held; an action has nothing to say
	if(info->cond){
		lua_pushboolean(L, s_script.m_bCondResult);
		results++;
	}

	return results;
}

static int
l_cmd_index(lua_State *L)
{
	const char *name = luaL_checkstring(L, 2);
	const OpcodeInfo *info = FindOpcode(name);
	if(info == nil)
		return luaL_error(L, "Cmd: no opcode called %s", name);

	lua_pushlightuserdata(L, (void*)info);
	lua_pushcclosure(L, l_cmd_call, 1);
	return 1;
}

// The script variables, for what a converted script would have kept in globals.
static int32 *
GlobalVariable(lua_State *L, const char *where)
{
	int32 index = (int32)luaL_checkinteger(L, 1);
	// the engine indexes the whole space, header included: the first eight
	// bytes hold the file's jumps at load time and are ordinary slots after it
	if(index < 0 || index >= CTheScripts::VariableSpaceSize()){
		luaL_error(L, "%s: %d is not a global variable", where, index);
		return nil;
	}
	return (int32*)&CTheScripts::ScriptSpace[index];
}

static int
l_cmd_getvar(lua_State *L)
{
	int32 *var = GlobalVariable(L, "Cmd.getVar");
	if(var == nil)
		return 0;
	lua_pushinteger(L, *var);
	return 1;
}

static int
l_cmd_setvar(lua_State *L)
{
	int32 *var = GlobalVariable(L, "Cmd.setVar");
	if(var == nil)
		return 0;
	// an int slot truncates, the way an int32 assignment in the engine does
	*var = (int32)luaL_checknumber(L, 2);
	return 0;
}

// A float is kept in a variable as its bits, the way the byte code kept it.
static int
l_cmd_getfloatvar(lua_State *L)
{
	int32 *var = GlobalVariable(L, "Cmd.getFloatVar");
	if(var == nil)
		return 0;
	lua_pushnumber(L, *(float*)var);
	return 1;
}

static int
l_cmd_setfloatvar(lua_State *L)
{
	int32 *var = GlobalVariable(L, "Cmd.setFloatVar");
	if(var == nil)
		return 0;
	float value = (float)luaL_checknumber(L, 2);
	memcpy(var, &value, sizeof(value));
	return 0;
}

// Every opcode name, for a script that wants to look one up.
static int
l_cmd_names(lua_State *L)
{
	lua_createtable(L, s_numOpcodes, 0);
	for(int32 i = 0; i < s_numOpcodes; i++){
		lua_pushstring(L, s_opcodes[i].name);
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}

// Writes the table out for the converter (Utils/scm2lua.py): the opcode number
// the byte code carries, the name to call it by, whether it answers a
// question, and the argument types. The numbers are the compiler's, so this is
// the only place they can be read from.
void
DumpOpcodeTable(const char *path)
{
	FILE *file = fopen(path, "w");
	if(file == nil){
		debug("opcodes: cannot write %s\n", path);
		return;
	}

	static const char *argNames[] = {
		"none", "int", "float", "string", "label", "bool",
		"ped", "vehicle", "object", "andor"
	};

	for(int32 i = 0; i < s_numOpcodes; i++){
		const OpcodeInfo &info = s_opcodes[i];
		fprintf(file, "%d %s %d", (int)info.id, info.name, info.cond ? 1 : 0);
		for(int a = 0; a < OPCODE_INPUTS && info.input[a] != OP_NONE; a++)
			fprintf(file, " %s", argNames[info.input[a]]);
		fprintf(file, " |");
		for(int a = 0; a < OPCODE_OUTPUTS && info.output[a] != OP_NONE; a++)
			fprintf(file, " %s", argNames[info.output[a]]);
		fprintf(file, "\n");
	}

	fclose(file);
	debug("opcodes: %d written to %s\n", s_numOpcodes, path);
}

void
OpenOpcodeAPI(lua_State *L)
{
	lua_newtable(L);

	lua_newtable(L);
	lua_pushcfunction(L, l_cmd_index);
	lua_setfield(L, -2, "__index");
	lua_setmetatable(L, -2);

	lua_pushcfunction(L, l_cmd_getvar);
	lua_setfield(L, -2, "getVar");
	lua_pushcfunction(L, l_cmd_setvar);
	lua_setfield(L, -2, "setVar");
	lua_pushcfunction(L, l_cmd_getfloatvar);
	lua_setfield(L, -2, "getFloatVar");
	lua_pushcfunction(L, l_cmd_setfloatvar);
	lua_setfield(L, -2, "setFloatVar");
	lua_pushcfunction(L, l_cmd_names);
	lua_setfield(L, -2, "names");

	// The commands that are already a named engine method: they come first, so
	// the generated names below leave them alone.
	OpenCmdExports(L);

	// The engine API's own name for every opcode: peds.isDead(handle),
	// vehicles.setCruiseSpeed(car, speed), and so on. Cmd is Lua
	// (scripts/core/cmd.lua) and its functions call these; a body that can be
	// written in Lua moves there and the function here goes unused.
	//
	// A name a module already implements by hand is left alone: the hand
	// version is the better one.
	for(int32 i = 0; i < s_numOpcodes && i < (int32)ARRAY_SIZE(s_opcodeModules); i++){
		const char *module = s_opcodeModules[i].module;
		const char *method = s_opcodeModules[i].method;

		lua_getglobal(L, module);
		if(!lua_istable(L, -1)){
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setglobal(L, module);
		}

		lua_getfield(L, -1, method);
		bool missing = lua_isnil(L, -1);
		lua_pop(L, 1);

		if(missing){
			lua_pushlightuserdata(L, (void*)&s_opcodes[i]);
			lua_pushcclosure(L, l_cmd_call, 1);
			lua_setfield(L, -2, method);
		}
		lua_pop(L, 1);
	}

	// Cmd is scripts/core/cmd.lua, which is Lua all the way down. This table is
	// its old implementation, kept for nothing: a script that still reaches
	// for it gets the same functions, but the cmd table does not fall back to
	// it any more.
	lua_setglobal(L, "cmdImpl");
}
