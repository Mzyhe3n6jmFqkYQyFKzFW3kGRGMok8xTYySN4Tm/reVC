#include "common.h"

#include "Script.h"
#include "ScriptCommands.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// The opcodes as Lua commands: `Cmd.NAME(args...)`.
//
// This is the compatibility half of the scripting system. New scripts call the
// engine directly (Vehicle, Ped, Game...); the SCM converter emits these calls
// instead, so a converted script runs the same code the byte code did without
// the game having to read byte code.
//
// The engine already knows how to run each opcode - this only has to put the
// arguments into the shape the script byte code uses and run the one command:
//
//   [opcode:2] [arg...] [output variable...]
//
// and each argument is one type byte followed by its value, exactly what
// CRunningScript::CollectParameters reads back. Outputs are global variables:
// the caller passes the index it wants the result in, and reads it back with
// Cmd.getVar / Cmd.getFloatVar.

// The argument kinds, copied from eScriptArgument in ScriptCommands.h. They are
// not used from there because that enum is inside the advanced debug output
// define, and the table below is generated separately (Utils/gen_opcodes.py).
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
	uint8 input[OPCODE_INPUTS];
	uint8 output[OPCODE_OUTPUTS];
};

#include "OpcodeTable.inc"

// A command is written into the script space, because that is where the engine
// reads from. The end of the mission area is the one part of it nothing loads
// into: the main script fills the front, and external missions the part after
// it.
#define OPCODE_BUFFER_SIZE 256
#define OPCODE_BUFFER_OFFSET (SIZE_SCRIPT_SPACE - OPCODE_BUFFER_SIZE)

static CRunningScript s_script;
static bool s_scriptReady;

// Where the command being written is, and the bytes it goes into.
static uint32 s_at;

static void
Write8(uint8 value)
{
	CTheScripts::ScriptSpace[s_at++] = value;
}

static void
Write16(uint16 value)
{
	CTheScripts::ScriptSpace[s_at++] = value & 0xFF;
	CTheScripts::ScriptSpace[s_at++] = (value >> 8) & 0xFF;
}

static void
Write32(uint32 value)
{
	for(int i = 0; i < 4; i++){
		CTheScripts::ScriptSpace[s_at++] = value & 0xFF;
		value >>= 8;
	}
}

static const OpcodeInfo *
FindOpcode(const char *name)
{
	for(int32 i = 0; i < s_numOpcodes; i++)
		if(strcasecmp(s_opcodes[i].name, name) == 0)
			return &s_opcodes[i];
	return nil;
}

// Cmd.NAME(...): the command with its arguments, and the variables its results
// go into.
static int
l_cmd_call(lua_State *L)
{
	const OpcodeInfo *info = (const OpcodeInfo*)lua_touserdata(L, lua_upvalueindex(1));
	if(info == nil)
		return 0;

	if(!s_scriptReady){
		s_script.Init();
		s_scriptReady = true;
	}

	s_at = OPCODE_BUFFER_OFFSET;
	Write16((uint16)info->id);

	int32 arg = 1;
	for(int i = 0; i < OPCODE_INPUTS && info->input[i] != OP_NONE; i++){
		if(info->input[i] == OP_STRING){
			// a text key: eight bytes in the stream, not a typed argument
			const char *text = luaL_checkstring(L, arg++);
			char key[KEY_LENGTH_IN_SCRIPT];
			memset(key, 0, sizeof(key));
			strncpy(key, text, sizeof(key));
			for(int c = 0; c < KEY_LENGTH_IN_SCRIPT; c++)
				Write8((uint8)key[c]);
		}else if(info->input[i] == OP_FLOAT){
			Write8(ARGUMENT_FLOAT);
			float value = (float)luaL_checknumber(L, arg++);
			uint32 bits;
			memcpy(&bits, &value, sizeof(bits));
			Write32(bits);
		}else{
			Write8(ARGUMENT_INT32);
			Write32((uint32)luaL_checkinteger(L, arg++));
		}
	}

	// results: the caller names the global variable each one is stored in
	for(int i = 0; i < OPCODE_OUTPUTS && info->output[i] != OP_NONE; i++){
		int32 index = (int32)luaL_checkinteger(L, arg++);
		if(index < 8 || index >= CTheScripts::GetSizeOfVariableSpace())
			return luaL_error(L, "Cmd.%s: %d is not a global variable", info->name, index);
		Write8(ARGUMENT_GLOBALVAR);
		Write16((uint16)index);
	}

	// the command starts where it was written, not where writing stopped
	s_script.SetIP(OPCODE_BUFFER_OFFSET);
	s_script.m_bNotFlag = false;
	s_script.m_bCondResult = false;
	s_script.ProcessOneCommand();

	// a condition says whether it held; an action has nothing to return
	lua_pushboolean(L, s_script.m_bCondResult);
	return 1;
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

// The script variables an output can land in.
static int32 *
GlobalVariable(lua_State *L, const char *where)
{
	int32 index = (int32)luaL_checkinteger(L, 1);
	if(index < 8 || index >= CTheScripts::GetSizeOfVariableSpace()){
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
	*var = (int32)luaL_checkinteger(L, 2);
	return 0;
}

// A float is stored in a variable as its bits, the way the byte code keeps them.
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

	lua_setglobal(L, "Cmd");
}
