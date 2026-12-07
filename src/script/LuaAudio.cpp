#include "common.h"

#include "DMAudio.h"
#include "ScriptThreads.h"
#include "Timer.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Audio: the mission dialogue, as Lua.
//
//   Audio.preload(slot, "INTRO1")     -- start streaming a line into a slot
//   if Audio.loaded(slot) then ... end
//   Audio.play(slot)
//   if Audio.finished(slot) then ... end
//   Audio.position(slot, x, y, z)     -- play it in the world, not in the head
//   Audio.clear(slot)
//
// The slots are 0-based, like the bytes the engine keeps; the opcodes were
// 1-based and subtract one, and the converted scripts keep the opcode's
// numbering through Cmd.
//
// This is the "playback" half of the mission system in Lua: the converted
// script says what to play and asks whether the line is over, and none of it
// goes through an opcode's argument slots.

static uint8
Slot(lua_State *L, int index)
{
	int32 slot = (int32)luaL_checkinteger(L, index);
	if(slot < 0 || slot > 1){
		luaL_error(L, "Audio: slot %d is not 0 or 1", slot);
		return 0;
	}
	return (uint8)slot;
}

static int
l_audio_preload(lua_State *L)
{
	uint8 slot = Slot(L, 1);
	const char *name = luaL_checkstring(L, 2);
	DMAudio.PreloadMissionAudio(slot, name);
	return 0;
}

static int
l_audio_loaded(lua_State *L)
{
	lua_pushboolean(L, DMAudio.GetMissionAudioLoadingStatus(Slot(L, 1)) == 1);
	return 1;
}

static int
l_audio_play(lua_State *L)
{
	DMAudio.PlayLoadedMissionAudio(Slot(L, 1));
	return 0;
}

static int
l_audio_playing(lua_State *L)
{
	lua_pushboolean(L, DMAudio.IsMissionAudioSamplePlaying(Slot(L, 1)) != 0);
	return 1;
}

static int
l_audio_finished(lua_State *L)
{
	uint8 slot = Slot(L, 1);
	bool finished = DMAudio.IsMissionAudioSampleFinished(slot) != 0;
	debug("audio: finished(%d) = %d at %d ms from %s\n", slot, finished ? 1 : 0,
	      CTimer::GetTimeInMilliseconds(), CScriptThreads::Current());
	lua_pushboolean(L, finished);
	return 1;
}

static int
l_audio_position(lua_State *L)
{
	uint8 slot = Slot(L, 1);
	float x = (float)luaL_checknumber(L, 2);
	float y = (float)luaL_checknumber(L, 3);
	float z = (float)luaL_checknumber(L, 4);
	DMAudio.SetMissionAudioLocation(slot, x, y, z);
	return 0;
}

static int
l_audio_clear(lua_State *L)
{
	DMAudio.ClearMissionAudio(Slot(L, 1));
	return 0;
}

void
OpenAudioAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "preload",	l_audio_preload },
		{ "loaded",	l_audio_loaded },
		{ "play",	l_audio_play },
		{ "playing",	l_audio_playing },
		{ "finished",	l_audio_finished },
		{ "position",	l_audio_position },
		{ "clear",	l_audio_clear },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "Audio");
}
