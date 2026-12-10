#include "common.h"

#include "LuaModels.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Script.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// The engine's model arguments, and the table the compatibility layer reads.
//
// The model is the name. A number is what the .scm was compiled with, and the
// converted scripts still pass it; scripts/core/cmd.lua translates it at the
// boundary, so by the time a method here runs the argument is a name. What is
// left of the numbers is the lookup table below: the base game's number -> name
// map the translator needs, and the slot a name lives in for the commands that
// compare a script's model with the one a car or a character has.

static void PushNameOfSlot(lua_State *L, int32 slot) {
  CBaseModelInfo *info = slot >= 0 ? CModelInfo::GetModelInfo(slot) : nil;
  if (info == nil)
    lua_pushnil(L);
  else
    lua_pushstring(L, info->GetModelName());
}

// The reason the argument is not a name, raised. A number is the case that
// matters: it is a script that skipped the layer, and spawning something else
// would be worse than stopping it.
static int32 RaiseNotAName(lua_State *L, int index, const char *where) {
  if (lua_isnumber(L, index))
    return luaL_error(L, "%s: a model name is expected, not the number %d",
                      where, (int32)lua_tointeger(L, index));
  return luaL_error(L, "%s: a model name is expected, got %s", where,
                    luaL_typename(L, index));
}

bool LuaModelLookup(lua_State *L, int index, const char *where, int32 *slot) {
  if (slot != nil)
    *slot = -1;
  if (lua_type(L, index) != LUA_TSTRING) {
    RaiseNotAName(L, index, where);
    return false;
  }

  const char *name = lua_tostring(L, index);
  int32 found = CModelRegistry::Find(name);
  if (found < 0) {
    // Not in the registry: a model the data defines under a name of its own
    // (a LOAD_SPECIAL_MODEL rename) is only in the model infos.
    int32 id = -1;
    if (CModelInfo::GetModelInfo(name, &id) == nil)
      return false;
    found = id;
  }
  if (slot != nil)
    *slot = found;
  return true;
}

int32 LuaModelSlot(lua_State *L, int index, const char *where) {
  int32 slot = -1;
  if (!LuaModelLookup(L, index, where, &slot))
    luaL_error(L, "%s: no model is called %s", where,
               lua_type(L, index) == LUA_TSTRING ? lua_tostring(L, index) : "?");
  return slot;
}

int32 LuaScriptModelSlot(int32 id) {
  int32 slot = id;
  const char *name = nil;
  if (id < 0) {
    // every negative id is within the model table, and a wild one is not a
    // model slot at all rather than a number to negate into one
    if (id <= -MODELINFOSIZE)
      return id;
    slot = -id;
    CBaseModelInfo *info = CModelInfo::GetModelInfo(slot);
    name = info != nil ? info->GetModelName() : nil;
  } else {
    name = CModelRegistry::BaseName(slot);
  }
  // The name resolves the model the script meant; the slot itself is what a
  // LOAD_SPECIAL_MODEL rename leaves, because the rename does not reach the
  // registry (the model is still in the slot it was streamed into).
  int32 found = name != nil ? CModelRegistry::Find(name) : -1;
  return found >= 0 ? found : slot;
}

// models.baseName(id): the name the base game's data gives the model with that
// number. nil when the number is not a base model's, which is what a script
// that made up an id gets.
static int l_models_basename(lua_State *L) {
  if (lua_type(L, 1) != LUA_TNUMBER) {
    lua_pushnil(L);
    return 1;
  }
  const char *name = CModelRegistry::BaseName((int32)lua_tointeger(L, 1));
  if (name == nil)
    lua_pushnil(L);
  else
    lua_pushstring(L, name);
  return 1;
}

// models.usedName(index): the model a script's special-model slot holds. The
// opcode that fills the slot (LOAD_SPECIAL_MODEL) renames the model in it
// (CStreaming::RequestSpecialModel), so the slot's own name is the answer, and
// that is what the converted script's "-index" model id means.
//
// The slot is a model slot, not a byte offset into anything, so the only bound
// is the model table's. An id the byte code's used-object table named without a
// LOAD_SPECIAL_MODEL in front of it (the yacht's -8, the office's -89) has no
// name left: that table was main.scm's, and each slot then answers with the
// model that lives in it.
static int l_models_usedname(lua_State *L) {
  int32 index = (int32)luaL_optinteger(L, 1, 0);
  if (index <= 0) {
    lua_pushnil(L);
    return 1;
  }
  PushNameOfSlot(L, index);
  return 1;
}

// models.nameOf(value): a model slot's name, or the name itself, so a save that
// was written when the space held numbers still reads back.
static int l_models_nameof(lua_State *L) {
  if (lua_type(L, 1) == LUA_TSTRING) {
    lua_pushvalue(L, 1);
    return 1;
  }
  if (lua_type(L, 1) != LUA_TNUMBER) {
    lua_pushnil(L);
    return 1;
  }
  PushNameOfSlot(L, (int32)lua_tointeger(L, 1));
  return 1;
}

// models.slotOf(name): the slot the model lives in now, or nil.
static int l_models_slotof(lua_State *L) {
  int32 slot = -1;
  if (!LuaModelLookup(L, 1, "models.slotOf", &slot)) {
    lua_pushnil(L);
    return 1;
  }
  lua_pushinteger(L, slot);
  return 1;
}

void OpenModelsAPI(lua_State *L) {
  static const luaL_Reg functions[] = {{"baseName", l_models_basename},
                                       {"usedName", l_models_usedname},
                                       {"nameOf", l_models_nameof},
                                       {"slotOf", l_models_slotof},
                                       {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "models");
}
