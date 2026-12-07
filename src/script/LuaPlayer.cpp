#include "common.h"

#include "PlayerInfo.h"
#include "World.h"
#include "Ped.h"
#include "PlayerPed.h"
#include "Wanted.h"
#include "Vehicle.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

// Player: what a script changes about the player, as Lua.
//
//   Player.setWanted(0, 3)        -- player index, level
//   Player.wanted(0)             -> 3
//   Player.fireProof(0, true)
//   local x, y, z = Player.coords(0)
//
// The index is the same one the opcodes take: 0 is the player, 1 the second
// one in a two player game.

static CPlayerInfo *
At(lua_State *L, int index)
{
	int32 player = (int32)luaL_checkinteger(L, index);
	if(player < 0 || player >= NUMPLAYERS)
		luaL_error(L, "Player: %d is not a player slot", player);
	return &CWorld::Players[player];
}

static int
l_player_setwanted(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	info->m_pPed->SetWantedLevel((int32)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_player_setwantednodrop(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	info->m_pPed->SetWantedLevelNoDrop((int32)luaL_checkinteger(L, 2));
	return 0;
}

static int
l_player_clearwanted(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	info->m_pPed->SetWantedLevel(0);
	return 0;
}

static int
l_player_wanted(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	lua_pushinteger(L, info->m_pPed->m_pWanted->GetWantedLevel());
	return 1;
}

static int
l_player_fireproof(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	info->m_bFireproof = lua_toboolean(L, 2) != 0;
	return 0;
}

// The opcode raises the maximum and fills the player to it.
static int
l_player_maxhealth(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	info->m_nMaxHealth += (uint8)luaL_checkinteger(L, 2);
	info->m_pPed->m_fHealth = info->m_nMaxHealth;
	return 0;
}

static int
l_player_maxarmour(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	info->m_nMaxArmour += (uint8)luaL_checkinteger(L, 2);
	info->m_pPed->m_fArmour = info->m_nMaxArmour;
	return 0;
}

static int
l_player_coords(lua_State *L)
{
	CPlayerInfo *info = At(L, 1);
	CVector pos;
	if(info->m_pPed->bInVehicle)
		pos = info->m_pPed->m_pMyVehicle->GetPosition();
	else
		pos = info->m_pPed->GetPosition();

	lua_pushnumber(L, pos.x);
	lua_pushnumber(L, pos.y);
	lua_pushnumber(L, pos.z);
	return 3;
}

void
OpenPlayerAPI(lua_State *L)
{
	static const luaL_Reg functions[] = {
		{ "setWanted",		l_player_setwanted },
		{ "setWantedNoDrop",	l_player_setwantednodrop },
		{ "clearWanted",	l_player_clearwanted },
		{ "wanted",		l_player_wanted },
		{ "fireProof",		l_player_fireproof },
		{ "maxHealth",		l_player_maxhealth },
		{ "maxArmour",		l_player_maxarmour },
		{ "coords",		l_player_coords },
		{ nil, nil }
	};

	lua_newtable(L);
	luaL_setfuncs(L, functions, 0);
	lua_setglobal(L, "player");
}
