#ifndef __GTA_LUASAVE_H__
#define __GTA_LUASAVE_H__

// A save file, for the menu: the header of one slot, without the Lua payload.
struct LuaSaveInfo
{
	char mission[48];
	int32 money;
	uint16 year, month, day, hour, minute;
};

// src/script/LuaSave.cpp. The story is a manifest name ("main", "freeroam");
// slots are 1..100, and the file is saves/<story>-slot<N>.vsav.
//
// LuaSaveCall asks the save module to write or read a slot (it serializes the
// game's state, so it has to run in the Lua state). LuaSaveInfo reads only the
// fixed header, which is what the slot list shows.
bool LuaSaveCall(const char *method, int32 slot);
bool LuaSaveHeader(const char *story, int32 slot, LuaSaveInfo *info);

#endif
