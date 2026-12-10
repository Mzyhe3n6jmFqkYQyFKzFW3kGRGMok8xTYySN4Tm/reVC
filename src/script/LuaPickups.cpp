#include "common.h"

#include "ModelIndices.h"
#include "LuaModels.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"
#include "Pickups.h"
#include "Script.h"
#include "World.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Pickups: what a script drops in the world, as Lua.
//
//   Pickups.money(x, y, z, quantity)          -> handle
//   Pickups.create(modelName, type, x, y, z, quantity)
//   Pickups.remove(handle)
//   if Pickups.isCollected(handle) then ... end
//   if Pickups.anyAt(x, y, z) then ... end
//
// The model is its name: a converted script's model number (or the negative
// LOAD_SPECIAL_MODEL slot it uses) is turned into one by scripts/core/cmd.lua.
// A z below the map floor means "on the ground here", the same rule the opcodes
// use, so a pickup dropped at a 2D position still lands on the street.

static CVector Position(lua_State *L, int first) {
  CVector pos;
  pos.x = (float)luaL_checknumber(L, first);
  pos.y = (float)luaL_checknumber(L, first + 1);
  pos.z = (float)luaL_checknumber(L, first + 2);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) + PICKUP_PLACEMENT_OFFSET;
  return pos;
}

static int l_pickups_create(lua_State *L) {
  int32 model = LuaModelSlot(L, 1, "pickups.create");
  int32 type = (int32)luaL_checkinteger(L, 2);
  CVector pos = Position(L, 3);
  uint32 quantity = (uint32)luaL_optinteger(L, 6, 0);

  // A pickup whose model this install does not have cannot be made; the
  // original code would have crashed on the nil model info.
  if (model < 0 || CModelInfo::GetModelInfo(model) == nil) {
    debug("pickups: no model for a pickup, skipped\n");
    lua_pushinteger(L, -1);
    return 1;
  }

  lua_pushinteger(L,
                  CPickups::GenerateNewOne(pos, model, (uint8)type, quantity));
  return 1;
}

static int l_pickups_money(lua_State *L) {
  CVector pos = Position(L, 1);
  uint32 quantity = (uint32)luaL_optinteger(L, 4, 0);

  lua_pushinteger(
      L, CPickups::GenerateNewOne(pos, MI_MONEY, PICKUP_MONEY, quantity));
  return 1;
}

static int l_pickups_remove(lua_State *L) {
  // RemovePickUp resolves the handle itself; doing it here first would hand it
  // an already-resolved index, which it then looks up as a handle - the reason
  // remove used to do nothing.
  int32 handle = (int32)luaL_checkinteger(L, 1);
  bool removed = CPickups::RemovePickUp(handle);
  debug("pickups: remove %d -> %s\n", handle, removed ? "removed" : "nothing");
  lua_pushboolean(L, removed);
  return 1;
}

static int l_pickups_iscollected(lua_State *L) {
  lua_pushboolean(
      L, CPickups::IsPickUpPickedUp((int32)luaL_checkinteger(L, 1)) != 0);
  return 1;
}

static int l_pickups_anyat(lua_State *L) {
  CVector pos;
  pos.x = (float)luaL_checknumber(L, 1);
  pos.y = (float)luaL_checknumber(L, 2);
  pos.z = (float)luaL_checknumber(L, 3);
  lua_pushboolean(L, CPickups::TestForPickupsInBubble(pos, 0.5f));
  return 1;
}

void OpenPickupsAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"create", l_pickups_create}, {"money", l_pickups_money},
      {"remove", l_pickups_remove}, {"isCollected", l_pickups_iscollected},
      {"anyAt", l_pickups_anyat},   {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "pickups");
}
