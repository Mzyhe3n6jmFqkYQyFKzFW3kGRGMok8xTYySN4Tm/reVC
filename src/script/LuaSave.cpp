#include "common.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#include "FileMgr.h"
#include "LuaVM.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Save: the bytes of a save, as Lua sees them.
//
// The format is core/serialize.lua's business: the engine only carries one
// string to a file and back. A save is a Lua table (version, sections, named
// values), turned into bytes there, so adding a field never needs a C++ change
// and the format has nothing in common with the old GTAVCsf*.b files.
//
//   Save.write(slot, data)  -- replace the file for a slot
//   Save.read(slot)         -- the bytes, or nil when there is no save
//   Save.exists(slot)
//   Save.remove(slot)
//
// The file is saves/slot<N>.vsav: a new name, because it is a new
// format and an old .b left in the folder must not be mistaken for one.

#define SAVE_DIR	"saves"
#define SAVE_EXT	"vsav"

static bool
SavePath(lua_State *L, char *out, int32 size)
{
	int32 slot = (int32)luaL_checkinteger(L, 1);
	if(slot < 0 || slot > 99)
		return luaL_error(L, "save slot %d is not 0..99", slot), false;
	snprintf(out, size, "%s%s\\slot%d.%s", CFileMgr::GetRootDirName(), SAVE_DIR, slot, SAVE_EXT);
	return true;
}

static int
l_save_write(lua_State *L)
{
	char path[FILEMGR_PATH_SIZE];
	if(!SavePath(L, path, sizeof(path)))
		return 0;

	size_t length = 0;
	const char *data = luaL_checklstring(L, 2, &length);

		char dir[FILEMGR_PATH_SIZE];
	snprintf(dir, sizeof(dir), "%s%s", CFileMgr::GetRootDirName(), SAVE_DIR);
	CreateDirectoryA(dir, nil);

	FILE *f = fopen(path, "wb");
	if(f == nil)
		return luaL_error(L, "Save.write: cannot open %s", path);
	size_t written = fwrite(data, 1, length, f);
	fclose(f);
	if(written != length)
		return luaL_error(L, "Save.write: wrote %d of %d bytes", (int32)written, (int32)length);
	lua_pushboolean(L, true);
	return 1;
}

static int
l_save_read(lua_State *L)
{
	char path[FILEMGR_PATH_SIZE];
	if(!SavePath(L, path, sizeof(path)))
		return 0;

	FILE *f = fopen(path, "rb");
	if(f == nil){
		lua_pushnil(L);
		return 1;
	}
	fseek(f, 0, SEEK_END);
	long length = ftell(f);
	fseek(f, 0, SEEK_SET);
	if(length < 0){
		fclose(f);
		lua_pushnil(L);
		return 1;
	}
	char *buffer = (char*)malloc(length);
	if(buffer == nil){
		fclose(f);
		return luaL_error(L, "Save.read: out of memory for %d bytes", (int32)length);
	}
	size_t got = fread(buffer, 1, length, f);
	fclose(f);
	lua_pushlstring(L, buffer, got);
	free(buffer);
	return 1;
}

static int
l_save_exists(lua_State *L)
{
	char path[FILEMGR_PATH_SIZE];
	if(!SavePath(L, path, sizeof(path)))
		return 0;
	FILE *f = fopen(path, "rb");
	if(f != nil)
		fclose(f);
	lua_pushboolean(L, f != nil);
	return 1;
}

static int
l_save_remove(lua_State *L)
{
	char path[FILEMGR_PATH_SIZE];
	if(!SavePath(L, path, sizeof(path)))
		return 0;
	lua_pushboolean(L, remove(path) == 0);
	return 1;
}

void
OpenSaveAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "write",	l_save_write },
		{ "read",	l_save_read },
		{ "exists",	l_save_exists },
		{ "remove",	l_save_remove },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "Save");
}
