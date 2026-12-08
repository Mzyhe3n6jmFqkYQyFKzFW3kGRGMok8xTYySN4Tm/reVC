#include "common.h"

#include <ctype.h>

#include "AnimManager.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "Script.h"
#include "Streaming.h"
#include "Timer.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Streaming: the model and scene requests, as Lua.
//
//   Streaming.request(141)          -- a model id, or a script model id (< 0)
//   Streaming.loadAll()
//   if Streaming.isLoaded(141) then ... end
//   Streaming.requestSpecialChar(0, "csplay")   -- slot, model name
//   if Streaming.hasSpecialCharLoaded(0) then ... end
//
// The script ids come from the object table in the script (the negative ones
// name an entry in UsedObjectArray), which is why Model() resolves them here
// instead of leaving it to every caller.
//
// A special character is a normal ped model whose name is a slot: the two calls
// rename the model in that slot to the key and then stream it, which is what
// the missions' own character loads do.

static int32 Model(lua_State *L, int index) {
  int32 model = (int32)luaL_checkinteger(L, index);
  if (model < 0)
    model = CTheScripts::UsedObjectArray[-model].index;
  return model;
}

static int l_streaming_request(lua_State *L) {
  CStreaming::RequestModel(Model(L, 1), STREAMFLAGS_DEPENDENCY |
                                            STREAMFLAGS_NOFADE |
                                            STREAMFLAGS_SCRIPTOWNED);
  return 0;
}

static int l_streaming_isloaded(lua_State *L) {
  lua_pushboolean(L, CStreaming::HasModelLoaded(Model(L, 1)));
  return 1;
}

static int l_streaming_release(lua_State *L) {
  CStreaming::SetMissionDoesntRequireModel(Model(L, 1));
  return 0;
}

static int l_streaming_loadall(lua_State *L) {
  (void)L;
  CTimer::Suspend();
  CStreaming::LoadAllRequestedModels(false);
  CTimer::Resume();
  return 0;
}

static int l_streaming_loadscene(lua_State *L) {
  float x = (float)luaL_checknumber(L, 1);
  float y = (float)luaL_checknumber(L, 2);
  float z = (float)luaL_checknumber(L, 3);

  CTimer::Suspend();
  CStreaming::LoadScene(CVector(x, y, z));
  CTimer::Resume();
  return 0;
}

static int l_streaming_requestanim(lua_State *L) {
  const char *key = luaL_checkstring(L, 1);
  CStreaming::RequestAnim(CAnimManager::GetAnimationBlockIndex(key),
                          STREAMFLAGS_SCRIPTOWNED);
  return 0;
}

static int l_streaming_removeanim(lua_State *L) {
  const char *key = luaL_checkstring(L, 1);
  CStreaming::RemoveAnim(CAnimManager::GetAnimationBlockIndex(key));
  return 0;
}

static int l_streaming_areavisible(lua_State *L) {
  int32 area = (int32)luaL_checkinteger(L, 1);
  CGame::currArea = area;
  CStreaming::RemoveBuildingsNotInArea(area);
  return 0;
}

// LOAD_SPECIAL_CHARACTER: one of the twenty-one special character models, by
// the slot a script keeps it in. The engine's slot is 0-based and the opcode's
// was one more, so this is the engine's, like the audio module's slots. The
// model is renamed to the key (lower case, as the opcode did) because that is
// what the entry in the special character list is looked up by.
static int l_streaming_requestspecialchar(lua_State *L) {
  int32 slot = (int32)luaL_checkinteger(L, 1);
  const char *key = luaL_checkstring(L, 2);

  if (CModelInfo::GetModelInfo(slot + MI_SPECIAL01) == nil)
    return luaL_error(
        L, "streaming.requestSpecialChar: %d is not a special character slot",
        slot);

  char name[16];
  snprintf(name, sizeof(name), "%s", key);
  for (int i = 0; i < (int)sizeof(name) && name[i]; i++)
    name[i] = tolower(name[i]);

  CStreaming::RequestSpecialChar(
      slot, name, STREAMFLAGS_DEPENDENCY | STREAMFLAGS_SCRIPTOWNED);
  return 0;
}

// HAS_SPECIAL_CHARACTER_LOADED for the same slot.
static int l_streaming_hasspecialcharloaded(lua_State *L) {
  int32 slot = (int32)luaL_checkinteger(L, 1);
  lua_pushboolean(L, CStreaming::HasSpecialCharLoaded(slot));
  return 1;
}

void OpenStreamingAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"request", l_streaming_request},
      {"isLoaded", l_streaming_isloaded},
      {"release", l_streaming_release},
      {"loadAll", l_streaming_loadall},
      {"loadScene", l_streaming_loadscene},
      {"requestAnim", l_streaming_requestanim},
      {"removeAnim", l_streaming_removeanim},
      {"setAreaVisible", l_streaming_areavisible},
      {"requestSpecialChar", l_streaming_requestspecialchar},
      {"hasSpecialCharLoaded", l_streaming_hasspecialcharloaded},
      {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "streaming");
}
