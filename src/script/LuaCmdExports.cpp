#include "common.h"
#include "LuaCmdExports.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// The modules a ported command's method lives on. A module that does not exist
// yet (input, fx, ...) is made here, the same way the generated names make
// theirs, so a port can put its method where the name says it belongs.
void
AddCmdExport(lua_State *L, const char *module, const char *name, CmdExportFunction function)
{
	lua_getglobal(L, module);
	if(!lua_istable(L, -1)){
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setglobal(L, module);
	}
	lua_pushcfunction(L, function);
	lua_setfield(L, -2, name);
	lua_pop(L, 1);
}

// The id a command's ground indicator is drawn under: the C function that
// runs the command, one per opcode. The byte code keyed the marker by the
// address of the command in the script, so two area tests of one script got
// two markers instead of fighting over one.
uint32
ScriptCommandId(lua_State *L)
{
	lua_Debug ar;
	if(L != nil && lua_getstack(L, 0, &ar) && lua_getinfo(L, "f", &ar)){
		uint32 id = (uint32)(uintptr)lua_topointer(L, -1);
		lua_pop(L, 1);
		return id;
	}
	return 0;
}

void
OpenCmdExports(lua_State *L)
{
	OpenCmdExports0(L);
	OpenCmdExports1(L);
	OpenCmdExports2(L);
	OpenCmdExports3(L);
	OpenCmdExports4(L);
	OpenCmdExports5(L);
	OpenCmdExports6(L);
}
