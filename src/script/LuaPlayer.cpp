#include "common.h"

#include "Ped.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "World.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Player: what a script changes about the player, as Lua.
//
//   Player.setWanted(0, 3)        -- player index, level
//   Player.wanted(0)             -> 3
//   Player.fireProof(0, true)
//   local x, y, z = Player.coords(0)
//   Player.health(0)             -> 100
//   Player.setHealth(0, 50)
//   local handle = Player.ped(0)
//
// The index is the same one the opcodes take: 0 is the player, 1 the second
// one in a two player game. A question about the player as a ped (is he
// playing, how much health has he) needs that index, because game.player() is
// only the player in focus.

static CPlayerInfo *At(lua_State *L, int index) {
  int32 player = (int32)luaL_checkinteger(L, index);
  if (player < 0 || player >= NUMPLAYERS)
    luaL_error(L, "Player: %d is not a player slot", player);
  return &CWorld::Players[player];
}

// The ped of a player: the opcodes that touch one asserted it, and the player
// has none between a death and the respawn.
static CPlayerPed *PlayerPed(lua_State *L, int index) {
  CPlayerInfo *info = At(L, index);
  if (info->m_pPed == nil)
    luaL_error(L, "Player: %d has no ped", (int32)luaL_checkinteger(L, index));
  return info->m_pPed;
}

static int l_player_setwanted(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  info->m_pPed->SetWantedLevel((int32)luaL_checkinteger(L, 2));
  return 0;
}

static int l_player_setwantednodrop(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  info->m_pPed->SetWantedLevelNoDrop((int32)luaL_checkinteger(L, 2));
  return 0;
}

static int l_player_clearwanted(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  info->m_pPed->SetWantedLevel(0);
  return 0;
}

static int l_player_wanted(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  lua_pushinteger(L, info->m_pPed->m_pWanted->GetWantedLevel());
  return 1;
}

// The ped the player is, as the handle a script passes around, or nil when the
// player has none (dead, between a wasted and the respawn).
static int l_player_ped(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  if (info->m_pPed == nil) {
    lua_pushnil(L);
    return 1;
  }
  lua_pushinteger(L, CPools::GetPedPool()->GetIndex(info->m_pPed));
  return 1;
}

// IS_PLAYER_PLAYING: is this player in the game at all, as opposed to wasted,
// busted or in the middle of a critical mission's restart.
static int l_player_isplaying(lua_State *L) {
  lua_pushboolean(L, At(L, 1)->m_WBState == WBSTATE_PLAYING);
  return 1;
}

// GET_PLAYER_HEALTH: the health he has left, not the maximum he was given.
static int l_player_health(lua_State *L) {
  lua_pushnumber(L, PlayerPed(L, 1)->m_fHealth);
  return 1;
}

// SET_PLAYER_HEALTH: the opcode's own clamp - the new health is never above
// the maximum - and a zero is left to the game's own death handling, which is
// what the byte code relied on. (SET_CHAR_HEALTH's zero kills a character on
// the spot; this is the player's health and not that.)
static int l_player_sethealth(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  PlayerPed(L, 1)->m_fHealth =
      Min((float)luaL_checknumber(L, 2), (float)info->m_nMaxHealth);
  return 0;
}

// The most health he can be given. The engine keeps it as a byte.
static int l_player_getmaxhealth(lua_State *L) {
  lua_pushinteger(L, At(L, 1)->m_nMaxHealth);
  return 1;
}

// SET_PLAYER_MAX_HEALTH's own maximum, without the health refill
// INCREASE_MAX_HEALTH does: a health above the new maximum comes down with it,
// so a player is never above what a script says is his best.
static int l_player_setmaxhealth(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  int32 value = (int32)luaL_checkinteger(L, 2);
  if (value < 0)
    value = 0;
  if (value > 255)
    value = 255;
  info->m_nMaxHealth = (uint8)value;
  if (info->m_pPed != nil &&
      info->m_pPed->m_fHealth > (float)info->m_nMaxHealth)
    info->m_pPed->m_fHealth = (float)info->m_nMaxHealth;
  return 0;
}

static int l_player_fireproof(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  info->m_bFireproof = lua_toboolean(L, 2) != 0;
  return 0;
}

// The opcode raises the maximum and fills the player to it. player.maxHealth is
// this increase (INCREASE_MAX_HEALTH, and cmd.INCREASE_PLAYER_MAX_HEALTH calls
// it); the plain maximum is player.getMaxHealth.
static int l_player_maxhealth(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  info->m_nMaxHealth += (uint8)luaL_checkinteger(L, 2);
  info->m_pPed->m_fHealth = info->m_nMaxHealth;
  return 0;
}

static int l_player_maxarmour(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  info->m_nMaxArmour += (uint8)luaL_checkinteger(L, 2);
  info->m_pPed->m_fArmour = info->m_nMaxArmour;
  return 0;
}

static int l_player_coords(lua_State *L) {
  CPlayerInfo *info = At(L, 1);
  CVector pos;
  if (info->m_pPed->bInVehicle)
    pos = info->m_pPed->m_pMyVehicle->GetPosition();
  else
    pos = info->m_pPed->GetPosition();

  lua_pushnumber(L, pos.x);
  lua_pushnumber(L, pos.y);
  lua_pushnumber(L, pos.z);
  return 3;
}

void OpenPlayerAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"ped", l_player_ped},
      {"isPlaying", l_player_isplaying},
      {"health", l_player_health},
      {"setHealth", l_player_sethealth},
      {"getMaxHealth", l_player_getmaxhealth},
      {"setMaxHealth", l_player_setmaxhealth},
      {"setWanted", l_player_setwanted},
      {"setWantedNoDrop", l_player_setwantednodrop},
      {"clearWanted", l_player_clearwanted},
      {"wanted", l_player_wanted},
      {"fireProof", l_player_fireproof},
      {"maxHealth", l_player_maxhealth},
      {"maxArmour", l_player_maxarmour},
      {"coords", l_player_coords},
      {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "player");
}
