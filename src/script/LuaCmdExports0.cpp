#include "common.h"

#include "AnimBlendAssociation.h"
#include "AnimManager.h"
#include "AudioManager.h"
#include "Camera.h"
#include "CarCtrl.h"
#include "CivilianPed.h"
#include "Clock.h"
#include "CopPed.h"
#include "EmergencyPed.h"
#include "General.h"
#include "HandlingMgr.h"
#include "LuaCmdExports.h"
#include "LuaModels.h"
#include "Messages.h"
#include "ModelIndices.h"
#include "ModelRegistry.h"
#include "Object.h"
#include "Pad.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Population.h"
#include "Remote.h"
#include "Script.h"
#include "ScriptThreads.h"
#include "Streaming.h"
#include "Text.h"
#include "Timer.h"
#include "Wanted.h"
#include "World.h"
#include "Zones.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

// Opcodes 0..299: the command bodies of that block, as methods on their
// modules. Each one is added with AddCmdExport; the opcode switch they were
// cases of is gone.
//
// The argument order and the returned values are the opcode table's (the
// command dictionary in utils/opcodes, which the converter reads): an OP_FLOAT
// argument is a number, a text key is a string, and the results come back with
// the call, a condition last. The result slot the byte code spelled as the first
// argument of the next command is not used here: the value is the answer.

// --------------------------------------------------------------------- handles

// The character a handle names, or a Lua error: the opcode bodies asserted the
// pointer, and a release build's assert is not a check. A negative handle is
// not an index and the pool would read behind its own flags for one.
static CPed *PedAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  if (ped == nil)
    luaL_error(L, "peds: ped handle %d is gone", handle);
  return ped;
}

static CVehicle *VehicleAt(lua_State *L, int index) {
  int32 handle = (int32)luaL_checkinteger(L, index);
  CVehicle *car = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  if (car == nil)
    luaL_error(L, "vehicles: vehicle handle %d is gone", handle);
  return car;
}

// The id an area's ground indicator is drawn under: the command that asked for
// it, so two area tests of one script get two markers the way the byte code's
// per-command address did.
static uint32 ScriptAreaId(lua_State *L) { return ScriptCommandId(L); }

// GetPadState, which the opcode layer kept on the script object: the pad's new
// state, by the number the byte code used for the button.
static int32 PadState(int32 pad, int32 button) {
  CPad *pPad = CPad::GetPad(pad);
  switch (button) {
  case 0:
    return pPad->NewState.LeftStickX;
  case 1:
    return pPad->NewState.LeftStickY;
  case 2:
    return pPad->NewState.RightStickX;
  case 3:
    return pPad->NewState.RightStickY;
  case 4:
    return pPad->NewState.LeftShoulder1;
  case 5:
    return pPad->NewState.LeftShoulder2;
  case 6:
    return pPad->NewState.RightShoulder1;
  case 7:
    return pPad->NewState.RightShoulder2;
  case 8:
    return pPad->NewState.DPadUp;
  case 9:
    return pPad->NewState.DPadDown;
  case 10:
    return pPad->NewState.DPadLeft;
  case 11:
    return pPad->NewState.DPadRight;
  case 12:
    return pPad->NewState.Start;
  case 13:
    return pPad->NewState.Select;
  case 14:
    return pPad->NewState.Square;
  case 15:
    return pPad->NewState.Triangle;
  case 16:
    return pPad->NewState.Cross;
  case 17:
    return pPad->NewState.Circle;
  case 18:
    return pPad->NewState.LeftShock;
  case 19:
    return pPad->NewState.RightShock;
  default:
    break;
  }
  return 0;
}

// ------------------------------------------------------------------ script 0xx

// 0 NOP: the case was `return 0` and nothing else.
static int l_script_nop(lua_State *L) {
  (void)L;
  return 0;
}

// 82 LINE: six numbers that nothing ever read ("Something must have been
// here").
static int l_script_line(lua_State *L) {
  for (int i = 1; i <= 6; i++)
    luaL_checkinteger(L, i);
  return 0;
}

// 194 IS_POINT_ON_SCREEN: whether a sphere at that place and size is in the
// view. A z at or below -100 means the ground here, as in the body.
static int l_script_ispointonscreen(lua_State *L) {
  CVector pos((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
              (float)luaL_checknumber(L, 3));
  float radius = (float)luaL_checknumber(L, 4);
  if (pos.z <= -100.0f)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  lua_pushboolean(L, TheCamera.IsSphereVisible(pos, radius));
  return 1;
}

// 195 DEBUG_ON, 196 DEBUG_OFF: the script debugger's own flag, which the engine
// clears at the start of every frame.
static int l_script_debug(lua_State *L) {
  (void)L;
  CTheScripts::DbgFlag = true;
  return 0;
}

static int l_script_debugoff(lua_State *L) {
  (void)L;
  CTheScripts::DbgFlag = false;
  return 0;
}

// 197 RETURN_TRUE, 198 RETURN_FALSE: the answer the byte code left for the IF
// that follows. The cases were one UpdateCompareFlag call each and are
// commented out; a converted script writes `true`/`false` for them, and the
// value the command gives back is that answer.
static int l_script_returntrue(lua_State *L) {
  (void)L;
  lua_pushboolean(L, true);
  return 1;
}

static int l_script_returnfalse(lua_State *L) {
  (void)L;
  lua_pushboolean(L, false);
  return 1;
}

// 216 MISSION_HAS_FINISHED: the mission's cleanup, and only a mission script
// has one. The answer is nothing either way.
static int l_script_missionhasfinished(lua_State *L) {
  (void)L;
  if (!CScriptThreads::CurrentIsMission())
    return 0;
  CTheScripts::MissionCleanUp.Process();
  return 0;
}

// ---------------------------------------------------------------- player 08x

// 83 CREATE_PLAYER: the special "player" model, the ped set up for the slot,
// the base-of-model offset and the space cleared for it. The answer is the slot
// the body wrote over its own argument, which is the index it was given.
// The body also printed the index; that line is gone, it was debug output.
static int l_player_create(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  if (index < 0 || index >= NUMPLAYERS)
    return luaL_error(L, "player.create: %d is not a player slot", index);
  if (!CStreaming::HasModelLoaded(MI_PLAYER)) {
    CStreaming::RequestSpecialModel(
        MI_PLAYER, "player", STREAMFLAGS_DONT_REMOVE | STREAMFLAGS_DEPENDENCY);
    CStreaming::LoadAllRequestedModels(false);
  }
  CPlayerPed::SetupPlayerPed(index);
  CWorld::Players[index].m_pPed->CharCreatedBy = MISSION_CHAR;
  CPlayerPed::DeactivatePlayerPed(index);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  pos.z +=
      CWorld::Players[index].m_pPed->GetDistanceFromCentreOfMassToBaseOfModel();
  CWorld::Players[index].m_pPed->SetPosition(pos);
  CTheScripts::ClearSpaceForMissionEntity(pos, CWorld::Players[index].m_pPed);
  CPlayerPed::ReactivatePlayerPed(index);
  lua_pushinteger(L, index);
  return 1;
}

// 84 GET_PLAYER_COORDINATES: where the player is, which is the car while he is
// in one.
static int l_player_getcoordinates(lua_State *L) {
  CPlayerPed *ped = CWorld::Players[(int32)luaL_checkinteger(L, 1)].m_pPed;
  CVector pos;
  if (ped->bInVehicle)
    pos = ped->m_pMyVehicle->GetPosition();
  else
    pos = ped->GetPosition();
  lua_pushnumber(L, pos.x);
  lua_pushnumber(L, pos.y);
  lua_pushnumber(L, pos.z);
  return 3;
}

// 85 SET_PLAYER_COORDINATES: the player, or the car while he is in one, and
// then every character following him (a formation, or the same offset as the
// move) is put down beside him if the ground there and the line of sight allow.
static int l_player_setcoordinates(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  CPlayerPed *ped = CWorld::Players[index].m_pPed;
  if (ped->bInVehicle) {
    pos.z += ped->m_pMyVehicle->GetDistanceFromCentreOfMassToBaseOfModel();
    ped->m_pMyVehicle->Teleport(pos);
    CTheScripts::ClearSpaceForMissionEntity(pos, ped->m_pMyVehicle);
    return 0;
  }
  pos.z += ped->GetDistanceFromCentreOfMassToBaseOfModel();
  CVector vOldPos = ped->GetPosition();
  ped->Teleport(pos);
  CTheScripts::ClearSpaceForMissionEntity(pos, ped);
  for (int i = 0; i < ped->m_numNearPeds; i++) {
    CPed *pTestedPed = ped->m_nearPeds[i];
    if (!pTestedPed || !IsPedPointerValid(pTestedPed))
      continue;
    if (pTestedPed->m_pedInObjective == ped &&
        pTestedPed->m_objective == OBJECTIVE_FOLLOW_CHAR_IN_FORMATION) {
      CVector vFollowerPos = pTestedPed->GetFormationPosition();
      CTheScripts::ClearSpaceForMissionEntity(vFollowerPos, ped);
      bool bFound = false;
      vFollowerPos.z =
          CWorld::FindGroundZFor3DCoord(vFollowerPos.x, vFollowerPos.y,
                                        vFollowerPos.z + 1.0f, &bFound) +
          1.0f;
      if (bFound) {
        if (CWorld::GetIsLineOfSightClear(vFollowerPos, ped->GetPosition(),
                                          true, false, false, true, false,
                                          false))
          pTestedPed->Teleport(vFollowerPos);
      }
    } else if (pTestedPed->m_leader == ped) {
      CVector vFollowerPos;
      if (pTestedPed->m_pedFormation)
        vFollowerPos = pTestedPed->GetFormationPosition();
      else
        vFollowerPos = ped->GetPosition() + pTestedPed->GetPosition() - vOldPos;
      CTheScripts::ClearSpaceForMissionEntity(vFollowerPos, ped);
      bool bFound = false;
      vFollowerPos.z =
          CWorld::FindGroundZFor3DCoord(vFollowerPos.x, vFollowerPos.y,
                                        vFollowerPos.z + 1.0f, &bFound) +
          1.0f;
      if (bFound) {
        if (CWorld::GetIsLineOfSightClear(vFollowerPos, ped->GetPosition(),
                                          true, false, false, true, false,
                                          false))
          pTestedPed->Teleport(vFollowerPos);
      }
    }
  }
  return 0;
}

// 86 IS_PLAYER_IN_AREA_2D: the box test on the player or on the car he is in,
// plus the debug indicator the body drew when the last argument was set.
static int l_player_isinarea2d(lua_State *L) {
  CPlayerPed *ped = CWorld::Players[(int32)luaL_checkinteger(L, 1)].m_pPed;
  float x1 = (float)luaL_checknumber(L, 2);
  float y1 = (float)luaL_checknumber(L, 3);
  float x2 = (float)luaL_checknumber(L, 4);
  float y2 = (float)luaL_checknumber(L, 5);
  bool debug = luaL_checkinteger(L, 6) != 0;

  bool inside;
  if (!ped->bInVehicle)
    inside = ped->IsWithinArea(x1, y1, x2, y2);
  else
    inside = ped->m_pMyVehicle->IsWithinArea(x1, y1, x2, y2);
  if (debug)
    CTheScripts::HighlightImportantArea(ScriptAreaId(L), x1, y1, x2, y2,
                                        MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugSquare(x1, y1, x2, y2);
  lua_pushboolean(L, inside);
  return 1;
}

// 87 IS_PLAYER_IN_AREA_3D: the same, with the z the box is centred on for the
// indicator.
static int l_player_isinarea3d(lua_State *L) {
  CPlayerPed *ped = CWorld::Players[(int32)luaL_checkinteger(L, 1)].m_pPed;
  float x1 = (float)luaL_checknumber(L, 2);
  float y1 = (float)luaL_checknumber(L, 3);
  float z1 = (float)luaL_checknumber(L, 4);
  float x2 = (float)luaL_checknumber(L, 5);
  float y2 = (float)luaL_checknumber(L, 6);
  float z2 = (float)luaL_checknumber(L, 7);
  bool debug = luaL_checkinteger(L, 8) != 0;

  bool inside;
  if (ped->bInVehicle)
    inside = ped->m_pMyVehicle->IsWithinArea(x1, y1, z1, x2, y2, z2);
  else
    inside = ped->IsWithinArea(x1, y1, z1, x2, y2, z2);
  if (debug)
    CTheScripts::HighlightImportantArea(ScriptAreaId(L), x1, y1, x2, y2,
                                        (z1 + z2) / 2);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugCube(x1, y1, z1, x2, y2, z2);
  lua_pushboolean(L, inside);
  return 1;
}

// 218 STORE_CAR_PLAYER_IS_IN: the same bookkeeping as the character form below.
static int StoredCarResult(lua_State *L, CPed *ped, int32 unchanged);

static int l_player_storecaris(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  return StoredCarResult(L, CWorld::Players[index].m_pPed, index);
}

// 268 GIVE_REMOTE_CONTROLLED_CAR_TO_PLAYER: the RC bandit put down at the
// coordinates and heading, which CRemote owns. The first argument (the player
// slot) was not read by the body.
static int l_player_giveremotecontrolledcar(lua_State *L) {
  luaL_checkinteger(L, 1);
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  float heading = (float)luaL_checknumber(L, 5);
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  CRemote::GivePlayerRemoteControlledCar(pos.x, pos.y, pos.z, DEGTORAD(heading),
                                         MI_RCBANDIT);
  return 0;
}

// 275 ADD_AMMO_TO_PLAYER: the rounds for that weapon, the same body as
// ADD_AMMO_TO_CHAR on the player's own ped. The case was commented out in the
// switch; this is what it held.
static int l_player_addammo(lua_State *L) {
  CPlayerPed *ped = CWorld::Players[(int32)luaL_checkinteger(L, 1)].m_pPed;
  int32 weapon = (int32)luaL_checkinteger(L, 2);
  int32 ammo = (int32)luaL_checkinteger(L, 3);
  ped->GrantAmmo((eWeaponType)weapon, ammo);
  return 0;
}

// 279 IS_PLAYER_DEAD: the wasted state, not the health.
static int l_player_isdead(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  lua_pushboolean(L, CWorld::Players[index].m_WBState == WBSTATE_WASTED);
  return 1;
}

// 278 IS_PLAYER_STILL_ALIVE: not wasted. An arrested player is still alive.
static int l_player_isstillalive(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  lua_pushboolean(L, CWorld::Players[index].m_WBState != WBSTATE_WASTED);
  return 1;
}

// 290 IS_PLAYER_PRESSING_HORN: driving, and the pad's horn. The pedal state is
// the character's, the horn the pad's.
static int l_player_ispressinghorn(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  lua_pushboolean(L,
                  CWorld::Players[index].m_pPed->GetPedState() == PED_DRIVING &&
                      CPad::GetPad(index)->GetHorn());
  return 1;
}

// 289 IS_PLAYER_IN_ZONE: the zone label is a normal string argument here. The
// body read eight characters from the byte code and found the navigation zone
// by them.
static int l_player_isinzone(lua_State *L) {
  CPlayerInfo *pPlayer = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  const char *key = luaL_checkstring(L, 2);
  // the same eight characters the old text label held, cut to seven
  char label[KEY_LENGTH_IN_SCRIPT];
  strncpy(label, key, KEY_LENGTH_IN_SCRIPT);
  label[KEY_LENGTH_IN_SCRIPT - 1] = '\0';
  int32 zoneToCheck =
      CTheZones::FindZoneByLabelAndReturnIndex(label, ZONE_DEFAULT);
  CVector pos = pPlayer->GetPos();
  CZone *pZone = CTheZones::GetNavigationZone(zoneToCheck);
  lua_pushboolean(L, CTheZones::PointLiesWithinZone(&pos, pZone));
  return 1;
}

// 291 HAS_CHAR_SPOTTED_PLAYER: the character's own visibility test against the
// player the second argument names.
static int l_player_hascharspotted(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 index = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(L, ped->OurPedCanSeeThisOne(CWorld::Players[index].m_pPed));
  return 1;
}

// ------------------------------------------------------------- peds 1xx/2xx

// 154 CREATE_CHAR: the ped type decides the class, the model keeps the special
// cases a cop, an emergency worker and the mission models need, and the
// character is put one unit above the ground. The model is its name: the
// compatibility layer (scripts/core/cmd.lua) turns a converted script's number
// into one, and the model is requested there before this is called.
static int l_peds_createchar(lua_State *L) {
  int32 pedType = (int32)luaL_checkinteger(L, 1);
  int32 model = LuaModelSlot(L, 2, "peds.createChar");
  CVector pos((float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4),
              (float)luaL_checknumber(L, 5));

  int32 mi = model;
  if (mi == MI_COP) {
    if (pedType == PEDTYPE_COP)
      model = COP_STREET;
  } else if (mi == MI_SWAT) {
    if (pedType == PEDTYPE_COP)
      model = COP_SWAT;
  } else if (mi == MI_FBI) {
    if (pedType == PEDTYPE_COP)
      model = COP_FBI;
  } else if (mi == MI_ARMY) {
    if (pedType == PEDTYPE_COP)
      model = COP_ARMY;
  } else if (mi == MI_MEDIC) {
    if (pedType == PEDTYPE_EMERGENCY)
      model = PEDTYPE_EMERGENCY;
  } else if (mi == MI_FIREMAN) {
    if (pedType == PEDTYPE_FIREMAN)
      model = PEDTYPE_FIREMAN;
  }

  CPed *ped;
  if (pedType == PEDTYPE_COP)
    ped = new CCopPed((eCopType)model);
  else if (pedType == PEDTYPE_EMERGENCY || pedType == PEDTYPE_FIREMAN)
    ped = new CEmergencyPed(model);
  else
    ped = new CCivilianPed((ePedType)pedType, model);
  ped->CharCreatedBy = MISSION_CHAR;
  ped->bRespondsToThreats = false;
  ped->bAllowMedicsToReviveMe = false;
  ped->bIsPlayerFriend = false;
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  pos.z += 1.0f;
  ped->SetPosition(pos);
  ped->SetOrientation(0.0f, 0.0f, 0.0f);
  CTheScripts::ClearSpaceForMissionEntity(pos, ped);
  if (CScriptThreads::CurrentIsMission())
    ped->bIsStaticWaitingForCollision = true;
  CWorld::Add(ped);
  ped->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pos);
  CPopulation::ms_nTotalMissionPeds++;
  int32 handle = CPools::GetPedPool()->GetIndex(ped);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CHAR);
  lua_pushinteger(L, handle);
  return 1;
}

// 155 DELETE_CHAR: the ped's own removal, which takes it out of any car it was
// in and leaves the population count right, and the mission list entry when the
// script is a mission. A handle that no longer resolves is not an error here:
// RemoveThisPed takes nil.
static int l_peds_delete(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  CTheScripts::RemoveThisPed(ped);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CHAR);
  return 0;
}

// 160 GET_CHAR_COORDINATES: where the character is, which is the car while it
// is in one.
static int l_peds_getcoordinates(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = ped->bInVehicle ? ped->m_pMyVehicle : nil;
  CVector pos = vehicle ? vehicle->GetPosition() : ped->GetPosition();
  lua_pushnumber(L, pos.x);
  lua_pushnumber(L, pos.y);
  lua_pushnumber(L, pos.z);
  return 3;
}

// 161 SET_CHAR_COORDINATES: the character, or the car it is in, and then the
// characters that follow it are put where they belong next to it.
static int l_peds_setcoordinates(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *vehicle = ped->bInVehicle ? ped->m_pMyVehicle : nil;
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  if (vehicle == nil) {
    pos.z += ped->GetDistanceFromCentreOfMassToBaseOfModel();
    ped->Teleport(pos);
    CTheScripts::ClearSpaceForMissionEntity(pos, ped);
    for (int i = 0; i < ped->m_numNearPeds; i++) {
      CPed *pNearPed = ped->m_nearPeds[i];
      if (pNearPed->m_leader == ped) {
        pNearPed->Teleport(pos);
        pNearPed->PositionAnyPedOutOfCollision();
      }
    }
  } else {
    pos.z += vehicle->GetDistanceFromCentreOfMassToBaseOfModel();
    vehicle->Teleport(pos);
    CTheScripts::ClearSpaceForMissionEntity(pos, vehicle);
  }
  return 0;
}

// 156 CHAR_WANDER_DIR: a wander path 0..7; anything else draws one, and the
// draw is the body's own (0..8 with FIX_BUGS, 0..7 without).
static int l_peds_wanderdir(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 dir = (int32)luaL_checkinteger(L, 2);
  ped->ClearAll();
  int8 path = dir;
  if (dir < 0 || dir > 7)
#ifdef FIX_BUGS
    path = CGeneral::GetRandomNumberInRange(0, 8);
#else
    path = CGeneral::GetRandomNumberInRange(0, 7);
#endif
  ped->SetWanderPath(path);
  return 0;
}

// 158 CHAR_FOLLOW_PATH: the path node and the move state; a character that is
// attacking, fighting or out of control is left alone.
static int l_peds_followpath(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  float radius = (float)luaL_checknumber(L, 5);
  int32 move = (int32)luaL_checkinteger(L, 6);
  if (ped->GetPedState() == PED_ATTACK || ped->GetPedState() == PED_FIGHT ||
      !ped->IsPedInControl())
    return 0;
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  eMoveState state;
  switch (move) {
  case 0:
    state = PEDMOVE_WALK;
    break;
  case 1:
    state = PEDMOVE_RUN;
    break;
  default:
    assert(0);
  }
  ped->ClearAll();
  ped->m_pathNodeTimer = 0;
  ped->SetFollowPath(pos, radius, state, nil, nil, 999999);
  return 0;
}

// 159 CHAR_SET_IDLE: the objective cleared and marked not completed.
static int l_peds_setidle(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->bScriptObjectiveCompleted = false;
  ped->SetObjective(OBJECTIVE_WAIT_ON_FOOT);
  return 0;
}

// 162 IS_CHAR_STILL_ALIVE: the ped state, not the health. The case was
// commented out in the switch; what it held is this test. A handle that no
// longer names a character is not alive, which is also what it answered.
static int l_peds_isstillalive(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CPed *ped = handle >= 0 ? CPools::GetPedPool()->GetAt(handle) : nil;
  lua_pushboolean(L, ped && ped->GetPedState() != PED_DEAD &&
                         ped->GetPedState() != PED_DIE);
  return 1;
}

// 163 IS_CHAR_IN_AREA_2D: the box on the character, or on the car it is in.
static int l_peds_isinarea2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  float x1 = (float)luaL_checknumber(L, 2);
  float y1 = (float)luaL_checknumber(L, 3);
  float x2 = (float)luaL_checknumber(L, 4);
  float y2 = (float)luaL_checknumber(L, 5);
  bool debug = luaL_checkinteger(L, 6) != 0;

  CVehicle *vehicle = ped->bInVehicle ? ped->m_pMyVehicle : nil;
  bool inside;
  if (vehicle)
    inside = vehicle->IsWithinArea(x1, y1, x2, y2);
  else
    inside = ped->IsWithinArea(x1, y1, x2, y2);
  if (debug)
    CTheScripts::HighlightImportantArea(ScriptAreaId(L), x1, y1, x2, y2,
                                        MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugSquare(x1, y1, x2, y2);
  lua_pushboolean(L, inside);
  return 1;
}

// 164 IS_CHAR_IN_AREA_3D
static int l_peds_isinarea3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  float x1 = (float)luaL_checknumber(L, 2);
  float y1 = (float)luaL_checknumber(L, 3);
  float z1 = (float)luaL_checknumber(L, 4);
  float x2 = (float)luaL_checknumber(L, 5);
  float y2 = (float)luaL_checknumber(L, 6);
  float z2 = (float)luaL_checknumber(L, 7);
  bool debug = luaL_checkinteger(L, 8) != 0;

  CVehicle *vehicle = ped->bInVehicle ? ped->m_pMyVehicle : nil;
  bool inside;
  if (vehicle)
    inside = vehicle->IsWithinArea(x1, y1, z1, x2, y2, z2);
  else
    inside = ped->IsWithinArea(x1, y1, z1, x2, y2, z2);
  if (debug)
    CTheScripts::HighlightImportantArea(ScriptAreaId(L), x1, y1, x2, y2,
                                        (z1 + z2) / 2);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugCube(x1, y1, z1, x2, y2, z2);
  lua_pushboolean(L, inside);
  return 1;
}

// 217 STORE_CAR_CHAR_IS_IN, 218 STORE_CAR_PLAYER_IS_IN: the car the character
// is in becomes the one the script keeps a hold of. A car that was already the
// stored one is left alone, and a script that is not a mission keeps nothing.
//
// When the character is not in a car the body wrote no result, so the value the
// old bridge answered was the argument itself; that is what is returned here.
static int StoredCarResult(lua_State *L, CPed *ped, int32 unchanged) {
  int32 result = unchanged;
  if (ped->bInVehicle) {
    CVehicle *pCurrent = ped->m_pMyVehicle;
    if (pCurrent == nil)
      return luaL_error(L, "storeCarIs: ped is in a vehicle it does not name");
    int32 handle = CPools::GetVehiclePool()->GetIndex(pCurrent);
    if (handle != CTheScripts::StoreVehicleIndex &&
        CScriptThreads::CurrentIsMission()) {
      CVehicle *pOld =
          CPools::GetVehiclePool()->GetAt(CTheScripts::StoreVehicleIndex);
      if (pOld) {
        CCarCtrl::RemoveFromInterestingVehicleList(pOld);
        if (pOld->VehicleCreatedBy == MISSION_VEHICLE &&
            CTheScripts::StoreVehicleWasRandom) {
          pOld->VehicleCreatedBy = RANDOM_VEHICLE;
          pOld->bIsLocked = false;
          CCarCtrl::NumRandomCars++;
          CCarCtrl::NumMissionCars--;
          CTheScripts::MissionCleanUp.RemoveEntityFromList(
              CTheScripts::StoreVehicleIndex, CLEANUP_CAR);
        }
      }

      CTheScripts::StoreVehicleIndex = handle;
      switch (pCurrent->VehicleCreatedBy) {
      case RANDOM_VEHICLE:
        pCurrent->VehicleCreatedBy = MISSION_VEHICLE;
        CCarCtrl::NumMissionCars++;
        CCarCtrl::NumRandomCars--;
        CTheScripts::StoreVehicleWasRandom = true;
        CTheScripts::MissionCleanUp.AddEntityToList(
            CTheScripts::StoreVehicleIndex, CLEANUP_CAR);
        break;
      case PARKED_VEHICLE:
        pCurrent->VehicleCreatedBy = MISSION_VEHICLE;
        CCarCtrl::NumMissionCars++;
        CCarCtrl::NumParkedCars--;
        CTheScripts::StoreVehicleWasRandom = true;
        CTheScripts::MissionCleanUp.AddEntityToList(
            CTheScripts::StoreVehicleIndex, CLEANUP_CAR);
        break;
      case MISSION_VEHICLE:
      case PERMANENT_VEHICLE:
        CTheScripts::StoreVehicleWasRandom = false;
        break;
      default:
        break;
      }
    }
    result = CTheScripts::StoreVehicleIndex;
  }
  lua_pushinteger(L, result);
  return 1;
}

static int l_peds_storecaris(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  return StoredCarResult(L, PedAt(L, 1), handle);
}

// 219 IS_CHAR_IN_CAR: in that car, not merely in a car. The checked handle may
// be gone, which is simply not the one the character is in.
static int l_peds_isincar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 checked = (int32)luaL_checkinteger(L, 2);
  CVehicle *pChecked = CPools::GetVehiclePool()->GetAt(checked);
  CVehicle *actual = ped->bInVehicle ? ped->m_pMyVehicle : nil;
  lua_pushboolean(L, actual && actual == pChecked);
  return 1;
}

// 221 IS_CHAR_IN_MODEL: the model of the car the character is sitting in, as
// the script gives the model number.
static int l_peds_isinmodel(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 model = (int32)luaL_checkinteger(L, 2);
  CVehicle *actual = ped->bInVehicle ? ped->m_pMyVehicle : nil;
  lua_pushboolean(L, actual && actual->GetModelIndex() == model);
  return 1;
}

// 223 IS_CHAR_IN_ANY_CAR
static int l_peds_isinanycar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bInVehicle && ped->m_pMyVehicle);
  return 1;
}

// 276 ADD_AMMO_TO_CHAR: the weapon type and the rounds.
static int l_peds_addammo(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  int32 weapon = (int32)luaL_checkinteger(L, 2);
  int32 ammo = (int32)luaL_checkinteger(L, 3);
  ped->GrantAmmo((eWeaponType)weapon, ammo);
  return 0;
}

// 282 SET_CHAR_THREAT_SEARCH: the fear flags are added, not replaced.
static int l_peds_setthreatsearch(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->m_fearFlags |= (uint32)luaL_checkinteger(L, 2);
  return 0;
}

// 284 SET_CHAR_OBJ_NO_OBJ
static int l_peds_setobjnoobj(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  ped->bScriptObjectiveCompleted = false;
  ped->ClearObjective();
  return 0;
}

// 294 IS_CHAR_OBJECTIVE_PASSED: the flag the objective sets when it is done.
static int l_peds_isobjectivepassed(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  lua_pushboolean(L, ped->bScriptObjectiveCompleted);
  return 1;
}

// 297 CREATE_CHAR_INSIDE_CAR: the driver's seat, filled the way the body did
// it. The ped type decides the class, the model is its name (translated by
// scripts/core/cmd.lua) with the same special cases as CREATE_CHAR, and the car
// is left with the character's anims and a driver.
static int l_peds_createinsidecar(lua_State *L) {
  int32 vehicleHandle = (int32)luaL_checkinteger(L, 1);
  int32 pedType = (int32)luaL_checkinteger(L, 2);
  int32 model = LuaModelSlot(L, 3, "peds.createInsideCar");
  CVehicle *pVehicle = VehicleAt(L, 1);

  int32 mi = model;
  if (mi == MI_COP) {
    if (pedType == PEDTYPE_COP)
      model = COP_STREET;
  } else if (mi == MI_SWAT) {
    if (pedType == PEDTYPE_COP)
      model = COP_SWAT;
  } else if (mi == MI_FBI) {
    if (pedType == PEDTYPE_COP)
      model = COP_FBI;
  } else if (mi == MI_ARMY) {
    if (pedType == PEDTYPE_COP)
      model = COP_ARMY;
  } else if (mi == MI_MEDIC) {
    if (pedType == PEDTYPE_EMERGENCY)
      model = PEDTYPE_EMERGENCY;
  } else if (mi == MI_FIREMAN) {
    if (pedType == PEDTYPE_FIREMAN)
      model = PEDTYPE_FIREMAN;
  }

  CPed *pPed;
  if (pedType == PEDTYPE_COP)
    pPed = new CCopPed((eCopType)model);
  else if (pedType == PEDTYPE_EMERGENCY || pedType == PEDTYPE_FIREMAN)
    pPed = new CEmergencyPed(model);
  else
    pPed = new CCivilianPed((ePedType)pedType, model);
  pPed->CharCreatedBy = MISSION_CHAR;
  pPed->bRespondsToThreats = false;
  pPed->bAllowMedicsToReviveMe = false;
  pPed->bIsPlayerFriend = false;
  if (pVehicle->bIsBus)
    pPed->bRenderPedInCar = false;
  pPed->SetPosition(pVehicle->GetPosition());
  pPed->SetOrientation(0.0f, 0.0f, 0.0f);
  pPed->SetPedState(PED_DRIVING);
  CPopulation::ms_nTotalMissionPeds++;
  if (pVehicle->pDriver != nil)
    return luaL_error(L,
                      "peds.createInsideCar: vehicle %d already has a driver",
                      vehicleHandle);
  pVehicle->pDriver = pPed;
  pVehicle->pDriver->RegisterReference((CEntity **)&pVehicle->pDriver);
  pPed->m_pMyVehicle = pVehicle;
  pPed->m_pMyVehicle->RegisterReference((CEntity **)&pPed->m_pMyVehicle);
  pPed->bInVehicle = true;
  pVehicle->SetStatus(STATUS_PHYSICS);
  if (!pVehicle->IsBoat())
    pVehicle->AutoPilot.m_nCarMission = MISSION_CRUISE;
  pVehicle->bEngineOn = true;
  pPed->bUsesCollision = false;
  pPed->AddInCarAnims(pVehicle, true);
  pPed->m_nZoneLevel = CTheZones::GetLevelFromPosition(&pPed->GetPosition());
  CWorld::Add(pPed);
  int32 handle = CPools::GetPedPool()->GetIndex(pPed);
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.AddEntityToList(handle, CLEANUP_CHAR);
  lua_pushinteger(L, handle);
  return 1;
}

// ------------------------------------------------------------ vehicles
// 166..177

// 166 DELETE_CAR: the object removed and, when the script is a mission, the
// cleanup entry. A gone handle removes nothing.
static int l_vehicles_delete(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CVehicle *car = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  if (car) {
    CWorld::Remove(car);
    CWorld::RemoveReferencesToDeletedObject(car);
    delete car;
  }
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_CAR);
  return 0;
}

// 167 CAR_GOTO_COORDINATES: the road system's join, straight if it can be, then
// the autopilot on its way.
static int l_vehicles_gotocoordinates(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  pos.z += car->GetDistanceFromCentreOfMassToBaseOfModel();
  if (CCarCtrl::JoinCarWithRoadSystemGotoCoors(car, pos, false))
    car->AutoPilot.m_nCarMission = MISSION_GOTOCOORDS_STRAIGHT;
  else
    car->AutoPilot.m_nCarMission = MISSION_GOTOCOORDS;
  car->SetStatus(STATUS_PHYSICS);
  car->bEngineOn = true;
  car->AutoPilot.m_nCruiseSpeed = Max(1, car->AutoPilot.m_nCruiseSpeed);
  car->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
  return 0;
}

// 168 CAR_WANDER_RANDOMLY: the cruise mission, joined to the road system.
static int l_vehicles_wanderrandomly(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  CCarCtrl::JoinCarWithRoadSystem(car);
  car->AutoPilot.m_nCarMission = MISSION_CRUISE;
  car->bEngineOn = true;
  car->AutoPilot.m_nCruiseSpeed = Max(1, car->AutoPilot.m_nCruiseSpeed);
  car->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
  return 0;
}

// 169 CAR_SET_IDLE
static int l_vehicles_setidle(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  car->AutoPilot.m_nCarMission = MISSION_NONE;
  return 0;
}

// 170 GET_CAR_COORDINATES
static int l_vehicles_getcoordinates(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  CVector pos = car->GetPosition();
  lua_pushnumber(L, pos.x);
  lua_pushnumber(L, pos.y);
  lua_pushnumber(L, pos.z);
  return 3;
}

// 171 SET_CAR_COORDINATES: the car put down, and then joined back to the road
// system for the mission it is on (the autopilot's own mission decides how).
static int l_vehicles_setcoordinates(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  pos.z += car->GetDistanceFromCentreOfMassToBaseOfModel();
  car->SetIsStatic(false);
  if (car->IsBoat()) {
    car->Teleport(pos);
    CTheScripts::ClearSpaceForMissionEntity(pos, car);
  } else {
    car->Teleport(pos);
    CTheScripts::ClearSpaceForMissionEntity(pos, car);
    switch (car->AutoPilot.m_nCarMission) {
    case MISSION_CRUISE:
      CCarCtrl::JoinCarWithRoadSystem(car);
      break;
    case MISSION_RAMPLAYER_FARAWAY:
    case MISSION_RAMPLAYER_CLOSE:
    case MISSION_BLOCKPLAYER_FARAWAY:
    case MISSION_BLOCKPLAYER_CLOSE:
    case MISSION_BLOCKPLAYER_HANDBRAKESTOP:
      CCarCtrl::JoinCarWithRoadSystemGotoCoors(car, FindPlayerCoors(), false);
      break;
    case MISSION_GOTOCOORDS:
    case MISSION_GOTOCOORDS_STRAIGHT:
      CCarCtrl::JoinCarWithRoadSystemGotoCoors(
          car, car->AutoPilot.m_vecDestinationCoors, false);
      break;
    case MISSION_GOTOCOORDS_ACCURATE:
    case MISSION_GOTO_COORDS_STRAIGHT_ACCURATE:
      CCarCtrl::JoinCarWithRoadSystemGotoCoors(
          car, car->AutoPilot.m_vecDestinationCoors, false);
      break;
    case MISSION_RAMCAR_FARAWAY:
    case MISSION_RAMCAR_CLOSE:
    case MISSION_BLOCKCAR_FARAWAY:
    case MISSION_BLOCKCAR_CLOSE:
    case MISSION_BLOCKCAR_HANDBRAKESTOP:
      CCarCtrl::JoinCarWithRoadSystemGotoCoors(
          car, car->AutoPilot.m_pTargetCar->GetPosition(), false);
      break;
    default:
      break;
    }
  }
  return 0;
}

// 172 IS_CAR_STILL_ALIVE: not wrecked, and not a car sitting in water. The
// case was commented out in the switch; this is what it held. A gone handle is
// not alive.
static int l_vehicles_isstillalive(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CVehicle *car = handle >= 0 ? CPools::GetVehiclePool()->GetAt(handle) : nil;
  lua_pushboolean(L, car && car->GetStatus() != STATUS_WRECKED &&
                         (car->IsBoat() || !car->bIsInWater));
  return 1;
}

// 173 SET_CAR_CRUISE_SPEED: the speed is capped by the handling's own maximum,
// sixty times it, and the assignment truncates to the field's integer.
static int l_vehicles_setcruisespeed(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  float speed = (float)luaL_checknumber(L, 2);
  car->AutoPilot.m_nCruiseSpeed =
      Min(speed, 60.0f * car->pHandling->Transmission.fMaxCruiseVelocity);
  return 0;
}

// 174 SET_CAR_DRIVING_STYLE
static int l_vehicles_setdrivingstyle(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  car->AutoPilot.m_nDrivingStyle = (uint8)luaL_checkinteger(L, 2);
  return 0;
}

// 175 SET_CAR_MISSION: the mission, and the autopilot woken up for it.
static int l_vehicles_setmission(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  car->AutoPilot.m_nCarMission = (uint8)luaL_checkinteger(L, 2);
  car->AutoPilot.m_nAntiReverseTimer = CTimer::GetTimeInMilliseconds();
  car->bEngineOn = true;
  return 0;
}

// 176 IS_CAR_IN_AREA_2D
static int l_vehicles_isinarea2d(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  float x1 = (float)luaL_checknumber(L, 2);
  float y1 = (float)luaL_checknumber(L, 3);
  float x2 = (float)luaL_checknumber(L, 4);
  float y2 = (float)luaL_checknumber(L, 5);
  bool debug = luaL_checkinteger(L, 6) != 0;

  bool inside = vehicle->IsWithinArea(x1, y1, x2, y2);
  if (debug)
    CTheScripts::HighlightImportantArea(ScriptAreaId(L), x1, y1, x2, y2,
                                        MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugSquare(x1, y1, x2, y2);
  lua_pushboolean(L, inside);
  return 1;
}

// 177 IS_CAR_IN_AREA_3D
static int l_vehicles_isinarea3d(lua_State *L) {
  CVehicle *vehicle = VehicleAt(L, 1);
  float x1 = (float)luaL_checknumber(L, 2);
  float y1 = (float)luaL_checknumber(L, 3);
  float z1 = (float)luaL_checknumber(L, 4);
  float x2 = (float)luaL_checknumber(L, 5);
  float y2 = (float)luaL_checknumber(L, 6);
  float z2 = (float)luaL_checknumber(L, 7);
  bool debug = luaL_checkinteger(L, 8) != 0;

  bool inside = vehicle->IsWithinArea(x1, y1, z1, x2, y2, z2);
  if (debug)
    CTheScripts::HighlightImportantArea(ScriptAreaId(L), x1, y1, x2, y2,
                                        (z1 + z2) / 2);
  if (CTheScripts::DbgFlag)
    CTheScripts::DrawDebugCube(x1, y1, z1, x2, y2, z2);
  lua_pushboolean(L, inside);
  return 1;
}

// ------------------------------------------------------------- messages/clocks

// 188 PRINT_NOW: the message replaced at once instead of waited for.
static int l_messages_printnow(lua_State *L) {
  CMessages::AddMessageJumpQ(TheText.Get(luaL_checkstring(L, 1)),
                             (uint32)luaL_checkinteger(L, 2),
                             (uint16)luaL_checkinteger(L, 3));
  return 0;
}

// 190 CLEAR_PRINTS
static int l_messages_clearprints(lua_State *L) {
  (void)L;
  CMessages::ClearMessages();
  return 0;
}

// 191 GET_TIME_OF_DAY: the hours and the minutes, in that order.
static int l_clock_gettimeofday(lua_State *L) {
  (void)L;
  lua_pushinteger(L, CClock::GetHours());
  lua_pushinteger(L, CClock::GetMinutes());
  return 2;
}

// 192 SET_TIME_OF_DAY
static int l_clock_settimeofday(lua_State *L) {
  CClock::SetGameClock((uint8)luaL_checkinteger(L, 1),
                       (uint8)luaL_checkinteger(L, 2));
  return 0;
}

// 193 GET_MINUTES_TO_TIME_OF_DAY
static int l_clock_getminutestotimeofday(lua_State *L) {
  lua_pushinteger(
      L, CClock::GetGameClockMinutesUntil((uint8)luaL_checkinteger(L, 1),
                                          (uint8)luaL_checkinteger(L, 2)));
  return 1;
}

// ------------------------------------------------------------- input 225/292

// 225 IS_BUTTON_PRESSED: the pad's new state for the key number.
static int l_input_isbuttonpressed(lua_State *L) {
  int32 pad = (int32)luaL_checkinteger(L, 1);
  int32 button = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(L, PadState(pad, button) != 0);
  return 1;
}

// 292 HAS_PAD_IN_HANDS: one pad is asked, the first, which is the one the byte
// code asked about.
static int l_input_haspadinhands(lua_State *L) {
  (void)L;
  lua_pushboolean(L, CPad::GetPad(0)->IsAffectedByController);
  return 1;
}

// ------------------------------------------------------- player/peds in a car

// 220 IS_PLAYER_IN_CAR
static int l_player_isincar(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  int32 checked = (int32)luaL_checkinteger(L, 2);
  CVehicle *pChecked = CPools::GetVehiclePool()->GetAt(checked);
  CPed *pPed = CWorld::Players[index].m_pPed;
  lua_pushboolean(L, pPed->bInVehicle && pPed->m_pMyVehicle == pChecked);
  return 1;
}

// 222 IS_PLAYER_IN_MODEL
static int l_player_isinmodel(lua_State *L) {
  CPed *pPed = CWorld::Players[(int32)luaL_checkinteger(L, 1)].m_pPed;
  int32 model = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(L, pPed->bInVehicle &&
                         pPed->m_pMyVehicle->GetModelIndex() == model);
  return 1;
}

// 224 IS_PLAYER_IN_ANY_CAR
static int l_player_isinanycar(lua_State *L) {
  CPed *pPed = CWorld::Players[(int32)luaL_checkinteger(L, 1)].m_pPed;
  lua_pushboolean(L, pPed->bInVehicle && pPed->m_pMyVehicle);
  return 1;
}

// ------------------------------------------------------------ 285, 286 orders

// 285 ORDER_DRIVER_OUT_OF_CAR: the leave-car objective on whoever is driving
// the car. The body had no case at all; the objective is the one the byte
// code's SET_CHAR_OBJ_LEAVE_CAR sets, applied to the driver instead of a named
// ped. A car nobody is driving has nobody to order.
static int l_vehicles_orderdriverout(lua_State *L) {
  CVehicle *car = VehicleAt(L, 1);
  if (car->pDriver) {
    car->pDriver->bScriptObjectiveCompleted = false;
    car->pDriver->SetObjective(OBJECTIVE_LEAVE_CAR, car);
  }
  return 0;
}

// 286 ORDER_CHAR_TO_DRIVE_CAR: the enter-as-driver objective for that car, the
// same one SET_CHAR_OBJ_ENTER_CAR_AS_DRIVER sets.
static int l_peds_ordertodrivecar(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVehicle *car = VehicleAt(L, 2);
  ped->bScriptObjectiveCompleted = false;
  ped->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, car);
  return 0;
}

// --------------------------------------------------------------- objects 264

// 264 DELETE_OBJECT: the object removed and, when the script is a mission, the
// cleanup entry. A gone handle removes nothing.
static int l_objects_delete(lua_State *L) {
  int32 handle = (int32)luaL_checkinteger(L, 1);
  CObject *object = handle >= 0 ? CPools::GetObjectPool()->GetAt(handle) : nil;
  if (object) {
    CWorld::Remove(object);
    CWorld::RemoveReferencesToDeletedObject(object);
    delete object;
  }
  if (CScriptThreads::CurrentIsMission())
    CTheScripts::MissionCleanUp.RemoveEntityFromList(handle, CLEANUP_OBJECT);
  return 0;
}

// ------------------------------------------------------------ stats 265..267

// 265 ADD_SCORE: the money added, never below zero.
static int l_stats_addscore(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  int32 amount = (int32)luaL_checkinteger(L, 2);
  CWorld::Players[index].m_nMoney += amount;
  if (CWorld::Players[index].m_nMoney < 0)
    CWorld::Players[index].m_nMoney = 0;
  return 0;
}

// 266 IS_SCORE_GREATER
static int l_stats_isscoregreater(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  int32 amount = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(L, CWorld::Players[index].m_nMoney > amount);
  return 1;
}

// 267 STORE_SCORE
static int l_stats_storescore(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  lua_pushinteger(L, CWorld::Players[index].m_nMoney);
  return 1;
}

// ------------------------------------------------------- game 152, 153,
// 269..272

// 152 GENERATE_RANDOM_FLOAT: the game's own float draw - three numbers thrown
// away and a fourth scaled to 0..1 - so a script reads the same stream the byte
// code did. The engine's game.randomFloat is the same draw under the API's
// name.
static int l_game_generaterandomfloat(lua_State *L) {
  CGeneral::GetRandomNumber();
  CGeneral::GetRandomNumber();
  CGeneral::GetRandomNumber(); // to make it EXTRA random
  lua_pushnumber(L, CGeneral::GetRandomNumberInRange(0.0f, 1.0f));
  return 1;
}

// 153 GENERATE_RANDOM_INT: a whole number from the same stream. The fixed body
// draws 0..65535 through the range form; the older one was the bare number.
static int l_game_generaterandomint(lua_State *L) {
#ifdef FIX_BUGS
  lua_pushinteger(L, CGeneral::GetRandomNumberInRange(0, 65535));
#else
  lua_pushinteger(L, CGeneral::GetRandomNumber());
#endif
  return 1;
}

// 269 ALTER_WANTED_LEVEL, 270 ALTER_WANTED_LEVEL_NO_DROP: the wanted level set,
// dropping (or not) the stars the player already lost.
static int l_game_alterwantedlevel(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  CWorld::Players[index].m_pPed->SetWantedLevel((int32)luaL_checkinteger(L, 2));
  return 0;
}

static int l_game_alterwantedlevelnodrop(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  CWorld::Players[index].m_pPed->SetWantedLevelNoDrop(
      (int32)luaL_checkinteger(L, 2));
  return 0;
}

// 271 IS_WANTED_LEVEL_GREATER
static int l_game_iswantedlevelgreater(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  int32 level = (int32)luaL_checkinteger(L, 2);
  lua_pushboolean(
      L, CWorld::Players[index].m_pPed->m_pWanted->GetWantedLevel() > level);
  return 1;
}

// 272 CLEAR_WANTED_LEVEL
static int l_game_clearwantedlevel(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  CWorld::Players[index].m_pPed->SetWantedLevel(0);
  return 0;
}

// ------------------------------------------------------- 298
// WARP_PLAYER_FROM_CAR

// 298 WARP_PLAYER_FROM_CAR_TO_COORD: the player's own exit from the car (the
// anims, the weapon, the pad's noise) and then the placement.
static int l_player_warpfromcartocoord(lua_State *L) {
  int32 index = (int32)luaL_checkinteger(L, 1);
  CVector pos((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
              (float)luaL_checknumber(L, 4));
  CPlayerInfo *pPlayer = &CWorld::Players[index];
  if (pos.z <= MAP_Z_LOW_LIMIT)
    pos.z = CWorld::FindGroundZForCoord(pos.x, pos.y);
  if (pPlayer->m_pPed->bInVehicle) {
    if (pPlayer->m_pPed->m_pMyVehicle == nil)
      return luaL_error(
          L,
          "player.warpFromCarToCoord: player %d is in a car it does not name",
          index);
    if (pPlayer->m_pPed->m_pMyVehicle->bIsBus)
      pPlayer->m_pPed->bRenderPedInCar = true;
    if (pPlayer->m_pPed->m_pMyVehicle->pDriver == pPlayer->m_pPed) {
      pPlayer->m_pPed->m_pMyVehicle->RemoveDriver();
      pPlayer->m_pPed->m_pMyVehicle->SetStatus(STATUS_ABANDONED);
      pPlayer->m_pPed->m_pMyVehicle->bEngineOn = false;
      pPlayer->m_pPed->m_pMyVehicle->AutoPilot.m_nCruiseSpeed = 0;
    } else {
      pPlayer->m_pPed->m_pMyVehicle->RemovePassenger(pPlayer->m_pPed);
    }
  }
  pPlayer->m_pPed->RemoveInCarAnims();
  pPlayer->m_pPed->bInVehicle = false;
  pPlayer->m_pPed->m_pMyVehicle = nil;
  pPlayer->m_pPed->SetPedState(PED_IDLE);
  pPlayer->m_pPed->bUsesCollision = true;
  pPlayer->m_pPed->SetMoveSpeed(0.0f, 0.0f, 0.0f);
  pPlayer->m_pPed->ReplaceWeaponWhenExitingVehicle();
  if (pPlayer->m_pPed->m_pVehicleAnim)
    pPlayer->m_pPed->m_pVehicleAnim->blendDelta = -1000.0f;
  pPlayer->m_pPed->m_pVehicleAnim = nil;
  pPlayer->m_pPed->SetMoveState(PEDMOVE_NONE);
  CAnimManager::BlendAnimation(pPlayer->m_pPed->GetClump(),
                               pPlayer->m_pPed->m_animGroup, ANIM_STD_IDLE,
                               1000.0f);
  pPlayer->m_pPed->RestartNonPartialAnims();
  AudioManager.PlayerJustLeftCar();
  pos.z += pPlayer->m_pPed->GetDistanceFromCentreOfMassToBaseOfModel();
  pPlayer->m_pPed->Teleport(pos);
  CTheScripts::ClearSpaceForMissionEntity(pos, pPlayer->m_pPed);
  return 0;
}

// ------------------------------------------------------ 227..262 the LOCATE_*

// The four LOCATE_* bodies, with the opcode's own choices passed in instead of
// read from the command number: which box (2D or 3D), which answer (any means,
// on foot, in a car), whether the subject must be standing still, and where the
// box is (a point, or another character's place).

enum eLocateKind { LOCATE_ANY, LOCATE_ON_FOOT, LOCATE_IN_CAR };

// The box a LOCATE_*_POINT_* opcode describes: the centre, the half extents and
// the debug flag after them. The z pairs are left out of the 2D form, the way
// the byte code laid them out.
static void ReadBox(lua_State *L, int first, bool b3D, CVector *centre,
                    float *dX, float *dY, float *dZ, bool *debug) {
  centre->x = (float)luaL_checknumber(L, first);
  centre->y = (float)luaL_checknumber(L, first + 1);
  centre->z = 0.0f;
  *dZ = 0.0f;
  int at = first + 2;
  if (b3D)
    centre->z = (float)luaL_checknumber(L, at++);
  *dX = (float)luaL_checknumber(L, at++);
  *dY = (float)luaL_checknumber(L, at++);
  if (b3D)
    *dZ = (float)luaL_checknumber(L, at++);
  *debug = luaL_checkinteger(L, at) != 0;
}

// The half extents of a LOCATE_*_CHAR_* opcode, and the debug flag after them.
static void ReadExtents(lua_State *L, int first, bool b3D, float *dX, float *dY,
                        float *dZ, bool *debug) {
  *dX = (float)luaL_checknumber(L, first);
  *dY = (float)luaL_checknumber(L, first + 1);
  *dZ = b3D ? (float)luaL_checknumber(L, first + 2) : 0.0f;
  *debug = luaL_checkinteger(L, first + (b3D ? 3 : 2)) != 0;
}

static bool LocateAnswer(int kind, bool inCar, bool inside) {
  if (!inside)
    return false;
  switch (kind) {
  case LOCATE_ON_FOOT:
    return !inCar;
  case LOCATE_IN_CAR:
    return inCar;
  default:
    return true;
  }
}

// What an area test does besides answering: the ground indicator (when the
// caller asked for it) and the debugger's own square or cube. The body drew the
// indicator under the script's address; ScriptAreaId is that identity here.
static void LocateDraw(lua_State *L, CVector centre, float dX, float dY,
                       float dZ, bool b3D, bool debug) {
  if (debug)
    CTheScripts::HighlightImportantArea(
        ScriptAreaId(L), centre.x - dX, centre.y - dY, centre.x + dX,
        centre.y + dY, b3D ? centre.z : MAP_Z_LOW_LIMIT);
  if (CTheScripts::DbgFlag) {
    if (b3D)
      CTheScripts::DrawDebugCube(centre.x - dX, centre.y - dY, centre.z - dZ,
                                 centre.x + dX, centre.y + dY, centre.z + dZ);
    else
      CTheScripts::DrawDebugSquare(centre.x - dX, centre.y - dY, centre.x + dX,
                                   centre.y + dY);
  }
}

static bool LocateAround(lua_State *L, bool b3D, int kind, bool wantStopped,
                         bool subjectStopped, CVector pos, bool inCar,
                         CVector centre, float dX, float dY, float dZ,
                         bool debug) {
  bool inside = false;
  if (!wantStopped || subjectStopped)
    inside = centre.x - dX <= pos.x && centre.x + dX >= pos.x &&
             centre.y - dY <= pos.y && centre.y + dY >= pos.y;
  if (inside && b3D)
    inside = centre.z - dZ <= pos.z && centre.z + dZ >= pos.z;
  LocateDraw(L, centre, dX, dY, dZ, b3D, debug);
  return LocateAnswer(kind, inCar, inside);
}

// 227 LOCATE_PLAYER_ANY_MEANS_2D
static int l_player_locateanymeans2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ANY, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 228 LOCATE_PLAYER_ON_FOOT_2D
static int l_player_locateonfoot2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ON_FOOT, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 229 LOCATE_PLAYER_IN_CAR_2D
static int l_player_locateincar2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_IN_CAR, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 230 LOCATE_STOPPED_PLAYER_ANY_MEANS_2D
static int l_player_locatestoppedanymeans2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ANY, true,
                                  CTheScripts::IsPlayerStopped(info),
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 231 LOCATE_STOPPED_PLAYER_ON_FOOT_2D
static int l_player_locatestoppedonfoot2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ON_FOOT, true,
                                  CTheScripts::IsPlayerStopped(info),
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 232 LOCATE_STOPPED_PLAYER_IN_CAR_2D
static int l_player_locatestoppedincar2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_IN_CAR, true,
                                  CTheScripts::IsPlayerStopped(info),
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 233 LOCATE_PLAYER_ANY_MEANS_CHAR_2D: the box is where the other character is
// (its car while it is in one), the answer is about the player.
static int l_player_locateanymeanschar2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, false, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ANY, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 234 LOCATE_PLAYER_ON_FOOT_CHAR_2D
static int l_player_locateonfootchar2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, false, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ON_FOOT, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 235 LOCATE_PLAYER_IN_CAR_CHAR_2D
static int l_player_locateincarchar2d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, false, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, false, LOCATE_IN_CAR, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 236 LOCATE_CHAR_ANY_MEANS_2D
static int l_peds_locateanymeans2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ANY, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 237 LOCATE_CHAR_ON_FOOT_2D
static int l_peds_locateonfoot2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ON_FOOT, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 238 LOCATE_CHAR_IN_CAR_2D
static int l_peds_locateincar2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_IN_CAR, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 239 LOCATE_STOPPED_CHAR_ANY_MEANS_2D
static int l_peds_locatestoppedanymeans2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ANY, true,
                                  CTheScripts::IsPedStopped(ped), pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 240 LOCATE_STOPPED_CHAR_ON_FOOT_2D
static int l_peds_locatestoppedonfoot2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ON_FOOT, true,
                                  CTheScripts::IsPedStopped(ped), pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 241 LOCATE_STOPPED_CHAR_IN_CAR_2D
static int l_peds_locatestoppedincar2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, false, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_IN_CAR, true,
                                  CTheScripts::IsPedStopped(ped), pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 242 LOCATE_CHAR_ANY_MEANS_CHAR_2D
static int l_peds_locatecharanymeanschar2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, false, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ANY, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 243 LOCATE_CHAR_ON_FOOT_CHAR_2D
static int l_peds_locatecharonfootchar2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, false, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_ON_FOOT, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 244 LOCATE_CHAR_IN_CAR_CHAR_2D
static int l_peds_locatecharincarchar2d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, false, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, false, LOCATE_IN_CAR, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 245 LOCATE_PLAYER_ANY_MEANS_3D
static int l_player_locateanymeans3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ANY, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 246 LOCATE_PLAYER_ON_FOOT_3D
static int l_player_locateonfoot3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ON_FOOT, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 247 LOCATE_PLAYER_IN_CAR_3D
static int l_player_locateincar3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_IN_CAR, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 248 LOCATE_STOPPED_PLAYER_ANY_MEANS_3D
static int l_player_locatestoppedanymeans3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ANY, true,
                                  CTheScripts::IsPlayerStopped(info),
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 249 LOCATE_STOPPED_PLAYER_ON_FOOT_3D
static int l_player_locatestoppedonfoot3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ON_FOOT, true,
                                  CTheScripts::IsPlayerStopped(info),
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 250 LOCATE_STOPPED_PLAYER_IN_CAR_3D
static int l_player_locatestoppedincar3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_IN_CAR, true,
                                  CTheScripts::IsPlayerStopped(info),
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 251 LOCATE_PLAYER_ANY_MEANS_CHAR_3D
static int l_player_locateanymeanschar3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, true, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ANY, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 252 LOCATE_PLAYER_ON_FOOT_CHAR_3D
static int l_player_locateonfootchar3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, true, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ON_FOOT, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 253 LOCATE_PLAYER_IN_CAR_CHAR_3D
static int l_player_locateincarchar3d(lua_State *L) {
  CPlayerInfo *info = &CWorld::Players[(int32)luaL_checkinteger(L, 1)];
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, true, &dX, &dY, &dZ, &debug);
  lua_pushboolean(L, LocateAround(L, true, LOCATE_IN_CAR, false, true,
                                  info->GetPos(), info->m_pPed->bInVehicle,
                                  centre, dX, dY, dZ, debug));
  return 1;
}

// 254 LOCATE_CHAR_ANY_MEANS_3D
static int l_peds_locateanymeans3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ANY, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 255 LOCATE_CHAR_ON_FOOT_3D
static int l_peds_locateonfoot3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ON_FOOT, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 256 LOCATE_CHAR_IN_CAR_3D
static int l_peds_locateincar3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_IN_CAR, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 257 LOCATE_STOPPED_CHAR_ANY_MEANS_3D
static int l_peds_locatestoppedanymeans3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ANY, true,
                                  CTheScripts::IsPedStopped(ped), pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 258 LOCATE_STOPPED_CHAR_ON_FOOT_3D
static int l_peds_locatestoppedonfoot3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ON_FOOT, true,
                                  CTheScripts::IsPedStopped(ped), pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 259 LOCATE_STOPPED_CHAR_IN_CAR_3D
static int l_peds_locatestoppedincar3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CVector centre;
  float dX, dY, dZ;
  bool debug;
  ReadBox(L, 2, true, &centre, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->InVehicle() ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_IN_CAR, true,
                                  CTheScripts::IsPedStopped(ped), pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 260 LOCATE_CHAR_ANY_MEANS_CHAR_3D
static int l_peds_locatecharanymeanschar3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, true, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ANY, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 261 LOCATE_CHAR_ON_FOOT_CHAR_3D
static int l_peds_locatecharonfootchar3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, true, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_ON_FOOT, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// 262 LOCATE_CHAR_IN_CAR_CHAR_3D
static int l_peds_locatecharincarchar3d(lua_State *L) {
  CPed *ped = PedAt(L, 1);
  CPed *target = PedAt(L, 2);
  CVector centre = target->bInVehicle ? target->m_pMyVehicle->GetPosition()
                                      : target->GetPosition();
  float dX, dY, dZ;
  bool debug;
  ReadExtents(L, 3, true, &dX, &dY, &dZ, &debug);
  CVector pos =
      ped->bInVehicle ? ped->m_pMyVehicle->GetPosition() : ped->GetPosition();
  lua_pushboolean(L, LocateAround(L, true, LOCATE_IN_CAR, false, true, pos,
                                  ped->bInVehicle, centre, dX, dY, dZ, debug));
  return 1;
}

// ------------------------------------------------------------------
// registration

void OpenCmdExports0(lua_State *L) {
  // 0, 82
  AddCmdExport(L, "script", "nop", l_script_nop);
  AddCmdExport(L, "script", "line", l_script_line);

  // 83, 84, 85, 86, 87
  AddCmdExport(L, "player", "create", l_player_create);
  AddCmdExport(L, "player", "getCoordinates", l_player_getcoordinates);
  AddCmdExport(L, "player", "setCoordinates", l_player_setcoordinates);
  AddCmdExport(L, "player", "isInArea2d", l_player_isinarea2d);
  AddCmdExport(L, "player", "isInArea3d", l_player_isinarea3d);

  // 154, 155, 160, 161, 156, 158, 159, 162, 163, 164
  AddCmdExport(L, "peds", "createChar", l_peds_createchar);
  AddCmdExport(L, "peds", "delete", l_peds_delete);
  AddCmdExport(L, "peds", "getCoordinates", l_peds_getcoordinates);
  AddCmdExport(L, "peds", "setCoordinates", l_peds_setcoordinates);
  AddCmdExport(L, "peds", "wanderDir", l_peds_wanderdir);
  AddCmdExport(L, "peds", "followPath", l_peds_followpath);
  AddCmdExport(L, "peds", "setIdle", l_peds_setidle);
  AddCmdExport(L, "peds", "isStillAlive", l_peds_isstillalive);
  AddCmdExport(L, "peds", "isInArea2d", l_peds_isinarea2d);
  AddCmdExport(L, "peds", "isInArea3d", l_peds_isinarea3d);

  // 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177
  AddCmdExport(L, "vehicles", "delete", l_vehicles_delete);
  AddCmdExport(L, "vehicles", "gotoCoordinates", l_vehicles_gotocoordinates);
  AddCmdExport(L, "vehicles", "wanderRandomly", l_vehicles_wanderrandomly);
  AddCmdExport(L, "vehicles", "setIdle", l_vehicles_setidle);
  AddCmdExport(L, "vehicles", "getCoordinates", l_vehicles_getcoordinates);
  AddCmdExport(L, "vehicles", "setCoordinates", l_vehicles_setcoordinates);
  AddCmdExport(L, "vehicles", "isStillAlive", l_vehicles_isstillalive);
  AddCmdExport(L, "vehicles", "setCruiseSpeed", l_vehicles_setcruisespeed);
  AddCmdExport(L, "vehicles", "setDrivingStyle", l_vehicles_setdrivingstyle);
  AddCmdExport(L, "vehicles", "setMission", l_vehicles_setmission);
  AddCmdExport(L, "vehicles", "isInArea2d", l_vehicles_isinarea2d);
  AddCmdExport(L, "vehicles", "isInArea3d", l_vehicles_isinarea3d);

  // 188, 190
  AddCmdExport(L, "messages", "printNow", l_messages_printnow);
  AddCmdExport(L, "messages", "clearPrints", l_messages_clearprints);

  // 191, 192, 193
  AddCmdExport(L, "clock", "getTimeOfDay", l_clock_gettimeofday);
  AddCmdExport(L, "clock", "setTimeOfDay", l_clock_settimeofday);
  AddCmdExport(L, "clock", "getMinutesToTimeOfDay",
               l_clock_getminutestotimeofday);

  // 194, 195, 196, 197, 198
  AddCmdExport(L, "script", "isPointOnScreen", l_script_ispointonscreen);
  AddCmdExport(L, "script", "debug", l_script_debug);
  AddCmdExport(L, "script", "debugOff", l_script_debugoff);
  AddCmdExport(L, "script", "returnTrue", l_script_returntrue);
  AddCmdExport(L, "script", "returnFalse", l_script_returnfalse);

  // 216, 217, 218
  AddCmdExport(L, "script", "missionHasFinished", l_script_missionhasfinished);
  AddCmdExport(L, "peds", "storeCarIs", l_peds_storecaris);
  AddCmdExport(L, "player", "storeCarIs", l_player_storecaris);

  // 219, 220, 221, 222, 223, 224, 225
  AddCmdExport(L, "peds", "isInCar", l_peds_isincar);
  AddCmdExport(L, "player", "isInCar", l_player_isincar);
  AddCmdExport(L, "peds", "isInModel", l_peds_isinmodel);
  AddCmdExport(L, "player", "isInModel", l_player_isinmodel);
  AddCmdExport(L, "peds", "isInAnyCar", l_peds_isinanycar);
  AddCmdExport(L, "player", "isInAnyCar", l_player_isinanycar);
  AddCmdExport(L, "input", "isButtonPressed", l_input_isbuttonpressed);

  // 227..232
  AddCmdExport(L, "player", "locateAnyMeans2d", l_player_locateanymeans2d);
  AddCmdExport(L, "player", "locateOnFoot2d", l_player_locateonfoot2d);
  AddCmdExport(L, "player", "locateInCar2d", l_player_locateincar2d);
  AddCmdExport(L, "player", "locateStoppedAnyMeans2d",
               l_player_locatestoppedanymeans2d);
  AddCmdExport(L, "player", "locateStoppedOnFoot2d",
               l_player_locatestoppedonfoot2d);
  AddCmdExport(L, "player", "locateStoppedInCar2d",
               l_player_locatestoppedincar2d);

  // 233..235
  AddCmdExport(L, "player", "locateAnyMeansChar2d",
               l_player_locateanymeanschar2d);
  AddCmdExport(L, "player", "locateOnFootChar2d", l_player_locateonfootchar2d);
  AddCmdExport(L, "player", "locateInCarChar2d", l_player_locateincarchar2d);

  // 236..241
  AddCmdExport(L, "peds", "locateAnyMeans2d", l_peds_locateanymeans2d);
  AddCmdExport(L, "peds", "locateOnFoot2d", l_peds_locateonfoot2d);
  AddCmdExport(L, "peds", "locateInCar2d", l_peds_locateincar2d);
  AddCmdExport(L, "peds", "locateStoppedAnyMeans2d",
               l_peds_locatestoppedanymeans2d);
  AddCmdExport(L, "peds", "locateStoppedOnFoot2d",
               l_peds_locatestoppedonfoot2d);
  AddCmdExport(L, "peds", "locateStoppedInCar2d", l_peds_locatestoppedincar2d);

  // 242..244
  AddCmdExport(L, "peds", "locateCharAnyMeansChar2d",
               l_peds_locatecharanymeanschar2d);
  AddCmdExport(L, "peds", "locateCharOnFootChar2d",
               l_peds_locatecharonfootchar2d);
  AddCmdExport(L, "peds", "locateCharInCarChar2d",
               l_peds_locatecharincarchar2d);

  // 245..250
  AddCmdExport(L, "player", "locateAnyMeans3d", l_player_locateanymeans3d);
  AddCmdExport(L, "player", "locateOnFoot3d", l_player_locateonfoot3d);
  AddCmdExport(L, "player", "locateInCar3d", l_player_locateincar3d);
  AddCmdExport(L, "player", "locateStoppedAnyMeans3d",
               l_player_locatestoppedanymeans3d);
  AddCmdExport(L, "player", "locateStoppedOnFoot3d",
               l_player_locatestoppedonfoot3d);
  AddCmdExport(L, "player", "locateStoppedInCar3d",
               l_player_locatestoppedincar3d);

  // 251..253
  AddCmdExport(L, "player", "locateAnyMeansChar3d",
               l_player_locateanymeanschar3d);
  AddCmdExport(L, "player", "locateOnFootChar3d", l_player_locateonfootchar3d);
  AddCmdExport(L, "player", "locateInCarChar3d", l_player_locateincarchar3d);

  // 254..259
  AddCmdExport(L, "peds", "locateAnyMeans3d", l_peds_locateanymeans3d);
  AddCmdExport(L, "peds", "locateOnFoot3d", l_peds_locateonfoot3d);
  AddCmdExport(L, "peds", "locateInCar3d", l_peds_locateincar3d);
  AddCmdExport(L, "peds", "locateStoppedAnyMeans3d",
               l_peds_locatestoppedanymeans3d);
  AddCmdExport(L, "peds", "locateStoppedOnFoot3d",
               l_peds_locatestoppedonfoot3d);
  AddCmdExport(L, "peds", "locateStoppedInCar3d", l_peds_locatestoppedincar3d);

  // 260..262
  AddCmdExport(L, "peds", "locateCharAnyMeansChar3d",
               l_peds_locatecharanymeanschar3d);
  AddCmdExport(L, "peds", "locateCharOnFootChar3d",
               l_peds_locatecharonfootchar3d);
  AddCmdExport(L, "peds", "locateCharInCarChar3d",
               l_peds_locatecharincarchar3d);

  // 264, 265, 266, 267
  AddCmdExport(L, "objects", "delete", l_objects_delete);
  AddCmdExport(L, "stats", "addScore", l_stats_addscore);
  AddCmdExport(L, "stats", "isScoreGreater", l_stats_isscoregreater);
  AddCmdExport(L, "stats", "storeScore", l_stats_storescore);

  // 152, 153, 269, 270, 271, 272
  AddCmdExport(L, "game", "generateRandomFloat", l_game_generaterandomfloat);
  AddCmdExport(L, "game", "generateRandomInt", l_game_generaterandomint);
  AddCmdExport(L, "game", "alterWantedLevel", l_game_alterwantedlevel);
  AddCmdExport(L, "game", "alterWantedLevelNoDrop",
               l_game_alterwantedlevelnodrop);
  AddCmdExport(L, "game", "isWantedLevelGreater", l_game_iswantedlevelgreater);
  AddCmdExport(L, "game", "clearWantedLevel", l_game_clearwantedlevel);

  // 268, 275, 276, 279, 282, 284, 285, 286, 289, 290, 291, 292, 294, 297, 298
  AddCmdExport(L, "player", "giveRemoteControlledCar",
               l_player_giveremotecontrolledcar);
  AddCmdExport(L, "player", "addAmmo", l_player_addammo);
  AddCmdExport(L, "peds", "addAmmo", l_peds_addammo);
  AddCmdExport(L, "player", "isDead", l_player_isdead);
  AddCmdExport(L, "peds", "setThreatSearch", l_peds_setthreatsearch);
  AddCmdExport(L, "peds", "setObjNoObj", l_peds_setobjnoobj);
  AddCmdExport(L, "vehicles", "orderDriverOut", l_vehicles_orderdriverout);
  AddCmdExport(L, "peds", "orderToDriveCar", l_peds_ordertodrivecar);
  AddCmdExport(L, "player", "isInZone", l_player_isinzone);
  AddCmdExport(L, "player", "isPressingHorn", l_player_ispressinghorn);
  AddCmdExport(L, "player", "hasCharSpotted", l_player_hascharspotted);
  AddCmdExport(L, "input", "hasPadInHands", l_input_haspadinhands);
  AddCmdExport(L, "peds", "isObjectivePassed", l_peds_isobjectivepassed);
  AddCmdExport(L, "peds", "createInsideCar", l_peds_createinsidecar);
  AddCmdExport(L, "player", "warpFromCarToCoord", l_player_warpfromcartocoord);

  // 278 IS_PLAYER_STILL_ALIVE: alive means "not wasted"; an arrest leaves the
  // state at BUSTED and the player is still there. (lcs had the only body.)
  AddCmdExport(L, "player", "isStillAlive", l_player_isstillalive);
}
