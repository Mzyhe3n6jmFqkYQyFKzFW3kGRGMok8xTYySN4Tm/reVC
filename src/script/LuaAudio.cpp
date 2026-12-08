#include "common.h"

#include "DMAudio.h"
#include "Pools.h"
#include "ScriptThreads.h"
#include "Timer.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Audio: the mission dialogue and the sounds a script starts, as Lua.
//
//   Audio.preload(slot, "INTRO1")     -- start streaming a line into a slot
//   if Audio.loaded(slot) then ... end
//   Audio.play(slot)
//   if Audio.finished(slot) then ... end
//   Audio.position(slot, x, y, z)     -- play it in the world, not in the head
//   Audio.clear(slot)
//
//   Audio.oneOff(x, y, z, id)         -- one sound, once
//   local handle = Audio.looping(x, y, z, id)
//   Audio.removeLooping(handle)
//
// The mission slots are 0-based, like the bytes the engine keeps; the opcodes
// were 1-based and subtract one, and the converted scripts keep the opcode's
// numbering through Cmd.
//
// This is the "playback" half of the mission system in Lua: the converted
// script says what to play and asks whether the line is over, and none of it
// goes through an opcode's argument slots.

static uint8 Slot(lua_State *L, int index) {
  int32 slot = (int32)luaL_checkinteger(L, index);
  if (slot < 0 || slot > 1) {
    luaL_error(L, "Audio: slot %d is not 0 or 1", slot);
    return 0;
  }
  return (uint8)slot;
}

static int l_audio_preload(lua_State *L) {
  uint8 slot = Slot(L, 1);
  const char *name = luaL_checkstring(L, 2);
  DMAudio.PreloadMissionAudio(slot, name);
  return 0;
}

static int l_audio_loaded(lua_State *L) {
  lua_pushboolean(L, DMAudio.GetMissionAudioLoadingStatus(Slot(L, 1)) == 1);
  return 1;
}

static int l_audio_play(lua_State *L) {
  DMAudio.PlayLoadedMissionAudio(Slot(L, 1));
  return 0;
}

static int l_audio_playing(lua_State *L) {
  lua_pushboolean(L, DMAudio.IsMissionAudioSamplePlaying(Slot(L, 1)) != 0);
  return 1;
}

static int l_audio_finished(lua_State *L) {
  uint8 slot = Slot(L, 1);
  bool finished = DMAudio.IsMissionAudioSampleFinished(slot) != 0;
  debug("audio: finished(%d) = %d at %d ms from %s\n", slot, finished ? 1 : 0,
        CTimer::GetTimeInMilliseconds(), CScriptThreads::Current());
  lua_pushboolean(L, finished);
  return 1;
}

static int l_audio_position(lua_State *L) {
  uint8 slot = Slot(L, 1);
  float x = (float)luaL_checknumber(L, 2);
  float y = (float)luaL_checknumber(L, 3);
  float z = (float)luaL_checknumber(L, 4);
  DMAudio.SetMissionAudioLocation(slot, x, y, z);
  return 0;
}

static int l_audio_clear(lua_State *L) {
  DMAudio.ClearMissionAudio(Slot(L, 1));
  return 0;
}

// The sounds the world makes, not the mission dialogue in the two slots.
//
//   local handle = Audio.looping(x, y, z, id)   -- starts, and gives the handle
//   Audio.oneOff(x, y, z, id)                   -- plays once, no handle
//   Audio.removeLooping(handle)                 -- stops one and frees it
//
// The id is the script sound number from the audio table (1 is a car door, 20
// a gunshot, ...). The opcodes are ADD_ONE_OFF_SOUND, ADD_CONTINUOUS_SOUND and
// REMOVE_SOUND; the names here say what they do, because a one-off sound is not
// added to anything and REMOVE_SOUND is not the only sound a script removes.

// ADD_ONE_OFF_SOUND: the front end's own sounds for the eight ids the byte code
// gave a fixed sample (a mission passed jingle, a race countdown, an
// Ammu-Nation sale), everything else placed in the world by its id.
static int l_audio_oneoff(lua_State *L) {
  CVector pos;
  pos.x = (float)luaL_checknumber(L, 1);
  pos.y = (float)luaL_checknumber(L, 2);
  pos.z = (float)luaL_checknumber(L, 3);
  int32 id = (int32)luaL_checkinteger(L, 4);

  switch (id) {
  case SCRIPT_SOUND_PART_MISSION_COMPLETE:
    DMAudio.PlayFrontEndSound(SOUND_PART_MISSION_COMPLETE, 0);
    return 0;
  case SCRIPT_SOUND_RACE_START_3:
    DMAudio.PlayFrontEndSound(SOUND_RACE_START_3, 0);
    return 0;
  case SCRIPT_SOUND_RACE_START_2:
    DMAudio.PlayFrontEndSound(SOUND_RACE_START_2, 0);
    return 0;
  case SCRIPT_SOUND_RACE_START_1:
    DMAudio.PlayFrontEndSound(SOUND_RACE_START_1, 0);
    return 0;
  case SCRIPT_SOUND_RACE_START_GO:
    DMAudio.PlayFrontEndSound(SOUND_RACE_START_GO, 0);
    return 0;
  case SCRIPT_SOUND_AMMUNATION_BUY_WEAPON:
    DMAudio.PlayFrontEndSound(SOUND_PICKUP_WEAPON_BOUGHT, 0);
    return 0;
  case SCRIPT_SOUND_AMMUNATION_BUY_WEAPON_DENIED:
    DMAudio.PlayFrontEndSound(SOUND_GARAGE_NO_MONEY, 0);
    return 0;
  case SCRIPT_SOUND_IMRAN_ARM_BOMB:
    DMAudio.PlayFrontEndSound(SOUND_AMMUNATION_IMRAN_ARM_BOMB, 0);
    return 0;
  default:
    break;
  }

  if (!DMAudio.IsAudioInitialised())
    return 0;

  cAudioScriptObject *obj = new cAudioScriptObject();
  obj->Posn = pos;
  obj->AudioId = (int16)id;
  obj->AudioEntity = AEHANDLE_NONE;
  DMAudio.CreateOneShotScriptObject(obj);
  return 0;
}

// ADD_CONTINUOUS_SOUND: a looping sound at a place, until removeLooping is
// given its handle. Without an audio device there is no handle to give back, so
// the answer is -1, which is what the opcode stored then.
static int l_audio_looping(lua_State *L) {
  CVector pos;
  pos.x = (float)luaL_checknumber(L, 1);
  pos.y = (float)luaL_checknumber(L, 2);
  pos.z = (float)luaL_checknumber(L, 3);
  int32 id = (int32)luaL_checkinteger(L, 4);

  if (!DMAudio.IsAudioInitialised()) {
    lua_pushinteger(L, -1);
    return 1;
  }

  cAudioScriptObject *obj = new cAudioScriptObject();
  obj->Posn = pos;
  obj->AudioId = (int16)id;
  obj->AudioEntity = DMAudio.CreateLoopingScriptObject(obj);
  lua_pushinteger(L, CPools::GetAudioScriptObjectPool()->GetIndex(obj));
  return 1;
}

// REMOVE_SOUND: the same handle stops the sound and frees the slot. A handle
// that names nothing is not an error, as the opcode had it.
static int l_audio_removelooping(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  cAudioScriptObject *obj =
      handle >= 0 ? CPools::GetAudioScriptObjectPool()->GetAt(handle) : nil;
  if (obj == nil)
    return 0;
  DMAudio.DestroyLoopingScriptObject(obj->AudioEntity);
  delete obj;
  return 0;
}

void OpenAudioAPI(lua_State *L) {
  static const luaL_Reg functions[] = {{"preload", l_audio_preload},
                                       {"loaded", l_audio_loaded},
                                       {"play", l_audio_play},
                                       {"playing", l_audio_playing},
                                       {"finished", l_audio_finished},
                                       {"position", l_audio_position},
                                       {"clear", l_audio_clear},
                                       {"oneOff", l_audio_oneoff},
                                       {"looping", l_audio_looping},
                                       {"removeLooping", l_audio_removelooping},
                                       {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "audio");
}
