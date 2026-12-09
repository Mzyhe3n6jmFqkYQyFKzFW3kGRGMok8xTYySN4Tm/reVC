#include "common.h"

#include "LuaCmdExports.h"
#include "LuaModels.h"
#include "ScriptThreads.h"

#include "ModelRegistry.h"

#include "Script.h"
#include "ScriptCommands.h"

#include "Bike.h"
#include "BulletInfo.h"
#include "CarCtrl.h"
#include "Cranes.h"
#include "Credits.h"
#include "CutsceneMgr.h"
#include "DMAudio.h"
#include "FileMgr.h"
#include "Fire.h"
#include "Frontend.h"
#include "Gangs.h"
#include "Garages.h"
#include "General.h"
#ifdef MISSION_REPLAY
#include "GenericGameStorage.h"
#endif
#include "CarAI.h"
#include "Fluff.h"
#include "GameLogic.h"
#include "Messages.h"
#include "Pad.h"
#include "Particle.h"
#include "PathFind.h"
#include "Phones.h"
#include "Pickups.h"
#include "Pools.h"
#include "Population.h"
#include "Record.h"
#include "Remote.h"
#include "Replay.h"
#include "Restart.h"
#include "SpecialFX.h"
#include "Sprite.h"
#include "Stats.h"
#include "Streaming.h"
#include "Weather.h"
#include "Zones.h"
#include "main.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Opcodes 1000..1199: the command bodies of that block, as methods on their
// modules.
//
// Each function here is one command's body, with the arguments read from the
// call instead of the old parameter block and the results pushed instead of
// stored, and is added to the module and method the generated Lua wrapper
// (gamefiles/scripts/core/cmd/generated/NNNN_MMMM.lua) calls.
//
// Three things needed a decision rather than a copy:
//
//   1166/1167 GET_FIRST/NEXT_PICKUP_COORDS shared one body, which walked the
//   pickup list with a static position. The two bodies here share the same
//   static, so first starts over and next carries on, as the command did.
//
//   1111 IS_PLAYER_TARGETTING_CHAR and 1129 GET_RANDOM_COP_IN_AREA called
//   member helpers (the screen-space aim test is inline, the cop model test is
//   CRunningScript::ThisIsAValidRandomCop). A Cmd method has no script object,
//   so the cop model test is repeated here; the aim test reads and writes the
//   same static tick counter the case body used.
//
//   1196 IS_PLAYER_IN_ANY_PLANE answers with VEHICLE_APPEARANCE_HELI. That is
//   what the case body compares against, so it is kept, not "fixed".
//
// The block's dead cases that are still dead, and why:
//
//   1000 FLASH_RADAR_BLIP wants a blip to flash, and the radar here keeps only
//   the dim flag, not a flash timer.
//   1016 GET_BODY_CAST_HEALTH returns CObject::nBodyCastHealth, a field this
//   build has commented out (the body-cast damage is #if 0 too).
//   1030 REGISTER_LONGEST_DODO_FLIGHT has no CStats call or field left in this
//   build.
//   1047 LOAD_AND_LAUNCH_MISSION_INTERNAL loaded byte-code out of
//   MultiScriptArray and started it with StartNewScript; the Lua scheduler
//   replaced StartNewScript, and the converted scripts start missions through
//   script.startMission. (1046 LOAD_AND_LAUNCH_MISSION is the empty case the
//   engine had, and is a no-op above.)
//   1052 SET_CHAR_SAY switches on SCRIPT_SOUND_* ids and names
//   SOUND_AMMUNATION_WELCOME_* voices that this build's sound list lacks.
//   1158 REPLAY needs CReplay::TriggerPlaybackLastCoupleOfSeconds, which is
//   private; the public TriggerPlayback takes neither the start time nor the
//   slow-motion value.
//   1187/1188/1198/1199 the var/lvar comparisons and the constant stores are
//   byte-code variable space, which utils/scm2lua.py turns into Lua
//   comparisons and scm.setInt; no Lua script calls them.

// The character a handle names, or a Lua error: every opcode body below
// asserted the pointer, and the assert is the error. A negative handle is not
// an index and the pool would read behind its own flags for one, so it fails
// the same way an empty slot does.
static CPed *PedAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  if (ped == nil)
    luaL_error(L, "cmd: ped handle %d is gone", handle);
  return ped;
}

static CVehicle *VehicleAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CVehicle *vehicle =
      handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  if (vehicle == nil)
    luaL_error(L, "cmd: vehicle handle %d is gone", handle);
  return vehicle;
}

static CObject *ObjectAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CObject *object = handle >= 0 ? CPools::GetObjectPool()->GetAt(handle) : nil;
  if (object == nil)
    luaL_error(L, "cmd: object handle %d is gone", handle);
  return object;
}

// A player slot, checked the way the engine's own players array is indexed:
// anything outside it is an error rather than a read past the array.
static int32 PlayerSlot(lua_State *L, int index) {
  int32 slot = (int32)luaL_checkinteger(L, index);
  if (slot < 0 || slot >= NUMPLAYERS)
    luaL_error(L, "cmd: %d is not a player slot", slot);
  return slot;
}

static CPlayerPed *PlayerPedAt(lua_State *L, int index) {
  int32 slot = PlayerSlot(L, index);
  CPlayerPed *ped = CWorld::Players[slot].m_pPed;
  if (ped == nil)
    luaL_error(L, "cmd: player %d has no ped", slot);
  return ped;
}

static CVector VectorAt(lua_State *L, int first) {
  CVector v;
  v.x = (float)luaL_checknumber(L, first);
  v.y = (float)luaL_checknumber(L, first + 1);
  v.z = (float)luaL_checknumber(L, first + 2);
  return v;
}

// ---------------------------------------------------------------------------
// Peds

// 1009 SET_THREAT_FOR_PED_TYPE and 1010 CLEAR_THREAT_FOR_PED_TYPE: the two bit
// sets a ped type's threat list is written with.
static int l_peds_setthreatfortype(lua_State *L) {
  CPedType::AddThreat((int)luaL_checkinteger(L, 1),
                      (int)luaL_checkinteger(L, 2));
  return 0;
}

static int l_peds_clearthreatfortype(lua_State *L) {
  CPedType::RemoveThreat((int)luaL_checkinteger(L, 1),
                         (int)luaL_checkinteger(L, 2));
  return 0;
}

// 1041 SET_CHAR_USE_PEDNODE_SEEK: the flag, and with it the node he was
// walking to is forgotten so the next seek starts afresh.
static int l_peds_setusepednodeseek(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 on = (int32)luaL_checkinteger(L, 2);
  if (on)
    ped->m_pNextPathNode = nil;
  ped->bUsePedNodeSeek = !!on;
  return 0;
}

// 1022 SET_CHAR_MONEY: what the character drops when he is killed, and the
// flag that says a script gave it (the population's own money is replaced).
static int l_peds_setmoney(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 amount = (int32)luaL_checkinteger(L, 2);
  ped->m_nPedMoney = amount;
  ped->bMoneyHasBeenGivenByScript = true;
  return 0;
}

// 1075 SET_CHAR_IS_CHRIS_CRIMINAL: whether killing him counts as Chris' kind
// of criminal.
static int l_peds_setischriscriminal(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->bChrisCriminal = !!luaL_checkinteger(L, 2);
  return 0;
}

// 1094 SET_CHAR_SUFFERS_CRITICAL_HITS: the argument is "suffers", the field is
// "no critical hits", so it is inverted.
static int l_peds_setsufferscriticalhits(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->bNoCriticalHits = (luaL_checkinteger(L, 2) == 0);
  return 0;
}

// 1096 IS_CHAR_SITTING_IN_CAR and 1097 IS_CHAR_SITTING_IN_ANY_CAR: driving,
// not on the way out of the car, and in the car that was named (or any).
static int l_peds_issittingincar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  lua_pushboolean(L, ped->GetPedState() == PED_DRIVING &&
                         ped->m_objective != OBJECTIVE_LEAVE_CAR &&
                         ped->m_pMyVehicle == vehicle);
  return 1;
}

static int l_peds_issittinginanycar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->GetPedState() == PED_DRIVING &&
                         ped->m_objective != OBJECTIVE_LEAVE_CAR);
  return 1;
}

// 1099 IS_CHAR_ON_FOOT: not in a car, and not walking to one either. "On foot"
// is the objective as much as it is the seat.
static int l_peds_isonfoot(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, !ped->bInVehicle &&
                         ped->m_objective != OBJECTIVE_ENTER_CAR_AS_PASSENGER &&
                         ped->m_objective != OBJECTIVE_ENTER_CAR_AS_DRIVER);
  return 1;
}

// 1124 ATTACH_CHAR_TO_CAR: put the character on the car, in the car's own
// space, with the offset the script gives in its coordinates.
static int l_peds_attachtocar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  CVector offset = VectorAt(L, 3);
  int32 offsetBone = (int32)luaL_checkinteger(L, 6);
  float rotation = (float)luaL_checknumber(L, 7);
  int32 weapon = (int32)luaL_checkinteger(L, 8);
  ped->AttachPedToEntity(vehicle, offset, offsetBone, DEGTORAD(rotation),
                         (eWeaponType)weapon);
  return 0;
}

// 1125 DETACH_CHAR_FROM_CAR: only a character that is attached to something is
// detached; a handle that is gone, or a character standing on his own, does
// nothing, as the case body did.
static int l_peds_detachfromcar(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  if (ped && ped->m_attachedTo)
    ped->DettachPedFromEntity();
  return 0;
}

// 1127 CLEAR_CHAR_LAST_WEAPON_DAMAGE: who last hurt him is forgotten. A handle
// that is gone is logged and skipped.
static int l_peds_clearlastweapondamage(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  if (ped)
    ped->m_lastWepDam = -1;
  else
    debug("CLEAR_CHAR_LAST_WEAPON_DAMAGE - Character doesn't exist\n");
  return 0;
}

// ThisIsAValidRandomCop, which is a member of CRunningScript for no reason (it
// reads nothing but its arguments). A Cmd method has no script object, so the
// test is repeated here.
static bool IsAValidRandomCop(uint32 mi, int cop, int swat, int fbi, int army,
                              int miami) {
  int32 _mi = mi;
  if (_mi == MI_COP) {
    if (cop)
      return true;
  } else if (_mi == MI_SWAT) {
    if (swat)
      return true;
  } else if (_mi == MI_FBI) {
    if (fbi)
      return true;
  } else if (_mi == MI_ARMY) {
    if (army)
      return true;
  } else {
    if (_mi >= MI_VICE1 && _mi <= MI_VICE8 && miami)
      return true;
  }
  return false;
}

// 1129 GET_RANDOM_COP_IN_AREA: a cop of one of the wanted kinds inside the
// box, near the player in height, not one the command already handed out. He
// becomes a mission character, counts as one, and goes on the cleanup list
// when the calling script is a mission. -1 when there is none.
static int l_peds_getrandomcopinarea(lua_State *L) {
  int32 ped_handle = -1;
  CVector pos = FindPlayerCoors();
  float x1 = (float)luaL_checknumber(L, 1);
  float y1 = (float)luaL_checknumber(L, 2);
  float x2 = (float)luaL_checknumber(L, 3);
  float y2 = (float)luaL_checknumber(L, 4);
  int32 cop = (int32)luaL_checkinteger(L, 5);
  int32 swat = (int32)luaL_checkinteger(L, 6);
  int32 fbi = (int32)luaL_checkinteger(L, 7);
  int32 army = (int32)luaL_checkinteger(L, 8);
  int32 miami = (int32)luaL_checkinteger(L, 9);
  int32 i = CPools::GetPedPool()->GetSize();
  while (--i && ped_handle == -1) {
    CPed *ped = CPools::GetPedPool()->GetSlot(i);
    if (!ped)
      continue;
    if (CTheScripts::LastRandomPedId == CPools::GetPedPool()->GetIndex(ped))
      continue;
    if (ped->m_nPedType != PEDTYPE_COP)
      continue;
    if (!IsAValidRandomCop(ped->GetModelIndex(), cop, swat, fbi, army, miami))
      continue;
    if (ped->CharCreatedBy != RANDOM_CHAR)
      continue;
    if (!ped->IsPedInControl() && ped->GetPedState() != PED_DRIVING &&
        ped->GetPedState() != PED_ABSEIL)
      continue;
    if (ped->bRemoveFromWorld)
      continue;
    if (ped->bFadeOut)
      continue;
    if (ped->bIsLeader || ped->m_leader)
      continue;
    if (!ped->IsWithinArea(x1, y1, x2, y2))
      continue;
    if (pos.z - COP_PED_FIND_Z_OFFSET > ped->GetPosition().z)
      continue;
    if (pos.z + COP_PED_FIND_Z_OFFSET < ped->GetPosition().z)
      continue;
    ped_handle = CPools::GetPedPool()->GetIndex(ped);
    CTheScripts::LastRandomPedId = ped_handle;
    ped->CharCreatedBy = MISSION_CHAR;
    ped->bRespondsToThreats = false;
    ++CPopulation::ms_nTotalMissionPeds;
    if (CScriptThreads::CurrentIsMission())
      CTheScripts::MissionCleanUp.AddEntityToList(ped_handle, CLEANUP_CHAR);
  }
  lua_pushinteger(L, ped_handle);
  return 1;
}

// 1131 SET_CHAR_OBJ_FLEE_CAR: run from the car, and the "objective passed"
// answer starts over as false.
static int l_peds_setobjfleecar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  ped->bScriptObjectiveCompleted = false;
  ped->SetObjective(OBJECTIVE_FLEE_CAR, vehicle);
  return 0;
}

// 1136 GET_CURRENT_CHAR_WEAPON: the type in his hand, which is the slot index
// the game uses for a weapon id.
static int l_peds_getcurrentweapon(lua_State *L) {
  lua_pushinteger(L, PedAt(L, 1)->GetWeapon()->m_eWeaponType);
  return 1;
}

// 1146 IS_CHAR_ON_ANY_BIKE: in a vehicle, and the vehicle looks like a bike.
static int l_peds_isonanybike(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_BIKE);
  return 1;
}

// 1152 CAN_CHAR_SEE_DEAD_CHAR: whether any of the characters near him is dead,
// of the type asked about, and in his line of sight.
static int l_peds_canseedead(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 pedtype = (int32)luaL_checkinteger(L, 2);
  bool can = false;
  for (int i = 0; i < ped->m_numNearPeds; i++) {
    CPed *testPed = ped->m_nearPeds[i];
    if (testPed->m_fHealth <= 0.0f && testPed->m_nPedType == pedtype &&
        ped->OurPedCanSeeThisOne(testPed))
      can = true;
  }
  lua_pushboolean(L, can);
  return 1;
}

// 1155 SET_CHAR_CEASE_ATTACK_TIMER: how long he goes on attacking after the
// threat is gone.
static int l_peds_setceaseattacktimer(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  uint32 time = (uint32)luaL_checkinteger(L, 2);
  ped->m_ceaseAttackTimer = time;
  return 0;
}

// 1161 SHUT_CHAR_UP: the argument is "shut up", the engine's flag is "talking",
// so it is inverted.
static int l_peds_shutup(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  DMAudio.SetPedTalkingStatus(ped, luaL_checkinteger(L, 2) == 0);
  return 0;
}

// 1167 REMOVE_ALL_CHAR_WEAPONS: every slot emptied at once.
static int l_peds_removeallweapons(lua_State *L) {
  PedAt(L, 1)->ClearWeapons();
  return 0;
}

// 1189 GET_DEAD_CHAR_PICKUP_COORDS: where his corpse would drop its pickup,
// which is what the game asks before it creates one.
static int l_peds_getdeadpickupcoords(lua_State *L) {
  CPed *target = PedAt(L, 1);
  CVector pos;
  target->CreateDeadPedPickupCoors(&pos.x, &pos.y, &pos.z);
  lua_pushnumber(L, pos.x);
  lua_pushnumber(L, pos.y);
  lua_pushnumber(L, pos.z);
  return 3;
}

// 1191..1196 IS_CHAR_IN_ANY_BOAT/HELI/PLANE and the player forms: the vehicle
// appearance, which is the model's handling flags, not the class.
static int l_peds_isinanyboat(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_BOAT);
  return 1;
}

static int l_peds_isinanyheli(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_HELI);
  return 1;
}

static int l_peds_isinanyplane(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_PLANE);
  return 1;
}

// 1197 IS_CHAR_IN_WATER: a handle that is gone is not in water, which is the
// one place this command treated a dead handle as an answer.
static int l_peds_isinwater(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  lua_pushboolean(L, ped && ped->bIsInWater);
  return 1;
}

// 1001 IS_CHAR_IN_CONTROL: the character's own control state.
static int l_peds_isincontrol(lua_State *L) {
  lua_pushboolean(L, PedAt(L, 1)->IsPedInControl());
  return 1;
}

// 1020 SET_CHAR_STAYS_IN_CURRENT_LEVEL: the level he belongs to, or the generic
// one that lets a zone change move him.
static int l_peds_setstaysincurrentlevel(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->m_nZoneLevel = luaL_checkinteger(L, 2)
                          ? CTheZones::GetLevelFromPosition(&ped->GetPosition())
                          : LEVEL_GENERIC;
  return 0;
}

// 1023 INCREASE_CHAR_MONEY: added to the money he already drops, cut down to
// the field's own width as the case body's addition was.
static int l_peds_increasemoney(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 amount = (int32)luaL_checkinteger(L, 2);
  ped->m_nPedMoney = (uint16)(ped->m_nPedMoney + amount);
  return 0;
}

// 1040 SET_GANG_PED_MODEL_PREFERENCE: the gang and the model preference its
// members pick.
static int l_peds_setgangmodelpreference(lua_State *L) {
  CGangs::SetGangPedModelOverride((int16)luaL_checkinteger(L, 1),
                                  (int8)luaL_checkinteger(L, 2));
  return 0;
}

// 1063 MARK_PED_ROADS_BETWEEN_LEVELS: the ped-node box, its corners put in
// order one axis at a time.
static int l_peds_markroadsbetweenlevels(lua_State *L) {
  float infX = (float)luaL_checknumber(L, 1);
  float infY = (float)luaL_checknumber(L, 2);
  float infZ = (float)luaL_checknumber(L, 3);
  float supX = (float)luaL_checknumber(L, 4);
  float supY = (float)luaL_checknumber(L, 5);
  float supZ = (float)luaL_checknumber(L, 6);
  if (infX > supX) {
    infX = (float)luaL_checknumber(L, 4);
    supX = (float)luaL_checknumber(L, 1);
  }
  if (infY > supY) {
    infY = (float)luaL_checknumber(L, 5);
    supY = (float)luaL_checknumber(L, 2);
  }
  if (infZ > supZ) {
    infZ = (float)luaL_checknumber(L, 6);
    supZ = (float)luaL_checknumber(L, 3);
  }
  ThePaths.PedMarkRoadsBetweenLevelsInArea(infX, supX, infY, supY, infZ, supZ);
  return 0;
}

// 1065 SET_CHAR_AVOID_LEVEL_TRANSITIONS: the case body read its second
// argument as the ped for the assert and then said "not implemented". A
// release build therefore never touched the character, and neither does this.
static int l_peds_setavoidleveltransitions(lua_State *L) {
  (void)L;
  return 0;
}

// 1066 IS_THREAT_FOR_PED_TYPE: whether the ped type has that threat bit.
static int l_peds_isthreatfortype(lua_State *L) {
  lua_pushboolean(L, CPedType::IsThreat((int)luaL_checkinteger(L, 1),
                                        (int)luaL_checkinteger(L, 2)));
  return 1;
}

// 1072 WARP_CHAR_INTO_CAR_AS_PASSENGER: the objective decides that
// WarpPedIntoCar takes a passenger seat; the command's seat number is not one
// CPed::WarpPedIntoCar takes, so he goes in the first free one.
static int l_peds_warpintocaraspassenger(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  (void)luaL_checkinteger(L, 3);
  ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_PASSENGER, vehicle);
  ped->WarpPedIntoCar(vehicle);
  return 0;
}

// 1074 GET_CHAR_IN_CAR_PASSENGER_SEAT: the handle in that passenger seat, or
// -1 for an empty one. The case body passed an empty seat to the pool anyway;
// that reads outside the pool, so the empty answer is the -1 here.
static int l_peds_getincarpassengerseat(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 seat = (int32)luaL_checkinteger(L, 2);
  if (seat < 0 || seat >= (int32)ARRAY_SIZE(vehicle->pPassengers))
    return luaL_error(L, "cmd: %d is not a passenger seat", seat);
  CPed *passenger = vehicle->pPassengers[seat];
  lua_pushinteger(L,
                  passenger ? CPools::GetPedPool()->GetIndex(passenger) : -1);
  return 1;
}

// 1080 SET_CHAR_IGNORE_LEVEL_TRANSITIONS: the ignore level, or the level he
// is standing on now when it is turned off.
static int l_peds_setignoreleveltransitions(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->m_nZoneLevel =
      luaL_checkinteger(L, 2)
          ? LEVEL_IGNORE
          : CTheZones::GetLevelFromPosition(&ped->GetPosition());
  return 0;
}

// 1130 GET_RANDOM_COP_IN_ZONE: a random cop inside the zone, near the player
// in height, not one the command already handed out. He becomes a mission
// character and counts as one. -1 when there is none.
//
// The case body used the four "which cop" flags in this block's area form
// (1129) but not here; they are read so a call with the wrong arity still
// fails, and then ignored, as the body did.
static int l_peds_getrandomcopinzone(lua_State *L) {
  CTheScripts::SetTextKey(luaL_checkstring(L, 1));
  char zone[KEY_LENGTH_IN_SCRIPT];
  CTheScripts::ReadTextLabelFromScript(zone);
  (void)luaL_checkinteger(L, 2);
  (void)luaL_checkinteger(L, 3);
  (void)luaL_checkinteger(L, 4);
  (void)luaL_checkinteger(L, 5);
  (void)luaL_checkinteger(L, 6);
  CTheScripts::SetTextKey(nil);

  int nZone = CTheZones::FindZoneByLabelAndReturnIndex(zone, ZONE_DEFAULT);
  CZone *pZone = CTheZones::GetNavigationZone(nZone);
  int32 ped_handle = -1;
  CVector pos = FindPlayerCoors();
  int i = CPools::GetPedPool()->GetSize();
  while (--i && ped_handle == -1) {
    CPed *ped = CPools::GetPedPool()->GetSlot(i);
    if (!ped)
      continue;
    if (CTheScripts::LastRandomPedId == CPools::GetPedPool()->GetIndex(ped))
      continue;
    if (ped->m_nPedType != PEDTYPE_COP)
      continue;
    if (ped->CharCreatedBy != RANDOM_CHAR)
      continue;
    if (!ped->IsPedInControl() && ped->GetPedState() != PED_DRIVING)
      continue;
    if (ped->bRemoveFromWorld)
      continue;
    if (ped->bFadeOut)
      continue;
    if (ped->bIsLeader || ped->m_leader)
      continue;
    if (!CTheZones::PointLiesWithinZone(&ped->GetPosition(), pZone))
      continue;
    if (pos.z - COP_PED_FIND_Z_OFFSET > ped->GetPosition().z)
      continue;
    if (pos.z + COP_PED_FIND_Z_OFFSET < ped->GetPosition().z)
      continue;
    ped_handle = CPools::GetPedPool()->GetIndex(ped);
    CTheScripts::LastRandomPedId = ped_handle;
    ped->CharCreatedBy = MISSION_CHAR;
    ped->bRespondsToThreats = false;
    ++CPopulation::ms_nTotalMissionPeds;
    if (CScriptThreads::CurrentIsMission())
      CTheScripts::MissionCleanUp.AddEntityToList(ped_handle, CLEANUP_CHAR);
  }
  lua_pushinteger(L, ped_handle);
  return 1;
}

// 1151 IS_CHAR_LYING_DOWN: the fallen-down flag the knocked-over animation
// leaves set.
static int l_peds_islyingdown(lua_State *L) {
  lua_pushboolean(L, PedAt(L, 1)->bFallenDown);
  return 1;
}

// 1050 GET_AMMO_IN_CHAR_WEAPON: the total in the slot the second argument
// names, but only while that slot holds a weapon of the same number - the
// test the case body made. An argument outside the slots is the 0 the failed
// test would have produced, rather than a read past the array.
static int l_peds_getammoinweapon(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 slot = (int32)luaL_checkinteger(L, 2);
  int32 ammo = 0;
  if (slot >= 0 && slot < TOTAL_WEAPON_SLOTS) {
    CWeapon *weapon = &ped->m_weapons[slot];
    if (weapon->m_eWeaponType == (eWeaponType)slot)
      ammo = weapon->m_nAmmoTotal;
  }
  lua_pushinteger(L, ammo);
  return 1;
}

// 1169 HAS_CHAR_GOT_WEAPON: whether any weapon slot carries that type.
static int l_peds_hasgotweapon(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 type = (int32)luaL_checkinteger(L, 2);
  bool found = false;
  for (int i = 0; i < TOTAL_WEAPON_SLOTS; i++) {
    if (ped->GetWeapon(i).m_eWeaponType == type) {
      found = true;
      break;
    }
  }
  lua_pushboolean(L, found);
  return 1;
}

// 1179 IS_CHAR_FOOT_DOWN: the standing flag, which the world clears when he
// is in the air.
static int l_peds_isfootdown(lua_State *L) {
  lua_pushboolean(L, PedAt(L, 1)->bIsStanding);
  return 1;
}

// ---------------------------------------------------------------------------
// Vehicles

// 1005 SET_UPSIDEDOWN_CAR_NOT_DAMAGED: a car on its roof does not take damage
// while this is on. The command is for cars only.
static int l_vehicles_setupsidedownnotdamaged(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  script_assert(vehicle->m_vehType == VEHICLE_TYPE_CAR);
  ((CAutomobile *)vehicle)->bNotDamagedUpsideDown =
      (luaL_checkinteger(L, 2) != 0);
  return 0;
}

// 1011 GET_CAR_COLOURS: the two colours it is painted. The opcode wrote them
// into two result slots; both are returned here.
static int l_vehicles_getcolours(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  lua_pushinteger(L, vehicle->m_currentColour1);
  lua_pushinteger(L, vehicle->m_currentColour2);
  return 2;
}

// 1013 SET_CAR_CAN_BE_DAMAGED: off also puts out the fire it has now.
static int l_vehicles_setcanbedamaged(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 on = (int32)luaL_checkinteger(L, 2);
  vehicle->bCanBeDamaged = on != 0;
  if (!on)
    vehicle->ExtinguishCarFire();
  return 0;
}

// 1024 and 1031 GET_OFFSET_FROM_OBJECT/CAR_IN_WORLD_COORDS: the offset turned
// by the entity's matrix and added to its position.
static int l_vehicles_getoffsetfrominworldcoords(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  CVector offset = VectorAt(L, 2);
  CVector result =
      Multiply3x3(vehicle->GetMatrix(), offset) + vehicle->GetPosition();
  lua_pushnumber(L, result.x);
  lua_pushnumber(L, result.y);
  lua_pushnumber(L, result.z);
  return 3;
}

// 1059 SET_CAR_TRACTION: the handling value, on a car or a bike - the two
// classes keep the same field separately.
static int l_vehicles_settraction(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  float traction = (float)luaL_checknumber(L, 2);
  script_assert(vehicle->m_vehType == VEHICLE_TYPE_CAR ||
                vehicle->m_vehType == VEHICLE_TYPE_BIKE);
  if (vehicle->m_vehType == VEHICLE_TYPE_CAR)
    ((CAutomobile *)vehicle)->m_fTraction = traction;
  else
    ((CBike *)vehicle)->m_fTraction = traction;
  return 0;
}

// 1064 SET_CAR_AVOID_LEVEL_TRANSITIONS: the autopilot stays on the level the
// car is on.
static int l_vehicles_setavoidleveltransitions(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  vehicle->AutoPilot.m_bStayInCurrentLevel = !!luaL_checkinteger(L, 2);
  return 0;
}

// 1073 IS_CAR_PASSENGER_SEAT_FREE: a seat that exists on the model and has
// nobody in it.
static int l_vehicles_ispassengerseatfree(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 seat = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(L, seat < vehicle->m_nNumMaxPassengers &&
                         vehicle->pPassengers[seat] == nil);
  return 1;
}

// 1089 GET_CAR_MODEL: the model it is, not the script's id for it.
static int l_vehicles_getmodel(lua_State *L) {
  lua_pushinteger(L, VehicleAt(L, 1)->GetModelIndex());
  return 1;
}

// 1093 ARE_ANY_CAR_CHEATS_ACTIVATED: whether one of the car cheats is on.
static int l_vehicles_areanycheatsactivated(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CVehicle::bAllDodosCheat || CVehicle::bCheat3 ||
                         CVehicle::bHoverCheat || CVehicle::bCheat8 ||
                         CVehicle::bCheat9);
  return 1;
}

// 1119 SET_ALL_OCCUPANTS_OF_CAR_LEAVE_CAR: everyone gets out, in the engine's
// own order and with its own delays.
static int l_vehicles_setallocupantsofleave(lua_State *L) {
  CCarAI::TellOccupantsToLeaveCar(VehicleAt(L, 1));
  return 0;
}

// 1126 SET_CAR_CHANGE_LANE: the argument is inverted - the script says
// "change lane", the autopilot field says "stay in the fast lane".
static int l_vehicles_setchangelane(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  vehicle->AutoPilot.m_bStayInFastLane = !luaL_checkinteger(L, 2);
  return 0;
}

// 1128 CLEAR_CAR_LAST_WEAPON_DAMAGE: what last hurt it is forgotten. A handle
// that is gone is logged and skipped.
static int l_vehicles_clearlastweapondamage(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CVehicle *vehicle =
      handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  if (vehicle)
    vehicle->m_nLastWeaponDamage = -1;
  else
    debug("CLEAR_CAR_LAST_WEAPON_DAMAGE - Vehicle doesn't exist\n");
  return 0;
}

// 1132 GET_DRIVER_OF_CAR: the character in the driver's seat, or -1 for a car
// nobody drives.
static int l_vehicles_getdriver(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  CPed *driver = vehicle->pDriver;
  if (driver)
    lua_pushinteger(L, CPools::GetPedPool()->GetIndex(driver));
  else
    lua_pushinteger(L, -1);
  return 1;
}

// 1143 SET_CAR_TEMP_ACTION: the autopilot's temporary action, and how long it
// lasts from now.
static int l_vehicles_settempaction(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 action = (int32)luaL_checkinteger(L, 2);
  int32 time = (int32)luaL_checkinteger(L, 3);
  vehicle->AutoPilot.m_nTempAction = (uint8)action;
  vehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + time;
  return 0;
}

// 1153 SET_ENTER_CAR_RANGE_MULTIPLIER: the distance a character walks to a car
// from. The generated wrapper puts it on vehicles; the field is CPed's, and
// the body is the same assignment either way.
static int l_vehicles_setenterrangemultiplier(lua_State *L) {
  CPed::nEnterCarRangeMultiplier = (uint16)luaL_checknumber(L, 1);
  return 0;
}

// 1156 GET_REMOTE_CONTROLLED_CAR: the car the player is steering by radio, or
// -1 when there is none.
static int l_vehicles_getremotecontrolled(lua_State *L) {
  CVehicle *vehicle = CWorld::Players[PlayerSlot(L, 1)].m_pRemoteVehicle;
  if (vehicle)
    lua_pushinteger(L, CPools::GetVehiclePool()->GetIndex(vehicle));
  else
    lua_pushinteger(L, -1);
  return 1;
}

// 1163 SET_CAR_RANDOM_ROUTE_SEED: the seed the random route picks from.
static int l_vehicles_setrandomrouteseed(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 seed = (int32)luaL_checkinteger(L, 2);
  vehicle->m_nRouteSeed = seed;
  return 0;
}

// 1173 IS_CAR_ON_FIRE: a fire on it, an engine that is on fire, or health
// under 250 - any one of the three.
static int l_vehicles_isonfire(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  bool onFire = false;
  if (vehicle->m_pCarFire)
    onFire = true;
  if (vehicle->m_vehType == VEHICLE_TYPE_CAR &&
      ((CAutomobile *)vehicle)->Damage.GetEngineStatus() >=
          ENGINE_STATUS_ON_FIRE)
    onFire = true;
  if (vehicle->m_fHealth < 250.0f)
    onFire = true;
  lua_pushboolean(L, onFire);
  return 1;
}

// 1174 IS_CAR_TYRE_BURST: wheel 4 asks about both wheels of a bike or all four
// of a car; anything else names one. On a bike, 2 and 3 are the front and rear
// wheel, one lower than they are on a car.
static int l_vehicles_isburst(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 wheel = (int32)luaL_checkinteger(L, 2);
  bool isBurst = false;
  CBike *bike = (CBike *)vehicle;
  if (vehicle->IsBike()) {
    if (wheel == 4) {
      for (int i = 0; i < 2; i++) {
        if (bike->m_wheelStatus[i] == WHEEL_STATUS_BURST)
          isBurst = true;
      }
    } else {
      if (wheel == 2)
        wheel = 0;
      if (wheel == 3)
        wheel = 1;
      isBurst = bike->m_wheelStatus[wheel] == WHEEL_STATUS_BURST;
    }
  } else {
    CAutomobile *car = (CAutomobile *)vehicle;
    if (wheel == 4) {
      for (int i = 0; i < 4; i++) {
        if (car->Damage.GetWheelStatus(i) == WHEEL_STATUS_BURST)
          isBurst = true;
      }
    } else
      isBurst = car->Damage.GetWheelStatus(wheel) == WHEEL_STATUS_BURST;
  }
  lua_pushboolean(L, isBurst);
  return 1;
}

// 1186 HELI_GOTO_COORDS: the autopilot's destination and the speed it flies
// there at. A heli only.
static int l_vehicles_heligotocoords(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  script_assert(vehicle->GetVehicleAppearance() == VEHICLE_APPEARANCE_HELI);
  float x = (float)luaL_checknumber(L, 2);
  float y = (float)luaL_checknumber(L, 3);
  float z = (float)luaL_checknumber(L, 4);
  int32 speed = (int32)luaL_checkinteger(L, 5);
  ((CAutomobile *)vehicle)->TellHeliToGoToCoors(x, y, z, (uint8)speed);
  return 0;
}

// 1019 SET_CAR_STAYS_IN_CURRENT_LEVEL: the level the car belongs to, or the
// generic one that lets a zone change move it.
static int l_vehicles_setstaysincurrentlevel(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  vehicle->m_nZoneLevel =
      luaL_checkinteger(L, 2)
          ? CTheZones::GetLevelFromPosition(&vehicle->GetPosition())
          : LEVEL_GENERIC;
  return 0;
}

// 1034 REMOVE_CAR_FROM_CHASE: the chase recorder's list. In this build both
// recorder calls are stubs, so the call is the whole case body and changes
// nothing.
static int l_vehicles_removefromchase(lua_State *L) {
  CRecordDataForChase::RemoveCarFromChase((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1042 SWITCH_VEHICLE_WEAPONS: the argument is "on", the field is "switched
// off", so it is inverted.
static int l_vehicles_switchweapons(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  vehicle->bGunSwitchedOff = !luaL_checkinteger(L, 2);
  return 0;
}

// 1045 IS_CAR_DOOR_CLOSED: a door that is there and closed. A missing door is
// not a closed one, which is the pair of tests the case body made.
static int l_vehicles_isdoorclosed(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  eDoors door = (eDoors)luaL_checkinteger(L, 2);
  lua_pushboolean(L,
                  !vehicle->IsDoorMissing(door) && vehicle->IsDoorClosed(door));
  return 1;
}

// 1058 DOES_GARAGE_CONTAIN_CAR: whether the car is inside the garage's area.
// The garage comes first, which is the order the case body read them in.
static int l_vehicles_doesgaragecontain(lua_State *L) {
  int16 garage = (int16)luaL_checkinteger(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  lua_pushboolean(L, CGarages::IsThisCarWithinGarageArea(garage, vehicle));
  return 1;
}

// 1081 GET_CHASE_CAR: the car the chase recorder made into a script car. The
// recorder is a stub in this build and always answers nil, so the only handle
// it can produce is -1; the case body fed that nil to the pool, which reads
// outside it.
static int l_vehicles_getchase(lua_State *L) {
  CVehicle *vehicle = CRecordDataForChase::TurnChaseCarIntoScriptCar(
      (int32)luaL_checkinteger(L, 1));
  if (vehicle == nil) {
    lua_pushinteger(L, -1);
    return 1;
  }
  int32 handle = CPools::GetVehiclePool()->GetIndex(vehicle);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CAR);
  lua_pushinteger(L, handle);
  return 1;
}

// 1082 START_BOAT_FOAM_ANIMATION: the foam the special particle system keeps
// for a boat.
static int l_vehicles_startfoamanimation(lua_State *L) {
  (void)L;
  CSpecialParticleStuff::StartBoatFoamAnimation();
  return 0;
}

// 1083 UPDATE_BOAT_FOAM_ANIMATION: the foam follows the object's matrix.
static int l_vehicles_updatefoamanimation(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  CSpecialParticleStuff::UpdateBoatFoamAnimation(&object->GetMatrix());
  return 0;
}

// 1102 SET_CAR_IGNORE_LEVEL_TRANSITIONS: the ignore level, or the level it is
// on now when it is turned off.
static int l_vehicles_setignoreleveltransitions(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  vehicle->m_nZoneLevel =
      luaL_checkinteger(L, 2)
          ? LEVEL_IGNORE
          : CTheZones::GetLevelFromPosition(&vehicle->GetPosition());
  return 0;
}

// 1103 MAKE_CRAIGS_CAR_A_BIT_STRONGER: half the damage from an impulse, on a
// car only.
static int l_vehicles_makecraigsabitstronger(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  script_assert(vehicle->m_vehType == VEHICLE_TYPE_CAR);
  ((CAutomobile *)vehicle)->bMoreResistantToDamage =
      luaL_checkinteger(L, 2) != 0;
  return 0;
}

// 1121/1122 GET_CLOSEST_CAR_NODE_WITH_HEADING_TOWARDS/AWAY_POINT: the nearest
// car node, where it is, and the heading that places a car there facing the
// destination or away from it. A z on the map floor means "the ground here".
static void CarNodeHeading(lua_State *L, bool towards) {
  CVector pos = VectorAt(L, 1);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  float destX = (float)luaL_checknumber(L, 4);
  float destY = (float)luaL_checknumber(L, 5);
  int32 nid = ThePaths.FindNodeClosestToCoors(pos, 0, 999999.9f, true, true);
  CVector nodePos = ThePaths.m_pathNodes[nid].GetPosition();
  lua_pushnumber(L, nodePos.x);
  lua_pushnumber(L, nodePos.y);
  lua_pushnumber(L, nodePos.z);
  lua_pushnumber(L,
                 ThePaths.FindNodeOrientationForCarPlacementFacingDestination(
                     nid, destX, destY, towards));
}

static int l_vehicles_getclosestnodewithheadingtowardspoint(lua_State *L) {
  CarNodeHeading(L, true);
  return 4;
}

static int l_vehicles_getclosestnodewithheadingawaypoint(lua_State *L) {
  CarNodeHeading(L, false);
  return 4;
}

// 1144 SET_CAR_HANDBRAKE_TURN_RIGHT and 1145 SET_CAR_HANDBRAKE_STOP: a
// temporary action and, added to now, how long it lasts.
static int l_vehicles_sethandbraketurnright(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  vehicle->AutoPilot.m_nTempAction = TEMPACT_HANDBRAKETURNRIGHT;
  vehicle->AutoPilot.m_nTimeTempAction =
      CTimer::GetTimeInMilliseconds() + (int32)luaL_checkinteger(L, 2);
  return 0;
}

static int l_vehicles_sethandbrakestop(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  vehicle->AutoPilot.m_nTempAction = TEMPACT_HANDBRAKESTRAIGHT;
  vehicle->AutoPilot.m_nTimeTempAction =
      CTimer::GetTimeInMilliseconds() + (int32)luaL_checkinteger(L, 2);
  return 0;
}

// 1175 SET_CAR_DRIVE_STRAIGHT_AHEAD and 1176 SET_CAR_WAIT: the autopilot's
// forward / wait temp action, and how long it lasts from now.
static int l_vehicles_setdrivestraightahead(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 time = (int32)luaL_checkinteger(L, 2);
  vehicle->AutoPilot.m_nTempAction = TEMPACT_GOFORWARD;
  vehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + time;
  return 0;
}

static int l_vehicles_setwait(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  int32 time = (int32)luaL_checkinteger(L, 2);
  vehicle->AutoPilot.m_nTempAction = TEMPACT_WAIT;
  vehicle->AutoPilot.m_nTimeTempAction = CTimer::GetTimeInMilliseconds() + time;
  return 0;
}

// ---------------------------------------------------------------------------
// The player

// 1006 CAN_PLAYER_START_MISSION: he is in control, or driving - being in a car
// is not "out of control".
static int l_player_canstartmission(lua_State *L) {
  int32 slot = PlayerSlot(L, 1);
  CPlayerPed *ped = CWorld::Players[slot].m_pPed;
  if (ped == nil)
    return luaL_error(L, "cmd: player %d has no ped", slot);
  lua_pushboolean(L, ped->IsPedInControl() || ped->m_nPedState == PED_DRIVING);
  return 1;
}

// 1007 MAKE_PLAYER_SAFE_FOR_CUTSCENE: his controls are disabled for the
// cutscene and the player is made safe, then the cutscene manager starts
// processing him.
static int l_player_makesafeforcutscene(lua_State *L) {
  int32 slot = PlayerSlot(L, 1);
  CPlayerInfo *player = &CWorld::Players[slot];
  CPad::GetPad(slot)->SetDisablePlayerControls(PLAYERCONTROL_CUTSCENE);
  player->MakePlayerSafe(true);
  CCutsceneMgr::StartCutsceneProcessing();
  return 0;
}

// 1049 GET_AMMO_IN_PLAYER_WEAPON: the total the player carries of that type,
// or zero when he has none of it.
static int l_player_getammoinweapon(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  int32 type = (int32)luaL_checkinteger(L, 2);
  int32 ammo = 0;
  for (int i = 0; i < TOTAL_WEAPON_SLOTS; i++) {
    if (ped->GetWeapon(i).m_eWeaponType == (eWeaponType)type)
      ammo = ped->GetWeapon(i).m_nAmmoTotal;
  }
  lua_pushinteger(L, ammo);
  return 1;
}

// 1086 SET_PLAYER_HOOKER: a negative handle ends the arrangement and zeroes
// the two timers; otherwise the ped becomes his hooker and the frequency and
// money timers are started.
static int l_player_sethooker(lua_State *L) {
  int32 slot = PlayerSlot(L, 1);
  int32 handle = (int32)luaL_checkinteger(L, 2);
  CPlayerInfo *player = &CWorld::Players[slot];
  if (handle < 0) {
    player->m_pHooker = nil;
    player->m_nNextSexFrequencyUpdateTime = 0;
    player->m_nNextSexMoneyUpdateTime = 0;
  } else {
    CPed *hooker = PedAt(L, 2);
    player->m_pHooker = (CCivilianPed *)hooker;
    player->m_nSexFrequency = 1000;
    player->m_nNextSexFrequencyUpdateTime =
        CTimer::GetTimeInMilliseconds() + 1000;
    player->m_nNextSexMoneyUpdateTime = CTimer::GetTimeInMilliseconds() + 3000;
  }
  return 0;
}

// 1090 IS_PLAYER_SITTING_IN_CAR and 1091 IS_PLAYER_SITTING_IN_ANY_CAR: the
// player's own ped, driving and not on the way out.
static int l_player_issittingincar(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  CVehicle *vehicle = VehicleAt(L, 2);
  lua_pushboolean(L, ped->GetPedState() == PED_DRIVING &&
                         ped->m_objective != OBJECTIVE_LEAVE_CAR &&
                         ped->m_pMyVehicle == vehicle);
  return 1;
}

static int l_player_issittinginanycar(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  lua_pushboolean(L, ped->GetPedState() == PED_DRIVING &&
                         ped->m_objective != OBJECTIVE_LEAVE_CAR);
  return 1;
}

// 1098 IS_PLAYER_ON_FOOT: the same question as IS_CHAR_ON_FOOT, about the
// player's own ped.
static int l_player_isonfoot(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  lua_pushboolean(L, !ped->bInVehicle &&
                         ped->m_objective != OBJECTIVE_ENTER_CAR_AS_PASSENGER &&
                         ped->m_objective != OBJECTIVE_ENTER_CAR_AS_DRIVER);
  return 1;
}

// 1104 SET_JAMES_CAR_ON_PATH_TO_PLAYER: the car is joined to the road system
// and sent to where the player is.
static int l_player_setjamescaronpath(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  CCarCtrl::JoinCarWithRoadSystemGotoCoors(vehicle, FindPlayerCoors(), false);
  return 0;
}

// 1111 IS_PLAYER_TARGETTING_CHAR: whether the player has that character under
// his aim. The case body was the PC's own near-miss test: the target has to be
// close to the camera and near the crosshair on screen, the line of sight to
// him has to be clear, and a tick counter has to build up before the answer is
// yes - a value that is shared by every caller, as the static in the case was.
static int l_player_istargettingchar(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  CPed *testedPed = PedAt(L, 2);
  CEntity *target = ped->m_pPointGunAt;
  bool targetting = target && target->IsPed() && target == testedPed;
  static int32 nCounter = 0;
  nCounter = Max(0, nCounter - 1);
  if (!ped->GetWeapon()->IsTypeMelee() && !targetting) {
    if ((testedPed->GetPosition() - TheCamera.GetPosition()).Magnitude() <
        10.0f) {
      CVector testedPos(testedPed->GetPosition().x, testedPed->GetPosition().y,
                        testedPed->GetPosition().z + 0.4);
      CVector screenPos;
      float w, h;
      if (CSprite::CalcScreenCoors(testedPos, &screenPos, &w, &h, false)) {
        CVector2D crosshairPosition(
            CCamera::m_f3rdPersonCHairMultX * RsGlobal.maximumWidth,
            CCamera::m_f3rdPersonCHairMultY * RsGlobal.maximumHeight);
        float screenDistance =
            ((CVector2D)screenPos - crosshairPosition).Magnitude();
        if (SCREEN_STRETCH_X(0.45f) > screenDistance / w) {
          CColPoint point;
          CEntity *entity;
          if (!CWorld::ProcessLineOfSight(TheCamera.GetPosition() +
                                              2.0f * TheCamera.GetForward(),
                                          testedPos, point, entity, true, true,
                                          true, true, true, false) ||
              entity == testedPed) {
            nCounter += 2;
            if (nCounter > 20) {
              targetting = true;
              nCounter = 20;
            }
          }
        }
      }
    }
  }
  lua_pushboolean(L, targetting);
  return 1;
}

// 1134 GIVE_REMOTE_CONTROLLED_MODEL_TO_PLAYER: a radio-controlled car at the
// position, with the angle and the model the script names. A z on the map
// floor means "the ground here".
static int l_player_giveremotecontrolledmodel(lua_State *L) {
  CVector pos = VectorAt(L, 2);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  float angle = (float)luaL_checknumber(L, 5);
  int32 model = (int32)luaL_checkinteger(L, 6);
  CRemote::GivePlayerRemoteControlledCar(pos.x, pos.y, pos.z, DEGTORAD(angle),
                                         (uint16)model);
  return 0;
}

// 1135 GET_CURRENT_PLAYER_WEAPON: the type in the player's hand.
static int l_player_getcurrentweapon(lua_State *L) {
  lua_pushinteger(L, PlayerPedAt(L, 1)->GetWeapon()->m_eWeaponType);
  return 1;
}

// 1150 IS_PLAYER_ON_ANY_BIKE: in a vehicle that looks like a bike.
static int l_player_isonanybike(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_BIKE);
  return 1;
}

// 1168 HAS_PLAYER_GOT_WEAPON: whether any slot carries that type.
static int l_player_hasgotweapon(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  int32 type = (int32)luaL_checkinteger(L, 2);
  bool found = false;
  for (int i = 0; i < TOTAL_WEAPON_SLOTS; i++) {
    if (ped->GetWeapon(i).m_eWeaponType == type) {
      found = true;
      break;
    }
  }
  lua_pushboolean(L, found);
  return 1;
}

// 1192/1194/1196 the player forms of IS_CHAR_IN_ANY_BOAT/HELI/PLANE. The plane
// one compares against the heli appearance, which is what the case body does.
static int l_player_isinanyboat(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_BOAT);
  return 1;
}

static int l_player_isinanyheli(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_HELI);
  return 1;
}

static int l_player_isinanyplane(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle &&
                         ped->m_pMyVehicle->GetVehicleAppearance() ==
                             VEHICLE_APPEARANCE_HELI);
  return 1;
}

// 1014 MAKE_PLAYER_UNSAFE and 1018 MAKE_PLAYER_SAFE: the engine's safe-player
// state, which drops the proofs and the controls when it goes.
static void SetPlayerSafe(lua_State *L, bool safe) {
  int32 slot = PlayerSlot(L, 1);
  CPlayerInfo *player = &CWorld::Players[slot];
  if (player->m_pPed == nil)
    luaL_error(L, "cmd: player %d has no ped", slot);
  player->MakePlayerSafe(safe);
}

static int l_player_makeunsafe(lua_State *L) {
  SetPlayerSafe(L, false);
  return 0;
}

static int l_player_makesafe(lua_State *L) {
  SetPlayerSafe(L, true);
  return 0;
}

// 1095 IS_PLAYER_LIFTING_A_PHONE: the state a public phone puts him in.
static int l_player_isliftingaphone(lua_State *L) {
  lua_pushboolean(L, PlayerPedAt(L, 1)->GetPedState() == PED_MAKE_CALL);
  return 1;
}

// 1106 ENABLE_PLAYER_CONTROL_CAMERA: the camera control the cutscene manager
// disables, back on pad 0, which is the pad the case body named.
static int l_player_enablecontrolcamera(lua_State *L) {
  (void)L;
  CPad::GetPad(0)->SetEnablePlayerControls(PLAYERCONTROL_CAMERA);
  return 0;
}

// 1110 IS_PLAYER_TARGETTING_ANY_CHAR: the aim point is a ped.
static int l_player_istargettinganychar(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  CEntity *target = ped->m_pPointGunAt;
  lua_pushboolean(L, target && target->IsPed());
  return 1;
}

// 1170 IS_PLAYER_FACING_CHAR: the heading to the character is inside the cone
// the third argument gives, in degrees. The vector's Heading() is the same
// angle m_fRotationCur holds, and the difference is put back into -PI..PI so a
// heading that wraps still answers.
static int l_player_isfacingchar(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  CPed *target = PedAt(L, 2);
  float cone = (float)luaL_checknumber(L, 3);
  CVector direction = target->GetPosition() - ped->GetPosition();
  float difference = direction.Heading() - ped->m_fRotationCur;
  while (difference < -PI)
    difference += TWOPI;
  while (difference > PI)
    difference -= TWOPI;
  lua_pushboolean(L, Abs(difference) <= DEGTORAD(cone));
  return 1;
}

// 1177 IS_PLAYER_STANDING_ON_A_VEHICLE: the surface his feet are on is a
// vehicle.
static int l_player_isstandingonavehicle(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  CPhysical *surface = ped->m_pCurrentPhysSurface;
  lua_pushboolean(L, surface && surface->IsVehicle());
  return 1;
}

// 1178 IS_PLAYER_FOOT_DOWN: the standing flag, which the world clears when he
// is in the air.
static int l_player_isfootdown(lua_State *L) {
  lua_pushboolean(L, PlayerPedAt(L, 1)->bIsStanding);
  return 1;
}

// ---------------------------------------------------------------------------
// Objects

// 1024 GET_OFFSET_FROM_OBJECT_IN_WORLD_COORDS: the object's own matrix turns
// the offset before it is added to where the object is.
static int l_objects_getoffsetfrominworldcoords(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  CVector offset = VectorAt(L, 2);
  CVector result =
      Multiply3x3(object->GetMatrix(), offset) + object->GetPosition();
  lua_pushnumber(L, result.x);
  lua_pushnumber(L, result.y);
  lua_pushnumber(L, result.z);
  return 3;
}

// 1048 SET_OBJECT_DRAW_LAST: drawn after everything else, so it is not hidden
// behind what is around it.
static int l_objects_setdrawlast(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  object->bDrawLast = !!luaL_checkinteger(L, 2);
  return 0;
}

// 1107 SET_OBJECT_ROTATION: the three angles in degrees, with the object taken
// out of the world while the matrix is rebuilt.
static int l_objects_setrotation(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  float x = (float)luaL_checknumber(L, 2);
  float y = (float)luaL_checknumber(L, 3);
  float z = (float)luaL_checknumber(L, 4);
  CWorld::Remove(object);
  object->SetOrientation(DEGTORAD(x), DEGTORAD(y), DEGTORAD(z));
  object->GetMatrix().UpdateRW();
  object->UpdateRwFrame();
  CWorld::Add(object);
  return 0;
}

// 1137..1142 LOCATE_CHAR_*_OBJECT_2D/3D: whether the character is inside the
// box around the object. The character counts where he is, or where the car he
// is in is, and "on foot" / "in car" is the second half of the answer. The last
// argument asks for the area to be highlighted; the debug box the engine draws
// for it needs the script's own address as the area id, which a command does
// not have, so the command number is used - a number no other area shares.
//
// A half width is used as it comes, so a negative one answers "no" everywhere:
// the body subtracted and added it without putting the pair in order.
static void CharInAreaAroundObject(lua_State *L, bool b3D, int mode,
                                   uint32 id) {
  CPed *ped = PedAt(L, 1);
  CObject *target = ObjectAt(L, 2);
  CVector pos =
      ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  float X = target->GetPosition().x;
  float Y = target->GetPosition().y;
  float Z = target->GetPosition().z;
  float dX = (float)luaL_checknumber(L, 3);
  float dY = (float)luaL_checknumber(L, 4);
  float dZ = 0.0f;
  int32 debug;
  if (b3D) {
    dZ = (float)luaL_checknumber(L, 5);
    debug = (int32)luaL_checkinteger(L, 6);
  } else {
    debug = (int32)luaL_checkinteger(L, 5);
  }

  bool result = false;
  bool inArea;
  if (b3D) {
    inArea = X - dX <= pos.x && X + dX >= pos.x && Y - dY <= pos.y &&
             Y + dY >= pos.y && Z - dZ <= pos.z && Z + dZ >= pos.z;
  } else {
    inArea = X - dX <= pos.x && X + dX >= pos.x && Y - dY <= pos.y &&
             Y + dY >= pos.y;
  }
  if (inArea) {
    switch (mode) {
    case 0:
      result = true;
      break;
    case 1:
      result = !ped->bInVehicle;
      break;
    case 2:
      result = ped->bInVehicle;
      break;
    default:
      break;
    }
  }

  if (debug)
    CTheScripts::HighlightImportantArea(id, X - dX, Y - dY, X + dX, Y + dY,
                                        b3D ? Z : MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag) {
    if (b3D)
      CTheScripts::DrawDebugCube(X - dX, Y - dY, Z - dZ, X + dX, Y + dY,
                                 Z + dZ);
    else
      CTheScripts::DrawDebugSquare(X - dX, Y - dY, X + dX, Y + dY);
  }

  lua_pushboolean(L, result);
}

// mode: 0 any means, 1 on foot, 2 in a car.
static int l_objects_locatecharanymeans2d(lua_State *L) {
  CharInAreaAroundObject(L, false, 0, 1138);
  return 1;
}

static int l_objects_locatecharonfoot2d(lua_State *L) {
  CharInAreaAroundObject(L, false, 1, 1139);
  return 1;
}

static int l_objects_locatecharincar2d(lua_State *L) {
  CharInAreaAroundObject(L, false, 2, 1140);
  return 1;
}

static int l_objects_locatecharanymeans3d(lua_State *L) {
  CharInAreaAroundObject(L, true, 0, 1141);
  return 1;
}

static int l_objects_locatecharonfoot3d(lua_State *L) {
  CharInAreaAroundObject(L, true, 1, 1142);
  return 1;
}

static int l_objects_locatecharincar3d(lua_State *L) {
  CharInAreaAroundObject(L, true, 2, 1143);
  return 1;
}

// 1180..1183 and 1185 the object paths: one node count and length per path,
// the object that follows it, its speed and where along it it is. The paths
// are the engine's three, stepped every frame.
//
// The initialise loop stops at 3, which is one past the array when all three
// paths are in use; the case body did the same.
static int l_objects_initialisepath(lua_State *L) {
  int32 numNodes = (int32)luaL_checkinteger(L, 1);
  float length = (float)luaL_checknumber(L, 2);
  int32 counter = 0;
  while (counter < 3 &&
         CScriptPaths::aArray[counter].m_state != SCRIPT_PATH_DISABLED) {
    counter++;
  }
  CScriptPaths::aArray[counter].InitialiseOne(numNodes, length);
  lua_pushinteger(L, counter);
  return 1;
}

static int l_objects_startonpath(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  CScriptPaths::aArray[(int32)luaL_checkinteger(L, 2)].SetObjectToControl(
      object);
  return 0;
}

static int l_objects_setpathspeed(lua_State *L) {
  int32 path = (int32)luaL_checkinteger(L, 1);
  CScriptPaths::aArray[path].m_fSpeed = (float)luaL_checknumber(L, 2);
  return 0;
}

static int l_objects_setpathposition(lua_State *L) {
  int32 path = (int32)luaL_checkinteger(L, 1);
  CScriptPaths::aArray[path].m_fPosition = (float)luaL_checknumber(L, 2);
  return 0;
}

static int l_objects_clearpath(lua_State *L) {
  CScriptPaths::aArray[(int32)luaL_checkinteger(L, 1)].Clear();
  return 0;
}

// 1112 IS_PLAYER_TARGETTING_OBJECT: the player's aim point is that object.
static int l_objects_isplayertargetting(lua_State *L) {
  CPlayerPed *ped = PlayerPedAt(L, 1);
  CObject *object = ObjectAt(L, 2);
  CEntity *target = ped->m_pPointGunAt;
  lua_pushboolean(L, target && target->IsObject() && target == object);
  return 1;
}

// 1118 PLACE_OBJECT_RELATIVE_TO_OBJECT: the object put into the target's own
// space at the offset.
static int l_objects_placerelative(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  CObject *target = ObjectAt(L, 2);
  CVector offset = VectorAt(L, 3);
  CPhysical::PlacePhysicalRelativeToOtherPhysical(target, object, offset);
  return 0;
}

// 1184 GET_OBJECT_DISTANCE_ALONG_PATH: how far along its script path the
// object is. The three paths this build keeps each carry one shared position,
// so the answer is the position of the path whose list holds the object; an
// object on none of them is 0.
static int l_objects_getdistancealongpath(lua_State *L) {
  CObject *object = ObjectAt(L, 1);
  float distance = 0.0f;
  for (int path = 0; path < (int)ARRAY_SIZE(CScriptPaths::aArray); path++) {
    for (int slot = 0;
         slot < (int)ARRAY_SIZE(CScriptPaths::aArray[path].m_pObjects);
         slot++) {
      if (CScriptPaths::aArray[path].m_pObjects[slot] == object)
        distance = CScriptPaths::aArray[path].m_fPosition;
    }
  }
  lua_pushnumber(L, distance);
  return 1;
}

// ---------------------------------------------------------------------------
// The script and the engine around it

// 1012 SET_ALL_CARS_CAN_BE_DAMAGED: off also puts out every car fire in a wide
// area around the player.
static int l_script_setallcarscanbedamaged(lua_State *L) {
  int32 on = (int32)luaL_checkinteger(L, 1);
  CWorld::SetAllCarsCanBeDamaged(on != 0);
  if (!on)
    CWorld::ExtinguishAllCarFiresInArea(FindPlayerCoors(), 4000.0f);
  return 0;
}

// 1017 SET_CHARS_CHATTING: two characters talk to each other, or stop.
static int l_script_setcharschatting(lua_State *L) {
  CPed *first = PedAt(L, 1);
  CPed *second = PedAt(L, 2);
  int32 talk = (int32)luaL_checkinteger(L, 3);
  first->SetChat(second, talk);
  second->SetChat(first, talk);
  return 0;
}

// 1021 SET_DRUNK_INPUT_DELAY: how late the pad's steering follows a drunk
// player.
static int l_script_setdrunkinputdelay(lua_State *L) {
  int32 pad = (int32)luaL_checkinteger(L, 1);
  int32 delay = (int32)luaL_checkinteger(L, 2);
  assert(delay < CPad::DRUNK_STEERING_BUFFER_SIZE);
  CPad::GetPad(pad)->SetDrunkInputDelay(delay);
  return 0;
}

// 1025..1028 the ambulance, police and fire statistics.
static int l_script_registerlifesaved(lua_State *L) {
  (void)L;
  CStats::AnotherLifeSavedWithAmbulance();
  return 0;
}

static int l_script_registercriminalcaught(lua_State *L) {
  (void)L;
  CStats::AnotherCriminalCaught();
  return 0;
}

static int l_script_registerambulancelevel(lua_State *L) {
  CStats::RegisterLevelAmbulanceMission((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1029 TURN_PHONE_ON: the phone starts ringing, which is the state a script
// picks up.
static int l_script_turnphone(lua_State *L) {
  gPhoneInfo.m_aPhones[(int32)luaL_checkinteger(L, 1)].m_nState = PHONE_STATE_9;
  return 0;
}

// 1033 BLOW_UP_RC_BUGGY: the radio-controlled buggy the player is driving is
// destroyed where it is.
static int l_script_blowuprcbuggy(lua_State *L) {
  (void)L;
  CWorld::Players[CWorld::PlayerInFocus].BlowUpRCBuggy(true);
  return 0;
}

// 1032 SET_TOTAL_NUMBER_OF_KILL_FRENZIES.
static int l_script_settotalnumberofkillfrenzies(lua_State *L) {
  CStats::SetTotalNumberKillFrenzies((int32)luaL_checkinteger(L, 1));
  return 0;
}

// 1044 SET_FREE_HEALTH_CARE: the player leaves the hospital without paying.
static int l_script_setfreehealthcare(lua_State *L) {
  int32 slot = PlayerSlot(L, 1);
  CWorld::Players[slot].m_bGetOutOfHospitalFree = !!luaL_checkinteger(L, 2);
  return 0;
}

// 1053 SET_NEAR_CLIP: the camera's near plane while a script wants it short.
static int l_script_setnearclip(lua_State *L) {
  TheCamera.SetNearClipScript((float)luaL_checknumber(L, 1));
  return 0;
}

// 1060 ARE_MEASUREMENTS_IN_METRES: the build's switch, from src/core/config.h.
static int l_script_aremeasurementsinmetres(lua_State *L) {
  (void)L;
#ifdef USE_MEASUREMENTS_IN_METERS
  lua_pushboolean(L, true);
#else
  lua_pushboolean(L, false);
#endif
  return 1;
}

// 1061 CONVERT_METRES_TO_FEET and 1069 its integer form: the first keeps the
// fraction, the second stores it back into an int and so truncates toward
// zero. METERS_IN_FOOT and FEET_IN_METER are the precise constants of
// src/control/Script.h.
static int l_script_convertmetrestofeet(lua_State *L) {
  float metres = (float)luaL_checknumber(L, 1);
  lua_pushnumber(L, metres / METERS_IN_FOOT);
  return 1;
}

static int l_script_convertmetrestofeetint(lua_State *L) {
  int32 metres = (int32)luaL_checkinteger(L, 1);
  metres *= FEET_IN_METER;
  lua_pushinteger(L, metres);
  return 1;
}

// 1068 SET_TOTAL_NUMBER_OF_MISSIONS: the German build hides two missions, so
// it sets a total two lower.
static int l_script_settotalnumberofmissions(lua_State *L) {
  int32 total = (int32)luaL_checkinteger(L, 1);
  CStats::SetTotalNumberMissions(CGame::germanGame ? total - 2 : total);
  return 0;
}

// 1070 REGISTER_FASTEST_TIME: the time and the mission it was set in.
static int l_script_registerfastesttime(lua_State *L) {
  int32 time = (int32)luaL_checkinteger(L, 1);
  int32 mission = (int32)luaL_checkinteger(L, 2);
  CStats::RegisterFastestTime(time, mission);
  return 0;
}

// 1076..1078 the credits.
static int l_script_startcredits(lua_State *L) {
  (void)L;
  CCredits::Start();
  return 0;
}

static int l_script_stopcredits(lua_State *L) {
  (void)L;
  CCredits::Stop();
  return 0;
}

static int l_script_arecreditsfinished(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CCredits::AreCreditsDone());
  return 1;
}

// 1101 LOAD_SPLASH_SCREEN: the splash screen the script names, by its key in
// lower case. The key came out of the byte code's text space; here it is the
// call's string argument.
static int l_script_loadsplashscreen(lua_State *L) {
  const char *key = luaL_checkstring(L, 1);
  char tmp[48];
  strncpy(tmp, key, KEY_LENGTH_IN_SCRIPT);
  tmp[KEY_LENGTH_IN_SCRIPT] = '\0';
  for (int i = 0; i < KEY_LENGTH_IN_SCRIPT && tmp[i]; i++)
    tmp[i] = tolower(tmp[i]);
  LoadSplash(tmp);
  return 0;
}

// 1113 TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME: the threads are Lua's now, and a
// converted script names the one it means with script.stop / the scheduler, so
// there is no byte code list left to walk. The command is the no-op the case
// body was.
static int l_script_terminateallscriptswiththisname(lua_State *L) {
  (void)L;
  return 0;
}

// 1116 FAIL_CURRENT_MISSION: the mission's failure path reads the flag and
// does the rest.
static int l_script_failcurrentmission(lua_State *L) {
  (void)L;
  CTheScripts::FailCurrentMission = 2;
#ifdef MISSION_REPLAY
  MissionSkipLevel = 0;
#endif
  return 0;
}

// 1120 SET_INTERPOLATION_PARAMETERS: the two halves of the blend and the time
// it takes.
static int l_script_setinterpolationparameters(lua_State *L) {
  float value = (float)luaL_checknumber(L, 1);
  int32 time = (int32)luaL_checkinteger(L, 2);
  TheCamera.SetParametersForScriptInterpolation(value, 100.0f - value, time);
  return 0;
}

// 1133 GET_NUMBER_OF_FOLLOWERS: how many characters name him their leader.
static int l_script_getnumberoffollowers(lua_State *L) {
  CPed *leader = PedAt(L, 1);
  int32 total = 0;
  int32 i = CPools::GetPedPool()->GetSize();
  while (--i) {
    CPed *ped = CPools::GetPedPool()->GetSlot(i);
    if (!ped)
      continue;
    if (ped->m_leader == leader)
      total++;
  }
  lua_pushinteger(L, total);
  return 1;
}

// 1157 IS_PC_VERSION: the build is the PC one, and the body says so.
static int l_script_ispcversion(lua_State *L) {
  (void)L;
  lua_pushboolean(L, true);
  return 1;
}

// 1162 SET_ENABLE_RC_DETONATE: the argument is "enabled", the engine's flag is
// "disabled", so it is inverted.
static int l_script_setenablercdetonate(lua_State *L) {
  CVehicle::bDisableRemoteDetonation = !luaL_checkinteger(L, 1);
  return 0;
}

// 1171 SET_TANK_DETONATE_CARS: a tank blows up the cars it runs over.
static int l_script_settankdetonatecars(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  script_assert(vehicle->m_vehType == VEHICLE_TYPE_CAR);
  ((CAutomobile *)vehicle)->bTankDetonateCars = !!luaL_checkinteger(L, 2);
  return 0;
}

// 1172 GET_POSITION_OF_ANALOGUE_STICKS: the four axes of the pad, in the order
// the command stored them.
static int l_script_getpositionofanaloguesticks(lua_State *L) {
  CPad *pad = CPad::GetPad((int32)luaL_checkinteger(L, 1));
  lua_pushinteger(L, pad->NewState.LeftStickX);
  lua_pushinteger(L, pad->NewState.LeftStickY);
  lua_pushinteger(L, pad->NewState.RightStickX);
  lua_pushinteger(L, pad->NewState.RightStickY);
  return 4;
}

// 1043 SET_GET_OUT_OF_JAIL_FREE: whether the next arrest costs nothing. The
// wrapper puts it on script; the field is the player's.
static int l_script_setgetoutofjailfree(lua_State *L) {
  int32 slot = PlayerSlot(L, 1);
  CWorld::Players[slot].m_bGetOutOfJailFree = !!luaL_checkinteger(L, 2);
  return 0;
}

// 1046 LOAD_AND_LAUNCH_MISSION: an empty case in the engine; the loading and
// starting is LOAD_AND_LAUNCH_MISSION_INTERNAL's job.
static int l_script_loadandlaunchmission(lua_State *L) {
  (void)L;
  return 0;
}

// 1051 REGISTER_KILL_FRENZY_PASSED: one more of them survived.
static int l_script_registerkillfrenzypassed(lua_State *L) {
  (void)L;
  CStats::AnotherKillFrenzyPassed();
  return 0;
}

// 1055 OVERRIDE_HOSPITAL_LEVEL: the level the hospital restart points are
// picked from.
static int l_script_overridehospitallevel(lua_State *L) {
  CRestart::OverrideHospitalLevel = (uint8)luaL_checkinteger(L, 1);
  return 0;
}

// 1057 FORCE_RAIN: the weather's script override, which the rain test reads
// before it looks at the zones.
static int l_script_forcerain(lua_State *L) {
  CWeather::bScriptsForceRain = !!luaL_checkinteger(L, 1);
  return 0;
}

// 1062 MARK_ROADS_BETWEEN_LEVELS: the car-node box, its corners put in order
// one axis at a time.
static int l_script_markroadsbetweenlevels(lua_State *L) {
  float infX = (float)luaL_checknumber(L, 1);
  float infY = (float)luaL_checknumber(L, 2);
  float infZ = (float)luaL_checknumber(L, 3);
  float supX = (float)luaL_checknumber(L, 4);
  float supY = (float)luaL_checknumber(L, 5);
  float supZ = (float)luaL_checknumber(L, 6);
  if (infX > supX) {
    infX = (float)luaL_checknumber(L, 4);
    supX = (float)luaL_checknumber(L, 1);
  }
  if (infY > supY) {
    infY = (float)luaL_checknumber(L, 5);
    supY = (float)luaL_checknumber(L, 2);
  }
  if (infZ > supZ) {
    infZ = (float)luaL_checknumber(L, 6);
    supZ = (float)luaL_checknumber(L, 3);
  }
  ThePaths.MarkRoadsBetweenLevelsInArea(infX, supX, infY, supY, infZ, supZ);
  return 0;
}

// 1085 SET_INTRO_IS_PLAYING: on is the intro's own world, with the zone models
// dropped; off is the game's music and the bridge model requested back.
static int l_script_setintroisplaying(lua_State *L) {
  if (luaL_checkinteger(L, 1)) {
    CGame::playingIntro = true;
    CStreaming::RemoveCurrentZonesModels();
  } else {
    CGame::playingIntro = false;
    DMAudio.ChangeMusicMode(MUSICMODE_GAME);
    int mi;
    CModelInfo::GetModelInfo("bridgefukb", &mi);
    CStreaming::RequestModel(mi, STREAMFLAGS_DEPENDENCY);
    CStreaming::LoadAllRequestedModels(false);
  }
  return 0;
}

// 1147 LOCATE_SNIPER_BULLET_2D: whether a sniper bullet is inside the box, and
// the same highlight the area questions draw. A command has no script object
// to use as the area id, so the command number is used.
static int l_script_locatesniperbullet2d(lua_State *L) {
  float x = (float)luaL_checknumber(L, 1);
  float y = (float)luaL_checknumber(L, 2);
  float dX = (float)luaL_checknumber(L, 3);
  float dY = (float)luaL_checknumber(L, 4);
  int32 debug = (int32)luaL_checkinteger(L, 5);
  bool result = CBulletInfo::TestForSniperBullet(x - dX, x + dX, y - dY, y + dY,
                                                 -1000.0f, 1000.0f);
  if (debug)
    CTheScripts::HighlightImportantArea(1147, x - dX, y - dY, x + dX, y + dY,
                                        MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugSquare(x - dX, y - dY, x + dX, y + dY);
  lua_pushboolean(L, result);
  return 1;
}

// 1159 IS_REPLAY_PLAYING: whether the replay buffer is being played back.
static int l_script_isreplayplaying(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CReplay::IsPlayingBack());
  return 1;
}

// ---------------------------------------------------------------------------
// The world

// 1067 CLEAR_AREA_OF_CHARS: everyone in the box is taken out of the world. The
// corners are put in order first, one axis at a time.
static int l_world_clearareaofchars(lua_State *L) {
  float x1 = (float)luaL_checknumber(L, 1);
  float y1 = (float)luaL_checknumber(L, 2);
  float z1 = (float)luaL_checknumber(L, 3);
  float x2 = (float)luaL_checknumber(L, 4);
  float y2 = (float)luaL_checknumber(L, 5);
  float z2 = (float)luaL_checknumber(L, 6);
  float infX = x1;
  float infY = y1;
  float infZ = z1;
  float supX = x2;
  float supY = y2;
  float supZ = z2;
  if (infX > supX) {
    infX = x2;
    supX = x1;
  }
  if (infY > supY) {
    infY = y2;
    supY = y1;
  }
  if (infZ > supZ) {
    infZ = z2;
    supZ = z1;
  }
  CWorld::ClearPedsFromArea(infX, infY, infZ, supX, supY, supZ);
  return 0;
}

// 1015 LOAD_COLLISION: the level's collision sorted out for the new level,
// with the clock stopped while it happens.
static int l_world_loadcollision(lua_State *L) {
  eLevelName level = (eLevelName)luaL_checkinteger(L, 1);
  CTimer::Stop();
  CGame::currLevel = level;
  CCollision::SortOutCollisionAfterLoad();
  CTimer::Update();
  return 0;
}

// 1100 LOAD_COLLISION_WITH_SCREEN: the collision screen for the level, then
// the population and streaming moved over to it. The case body gated the
// steps on ISLAND_LOADING_IS, a slow-loading-screen switch this build does not
// have (NO_ISLAND_LOADING loads the islands in one go), so every step runs.
static int l_world_loadcollisionwithscreen(lua_State *L) {
  eLevelName level = (eLevelName)luaL_checkinteger(L, 1);
  CTimer::Stop();
  CGame::currLevel = level;
  if (CGame::currLevel != CCollision::ms_collisionInMemory) {
    CCollision::LoadCollisionScreen(CGame::currLevel);
    CPopulation::DealWithZoneChange(CCollision::ms_collisionInMemory,
                                    CGame::currLevel, false);
    CStreaming::RemoveUnusedBigBuildings(CGame::currLevel);
    CStreaming::RemoveUnusedBuildings(CGame::currLevel);
    CCollision::SortOutCollisionAfterLoad();
    CStreaming::RequestIslands(CGame::currLevel);
    CStreaming::RequestBigBuildings(CGame::currLevel);
    CStreaming::LoadAllRequestedModels(true);
  }
  CTimer::Update();
  return 0;
}

// ---------------------------------------------------------------------------
// The camera

// 1002 SET_GENERATE_CARS_AROUND_CAMERA: the traffic spawner keeps the area the
// camera looks at filled, or stops doing it.
static int l_camera_setgeneratecarsaround(lua_State *L) {
  CCarCtrl::bCarsGeneratedAroundCamera = (luaL_checkinteger(L, 1) != 0);
  return 0;
}

// 1108 and 1123 the debug camera: where it is, and where it points.
static int l_camera_getdebugcoordinates(lua_State *L) {
  (void)L;
  CVector source = TheCamera.Cams[2].Source;
  lua_pushnumber(L, source.x);
  lua_pushnumber(L, source.y);
  lua_pushnumber(L, source.z);
  return 3;
}

static int l_camera_getdebugpoint(lua_State *L) {
  (void)L;
  CVector point = TheCamera.Cams[2].Source + TheCamera.Cams[2].Front;
  lua_pushnumber(L, point.x);
  lua_pushnumber(L, point.y);
  lua_pushnumber(L, point.z);
  return 3;
}

// 1109 GET_DEBUG_CAMERA_FRONT_VECTOR: the direction the debug camera looks in.
static int l_camera_getdebugfrontvector(lua_State *L) {
  (void)L;
  CVector front = TheCamera.Cams[2].Front;
  lua_pushnumber(L, front.x);
  lua_pushnumber(L, front.y);
  lua_pushnumber(L, front.z);
  return 3;
}

// ---------------------------------------------------------------------------
// Audio

// 1037 CLEAR_MISSION_AUDIO: the command numbers its slots from 1, the engine
// from 0.
static int l_audio_clearmission(lua_State *L) {
  DMAudio.ClearMissionAudio((uint8)((int32)luaL_checkinteger(L, 1) - 1));
  return 0;
}

// 1054 SET_RADIO_CHANNEL: the station and where in the dial it is.
static int l_audio_setradiochannel(lua_State *L) {
  int32 station = (int32)luaL_checkinteger(L, 1);
  int32 position = (int32)luaL_checkinteger(L, 2);
  DMAudio.SetRadioChannel(station, position);
  return 0;
}

// 1084 SET_MUSIC_DOES_FADE: the argument is "fades", the camera's flag is
// "ignore fading for music", so it is inverted.
static int l_audio_setdoesfade(lua_State *L) {
  TheCamera.m_bIgnoreFadingStuffForMusic = (luaL_checkinteger(L, 1) == 0);
  return 0;
}

// ---------------------------------------------------------------------------
// The game

// 1035 IS_FRENCH_GAME and 1036 IS_GERMAN_GAME: the build's own flags.
static int l_game_isfrenchgame(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CGame::frenchGame);
  return 1;
}

static int l_game_isgermangame(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CGame::germanGame);
  return 1;
}

// 1087 PLAY_END_OF_GAME_TUNE and 1088 its stop: the preloaded cutscene music,
// and back to the game's own.
static int l_game_playendofgametune(lua_State *L) {
  (void)L;
  DMAudio.PlayPreloadedCutSceneMusic();
  return 0;
}

static int l_game_stopendofgametune(lua_State *L) {
  (void)L;
  DMAudio.StopCutSceneMusic();
  DMAudio.ChangeMusicMode(MUSICMODE_GAME);
  return 0;
}

// 1105 LOAD_END_OF_GAME_TUNE: the cutscene music mode and the finale track,
// preloaded.
static int l_game_loadendofgametune(lua_State *L) {
  (void)L;
  DMAudio.ChangeMusicMode(MUSICMODE_CUTSCENE);
  printf("Start preload end of game audio\n");
  DMAudio.PreloadCutSceneMusic(STREAMED_SOUND_CUTSCENE_FINALE);
  printf("End preload end of game audio\n");
  return 0;
}

// ---------------------------------------------------------------------------
// Cutscenes

// 1038 SET_FADE_IN_AFTER_NEXT_ARREST and 1039 SET_FADE_IN_AFTER_NEXT_DEATH:
// whether the next one fades back in from black instead of cutting.
static int l_cutscene_setfadeinafternextarrest(lua_State *L) {
  CRestart::bFadeInAfterNextArrest = !!luaL_checkinteger(L, 1);
  return 0;
}

static int l_cutscene_setfadeinafternextdeath(lua_State *L) {
  CRestart::bFadeInAfterNextDeath = !!luaL_checkinteger(L, 1);
  return 0;
}

// ---------------------------------------------------------------------------
// Special effects

// 1028 REGISTER_FIRE_EXTINGUISHED.
static int l_fx_registerfireextinguished(lua_State *L) {
  (void)L;
  CStats::AnotherFireExtinguished();
  return 0;
}

// 1079 CREATE_SINGLE_PARTICLE: one particle of the type, at the position,
// travelling in the direction given, sized by the last argument.
static int l_fx_createsingleparticle(lua_State *L) {
  tParticleType type = (tParticleType)luaL_checkinteger(L, 1);
  CVector pos = VectorAt(L, 2);
  CVector dir = VectorAt(L, 5);
  float size = (float)luaL_checknumber(L, 8);
  CParticle::AddParticle(type, pos, dir, nil, size, 0, 0, 0, 0);
  return 0;
}

// 1092 SET_SCRIPT_FIRE_AUDIO: whether the script fire the index names plays
// its crackle. The index is the fire list's own, as the case body used it.
static int l_fx_setscriptfireaudio(lua_State *L) {
  int16 index = (int16)luaL_checkinteger(L, 1);
  bool state = luaL_checkinteger(L, 2) != 0;
  gFireManager.SetScriptFireAudio(index, state);
  return 0;
}

// ---------------------------------------------------------------------------
// Statistics

// 1071 REGISTER_HIGHEST_SCORE: the score and the mission it was set in.
static int l_stats_registerhighestscore(lua_State *L) {
  int32 score = (int32)luaL_checkinteger(L, 1);
  int32 mission = (int32)luaL_checkinteger(L, 2);
  CStats::RegisterHighestScore(score, mission);
  return 0;
}

// 1056 OVERRIDE_POLICE_STATION_LEVEL: the level the police restart points are
// picked from.
static int l_stats_overridepolicestationlevel(lua_State *L) {
  CRestart::OverridePoliceStationLevel = (uint8)luaL_checkinteger(L, 1);
  return 0;
}

// ---------------------------------------------------------------------------
// Streaming

// 1149 GET_NUMBER_OF_SEATS_IN_MODEL: from the model's number of doors, plus
// the driver.
static int l_streaming_getnumberofseats(lua_State *L) {
  int32 model = (int32)luaL_checkinteger(L, 1);
  lua_pushinteger(
      L,
      CVehicleModelInfo::GetMaximumNumberOfPassengersFromNumberOfDoors(model) +
          1);
  return 1;
}

// 1154 SET_THREAT_REACTION_RANGE_MULTIPLIER: the generated wrapper puts it on
// streaming; the field is CPed's, and the body is the same assignment.
static int l_streaming_setthreatreactionrangemultiplier(lua_State *L) {
  CPed::nThreatReactionRangeMultiplier = (uint16)luaL_checknumber(L, 1);
  return 0;
}

// 1160 IS_MODEL_AVAILABLE: whether this install has a model with that name. The
// name is what the converted script's number was turned into by
// scripts/core/cmd.lua; a name that is not there is the answer false, not an
// error.
static int l_streaming_isavailable(lua_State *L) {
  int32 model = -1;
  lua_pushboolean(L, LuaModelLookup(L, 1, "streaming.isAvailable", &model) &&
                         CModelInfo::GetModelInfo(model) != nil);
  return 1;
}

// ---------------------------------------------------------------------------
// Pickups

// 1004 HAS_MILITARY_CRANE_COLLECTED_ALL_CARS: whether the crane has brought
// in every car it was set to collect.
static int l_pickups_hasmilitarycranecollectedallcars(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CCranes::HaveAllCarsBeenCollectedByMilitaryCrane());
  return 1;
}

// 1164 IS_ANY_PICKUP_AT_COORDS: whether a pickup is inside a half-metre bubble
// around the position.
static int l_pickups_isanyatcoords(lua_State *L) {
  CVector pos = VectorAt(L, 1);
  lua_pushboolean(L, CPickups::TestForPickupsInBubble(pos, 0.5f));
  return 1;
}

// 1166/1167 GET_FIRST/NEXT_PICKUP_COORDS: the position of the next pickup on
// the map. The first starts at the beginning, the next carries on from where
// the last one stopped, and both answer 0,0,0 when the list is finished. They
// take no arguments.
static int32 s_pickupAt;

static void PushPickupCoords(lua_State *L, bool restart) {
  if (restart)
    s_pickupAt = 0;
  CVector pos(0.0f, 0.0f, 0.0f);
  while (s_pickupAt < NUMPICKUPS) {
    CPickup &pickup = CPickups::aPickUps[s_pickupAt++];
    if (pickup.m_eType != PICKUP_NONE) {
      pos = pickup.m_vecPos;
      break;
    }
  }
  lua_pushnumber(L, pos.x);
  lua_pushnumber(L, pos.y);
  lua_pushnumber(L, pos.z);
}

static int l_pickups_getfirstcoords(lua_State *L) {
  PushPickupCoords(L, true);
  return 3;
}

static int l_pickups_getnextcoords(lua_State *L) {
  PushPickupCoords(L, false);
  return 3;
}

// 1190 CREATE_PROTECTION_PICKUP: the revenue pickup a property protection
// mission collects. A z on the map floor means the ground, slightly raised so
// the pickup is not inside it.
static int l_pickups_createprotection(lua_State *L) {
  CVector pos = VectorAt(L, 1);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y) + PICKUP_PLACEMENT_OFFSET;
  int32 quantity = (int32)luaL_checkinteger(L, 4);
  int32 rate = (int32)luaL_checkinteger(L, 5);
  lua_pushinteger(L, CPickups::GenerateNewOne(pos, MI_PICKUP_REVENUE,
                                              PICKUP_ASSET_REVENUE, quantity,
                                              rate));
  return 1;
}

// ---------------------------------------------------------------------------
// Text

// 1003 CLEAR_SMALL_PRINTS: only the small messages, which is the engine's own
// split of them (CLEAR_PRINTS empties the lot).
static int l_messages_clearsmallprints(lua_State *L) {
  (void)L;
  CMessages::ClearSmallMessagesOnly();
  return 0;
}

// 1052 SET_CHAR_SAY: the script sound the original handled, and only that one
// (the lcs branch has the same single case, still marked TODO there).
static int l_peds_setsay(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 what = (int32)luaL_checkinteger(L, 2);
  if (what == 15)
    ped->Say(0x93);
  return 0;
}

// 1148 LOCATE_SNIPER_BULLET_3D: the 3D form of the area test, with the same
// highlight and debug cube the other area commands draw.
static int l_script_locatesniperbullet3d(lua_State *L) {
  float x = (float)luaL_checknumber(L, 1);
  float y = (float)luaL_checknumber(L, 2);
  float z = (float)luaL_checknumber(L, 3);
  float dX = (float)luaL_checknumber(L, 4);
  float dY = (float)luaL_checknumber(L, 5);
  float dZ = (float)luaL_checknumber(L, 6);
  int32 debug = (int32)luaL_checkinteger(L, 7);
  bool result = CBulletInfo::TestForSniperBullet(x - dX, x + dX, y - dY, y + dY,
                                                 z - dZ, z + dZ);
  if (debug)
    CTheScripts::HighlightImportantArea(1148, x - dX, y - dY, x + dX, y + dY,
                                        z);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugCube(x - dX, y - dY, z - dZ, x + dX, y + dY, z + dZ);
  lua_pushboolean(L, result);
  return 1;
}

void OpenCmdExports4(lua_State *L) {
  AddCmdExport(L, "peds", "setSay", l_peds_setsay);
  AddCmdExport(L, "script", "locateSniperBullet3d",
               l_script_locatesniperbullet3d);

  // peds
  AddCmdExport(L, "peds", "setThreatForType", l_peds_setthreatfortype);
  AddCmdExport(L, "peds", "clearThreatForType", l_peds_clearthreatfortype);
  AddCmdExport(L, "peds", "setUsePednodeSeek", l_peds_setusepednodeseek);
  AddCmdExport(L, "peds", "setMoney", l_peds_setmoney);
  AddCmdExport(L, "peds", "setIsChrisCriminal", l_peds_setischriscriminal);
  AddCmdExport(L, "peds", "setSuffersCriticalHits",
               l_peds_setsufferscriticalhits);
  AddCmdExport(L, "peds", "isSittingInCar", l_peds_issittingincar);
  AddCmdExport(L, "peds", "isSittingInAnyCar", l_peds_issittinginanycar);
  AddCmdExport(L, "peds", "isOnFoot", l_peds_isonfoot);
  AddCmdExport(L, "peds", "attachToCar", l_peds_attachtocar);
  AddCmdExport(L, "peds", "detachFromCar", l_peds_detachfromcar);
  AddCmdExport(L, "peds", "clearLastWeaponDamage",
               l_peds_clearlastweapondamage);
  AddCmdExport(L, "peds", "getRandomCopInArea", l_peds_getrandomcopinarea);
  AddCmdExport(L, "peds", "setObjFleeCar", l_peds_setobjfleecar);
  AddCmdExport(L, "peds", "getCurrentWeapon", l_peds_getcurrentweapon);
  AddCmdExport(L, "peds", "isOnAnyBike", l_peds_isonanybike);
  AddCmdExport(L, "peds", "canSeeDead", l_peds_canseedead);
  AddCmdExport(L, "peds", "setCeaseAttackTimer", l_peds_setceaseattacktimer);
  AddCmdExport(L, "peds", "shutUp", l_peds_shutup);
  AddCmdExport(L, "peds", "removeAllWeapons", l_peds_removeallweapons);
  AddCmdExport(L, "peds", "getDeadPickupCoords", l_peds_getdeadpickupcoords);
  AddCmdExport(L, "peds", "isInAnyBoat", l_peds_isinanyboat);
  AddCmdExport(L, "peds", "isInAnyHeli", l_peds_isinanyheli);
  AddCmdExport(L, "peds", "isInAnyPlane", l_peds_isinanyplane);
  AddCmdExport(L, "peds", "isInWater", l_peds_isinwater);
  AddCmdExport(L, "peds", "isInControl", l_peds_isincontrol);
  AddCmdExport(L, "peds", "setStaysInCurrentLevel",
               l_peds_setstaysincurrentlevel);
  AddCmdExport(L, "peds", "increaseMoney", l_peds_increasemoney);
  AddCmdExport(L, "peds", "setGangModelPreference",
               l_peds_setgangmodelpreference);
  AddCmdExport(L, "peds", "markRoadsBetweenLevels",
               l_peds_markroadsbetweenlevels);
  AddCmdExport(L, "peds", "setAvoidLevelTransitions",
               l_peds_setavoidleveltransitions);
  AddCmdExport(L, "peds", "isThreatForType", l_peds_isthreatfortype);
  AddCmdExport(L, "peds", "warpIntoCarAsPassenger",
               l_peds_warpintocaraspassenger);
  AddCmdExport(L, "peds", "getInCarPassengerSeat",
               l_peds_getincarpassengerseat);
  AddCmdExport(L, "peds", "setIgnoreLevelTransitions",
               l_peds_setignoreleveltransitions);
  AddCmdExport(L, "peds", "getRandomCopInZone", l_peds_getrandomcopinzone);
  AddCmdExport(L, "peds", "isLyingDown", l_peds_islyingdown);
  AddCmdExport(L, "peds", "hasGotWeapon", l_peds_hasgotweapon);
  AddCmdExport(L, "peds", "isFootDown", l_peds_isfootdown);
  AddCmdExport(L, "peds", "getAmmoInWeapon", l_peds_getammoinweapon);

  // vehicles
  AddCmdExport(L, "vehicles", "setUpsidedownNotDamaged",
               l_vehicles_setupsidedownnotdamaged);
  AddCmdExport(L, "vehicles", "getColours", l_vehicles_getcolours);
  AddCmdExport(L, "vehicles", "setCanBeDamaged", l_vehicles_setcanbedamaged);
  AddCmdExport(L, "vehicles", "getOffsetFromInWorldCoords",
               l_vehicles_getoffsetfrominworldcoords);
  AddCmdExport(L, "vehicles", "setTraction", l_vehicles_settraction);
  AddCmdExport(L, "vehicles", "setAvoidLevelTransitions",
               l_vehicles_setavoidleveltransitions);
  AddCmdExport(L, "vehicles", "isPassengerSeatFree",
               l_vehicles_ispassengerseatfree);
  AddCmdExport(L, "vehicles", "getModel", l_vehicles_getmodel);
  AddCmdExport(L, "vehicles", "areAnyCheatsActivated",
               l_vehicles_areanycheatsactivated);
  AddCmdExport(L, "vehicles", "setAllOccupantsOfLeave",
               l_vehicles_setallocupantsofleave);
  AddCmdExport(L, "vehicles", "setChangeLane", l_vehicles_setchangelane);
  AddCmdExport(L, "vehicles", "clearLastWeaponDamage",
               l_vehicles_clearlastweapondamage);
  AddCmdExport(L, "vehicles", "getDriver", l_vehicles_getdriver);
  AddCmdExport(L, "vehicles", "setTempAction", l_vehicles_settempaction);
  AddCmdExport(L, "vehicles", "setEnterRangeMultiplier",
               l_vehicles_setenterrangemultiplier);
  AddCmdExport(L, "vehicles", "getRemoteControlled",
               l_vehicles_getremotecontrolled);
  AddCmdExport(L, "vehicles", "setRandomRouteSeed",
               l_vehicles_setrandomrouteseed);
  AddCmdExport(L, "vehicles", "isOnFire", l_vehicles_isonfire);
  AddCmdExport(L, "vehicles", "isBurst", l_vehicles_isburst);
  AddCmdExport(L, "vehicles", "heliGotoCoords", l_vehicles_heligotocoords);
  AddCmdExport(L, "vehicles", "setStaysInCurrentLevel",
               l_vehicles_setstaysincurrentlevel);
  AddCmdExport(L, "vehicles", "removeFromChase", l_vehicles_removefromchase);
  AddCmdExport(L, "vehicles", "switchWeapons", l_vehicles_switchweapons);
  AddCmdExport(L, "vehicles", "isDoorClosed", l_vehicles_isdoorclosed);
  AddCmdExport(L, "vehicles", "doesGarageContain",
               l_vehicles_doesgaragecontain);
  AddCmdExport(L, "vehicles", "getChase", l_vehicles_getchase);
  AddCmdExport(L, "vehicles", "startFoamAnimation",
               l_vehicles_startfoamanimation);
  AddCmdExport(L, "vehicles", "updateFoamAnimation",
               l_vehicles_updatefoamanimation);
  AddCmdExport(L, "vehicles", "setIgnoreLevelTransitions",
               l_vehicles_setignoreleveltransitions);
  AddCmdExport(L, "vehicles", "makeCraigsABitStronger",
               l_vehicles_makecraigsabitstronger);
  AddCmdExport(L, "vehicles", "getClosestNodeWithHeadingTowardsPoint",
               l_vehicles_getclosestnodewithheadingtowardspoint);
  AddCmdExport(L, "vehicles", "getClosestNodeWithHeadingAwayPoint",
               l_vehicles_getclosestnodewithheadingawaypoint);
  AddCmdExport(L, "vehicles", "setHandbrakeTurnRight",
               l_vehicles_sethandbraketurnright);
  AddCmdExport(L, "vehicles", "setHandbrakeStop", l_vehicles_sethandbrakestop);
  AddCmdExport(L, "vehicles", "setDriveStraightAhead",
               l_vehicles_setdrivestraightahead);
  AddCmdExport(L, "vehicles", "setWait", l_vehicles_setwait);

  // player
  AddCmdExport(L, "player", "canStartMission", l_player_canstartmission);
  AddCmdExport(L, "player", "makeSafeForCutscene",
               l_player_makesafeforcutscene);
  AddCmdExport(L, "player", "getAmmoInWeapon", l_player_getammoinweapon);
  AddCmdExport(L, "player", "setHooker", l_player_sethooker);
  AddCmdExport(L, "player", "isSittingInCar", l_player_issittingincar);
  AddCmdExport(L, "player", "isSittingInAnyCar", l_player_issittinginanycar);
  AddCmdExport(L, "player", "isOnFoot", l_player_isonfoot);
  AddCmdExport(L, "player", "setJamesCarOnPath", l_player_setjamescaronpath);
  AddCmdExport(L, "player", "isTargettingChar", l_player_istargettingchar);
  AddCmdExport(L, "player", "giveRemoteControlledModel",
               l_player_giveremotecontrolledmodel);
  AddCmdExport(L, "player", "getCurrentWeapon", l_player_getcurrentweapon);
  AddCmdExport(L, "player", "isOnAnyBike", l_player_isonanybike);
  AddCmdExport(L, "player", "hasGotWeapon", l_player_hasgotweapon);
  AddCmdExport(L, "player", "isInAnyBoat", l_player_isinanyboat);
  AddCmdExport(L, "player", "isInAnyHeli", l_player_isinanyheli);
  AddCmdExport(L, "player", "isInAnyPlane", l_player_isinanyplane);
  AddCmdExport(L, "player", "makeUnsafe", l_player_makeunsafe);
  AddCmdExport(L, "player", "makeSafe", l_player_makesafe);
  AddCmdExport(L, "player", "isLiftingAPhone", l_player_isliftingaphone);
  AddCmdExport(L, "player", "enableControlCamera",
               l_player_enablecontrolcamera);
  AddCmdExport(L, "player", "isTargettingAnyChar",
               l_player_istargettinganychar);
  AddCmdExport(L, "player", "isFacingChar", l_player_isfacingchar);
  AddCmdExport(L, "player", "isStandingOnAVehicle",
               l_player_isstandingonavehicle);
  AddCmdExport(L, "player", "isFootDown", l_player_isfootdown);

  // objects
  AddCmdExport(L, "objects", "getOffsetFromInWorldCoords",
               l_objects_getoffsetfrominworldcoords);
  AddCmdExport(L, "objects", "setDrawLast", l_objects_setdrawlast);
  AddCmdExport(L, "objects", "setRotation", l_objects_setrotation);
  AddCmdExport(L, "objects", "locateCharAnyMeans2d",
               l_objects_locatecharanymeans2d);
  AddCmdExport(L, "objects", "locateCharOnFoot2d",
               l_objects_locatecharonfoot2d);
  AddCmdExport(L, "objects", "locateCharInCar2d", l_objects_locatecharincar2d);
  AddCmdExport(L, "objects", "locateCharAnyMeans3d",
               l_objects_locatecharanymeans3d);
  AddCmdExport(L, "objects", "locateCharOnFoot3d",
               l_objects_locatecharonfoot3d);
  AddCmdExport(L, "objects", "locateCharInCar3d", l_objects_locatecharincar3d);
  AddCmdExport(L, "objects", "initialisePath", l_objects_initialisepath);
  AddCmdExport(L, "objects", "startOnPath", l_objects_startonpath);
  AddCmdExport(L, "objects", "setPathSpeed", l_objects_setpathspeed);
  AddCmdExport(L, "objects", "setPathPosition", l_objects_setpathposition);
  AddCmdExport(L, "objects", "clearPath", l_objects_clearpath);
  AddCmdExport(L, "objects", "isPlayerTargetting",
               l_objects_isplayertargetting);
  AddCmdExport(L, "objects", "placeRelative", l_objects_placerelative);
  AddCmdExport(L, "objects", "getDistanceAlongPath",
               l_objects_getdistancealongpath);

  // script
  AddCmdExport(L, "script", "setAllCarsCanBeDamaged",
               l_script_setallcarscanbedamaged);
  AddCmdExport(L, "script", "setCharsChatting", l_script_setcharschatting);
  AddCmdExport(L, "script", "setDrunkInputDelay", l_script_setdrunkinputdelay);
  AddCmdExport(L, "script", "registerLifeSaved", l_script_registerlifesaved);
  AddCmdExport(L, "script", "registerCriminalCaught",
               l_script_registercriminalcaught);
  AddCmdExport(L, "script", "registerAmbulanceLevel",
               l_script_registerambulancelevel);
  AddCmdExport(L, "script", "turnPhone", l_script_turnphone);
  AddCmdExport(L, "script", "blowUpRcBuggy", l_script_blowuprcbuggy);
  AddCmdExport(L, "script", "setTotalNumberOfKillFrenzies",
               l_script_settotalnumberofkillfrenzies);
  AddCmdExport(L, "script", "setFreeHealthCare", l_script_setfreehealthcare);
  AddCmdExport(L, "script", "setNearClip", l_script_setnearclip);
  AddCmdExport(L, "script", "areMeasurementsInMetres",
               l_script_aremeasurementsinmetres);
  AddCmdExport(L, "script", "convertMetresToFeet",
               l_script_convertmetrestofeet);
  AddCmdExport(L, "script", "setTotalNumberOfMissions",
               l_script_settotalnumberofmissions);
  AddCmdExport(L, "script", "convertMetresToFeetInt",
               l_script_convertmetrestofeetint);
  AddCmdExport(L, "script", "registerFastestTime",
               l_script_registerfastesttime);
  AddCmdExport(L, "script", "startCredits", l_script_startcredits);
  AddCmdExport(L, "script", "stopCredits", l_script_stopcredits);
  AddCmdExport(L, "script", "areCreditsFinished", l_script_arecreditsfinished);
  AddCmdExport(L, "script", "loadSplashScreen", l_script_loadsplashscreen);
  AddCmdExport(L, "script", "terminateAllScriptsWithThisName",
               l_script_terminateallscriptswiththisname);
  AddCmdExport(L, "script", "failCurrentMission", l_script_failcurrentmission);
  AddCmdExport(L, "script", "setInterpolationParameters",
               l_script_setinterpolationparameters);
  AddCmdExport(L, "script", "getNumberOfFollowers",
               l_script_getnumberoffollowers);
  AddCmdExport(L, "script", "isPcVersion", l_script_ispcversion);
  AddCmdExport(L, "script", "setEnableRcDetonate",
               l_script_setenablercdetonate);
  AddCmdExport(L, "script", "setTankDetonateCars",
               l_script_settankdetonatecars);
  AddCmdExport(L, "script", "getPositionOfAnalogueSticks",
               l_script_getpositionofanaloguesticks);
  AddCmdExport(L, "script", "registerKillFrenzyPassed",
               l_script_registerkillfrenzypassed);
  AddCmdExport(L, "script", "loadAndLaunchMission",
               l_script_loadandlaunchmission);
  AddCmdExport(L, "script", "setGetOutOfJailFree",
               l_script_setgetoutofjailfree);
  AddCmdExport(L, "script", "overrideHospitalLevel",
               l_script_overridehospitallevel);
  AddCmdExport(L, "script", "forceRain", l_script_forcerain);
  AddCmdExport(L, "script", "markRoadsBetweenLevels",
               l_script_markroadsbetweenlevels);
  AddCmdExport(L, "script", "setIntroIsPlaying", l_script_setintroisplaying);
  AddCmdExport(L, "script", "locateSniperBullet2d",
               l_script_locatesniperbullet2d);
  AddCmdExport(L, "script", "isReplayPlaying", l_script_isreplayplaying);

  // world
  AddCmdExport(L, "world", "clearAreaOfChars", l_world_clearareaofchars);
  AddCmdExport(L, "world", "loadCollision", l_world_loadcollision);
  AddCmdExport(L, "world", "loadCollisionWithScreen",
               l_world_loadcollisionwithscreen);

  // camera
  AddCmdExport(L, "camera", "setGenerateCarsAround",
               l_camera_setgeneratecarsaround);
  AddCmdExport(L, "camera", "getDebugCoordinates",
               l_camera_getdebugcoordinates);
  AddCmdExport(L, "camera", "getDebugPoint", l_camera_getdebugpoint);
  AddCmdExport(L, "camera", "getDebugFrontVector",
               l_camera_getdebugfrontvector);

  // audio
  AddCmdExport(L, "audio", "clearMission", l_audio_clearmission);
  AddCmdExport(L, "audio", "setRadioChannel", l_audio_setradiochannel);
  AddCmdExport(L, "audio", "setDoesFade", l_audio_setdoesfade);

  // game
  AddCmdExport(L, "game", "isFrenchGame", l_game_isfrenchgame);
  AddCmdExport(L, "game", "isGermanGame", l_game_isgermangame);
  AddCmdExport(L, "game", "playEndOfGameTune", l_game_playendofgametune);
  AddCmdExport(L, "game", "stopEndOfGameTune", l_game_stopendofgametune);
  AddCmdExport(L, "game", "loadEndOfGameTune", l_game_loadendofgametune);

  // cutscene
  AddCmdExport(L, "cutscene", "setFadeInAfterNextArrest",
               l_cutscene_setfadeinafternextarrest);
  AddCmdExport(L, "cutscene", "setFadeInAfterNextDeath",
               l_cutscene_setfadeinafternextdeath);

  // fx
  AddCmdExport(L, "fx", "registerFireExtinguished",
               l_fx_registerfireextinguished);
  AddCmdExport(L, "fx", "createSingleParticle", l_fx_createsingleparticle);
  AddCmdExport(L, "fx", "setScriptFireAudio", l_fx_setscriptfireaudio);

  // stats
  AddCmdExport(L, "stats", "registerHighestScore",
               l_stats_registerhighestscore);
  AddCmdExport(L, "stats", "overridePoliceStationLevel",
               l_stats_overridepolicestationlevel);

  // streaming
  AddCmdExport(L, "streaming", "getNumberOfSeats",
               l_streaming_getnumberofseats);
  AddCmdExport(L, "streaming", "setThreatReactionRangeMultiplier",
               l_streaming_setthreatreactionrangemultiplier);
  AddCmdExport(L, "streaming", "isAvailable", l_streaming_isavailable);

  // pickups
  AddCmdExport(L, "pickups", "hasMilitaryCraneCollectedAllCars",
               l_pickups_hasmilitarycranecollectedallcars);
  AddCmdExport(L, "pickups", "isAnyAtCoords", l_pickups_isanyatcoords);
  AddCmdExport(L, "pickups", "getFirstCoords", l_pickups_getfirstcoords);
  AddCmdExport(L, "pickups", "getNextCoords", l_pickups_getnextcoords);
  AddCmdExport(L, "pickups", "createProtection", l_pickups_createprotection);

  // messages
  AddCmdExport(L, "messages", "clearSmallPrints", l_messages_clearsmallprints);
}
