#include "common.h"

#include "PlayerInfo.h"
#include "Stats.h"
#include "World.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Stats: the numbers a script reports to the player's record, as Lua. Every one
// of these is one call, so the names follow the engine and the opcodes that
// used to be the only way to reach them become plain Lua calls.
//
// The money is the player's own purse, not a statistic: the index is a player
// slot, the way the score opcodes take it.

static int32 Count(lua_State *L, int index) {
  return (int32)luaL_checkinteger(L, index);
}

static CPlayerInfo *PlayerAt(lua_State *L, int index) {
  int32 player = Count(L, index);
  if (player < 0 || player >= NUMPLAYERS)
    luaL_error(L, "stats: %d is not a player slot", player);
  return &CWorld::Players[player];
}

// STORE_SCORE: the money the player has.
static int l_stats_money(lua_State *L) {
  lua_pushinteger(L, PlayerAt(L, 1)->m_nMoney);
  return 1;
}

// ADD_SCORE is a plain addition that stops at zero; a setter is what a script
// that already worked the amount out needs, and it stops at zero the same way.
static int l_stats_setmoney(lua_State *L) {
  int32 amount = Count(L, 2);
  PlayerAt(L, 1)->m_nMoney = amount < 0 ? 0 : amount;
  return 0;
}

static int l_stats_moneyspentonclothes(lua_State *L) {
  CStats::MoneySpentOnFashion(Count(L, 1));
  return 0;
}

static int l_stats_moneyspentonweapons(lua_State *L) {
  CStats::MoneySpentOnWeapons(Count(L, 1));
  return 0;
}

static int l_stats_moneyspentonproperty(lua_State *L) {
  CStats::MoneySpentOnProperty(Count(L, 1));
  return 0;
}

static int l_stats_assesinations(lua_State *L) {
  CStats::NumOfAssassinations(Count(L, 1));
  return 0;
}

static int l_stats_pizzasdelivered(lua_State *L) {
  CStats::NumOfPizzasDelivered(Count(L, 1));
  return 0;
}

static int l_stats_icecreamsold(lua_State *L) {
  CStats::NumOfIceCreamSold(Count(L, 1));
  return 0;
}

static int l_stats_storesknockedoff(lua_State *L) {
  CStats::NumOfStoresKnockedOff(Count(L, 1));
  return 0;
}

static int l_stats_bloodringkills(lua_State *L) {
  CStats::AddNumBloodRingKills(Count(L, 1));
  return 0;
}

static int l_stats_bloodringtime(lua_State *L) {
  CStats::LongestTimeInBloodRing(Count(L, 1));
  return 0;
}

static int l_stats_propertyowned(lua_State *L) {
  CStats::AddPropertyAsOwned(Count(L, 1));
  return 0;
}

static int l_stats_totalkillfrenzies(lua_State *L) {
  CStats::SetTotalNumberKillFrenzies(Count(L, 1));
  return 0;
}

static int l_stats_totalmissions(lua_State *L) {
  CStats::SetTotalNumberMissions(Count(L, 1));
  return 0;
}

static int l_stats_fastesttime(lua_State *L) {
  CStats::RegisterFastestTime(Count(L, 1), Count(L, 2));
  return 0;
}

static int l_stats_highestscore(lua_State *L) {
  CStats::RegisterHighestScore(Count(L, 1), Count(L, 2));
  return 0;
}

static int l_stats_bestposition(lua_State *L) {
  CStats::RegisterBestPosition(Count(L, 1), Count(L, 2));
  return 0;
}

static int l_stats_criminalcaught(lua_State *L) {
  (void)L;
  CStats::AnotherCriminalCaught();
  return 0;
}

static int l_stats_lifesaved(lua_State *L) {
  (void)L;
  CStats::AnotherLifeSavedWithAmbulance();
  return 0;
}

static int l_stats_fireextinguished(lua_State *L) {
  (void)L;
  CStats::AnotherFireExtinguished();
  return 0;
}

static int l_stats_killfrenzypassed(lua_State *L) {
  (void)L;
  CStats::AnotherKillFrenzyPassed();
  return 0;
}

static int l_stats_missionpassed(lua_State *L) {
  (void)L;
  CStats::CheckPointReachedSuccessfully();
  return 0;
}

static int l_stats_ambulancelevel(lua_State *L) {
  CStats::RegisterLevelAmbulanceMission(Count(L, 1));
  return 0;
}

static int l_stats_firelevel(lua_State *L) {
  CStats::RegisterLevelFireMission(Count(L, 1));
  return 0;
}

static int l_stats_vigilantelevel(lua_State *L) {
  CStats::RegisterLevelVigilanteMission(Count(L, 1));
  return 0;
}

static int l_stats_progress(lua_State *L) {
  (void)L;
  lua_pushnumber(L, CStats::GetPercentageProgress());
  return 1;
}

void OpenStatsAPI(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"money", l_stats_money},
      {"setMoney", l_stats_setmoney},
      {"moneySpentOnClothes", l_stats_moneyspentonclothes},
      {"moneySpentOnWeapons", l_stats_moneyspentonweapons},
      {"moneySpentOnProperty", l_stats_moneyspentonproperty},
      {"assassinations", l_stats_assesinations},
      {"pizzasDelivered", l_stats_pizzasdelivered},
      {"iceCreamSold", l_stats_icecreamsold},
      {"storesKnockedOff", l_stats_storesknockedoff},
      {"bloodRingKills", l_stats_bloodringkills},
      {"bloodRingTime", l_stats_bloodringtime},
      {"propertyOwned", l_stats_propertyowned},
      {"totalKillFrenzies", l_stats_totalkillfrenzies},
      {"totalMissions", l_stats_totalmissions},
      {"fastestTime", l_stats_fastesttime},
      {"highestScore", l_stats_highestscore},
      {"bestPosition", l_stats_bestposition},
      {"criminalCaught", l_stats_criminalcaught},
      {"lifeSaved", l_stats_lifesaved},
      {"fireExtinguished", l_stats_fireextinguished},
      {"killFrenzyPassed", l_stats_killfrenzypassed},
      {"missionPassed", l_stats_missionpassed},
      {"ambulanceLevel", l_stats_ambulancelevel},
      {"fireLevel", l_stats_firelevel},
      {"vigilanteLevel", l_stats_vigilantelevel},
      {"progress", l_stats_progress},
      {nil, nil}};

  lua_newtable(L);
  luaL_setfuncs(L, functions, 0);
  lua_setglobal(L, "stats");
}
